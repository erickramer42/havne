
#include "core_test_support.h"
#include "../test_paths.h"

#include <fstream>

using namespace core_test;

namespace {
struct DidCapture {
    static constexpr size_t kMax = 24;
    std::vector<ecuio_frame_t> frames;
    std::atomic<size_t> count{0};
};

void capture_did_cb(const ecuio_frame_t* frame, void* user_data)
{
    DidCapture* cap = static_cast<DidCapture*>(user_data);
    if (frame->data_length >= 3 && frame->data[0] == 0x62 &&
        cap->count.load() < DidCapture::kMax) {
        cap->frames[cap->count.load()] = *frame;
        cap->count.fetch_add(1);
    }
}
} // namespace

TEST(CoreTest, MockAnswersTheSessionsDids) {
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(
        "mock://dids?profile=uds-generic&did=1E1C:u16,F190:text,7E9:1E1C:u8",
        &session), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    ASSERT_EQ(set->count, 3u);
    DidCapture cap;
    cap.frames.resize(DidCapture::kMax);
    ASSERT_EQ(ecuio_register_frame_callback(session, &capture_did_cb, &cap),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    wait_for([&cap]() { return cap.count.load() >= 9; }, 5000);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);

    ASSERT_GE(cap.count.load(), size_t{9}) << "three DIDs over three ticks";
    size_t seen[3] = {0, 0, 0};
    double last_word = -1.0;
    for (size_t f = 0; f < cap.count.load(); ++f) {
        const ecuio_frame_t& frame = cap.frames[f];
        EXPECT_EQ(frame.flags, 0u) << "a classic-CAN reply, as J2534 delivers";
        bool applied = false;
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            if (!ecuio_def_applies_to_frame(&d, &frame)) {
                continue;
            }
            applied = true;
            ++seen[i];
            if (d.kind == ECUIO_VALUE_TEXT) {
                char text[64] = "";
                ASSERT_EQ(ecuio_decode_text(&d, frame.data, frame.data_length,
                                            text, sizeof(text)), ECUIO_DECODE_OK);
                EXPECT_EQ(std::string(text).rfind("MOCK F190 #", 0), size_t{0}) << text;
            } else {
                double v = 0.0;
                ASSERT_EQ(ecuio_decode_signal(&d, frame.data, frame.data_length, &v),
                          ECUIO_DECODE_OK);
                if (i == 0) {
                    EXPECT_GT(v, last_word) << "the tick count grows";
                    last_word = v;
                    EXPECT_EQ(frame.arbitration_id, 0x7E8u);
                } else {
                    EXPECT_EQ(frame.arbitration_id, 0x7E9u) << "the ECU the prefix named";
                    EXPECT_EQ(frame.data_length, 4u) << "u8: one value byte";
                }
            }
        }
        EXPECT_TRUE(applied) << "frame " << f << " answers no def";
    }
    for (size_t i = 0; i < 3; ++i) {
        EXPECT_GE(seen[i], size_t{3}) << set->defs[i].name;
    }
    ecuio_session_destroy(session);
}

namespace {
struct PastProfile {
    const char* name = "test.past-total";
    ecuio_signal_file_t* sf = nullptr;
    std::vector<ecuio_signal_def_t> defs;
    std::vector<ecuio_computed_t> computed;
    ecuio_signal_set_t set{};
    uint16_t turns = 0;

    PastProfile()
    {
        static const char kFile[] =
            R"j({"havne_signals": 2, "name": "Past", "source": {"name": "Havne's tests"},
 "extends": "obd2", "signals": [{"key": "turns", "name": "Turns",
 "kind": "computed", "expr": "obd2.rpm / 60"}]})j";
        EXPECT_EQ(ecuio_signal_file_load(kFile, sizeof kFile - 1, &sf), ECUIO_OK)
            << ecuio_last_error_detail();
        if (sf == nullptr) {
            return;
        }
        const ecuio_signal_set_t* s = ecuio_signal_file_set(sf);
        defs.assign(s->defs, s->defs + s->count);
        computed.assign(s->computed, s->computed + s->computed_count);
        for (const ecuio_signal_def_t& d : defs) {
            if (std::strcmp(d.name, "Turns") == 0) {
                ecuio_computed_t& c = computed[d.table_first];
                c.steps[c.step_count++] = ECUIO_COMPUTED_TOTAL;
                turns = d.id;
            }
        }
        set = *s;
        set.defs = defs.data();
        set.computed = computed.data();
        EXPECT_EQ(ecuio_profile_register(name, &set, nullptr), ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~PastProfile()
    {
        ecuio_profile_unregister(name);
        ecuio_signal_file_free(sf);
    }
    PastProfile(const PastProfile&) = delete;
    PastProfile& operator=(const PastProfile&) = delete;
};

struct FirstTurns {
    uint16_t id = 0;
    std::atomic<bool> seen{false};
    double value = 0.0;
};

void first_turns_cb(const ecuio_value_batch_t* batch, void* user_data)
{
    FirstTurns* f = static_cast<FirstTurns*>(user_data);
    for (uint32_t i = 0; i < batch->count && !f->seen.load(); ++i) {
        if (batch->values[i].signal_id == f->id) {
            f->value = batch->values[i].value;
            f->seen.store(true);
        }
    }
}
}

