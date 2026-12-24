
#pragma once

#include <gtest/gtest.h>

#include "ecuio/signals.h"
#include "ecuio/signal_sets.h"
#include "../../../core/src/request/request_engine.h"
#include "../../../core/src/diagnostics.h"
#include "../../../core/src/obd2_rates.h"
#include "../../../core/src/obd2_reply.h"
#include "../../../core/src/pid_support.h"
#include "../../../core/src/sim/sim_dids.h"
#include "../../../core/src/sim/sim_ecu.h"
#include "../../../core/src/uds_generic.h"
#include "../../../core/src/uri_query.h"
#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "ecuio/sim.h"
#include "../../fakes/fake_diagnostics.h"
#include "../../fakes/fake_ecus.h"
#include "../../temp_name.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <set>
#include <vector>

namespace {
inline ecuio_frame_t make_obd2_frame(const uint8_t* payload, uint8_t len)
{
    ecuio_frame_t f{};
    f.arbitration_id = ECUIO_OBD2_ECU_ARB_ID;
    memcpy(f.data, payload, len);
    f.data_length = len;
    return f;
}

inline int decode(const ecuio_signal_def_t* d, const ecuio_frame_t& f, double* v)
{
    return ecuio_decode_signal(d, f.data, f.data_length, v);
}

inline const ecuio_signal_def_t* find_def(const ecuio_signal_set_t* set, uint16_t id)
{
    for (uint32_t i = 0; i < set->count; ++i) {
        if (set->defs[i].id == id) return &set->defs[i];
    }
    return nullptr;
}

inline ecuio_signal_set_t set_of(const ecuio_signal_def_t* defs, uint32_t n)
{
    ecuio_signal_set_t s = {};
    s.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    s.count = n;
    s.defs = defs;
    return s;
}

inline void want_module(ecuio_request_engine* e, uint32_t c, uint8_t reasons)
{
    uint8_t r[ECUIO_MAX_CHANNELS] = {};
    for (uint32_t i = 0; i < e->chan_count; ++i) {
        r[i] = static_cast<uint8_t>(e->chans[i].reasons &
                                    ~ECUIO_ENGINE_REASON_VISIT);
    }
    r[c] = reasons;
    e->modules_taken = true;
    ecuio_engine_modules_apply(e, r, nullptr, 0);
}

inline void one_channel_of(ecuio_request_engine* e,
                    std::initializer_list<uint8_t> pids)
{
    ecuio_engine_init(e, 1);
    for (uint8_t pid : pids) {
        const uint8_t req[2] = {0x01, pid};
        ASSERT_EQ(ecuio_engine_add(e, 0, req, 2),
                  ecuio_engine_add_result::added);
    }
}

constexpr int64_t kMs = 1000;
} // namespace

namespace {
inline std::vector<uint8_t> rotation_of(ecuio_request_engine* e, int n)
{
    std::vector<uint8_t> sent;
    int64_t now = 0;
    for (int k = 0; k < n; ++k) {
        const int32_t r = ecuio_engine_due(e, 0, now);
        if (r < 0) {
            break;
        }
        sent.push_back(e->requests[r].bytes[1]);
        ecuio_engine_sent(e, 0, r, true, now);
        now += ECUIO_ENGINE_WAIT_US;
        (void)ecuio_engine_expire(e, 0, now);
    }
    return sent;
}
} // namespace

