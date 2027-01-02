
#ifndef ECUIO_TESTS_FAKE_ELM327_KNOBS_H
#define ECUIO_TESTS_FAKE_ELM327_KNOBS_H

#include <cstdint>

namespace fake_elm327 {
struct knobs {
    bool plain = false;
    const char* version = "ELM327 v1.4b";
    bool reset_ok = false;
    const char* refuse = nullptr;
    bool no_data = false;
    bool can_error = false;
    bool silent = false;
    const char* silent_on = nullptr;
    const char* no_data_on = nullptr;
    const char* unwritten_on = nullptr;
    bool pending = false;
    uint32_t pending_count = 1;
    uint32_t pending_gap_ms = 0;
    bool pending_counted = false;
    uint32_t reply_delay_ms = 0;
    uint32_t read_delay_ms = 0;
    bool read_answers_past_st = false;
    bool late_waits_for_window = false;
    uint32_t read_slow_reads = 0;
    uint32_t read_no_data = 0;
    uint32_t read_no_data_at = 0;
    bool input_stops = false;
    const char* stopped_once = nullptr;
    long unsupported_nrc = -1;
    uint8_t pp2a = 0x04;
    bool pp2a_on = false;
    bool dropped = false;
    bool hung = false;
    bool stale_banner = false;
    uint32_t cut_gap_ms = 0;
    int longer_pid = -1;
    uint32_t multi_frame_prompt_ms_before_fw_1_1_12_447 = 0;
    const char* banner_in_reply = nullptr;
    const char* reset_on = nullptr;
    const char* chatter_on = nullptr;
    const char* buffer_full_on = nullptr;
    const char* banner_after = nullptr;
    const char* banner_cut_after = nullptr;
    const char* other_ff_on = nullptr;
    uint32_t other_ff_rx = 0;
    const char* stamp_on = nullptr;
    uint32_t late_cut_lines = 0;
    bool stop_resets = false;
    bool no_prompt = false;
    const char* vbatt = nullptr;
    const char* vbatt_sag = nullptr;
    uint32_t vbatt_sag_at = 0;
    char bus = 0;
    uint8_t second = 0;
    char second_04 = '4';
    uint16_t second_after = 0;
    bool monitor_filler = false;
    bool monitor_cut = false;
};
} // namespace fake_elm327

#endif