TEST(CoreTest, ASessionWithAPastFunctionDecodesWithNoOneListening)
{
    PastProfile past;
    ASSERT_NE(past.turns, 0u);
    TempRecording rec(paced_rows(12, 50000));
    const std::string uri =
        rec.uri((std::string("?profile=") + past.name).c_str());
    WorkerNews w;
    FirstTurns first;
    first.id = past.turns;
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &session), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_register_frame_callback(session, worker_news_cb, &w),
              ECUIO_OK);
    EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
    EXPECT_TRUE(wait_for([&] { return w.frames.load() >= 4; }, 5000));
    EXPECT_EQ(ecuio_register_values_callback(session, first_turns_cb, &first),
              ECUIO_OK);
    const bool seen = wait_for([&] { return first.seen.load(); }, 5000);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    ASSERT_TRUE(seen);
    EXPECT_GE(first.value, 3 * (2000.0 / 60) * 0.05)
        << "the frames before anyone listened are in the total";
}

TEST(CoreTest, WorkersAllocateNothingPerFrame)
{
    {
        SCOPED_TRACE("workers allocate nothing per frame");
        TempRecording rec(paced_rows(3));
        const std::string replay = rec.uri("?speed=max&loop=1&profile=obd2");
        PastProfile past;
        const std::string past_replay = rec.uri(
            (std::string("?speed=max&loop=1&profile=") + past.name).c_str());
        struct Case {
            const char* uri;
            int to;
        };
        for (const Case& c :
             {Case{"mock://demo", 12}, Case{replay.c_str(), 200},
              Case{past_replay.c_str(), 200}}) {
            SCOPED_TRACE(c.uri);
            WorkerNews w;
            w.to = c.to;
            ecuio_session_t* session = nullptr;
            ASSERT_EQ(ecuio_session_create(c.uri, &session), ECUIO_OK)
                << ecuio_last_error_detail();
            EXPECT_EQ(
                ecuio_register_frame_callback(session, worker_news_cb, &w),
                ECUIO_OK);
            EXPECT_EQ(ecuio_register_values_callback(session,
                                                     worker_news_values_cb, &w),
                      ECUIO_OK);
            EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
            const bool reached =
                wait_for([&] { return w.frames.load() >= c.to; }, 5000);
            EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
            ecuio_session_destroy(session);
            ASSERT_TRUE(reached) << w.frames.load() << " frames";
            EXPECT_GT(w.batches, 0) << "the values path ran";
            EXPECT_EQ(w.at_to.load() - w.at_from.load(), 0u)
                << "operator new on the worker between frames "
                << WorkerNews::kFrom << " and " << c.to;
        }
    }
    {
        SCOPED_TRACE("a wide reply of 192 defs decodes without allocating");
        std::vector<ecuio_signal_def_t> defs;
        for (uint16_t i = 0; i < 96; ++i) {
            for (uint16_t field = 0; field < 2; ++field) {
                ecuio_signal_def_t d = {};
                d.id = static_cast<uint16_t>(1 + 2 * i + field);
                d.message_id = 0x7E8;
                d.mux_length = 3;
                d.mux_key = 0x62D220u;
                d.kind = ECUIO_VALUE_UINT;
                d.byte_order = field == 0 ? ECUIO_BYTE_ORDER_BE
                                          : ECUIO_BYTE_ORDER_BE_BITS;
                d.start_byte = static_cast<uint16_t>(3 + 3 * i + field * 2);
                d.bit_offset = field == 0 ? 0 : 6;
                d.bit_length = field == 0 ? 16 : 12;
                d.scale = field == 0 ? 0.001 : 1.0;
                std::snprintf(d.name, sizeof d.name, "Cell %u %c", i + 1u,
                              field == 0 ? 'V' : 'T');
                defs.push_back(d);
            }
        }
        ecuio_signal_set_t set = {};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = static_cast<uint32_t>(defs.size());
        set.defs = defs.data();
        ecuio_validation_t verdict = {};
        ASSERT_EQ(ecuio_profile_register("test-wide-reply", &set, &verdict),
                  ECUIO_OK)
            << verdict.code << " at " << verdict.index;
        std::string reply = "62 D2 20";
        for (int i = 0; i < 96 * 3 + 2; ++i) {
            char byte[8];
            std::snprintf(byte, sizeof byte, " %02X", (i * 37 + 11) & 0xFF);
            reply += byte;
        }
        std::string rows = kFramesHeader;
        for (int i = 0; i < 3; ++i) {
            const std::string t = std::to_string(5000000 + 100000 * i);
            rows += t + "," + t + ",0x7E8,0x40," + reply + "\n";
        }
        TempRecording rec(rows);
        WorkerNews w;
        w.to = 200;
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create(
                      rec.uri("?speed=max&loop=1&profile=test-wide-reply")
                          .c_str(),
                      &session),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        size_t most = 0;
        struct Most {
            size_t* most;
            WorkerNews* news;
        } seen{&most, &w};
        EXPECT_EQ(ecuio_register_frame_callback(session, worker_news_cb, &w),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_register_values_callback(
                      session,
                      [](const ecuio_value_batch_t* batch, void* user) {
                          auto* m = static_cast<Most*>(user);
                          ++m->news->batches;
                          if (batch->count > *m->most) {
                              *m->most = batch->count;
                          }
                      },
                      &seen),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
        const bool reached =
            wait_for([&] { return w.frames.load() >= w.to; }, 5000);
        EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);
        ASSERT_TRUE(reached) << w.frames.load() << " frames";
        EXPECT_EQ(most, 192u) << "every def of the reply decoded in one batch";
        EXPECT_EQ(w.at_to.load() - w.at_from.load(), 0u)
            << "operator new on the worker between frames "
            << WorkerNews::kFrom << " and " << w.to;
    }
    {
        SCOPED_TRACE("workers allocate nothing per frame into queues");
        TempRecording rec(paced_rows(3));
        const std::string replay = rec.uri("?speed=max&loop=1&profile=obd2");
        struct Case {
            const char* uri;
            int to;
        };
        for (const Case& c :
             {Case{"mock://demo", 12}, Case{replay.c_str(), 200}}) {
            SCOPED_TRACE(c.uri);
            WorkerNews w;
            w.to = c.to;
            ecuio_session_t* session = nullptr;
            ASSERT_EQ(ecuio_session_create(c.uri, &session), ECUIO_OK)
                << ecuio_last_error_detail();
            ecuio_queue_t* frames = nullptr;
            ecuio_queue_t* values = nullptr;
            ASSERT_EQ(ecuio_queue_open(session, ECUIO_QUEUE_FRAMES, 4, &frames),
                      ECUIO_OK);
            ASSERT_EQ(ecuio_queue_open(session, ECUIO_QUEUE_VALUES, 4, &values),
                      ECUIO_OK);
            EXPECT_EQ(
                ecuio_register_frame_callback(session, worker_news_cb, &w),
                ECUIO_OK);
            EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
            const bool reached =
                wait_for([&] { return w.frames.load() >= c.to; }, 5000);
            EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
            ecuio_session_destroy(session);
            ASSERT_TRUE(reached) << w.frames.load() << " frames";
            ecuio_queue_value_t v[4];
            uint32_t count = 0;
            uint64_t dropped = 0;
            EXPECT_EQ(
                ecuio_queue_read_values(values, v, 4, &count, &dropped, 0),
                ECUIO_OK);
            EXPECT_GT(count, 0u) << "the values path ran";
            EXPECT_GT(dropped, 0u) << "and dropped";
            ecuio_queue_close(frames);
            ecuio_queue_close(values);
            EXPECT_EQ(w.at_to.load() - w.at_from.load(), 0u)
                << "operator new on the worker between frames "
                << WorkerNews::kFrom << " and " << c.to;
        }
    }
}

