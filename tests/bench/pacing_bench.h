#ifndef ECUIO_TESTS_PACING_BENCH_H
#define ECUIO_TESTS_PACING_BENCH_H

#include "log/summary_lines.h"

#include "transports/elm327_protocol.h"
#include "isotp.h"
#include "transports/j2534_hold.h"
#include "request/request_engine.h"
#include "request/request_setup.h"
#include "request/request_turns.h"
#include "session.h"
#include "sim/sim_timing.h"

#include "ecuio/core.h"
#include "ecuio/sim.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <queue>
#include <string>
#include <utility>
#include <vector>

namespace pacing {
using ecuio_sim_timing::inverse_normal;
using ecuio_sim_timing::sim_timing;
using ecuio_sim_timing::sim_timing_draw;
using ecuio_sim_timing::sim_timing_rng;

enum class adapter { j2534, socketcan, elm327 };

struct adapter_model {
    adapter kind = adapter::j2534;
    int64_t write_us = 600;
    int64_t write_busy_us = 2500;
    int64_t deliver_us = 480;
    int64_t deliver_p99_us = 8000;
    bool hold = true;
    bool lost_under_segments = false;
    int64_t fc_turn_us = 170;
    int64_t echo_us = 100;
    int64_t link_us = 7000;
    int64_t char_us = 50;
    int64_t command_us = 500;
    int64_t wait_us = 20000;
    int64_t st_us = 100000;
    int64_t late_prompt_us_before_fw_1_1_12_447 = 0;
    int64_t wake_late_us = 0;
    int64_t slow_us = 0;
    uint32_t slow_per_mille = 0;
    uint32_t slow_idle_per_mille = 0;
    int64_t idle_us = 5000;
};

inline adapter_model elm327_bluetooth()
{
    adapter_model m;
    m.kind = adapter::elm327;
    m.link_us = 1000;
    m.char_us = 87;
    m.command_us = 2000;
    m.wait_us = 55000;
    m.wake_late_us = 600;
    m.slow_us = 25000;
    m.slow_per_mille = 24;
    m.slow_idle_per_mille = 100;
    return m;
}
inline adapter_model vx_elm_mode()
{
    adapter_model m;
    m.kind = adapter::elm327;
    m.link_us = 250;
    m.char_us = 10;
    m.command_us = 450;
    return m;
}

inline sim_timing car_idle()
{
    sim_timing t;
    t.p50_us = 3460;
    t.p99_us = 10930;
    t.fc_us = 4800;
    t.cf_us = 5300;
    return t;
}

inline sim_timing car_1118()
{
    sim_timing t = car_idle();
    t.p50_us = 3800;
    t.p99_us = 12500;
    return t;
}

struct bench_config {
    std::string profile = "obd2";
    std::string sim_keys;
    request_params params;
    adapter_model model;
    sim_timing timing;
    std::vector<uint16_t> picks;
    std::vector<uint8_t> supported;
    std::vector<uint8_t> one_byte;
    int64_t seconds = 70;
    int64_t settle_s = 0;
    std::vector<uint32_t> channel_order;
    std::vector<std::pair<uint32_t, sim_timing>> module_timing;
};

struct bench_result {
    cli::SummaryTally tally{nullptr};
    std::vector<int64_t> sent_us;
    std::vector<uint32_t> sent_chan;
    std::vector<uint8_t> sent_sid;
    std::vector<ecuio_channel_support_t> support;
    uint64_t timeouts = 0;
    uint64_t cuts = 0;
    uint64_t headers = 0;
    uint64_t lost = 0;
    std::vector<int64_t> pack_prompt_us;
    std::vector<uint64_t> asked;
    std::vector<uint64_t> answered;

