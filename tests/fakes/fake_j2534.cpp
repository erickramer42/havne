#define WIN32_LEAN_AND_MEAN
#include "fake_j2534_state.h"

#ifdef _WIN32
namespace {
HANDLE g_single_open = nullptr;
}
#endif

extern "C" __declspec(dllexport)
long __stdcall PassThruOpen(void* pName, unsigned long* pDeviceID)
{
    (void)pName;
    if (pDeviceID == nullptr) {
        return STATUS_FAILED;
    }

    {
        char buf[32] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_OPEN_DELAY_MS",
                                  buf, sizeof(buf))) {
            const DWORD delay = static_cast<DWORD>(strtoul(buf, nullptr, 10));
            if (delay > 0 && delay <= 60000) Sleep(delay);
        }
    }

    if (fake_control::Page* page = fake_control::attach()) {
        InterlockedExchange(&page->opener_pid,
                            static_cast<LONG>(GetCurrentProcessId()));
    }
    if (fake_j2534::knob_on("ECUIO_FAKE_EXIT_ON_OPEN") &&
        fake_j2534::in_a_surrogate()) {
        TerminateProcess(GetCurrentProcess(), 0);
    }
    if (const long rc = fake_j2534::refusal("ECUIO_FAKE_OPEN_STATUS",
                                            "PassThruOpen")) {
        return rc;
    }

#ifdef _WIN32
    if (fake_j2534::knob_on("ECUIO_FAKE_SINGLE_OPEN")) {
        char name[96] = "Local\\ecuio_fake_j2534_single_open";
        char tail[48] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_SINGLE_OPEN_TAIL", tail,
                                  sizeof(tail))) {
            strncat(name, "_", sizeof(name) - strlen(name) - 1);
            strncat(name, tail, sizeof(name) - strlen(name) - 1);
        }
        g_single_open = CreateMutexA(nullptr, FALSE, name);
        if (g_single_open != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(g_single_open);
            g_single_open = nullptr;
            return 0x0E;
        }
    }
#endif

    const bool zero_ids = fake_j2534::knob_on("ECUIO_FAKE_ZERO_IDS");
    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    fake_j2534::g_handle = 1;
    fake_j2534::g_device_id = zero_ids ? 0 : fake_j2534::kDeviceId;
    fake_j2534::g_channel_id = zero_ids ? 0 : fake_j2534::kChannelId;
    *pDeviceID = fake_j2534::g_device_id;
    return STATUS_NOERROR;
}

extern "C" __declspec(dllexport)
long __stdcall PassThruClose(unsigned long DeviceID)
{
    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    if (DeviceID != fake_j2534::g_device_id) {
        return 0x1A;
    }
    fake_j2534::g_handle = 0;
#ifdef _WIN32
    if (g_single_open != nullptr) {
        CloseHandle(g_single_open);
        g_single_open = nullptr;
    }
#endif
    if (fake_control::Page* page = fake_control::attach()) {
        InterlockedIncrement(&page->closes);
    }
    if (fake_j2534::knob_on("ECUIO_FAKE_EXIT_ON_CLOSE") &&
        fake_j2534::in_a_surrogate()) {
        TerminateProcess(GetCurrentProcess(),
                         static_cast<unsigned>(
                             fake_j2534::knob_ms("ECUIO_FAKE_EXIT_CODE", 11)));
    }
    return STATUS_NOERROR;
}