TEST(CoreTest, ReplaySendsTheRecordedFramesAtTheirRebasedTimes)
{
    {
        SCOPED_TRACE("replay sends the recorded frames at their rebased times");
        TempRecording rec(std::string(kFramesHeader) +
                          "10,1000000,0x7E8,0x0,41 0C 1F 40\n"
                          "600,1000500,0x18DAF110,0x1,\n"
                          "2100,1002000,0x7E8,0x40,62 F1 90 41 42\n");
        ReplayCapture cap;
        ecuio_session_t* session = start_replay(rec.uri("?speed=max"), &cap);
        ASSERT_NE(session, nullptr);
        ASSERT_TRUE(wait_for([&] { return cap.count() >= 3; }, 2000));

        ecuio_session_info_t info{};
        ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
        EXPECT_EQ(info.backend, ECUIO_BACKEND_REPLAY);
        EXPECT_EQ(info.replay_frames, 3u);
        EXPECT_EQ(info.replay_span_ms, 2u);
        EXPECT_EQ(info.replay_speed_milli, 0u) << "max";
        EXPECT_EQ(info.flags & ECUIO_SESSION_INFO_REPLAY_LOOP, 0u);
        EXPECT_EQ(info.channel_count, 0u) << "passive";
        EXPECT_STREQ(info.profile, "raw") << "replay's default";
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        int32_t last = -1;
        uint32_t episodes = 99;
        ASSERT_EQ(ecuio_session_get_error_state(session, &last, &episodes),
                  ECUIO_OK);
        EXPECT_EQ(last, ECUIO_OK) << "the end of the file isn't an error";
        EXPECT_EQ(episodes, 0u);
        ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);

        ASSERT_EQ(cap.frames.size(), 3u)
            << "the end of the file sends nothing more";
        const ecuio_frame_t& a = cap.frames[0];
        EXPECT_EQ(a.arbitration_id, 0x7E8u);
        EXPECT_EQ(a.flags, 0u);
        EXPECT_EQ(a.timestamp_us, 0u);
        ASSERT_EQ(a.data_length, 4u);
        EXPECT_EQ(a.data[0], 0x41);
        EXPECT_EQ(a.data[3], 0x40);
        const ecuio_frame_t& b = cap.frames[1];
        EXPECT_EQ(b.arbitration_id, 0x18DAF110u);
        EXPECT_EQ(b.flags, static_cast<uint32_t>(ECUIO_FRAME_FLAG_EXTENDED));
        EXPECT_EQ(b.data_length, 0u);
        EXPECT_EQ(b.timestamp_us, 500u);
        const ecuio_frame_t& c = cap.frames[2];
        EXPECT_EQ(c.flags, 0x40u) << "flags as recorded, TRUNCATED among them";
        EXPECT_EQ(c.data_length, 5u);
        EXPECT_EQ(c.timestamp_us, 2000u);
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE("replay times a backward stamp by the host clock");
        TempRecording rec(std::string(kFramesHeader) +
                          "0,4294967000,0x7E8,0x0,41 0D 00\n"
                          "200,4294967200,0x7E8,0x0,41 0D 01\n"
                          "600,100,0x7E8,0x0,41 0D 02\n");
        ReplayCapture cap;
        ecuio_session_t* session = start_replay(rec.uri("?speed=max"), &cap);
        ASSERT_NE(session, nullptr);
        ASSERT_TRUE(wait_for([&] { return cap.count() >= 3; }, 2000));
        ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
        EXPECT_EQ(cap.frames[0].timestamp_us, 0u);
        EXPECT_EQ(cap.frames[1].timestamp_us, 200u);
        EXPECT_EQ(cap.frames[2].timestamp_us, 600u) << "the host's 400 us step";
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE("replay refuses to loop a recording with no span");
        struct Case {
            const char* rows;
            size_t frames;
        };
        for (const Case& c : {Case{"5,7,0x7E8,0x0,41 0D 00\n", 1},
                              Case{"5,7,0x7E8,0x0,41 0D 00\n"
                                   "6,7,0x7E8,0x0,41 0D 01\n",
                                   2}}) {
            TempRecording rec(std::string(kFramesHeader) + c.rows);
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(
                ecuio_session_create(rec.uri("?loop=1").c_str(), &session),
                ECUIO_ERR_BAD_URI);
            EXPECT_EQ(session, nullptr);
            EXPECT_STREQ(
                ecuio_last_error_detail(),
                "?loop=1 needs a recording that spans time; this one's "
                "frames all share one time");

            ReplayCapture cap;
            session = start_replay(rec.uri("?speed=max"), &cap);
            ASSERT_NE(session, nullptr);
            ASSERT_TRUE(
                wait_for([&] { return cap.count() >= c.frames; }, 2000));
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
            EXPECT_EQ(cap.frames.size(), c.frames) << "played once";
            ecuio_session_destroy(session);
        }
    }
}

