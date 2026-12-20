
#include <gtest/gtest.h>

#include "case_rows.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "link_health.h"
#include "request/request_setup.h"

#include <atomic>
#include <memory>

namespace {
CASE_ROWS(channel_functional, case_rows::None);

CASE_ROW(channel_functional, a_channel_is_functional_by_its_request_id,
         no_fixture)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://functional", &s), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(s);
    const uint32_t rx[5] = {0x7E8, 0x7E9, 0x18DAF110, 0x18DAF111, 0x7DF};
    const uint32_t tx[5] = {0x7DF, 0x7E1, 0x18DB33F1, 0x18DA11F1, 0x7E7};
    request_params params;
    auto e = std::make_unique<ecuio_request_engine>();
    bool probe = false;
    bool identify = false;
    ASSERT_EQ(ecuio_build_requests(s, set, params, rx, tx, 5, e.get(), &probe,
                                   &identify),
              ECUIO_OK);
    ASSERT_EQ(e->chan_count, 5u);
    EXPECT_TRUE(e->chans[0].functional);
    EXPECT_FALSE(e->chans[1].functional);
    EXPECT_TRUE(e->chans[2].functional);
    EXPECT_FALSE(e->chans[3].functional);
    EXPECT_FALSE(e->chans[4].functional)
        << "by the request ID, not the reply's";
    EXPECT_TRUE(isotp_functional_id(0x7DF));
    EXPECT_TRUE(isotp_functional_id(0x18DB33F1));
    EXPECT_FALSE(isotp_functional_id(0x7E0));
    EXPECT_FALSE(isotp_functional_id(0x18DA10F1));
    ecuio_session_destroy(s);
}

TEST(KeyWindowSetupTest, AChannelIsFunctionalByItsRequestId)
{
    CASE_ROWS_RUN(channel_functional);
}
} // namespace
