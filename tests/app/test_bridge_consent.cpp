#if defined(_WIN32) || defined(__linux__)
#include "../conversation_session_support.h"
#include "../core/operation/operation_plan_support.h"
#include "../core/plugin/plugin_flash_support.h"
#endif

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <future>
#include <thread>

#include "operation/consent_words.h"
#include "bridge/sessionbridge.h"
#include "settings_home.h"
#include "bridge_support.h"
#include "test_bridge_consent_support.h"

#ifdef _WIN32
#include "../fakes/fake_control.h"
#endif

namespace {

QString cleaned(const QString& path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
}

} // namespace

TEST(BridgeTest, ConsentStoresAreTheClisAndItsScreenAndUnlockNeedNoCar)
{
    {
        SettingsDirScope scope;
        ASSERT_TRUE(scope.valid());
        for (const char* name : {"consent.json", "security.json"}) {
            EXPECT_EQ(cleaned(QString::fromStdString(cli::settings_file(name))),
                      cleaned(ConsentFlow::storePath(name)))
                << name;
        }
        const QByteArray before = qgetenv("HAVNE_SETTINGS_DIR");
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        qunsetenv("HAVNE_SETTINGS_DIR");
        QCoreApplication::setOrganizationName(QStringLiteral("Havne"));
        QCoreApplication::setApplicationName(QStringLiteral("Havne"));
        const QString cli =
            QString::fromStdString(cli::settings_file("consent.json"));
        const QString ours = ConsentFlow::storePath("consent.json");
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
        qputenv("HAVNE_SETTINGS_DIR", before);
        EXPECT_FALSE(ours.isEmpty());
        EXPECT_EQ(cleaned(cli), cleaned(ours));
    }
    ecuio_channel_conversation_t report{};
    report.rx_id = 0x7E8;
    report.level = 1;
    uint32_t ends = 0;
    uint8_t seen = 0;
    const auto said = [&](uint8_t unlock, uint32_t ended, uint8_t nrc) {
        report.unlock = unlock;
        report.words_ended = ended;
        report.nrc = nrc;
        return ConsentFlow::outcomeLine(report, ends, seen).toStdString();
    };
    EXPECT_EQ(said(ECUIO_UNLOCK_FAILED, 1, 0x35),
              "ECU 0x7E8: The module refused the key for level 0x01: invalid "
              "key (0x35)");
    EXPECT_EQ(said(ECUIO_UNLOCK_FAILED, 1, 0x35), "");
    EXPECT_EQ(said(ECUIO_UNLOCK_FAILED, 2, 0),
              "ECU 0x7E8: The module didn't take the key for level 0x01");
    EXPECT_EQ(said(ECUIO_UNLOCK_UNLOCKED, 3, 0),
              "ECU 0x7E8: Unlocked, level 0x01");
    EXPECT_EQ(said(ECUIO_UNLOCK_LOST, 3, 0),
              "ECU 0x7E8: Locked again; the module locks when a session ends");
#if defined(_WIN32) || defined(__linux__)
    {
        const auto keys = [](const std::string& json, QStringList* classes) {
            conversation_test::Plugin p = conversation_test::load_packed(json);
            uint32_t set = 0;
            classes->clear();
            EXPECT_TRUE(p && ConsentFlow::classesOf(p.get(), &set, classes));
            QStringList out;
            for (const QVariant& l : ConsentFlow::linesOf(
                     set, QStringLiteral("Talker"), QStringLiteral("1.0.0"))) {
                out << l.toMap().value(QStringLiteral("key")).toString();
            }
            return out;
        };
        QStringList classes;
        const QStringList talker =
            keys(conversation_session::made3().json(), &classes);
        EXPECT_EQ(classes, QStringList{QStringLiteral("conversation")});
        const QStringList shown = {QStringLiteral("asks"),
                                   QStringLiteral("blurb-plugin"),
                                   QStringLiteral("this-version"),
                                   QStringLiteral("not-a-confirmation")};
        EXPECT_EQ(talker, shown);
        EXPECT_EQ(keys(session_operation::made().json(), &classes), shown);
        EXPECT_EQ(classes, (QStringList{QStringLiteral("conversation"),
                                        QStringLiteral("read")}));
        EXPECT_EQ(keys(flash_test::made(flash_test::Flash()).json(), &classes),
                  shown);
        EXPECT_EQ(classes, (QStringList{QStringLiteral("conversation"),
                                        QStringLiteral("write")}));
        PluginStore store;
        QStringList unlock;
        for (const QVariant& l : ConsentFlow(&store).unlockLines()) {
            unlock << l.toMap().value(QStringLiteral("key")).toString();
        }
        EXPECT_EQ(unlock, (QStringList{QStringLiteral("engine-state"),
                                       QStringLiteral("lockout")}));
        const QString name = QStringLiteral("Talker");
        const QString version = QStringLiteral("1.0.0");
        EXPECT_EQ(ConsentFlow::titleOf(ECUIO_CONSENT_SET_CONVERSATION,
                                       ECUIO_CONSENT_PART_TITLE, name, version),
                  QStringLiteral("Allow this plugin to talk to your car?"));
        EXPECT_EQ(
            ConsentFlow::titleOf(ECUIO_CONSENT_SET_CONVERSATION |
                                     ECUIO_CONSENT_SET_READ,
                                 ECUIO_CONSENT_PART_ALLOW, name, version),
            QStringLiteral(
                "Allow Talker 1.0.0 to unlock and read your car's modules."));
        EXPECT_EQ(
            ConsentFlow::titleOf(0, ECUIO_CONSENT_PART_TITLE, name, version),
            QString());

        conversation_test::Made data = conversation_session::made3();
        data.has_group = false;
        data.has_code = false;
        data.has_binary = false;
        data.tiers = R"(["data"])";
        EXPECT_TRUE(keys(data.json(), &classes).isEmpty())
            << "no conversation's";
        EXPECT_TRUE(classes.isEmpty());
    }
#endif
    {
        SessionBridge bridge;
        bool once = false;
        QObject::connect(&bridge, &SessionBridge::connectedChanged,
                         [&](bool connected) {
                             if (connected && !once) {
                                 once = true;
                                 bridge.disconnectSession();
                             }
                         });
        EXPECT_TRUE(connectNow(bridge, QStringLiteral("mock://")).isEmpty());
        ASSERT_TRUE(once);
        ASSERT_TRUE(
            spinUntil([&]() { return !bridge.disconnecting(); }, 5000, 10));
        const QVariantMap r = bridge.consent()->unlock(0, 1);
        EXPECT_FALSE(r.value(QStringLiteral("ok")).toBool());
        EXPECT_EQ(r.value(QStringLiteral("words")).toString(),
                  QStringLiteral("No such module"));
    }
}