std::string stretch_rows()
{
    std::string text = kFramesHeader;
    for (int i = 0; i < 6; ++i) {
        char row[64];
        std::snprintf(row, sizeof row, "%d,%d,0x7E8,0x0,41 0D %02X\n",
                      i * 1000000, 7000000 + i * 250000, i);
        text += row;
    }
    return text;
}

TEST(CoreTest, ReplayStretchStartsAtOnceAndLoopsItself)
{
    {
        SCOPED_TRACE("replay stretch plays its rows alone");
        TempRecording rec(stretch_rows());
        struct Case {
            const char* query;
            std::vector<int> rows;
        };
        const Case cases[] = {
            {"?speed=max&from=1.5&to=4", {2, 3, 4}},
            {"?speed=max&from=4", {4, 5}},
            {"?speed=max&to=1", {0, 1}},
            {"?speed=max&from=0.5&to=0.999&from=3&to=3.5", {3}},
        };
        for (const Case& c : cases) {
            SCOPED_TRACE(c.query);
            ReplayCapture cap;
            ecuio_session_t* session = start_replay(rec.uri(c.query), &cap);
            ASSERT_NE(session, nullptr);
            ASSERT_TRUE(
                wait_for([&] { return cap.count() >= c.rows.size(); }, 2000));
            ecuio_session_info_t info{};
            ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
            EXPECT_EQ(info.replay_frames, c.rows.size());
            EXPECT_EQ(info.replay_span_ms, (c.rows.size() - 1) * 250u);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            int32_t last = -1;
            uint32_t episodes = 99;
            ASSERT_EQ(ecuio_session_get_error_state(session, &last, &episodes),
                      ECUIO_OK);
            EXPECT_EQ(last, ECUIO_OK)
                << "the stretch's end isn't an early stop";
            ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
            ASSERT_EQ(cap.frames.size(), c.rows.size()) << "nothing past to";
            for (size_t i = 0; i < c.rows.size(); ++i) {
                EXPECT_EQ(int{cap.frames[i].data[2]}, c.rows[i])
                    << "frame " << i;
                EXPECT_EQ(cap.frames[i].timestamp_us, i * 250000u)
                    << "frame " << i << ": 0 first, then session time";
            }
            ecuio_session_destroy(session);
        }
    }
    {
        SCOPED_TRACE("replay stretch starts at once and loops itself");
        std::string text = kFramesHeader;
        for (int i = 0; i < 5; ++i) {
            char row[64];
            std::snprintf(row, sizeof row, "%d,%d,0x7E8,0x0,41 0D %02X\n",
                          i * 1000000, i * 300000, i);
            text += row;
        }
        TempRecording rec(text);
        ReplayCapture cap;
        const auto started = std::chrono::steady_clock::now();
        ecuio_session_t* session = start_replay(rec.uri("?from=3&to=4"), &cap);
        ASSERT_NE(session, nullptr);
        ASSERT_TRUE(wait_for([&] { return cap.count() >= 2; }, 3000));
        ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
        const auto ms = [&](size_t i) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                       cap.arrived[i] - started)
                .count();
        };
        EXPECT_LT(ms(0), 900) << "not after the 0.9 s of rows before it";
        EXPECT_GE(ms(1), 300) << "the stretch's own 0.3 s";
        EXPECT_LT(ms(1), 1000) << "timestamp_us's 0.3 s, not host_us's 1 s";
        ecuio_session_destroy(session);

        ReplayCapture looped;
        session =
            start_replay(rec.uri("?speed=max&loop=1&from=3&to=4"), &looped);
        ASSERT_NE(session, nullptr);
        ASSERT_TRUE(wait_for([&] { return looped.count() >= 6; }, 2000));
        ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
        for (size_t i = 0; i < 6; ++i) {
            EXPECT_EQ(int{looped.frames[i].data[2]},
                      static_cast<int>(3 + i % 2))
                << "frame " << i;
            EXPECT_EQ(looped.frames[i].timestamp_us, (i + 1) / 2 * 300000u)
                << "frame " << i;
        }
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE("replay stretch refusals");
        TempRecording rec(stretch_rows());
        const char* const bad_values[] = {
            "?from=-1", "?from=1.2345", "?from=abc",
            "?to=",     "?from=1e3",    "?to=1000000001",
            "?from=.5", "?from=5.",     "?to=1,5"};
        for (const char* q : bad_values) {
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(ecuio_session_create(rec.uri(q).c_str(), &session),
                      ECUIO_ERR_BAD_URI)
                << q;
            EXPECT_EQ(session, nullptr);
            EXPECT_STREQ(
                ecuio_last_error_detail(),
                "?from= and ?to= take the recording's seconds, as the "
                "viewer and havne-cli view show them, with at most three "
                "decimals")
                << q;
        }
        for (const char* q : {"?from=2&to=2", "?from=3&to=1"}) {
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(ecuio_session_create(rec.uri(q).c_str(), &session),
                      ECUIO_ERR_BAD_URI)
                << q;
            EXPECT_STREQ(ecuio_last_error_detail(),
                         "?to= must come after ?from=")
                << q;
        }
        struct Empty {
            const char* query;
            const char* says;
        };
        const Empty empties[] = {
            {"?from=10",
             "the recording holds no frames from 10 s on: its frames "
             "run from 0 s to 5 s"},
            {"?from=1.2&to=1.8", "the recording holds no frames from 1.2 s to "
                                 "1.8 s: its frames run from 0 s to 5 s"},
        };
        for (const Empty& e : empties) {
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(ecuio_session_create(rec.uri(e.query).c_str(), &session),
                      ECUIO_ERR_LOAD_FAILED)
                << e.query;
            EXPECT_STREQ(ecuio_last_error_detail(), e.says);
        }
        ecuio_session_t* session = nullptr;
        EXPECT_EQ(ecuio_session_create(rec.uri("?loop=1&from=2&to=2.5").c_str(),
                                       &session),
                  ECUIO_ERR_BAD_URI);
        EXPECT_STREQ(
            ecuio_last_error_detail(),
            "?loop=1 needs a stretch that spans time; this one's frames "
            "all share one time");
    }
}

