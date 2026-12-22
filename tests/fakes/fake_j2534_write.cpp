#include "fake_j2534_state.h"

namespace {

bool request_starts_with(const unsigned char* req, unsigned long n,
                         const char* hex)
{
    unsigned long at = 4;
    for (const char* s = hex; s[0] != '\0' && s[1] != '\0'; s += 2) {
        const char pair[3] = {s[0], s[1], '\0'};
        if (at >= n || req[at] != strtoul(pair, nullptr, 16)) {
            return false;
        }
        ++at;
    }
    return at > 4;
}

}

extern "C" __declspec(dllexport)
long __stdcall PassThruWriteMsgs(unsigned long ChannelID,
                                 PASSTHRU_MSG* pMsg,
                                 unsigned long* pNumMsgs,
                                 unsigned long Timeout)
{
    (void)ChannelID; (void)Timeout;
    if (pMsg == nullptr || pNumMsgs == nullptr) {
        return STATUS_FAILED;
    }

    {
        const unsigned long nth = ++fake_j2534::g_writes_since_connect;
        char wb[32] = {};
        char from[32] = {};
        const bool due = !fake_j2534::read_knob("ECUIO_FAKE_WRITE_STATUS_FROM",
                                                from, sizeof(from)) ||
                         nth >= strtoul(from, nullptr, 0);
        if (due &&
            fake_j2534::read_knob("ECUIO_FAKE_WRITE_STATUS", wb, sizeof(wb))) {
            const long code = strtol(wb, nullptr, 0);
            if (code != 0) {
                return code;
            }
        }
    }

    if (fake_j2534::knob_on("ECUIO_FAKE_WRITE_ZERO_COUNT")) {
        *pNumMsgs = 0;
        return STATUS_NOERROR;
    }

    if (*pNumMsgs != 1) {
        return STATUS_FAILED;
    }

    unsigned long n = pMsg->DataSize;
    if (n > ECUIO_PT_WRITE_LONG_MAX) {
        return STATUS_FAILED;
    }
    if (n < 4 && !fake_j2534::knob_on("ECUIO_FAKE_LENIENT_WRITE")) {
        return 0x0A;
    }

    const bool vx = fake_j2534::knob_on("ECUIO_FAKE_VX");
    const bool no_ack = vx && fake_j2534::knob_on("ECUIO_FAKE_NO_ACK");
    unsigned long reply_delay_ms = fake_j2534::knob_ms(
        "ECUIO_FAKE_REPLY_DELAY_MS", vx ? fake_j2534::kVxReplyDelayMs : 0);
    const unsigned long long_delay_ms =
        fake_j2534::knob_ms("ECUIO_FAKE_LONG_REPLY_DELAY_MS", 0);
    bool pending_first = fake_j2534::knob_on("ECUIO_FAKE_PENDING");
    char slow_until[32] = {};
    const bool slow_gated = fake_j2534::read_knob(
        "ECUIO_FAKE_SLOW_UNTIL", slow_until, sizeof(slow_until));
    unsigned long slow_nth = 1;
    if (char* nth = strchr(slow_until, ':')) {
        *nth++ = '\0';
        slow_nth = strtoul(nth, nullptr, 10);
    }
    const bool clear_asked =
        (n == 5 && pMsg->Data[4] == 0x04) || (n == 8 && pMsg->Data[4] == 0x14);
    const unsigned long clear_delay_ms =
        clear_asked ? fake_j2534::knob_ms("ECUIO_FAKE_CLEAR_DELAY_MS", 0) : 0;
    const bool clear_pending =
        clear_asked && fake_j2534::knob_on("ECUIO_FAKE_CLEAR_PENDING");
    const bool lose = fake_j2534::knob_on("ECUIO_FAKE_LOST_UNDER_SEGMENTS");
    long held_service = -1;
    {
        char hb[32] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_HELD_SERVICE", hb, sizeof(hb))) {
            held_service = strtol(hb, nullptr, 16);
        }
    }
    long unsupported_nrc = -1;
    {
        char nb[32] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_UNSUPPORTED_NRC", nb, sizeof(nb))) {
            unsupported_nrc = strtol(nb, nullptr, 0);
        }
    }
    {
        char nb[32] = {};
        fake_ecu::diagnostics().clear_nrc =
            fake_j2534::read_knob("ECUIO_FAKE_CLEAR_NRC", nb, sizeof(nb))
                ? static_cast<int>(strtol(nb, nullptr, 0))
                : 0;
        fake_ecu::module_codes_mode() = static_cast<int>(
            fake_j2534::read_knob("ECUIO_FAKE_MODULE_CODES", nb, sizeof(nb))
                ? fake_ecu::codes_mode_of(nb)
                : fake_ecu::CodesMode::normal);
        fake_ecu::diagnostics().engine_off =
            fake_j2534::read_knob("ECUIO_FAKE_ENGINE_OFF", nb, sizeof(nb)) &&
            strtol(nb, nullptr, 0) != 0;
        fake_ecu::diagnostics().speed_kmh =
            fake_j2534::read_knob("ECUIO_FAKE_SPEED_KMH", nb, sizeof(nb))
                ? static_cast<int>(strtol(nb, nullptr, 0))
                : -1;
        fake_ecu::pack_first_only() =
            fake_j2534::read_knob("ECUIO_FAKE_PACK_FIRST_ONLY", nb,
                                  sizeof(nb)) &&
            strtol(nb, nullptr, 0) != 0;
        fake_ecu::vin_withheld() = fake_j2534::knob_on("ECUIO_FAKE_NO_VIN");
    }
    {
        char list[128] = {};
        uint32_t words[8] = {};
        if (fake_j2534::read_knob("ECUIO_FAKE_WITHHELD_PIDS", list,
                                  sizeof(list))) {
            for (const char* s = list; *s != '\0';) {
                char* end = nullptr;
                const unsigned long pid = strtoul(s, &end, 16);
                if (end == s) {
                    ++s;
                    continue;
                }
                if (pid <= 0xFF) {
                    words[pid / 32] |= 1u << (pid % 32);
                }
                s = end;
            }
        }
        for (unsigned i = 0; i < 8; ++i) {
            fake_ecu::withheld_pids()[i] = words[i];
        }
    }
    {
        char spec[2048] = {};
        if (!fake_j2534::read_knob("ECUIO_FAKE_MODULE_DIDS", spec,
                                   sizeof(spec)) ||
            !fake_ecu::set_module_dids(spec)) {
            fake_ecu::set_module_dids(nullptr);
        }
        char absent[32] = {};
        fake_ecu::absent_ecu().store(
            fake_j2534::read_knob("ECUIO_FAKE_ABSENT_ECU", absent,
                                  sizeof(absent))
                ? static_cast<uint32_t>(strtoul(absent, nullptr, 16))
                : 0u,
            std::memory_order_release);
        char code[32] = {};
        fake_ecu::session_nrc() =
            fake_j2534::read_knob("ECUIO_FAKE_SESSION_NRC", code, sizeof(code))
                ? static_cast<unsigned>(strtol(code, nullptr, 0))
                : 0u;
        fake_ecu::security_strict() =
            fake_j2534::knob_on("ECUIO_FAKE_SECURITY_STRICT");
        char mem[128];
        (void)fake_ecu::set_memory_faults(
            fake_j2534::read_knob("ECUIO_FAKE_MEM", mem, sizeof(mem))
                ? mem
                : nullptr);
        char kernel[64];
        (void)fake_ecu::set_kernel(
            fake_j2534::read_knob("ECUIO_FAKE_KERNEL", kernel, sizeof(kernel))
                ? kernel
                : nullptr);
        char flash[64];
        (void)fake_ecu::set_flash(
            fake_j2534::read_knob("ECUIO_FAKE_FLASH", flash, sizeof(flash))
                ? flash
                : nullptr);
        char kept[512];
        char corrupt[16];
        char readback[16];
        fake_ecu::set_flash_memory(
            fake_j2534::read_knob("ECUIO_FAKE_FLASH_MEMORY", kept, sizeof(kept))
                ? kept
                : nullptr,
            fake_j2534::read_knob("ECUIO_FAKE_FLASH_CORRUPT", corrupt,
                                  sizeof(corrupt))
                ? corrupt
                : "",
            fake_j2534::read_knob("ECUIO_FAKE_FLASH_READBACK", readback,
                                  sizeof(readback)) &&
                strcmp(readback, "silent") == 0);
    }

    std::unique_lock<std::mutex> lk(fake_j2534::g_lock);

    if (slow_gated && fake_j2534::g_slow_over) {
        reply_delay_ms = vx ? fake_j2534::kVxReplyDelayMs : 0;
        pending_first = false;
    } else if (slow_gated && request_starts_with(pMsg->Data, n, slow_until) &&
               ++fake_j2534::g_slow_ends_seen >= slow_nth) {
        fake_j2534::g_slow_over = true;
    }

    if (no_ack && fake_j2534::g_unacked >= fake_j2534::kVxUnackedDepth) {
        lk.unlock();
        Sleep(fake_j2534::kVxRefusedWriteMs);
        lk.lock();
        fake_j2534::enqueue_rx_locked(
            pMsg->Data, n, fake_j2534::vendor_stamp(fake_j2534::now_us()),
            fake_j2534::kVxRefusedEcho);
        return STATUS_FAILED;
    }

    if (fake_control::Page* page = fake_control::attach()) {
        fake_control::record_write(
            page, pMsg->Data, n, pMsg->TxFlags,
            static_cast<uint32_t>(fake_j2534::now_us() & 0xFFFFFFFFLL));
    }

    const long long written_us = fake_j2534::written_at_us();
    if (vx && n > 0) {
        fake_j2534::enqueue_rx_locked(pMsg->Data, (n < 4) ? n : 4,
                                      fake_j2534::vendor_stamp(written_us),
                                      fake_j2534::kVxIndication);
    }
    if (no_ack) {
        fake_j2534::g_unacked++;
        return STATUS_NOERROR;
    }

    if (n > 0) {
        const unsigned char* req = pMsg->Data;
        unsigned char echo[ECUIO_PT_MSG_DATA_SIZE];
        unsigned long echo_len;

        const bool has_filter = (fake_j2534::g_last_filter.filter_id != 0)
                                 && (n >= 4);
        const bool request =
            has_filter &&
            ((n == 6 && (req[4] == 0x01 || req[4] == 0x09 || req[4] == 0x10 ||
                         req[4] == 0x11 || req[4] == 0x3E)) ||
             (n >= 7 && n <= 11 && req[4] == 0x01) ||
             (n == 7 && (req[4] == 0x02 || req[4] == 0x19)) ||
             (n >= 7 && n <= 17 && (n & 1u) == 1u && req[4] == 0x22) ||
             (n >= 5 && (req[4] == 0x27 || req[4] == 0x23 || req[4] == 0x31 ||
                         (req[4] >= 0x34 && req[4] <= 0x37))) ||
             (n == 5 && (req[4] == 0x03 || req[4] == 0x04 || req[4] == 0x07 ||
                         req[4] == 0x0A)));

        const long long reset_ms = static_cast<long long>(
            fake_j2534::knob_ms("ECUIO_FAKE_RESET_SILENT_MS", 0));
        if (request && reset_ms > 0 && req[4] == 0x11) {
            fake_j2534::g_reset_at_us = written_us;
        }
        if (request && fake_j2534::g_reset_at_us >= 0 &&
            written_us - fake_j2534::g_reset_at_us < 1000LL * reset_ms) {
            return STATUS_NOERROR;
        }
        if (request && n == 6 && req[4] == 0x10 && req[5] == 0x01) {
            const unsigned long off_ms =
                fake_j2534::knob_ms("ECUIO_FAKE_KEY_OFF_MS", 0);
            if (off_ms > 0) {
                if (fake_j2534::g_keyoff_from_us < 0) {
                    fake_j2534::g_keyoff_from_us = written_us;
                }
                if (written_us - fake_j2534::g_keyoff_from_us >=
                    1000LL * static_cast<long long>(off_ms)) {
                    return STATUS_NOERROR;
                }
            }
        }
        if (request && req[4] == held_service) {
            unsigned char pending[7];
            unsigned long pending_len = 0;
            fake_j2534::build_negative(req, 0x78, pending, &pending_len);
            fake_j2534::enqueue_rx_locked(pending, pending_len,
                                          fake_j2534::vendor_stamp(written_us),
                                          0, written_us);
            return STATUS_NOERROR;
        }
        if (request) {
            if (!fake_j2534::build_obd2_response(req, n, unsupported_nrc,
                                                 echo, &echo_len)) {
                return STATUS_NOERROR;
            }
            if (pending_first) {
                unsigned char pending[7];
                unsigned long pending_len = 0;
                fake_j2534::build_negative(req, 0x78, pending, &pending_len);
                fake_j2534::enqueue_rx_locked(
                    pending, pending_len,
                    fake_j2534::vendor_stamp(written_us), 0, written_us);
            }
        } else if (has_filter) {
            memcpy(echo, fake_j2534::g_last_filter.pattern, 4);
            memcpy(echo + 4, req + 4, n - 4);
            echo[4] = static_cast<unsigned char>(req[4] + 0x40);
            echo_len = 4 + (n - 4);
        } else {
            memcpy(echo, req, n);
            echo[0] = static_cast<unsigned char>(req[0] + 0x40);
            echo_len = n;
        }

        if (n == 8 && req[4] == 0x14 && has_filter &&
            memcmp(req, fake_j2534::g_last_filter.flow_control, 4) == 0 &&
            fake_ecu::diagnostics().clear_nrc == 0) {
            fake_ecu::diagnostics().module_cleared = true;
        }
        if (clear_pending) {
            unsigned char pending[7];
            unsigned long pending_len = 0;
            fake_j2534::build_negative(req, 0x78, pending, &pending_len);
            fake_j2534::enqueue_rx_locked(pending, pending_len,
                                          fake_j2534::vendor_stamp(written_us),
                                          0, written_us);
        }
        const unsigned long delay_ms = reply_delay_ms + clear_delay_ms +
                                       (echo_len > 4 + 7 ? long_delay_ms : 0);
        const long long arrives_us =
            written_us + 1000LL * static_cast<long long>(delay_ms);
        static unsigned long resp_ts = 0x1000;
        resp_ts += 1;
        const uint32_t lost = fake_j2534::enqueue_reply_locked(
            echo, echo_len, vx ? fake_j2534::vendor_stamp(arrives_us) : resp_ts,
            written_us + 1000LL * static_cast<long long>(reply_delay_ms),
            arrives_us, lose);
        fake_control::Page* page = fake_control::attach();
        if (lost > 0 && page != nullptr) {
            fake_control::count_lost(page, lost);
        }
    }

    return STATUS_NOERROR;
}
