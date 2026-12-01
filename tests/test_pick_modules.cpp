// File/layer: tests/test_pick_modules.cpp | test_obd2, Qt-free
// Testing: UNIT: PickModulesTest (the reasons a module is wanted and the
//          budget that opens them: ecuio_modules_wanted and
//          ecuio_module_in_range in request_modules.h,
//          ecuio_engine_modules_apply and _fill in request_engine_modules.h;
//          ADR-0065 step 5)

#include "test_obd2_support.h"

#include "../core/src/request_modules.h"

#include <cstdint>
#include <vector>

namespace {

constexpr uint8_t kRange = ECUIO_ENGINE_REASON_RANGE;
constexpr uint8_t kRead = ECUIO_ENGINE_REASON_READ;

/* n modules, budget modules live data may hold */
void engine(ecuio_request_engine& e, uint32_t n, uint32_t budget)
{
    ASSERT_TRUE(ecuio_engine_init(&e, n));
    e.module_budget = budget;
}

std::vector<uint8_t> states(const ecuio_request_engine& e)
{
    std::vector<uint8_t> out;
    for (uint32_t c = 0; c < e.chan_count; ++c) {
        out.push_back(e.chans[c].module_state);
    }
    return out;
}

constexpr uint8_t O = ECUIO_MODULE_STATE_OPEN;
constexpr uint8_t N = ECUIO_MODULE_STATE_NO_ROOM;
constexpr uint8_t C = ECUIO_MODULE_STATE_CLOSED;

} // namespace

/* 11 modules read, a budget of 9: RANGE first, then the picks' order;
 * the two the budget leaves have no room, never closed */
TEST(PickModulesTest, OverTheBudgetTheLaterModulesHaveNoRoom)
{
    ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(engine(e, 11, 9));
    uint8_t reasons[11];
    for (uint8_t& r : reasons) {
        r = kRead;
    }
    reasons[10] = kRange | kRead;
    const uint8_t order[] = {9, 8, 7, 6, 5, 4, 3, 2, 1, 0};
    ecuio_engine_modules_apply(&e, reasons, order, 10);
    EXPECT_EQ(states(e), (std::vector<uint8_t>{N, N, O, O, O, O, O, O, O, O,
                                               O}))
        << "module 10 by RANGE, then 9 down to 2 by the picks";
}

/* No reason left: a module waiting for a filter closes at once */
TEST(PickModulesTest, AWaitingModuleNoLongerWantedCloses)
{
    ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(engine(e, 2, 1));
    uint8_t reasons[] = {kRead, kRead};
    const uint8_t order[] = {0, 1};
    ecuio_engine_modules_apply(&e, reasons, order, 2);
    ASSERT_EQ(states(e), (std::vector<uint8_t>{O, N}));
    reasons[1] = 0;
    ecuio_engine_modules_apply(&e, reasons, order, 2);
    EXPECT_EQ(states(e), (std::vector<uint8_t>{O, C}));
}

/* The support report names what wants a module, held or not; CLOSED and
 * NO_ROOM never together */
TEST(PickModulesTest, TheSupportReportSaysWhyAModuleIsWanted)
{
    ecuio_request_engine e;
    ASSERT_NO_FATAL_FAILURE(engine(e, 4, 2));
    const uint8_t reasons[] = {kRange, kRange | kRead, kRead, 0};
    const uint8_t order[] = {2};
    ecuio_engine_modules_apply(&e, reasons, order, 1);
    ecuio_channel_support_t s[4];
    for (uint32_t c = 0; c < 4; ++c) {
        ecuio_engine_support(&e, c, &s[c]);
    }
    EXPECT_EQ(s[0].open_reasons, ECUIO_MODULE_REASON_RANGE);
    EXPECT_EQ(s[1].open_reasons,
              ECUIO_MODULE_REASON_RANGE | ECUIO_MODULE_REASON_READ);
    EXPECT_EQ(s[2].open_reasons, ECUIO_MODULE_REASON_READ);
    EXPECT_EQ(s[2].flags & (ECUIO_SUPPORT_NO_ROOM | ECUIO_SUPPORT_CLOSED),
              ECUIO_SUPPORT_NO_ROOM)
        << "wanted past the budget";
    EXPECT_EQ(s[3].open_reasons, 0u);
    EXPECT_EQ(s[3].flags & (ECUIO_SUPPORT_NO_ROOM | ECUIO_SUPPORT_CLOSED),
              ECUIO_SUPPORT_CLOSED);
    for (uint32_t c = 0; c < 2; ++c) {
        EXPECT_EQ(s[c].flags & (ECUIO_SUPPORT_NO_ROOM | ECUIO_SUPPORT_CLOSED),
                  0u);
    }
}

