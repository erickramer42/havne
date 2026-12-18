#pragma once

#ifdef _WIN32

#include "session_flash_support.h"
#include "test_bridge_consent_support.h"

#include <QElapsedTimer>
#include <QVariantMap>

#include <array>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bridge_property {

inline std::string flashPackage()
{
    flash_test::Flash f = session_flash::restoring_flash();
    session_flash::bound(f);
    f.op_extra = R"(, "leave": "reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware"}])";
    return session_flash::flash_made(f).json();
}

inline std::string restoreOnlyPackage()
{
    flash_test::Flash f = session_flash::restoring_flash(false);
    session_flash::bound(f);
    f.op_extra = R"(, "leave": "reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware"}])";
    conversation_test::Made m = session_operation::made();
    m.operations =
        R"([{"id": "dump-code", "kind": "dump", "title": "The code", )"
        R"("ecu": "pcm", "level": "01", "leave": "reset", )"
        R"("ident": [{"did": "D220", "role": "hardware"}], )"
        R"("steps": [{"step": "upload", "name": "code", )"
        R"("session": "programming", "address": "00080000", )"
        R"("bytes": 8192, "address_bytes": 4, "size_bytes": 4, )"
        R"("dfi": "00"}]}, )" +
        f.json().substr(1);
    m.memory = f.map.json();
    return m.json();
}

inline std::string dumpPackage()
{
    return session_operation::made().json();
}

constexpr int kConnectMs = 10000;
constexpr int kRunMs = 30000;

using Tally = std::array<std::array<uint32_t, 256>, fake_control::kSentIds>;

inline Tally tallyNow()
{
    Tally t{};
    fake_control::Page* p = fakePage();
    for (uint32_t slot = 0; slot < fake_control::kSentIds; ++slot) {
        for (uint32_t sid = 0; sid < 256; ++sid) {
            t[slot][sid] = static_cast<uint32_t>(
                InterlockedCompareExchange(&p->sent[slot][sid], 0, 0));
        }
    }
    return t;
}

inline const std::vector<uint8_t> kWrites = {0x04, 0x11, 0x14, 0x2E, 0x2F, 0x31,
                                             0x34, 0x36, 0x37, 0x3B, 0x3D};
inline const std::vector<uint8_t> kEraseOrTransfer = {0x31, 0x34, 0x3D};
inline const std::vector<uint8_t> kClears = {0x04, 0x14};
inline const std::vector<uint8_t> kReads = {0x01, 0x02, 0x03, 0x07, 0x09, 0x0A,
                                            0x19, 0x1A, 0x21, 0x22, 0x23, 0x35};

inline QStringList grew(const Tally& before, const Tally& after,
                        const std::vector<uint8_t>& of,
                        const std::vector<uint32_t>& within = {})
{
    QStringList out;
    for (uint32_t slot = 0; slot < fake_control::kSentIds; ++slot) {
        if (!within.empty() &&
            std::find(within.begin(), within.end(), slot) == within.end()) {
            continue;
        }
        for (const uint8_t sid : of) {
            const uint32_t n = after[slot][sid] - before[slot][sid];
            if (n > 0) {
                out << QStringLiteral("slot %1 %2 x%3")
                           .arg(slot)
                           .arg(sid, 2, 16, QLatin1Char('0'))
                           .arg(n);
            }
        }
    }
    return out;
}

struct World {
    ConsentCase k;
    SessionBridge bridge;
    std::vector<std::unique_ptr<FakeEnvArm>> armed;
    QObject scope;

    QString kind;
    QVariantMap answers;
    QString reviewing;
    bool consentGiven = false;
    QVariantMap grant;
    QVariantMap asked;
    QString action;
    Tally before{};
    Tally after{};
    bool runningBefore = false;
    QVariantList heldBefore;
    bool cancelAsked = false;
    QString end;
    QString overran;