TEST(BridgeTest, AConnectWaitingOnAStalledConsentWorkerLeavesTheGuiTurning)
{
    struct Gate {
        std::promise<void> promise;
        bool opened = false;
        void open()
        {
            if (!opened) {
                opened = true;
                promise.set_value();
            }
        }
        ~Gate() { open(); }
    };
    SessionBridge bridge;
    Gate gate;
    const std::shared_future<void> held = gate.promise.get_future().share();
    std::atomic<bool> stalled{false};
    bridge.consent()->runJob(
        [held, &stalled]() {
            stalled = true;
            held.wait();
            return QVariantMap{};
        },
        [](const QVariantMap&) {});
    ASSERT_TRUE(spinUntil([&]() { return stalled.load(); }, 5000, 1));
    bridge.connectSessionAsync(QStringLiteral("mock://"));
    bool turned = false;
    QTimer::singleShot(0, &bridge, [&turned]() { turned = true; });
    ASSERT_TRUE(spinUntil([&]() { return turned; }, 5000, 1));
    EXPECT_TRUE(bridge.connecting());
    EXPECT_FALSE(bridge.connected());
    gate.open();
    ASSERT_TRUE(spinUntil([&]() { return bridge.connected(); }, 5000, 10));
    EXPECT_TRUE(disconnectAndWait(bridge));
}

TEST(BridgeTest, TwoThreadsPostingFirstStartOneConsentWorker)
{
    PluginStore store;
    for (int round = 0; round < 50; ++round) {
        ConsentFlow flow(&store);
        std::atomic<int> ready{0};
        std::atomic<bool> ran{false};
        std::thread connect([&]() {
            ++ready;
            while (ready.load() < 2) {
            }
            flow.applyFound(nullptr, ConsentNeed{});
        });
        ++ready;
        while (ready.load() < 2) {
        }
        flow.runJob(
            [&ran]() {
                ran = true;
                return QVariantMap{};
            },
            [](const QVariantMap&) {});
        connect.join();
        flow.drain();
        ASSERT_TRUE(ran.load()) << "round " << round;
    }
}