namespace {
inline void send_bitmap_request(ecuio_request_engine* e, uint32_t c, uint8_t pid,
                         int64_t now)
{
    const int32_t r = ecuio_engine_due(e, c, now);
    ASSERT_EQ(r, ECUIO_ENGINE_ONCE);
    const ecuio_request& q = ecuio_engine_request_of(e, c, r);
    ASSERT_EQ(q.len, 2u);
    ASSERT_EQ(q.bytes[0], 0x01u);
    ASSERT_EQ(q.bytes[1], pid);
    ecuio_engine_sent(e, c, r, true, now);
}

inline ecuio_reply answer_bitmap(ecuio_request_engine* e, uint32_t c, uint8_t pid,
                          uint32_t bits, int64_t now)
{
    const uint8_t reply[6] = {0x41, pid,
                              static_cast<uint8_t>(bits >> 24),
                              static_cast<uint8_t>(bits >> 16),
                              static_cast<uint8_t>(bits >> 8),
                              static_cast<uint8_t>(bits)};
    return ecuio_engine_on_frame(e, c, reply, sizeof(reply), now, nullptr);
}

inline uint8_t send_next(ecuio_request_engine* e, uint32_t c, int64_t now)
{
    const int32_t r = ecuio_engine_due(e, c, now);
    if (r < 0) {
        return 0xEE;
    }
    ecuio_engine_sent(e, c, r, true, now);
    return e->requests[r].bytes[1];
}

inline ecuio_reply answer_negative(ecuio_request_engine* e, uint32_t c,
                            uint8_t service, uint8_t nrc, int64_t now)
{
    const uint8_t reply[3] = {0x7F, service, nrc};
    return ecuio_engine_on_frame(e, c, reply, sizeof(reply), now, nullptr);
}

inline uint8_t send_any(ecuio_request_engine* e, uint32_t c, int64_t now)
{
    const int32_t r = ecuio_engine_due(e, c, now);
    if (r == ECUIO_ENGINE_NONE) {
        return 0xEE;
    }
    const uint8_t pid = ecuio_engine_request_of(e, c, r).bytes[1];
    ecuio_engine_sent(e, c, r, true, now);
    return pid;
}

inline void answer_labels(ecuio_request_engine* e, uint32_t c, int64_t& now,
                          uint8_t mask13 = 0x0F, bool answer1d = false)
{
    while (e->chans[c].walking) {
        now += ECUIO_ENGINE_WAIT_US;
        const uint8_t pid = send_any(e, c, now);
        ASSERT_TRUE(pid == 0x13 || pid == 0x1D) << int(pid);
        if (pid == 0x1D && !answer1d) {
            now += ECUIO_ENGINE_WAIT_US;
            ASSERT_TRUE(ecuio_engine_expire(e, c, now));
            continue;
        }
        const uint8_t reply[3] = {0x41, pid, pid == 0x13 ? mask13 : uint8_t{0xFF}};
        ASSERT_EQ(ecuio_engine_on_frame(e, c, reply, sizeof(reply),
                                        now + 4 * kMs, nullptr),
                  ecuio_reply::positive);
        now += ECUIO_ENGINE_GAP_US;
    }
}

inline void obd2_walked(ecuio_request_engine* e,
                 const std::vector<std::pair<uint8_t, uint32_t>>& car,
                 bool walk = true)
{
    const uint32_t rx = ECUIO_OBD2_ECU_ARB_ID;
    ecuio_engine_init(e, 1);
    ASSERT_TRUE(
        ecuio_engine_derive(e, ecuio_obd2_signal_set(), &rx, 1, nullptr));
    ecuio_engine_classify(e, ecuio_obd2_pid_fast);
    ecuio_engine_set_duplicates(e, &ECUIO_OBD2_DUPLICATE_PIDS[0][0],
                                sizeof(ECUIO_OBD2_DUPLICATE_PIDS) /
                                    sizeof(ECUIO_OBD2_DUPLICATE_PIDS[0]));
    if (!walk) {
        return;
    }
    ecuio_engine_probe(e);
    int64_t now = 0;
    for (const auto& b : car) {
        ASSERT_NO_FATAL_FAILURE(send_bitmap_request(e, 0, b.first, now));
        ASSERT_EQ(answer_bitmap(e, 0, b.first, b.second, now + 4 * kMs),
                  ecuio_reply::positive);
        now += ECUIO_ENGINE_GAP_US;
    }
    ASSERT_NO_FATAL_FAILURE(answer_labels(e, 0, now));
    ASSERT_FALSE(e->chans[0].walking) << "the last bitmap ends the walk";
}

const std::vector<std::pair<uint8_t, uint32_t>> kTestCar = {
    {0x00, 0xFE7FA813u}, {0x20, 0xA017F011u}, {0x40, 0xFED08C81u},
    {0x60, 0x63080001u}, {0x80, 0x0004000Du}, {0xA0, 0x04000000u}};
} // namespace

