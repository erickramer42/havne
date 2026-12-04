// File/layer: tests/test_core_vin_focus.cpp | GTest, UNIT tier, headless CI job
// Testing: UNIT: CoreTest (test_core)

#include "case_rows.h"
#include "core_test_support.h"

using namespace core_test;

namespace {

CASE_ROWS(set_focus, case_rows::None);

CASE_ROW(set_focus, set_focus_clears_a_stale_detail, no_fixture)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://focus", &s), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(s);
    ASSERT_NE(set, nullptr);
    ASSERT_GE(set->count, 1u);
    const uint16_t id = set->defs[0].id;
    ecuio_detail_set("stale");
    EXPECT_EQ(ecuio_session_set_focus(nullptr, &id, 1),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
    ecuio_detail_set("stale");
    EXPECT_EQ(ecuio_session_set_focus(s, &id, 1), ECUIO_OK);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
    EXPECT_EQ(ecuio_session_close(s), ECUIO_OK);
    ecuio_detail_set("stale");
    EXPECT_EQ(ecuio_session_set_focus(s, &id, 1), ECUIO_ERR_SESSION_CLOSED);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
    ecuio_session_destroy(s);
}

/* The id of set's first def whose request is bytes[0..len) */
uint16_t focus_id_of(const ecuio_signal_set_t* set,
                     std::initializer_list<uint8_t> bytes)
{
    for (uint32_t i = 0; i < set->count; ++i) {
        uint8_t req[3] = {};
        uint8_t len = 0;
        if (ecuio_engine_request_for_def(&set->defs[i], req, &len) &&
            len == bytes.size() &&
            std::equal(bytes.begin(), bytes.end(), req)) {
            return set->defs[i].id;
        }
    }
    ADD_FAILURE() << "no def asks that request";
    return 0;
}

} // namespace

/* ADR-0051's appendix of 2026-11-10: a computed pick keeps its inputs'
 * requests in rotation, never among the caller's picks. obd2's Boost alone is
 * taken and keeps MAP (01 0B) and baro (01 33) asked, parking the rest; under
 * ?poll=0x0C, which asks neither, it leaves nothing to request. */
