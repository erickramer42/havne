#include "fake_j2534_state.h"

namespace {

bool head_matches_a_filter_locked()
{
    for (unsigned long i = 0; i < FAKE_FILTER_DEPTH; ++i) {
        if (fake_j2534::g_filters[i].filter_id != 0 &&
            fake_j2534::filter_matches(fake_j2534::g_queue[0].data,
                                       fake_j2534::g_queue[0].size,
                                       fake_j2534::g_filters[i])) {
            return true;
        }
    }
    return false;
}

} // namespace

extern "C" __declspec(dllexport)
long __stdcall PassThruReadMsgs(unsigned long ChannelID,
                                PASSTHRU_MSG* pMsg,
                                unsigned long* pNumMsgs,
                                unsigned long Timeout)
{
    (void)ChannelID;
    if (pMsg == nullptr || pNumMsgs == nullptr) {
        return STATUS_FAILED;
    }
    if (fake_control::Page* page = fake_control::attach()) {
        fake_control::record_read(page, static_cast<uint32_t>(Timeout));
    }

    if (fake_j2534::knob_on("ECUIO_FAKE_EXIT_ON_READ") &&
        fake_j2534::in_a_surrogate()) {
        TerminateProcess(GetCurrentProcess(), 9);
    }

    {
        char buf[32] = {};
        bool stall = false;
        if (fake_j2534::read_knob("ECUIO_FAKE_READ_DELAY_MS",
                                  buf, sizeof(buf))) {
            std::lock_guard<std::mutex> lk(fake_j2534::g_lock);
            if (!fake_j2534::g_read_delay_fired) {
                fake_j2534::g_read_delay_fired = true;
                stall = true;
            }
        }
        if (stall) {
            const DWORD delay = static_cast<DWORD>(strtoul(buf, nullptr, 10));
            if (delay > 0 && delay <= 60000) Sleep(delay);
        }
    }

    {
        char buf[32] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_READ_STATUS",
                                  buf, sizeof(buf))) {
            const long code = strtol(buf, nullptr, 0);
            if (code != 0) {
                *pNumMsgs = 0;
                return code;
            }
        }
    }

    {
        char uc[32] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_UNTOUCHED_COUNT_STATUS",
                                  uc, sizeof(uc))) {
            const long code = strtol(uc, nullptr, 0);
            if (code != 0) {
                return code;
            }
        }
    }

    std::unique_lock<std::mutex> lk(fake_j2534::g_lock);
    fake_j2534::take_posted_locked();

    const bool vx = fake_j2534::knob_on("ECUIO_FAKE_VX");
    if (vx || fake_j2534::knob_on("ECUIO_FAKE_SPEC_READ_SEMANTICS")) {
        const unsigned long requested = *pNumMsgs;
        unsigned long hold_ms = Timeout;
        if (vx && Timeout == 0) {
            hold_ms = fake_j2534::kVxZeroTimeoutHoldMs;
        } else if (vx && Timeout < fake_j2534::kVxShortReadHoldMs) {
            hold_ms = fake_j2534::kVxShortReadHoldMs;
        }
        const long long deadline =
            fake_j2534::now_us() + 1000LL * static_cast<long long>(hold_ms);
        unsigned long avail = 0;
        for (;;) {
            const long long now = fake_j2534::now_us();
            avail = fake_j2534::arrived_locked(now);
            if (avail >= requested || now >= deadline) {
                break;
            }
            long long wake = deadline;
            if (avail < fake_j2534::g_queue_len &&
                fake_j2534::g_queue[avail].arrives_us < wake) {
                wake = fake_j2534::g_queue[avail].arrives_us;
            }
            if (wake > now + 2000) {
                wake = now + 2000;
            }
            fake_j2534::g_arrived.wait_for(
                lk, std::chrono::microseconds(wake - now));
            fake_j2534::take_posted_locked();
        }
        const unsigned long cap =
            (fake_j2534::knob_on("ECUIO_FAKE_OVER_REPORT") && requested < 16)
                ? requested + 1
                : requested;
        if (avail > cap) {
            avail = cap;
        }
        for (unsigned long i = 0; i < avail; ++i) {
            const fake_j2534::FrameSlot& slot = fake_j2534::g_queue[i];
            memcpy(pMsg[i].Data, slot.data, slot.size);
            pMsg[i].DataSize       = slot.size;
            pMsg[i].ProtocolID     = ECUIO_PT_PROTOCOL_ISO15765;
            pMsg[i].RxStatus       = slot.rx_status;
            pMsg[i].Timestamp      = slot.timestamp_us;
            pMsg[i].ExtraDataIndex  = slot.size;
        }
        fake_j2534::pop_front_locked(avail);
        *pNumMsgs = avail;
        if (vx) {
            return (avail == 0) ? ECUIO_PT_STATUS_BUFFER_EMPTY
                                : STATUS_NOERROR;
        }
        if (Timeout > 0 &&
            (avail < requested ||
             fake_j2534::knob_on("ECUIO_FAKE_TIMED_READ_TIMEOUT"))) {
            return ECUIO_PT_STATUS_TIMEOUT;
        }
        if (avail == 0 && Timeout == 0) {
            return ECUIO_PT_STATUS_BUFFER_EMPTY;
        }
        return STATUS_NOERROR;
    }

    const bool lenient = fake_j2534::knob_on("ECUIO_FAKE_LENIENT_READ");
    if (!lenient && Timeout > 0) {
        const long long deadline =
            fake_j2534::now_us() + 1000LL * static_cast<long long>(Timeout);
        for (;;) {
            const long long now = fake_j2534::now_us();
            while (fake_j2534::arrived_locked(now) > 0 &&
                   !head_matches_a_filter_locked()) {
                fake_j2534::pop_front_locked(1);
            }
            if (fake_j2534::arrived_locked(now) > 0 || now >= deadline) {
                break;
            }
            long long wake = deadline;
            if (fake_j2534::g_queue_len > 0 &&
                fake_j2534::g_queue[0].arrives_us < wake) {
                wake = fake_j2534::g_queue[0].arrives_us;
            }
            if (wake > now + 2000) {
                wake = now + 2000;
            }
            fake_j2534::g_arrived.wait_for(
                lk, std::chrono::microseconds(wake - now));
            fake_j2534::take_posted_locked();
        }
    }
    const unsigned long arrived =
        fake_j2534::arrived_locked(fake_j2534::now_us());
    if (!lenient || fake_j2534::knob_on("ECUIO_FAKE_FILTER_GATING")) {
        bool have_match_at_head = false;
        unsigned long judged = 0;
        while (judged < arrived && fake_j2534::g_queue_len > 0) {
            bool match = false;
            for (unsigned long i = 0; i < FAKE_FILTER_DEPTH; ++i) {
                if (fake_j2534::g_filters[i].filter_id == 0) {
                    continue;
                }
                if (fake_j2534::filter_matches(fake_j2534::g_queue[0].data,
                                               fake_j2534::g_queue[0].size,
                                               fake_j2534::g_filters[i])) {
                    match = true;
                    break;
                }
            }
            if (match) {
                have_match_at_head = true;
                break;
            }
            fake_j2534::pop_front_locked(1);
            ++judged;
        }
        if (!have_match_at_head) {
            *pNumMsgs = 0;
            lk.unlock();
            Sleep(fake_j2534::knob_ms("ECUIO_FAKE_EMPTY_RETURN_DELAY_MS", 0));
            if (lenient) {
                return STATUS_NOERROR;
            }
            return Timeout > 0 ? ECUIO_PT_STATUS_TIMEOUT
                               : ECUIO_PT_STATUS_BUFFER_EMPTY;
        }
    } else if (arrived == 0) {
        *pNumMsgs = 0;
        return STATUS_NOERROR;
    }

    const fake_j2534::FrameSlot& slot = fake_j2534::g_queue[0];
    memcpy(pMsg->Data, slot.data, slot.size);
    pMsg->DataSize = fake_j2534::knob_on("ECUIO_FAKE_DATASIZE_PAST")
                         ? 0x7FFFFFF0ul
                         : slot.size;
    pMsg->ProtocolID    = ECUIO_PT_PROTOCOL_ISO15765;
    pMsg->RxStatus      = slot.rx_status;
    pMsg->Timestamp     = slot.timestamp_us;
    pMsg->ExtraDataIndex = slot.size;
    fake_j2534::pop_front_locked(1);

    *pNumMsgs = 1;
    if (fake_j2534::knob_on("ECUIO_FAKE_READ_OVERFLOW")) {
        return ECUIO_PT_STATUS_BUFFER_OVERFLOW;
    }
    return STATUS_NOERROR;
}