namespace {
inline void send_scan_request(ecuio_request_engine* e, uint32_t c, uint16_t did,
                       int64_t now)
{
    const int32_t r = ecuio_engine_due(e, c, now);
    ASSERT_EQ(r, ECUIO_ENGINE_ONCE) << "DID " << std::hex << did;
    const ecuio_request& q = ecuio_engine_request_of(e, c, r);
    ASSERT_EQ(q.len, 3u);
    EXPECT_EQ(q.bytes[0], 0x22u);
    EXPECT_EQ(q.bytes[1], static_cast<uint8_t>(did >> 8));
    EXPECT_EQ(q.bytes[2], static_cast<uint8_t>(did));
    ecuio_engine_sent(e, c, r, true, now);
}

inline void send_rotation(ecuio_request_engine* e, uint32_t c, int32_t i, int64_t now)
{
    ASSERT_EQ(ecuio_engine_due(e, c, now), i);
    ecuio_engine_sent(e, c, i, true, now);
}
} // namespace

namespace {
inline std::vector<uint8_t> ecu(std::initializer_list<uint8_t> req)
{
    const std::vector<uint8_t> r(req);
    unsigned char out[fake_ecu::kReplyMax] = {};
    size_t n = 0;
    if (!fake_ecu::answer(r.data(), r.size(), -1, out, &n)) {
        return {};
    }
    return std::vector<uint8_t>(out, out + n);
}

inline std::string dtc(uint8_t a, uint8_t b)
{
    static const char kHex[] = "0123456789ABCDEF";
    std::string s(1, "PCBU"[a >> 6]);
    s += kHex[(a >> 4) & 0x3];
    s += kHex[a & 0xF];
    s += kHex[b >> 4];
    s += kHex[b & 0xF];
    return s;
}

using Bytes = std::vector<uint8_t>;

struct DiagnosticsFx {
    DiagnosticsFx() { fake_ecu::reset_diagnostics(); }
    ~DiagnosticsFx() { fake_ecu::reset_diagnostics(); }
};

class DiagnosticsTest : public ::testing::Test
{
    DiagnosticsFx fx_;
};

struct SentRequest {
    Bytes bytes;
    bool once = false;
};

using Responder = std::function<Bytes(const Bytes&)>;

inline Bytes fake_reply(const Bytes& req)
{
    unsigned char out[fake_ecu::kReplyMax] = {};
    size_t n = 0;
    if (!fake_ecu::answer(req.data(), req.size(), -1, out, &n)) {
        return {};
    }
    return Bytes(out, out + n);
}

inline std::vector<SentRequest> drive(ecuio_request_engine* e, int64_t* now,
                               const Responder& respond)
{
    std::vector<SentRequest> sent;
    const ecuio_engine_channel& ch = e->chans[0];
    for (int step = 0; step < 1000; ++step) {
        if (!ch.walking && ch.ident_pending == 0 && ch.diag_pending == 0 &&
            ch.scan_pending == 0 && !ecuio_engine_clear_on(ch) &&
            !ecuio_engine_codes_asks(ch) &&
            ch.outstanding == ECUIO_ENGINE_NONE) {
            return sent;
        }
        const int32_t r = ecuio_engine_due(e, 0, *now);
        if (r == ECUIO_ENGINE_NONE) {
            *now += ECUIO_ENGINE_GAP_US;
            continue;
        }
        const ecuio_request& q = ecuio_engine_request_of(e, 0, r);
        SentRequest s;
        s.bytes.assign(q.bytes, q.bytes + q.len);
        s.once = r == ECUIO_ENGINE_ONCE;
        sent.push_back(s);
        ecuio_engine_sent(e, 0, r, true, *now);
        const Bytes reply = respond(s.bytes);
        if (reply.empty()) {
            *now += ECUIO_ENGINE_WAIT_US;
            EXPECT_TRUE(ecuio_engine_expire(e, 0, *now));
        } else {
            EXPECT_NE(ecuio_engine_on_frame(e, 0, reply.data(),
                                            static_cast<uint16_t>(reply.size()),
                                            *now + 4 * kMs, nullptr),
                      ecuio_reply::none);
        }
        *now += ECUIO_ENGINE_GAP_US;
    }
    ADD_FAILURE() << "the one-shots never settled";
    return sent;
}
} // namespace