    double requests_per_s() const
    {
        const int64_t from = static_cast<int64_t>(tally.from_us());
        const int64_t to = static_cast<int64_t>(tally.to_us());
        const auto n =
            std::count_if(sent_us.begin(), sent_us.end(),
                          [&](int64_t t) { return t >= from && t <= to; });
        return to > from ? static_cast<double>(n) * 1e6 / (to - from) : 0.0;
    }
    double values_per_s() const
    {
        const uint64_t span = tally.to_us() - tally.from_us();
        return span > 0 ? static_cast<double>(tally.window_values()) * 1e6 /
                              static_cast<double>(span)
                        : 0.0;
    }
};

inline constexpr int64_t kFrameUs = 240;

inline void cut_records(std::vector<uint8_t>& data,
                        const std::vector<uint8_t>& one_byte)
{
    if (one_byte.empty() || data.size() < 3 || data[0] != 0x41) {
        return;
    }
    std::vector<uint8_t> out{0x41};
    size_t at = 1;
    while (at < data.size()) {
        const uint8_t pid = data[at];
        const size_t bytes = ECUIO_OBD2_PID_BYTES[pid];
        if (bytes == 0 || at + 1 + bytes > data.size()) {
            return;
        }
        const bool cut = std::find(one_byte.begin(), one_byte.end(), pid) !=
                         one_byte.end();
        out.insert(out.end(), data.begin() + at,
                   data.begin() + at + 1 + (cut ? 1 : bytes));
        at += 1 + bytes;
    }
    data = std::move(out);
}

inline void filter_bitmap(uint8_t* data, uint32_t len,
                          const std::vector<uint8_t>& supported)
{
    if (len < 6 || data[0] != 0x41 || data[1] % 0x20 != 0) {
        return;
    }
    const uint32_t base = data[1];
    uint8_t bits[4] = {};
    bool beyond = false;
    for (uint8_t pid : supported) {
        if (pid > base && pid <= base + 0x20) {
            const uint32_t k = pid - base - 1;
            bits[k / 8] |= static_cast<uint8_t>(0x80u >> (k % 8));
        }
        beyond = beyond || pid > base + 0x20;
    }
    if (beyond) {
        bits[3] |= 0x01;
    }
    std::memcpy(data + 2, bits, 4);
}

inline std::vector<uint8_t> test_car_pids()
{
    std::vector<uint8_t> pids;
    const uint8_t bitmaps[6][4] = {
        {0xFE, 0x7F, 0xA8, 0x13}, {0xA0, 0x17, 0xF0, 0x11},
        {0xFE, 0xD0, 0x8C, 0x81}, {0x63, 0x08, 0x00, 0x01},
        {0x00, 0x04, 0x00, 0x0D}, {0x04, 0x00, 0x00, 0x00}};
    for (uint32_t b = 0; b < 6; ++b) {
        for (uint32_t k = 0; k < 32; ++k) {
            if (bitmaps[b][k / 8] & (0x80u >> (k % 8))) {
                pids.push_back(static_cast<uint8_t>(b * 0x20 + k + 1));
            }
        }
    }
    return pids;
}

inline void order_channels(std::vector<uint32_t>& rx_ids,
                           std::vector<uint32_t>& tx_ids,
                           const std::vector<uint32_t>& order)
{
    size_t at = 0;
    for (uint32_t rx : order) {
        for (size_t k = at; k < rx_ids.size(); ++k) {
            if (rx_ids[k] == rx) {
                std::rotate(rx_ids.begin() + at, rx_ids.begin() + k,
                            rx_ids.begin() + k + 1);
                std::rotate(tx_ids.begin() + at, tx_ids.begin() + k,
                            tx_ids.begin() + k + 1);
                ++at;
                break;
            }
        }
    }
}

class bench
{
public:
    explicit bench(const bench_config& cfg) : m_cfg(cfg) {}
    ~bench()
    {
        ecuio_sim_destroy(m_sim);
        ecuio_session_destroy(m_session);
    }
    bench(const bench&) = delete;
    bench& operator=(const bench&) = delete;

    bool open(std::string* why);
    bench_result run();

private:
    enum kind { look, request, reply_frame, tester_fc, echo, deliver, prompt };
    struct event {
        int64_t at;
        uint64_t seq;
        kind what;
        uint32_t slot;
        bool operator>(const event& o) const
        {
            return at != o.at ? at > o.at : seq > o.seq;
        }
    };
    struct flight {
        uint32_t chan = 0;
        uint32_t can_id = 0;
        std::vector<uint8_t> data;
        uint32_t frames = 0;
        uint32_t next = 0;
        int64_t last_start = 0;
        int32_t row = 0;
        int64_t line_at = 0;
        bool cut = false;
    };
    struct command {
        bool out = false;
        int64_t at = 0;
        uint32_t chan = 0;
        int32_t row = 0;
        uint8_t count = 0;
        uint32_t lines = 0;
        bool pack = false;
        bool did_ask = false;
        uint16_t did = 0;
        uint8_t pid = 0;
        bool prompted = false;
        bool cut = false;
        bool pending = false;
        uint32_t frames_left = 0;
    };

