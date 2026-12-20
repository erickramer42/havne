#include <gtest/gtest.h>

#include "../../../core/src/request/request_engine.h"
#include "../../../core/src/request/request_setup.h"
#include "../case_rows.h"

#include <cstdint>
#include <vector>

namespace {
constexpr int64_t kMs = 1000;

CASE_ROWS(closed_module, case_rows::None);

struct Declaring {
    ecuio_channel_decl_t channels[2] = {};
    ecuio_signal_set_t set{};

    explicit Declaring(uint8_t session)
    {
        channels[0].rx_id = 0x7E8;
        channels[0].tx_id = 0x7E0;
        channels[1].rx_id = 0x7E9;
        channels[1].tx_id = 0x7E1;
        channels[1].session = session;
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.channel_count = 2;
        set.channels = channels;
    }
};

const uint32_t kRx[2] = {0x7E8, 0x7E9};

void declare(ecuio_request_engine* e, const Declaring& d, bool standard,
             const request_params& p, bool* ok)
{
    ASSERT_TRUE(ecuio_engine_init(e, 2));
    const uint8_t did[3] = {0x22, 0x1E, 0x1D};
    ASSERT_EQ(ecuio_engine_add(e, 1, did, 3), ecuio_engine_add_result::added);
    if (standard) {
        const uint8_t pid[2] = {0x01, 0x0C};
        ASSERT_EQ(ecuio_engine_add(e, 1, pid, 2),
                  ecuio_engine_add_result::added);
    }
    *ok = ecuio_declare_sessions(e, &d.set, kRx, 2, p);
}

CASE_ROW(closed_module, the_attach_judges_each_modules_declaration, no_fixture)
{
    static ecuio_request_engine e;
    bool ok = false;
    request_params p;
    ASSERT_NO_FATAL_FAILURE(
        declare(&e, Declaring(ECUIO_CHANNEL_SESSION_EXTENDED), false, p, &ok));
    EXPECT_TRUE(ok);
    EXPECT_FALSE(e.chans[0].session_may_declare);
    EXPECT_TRUE(e.chans[1].session_may_declare);

    ASSERT_NO_FATAL_FAILURE(
        declare(&e, Declaring(ECUIO_CHANNEL_SESSION_EXTENDED), true, p, &ok));
    EXPECT_FALSE(e.chans[1].session_may_declare)
        << "a module the standard signals read stays in default";
    EXPECT_EQ(e.chans[1].session_idle, ECUIO_SESSION_IDLE_STANDARD);

    ASSERT_NO_FATAL_FAILURE(
        declare(&e, Declaring(ECUIO_CHANNEL_SESSION_DEFAULT), false, p, &ok));
    EXPECT_FALSE(e.chans[1].session_may_declare);
    EXPECT_EQ(e.chans[1].session_idle, ECUIO_SESSION_IDLE_DEFAULT);

    request_params off;
    off.session = ECUIO_SESSION_DEFAULT;
    ASSERT_NO_FATAL_FAILURE(declare(
        &e, Declaring(ECUIO_CHANNEL_SESSION_EXTENDED), false, off, &ok));
    EXPECT_FALSE(e.chans[1].session_may_declare) << "?session=01";
    EXPECT_EQ(e.chans[1].session_idle, ECUIO_SESSION_IDLE_OFF);

    request_params keep;
    keep.keepalive_ms = 1000;
    ASSERT_NO_FATAL_FAILURE(declare(
        &e, Declaring(ECUIO_CHANNEL_SESSION_EXTENDED), false, keep, &ok));
    EXPECT_TRUE(ok) << "?keepalive_ms= keeps a declared session";
    EXPECT_EQ(e.keepalive_us, 1000 * kMs);
    ASSERT_NO_FATAL_FAILURE(
        declare(&e, Declaring(ECUIO_CHANNEL_SESSION_NONE), false, keep, &ok));
    EXPECT_FALSE(ok) << "?keepalive_ms= with no session to keep";
}

TEST(DeclaredSessionTest, AClosedModuleLeavesItsSessionAndEntersWhenReadAgain)
{
    CASE_ROWS_RUN(closed_module);
}
} // namespace