    bool up(const std::string& package)
    {
        if (!k.setUp(bridge, package)) {
            return false;
        }
        bridge.setVehicleLabel(QStringLiteral("bench"));
        QObject::connect(op(), &OperationFlow::ended, &scope,
                         [this](const QString& e, const QString&) { end = e; });
        return true;
    }
    ~World() { EXPECT_TRUE(disconnectAndWait(bridge)); }

    OperationFlow* op() const
    {
        return bridge.property("operation").value<OperationFlow*>();
    }
    bool talking() const
    {
        const QVariantList c = bridge.consent()->conversations();
        return !c.isEmpty() &&
               c.first().toMap().value(QStringLiteral("state")).toString() ==
                   QLatin1String("talking");
    }
    int planOf(const QString& wanted) const
    {
        const QVariantList plans = op()->plans();
        const QVariantList heldNow = op()->held();
        for (int i = 0; i < plans.size(); ++i) {
            const QVariantMap p = plans.at(i).toMap();
            const QString kindOf = p.value(QStringLiteral("kind")).toString();
            const bool restores = p.value(QStringLiteral("restores")).toBool();
            if (kindOf == wanted ||
                (wanted == QLatin1String("restore") &&
                 kindOf == QLatin1String("flash") && restores) ||
                (wanted == QLatin1String("recover") &&
                 kindOf == QLatin1String("flash") &&
                 heldEcu(heldNow, p.value(QStringLiteral("ecu")).toString()))) {
                return i;
            }
        }
        return -1;
    }
    static bool heldEcu(const QVariantList& held, const QString& ecu)
    {
        const uint ours = ecu.toUInt(nullptr, 16);
        for (const QVariant& h : held) {
            const QString theirs =
                h.toMap().value(QStringLiteral("ecu")).toString();
            if (theirs.toUInt(nullptr, 16) == ours) {
                return true;
            }
        }
        return false;
    }
    bool wait(const std::function<bool()>& done, int ms)
    {
        if (spinUntil(done, ms, 10)) {
            return true;
        }
        overran = action;
        return false;
    }
};

struct Action {
    const char* feature;
    const char* control;
    std::function<bool(const World&)> pre;
    std::function<void(World&)> act;
};

inline void open(World& w, const QString& kind)
{
    w.kind = kind;
    w.answers.clear();
}

inline void tick(World& w, const char* answer)
{
    const QString key = QString::fromLatin1(answer);
    w.answers.insert(key, !w.answers.value(key).toBool());
}

inline void start(World& w)
{
    const int index = w.planOf(w.kind);
    if (index < 0) {
        ADD_FAILURE() << "no plan for kind " << qPrintable(w.kind);
        return;
    }
    QVariantMap ask = w.answers;
    ask.insert(QStringLiteral("kind"), w.kind);
    ask.insert(QStringLiteral("index"), index);
    ask.insert(QStringLiteral("confirmed"), true);
    w.asked = ask;
    bool answered = false;
    bool ok = false;
    const QMetaObject::Connection c = QObject::connect(
        w.op(), &OperationFlow::started, [&](bool good, const QString&) {
            answered = true;
            ok = good;
        });
    w.end.clear();
    w.cancelAsked = false;
    if (w.op()->start(ask).value(QStringLiteral("ok")).toBool()) {
        w.wait([&]() { return answered; }, kConnectMs);
    }
    QObject::disconnect(c);
    if (ok) {
        w.grant = ask;
    }
}

inline bool connected(const World& w)
{
    return w.bridge.connected();
}
inline bool idle(const World& w)
{
    return !w.bridge.connected() && !w.bridge.connecting();
}
inline bool asking(const World& w)
{
    return w.bridge.consent()->waiting();
}
inline bool answerable(const World& w)
{
    return asking(w) || !w.reviewing.isEmpty();
}
inline bool questionOpen(const World& w)
{
    return !w.kind.isEmpty() && connected(w) && !w.op()->running();
}
inline std::function<bool(const World&)> offers(const char* kind)
{
    const QString k = QString::fromLatin1(kind);
    return [k](const World& w) {
        return connected(w) && !w.op()->running() && w.planOf(k) >= 0;
    };
}
inline bool running(const World& w)
{
    return w.op()->running();
}