    int64_t deliver_delay()
    {
        const adapter_model& m = m_cfg.model;
        if (m.deliver_p99_us <= m.deliver_us) {
            return m.deliver_us;
        }
        sim_timing t;
        t.p50_us = m.deliver_us;
        t.p99_us = m.deliver_p99_us;
        return sim_timing_draw(t, m_host_rng);
    }
    void at(int64_t t, kind what, uint32_t slot = 0)
    {
        m_events.push(event{t, m_seq++, what, slot});
    }
    void look_at(int64_t t)
    {
        if (t < m_look) {
            m_look = t;
            at(t, look);
        }
    }
    int64_t on_bus(const event& ev)
    {
        if (ev.at < m_bus_free) {
            at(m_bus_free, ev.what, ev.slot);
            return -1;
        }
        m_bus_free = ev.at + kFrameUs;
        return m_bus_free;
    }

    int64_t slow_link(int64_t now)
    {
        const adapter_model& m = m_cfg.model;
        const uint32_t share = now - m_prompt_at >= m.idle_us
                                   ? m.slow_idle_per_mille
                                   : m.slow_per_mille;
        return m_host_rng() % 1000 < share ? m.slow_us : 0;
    }
    void look_j2534(int64_t now);
    void look_socketcan(int64_t now);
    void look_elm327(int64_t now);
    void ask_elm327(uint32_t c, int32_t r, int64_t now);
    void line_elm327(uint32_t slot, int64_t end);
    void prompt_at(int64_t from_adapter, uint32_t chars);
    void on_prompt(const event& ev);
    void send(uint32_t c, int32_t r, int64_t now);
    void on_request(const event& ev);
    void on_reply_frame(const event& ev);
    void on_deliver(const event& ev);
    void schedule_look(int64_t now);
    bool lost_under_segments(uint32_t can_id) const
    {
        return m_cfg.model.kind == adapter::j2534 &&
               m_cfg.model.lost_under_segments &&
               std::any_of(m_segments.begin(), m_segments.end(),
                           [can_id](uint32_t id) { return id != can_id; });
    }