extern "C" __declspec(dllexport)
long __stdcall PassThruConnect(unsigned long DeviceID,
                               unsigned long ProtocolID,
                               unsigned long Flags,
                               unsigned long BaudRate,
                               unsigned long* pChannelID)
{
    (void)DeviceID;
    if (fake_control::Page* page = fake_control::attach()) {
        fake_control::record_connect(page, ProtocolID, Flags, BaudRate);
    }
    if (pChannelID == nullptr) {
        return STATUS_FAILED;
    }
    if (const long rc = fake_j2534::refusal("ECUIO_FAKE_CONNECT_STATUS",
                                            "PassThruConnect")) {
        return rc;
    }
    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    if (fake_j2534::g_handle != 1) {
        return STATUS_FAILED;
    }
    fake_j2534::g_unacked = 0;
    fake_j2534::g_writes_since_connect = 0;
    fake_j2534::g_last_written_us = 0;
    fake_j2534::g_keyoff_from_us = -1;
    fake_j2534::g_reset_at_us = -1;
    fake_j2534::g_slow_over = false;
    fake_j2534::g_slow_ends_seen = 0;
    *pChannelID = fake_j2534::g_channel_id;
    return STATUS_NOERROR;
}

extern "C" __declspec(dllexport)
long __stdcall PassThruDisconnect(unsigned long ChannelID)
{

    {
        char buf[32] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_DISCONNECT_DELAY_MS",
                                  buf, sizeof(buf))) {
            const DWORD delay = static_cast<DWORD>(strtoul(buf, nullptr, 10));
            if (delay > 0 && delay <= 60000) Sleep(delay);
        }
    }

    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    if (ChannelID == fake_j2534::g_channel_id) {
        if (fake_control::Page* page = fake_control::attach()) {
            InterlockedIncrement(&page->disconnects);
        }
    }
    return STATUS_NOERROR;
}

extern "C" __declspec(dllexport)
long __stdcall PassThruStartMsgFilter(unsigned long ChannelID,
                                      unsigned long FilterType,
                                      PASSTHRU_MSG* pMaskMsg,
                                      PASSTHRU_MSG* pPatternMsg,
                                      PASSTHRU_MSG* pFlowControlMsg,
                                      unsigned long* pFilterID)
{
    (void)ChannelID;
    if (pMaskMsg == nullptr || pPatternMsg == nullptr || pFilterID == nullptr) {
        return STATUS_FAILED;
    }
    if (FilterType != ECUIO_PT_PASS_FILTER &&
        FilterType != ECUIO_PT_BLOCK_FILTER &&
        FilterType != ECUIO_PT_FLOW_CONTROL_FILTER) {
        return STATUS_FAILED;
    }
    if (FilterType == ECUIO_PT_FLOW_CONTROL_FILTER &&
        pFlowControlMsg == nullptr) {
        return STATUS_FAILED;
    }
    if (pMaskMsg->DataSize != pPatternMsg->DataSize ||
        pMaskMsg->DataSize == 0 ||
        pMaskMsg->DataSize > 12) {
        return STATUS_FAILED;
    }
    if (const long rc = fake_j2534::refusal("ECUIO_FAKE_FILTER_STATUS",
                                            "PassThruStartMsgFilter")) {
        return rc;
    }
    const unsigned long most =
        fake_j2534::knob_ms("ECUIO_FAKE_FILTER_MAX", FAKE_FILTER_DEPTH);

    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    unsigned long active = 0;
    fake_j2534::FilterRecord* slot = nullptr;
    for (fake_j2534::FilterRecord& f : fake_j2534::g_filters) {
        if (f.filter_id != 0) {
            ++active;
        } else if (slot == nullptr) {
            slot = &f;
        }
    }
    if (active >= most || slot == nullptr) {
        snprintf(fake_j2534::g_last_error, sizeof(fake_j2534::g_last_error),
                 "fake_j2534: PassThruStartMsgFilter refused "
                 "(ECUIO_FAKE_FILTER_MAX)");
        if (fake_control::Page* page = fake_control::attach()) {
            InterlockedIncrement(&page->filters_refused);
        }
        return ERR_EXCEEDED_LIMIT;
    }

    fake_j2534::FilterRecord rec = {};
    rec.filter_id = ++fake_j2534::g_filter_seq;
    rec.filter_type = FilterType;
    rec.mask_len = pMaskMsg->DataSize;
    memcpy(rec.mask, pMaskMsg->Data, pMaskMsg->DataSize);
    memcpy(rec.pattern, pPatternMsg->Data, pPatternMsg->DataSize);
    if (pFlowControlMsg != nullptr && pFlowControlMsg->DataSize > 0 &&
        pFlowControlMsg->DataSize <= 12) {
        memcpy(rec.flow_control, pFlowControlMsg->Data,
               pFlowControlMsg->DataSize);
    }
    *slot = rec;
    fake_j2534::g_last_filter = rec;
    if (fake_control::Page* page = fake_control::attach()) {
        fake_control::record_filter(page, rec.filter_id, rec.filter_type,
                                    rec.mask, rec.pattern, rec.mask_len,
                                    rec.flow_control);
        fake_control::record_filters_active(page,
                                            static_cast<uint32_t>(active + 1));
    }

    *pFilterID = rec.filter_id;
    return STATUS_NOERROR;
}