TEST(CoreTest, ReplayStopsAtARowThatTurnedBadAfterAttach)
{
    {
        SCOPED_TRACE("replay stops at a row that turned bad after attach");
        TempRecording rec(paced_rows(5));
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create(rec.uri("?speed=max").c_str(), &session),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        {
            const std::string rows = paced_rows(3);
            const std::string cut = rows + "5300000,5300000,0x7E8,0x0,41 0";
            FILE* f = std::fopen(rec.csv.c_str(), "wb");
            ASSERT_NE(f, nullptr);
            std::fwrite(cut.data(), 1, cut.size(), f);
            std::fclose(f);
        }
        ReplayCapture cap;
        ASSERT_EQ(
            ecuio_register_frame_callback(session, replay_capture_cb, &cap),
            ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
        ASSERT_TRUE(wait_for([&] { return cap.count() >= 3; }, 2000));
        int32_t last = ECUIO_OK;
        uint32_t episodes = 0;
        ASSERT_TRUE(wait_for(
            [&] {
                ecuio_session_get_error_state(session, &last, &episodes);
                return last != ECUIO_OK;
            },
            2000));
        EXPECT_EQ(last, ECUIO_ERR_RECORDING_CHANGED) << "says why it stopped";
        EXPECT_EQ(episodes, 1u);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        EXPECT_EQ(cap.count(), 3u) << "nothing past the bad row";
        ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE(
            "replay of a recording with other rows plays attachs at most");
        struct Case {
            int rows_now;
            ecuio_status_t state;
        };
        for (const Case& c :
             {Case{3, ECUIO_ERR_RECORDING_CHANGED}, Case{7, ECUIO_OK}}) {
            SCOPED_TRACE(c.rows_now);
            TempRecording rec(paced_rows(5));
            ecuio_session_t* session = nullptr;
            ASSERT_EQ(
                ecuio_session_create(rec.uri("?speed=max").c_str(), &session),
                ECUIO_OK)
                << ecuio_last_error_detail();
            {
                const std::string rows = paced_rows(c.rows_now);
                FILE* f = std::fopen(rec.csv.c_str(), "wb");
                ASSERT_NE(f, nullptr);
                std::fwrite(rows.data(), 1, rows.size(), f);
                std::fclose(f);
            }
            ReplayCapture cap;
            ASSERT_EQ(
                ecuio_register_frame_callback(session, replay_capture_cb, &cap),
                ECUIO_OK);
            ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
            const size_t played =
                static_cast<size_t>(c.rows_now < 5 ? c.rows_now : 5);
            ASSERT_TRUE(wait_for([&] { return cap.count() >= played; }, 2000));
            int32_t last = ECUIO_OK;
            uint32_t episodes = 0;
            if (c.state != ECUIO_OK) {
                ASSERT_TRUE(wait_for(
                    [&] {
                        ecuio_session_get_error_state(session, &last,
                                                      &episodes);
                        return last != ECUIO_OK;
                    },
                    2000));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ecuio_session_get_error_state(session, &last, &episodes);
            EXPECT_EQ(last, c.state);
            EXPECT_EQ(episodes, c.state == ECUIO_OK ? 0u : 1u);
            EXPECT_EQ(cap.count(), played) << "attach's rows at most";
            ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
            ecuio_session_destroy(session);
        }
    }
    {
        SCOPED_TRACE("replay of a recording that went away says so");
        TempRecording rec(paced_rows(3));
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create(rec.uri("?speed=max").c_str(), &session),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(std::remove(rec.csv.c_str()), 0);
        ReplayCapture cap;
        ASSERT_EQ(
            ecuio_register_frame_callback(session, replay_capture_cb, &cap),
            ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
        int32_t last = ECUIO_OK;
        uint32_t episodes = 0;
        ASSERT_TRUE(wait_for(
            [&] {
                ecuio_session_get_error_state(session, &last, &episodes);
                return last != ECUIO_OK;
            },
            2000));
        EXPECT_EQ(last, ECUIO_ERR_RECORDING_CHANGED);
        EXPECT_EQ(episodes, 1u);
        EXPECT_EQ(cap.count(), 0u);
        ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE("replay refuses a bad recording with its line number");
        const std::string ok_row = "1,1,0x7E8,0x0,41 0C 1F 40\n";
        struct Case {
            std::string text;
            const char* detail;
        };
        const std::vector<Case> cases = {
            {"", "the recording's frames.csv is empty"},
            {"host_us,signal,value,unit\n1,RPM,800,RPM\n",
             "not a Havne frames.csv, or a newer format"},
            {kFramesHeader, "the recording's frames.csv holds no frames"},
            {std::string(kFramesHeader) + ok_row + "2,2,7E8,0x0,41\n",
             "frames.csv line 3: id isn't 0x-prefixed hex"},
            {std::string(kFramesHeader) + "x,1,0x7E8,0x0,41\n",
             "frames.csv line 2: host_us isn't"},
            {std::string(kFramesHeader) + "1,-1,0x7E8,0x0,41\n",
             "frames.csv line 2: timestamp_us isn't"},
            {std::string(kFramesHeader) + "1,1,0x7E8,1,41\n",
             "frames.csv line 2: flags isn't"},
            {std::string(kFramesHeader) + "1,1,0x7E8,0x0,41 0\n",
             "frames.csv line 2: data isn't"},
            {std::string(kFramesHeader) + "1,1,0x7E8,0x0,41 \n",
             "frames.csv line 2: data isn't"},
            {std::string(kFramesHeader) + "1,1,0x123456789,0x0,41\n",
             "frames.csv line 2: id isn't"},
            {std::string("\xEF"
                         "XY") +
                 kFramesHeader + ok_row,
             "not a Havne frames.csv, or a newer format"},
            {std::string("\xEF\n") + ok_row,
             "not a Havne frames.csv, or a newer format"},
        };
        for (const Case& c : cases) {
            SCOPED_TRACE(c.text);
            TempRecording rec(c.text);
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(ecuio_session_create(rec.uri().c_str(), &session),
                      ECUIO_ERR_LOAD_FAILED);
            EXPECT_EQ(session, nullptr);
            EXPECT_EQ(std::string(ecuio_last_error_detail()).rfind(c.detail, 0),
                      size_t{0})
                << ecuio_last_error_detail();
        }

        {
            TempRecording rec(std::string("\xEF\xBB\xBF") + kFramesHeader +
                              ok_row);
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(ecuio_session_create(rec.uri().c_str(), &session),
                      ECUIO_OK)
                << ecuio_last_error_detail();
            ecuio_session_destroy(session);
        }

        std::string long_data, too_long;
        for (unsigned i = 0; i < ECUIO_FRAME_DATA_MAX; ++i)
            long_data += (i ? " " : "") + std::string("A5");
        too_long = long_data + " A5";
        {
            TempRecording rec(std::string(kFramesHeader) + "1,1,0x7E8,0x0," +
                              too_long + "\n");
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(ecuio_session_create(rec.uri().c_str(), &session),
                      ECUIO_ERR_LOAD_FAILED);
            EXPECT_STREQ(
                ecuio_last_error_detail(),
                "frames.csv line 2: data is longer than a frame holds");
        }

        TempRecording crlf(
            std::string("host_us,timestamp_us,id,flags,data\r\n") +
            "1,1,0x7E8,0x0," + long_data + "\r\n2,2,0x7E8,0x0,41 0C 1F 40\r\n");
        ReplayCapture cap;
        ecuio_session_t* session = start_replay(crlf.uri("?speed=max"), &cap);
        ASSERT_NE(session, nullptr);
        ASSERT_TRUE(wait_for([&] { return cap.count() >= 2; }, 2000));
        ASSERT_EQ(ecuio_session_close(session), ECUIO_OK);
        EXPECT_EQ(cap.frames[0].data_length,
                  static_cast<uint16_t>(ECUIO_FRAME_DATA_MAX));
        EXPECT_EQ(cap.frames[0].data[ECUIO_FRAME_DATA_MAX - 1], 0xA5);
        EXPECT_EQ(cap.frames[1].data_length, 4u)
            << "CRLF read as an ending, not data";
        ecuio_session_destroy(session);

        ecuio_session_t* missing = nullptr;
#ifdef _WIN32
        const char* gone = "replay://C:/ecuio-definitely-missing/frames.csv";
#else
        const char* gone = "replay:///ecuio-definitely-missing/frames.csv";
#endif
        EXPECT_EQ(ecuio_session_create(gone, &missing), ECUIO_ERR_LOAD_FAILED);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "couldn't open the recording's frames.csv");
    }
}

TEST(CoreTest, NoCommittedFixtureRecordingCarriesAnIdentificationRow)
{
    namespace fs = std::filesystem;
    std::vector<std::string> found;
    size_t files = 0;
    for (const fs::directory_entry& entry :
         fs::recursive_directory_iterator(ECUIO_TEST_FIXTURES)) {
        if (entry.path().filename() != "frames.csv")
            continue;
        ++files;
        std::ifstream in(entry.path());
        std::string line;
        size_t lineno = 0;
        size_t data_col = std::string::npos;
        while (std::getline(in, line)) {
            ++lineno;
            std::vector<std::string> cols;
            size_t from = 0;
            for (size_t comma;
                 (comma = line.find(',', from)) != std::string::npos;
                 from = comma + 1)
                cols.push_back(line.substr(from, comma - from));
            cols.push_back(line.substr(from));
            if (lineno == 1) {
                for (size_t i = 0; i < cols.size(); ++i)
                    if (cols[i] == "data")
                        data_col = i;
                continue;
            }
            if (data_col >= cols.size())
                continue;
            std::string data = cols[data_col];
            while (!data.empty() && (data.back() == '\r' || data.back() == ' '))
                data.pop_back();
            for (char& c : data)
                c = static_cast<char>(
                    std::toupper(static_cast<unsigned char>(c)));
            if (data.rfind("49 ", 0) == 0 || data.rfind("62 F1", 0) == 0)
                found.push_back(entry.path().generic_string() + ":" +
                                std::to_string(lineno));
        }
    }
    EXPECT_GT(files, 0u);
    for (const std::string& where : found)
        ADD_FAILURE() << "identification row (49 .. or 62 F1 ..): " << where;
}