    bench_config m_cfg;
    ecuio_session_t* m_session = nullptr;
    std::vector<uint32_t> m_rx;
    std::vector<uint32_t> m_tx;
    ecuio_sim_t* m_sim = nullptr;
    std::unique_ptr<ecuio_request_engine> m_engine;
    j2534_hold m_hold;
    std::vector<std::mt19937_64> m_rng;
    std::vector<sim_timing> m_timing;
    std::mt19937_64 m_host_rng;
    std::priority_queue<event, std::vector<event>, std::greater<event>>
        m_events;
    std::vector<flight> m_flights;
    bench_result m_result;
    uint64_t m_seq = 0;
    int64_t m_settled_us = 0;
    int64_t m_look = INT64_MAX;
    int64_t m_bus_free = 0;
    int64_t m_adapter_free = 0;
    int64_t m_prompt_at = 0;
    std::vector<uint32_t> m_segments;
    bool m_echo_pending = false;
    uint32_t m_next_chan = 0;
    ecuio_engine_turns m_turns;
    elm327_one_frame_pids m_one_frame;
    std::unique_ptr<elm327_long_dids> m_long_dids =
        std::make_unique<elm327_long_dids>();
    uint32_t m_header_tx = 0;
    bool m_header_set = false;
    int64_t m_line_free = 0;
    int64_t m_hold_until[ECUIO_MAX_CHANNELS] = {};
    command m_cmd;
};

inline bool bench::open(std::string* why)
{
    const std::string uri = "mock://pacing?profile=" + m_cfg.profile;
    if (ecuio_session_create(uri.c_str(), &m_session) != ECUIO_OK) {
        *why = std::string("session: ") + ecuio_last_error_detail();
        return false;
    }
    const ecuio_signal_set_t* set = ecuio_session_signal_set(m_session);
    m_rx = m_session->module_rx;
    m_tx = m_session->module_tx;
    order_channels(m_rx, m_tx, m_cfg.channel_order);
    m_engine = std::make_unique<ecuio_request_engine>();
    bool probe = false;
    bool identify = false;
    if (ecuio_build_requests(m_session, set, m_cfg.params, m_rx.data(),
                             m_tx.data(), static_cast<uint32_t>(m_rx.size()),
                             m_engine.get(), &probe, &identify) != ECUIO_OK) {
        *why = std::string("requests: ") + ecuio_last_error_detail();
        return false;
    }
    if (m_engine->gap_us == ECUIO_ENGINE_GAP_US && m_cfg.params.gap_us < 0 &&
        m_cfg.model.kind == adapter::j2534) {
        m_engine->gap_us = 5000;
    }
    if (m_engine->pack && m_engine->pack_frames == 0 &&
        m_cfg.model.kind == adapter::j2534) {
        m_engine->pack_frames = 2;
    }
    if (probe) {
        ecuio_engine_probe(m_engine.get());
    }
    if (!m_cfg.picks.empty() &&
        ecuio_session_set_focus(m_session, m_cfg.picks.data(),
                                static_cast<uint32_t>(m_cfg.picks.size())) !=
            ECUIO_OK) {
        *why = std::string("focus: ") + ecuio_last_error_detail();
        return false;
    }
    ecuio_focus_seen seen;
    ecuio_take_focus(m_session, m_engine.get(), seen);
    std::string sim_uri = "mock://pacing?values=canned";
    if (!m_cfg.sim_keys.empty()) {
        sim_uri += "&" + m_cfg.sim_keys;
    } else if (m_cfg.profile != "obd2") {
        sim_uri += "&profile=" + m_cfg.profile;
    }
    if (ecuio_sim_create_unbound(sim_uri.c_str(), 0, &m_sim) != ECUIO_OK) {
        *why = std::string("sim: ") + ecuio_last_error_detail();
        return false;
    }
    for (uint32_t c = 0; c < m_engine->chan_count; ++c) {
        m_rng.push_back(sim_timing_rng(m_cfg.timing.seed, m_rx[c]));
        m_timing.push_back(m_cfg.timing);
        for (const auto& [rx, t] : m_cfg.module_timing) {
            if (rx == m_rx[c]) {
                m_timing.back() = t;
            }
        }
    }
    m_host_rng = sim_timing_rng(m_cfg.timing.seed, 0);
    m_result.tally = cli::SummaryTally(set, m_cfg.picks);
    m_result.asked.assign(m_engine->chan_count, 0);
    m_result.answered.assign(m_engine->chan_count, 0);
    elm327_one_frame_pids_for(set, &m_one_frame);
    return true;
}

inline bench_result bench::run()
{
    const int64_t start = 1000000;
    const int64_t end = start + m_cfg.seconds * 1000000;
    m_settled_us = start + m_cfg.settle_s * 1000000;
    look_at(start);
    while (!m_events.empty() && m_events.top().at <= end) {
        const event ev = m_events.top();
        m_events.pop();
        switch (ev.what) {
        case look:
            if (ev.at == m_look) {
                m_look = INT64_MAX;
                if (m_cfg.model.kind == adapter::j2534) {
                    look_j2534(ev.at);
                } else if (m_cfg.model.kind == adapter::socketcan) {
                    look_socketcan(ev.at);
                } else {
                    look_elm327(ev.at);
                }
            }
            break;
        case prompt:
            on_prompt(ev);
            break;
        case request:
        case tester_fc:
            on_request(ev);
            break;
        case reply_frame:
            on_reply_frame(ev);
            break;
        case echo: {
            const flight& f = m_flights[ev.slot];
            ecuio_engine_sent(m_engine.get(), f.chan, f.row, true, ev.at);
            m_echo_pending = false;
            look_at(ev.at);
            break;
        }
        case deliver:
            on_deliver(ev);
            break;
        }
    }
    for (uint32_t c = 0; c < m_engine->chan_count; ++c) {
        uint32_t published = m_engine->chans[c].generation + 1;
        ecuio_publish_support(m_session, *m_engine, c, m_rx[c], published);
        ecuio_channel_support_t s{};
        (void)ecuio_session_get_channel_support(m_session, c, &s);
        m_result.support.push_back(s);
    }
    return std::move(m_result);
}

inline void bench::look_j2534(int64_t now)
{
    ecuio_request_engine* e = m_engine.get();
    m_hold.on = m_cfg.model.hold;
    j2534_hold_pass(
        m_hold, e, now, [this](uint32_t) { ++m_result.timeouts; },
        [this, e, &now](uint32_t c, int32_t r) {
            const int64_t started = now;
            const adapter_model& m = m_cfg.model;
            now = std::max(now, m_adapter_free) + m.write_us;
            m_adapter_free =
                now - m.write_us + std::max(m.write_us, m.write_busy_us);
            send(c, r, now);
            ecuio_engine_sent(e, c, r, true, now, started);
        });
    schedule_look(now);
}

inline void bench::look_socketcan(int64_t now)
{
    ecuio_request_engine* e = m_engine.get();
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (ecuio_engine_expire(e, c, now)) {
            ++m_result.timeouts;
        }
    }
    for (uint32_t k = 0; k < e->chan_count && !m_echo_pending; ++k) {
        const uint32_t c = (m_next_chan + k) % e->chan_count;
        const int32_t r = ecuio_engine_due(e, c, now);
        if (r != ECUIO_ENGINE_NONE) {
            m_next_chan = (c + 1) % e->chan_count;
            m_echo_pending = true;
            send(c, r, now);
        }
    }
    schedule_look(now);
}