#if defined(_WIN32) || defined(__linux__)

TEST(BridgeTest, AnUnlocksWordsFollowItsRefusalNotTheIdentityAfter)
{
    QTemporaryDir folder;
    ASSERT_TRUE(folder.isValid());
    const std::string path =
        folder.filePath(QStringLiteral("store.json")).toStdString();
    const conversation_session::DoorOpen door;
    conversation_session::Bound b;
    conversation_session::Bench bench;
    ASSERT_NO_FATAL_FAILURE(
        conversation_session::make_session(&b, conversation_session::made()));
    ecuio_session_t* s = b.session.get();
    ASSERT_EQ(ecuio_session_security_store(s, path.c_str(), ""), ECUIO_OK);
    ASSERT_EQ(ecuio_conversation_bind(s), ECUIO_OK);
    ASSERT_NO_FATAL_FAILURE(bench.start(s));
    bench.passes(8);
    ecuio_identity_item_t& serial = s->identity[0].list[s->identity[0].items++];
    serial.request[0] = 0x22;
    serial.request[1] = 0xF1;
    serial.request[2] = 0x8C;
    serial.length = 3;
    const auto said = [&](uint8_t level) {
        ecuio_channel_conversation_t r{};
        EXPECT_EQ(ecuio_session_get_channel_conversation(s, 0, &r), ECUIO_OK);
        ecuio_unlock_answer_t answer{};
        const ecuio_status_t rc = ecuio_session_security_unlock_ex(
            s, 0, level, r.generation, &answer);
        const QString why = QString::fromUtf8(ecuio_last_error_detail());
        const bool named = serial.outcome == ECUIO_IDENTITY_ANSWERED;
        serial.outcome =
            named ? ECUIO_IDENTITY_REFUSED : ECUIO_IDENTITY_ANSWERED;
        std::snprintf(serial.text, sizeof serial.text, "%s",
                      named ? "" : "SN1");
        serial.text_length = static_cast<uint8_t>(std::strlen(serial.text));
        EXPECT_EQ(rc, ECUIO_ERR_INVALID_ARGUMENT);
        return consentwords::unlock(rc, answer, why).toStdString();
    };
    serial.outcome = ECUIO_IDENTITY_REFUSED;
    const std::string noName = said(0x01);
    EXPECT_NE(noName.find("Settings, Vehicle"), std::string::npos) << noName;
    EXPECT_EQ(noName.find("no label was given"), std::string::npos) << noName;
    EXPECT_EQ(said(0x03),
              "Unlock refused: the plugin declares no security level 03 for "
              "this module");
}

#endif

#ifdef _WIN32

TEST(BridgeTest, AConnectWaitsForConsentThenStartsAsData)
{
    ConsentCase k;
    {
        SessionBridge bridge;
        ASSERT_TRUE(k.setUp(bridge));
        bridge.connectSessionAsync(k.uri());
        ASSERT_TRUE(waitsForConsent(bridge));
        EXPECT_TRUE(bridge.connecting());
        EXPECT_FALSE(bridge.connected());
        const QVariantMap ask = bridge.consent()->ask();
        EXPECT_EQ(ask.value(QStringLiteral("fingerprint")).toString(), k.print);
        EXPECT_EQ(ask.value(QStringLiteral("fingerprintShort")).toString().remove(' '),
                  k.print.left(16));
        EXPECT_EQ(ask.value(QStringLiteral("terms")).toString(),
                  QStringLiteral("Use at your own risk."));
        EXPECT_FALSE(ask.value(QStringLiteral("lines")).toList().isEmpty());
        EXPECT_TRUE(ask.value(QStringLiteral("changed")).toMap().isEmpty());
        bridge.consent()->answer(false);
        ASSERT_TRUE(connects(bridge));
        EXPECT_FALSE(talks(bridge, 1500));
        EXPECT_TRUE(k.logged(QStringLiteral("Consent declined:")));
        EXPECT_TRUE(recordsOf(bridge).isEmpty());
        EXPECT_TRUE(disconnectAndWait(bridge));
    }
    SessionBridge bridge;
    k.watch(bridge);
    bridge.consent()->setLimitForTesting(300);
    bridge.connectSessionAsync(k.uri());
    ASSERT_TRUE(waitsForConsent(bridge));
    ASSERT_TRUE(connects(bridge));
    EXPECT_FALSE(bridge.consent()->waiting());
    EXPECT_TRUE(k.logged(QStringLiteral("No answer in")));
    EXPECT_FALSE(talks(bridge, 1000));
    EXPECT_TRUE(recordsOf(bridge).isEmpty());
    EXPECT_TRUE(disconnectAndWait(bridge));
}

