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