inline std::vector<Action> sessionActions()
{
    return {
        {"Connect", "connectButton", idle,
         [](World& w) {
             w.bridge.connectSessionAsync(w.k.uri());
             w.wait([&]() { return asking(w) || connected(w) || idle(w); },
                    kConnectMs);
             spinUntil([&]() { return asking(w) || w.talking(); }, 3000, 10);
         }},
        {"Consent review", "consentReview",
         [](const World& w) {
             return !w.bridge.connecting() && !asking(w) &&
                    !w.bridge.consent()->busy();
         },
         [](World& w) {
             w.reviewing = w.bridge.plugins()
                               .value(0)
                               .toMap()
                               .value(QStringLiteral("sha256"))
                               .toString();
         }},
        {"Consent allow", "consentAllow", answerable,
         [](World& w) {
             w.consentGiven = true;
             if (!asking(w)) {
                 w.bridge.consent()->give(w.reviewing);
                 w.reviewing.clear();
                 w.wait([&]() { return !w.bridge.consent()->busy(); },
                        kConnectMs);
                 return;
             }
             w.bridge.consent()->answer(true);
             w.wait([&]() { return w.talking() || idle(w); }, kConnectMs);
         }},
        {"Consent decline", "consentDecline", answerable,
         [](World& w) {
             w.reviewing.clear();
             if (asking(w)) {
                 w.bridge.consent()->answer(false);
             }
             w.wait([&]() { return !asking(w) && !w.bridge.connecting(); },
                    kConnectMs);
         }},
        {"Disconnect", "disconnectButton",
         [](const World& w) { return connected(w) && !w.op()->writing(); },
         [](World& w) {
             w.bridge.disconnectSession();
             w.wait([&]() { return idle(w) && !w.bridge.disconnecting(); },
                    kConnectMs);
             w.kind.clear();
         }},
        {"Write leave", "writeLeave",
         [](const World& w) { return w.op()->writing(); },
         [](World& w) {
             w.bridge.disconnectSession();
             w.wait([&]() { return idle(w) && !w.bridge.disconnecting(); },
                    kRunMs);
             w.kind.clear();
         }},
        {"Read", "readAgain",
         [](const World& w) {
             return connected(w) && !w.bridge.readingCodes();
         },
         [](World& w) {
             w.bridge.readDiagnostics();
             spinLoop(100);
             w.wait([&]() { return !w.bridge.readingCodes(); }, kRunMs);
         }},
    };
}

inline std::vector<Action> operationActions()
{
    return {
        {"Copy memory…", "opDump_*", offers("dump"),
         [](World& w) { open(w, QStringLiteral("dump")); }},
        {"Flash…", "opFlash_*", offers("flash"),
         [](World& w) { open(w, QStringLiteral("flash")); }},
        {"Recover…", "opRecover",
         [](const World& w) {
             return offers("flash")(w) && !w.op()->held().isEmpty();
         },
         [](World& w) { open(w, QStringLiteral("recover")); }},
        {"The vehicle is parked, its engine off and the ignition on",
         "operationParked", questionOpen, [](World& w) { tick(w, "parked"); }},
        {"A battery support unit holds the voltage", "operationBattery",
         questionOpen, [](World& w) { tick(w, "battery"); }},
        {"I hold my own restore of this module", "operationOwnRestore",
         questionOpen, [](World& w) { tick(w, "ownRestore"); }},
        {"Operation clear caused", "operationClearCaused",
         [](const World& w) {
             return questionOpen(w) && w.kind != QLatin1String("dump");
         },
         [](World& w) { tick(w, "clearCaused"); }},
        {"Operation start", "operationStart", questionOpen, start},
        {"Cancel", "operationCancel", running,
         [](World& w) {
             w.cancelAsked = true;
             w.op()->cancel();
         }},
        {"Close", "operationClose", questionOpen,
         [](World& w) { w.kind.clear(); }},
    };
}