TEST(BridgeTest, TheConsentScreenIsJudgedAgainAfterCreate)
{
    ConsentCase k;
    SessionBridge bridge;
    ASSERT_TRUE(k.setUp(bridge));
    conversation_session::DoorOpen open;
    bridge.connectSessionAsync(k.uri());
    ASSERT_TRUE(connects(bridge));
    EXPECT_FALSE(bridge.consent()->waiting());
    EXPECT_FALSE(k.logged(QStringLiteral("Consent asked:")));
    EXPECT_TRUE(talks(bridge, 10000));
    EXPECT_TRUE(recordsOf(bridge).isEmpty());
    EXPECT_TRUE(disconnectAndWait(bridge));
}

TEST(BridgeTest, ADeclineIsRememberedForTheRun)
{
    ConsentCase k;
    {
        SessionBridge bridge;
        ASSERT_TRUE(k.setUp(bridge));
        const auto review = [&]() { return bridge.consent()->screenFor(k.sha); };
        ASSERT_FALSE(review().isEmpty());
        EXPECT_FALSE(review().value(QStringLiteral("declined")).toBool());
        ASSERT_TRUE(answersConsent(bridge, k.uri(), false));
        ASSERT_TRUE(disconnectAndWait(bridge));
        EXPECT_TRUE(review().value(QStringLiteral("declined")).toBool())
            << "Review words the run's decline";
        EXPECT_EQ(review().value(QStringLiteral("again")).toString(), QString());
        k.log.clear();
        bridge.connectSessionAsync(k.uri());
        ASSERT_TRUE(connects(bridge));
        EXPECT_FALSE(k.logged(QStringLiteral("Consent asked:")));
        EXPECT_TRUE(k.logged(QStringLiteral("Consent declined earlier:")));
        EXPECT_TRUE(disconnectAndWait(bridge));
    }
    SessionBridge bridge;
    ASSERT_TRUE(answersConsent(bridge, k.uri(), false));
    EXPECT_TRUE(disconnectAndWait(bridge));
}

TEST(BridgeTest, AllowAppliesAndAWithdrawAsksAgain)
{
    ConsentCase k;
    SessionBridge bridge;
    ASSERT_TRUE(k.setUp(bridge));
    ASSERT_TRUE(answersConsent(bridge, k.uri(), true));
    EXPECT_TRUE(k.logged(QStringLiteral("Consent given:")));
    const QVariantList given = recordsOf(bridge);
    ASSERT_EQ(given.size(), 1);
    EXPECT_EQ(
        given.first().toMap().value(QStringLiteral("fingerprint")).toString(),
        k.print);
    EXPECT_EQ(bridge.consent()->againWords(k.print,
                                           ECUIO_CONSENT_SET_CONVERSATION),
              QString());
    EXPECT_FALSE(bridge.consent()
                     ->againWords(k.print, ECUIO_CONSENT_SET_CONVERSATION |
                                               ECUIO_CONSENT_SET_WRITE)
                     .isEmpty());
    EXPECT_EQ(bridge.consent()->againWords(QString(64, QLatin1Char('b')),
                                           ECUIO_CONSENT_SET_WRITE),
              QString());
    ASSERT_TRUE(disconnectAndWait(bridge));
    bridge.connectSessionAsync(k.uri());
    ASSERT_TRUE(connects(bridge));
    EXPECT_TRUE(k.logged(QStringLiteral("Consent applied:")));
    EXPECT_TRUE(talks(bridge, 10000));
    ASSERT_TRUE(disconnectAndWait(bridge));
    bool withdrawn = false;
    QObject::connect(bridge.consent(), &ConsentFlow::withdrawn,
                     [&](bool ok, const QString&) { withdrawn = ok; });
    bridge.consent()->withdraw(QStringLiteral("talker"), k.print);
    ASSERT_TRUE(spinUntil([&]() { return withdrawn; }, 5000, 10));
    EXPECT_TRUE(recordsOf(bridge).isEmpty());
    ASSERT_TRUE(answersConsent(bridge, k.uri(), false));
    EXPECT_TRUE(disconnectAndWait(bridge));
}