inline void bench::schedule_look(int64_t now)
{
    const int64_t next =
        m_cfg.model.kind == adapter::j2534
            ? j2534_hold_next_event_us(m_hold, m_engine.get(), now)
            : ecuio_engine_next_event_us(m_engine.get(), now);
    if (next != INT64_MAX) {
        look_at(now + std::max<int64_t>(next, 1));
    }
}

inline void bench::send(uint32_t c, int32_t r, int64_t now)
{
    ecuio_request_engine* e = m_engine.get();
    const ecuio_request& q = ecuio_engine_request_of(e, c, r);
    uint32_t len = 0;
    const uint8_t* pdu = ecuio_engine_pdu_of(
        e->chans[c].talk, r == ECUIO_ENGINE_ONCE, q.bytes, q.len, &len);
    flight f;
    f.chan = c;
    f.can_id = m_tx[c];
    f.data.assign(pdu, pdu + len);
    f.row = r;
    m_flights.push_back(std::move(f));
    m_result.sent_us.push_back(now);
    m_result.sent_chan.push_back(c);
    m_result.sent_sid.push_back(len > 0 ? pdu[0] : 0);
    ++m_result.asked[c];
    at(now, request, static_cast<uint32_t>(m_flights.size() - 1));
}

inline void bench::on_request(const event& ev)
{
    const int64_t end = on_bus(ev);
    if (end < 0) {
        return;
    }
    if (ev.what == tester_fc) {
        flight& f = m_flights[ev.slot];
        at(end + m_cfg.timing.fc_us, reply_frame, ev.slot);
        f.last_start = end + m_cfg.timing.fc_us;
        return;
    }
    const flight req = m_flights[ev.slot];
    if (m_cfg.model.kind == adapter::socketcan) {
        at(end + m_cfg.model.echo_us, echo, ev.slot);
    }
    ecuio_sim_reply_t replies[ECUIO_SIM_MAX_REPLIES];
    uint32_t n = 0;
    if (ecuio_sim_ask(m_sim, req.can_id, req.data.data(),
                      static_cast<uint32_t>(req.data.size()), end, replies,
                      ECUIO_SIM_MAX_REPLIES, &n) != ECUIO_OK) {
        n = 0;
    }
    if (n == 0 && m_cfg.model.kind == adapter::elm327) {
        prompt_at(end + m_cfg.model.st_us, 10);
    }
    for (uint32_t i = 0; i < n && i < ECUIO_SIM_MAX_REPLIES; ++i) {
        flight f;
        f.chan = req.chan;
        f.can_id = replies[i].reply_id;
        f.data.assign(replies[i].data, replies[i].data + replies[i].length);
        if (req.data.size() == 2 && req.data[0] == 0x01 &&
            !m_cfg.supported.empty()) {
            filter_bitmap(f.data.data(), static_cast<uint32_t>(f.data.size()),
                          m_cfg.supported);
        }
        if (!req.data.empty() && req.data[0] == 0x01) {
            cut_records(f.data, m_cfg.one_byte);
        }
        f.frames = isotp_frames(static_cast<uint32_t>(f.data.size()));
        const int64_t delay =
            sim_timing_draw(m_timing[req.chan], m_rng[req.chan]);
        m_flights.push_back(std::move(f));
        at(end + delay + replies[i].delay_us, reply_frame,
           static_cast<uint32_t>(m_flights.size() - 1));
    }
}

