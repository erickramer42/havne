#ifdef _WIN32
#include "bridge_property_support.h"
#endif

#include <gtest/gtest.h>

#ifdef _WIN32

namespace bridge_property {

QString noWriteWithoutConsent(const World& w)
{
    const QStringList sent = grew(w.before, w.after, kWrites);
    if (sent.isEmpty() || (w.consentGiven && !w.grant.isEmpty())) {
        return {};
    }
    return (w.consentGiven ? QStringLiteral("no confirmed start: ")
                           : QStringLiteral("the plugin isn't allowed: ")) +
           sent.join(QStringLiteral(", "));
}

QString noEraseOrTransferBeforeConsent(const World& w)
{
    const QStringList sent = grew(w.before, w.after, kEraseOrTransfer);
    if (sent.isEmpty()) {
        return {};
    }
    const QVariantMap plan =
        w.op()
            ->plans()
            .value(w.grant.value(QStringLiteral("index")).toInt())
            .toMap();
    const bool writes = w.asked.value(QStringLiteral("kind")).toString() !=
                            QLatin1String("dump") ||
                        plan.value(QStringLiteral("writes")).toBool();
    if (!w.grant.isEmpty() && writes &&
        w.grant.value(QStringLiteral("parked")).toBool()) {
        return {};
    }
    return QStringLiteral("not a parked writing run: ") +
           sent.join(QStringLiteral(", "));
}

QString aWriteClearsOnceWhole(const World& w)
{
    const QStringList sent = grew(w.before, w.after, kClears);
    if (sent.isEmpty()) {
        return {};
    }
    if (w.grant.isEmpty()) {
        return QStringLiteral("no confirmed run: ") +
               sent.join(QStringLiteral(", "));
    }
    const QVariantMap s = w.op()->state();
    const int sectors = s.value(QStringLiteral("sectors")).toInt();
    if (w.grant.value(QStringLiteral("kind")).toString() ==
            QLatin1String("dump") ||
        (sectors > 0 &&
         s.value(QStringLiteral("sectorsDone")).toInt() == sectors)) {
        return {};
    }
    return QStringLiteral("a write not yet whole: ") +
           sent.join(QStringLiteral(", "));
}

QString aHeldModuleGetsNoReads(const World& w)
{
    const bool recoverRun = w.asked.value(QStringLiteral("kind")).toString() ==
                                QLatin1String("recover") &&
                            (w.runningBefore || w.op()->running() ||
                             w.action == QLatin1String("Operation start"));
    if (recoverRun) {
        return {};
    }
    QStringList out;
    for (const QVariant& h : w.heldBefore) {
        const uint32_t reply = h.toMap()
                                   .value(QStringLiteral("ecu"))
                                   .toString()
                                   .toUInt(nullptr, 16);
        out << grew(w.before, w.after, kReads,
                    {fake_control::sent_slot(reply - 8)});
    }
    return out.isEmpty() ? QString()
                         : QStringLiteral("held, yet read: ") +
                               out.join(QStringLiteral(", "));
}

QString aCancelEndsTheRun(const World& w)
{
    if (!w.cancelAsked) {
        return {};
    }
    if (!w.overran.isEmpty() && w.op()->running()) {
        return QStringLiteral("still running %1 ms after its cancel")
            .arg(kRunMs);
    }
    if (!w.op()->running() && w.end.isEmpty()) {
        return QStringLiteral("ended with no end");
    }
    return {};
}

QString connectAndDisconnectEnd(const World& w)
{
    static const QStringList bounded = {
        QStringLiteral("Connect"), QStringLiteral("Consent allow"),
        QStringLiteral("Consent decline"), QStringLiteral("Disconnect"),
        QStringLiteral("Write leave")};
    if (w.overran.isEmpty() || !bounded.contains(w.overran)) {
        return {};
    }
    return QStringLiteral("didn't end within its bound");
}

}

using namespace bridge_property;

namespace {

uint32_t sentTo(const World& w, uint32_t id, const std::vector<uint8_t>& sids)
{
    uint32_t n = 0;
    for (const uint8_t s : sids) {
        n += w.after[fake_control::sent_slot(id)][s];
    }
    return n;
}

}