namespace {
inline Responder packed_from(Responder single)
{
    return [single](const Bytes& req) {
        if (req.size() <= 2 || req[0] != 0x01) {
            return single(req);
        }
        Bytes out = {0x41};
        for (size_t k = 1; k < req.size(); ++k) {
            const Bytes one = single({0x01, req[k]});
            if (one.size() >= 2 && one[0] == 0x41) {
                out.insert(out.end(), one.begin() + 1, one.end());
            }
        }
        return out.size() > 1 ? out : Bytes{};
    };
}

inline std::vector<Bytes> packing_turns(ecuio_request_engine* e, int n,
                                 const Responder& respond)
{
    std::vector<Bytes> sent;
    int64_t now = 0;
    for (int k = 0; k < n; ++k) {
        const int32_t r = ecuio_engine_due(e, 0, now);
        if (r == ECUIO_ENGINE_NONE) {
            now += ECUIO_ENGINE_GAP_US;
            continue;
        }
        const ecuio_request& q = ecuio_engine_request_of(e, 0, r);
        const Bytes req(q.bytes, q.bytes + q.len);
        sent.push_back(req);
        EXPECT_EQ(r == ECUIO_ENGINE_PACK, req.size() > 2);
        ecuio_engine_sent(e, 0, r, true, now);
        const Bytes reply = respond(req);
        if (reply.empty()) {
            now += ECUIO_ENGINE_WAIT_US;
            EXPECT_TRUE(ecuio_engine_expire(e, 0, now));
        } else {
            (void)ecuio_engine_on_frame(e, 0, reply.data(),
                                        static_cast<uint16_t>(reply.size()),
                                        now + 4 * kMs, nullptr);
        }
        now += ECUIO_ENGINE_GAP_US;
    }
    return sent;
}

inline void packing_engine(ecuio_request_engine* e)
{
    ASSERT_NO_FATAL_FAILURE(obd2_walked(e, kTestCar));
    e->pack = true;
}

inline std::vector<uint8_t> ask(ecuio_sim_ecu& e, std::initializer_list<uint8_t> req,
                         bool functional = false)
{
    const std::vector<uint8_t> q(req);
    uint8_t out[ECUIO_SIM_REPLY_MAX];
    const uint32_t n = ecuio_sim_answer(
        e, q.data(), static_cast<uint32_t>(q.size()), functional, out);
    return std::vector<uint8_t>(out, out + n);
}
} // namespace

namespace {
struct CsvRow {
    int line;
    std::vector<std::string> fields;
};

inline std::vector<CsvRow> csv_rows(const std::string& path, const char* header,
                                    size_t fields, std::string* why)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        *why = "can't open " + path;
        return {};
    }
    std::vector<CsvRow> rows;
    std::string text;
    int n = 0;
    bool header_seen = false;
    while (std::getline(in, text)) {
        ++n;
        if (!text.empty() && text.back() == '\r') {
            text.pop_back();
        }
        if (text.empty() || text[0] == '#') {
            continue;
        }
        if (!header_seen) {
            if (text != header) {
                *why = "line " + std::to_string(n) + " isn't the header";
                return {};
            }
            header_seen = true;
            continue;
        }
        CsvRow r{n, {}};
        size_t from = 0;
        for (size_t comma; (comma = text.find(',', from)) != std::string::npos;
             from = comma + 1) {
            r.fields.push_back(text.substr(from, comma - from));
        }
        r.fields.push_back(text.substr(from));
        if (r.fields.size() != fields) {
            *why = "line " + std::to_string(n) + " has " +
                   std::to_string(r.fields.size()) + " fields, not " +
                   std::to_string(fields);
            return {};
        }
        rows.push_back(std::move(r));
    }
    return rows;
}
} // namespace