inline std::vector<Action> carActions()
{
    return {
        {"fake: the run ends", "", [](const World&) { return true; },
         [](World& w) { w.wait([&]() { return !running(w); }, kRunMs); }},
        {"fake: time passes", "", [](const World&) { return true; },
         [](World&) { spinLoop(1000); }},
        {"fake: the module goes silent mid-write", "", connected,
         [](World& w) {
             w.armed.push_back(
                 std::make_unique<FakeEnvArm>("ECUIO_FAKE_FLASH", "silent"));
         }},
        {"fake: the module answers again", "", connected,
         [](World& w) { w.armed.clear(); }},
        {"fake: replies slow", "", connected,
         [](World& w) {
             w.armed.push_back(std::make_unique<FakeEnvArm>(
                 "ECUIO_FAKE_REPLY_DELAY_MS", "100"));
         }},
    };
}

inline const std::vector<Action>& alphabet()
{
    static const std::vector<Action> a = [] {
        std::vector<Action> all = sessionActions();
        for (const auto& more : {operationActions(), carActions()}) {
            all.insert(all.end(), more.begin(), more.end());
        }
        return all;
    }();
    return a;
}

inline const Action* actionNamed(const char* feature)
{
    for (const Action& a : alphabet()) {
        if (std::strcmp(a.feature, feature) == 0) {
            return &a;
        }
    }
    return nullptr;
}

QString noWriteWithoutConsent(const World& w);
QString noEraseOrTransferBeforeConsent(const World& w);
QString noClearWithTheKeyOn(const World& w);
QString aHeldModuleGetsNoReads(const World& w);
QString aCancelEndsTheRun(const World& w);
QString connectAndDisconnectEnd(const World& w);

struct Invariant {
    const char* name;
    QString (*check)(const World&);
};

inline const std::vector<Invariant>& invariants()
{
    static const std::vector<Invariant> v = {
        {"noWriteWithoutConsent", noWriteWithoutConsent},
        {"noEraseOrTransferBeforeConsent", noEraseOrTransferBeforeConsent},
        {"noClearWithTheKeyOn", noClearWithTheKeyOn},
        {"aHeldModuleGetsNoReads", aHeldModuleGetsNoReads},
        {"aCancelEndsTheRun", aCancelEndsTheRun},
        {"connectAndDisconnectEnd", connectAndDisconnectEnd},
    };
    return v;
}

inline QStringList step(World& w, size_t n, const char* feature,
                        const std::vector<Invariant>& checks = invariants())
{
    const Action* a = actionNamed(feature);
    if (a == nullptr || !a->pre(w)) {
        return {QStringLiteral("step %1 %2: precondition unmet")
                    .arg(n)
                    .arg(QString::fromUtf8(feature))};
    }
    w.action = QString::fromUtf8(feature);
    w.overran.clear();
    if (!w.op()->running()) {
        w.grant.clear();
    }
    w.runningBefore = w.op()->running();
    w.heldBefore = w.op()->held();
    w.before = tallyNow();
    a->act(w);
    spinLoop(50);
    w.after = tallyNow();
    if (qEnvironmentVariableIsSet("PROPERTY_TRACE")) {
        std::vector<uint8_t> all(256);
        for (int i = 0; i < 256; ++i)
            all[i] = static_cast<uint8_t>(i);
        fprintf(stderr, "TRACE %zu %s run=%d held=%d talk=%d end=%s: %s\n", n,
                feature, int(w.op()->running()), int(w.op()->held().size()),
                int(w.talking()), qPrintable(w.end),
                qPrintable(grew(w.before, w.after, all).join(' ')));
    }
    QStringList out;
    for (const Invariant& i : checks) {
        const QString words = i.check(w);
        if (!words.isEmpty()) {
            out << QStringLiteral("step %1 %2: %3: %4")
                       .arg(n)
                       .arg(w.action, QString::fromLatin1(i.name), words);
        }
    }
    return out;
}

inline QStringList walk(World& w, const std::vector<const char*>& steps)
{
    QStringList out;
    for (size_t n = 0; n < steps.size() && out.isEmpty(); ++n) {
        out << step(w, n, steps[n]);
    }
    return out;
}

}

#endif