inline void bench::on_reply_frame(const event& ev)
{
    const int64_t end = on_bus(ev);
    if (end < 0) {
        return;
    }
    flight& f = m_flights[ev.slot];
    const uint32_t k = f.next++;
    const bool elm = m_cfg.model.kind == adapter::elm327;
    if (elm) {
        line_elm327(ev.slot, end);
    }
    if (k > 0 && k + 1 < f.frames) {
        const int64_t start = end - kFrameUs;
        at(std::max(start + m_cfg.timing.cf_us, end), reply_frame, ev.slot);
    } else if (k == 0 && f.frames > 1) {
        if (lost_under_segments(f.can_id)) {
            ++m_result.lost;
            return;
        }
        if (m_cfg.model.kind == adapter::j2534) {
            m_segments.push_back(f.can_id);
        }
        at(end + m_cfg.model.fc_turn_us, tester_fc, ev.slot);
    } else if (!elm) {
        const auto open =
            std::find(m_segments.begin(), m_segments.end(), f.can_id);
        if (f.frames > 1 && open != m_segments.end()) {
            m_segments.erase(open);
        } else if (f.frames == 1 && lost_under_segments(f.can_id)) {
            ++m_result.lost;
            return;
        }
        at(end + deliver_delay(), deliver, ev.slot);
    } else if (!f.cut) {
        at(f.line_at, deliver, ev.slot);
    }
}

inline void bench::on_deliver(const event& ev)
{
    const flight& f = m_flights[ev.slot];
    uint32_t c = 0;
    while (c < m_engine->chan_count && m_rx[c] != f.can_id) {
        ++c;
    }
    if (c < m_engine->chan_count) {
        (void)ecuio_engine_on_frame(m_engine.get(), c, f.data.data(),
                                    static_cast<uint16_t>(f.data.size()), ev.at,
                                    nullptr);
        j2534_hold_answered(m_hold, m_engine.get(), c);
        ++m_result.answered[c];
    }
    ecuio_frame_t frame;
    std::memset(&frame, 0, sizeof frame);
    frame.timestamp_us = static_cast<uint64_t>(ev.at);
    frame.arbitration_id = f.can_id;
    frame.data_length = static_cast<uint16_t>(
        std::min<size_t>(f.data.size(), sizeof frame.data));
    std::memcpy(frame.data, f.data.data(), frame.data_length);
    const uint32_t count = m_session->decoder.decode(&frame);
    if (ev.at >= m_settled_us) {
        m_result.tally.on_frame();
    }
    if (count > 0 && ev.at >= m_settled_us) {
        ecuio_value_batch_t batch{};
        batch.timestamp_us = frame.timestamp_us;
        batch.arbitration_id = frame.arbitration_id;
        batch.count = count;
        batch.values = m_session->decoder.values.data();
        m_result.tally.on_batch(batch);
    }
    if (m_cfg.model.kind != adapter::elm327) {
        look_at(ev.at);
    }
}

inline void bench::look_elm327(int64_t now)
{
    ecuio_request_engine* e = m_engine.get();
    if (m_cmd.out) {
        return;
    }
    uint32_t held = 0;
    int64_t held_left = INT64_MAX;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        if (ecuio_engine_expire(e, c, now)) {
            ++m_result.timeouts;
        }
        if (m_hold_until[c] > now) {
            held |= 1u << c;
            held_left = std::min(held_left, m_hold_until[c] - now);
        }
    }
    uint32_t c = 0;
    int64_t floor_us = 0;
    const int32_t r =
        ecuio_engine_take_turn(e, m_turns, held, now, &c, &floor_us);
    if (r != ECUIO_ENGINE_NONE) {
        ask_elm327(c, r, now);
        return;
    }
    int64_t next_us =
        floor_us > 0 ? floor_us : ecuio_engine_next_event_us(e, now);
    if (next_us == 0 && held_left != INT64_MAX) {
        next_us = held_left;
    }
    if (next_us == INT64_MAX) {
        look_at(now + 100000);
        return;
    }
    const int64_t ms = (next_us + 999) / 1000;
    look_at(now + std::min<int64_t>(std::max<int64_t>(ms, 1), 10) * 1000 +
            m_cfg.model.wake_late_us);
}