namespace {
struct EngineSent {
    uint32_t c;
    int64_t at;
    Bytes bytes;
    bool once;
};

struct EngineSteps {
    ecuio_request_engine e;
    int64_t now = 0;
    std::vector<EngineSent> sent;
    std::vector<int64_t> reply_at;
    std::vector<Bytes> reply;
    std::function<Bytes(uint32_t, const Bytes&)> respond =
        [](uint32_t, const Bytes& q) { return fake_reply(q); };

    virtual ~EngineSteps() = default;
    virtual void next_reply(uint32_t) {}
    virtual void settled(uint32_t) {}

    bool init(uint32_t chans)
    {
        if (!ecuio_engine_init(&e, chans)) {
            return false;
        }
        ecuio_engine_slots(&e, ECUIO_MAX_CHANNELS, ECUIO_MAX_CHANNELS);
        reply_at.assign(chans, INT64_MAX);
        reply.assign(chans, {});
        return true;
    }

    void step()
    {
        for (uint32_t c = 0; c < e.chan_count; ++c) {
            if (reply_at[c] <= now) {
                reply_at[c] = INT64_MAX;
                (void)ecuio_engine_on_frame(
                    &e, c, reply[c].data(),
                    static_cast<uint16_t>(reply[c].size()), now, nullptr);
                next_reply(c);
            }
            (void)ecuio_engine_expire(&e, c, now);
        }
        for (uint32_t c = 0; c < e.chan_count; ++c) {
            const int32_t r = ecuio_engine_due(&e, c, now);
            if (r == ECUIO_ENGINE_NONE) {
                continue;
            }
            const ecuio_request& q = ecuio_engine_request_of(&e, c, r);
            const Bytes b(q.bytes, q.bytes + q.len);
            sent.push_back({c, now, b, r == ECUIO_ENGINE_ONCE});
            ecuio_engine_sent(&e, c, r, true, now);
            reply[c] = respond(c, b);
            reply_at[c] = reply[c].empty() ? INT64_MAX : now + 4 * kMs;
            if (reply[c].empty()) {
                next_reply(c);
            }
        }
        settled(ecuio_engine_modules_settle(&e, now));
        now += kMs;
    }

    void until(int64_t t_us)
    {
        while (now < t_us) {
            step();
        }
    }
};
} // namespace

namespace {
inline ecuio_signal_def_t did_def(uint16_t id, uint32_t rx, uint16_t did, uint8_t kind,
                           uint8_t order, uint16_t start, uint8_t bit,
                           uint8_t bits, double scale, double offset,
                           const char* name)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_offset = 0;
    d.mux_length = 3;
    d.mux_key = 0x620000u | did;
    d.kind = kind;
    d.byte_order = order;
    d.start_byte = start;
    d.bit_offset = bit;
    d.bit_length = bits;
    d.scale = scale;
    d.offset = offset;
    std::snprintf(d.name, sizeof d.name, "%s", name);
    return d;
}

inline ecuio_signal_set_t
set_of(const std::vector<ecuio_signal_def_t>& defs,
       const std::vector<ecuio_channel_decl_t>& channels = {})
{
    ecuio_signal_set_t s{};
    s.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    s.count = static_cast<uint32_t>(defs.size());
    s.defs = defs.data();
    s.channel_count = static_cast<uint32_t>(channels.size());
    s.channels = channels.empty() ? nullptr : channels.data();
    return s;
}
} // namespace

namespace {
constexpr int64_t kSecond = 1000000;

using Bytes = std::vector<uint8_t>;
} // namespace
