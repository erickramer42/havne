#ifdef _WIN32
#include "bridge_property_driver.h"
#endif

#include <gtest/gtest.h>

#ifdef _WIN32

using namespace bridge_property;

namespace {

QString anyRead(const World& w)
{
    return w.action == QLatin1String("Read") && w.bridge.connected()
               ? QStringLiteral("planted")
               : QString();
}

Spec sweepSpec(bool flash)
{
    Spec s;
    session_operation::PlanShape p;
    p.extra = R"("close": "ignition_off", "closing": [{"request": "04"}, )"
              R"({"request": "14 FF FF FF"}], )";
    s.package = flash ? flashPackage() : session_operation::made({}, p).json();
    s.flash = flash;
    return s;
}

QString sweep(bool flash)
{
    const Spec spec = sweepSpec(flash);
    const bool one = std::getenv("ECUIO_PROPERTY_SEED") != nullptr;
    const uint32_t count = one ? 1 : property_rounds(2);
    return seedSweep(spec, seedFromEnv(flash ? 100 : 1), count, 30, 120000);
}

}

TEST(BridgePropertyDriverTest, SeededDumpWalksHoldEveryInvariant)
{
    EXPECT_EQ(sweep(false).toStdString(), "");
}

TEST(BridgePropertyDriverTest, SeededFlashWalksHoldEveryInvariant)
{
    EXPECT_EQ(sweep(true).toStdString(), "");
}

TEST(BridgePropertyDriverTest, APlantedBreakShrinksToItsShortestSequence)
{
    static const std::vector<Invariant> planted = {{"planted", anyRead}};
    Spec spec = sweepSpec(false);
    spec.checks = &planted;
    const Steps padded = {"Connect",
                          "fake: time passes",
                          "Consent review",
                          "Consent allow",
                          "fake: replies slow",
                          "Disconnect",
                          "Connect",
                          "Read"};
    Steps ran;
    const QStringList broke = replay(spec, padded, &ran);
    ASSERT_EQ(invariantOf(spec, broke).toStdString(), "planted");
    const Steps small = shrink(spec, ran, QStringLiteral("planted"), 60000);
    EXPECT_LE(small.size(), 3u) << joined(small).toStdString();
    EXPECT_EQ(small.back(), "Read");
}

TEST(BridgePropertyDriverTest, AWalkIsTheSameForTheSameSeed)
{
    static const std::vector<Invariant> none;
    Spec spec = sweepSpec(false);
    spec.checks = &none;
    Steps a;
    Steps b;
    explore(spec, 7, 6, &a);
    explore(spec, 7, 6, &b);
    EXPECT_FALSE(a.empty());
    EXPECT_EQ(a, b);
}

#endif