inline void bench::ask_elm327(uint32_t c, int32_t r, int64_t now)
{
    ecuio_request_engine* e = m_engine.get();
    const adapter_model& m = m_cfg.model;
    const uint32_t tx = m_tx[c];
    if (!m_header_set || m_header_tx != tx) {
        char cmds[2][24];
        const size_t n = elm327_format_header(tx, tx > 0x7FFu, cmds);
        for (size_t i = 0; i < n; ++i) {
            const auto chars = static_cast<int64_t>(std::strlen(cmds[i]) + 5);
            now += 2 * m.link_us + chars * m.char_us + m.command_us;
        }
        m_header_set = true;
        m_header_tx = tx;
        ++m_result.headers;
    }
    const ecuio_request& q = ecuio_engine_request_of(e, c, r);
    const bool talk = r == ECUIO_ENGINE_ONCE && e->chans[c].talk.out;
    uint32_t len = 0;
    const uint8_t* pdu =
        ecuio_engine_pdu_of(e->chans[c].talk, talk, q.bytes, q.len, &len);
    command k;
    k.out = true;
    k.at = now;
    k.chan = c;
    k.row = r;
    k.pack = r == ECUIO_ENGINE_PACK;
    k.count = k.pack ? elm327_pack_count(q.reply_len, tx)
              : talk ? uint8_t{0}
                     : elm327_response_count(q.bytes, q.len, tx, m_one_frame,
                                             *m_long_dids);
    k.did_ask = !k.pack && !talk && q.len == 3 && q.bytes[0] == 0x22;
    k.did = static_cast<uint16_t>((q.bytes[1] << 8) | q.bytes[2]);
    k.pid = q.bytes[1];
    char cmd[40];
    const size_t chars =
        elm327_format_request(pdu, len, k.count, cmd, sizeof cmd);
    ecuio_engine_sent(e, c, r, true, now);
    m_cmd = k;
    send(c, r,
         now + static_cast<int64_t>(chars) * m.char_us + m.link_us +
             m.command_us + slow_link(k.at));
}

inline void bench::line_elm327(uint32_t slot, int64_t end)
{
    flight& f = m_flights[slot];
    if (f.cut || !m_cmd.out || m_cmd.prompted) {
        f.cut = true;
        return;
    }
    const adapter_model& m = m_cfg.model;
    const int64_t chars = (f.can_id > 0x7FFu ? 8 : 3) + 16 + 1;
    m_line_free = std::max(end, m_line_free) + chars * m.char_us;
    f.line_at = m_line_free + m.link_us;
    ++m_cmd.lines;
    m_cmd.pending = m_cmd.pending || (f.data.size() == 3 && f.data[0] == 0x7F &&
                                      f.data[2] == 0x78);
    const bool last = f.next == f.frames;
    if (f.frames > 1 && m.late_prompt_us_before_fw_1_1_12_447 > 0) {
        if (last) {
            prompt_at(end + m.late_prompt_us_before_fw_1_1_12_447, 2);
        }
    } else if (m_cmd.count > 0 && m_cmd.lines == m_cmd.count) {
        if (!last) {
            f.cut = true;
            m_cmd.cut = true;
            m_cmd.frames_left = f.frames - f.next;
            ++m_result.cuts;
        }
        prompt_at(m_line_free, 2);
    } else if (last) {
        prompt_at(end + m.wait_us, 2);
    }
}

inline void bench::prompt_at(int64_t from_adapter, uint32_t chars)
{
    if (!m_cmd.out || m_cmd.prompted) {
        return;
    }
    m_cmd.prompted = true;
    m_line_free = std::max(from_adapter, m_line_free) +
                  static_cast<int64_t>(chars) * m_cfg.model.char_us;
    at(m_line_free + m_cfg.model.link_us, prompt);
}

inline void bench::on_prompt(const event& ev)
{
    const command q = m_cmd;
    m_cmd = command{};
    m_prompt_at = ev.at;
    if (q.pack) {
        m_result.pack_prompt_us.push_back(ev.at - q.at);
    }
    ecuio_request_engine* e = m_engine.get();
    if (q.cut) {
        const int64_t hold = int64_t{q.frames_left} * 10000 + 50000;
        m_hold_until[q.chan] = ev.at + std::min<int64_t>(hold, 1000000);
    }
    if ((q.cut || q.pending) && q.count > 0 && q.did_ask &&
        e->chans[q.chan].outstanding == q.row) {
        elm327_long_did_set(*m_long_dids, q.did);
        ecuio_engine_sent(e, q.chan, q.row, false, ev.at);
    } else if (q.cut && q.count > 0 && !q.pack && !q.did_ask) {
        elm327_one_frame_set(m_one_frame, q.pid, false);
    }
    look_at(ev.at);
}
} // namespace pacing

#endif