TEST(BridgeTest, AnOwnFilesRecordIsListedByNameAndWithdrawnByItsPrint)
{
    SettingsDirScope scope;
    ASSERT_TRUE(scope.valid());
    const QString print(64, QLatin1Char('a'));
    QFile f(QDir(qEnvironmentVariable("HAVNE_SETTINGS_DIR"))
                .filePath(QStringLiteral("consent.json")));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(QStringLiteral("{\"havne_consent_store\":1,\"entries\":[{\"file\":"
                           "\"My car.json\",\"fingerprint\":\"%1\","
                           "\"given_utc\":1700000000}]}")
                .arg(print)
                .toUtf8());
    f.close();
    SessionBridge bridge;
    const QVariantList records = recordsOf(bridge);
    ASSERT_EQ(records.size(), 1);
    const QVariantMap r = records.first().toMap();
    EXPECT_EQ(r.value(QStringLiteral("name")).toString(),
              QStringLiteral("My car.json"));
    EXPECT_TRUE(r.value(QStringLiteral("file")).toBool());
    EXPECT_EQ(r.value(QStringLiteral("id")).toString(), QString());
    EXPECT_FALSE(bridge.consent()
                     ->againWords(print, ECUIO_CONSENT_SET_CONVERSATION)
                     .isEmpty())
        << "a record from before the words' version is asked again";
    bool withdrawn = false;
    QObject::connect(bridge.consent(), &ConsentFlow::withdrawn,
                     [&](bool ok, const QString&) { withdrawn = ok; });
    bridge.consent()->withdraw(QString(), print);
    ASSERT_TRUE(spinUntil([&]() { return withdrawn; }, 5000, 10));
    EXPECT_TRUE(recordsOf(bridge).isEmpty());
}

TEST(BridgeTest, AnUnlockIsAskedOnceOffTheGuiThread)
{
    ConsentCase k;
    SessionBridge bridge;
    ASSERT_TRUE(k.setUp(bridge));
    const FakeEnvArm strict("ECUIO_FAKE_SECURITY_STRICT", "1");
    bridge.setVehicleLabel(QStringLiteral("Bench car"));
    ASSERT_TRUE(answersConsent(bridge, k.uri(), true));
    ASSERT_TRUE(talks(bridge, 10000));
    int answers = 0;
    bool asked = false;
    QObject::connect(bridge.consent(), &ConsentFlow::unlockAnswered,
                     [&](int, bool ok, const QString&) {
                         ++answers;
                         asked = ok;
                     });
    EXPECT_EQ(bridge.consent()->conversations().first().toMap()
                  .value(QStringLiteral("unlock")).toString(),
              QStringLiteral("none"));
    const QVariantMap first = bridge.consent()->unlock(0, 1);
    EXPECT_TRUE(first.value(QStringLiteral("ok")).toBool());
    const QVariantMap second = bridge.consent()->unlock(0, 1);
    EXPECT_FALSE(second.value(QStringLiteral("ok")).toBool());
    EXPECT_EQ(second.value(QStringLiteral("words")).toString(),
              QStringLiteral("An unlock is under way"));
    ASSERT_TRUE(spinUntil([&]() { return answers > 0; }, 5000, 10));
    EXPECT_TRUE(asked);
    const Qt::HANDLE worker = bridge.consent()->unlockThreadForTesting();
    EXPECT_NE(worker, nullptr);
    EXPECT_NE(worker, QThread::currentThreadId());
    EXPECT_TRUE(spinUntil(
        [&]() {
            const QVariantList c = bridge.consent()->conversations();
            return !c.isEmpty() &&
                   c.first().toMap().value(QStringLiteral("unlock")).toString() ==
                       QLatin1String("unlocked");
        },
        10000, 20));
    spinLoop(300);
    EXPECT_EQ(answers, 1);
    const QVariantMap row = bridge.consent()->conversations().first().toMap();
    EXPECT_EQ(row.value(QStringLiteral("failed")).toLongLong(), 0);
    EXPECT_TRUE(row.value(QStringLiteral("kept")).toBool());
    EXPECT_EQ(row.value(QStringLiteral("ecu")).toString(), QStringLiteral("pcm"));
    EXPECT_TRUE(disconnectAndWait(bridge));
}

