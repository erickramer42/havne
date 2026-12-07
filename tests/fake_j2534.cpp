// File/layer: tests/fake_j2534.cpp | Fake J2534 vendor DLL, HARNESS tier;
//             built in BOTH trees
// Testing: loaded by the J2534 suites' sessions in the surrogate

#define WIN32_LEAN_AND_MEAN
#include "fake_j2534_state.h"

extern "C" __declspec(dllexport)
long __stdcall PassThruOpen(void* pName, unsigned long* pDeviceID)
{
    (void)pName;
    if (pDeviceID == nullptr) {
        return STATUS_FAILED;
    }

    /* Test-only open blocking: ECUIO_FAKE_OPEN_DELAY_MS
     * makes PassThruOpen sleep before doing anything: the blocked-
     * vendor-open mode. Armed via ENVIRONMENT, not a hook: the child
     * inherits the parent's environment, so an x64 test arms the x86
     * child's fake with zero protocol surface. */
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
    if (const long rc = fake_j2534::refusal("ECUIO_FAKE_OPEN_STATUS",
                                            "PassThruOpen")) {
        return rc;
    }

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
        return 0x1A; /* ERR_INVALID_DEVICE_ID: the device stays open */
    }
    fake_j2534::g_handle = 0;
    if (fake_control::Page* page = fake_control::attach()) {
        InterlockedIncrement(&page->closes);
    }
    if (fake_j2534::knob_on("ECUIO_FAKE_EXIT_ON_CLOSE") &&
        fake_j2534::in_a_surrogate()) {
        TerminateProcess(GetCurrentProcess(), 11);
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
    /* Published before the checks: a refused connect still shows what
     * was asked, which the query-param tests read. */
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
    fake_j2534::g_unacked = 0;   /* each VX connect accepted three again */
    /* Distinct from the device id (1) ON PURPOSE: if device and channel
     * were both 1, a caller passing the channel where J2534 wants the
     * device (READ_VBATT) would still pass. 0x55 is arbitrary, nonzero,
     * and unrelated to any protocol constant. */
    *pChannelID = fake_j2534::g_channel_id;
    return STATUS_NOERROR;
}

extern "C" __declspec(dllexport)
long __stdcall PassThruDisconnect(unsigned long ChannelID)
{

    /* Test-only slow teardown: ECUIO_FAKE_DISCONNECT_DELAY_MS makes
     * every PassThruDisconnect sleep first, the slow-vendor teardown
     * an async disconnect must keep off the GUI thread. Re-read per
     * call and slept outside the lock, like the open delay. */
    {
        char buf[32] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_DISCONNECT_DELAY_MS",
                                  buf, sizeof(buf))) {
            const DWORD delay = static_cast<DWORD>(strtoul(buf, nullptr, 10));
            if (delay > 0 && delay <= 60000) Sleep(delay);
        }
    }

    /* Tolerant by design: a real vendor's second-disconnect behavior
     * is vendor swamp we don't model: the COUNT is the contract
     * observable, not the return code. */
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
    /* the filters the fake holds at once (a number, read as knob_ms does) */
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
            f.filter_id = 0; /* the slot is free */
            found = true;
        } else if (f.filter_id != 0) {
            ++active;
        }
    }
    if (!found) {
        return 0x16; /* ERR_INVALID_FILTER_ID: nothing counted */
    }
    if (fake_j2534::g_last_filter.filter_id == FilterID) {
        fake_j2534::g_last_filter = fake_j2534::FilterRecord{};
        for (const fake_j2534::FilterRecord& f : fake_j2534::g_filters) {
            if (f.filter_id > fake_j2534::g_last_filter.filter_id) {
                fake_j2534::g_last_filter = f;
            }
        }
    }
    /* Published for the detach-ordering tests; the page's lock is taken
     * under the fake's, as the writes' record takes it */
    if (fake_control::Page* page = fake_control::attach()) {
        fake_control::record_filter_stop(
            page, FilterID, static_cast<uint32_t>(fake_j2534::g_queue_len));
        fake_control::record_filters_active(page,
                                            static_cast<uint32_t>(active));
    }
    return STATUS_NOERROR;
}

/* v04.04's form (DeviceID first). Like READ_VBATT, it fails for any
 * device but the one PassThruOpen returned, so a caller passing the
 * channel can't pass by coincidence. Exported by fake_j2534.def alone,
 * like PassThruIoctl, so the legacy fixture has no such export: a
 * dllexport here would export it from both. */
extern "C"
long __stdcall PassThruReadVersion(unsigned long DeviceID,
                                   char* pFirmwareVersion,
                                   char* pDllVersion,
                                   char* pApiVersion)
{
    if (pFirmwareVersion == nullptr || pDllVersion == nullptr ||
        pApiVersion == nullptr) {
        return 0x04;   /* ERR_NULL_PARAMETER */
    }
    if (DeviceID != fake_j2534::g_device_id) {
        return 0x1A;   /* ERR_INVALID_DEVICE_ID */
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
        return 0x04;   /* ERR_NULL_PARAMETER */
    }
    std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
    memcpy(pErrorDescription, fake_j2534::g_last_error,
           sizeof(fake_j2534::g_last_error));
    return STATUS_NOERROR;
}

/* ================= Test hooks (TEST_HOOKS_ENABLED only) ============== */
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

#endif // TEST_HOOKS_ENABLED || _DEBUG
