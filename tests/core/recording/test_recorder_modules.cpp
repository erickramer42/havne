#include "../test_condition_recording_support.h"

#include "../../car_sized_set.h"

#include <ecuio/operation.h>

namespace {

struct ModulesRecorded : CarRecorded {
    explicit ModulesRecorded(uint32_t closed = 0, uint32_t ring_bytes = 0)
        : CarRecorded("recorder-modules-car")
    {
        session.s->modules_closed.store(closed);
        record(ring_bytes);
    }
    void put(uint32_t closed, uint32_t no_room, uint8_t first, uint8_t second)
    {
        const uint8_t reasons[2] = {first, second};
        ecuio_record_modules(session.s->record_link.get(), closed, no_room,
                             reasons, 2);
    }
};

using Lines = std::vector<std::string>;

constexpr uint8_t kRange = ECUIO_MODULE_REASON_RANGE;
constexpr uint8_t kRead = ECUIO_MODULE_REASON_READ;
constexpr uint8_t kVisit = ECUIO_MODULE_REASON_VISIT;

constexpr uint32_t kStarted = ECUIO_OPERATION_END_NONE;
constexpr uint32_t kCanceled = ECUIO_OPERATION_END_CANCELED;

void run_line(const ModulesRecorded& m, const char* id, uint32_t end)
{
    ecuio_record_operation(m.session.s->record_link.get(), id, 0x7E8, 6144,
                           end);
}

Lines runs_of(ModulesRecorded& m)
{
    Lines out;
    for (const std::string& l : m.lines("operation")) {
        const size_t at = l.find(",0x7E8,6144,");
        EXPECT_EQ(l.rfind("dump,", 0), 0u) << l;
        EXPECT_NE(at, std::string::npos) << l;
        out.push_back(l.substr(5, at - 5) + " " + l.substr(at + 12));
    }
    return out;
}
} // namespace

TEST(RecorderModulesTest, AFullRingCarriesARunsStartBeforeItsEnd)
{
    {
        SCOPED_TRACE("a full ring carries the latest module state");
        ModulesRecorded m(0, 4096);
        ASSERT_NE(m.recorder, nullptr);
        m.fill_ring();
        m.put(0x2, 0, kRange, 0);
        m.put(0x3, 0, 0, 0);
        m.empty_ring();
        engine_speed(m.session.s, 4000000, 800);
        EXPECT_EQ(m.lines("module"), (Lines{"0x7E8,closed", "0x7E9,closed"}));
    }
    {
        SCOPED_TRACE("a run whose start was dropped writes no end");
        ModulesRecorded m(0, 4096);
        ASSERT_NE(m.recorder, nullptr);
        m.fill_ring();
        ecuio_recorder_state_t before{};
        ASSERT_EQ(ecuio_recorder_get_state(m.recorder, &before), ECUIO_OK);
        run_line(m, "first", kStarted);
        run_line(m, "first", ECUIO_OPERATION_END_REFUSED);
        for (const char* id : {"second", "third"}) {
            run_line(m, id, kStarted);
            run_line(m, id, kCanceled);
        }
        run_line(m, "fourth", kStarted);
        m.empty_ring();
        run_line(m, "fourth", kCanceled);
        run_line(m, "fifth", kStarted);
        run_line(m, "fifth", ECUIO_OPERATION_END_SAVED);
        ecuio_recorder_state_t after{};
        ASSERT_EQ(ecuio_recorder_get_state(m.recorder, &after), ECUIO_OK);
        EXPECT_EQ(after.records_dropped - before.records_dropped, 3u)
            << "the third's end and the fourth's start and end";
        EXPECT_EQ(runs_of(m),
                  (Lines{"first started", "first refused", "second started",
                         "second canceled", "third started", "fifth started",
                         "fifth saved"}));
    }
}

TEST(RecorderModulesTest, EachChangedModuleIsOneTimedLineWithItsReason)
{
    {
        ModulesRecorded m;
        ASSERT_NE(m.recorder, nullptr);
        m.put(0x2, 0, kRange, 0);
        m.put(0, 0, kRange, kRead | kVisit);
        m.put(0x1, 0x2, 0, kRead);
        m.put(0x1, 0x2, 0, kRead);
        EXPECT_EQ(m.lines("module"),
                  (Lines{"0x7E9,closed", "0x7E9,open,read+visit",
                         "0x7E8,closed", "0x7E9,no-room"}));
        EXPECT_TRUE(header_lines(m.folder, "module").empty());
    }
    {
        SCOPED_TRACE("each end and an envelope have their words");
        ModulesRecorded m(0, 4096);
        ASSERT_NE(m.recorder, nullptr);
        ecuio_record_link* link = m.session.s->record_link.get();
        ecuio_record_envelope(link, 0x7E8, 12600, 0, 0, 0x47);
        ecuio_record_envelope(link, 0x7E8, 0, -1, 3, 0x38008);
        Lines want;
        const std::pair<uint32_t, const char*> ends[] = {
            {ECUIO_OPERATION_END_ENGINE_RUNNING, "engine-running"},
            {ECUIO_OPERATION_END_MOVING, "moving"},
            {ECUIO_OPERATION_END_VOLTAGE_LOW, "voltage-low"},
            {ECUIO_OPERATION_END_VOLTAGE_HIGH, "voltage-high"},
            {ECUIO_OPERATION_END_WRITTEN, "written"},
            {ECUIO_OPERATION_END_CHECK_FAILED, "check-failed"},
            {ECUIO_OPERATION_END_RECOVERY_NEEDED, "recovery-needed"},
            {ECUIO_OPERATION_END_RECOVERED, "recovered"},
            {ECUIO_OPERATION_END_IDENTITY_UNMATCHED, "identity-unmatched"},
        };
        for (const auto& e : ends) {
            run_line(m, "copy", e.first);
            want.push_back(std::string("copy ") + e.second);
        }
        EXPECT_EQ(runs_of(m), want);
        EXPECT_EQ(m.lines("envelope"),
                  (Lines{"0x7E8,12600,0,0,0x47", "0x7E8,-,-,3,0x38008"}));
    }
    {
        SCOPED_TRACE("a close writes the run lines still carried");
        ModulesRecorded m(0, 4096);
        ASSERT_NE(m.recorder, nullptr);
        m.fill_ring();
        ecuio_record_link* link = m.session.s->record_link.get();
        run_line(m, "copy", kCanceled);
        run_line(m, "copy", kStarted);
        ecuio_record_envelope(link, 0x7E8, 12600, 0, 0, 0x47);
        ecuio_record_envelope(link, 0x7E8, 12600, 0, 0, 0x38047);
        run_line(m, "copy", kCanceled);
        EXPECT_EQ(runs_of(m),
                  (Lines{"copy canceled", "copy started", "copy canceled"}));
        EXPECT_EQ(m.lines("envelope"),
                  (Lines{"0x7E8,12600,0,0,0x47", "0x7E8,12600,0,0,0x38047"}))
            << "a run's codes envelope is carried beside its start's";
    }
}