TEST(CoreTest, AComputedPickKeepsItsInputsRequested)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://focus?profile=obd2", &s), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(s);
    ASSERT_NE(set, nullptr);
    const uint16_t boost = ECUIO_OBD2_SIG_BOOST_ID;
    const uint16_t rpm = focus_id_of(set, {0x01, 0x0C});
    request_params params;
    auto e = std::make_unique<ecuio_request_engine>();
    bool probe = false;
    bool identify = false;
    ASSERT_EQ(ecuio_build_requests(s, set, params, s->info.rx_ids,
                                   s->info.tx_ids, s->info.channel_count,
                                   e.get(), &probe, &identify),
              ECUIO_OK);
    ecuio_focus_seen seen;
    ecuio_take_focus(s, e.get(), seen);

    ASSERT_EQ(ecuio_session_set_focus(s, &boost, 1), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_take_focus(s, e.get(), seen);
    int kept = 0;
    for (uint32_t k = 0; k < e->count; ++k) {
        const ecuio_request& r = e->requests[k];
        const bool input = r.len == 2 && r.bytes[0] == 0x01 &&
                           (r.bytes[1] == 0x0B || r.bytes[1] == 0x33);
        EXPECT_EQ(r.parked == 0, input)
            << "PID " << std::hex << int(r.bytes[1]);
        kept += r.parked == 0 ? 1 : 0;
    }
    EXPECT_EQ(kept, 2) << "MAP and baro";
    {
        std::lock_guard<std::mutex> lock(s->focus_mutex);
        EXPECT_EQ(s->focus_ids, std::vector<uint16_t>{boost})
            << "the caller's picks, never the inputs";
    }
    /* A pick beside it adds its own request */
    const uint16_t both[2] = {boost, rpm};
    ASSERT_EQ(ecuio_session_set_focus(s, both, 2), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    kept = 0;
    for (uint32_t k = 0; k < e->count; ++k) {
        kept += e->requests[k].parked == 0 ? 1 : 0;
    }
    EXPECT_EQ(kept, 3);
    EXPECT_EQ(ecuio_session_set_focus(s, nullptr, 0), ECUIO_OK);
    ecuio_session_destroy(s);

    /* Inputs nothing asks leave nothing to request */
    ASSERT_EQ(ecuio_session_create("mock://focus?profile=obd2", &s), ECUIO_OK);
    set = ecuio_session_signal_set(s);
    request_params poll;
    poll.has_poll = true;
    poll.poll_pid = 0x0C;
    auto p = std::make_unique<ecuio_request_engine>();
    ASSERT_EQ(ecuio_build_requests(s, set, poll, s->info.rx_ids, s->info.tx_ids,
                                   s->info.channel_count, p.get(), &probe,
                                   &identify),
              ECUIO_OK);
    EXPECT_EQ(ecuio_session_set_focus(s, &boost, 1),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the focus leaves nothing to request: none of the picked "
                 "signals is asked on this session");
    ecuio_session_destroy(s);
}

/* ADR-0063 section 7: a focus keeps the requests of an attached
 * condition's signals asked, a computed signal's inputs for it, while the
 * focus's own picks stay the caller's. A disabled condition keeps
 * nothing; taking the conditions away parks what only they kept; with no
 * focus nothing is parked. The picks alone decide whether a focus is
 * askable: under ?poll=0x0C a condition on engine speed doesn't make a
 * focus on vehicle speed one. */
TEST(CoreTest, AFocusKeepsAnAttachedConditionsSignalsAsked)
{
    const auto attach = [](ecuio_session_t* s, const std::string& list) {
        const std::string json =
            R"({"havne_conditions":1,"conditions":[)" + list + "]}";
        ecuio_condition_set_t* set = nullptr;
        EXPECT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_status_t st = ecuio_session_set_conditions(s, set, nullptr);
        ecuio_condition_set_free(set);
        return st;
    };
    const auto on = [](const char* key, const char* signal, const char* unit,
                       const char* rest) {
        return std::string(R"({"key":")") + key + R"(","name":")" + key +
               R"(","when":{"signal":[")" + signal + R"("],"unit":")" + unit +
               R"(","above":1})" + rest + "}";
    };
    /* The PIDs kept in rotation, in PID order */
    const auto kept = [](const ecuio_request_engine& e) {
        std::vector<int> pids;
        for (uint32_t k = 0; k < e.count; ++k) {
            const ecuio_request& r = e.requests[k];
            if (r.parked == 0 && r.len == 2 && r.bytes[0] == 0x01) {
                pids.push_back(r.bytes[1]);
            }
        }
        std::sort(pids.begin(), pids.end());
        return pids;
    };

    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://focus?profile=obd2", &s), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(s);
    ASSERT_NE(set, nullptr);
    const uint16_t rpm = focus_id_of(set, {0x01, 0x0C});
    request_params params;
    auto e = std::make_unique<ecuio_request_engine>();
    bool probe = false;
    bool identify = false;
    ASSERT_EQ(ecuio_build_requests(s, set, params, s->info.rx_ids,
                                   s->info.tx_ids, s->info.channel_count,
                                   e.get(), &probe, &identify),
              ECUIO_OK);
    ecuio_focus_seen seen;
    ecuio_take_focus(s, e.get(), seen);

    /* No focus: a condition parks nothing and moves no focus generation */
    const uint32_t before = s->focus_generation.load();
    ASSERT_EQ(attach(s, on("t", "obd2.throttle", "%", "")), ECUIO_OK);
    EXPECT_EQ(s->focus_generation.load(), before);
    ecuio_take_focus(s, e.get(), seen);
    for (uint32_t k = 0; k < e->count; ++k) {
        EXPECT_EQ(e->requests[k].parked, 0) << "row " << k;
    }

    ASSERT_EQ(ecuio_session_set_focus(s, &rpm, 1), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_EQ(kept(*e), (std::vector<int>{0x0C, 0x11})) << "throttle kept";
    {
        std::lock_guard<std::mutex> lock(s->focus_mutex);
        EXPECT_EQ(s->focus_ids, std::vector<uint16_t>{rpm});
    }

    /* The same conditions again move no generation, so no sweep restarts */
    const uint32_t focused = s->focus_generation.load();
    ASSERT_EQ(attach(s, on("t", "obd2.throttle", "%", "")), ECUIO_OK);
    EXPECT_EQ(s->focus_generation.load(), focused);

    /* Boost carries no request: its condition keeps MAP and baro, its
     * inputs; a disabled condition keeps nothing */
    ASSERT_EQ(
        attach(s, on("b", "id:7011", "kPa", "") + "," +
                      on("off", "obd2.speed", "km/h", R"(,"enabled":false)")),
        ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_EQ(kept(*e), (std::vector<int>{0x0B, 0x0C, 0x33}));

    /* Taking the conditions away parks what only they kept */
    ASSERT_EQ(ecuio_session_set_conditions(s, nullptr, nullptr), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_EQ(kept(*e), std::vector<int>{0x0C});
    EXPECT_EQ(ecuio_session_set_focus(s, nullptr, 0), ECUIO_OK);
    ecuio_session_destroy(s);

    /* The picks alone decide: one request, 01 0C, under ?poll= */
    ASSERT_EQ(ecuio_session_create("mock://focus?profile=obd2", &s), ECUIO_OK);
    set = ecuio_session_signal_set(s);
    const uint16_t speed = focus_id_of(set, {0x01, 0x0D});
    request_params poll;
    poll.has_poll = true;
    poll.poll_pid = 0x0C;
    auto p = std::make_unique<ecuio_request_engine>();
    ASSERT_EQ(ecuio_build_requests(s, set, poll, s->info.rx_ids, s->info.tx_ids,
                                   s->info.channel_count, p.get(), &probe,
                                   &identify),
              ECUIO_OK);
    ASSERT_EQ(attach(s, on("r", "obd2.rpm", "RPM", "")), ECUIO_OK);
    EXPECT_EQ(ecuio_session_set_focus(s, &speed, 1),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_destroy(s);
}

/* ADR-0062 section 3: a computed signal is absent, unasked or not
 * received only with an input its program can't give a value without.
 * With MAF absent, parked by a focus on speed alone, or its request
 * dropped (a condition on each signal), a MAF read only in a branch an if may
 * not take, or as one part of an any or an all, lists nothing; MAF in
 * the predicate, in both branches or in a sum lists the signal, and a
 * signal reading either follows it */
TEST(CoreTest, AComputedSignalReadingAnInputOnlyInABranchIsNotListedWithIt)
{
    const std::string file = R"json({"havne_signals": 2, "name": "Branches",
 "source": {"name": "Havne's tests"}, "extends": "obd2", "signals": [
 {"key": "per_speed", "name": "Per Speed", "kind": "computed", "expr": "if(obd2.speed > 0, obd2.maf / obd2.speed, 0)"},
 {"key": "gate", "name": "Gate", "kind": "computed", "expr": "if(obd2.maf > 0, obd2.speed, 0)"},
 {"key": "either", "name": "Either", "kind": "computed", "expr": "if(obd2.speed > 0, obd2.maf, obd2.maf * 2)"},
 {"key": "moving", "name": "Moving", "kind": "computed", "expr": "if(any(obd2.speed > 0, obd2.maf > 0), 1, 0)"},
 {"key": "both", "name": "Both", "kind": "computed", "expr": "if(all(obd2.speed > 0, obd2.maf > 0), 1, 0)"},
 {"key": "sum", "name": "Sum", "kind": "computed", "expr": "obd2.maf + obd2.speed"},
 {"key": "per_speed_2", "name": "Per Speed 2", "kind": "computed", "expr": "per_speed * 2"},
 {"key": "gate_2", "name": "Gate 2", "kind": "computed", "expr": "gate * 2"}]})json";
    ecuio_signal_file_t* sf = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(file.data(), file.size(), &sf), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_profile_register(ecuio_signal_file_profile(sf),
                                     ecuio_signal_file_set(sf), nullptr),
              ECUIO_OK);
    const auto id_of = [&](const char* key) {
        const ecuio_signal_def_t* d = ecuio_signal_file_find(sf, key);
        EXPECT_NE(d, nullptr) << key;
        return d != nullptr ? d->id : uint16_t{0};
    };
    /* The file's signals each list holds, in the file's order */
    const auto listed = [&](const std::vector<uint16_t>& ids) {
        std::vector<std::string> keys;
        for (const char* key : {"per_speed", "gate", "either", "moving", "both",
                                "sum", "per_speed_2", "gate_2"}) {
            if (std::find(ids.begin(), ids.end(), id_of(key)) != ids.end()) {
                keys.push_back(key);
            }
        }
        return keys;
    };
    const std::vector<std::string> want = {"gate", "either", "sum", "gate_2"};
    const std::string uri =
        std::string("mock://branches?profile=") + ecuio_signal_file_profile(sf);

    /* Absent: three replies to 01 10 with no data byte, decoded for a
     * values callback */
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(s, values_capture_cb, &cap),
              ECUIO_OK);
    const ecuio_frame_t none = value_frame(ECUIO_OBD2_ECU_ARB_ID, {0x41, 0x10});
    for (uint32_t k = 0; k < ECUIO_ABSENT_AFTER_FRAMES; ++k) {
        ecuio_session_dispatch_callbacks(s, &none);
    }
    uint32_t n = 0;
    ASSERT_EQ(ecuio_session_get_absent_signals(s, nullptr, 0, &n), ECUIO_OK);
    std::vector<uint16_t> absent(n);
    ASSERT_EQ(ecuio_session_get_absent_signals(s, absent.data(), n, &n),
              ECUIO_OK);
    ASSERT_FALSE(absent.empty());
    EXPECT_EQ(absent[0], ECUIO_OBD2_SIG_MAF_ID);
    EXPECT_EQ(listed(absent), want);
    EXPECT_EQ(absent.size(), 1 + want.size()) << "MAF and its four readers";
    ecuio_session_destroy(s);

    /* Unasked: a focus on speed parks MAF */
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(s);
    request_params params;
    auto e = std::make_unique<ecuio_request_engine>();
    bool probe = false;
    bool identify = false;
    ASSERT_EQ(ecuio_build_requests(s, set, params, s->info.rx_ids,
                                   s->info.tx_ids, s->info.channel_count,
                                   e.get(), &probe, &identify),
              ECUIO_OK);
    ecuio_focus_seen seen;
    const uint16_t speed = ECUIO_OBD2_SIG_SPEED_ID;
    ASSERT_EQ(ecuio_session_set_focus(s, &speed, 1), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    n = 0;
    ASSERT_EQ(ecuio_session_get_unasked_signals(s, nullptr, 0, &n), ECUIO_OK);
    std::vector<uint16_t> unasked(n);
    ASSERT_EQ(ecuio_session_get_unasked_signals(s, unasked.data(), n, &n),
              ECUIO_OK);
    EXPECT_NE(std::find(unasked.begin(), unasked.end(), ECUIO_OBD2_SIG_MAF_ID),
              unasked.end());
    EXPECT_EQ(std::find(unasked.begin(), unasked.end(), speed), unasked.end());
    EXPECT_EQ(listed(unasked), want);
    ecuio_session_destroy(s);

    /* Not received: MAF's request dropped, a condition on each signal */
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK);
    set = ecuio_session_signal_set(s);
    auto d = std::make_unique<ecuio_request_engine>();
    ASSERT_EQ(ecuio_build_requests(s, set, params, s->info.rx_ids,
                                   s->info.tx_ids, s->info.channel_count,
                                   d.get(), &probe, &identify),
              ECUIO_OK);
    uint32_t maf_row = d->count;
    for (uint32_t k = 0; k < d->count; ++k) {
        if (d->requests[k].len == 2 && d->requests[k].bytes[1] == 0x10) {
            maf_row = k;
        }
    }
    ASSERT_LT(maf_row, d->count);
    ecuio_engine_drop(d.get(), maf_row, ECUIO_DROP_NOT_SUPPORTED, 0x12);
    ecuio_focus_seen dropped;
    ecuio_take_focus(s, d.get(), dropped);
    const char* keys[] = {"per_speed", "gate", "either",      "moving",
                          "both",      "sum",  "per_speed_2", "gate_2"};
    std::string list;
    for (const char* key : keys) {
        list += std::string(list.empty() ? "" : ",") + R"({"key":")" + key +
                R"(","name":")" + key + R"(","when":{"signal":["key:)" + key +
                R"("],"unit":"","above":1}})";
    }
    const std::string json =
        R"({"havne_conditions":1,"conditions":[)" + list + "]}";
    ecuio_condition_set_t* conditions = nullptr;
    ASSERT_EQ(ecuio_condition_set_load(json.data(), json.size(), &conditions),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_set_conditions(s, conditions, sf), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_condition_set_free(conditions);
    s->ran = true; /* as a worker that has run: the states judge the lists */
    ecuio_condition_state_t states[8] = {};
    n = 0;
    ASSERT_EQ(ecuio_session_get_condition_states(s, states, 8, &n), ECUIO_OK);
    ASSERT_EQ(n, 8u);
    std::vector<std::string> not_received;
    for (uint32_t i = 0; i < n; ++i) {
        if (states[i].why == ECUIO_CONDITION_WHY_NOT_RECEIVED) {
            not_received.push_back(keys[i]);
        }
    }
    EXPECT_EQ(not_received, want);

    /* Speed absent too: an any or all over a dropped MAF and an absent
     * speed lacks a value, the two counted together */
    ValuesCapture fed;
    ASSERT_EQ(ecuio_register_values_callback(s, values_capture_cb, &fed),
              ECUIO_OK);
    const ecuio_frame_t no_speed =
        value_frame(ECUIO_OBD2_ECU_ARB_ID, {0x41, 0x0D});
    for (uint32_t k = 0; k < ECUIO_ABSENT_AFTER_FRAMES; ++k) {
        ecuio_session_dispatch_callbacks(s, &no_speed);
    }
    ASSERT_EQ(ecuio_session_get_condition_states(s, states, 8, &n), ECUIO_OK);
    not_received.clear();
    for (uint32_t i = 0; i < n; ++i) {
        if (states[i].why == ECUIO_CONDITION_WHY_NOT_RECEIVED) {
            not_received.push_back(keys[i]);
        }
    }
    EXPECT_EQ(not_received,
              std::vector<std::string>(std::begin(keys), std::end(keys)));
    ecuio_session_destroy(s);

    EXPECT_EQ(ecuio_profile_unregister(ecuio_signal_file_profile(sf)),
              ECUIO_OK);
    ecuio_signal_file_free(sf);
}