extern "C" __declspec(dllexport)
long __stdcall PassThruStopMsgFilter(unsigned long ChannelID,
                                      unsigned long FilterID)
{
    (void)ChannelID;
    if (FilterID == 0) {
        return STATUS_FAILED;
    }
    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    unsigned long active = 0;
    bool found = false;
    for (fake_j2534::FilterRecord& f : fake_j2534::g_filters) {
        if (f.filter_id == FilterID) {
            f.filter_id = 0;
            found = true;
        } else if (f.filter_id != 0) {
            ++active;
        }
    }
    if (!found) {
        return 0x16;
    }
    if (fake_j2534::g_last_filter.filter_id == FilterID) {
        fake_j2534::g_last_filter = fake_j2534::FilterRecord{};
        for (const fake_j2534::FilterRecord& f : fake_j2534::g_filters) {
            if (f.filter_id > fake_j2534::g_last_filter.filter_id) {
                fake_j2534::g_last_filter = f;
            }
        }
    }
    if (fake_control::Page* page = fake_control::attach()) {
        fake_control::record_filter_stop(
            page, FilterID, static_cast<uint32_t>(fake_j2534::g_queue_len));
        fake_control::record_filters_active(page,
                                            static_cast<uint32_t>(active));
    }
    return STATUS_NOERROR;
}

extern "C"
long __stdcall PassThruReadVersion(unsigned long DeviceID,
                                   char* pFirmwareVersion,
                                   char* pDllVersion,
                                   char* pApiVersion)
{
    if (pFirmwareVersion == nullptr || pDllVersion == nullptr ||
        pApiVersion == nullptr) {
        return 0x04;
    }
    if (DeviceID != fake_j2534::g_device_id) {
        return 0x1A;
    }
    if (const long rc = fake_j2534::refusal("ECUIO_FAKE_VERSION_STATUS",
                                            "PassThruReadVersion")) {
        return rc;
    }
    memcpy(pFirmwareVersion, fake_j2534::kFirmwareVersion,
           sizeof(fake_j2534::kFirmwareVersion));
    memcpy(pDllVersion, fake_j2534::kDllVersion,
           sizeof(fake_j2534::kDllVersion));
    memcpy(pApiVersion, fake_j2534::kApiVersion,
           sizeof(fake_j2534::kApiVersion));
    return STATUS_NOERROR;
}

extern "C" __declspec(dllexport)
long __stdcall PassThruGetLastError(char* pErrorDescription)
{
    if (pErrorDescription == nullptr) {
        return 0x04;
    }
    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    memcpy(pErrorDescription, fake_j2534::g_last_error,
           sizeof(fake_j2534::g_last_error));
    return STATUS_NOERROR;
}

#if defined(TEST_HOOKS_ENABLED) || defined(_DEBUG)

extern "C" __declspec(dllexport) void InjectFrame(const unsigned char* data,
                                                  unsigned long size,
                                                  unsigned long timestamp_us,
                                                  unsigned long rx_flags,
                                                  unsigned long channel_id)
{
    (void)channel_id;
    if (data == nullptr || size == 0 || size > 64) {
        return;
    }

    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    fake_j2534::enqueue_rx_locked(data, size, timestamp_us, rx_flags);
}

#endif
