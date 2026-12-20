
#include "sim_gateway_support.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace sim_gateway_test;

namespace {
const std::string kBase = "mock://gw?modules=2&gateway=6F0:6F8&behind=7E9";

ecuio_sim_gateway_t view(const Sim& s)
{
    ecuio_sim_gateway_t v;
    std::memset(&v, 0xA5, sizeof v);
    EXPECT_EQ(ecuio_sim_get_gateway(s.sim, &v), ECUIO_OK)
        << ecuio_last_error_detail();
    return v;
}

ecuio_sim_gateway_override_t override_at(const Sim& s, uint32_t i)
{
    ecuio_sim_gateway_override_t o;
    std::memset(&o, 0xA5, sizeof o);
    EXPECT_EQ(ecuio_sim_get_gateway_override(s.sim, i, &o), ECUIO_OK)
        << ecuio_last_error_detail();
    return o;
}

void expect_zeroes(const ecuio_sim_gateway_t& v)
{
    for (uint32_t c = ECUIO_SIM_CLASS_COUNT; c < 8; ++c) {
        EXPECT_EQ(v.route[c], 0);
        EXPECT_EQ(v.route_nrc[c], 0);
        EXPECT_EQ(v.now[c], 0);
    }
    EXPECT_EQ(v.reserved0[0], 0);
    EXPECT_EQ(v.reserved0[1], 0);
    for (const uint32_t w : v.reserved) {
        EXPECT_EQ(w, 0u);
    }
}
} // namespace

TEST(SimGatewayTest, TheGettersContracts)
{
    ecuio_sim_gateway_t v;
    ecuio_sim_gateway_override_t o;
    EXPECT_EQ(ecuio_sim_get_gateway(nullptr, &v), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_get_gateway_override(nullptr, 0, &o),
              ECUIO_ERR_NULL_ARGUMENT);
    Sim none("mock://gw?modules=2");
    EXPECT_EQ(ecuio_sim_get_gateway(none.sim, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_get_gateway_override(none.sim, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    std::memset(&v, 0xA5, sizeof v);
    EXPECT_EQ(ecuio_sim_get_gateway(none.sim, &v), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the simulated ECU has no gateway (no gateway= in its URI)");
    EXPECT_EQ(v.request_id, 0xA5A5A5A5u) << "untouched";
    EXPECT_EQ(ecuio_sim_get_gateway_override(none.sim, 0, &o),
              ECUIO_ERR_INVALID_ARGUMENT);

    Sim s(kBase + "&route=22:refuse@7E9");
    ASSERT_EQ(ecuio_sim_get_gateway(s.sim, &v), ECUIO_OK);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
    EXPECT_EQ(v.overrides, 1u);
    std::memset(&o, 0xA5, sizeof o);
    EXPECT_EQ(ecuio_sim_get_gateway_override(s.sim, 1, &o),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the gateway has 1 route= entries for a service or a module");
    EXPECT_EQ(o.reply_id, 0xA5A5A5A5u) << "untouched";
}

TEST(SimGatewayTest, TheViewHoldsTheRoutesAsConfigured)
{
    Sim s(kBase + "&sa=key&route=reads:refuse.31,session:silent,write:gated,"
                  "prog:gated-silent,22:forward,19:gated.7F@7E9,"
                  "write:refuse@7E9&gwopt=aloud,unsuppressed,keep-any");
    const ecuio_sim_gateway_t v = view(s);
    EXPECT_EQ(v.request_id, 0x6F0u);
    EXPECT_EQ(v.reply_id, 0x6F8u);
    const uint8_t routes[5] = {
        ECUIO_SIM_ROUTE_REFUSE, ECUIO_SIM_ROUTE_SILENT, ECUIO_SIM_ROUTE_GATED,
        ECUIO_SIM_ROUTE_GATED_SILENT, ECUIO_SIM_ROUTE_FORWARD};
    for (uint32_t c = 0; c < ECUIO_SIM_CLASS_COUNT; ++c) {
        EXPECT_EQ(v.route[c], routes[c]) << c;
    }
    EXPECT_EQ(v.route_nrc[ECUIO_SIM_CLASS_READS], 0x31);
    EXPECT_EQ(v.route_nrc[ECUIO_SIM_CLASS_WRITE], 0);
    EXPECT_EQ(v.flags, ECUIO_SIM_GATEWAY_SECURITY | ECUIO_SIM_GATEWAY_KEEP_ANY |
                           ECUIO_SIM_GATEWAY_ALOUD |
                           ECUIO_SIM_GATEWAY_UNSUPPRESSED);
    expect_zeroes(v);
    ASSERT_EQ(v.overrides, 3u);

    const ecuio_sim_gateway_override_t a = override_at(s, 0);
    EXPECT_EQ(a.reply_id, 0u);
    EXPECT_EQ(a.service, 1);
    EXPECT_EQ(a.key, 0x22);
    EXPECT_EQ(a.route, ECUIO_SIM_ROUTE_FORWARD);
    EXPECT_EQ(a.nrc, 0);
    const ecuio_sim_gateway_override_t b = override_at(s, 1);
    EXPECT_EQ(b.reply_id, 0x7E9u);
    EXPECT_EQ(b.service, 1);
    EXPECT_EQ(b.key, 0x19);
    EXPECT_EQ(b.route, ECUIO_SIM_ROUTE_GATED);
    EXPECT_EQ(b.nrc, 0x7F);
    const ecuio_sim_gateway_override_t c = override_at(s, 2);
    EXPECT_EQ(c.reply_id, 0x7E9u);
    EXPECT_EQ(c.service, 0);
    EXPECT_EQ(c.key, ECUIO_SIM_CLASS_WRITE);
    EXPECT_EQ(c.route, ECUIO_SIM_ROUTE_REFUSE);
    for (const ecuio_sim_gateway_override_t& o : {a, b, c}) {
        EXPECT_EQ(o.reserved0[0] | o.reserved0[1] | o.reserved0[2], 0);
        EXPECT_EQ(o.reserved[0] | o.reserved[1] | o.reserved[2], 0u);
    }
    Sim plain("mock://gw?gateway=1&sa=never:5");
    EXPECT_EQ(view(plain).flags,
              ECUIO_SIM_GATEWAY_SECURITY | ECUIO_SIM_GATEWAY_NEVER);
    EXPECT_EQ(view(plain).overrides, 0u);
}