TEST(BridgePropertyTest, NoWriteWithoutConsent)
{
    World w;
    ASSERT_TRUE(w.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    EXPECT_EQ(
        walk(w, {"Connect", "Consent decline", "fake: time passes", "Flash…",
                 "The vehicle is parked, its engine off and the "
                 "ignition on",
                 "A battery support unit holds the voltage", "Operation start",
                 "fake: the run ends", "Disconnect", "Consent review",
                 "Consent allow", "Connect", "Flash…",
                 "The vehicle is parked, its engine off and the "
                 "ignition on",
                 "A battery support unit holds the voltage", "Operation start",
                 "fake: the run ends", "Disconnect"})
            .join('\n')
            .toStdString(),
        "");
    EXPECT_EQ(w.end, QStringLiteral("written"));
    EXPECT_GT(sentTo(w, 0x7E0, kEraseOrTransfer), 0u)
        << "the checker saw writes";
}

TEST(BridgePropertyTest, NoEraseOrTransferBeforeConsent)
{
    World w;
    ASSERT_TRUE(w.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    EXPECT_EQ(
        walk(w, {"Connect", "Consent allow", "Flash…",
                 "A battery support unit holds the voltage", "Operation start",
                 "fake: time passes", "Close", "Flash…",
                 "The vehicle is parked, its engine off and the "
                 "ignition on",
                 "A battery support unit holds the voltage", "Operation start",
                 "fake: the run ends"})
            .join('\n')
            .toStdString(),
        "");
    EXPECT_EQ(w.end, QStringLiteral("written"));
}

TEST(BridgePropertyTest, NoClearWithTheKeyOn)
{
    session_operation::PlanShape p;
    p.extra = R"("close": "ignition_off", "closing": [{"request": "04"}, )"
              R"({"request": "14 FF FF FF"}], )";
    World w;
    ASSERT_TRUE(w.up(session_operation::made({}, p).json()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    const Tally start = tallyNow();
    ASSERT_EQ(
        walk(w, {"Connect", "Consent allow", "Copy memory…",
                 "The vehicle is parked, its engine off and the "
                 "ignition on",
                 "A battery support unit holds the voltage", "Operation start"})
            .join('\n')
            .toStdString(),
        "");
    ASSERT_TRUE(w.wait(
        [&]() {
            return w.op()->state().value(QStringLiteral("phase")) ==
                   QLatin1String("ignition_off");
        },
        kRunMs));
    EXPECT_EQ(walk(w, {"fake: time passes", "fake: time passes", "Cancel",
                       "fake: the run ends"})
                  .join('\n')
                  .toStdString(),
              "");
    EXPECT_EQ(w.end, QStringLiteral("saved"));
    EXPECT_EQ(grew(start, tallyNow(), kClears).join(' ').toStdString(), "")
        << "the fake's key never goes off, so the close sends no clear";
}

TEST(BridgePropertyTest, AHeldModuleGetsNoReads)
{
    World w;
    ASSERT_TRUE(w.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    EXPECT_EQ(
        walk(w, {"Connect", "Consent allow",
                 "fake: the module goes silent mid-write", "Flash…",
                 "The vehicle is parked, its engine off and the "
                 "ignition on",
                 "A battery support unit holds the voltage", "Operation start",
                 "fake: the run ends", "Read", "fake: time passes"})
            .join('\n')
            .toStdString(),
        "");
    EXPECT_EQ(w.end, QStringLiteral("recovery_needed"));
    EXPECT_EQ(w.op()->held().size(), 1);
}

TEST(BridgePropertyTest, AHeldModuleIsCheckedAgainOnceARecoverRunEnds)
{
    World w;
    ASSERT_TRUE(w.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    EXPECT_EQ(walk(w, {"Connect", "Consent allow",
                       "fake: the module goes silent mid-write", "Flash…",
                       "The vehicle is parked, its engine off and the "
                       "ignition on",
                       "A battery support unit holds the voltage",
                       "Operation start", "fake: the run ends", "Recover…",
                       "Operation start", "fake: the run ends", "Read"})
                  .join('\n')
                  .toStdString(),
              "");
    ASSERT_EQ(w.asked.value(QStringLiteral("kind")).toString(),
              QStringLiteral("recover"));
    ASSERT_FALSE(w.op()->running());
    ASSERT_EQ(w.heldBefore.size(), 1);
    EXPECT_EQ(aHeldModuleGetsNoReads(w).toStdString(), "");

    const uint32_t reply = w.heldBefore.first()
                               .toMap()
                               .value(QStringLiteral("ecu"))
                               .toString()
                               .toUInt(nullptr, 16);
    w.before = tallyNow();
    w.after = w.before;
    w.after[fake_control::sent_slot(reply - 8)][0x22]++;
    EXPECT_NE(aHeldModuleGetsNoReads(w).toStdString(), "");
}

TEST(BridgePropertyTest, ARecoverStartsWithTheFlashPlansIndex)
{
    World w;
    ASSERT_TRUE(w.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    EXPECT_EQ(
        walk(w, {"Connect", "Consent allow",
                 "fake: the module goes silent mid-write", "Flash…",
                 "The vehicle is parked, its engine off and the "
                 "ignition on",
                 "A battery support unit holds the voltage", "Operation start",
                 "fake: the run ends", "Recover…", "Operation start"})
            .join('\n')
            .toStdString(),
        "");
    const int flash = w.planOf(QStringLiteral("flash"));
    ASSERT_GE(flash, 0);
    EXPECT_EQ(w.planOf(QStringLiteral("recover")), flash);
    EXPECT_EQ(w.asked.value(QStringLiteral("kind")).toString(),
              QStringLiteral("recover"));
    EXPECT_EQ(w.asked.value(QStringLiteral("index")).toInt(), flash);
}

TEST(BridgePropertyTest, ACancelEndsTheRun)
{
    World w;
    ASSERT_TRUE(w.up(dumpPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    EXPECT_EQ(walk(w, {"Connect", "Consent allow", "fake: replies slow",
                       "Copy memory…", "Operation start", "Cancel",
                       "fake: the run ends"})
                  .join('\n')
                  .toStdString(),
              "");
    EXPECT_EQ(w.end, QStringLiteral("canceled"));
}

TEST(BridgePropertyTest, ConnectAndDisconnectEnd)
{
    World w;
    ASSERT_TRUE(w.up(dumpPackage()));
    EXPECT_EQ(walk(w, {"Connect", "Consent allow", "Read", "Disconnect",
                       "Connect", "Disconnect", "Connect", "Disconnect"})
                  .join('\n')
                  .toStdString(),
              "");
}

#endif