TEST(BridgeTest, AnUnlockQueuedBeforeADisconnectIsNeverAsked)
{
    ConsentCase k;
    SessionBridge bridge;
    ASSERT_TRUE(k.setUp(bridge));
    bridge.setVehicleLabel(QStringLiteral("Bench car"));
    ASSERT_TRUE(answersConsent(bridge, k.uri(), true));
    ASSERT_TRUE(talks(bridge, 10000));
    std::promise<void> gate;
    const std::shared_future<void> open = gate.get_future().share();
    bridge.consent()->runJob(
        [open]() {
            open.wait();
            return QVariantMap{};
        },
        [](const QVariantMap&) {});
    int answers = 0;
    bool ok = true;
    QString words;
    QObject::connect(bridge.consent(), &ConsentFlow::unlockAnswered,
                     [&](int channel, bool o, const QString& w) {
                         EXPECT_EQ(channel, 0);
                         ++answers;
                         ok = o;
                         words = w;
                     });
    EXPECT_TRUE(
        bridge.consent()->unlock(0, 1).value(QStringLiteral("ok")).toBool());
    bridge.disconnectSession();
    gate.set_value();
    ASSERT_TRUE(spinUntil(
        [&]() { return !bridge.disconnecting() && answers > 0; }, 5000, 10));
    EXPECT_EQ(bridge.consent()->unlockThreadForTesting(), nullptr);
    EXPECT_EQ(answers, 1);
    EXPECT_FALSE(ok);
    EXPECT_EQ(words.toStdString(), "Unlock not asked: the session ended first");
    EXPECT_FALSE(bridge.consent()->busy());
}

TEST(BridgeTest, AnUnlockWithNoVehicleNamedSaysHowToNameOne)
{
    ConsentCase k;
    SessionBridge bridge;
    ASSERT_TRUE(k.setUp(bridge));
    ASSERT_TRUE(answersConsent(bridge, k.uri(), true));
    ASSERT_TRUE(talks(bridge, 10000));
    QString words;
    bool answered = false;
    QObject::connect(bridge.consent(), &ConsentFlow::unlockAnswered,
                     [&](int, bool, const QString& w) {
                         words = w;
                         answered = true;
                     });
    EXPECT_TRUE(bridge.consent()->unlock(0, 1).value(QStringLiteral("ok")).toBool());
    ASSERT_TRUE(spinUntil([&]() { return answered; }, 5000, 10));
    EXPECT_TRUE(words.contains(QLatin1String("Settings, Vehicle"))) << words.toStdString();
    EXPECT_FALSE(words.contains(QLatin1String("no label was given")));
    EXPECT_TRUE(disconnectAndWait(bridge));
}

#endif

#ifdef __linux__

TEST(BridgeTest, ASocketCanCarLinkWaitsForConsent)
{
    const QString iface =
        qEnvironmentVariable("ECUIO_VCAN_IF", QStringLiteral("vcan0"));
    if (!QFile::exists(QStringLiteral("/sys/class/net/") + iface)) {
        if (qgetenv("ECUIO_VCAN_REQUIRED") == "1") {
            FAIL() << "no " << iface.toStdString();
        }
        GTEST_SKIP() << "no " << iface.toStdString();
    }
    SettingsDirScope scope;
    QTemporaryDir folder;
    ASSERT_TRUE(scope.valid() && folder.isValid());
    const QString path =
        folder.filePath(QStringLiteral("talker.havne-plugin.json"));
    QFile f(path);
    const std::string text = conversation_session::made3().json();
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(f.write(text.data(), static_cast<qint64>(text.size())),
              static_cast<qint64>(text.size()));
    f.close();
    SessionBridge bridge;
    const QStringList profiles = bridge.readImport(QUrl::fromLocalFile(path))
                                     .value(QStringLiteral("profiles"))
                                     .toStringList();
    ASSERT_FALSE(profiles.isEmpty());
    ecuio_socketcan_test_vcan_as_can(1);
    bridge.connectSessionAsync(
        QStringLiteral("socketcan://%1?profile=%2&identify=0&diagnose=0")
            .arg(iface, profiles.first()));
    const bool waited = spinUntil(
        [&]() { return bridge.consent()->waiting(); }, 10000, 10);
    ecuio_socketcan_test_vcan_as_can(0);
    ASSERT_TRUE(waited);
    bridge.consent()->answer(false);
    ASSERT_TRUE(spinUntil(
        [&]() { return bridge.connected() && !bridge.connecting(); }, 10000,
        10));
    EXPECT_TRUE(disconnectAndWait(bridge));
}

#endif