CASE_ROW(set_focus, set_focus_with_checks_its_minimum_and_the_worker_takes_it,
         no_fixture)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://focus?profile=obd2", &s), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(s);
    ASSERT_NE(set, nullptr);
    const uint16_t rpm = focus_id_of(set, {0x01, 0x0C});
    request_params params;
    auto e = std::make_unique<ecuio_request_engine>();
    bool probe = false;
    bool identify = false;
    ASSERT_EQ(ecuio_build_requests(s, set, params, s->info.rx_ids,
                                   s->info.tx_ids, s->info.channel_count,
                                   e.get(), &probe, &identify),
              ECUIO_OK);
    ecuio_focus_seen seen;
    ecuio_take_focus(s, e.get(), seen);

    EXPECT_EQ(ecuio_session_set_focus_with(nullptr, &rpm, 1, 100, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_set_focus_with(s, nullptr, 1, 100, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(s, &info), ECUIO_OK);
    EXPECT_EQ(info.flags & ECUIO_SESSION_INFO_REQUESTS, 0u)
        << "the mock asks nothing";
    const uint32_t generation = s->focus_generation.load();
    EXPECT_EQ(ecuio_session_set_focus_with(s, &rpm, 1, 100,
                                           ECUIO_FOCUS_DEFAULT_PICK | 0x2u),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "the focus takes no flag 0x2");
    EXPECT_EQ(ecuio_session_set_focus_with(s, nullptr, 0, 0,
                                           ECUIO_FOCUS_DEFAULT_PICK),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a default pick goes with signals picked: with none, set no "
                 "focus and the whole set is asked");
    EXPECT_EQ(ecuio_session_set_focus_with(s, &rpm, 1,
                                           ECUIO_FOCUS_MIN_SWEEP_MAX_MS + 1, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a minimum time between sweeps is at most 60000 ms");
    EXPECT_EQ(ecuio_session_set_focus_with(s, nullptr, 0, 100, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(s->focus_generation.load(), generation) << "nothing changed";

    ASSERT_EQ(ecuio_session_set_focus_with(s, &rpm, 1,
                                           ECUIO_FOCUS_MIN_SWEEP_MAX_MS, 0),
              ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_TRUE(e->focused);
    EXPECT_EQ(e->min_sweep_us, 60000 * int64_t{1000});

    ASSERT_EQ(ecuio_session_set_focus_with(s, &rpm, 1, 250, 0), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_EQ(e->min_sweep_us, 250000);

    const auto in_rotation = [&] {
        uint32_t n = 0;
        for (uint32_t k = 0; k < e->count; ++k) {
            n += e->requests[k].parked == 0 ? 1 : 0;
        }
        return n;
    };
    ASSERT_EQ(
        ecuio_session_set_focus_with(s, &rpm, 1, 0, ECUIO_FOCUS_DEFAULT_PICK),
        ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_TRUE(e->focused);
    EXPECT_EQ(in_rotation(), 1u);
    EXPECT_EQ(s->focus_flags, ECUIO_FOCUS_DEFAULT_PICK);

    ASSERT_EQ(ecuio_session_set_focus(s, &rpm, 1), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_TRUE(e->focused);
    EXPECT_EQ(e->min_sweep_us, 0);
    EXPECT_EQ(in_rotation(), 1u);
    EXPECT_EQ(s->focus_flags, 0u);

    ASSERT_EQ(ecuio_session_set_focus_with(s, &rpm, 1, 250, 0), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    ASSERT_EQ(ecuio_session_set_focus_with(s, nullptr, 0, 0, 0), ECUIO_OK);
    ecuio_take_focus(s, e.get(), seen);
    EXPECT_FALSE(e->focused);
    EXPECT_EQ(e->min_sweep_us, 0);

    EXPECT_EQ(ecuio_session_close(s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_set_focus_with(s, &rpm, 1, 250, 0),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_session_destroy(s);
}

TEST(CoreTest, SetFocusWithChecksItsMinimumAndTheWorkerTakesIt)
{
    CASE_ROWS_RUN(set_focus);
}

/* A scanned DID found under a focus with a minimum time between sweeps
 * neither starts the sweep under way over nor ends its wait: DIDs found
 * faster than a sweep runs would otherwise keep it from ever ending */
