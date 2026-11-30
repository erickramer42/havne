#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include "sessionbridge.h"
#include "bridge_support.h"

TEST(BridgeTest, TheMocksModuleCodesAreReadClearedAndSavedFirst)
{
    {
        SessionBridge bridge;
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [&log](const QString& line) { log << line; });
        const auto lines = [&log]() {
            return log.filter(QStringLiteral("ECU 0x7E8 enhanced codes: "));
        };
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
        bridge.readModuleCodes();
        ASSERT_TRUE(spinUntil([&]() { return lines().size() == 1; }, 4000))
            << log.join('\n').toStdString();
        spinLoop(400);
        ASSERT_EQ(lines().size(), 1);
        EXPECT_EQ(lines().first().toStdString(),
                  "ECU 0x7E8 enhanced codes: P0128-00 not now (history), "
                  "U1123-45 not now (pending), B1A01-1C active (stored, "
                  "warning lamp requested), P0301-00 not now (stored, also an "
                  "emissions code)");
        const QVariantMap e =
            bridge.diagnostics().at(0).toMap().value("enhanced").toMap();
        EXPECT_EQ(e.value("outcome").toString(), QStringLiteral("answered"));
        EXPECT_EQ(e.value("codes").toStringList().size(), 4);
        bridge.readDiagnostics();
        ASSERT_TRUE(spinUntil([&]() { return lines().size() == 2; }, 4000))
            << "Read again is the same pass";
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        QTemporaryDir root;
        ASSERT_TRUE(root.isValid());
        SessionBridge bridge;
        bridge.setRecordingsRootForTesting(root.path());
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [&log](const QString& line) { log << line; });
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
        bridge.readModuleCodes();
        ASSERT_TRUE(spinUntil(
            [&]() {
                return !log.filter(QStringLiteral("enhanced codes: "))
                            .isEmpty();
            },
            4000));
        ASSERT_FALSE(bridge.clearDiagnostics().isEmpty());
        const QStringList files =
            QDir(root.path())
                .entryList({QStringLiteral("*.jsonl")}, QDir::Files);
        ASSERT_EQ(files.size(), 1);
        QFile saved(root.path() + QLatin1Char('/') + files.first());
        ASSERT_TRUE(saved.open(QIODevice::ReadOnly));
        EXPECT_TRUE(saved.readAll().contains("\"type\":\"enhanced_codes\""));
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        QTemporaryDir root;
        ASSERT_TRUE(root.isValid());
        SessionBridge bridge;
        bridge.setRecordingsRootForTesting(root.path());
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [&log](const QString& line) { log << line; });
        const auto lines = [&log]() {
            return log.filter(QStringLiteral("ECU 0x7E8 enhanced codes: "));
        };
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
        bridge.readModuleCodes();
        ASSERT_TRUE(spinUntil([&]() { return lines().size() == 1; }, 4000));
        ASSERT_FALSE(bridge.clearDiagnostics().isEmpty());
        ASSERT_TRUE(spinUntil([&]() { return lines().size() == 2; }, 6000))
            << log.join('\n').toStdString();
        EXPECT_EQ(bridge.diagnostics()
                      .at(0)
                      .toMap()
                      .value("enhanced")
                      .toMap()
                      .value("outcome")
                      .toString(),
                  QStringLiteral("answered"));
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        SessionBridge bridge;
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [&log](const QString& line) { log << line; });
        int changes = 0;
        QObject::connect(&bridge, &SessionBridge::readingCodesChanged,
                         [&changes]() { ++changes; });
        const auto lines = [&log]() {
            return log.filter(QStringLiteral("ECU 0x7E8 enhanced codes: "));
        };
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
        EXPECT_FALSE(bridge.readingCodes());
        bridge.readModuleCodes();
        EXPECT_TRUE(bridge.readingCodes());
        bridge.readCodesOfChannels({0, 5});
        ASSERT_TRUE(spinUntil([&]() { return !bridge.readingCodes(); }, 6000));
        spinLoop(400);
        EXPECT_EQ(lines().size(), 1) << "the second press made no second read";
        EXPECT_TRUE(log.filter(QStringLiteral("not reached")).isEmpty())
            << "and did not replace the visit";
        EXPECT_GE(changes, 2);
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        SessionBridge bridge;
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [&log](const QString& line) { log << line; });
        const auto lines = [&log]() {
            return log.filter(QStringLiteral("ECU 0x7E8 enhanced codes: "));
        };
        const auto enhanced = [&bridge]() {
            return bridge.diagnostics().at(0).toMap().value("enhanced").toMap();
        };
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
        bridge.readModuleCodes();
        ASSERT_TRUE(spinUntil([&]() { return lines().size() == 1; }, 4000));
        ASSERT_TRUE(disconnectAndWait(bridge));
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
        ASSERT_TRUE(
            spinUntil([&]() { return !bridge.diagnostics().isEmpty(); }, 2000));
        EXPECT_EQ(enhanced().value("outcome").toString(),
                  QStringLiteral("not_read"));
        EXPECT_TRUE(enhanced().value("codes").toStringList().isEmpty());
        bridge.readModuleCodes();
        ASSERT_TRUE(spinUntil([&]() { return lines().size() == 2; }, 4000))
            << "a fresh line for the next Read";
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        SessionBridge bridge;
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [&log](const QString& line) { log << line; });
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
        bridge.readCodesOfChannels({0, 5});
        ASSERT_TRUE(spinUntil([&]() { return !bridge.readingCodes(); }, 6000));
        EXPECT_EQ(
            log.filter(QStringLiteral("Enhanced codes: 1 not reached")).size(),
            1)
            << log.join(QLatin1Char(0x0A)).toStdString();
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        SessionBridge bridge;
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [&log](const QString& line) { log << line; });
        ASSERT_TRUE(
            bridge.connectSession(QStringLiteral("mock://demo?diagnose=0"))
                .isEmpty());
        bridge.readModuleCodes();
        ASSERT_TRUE(spinUntil(
            [&]() {
                return !log.filter(QStringLiteral("enhanced codes: "))
                            .isEmpty();
            },
            4000));
        spinLoop(300);
        EXPECT_TRUE(log.filter(QStringLiteral(" diagnostics: ")).isEmpty())
            << "no standard read was asked";
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        const struct {
            bool writable;
            const char* line;
            int files;
        } rows[] = {
            {true, "ECU 0x7E8 clear (UDS 14): cleared", 1},
            {false, "Clear not sent: the report couldn't be saved", 0},
        };
        for (const auto& row : rows) {
            QTemporaryDir root;
            ASSERT_TRUE(root.isValid());
            QFile blocker(root.path() + QStringLiteral("/file"));
            ASSERT_TRUE(blocker.open(QIODevice::WriteOnly));
            blocker.close();
            SessionBridge bridge;
            bridge.setRecordingsRootForTesting(
                row.writable ? root.path() : blocker.fileName() + "/sub");
            QStringList log;
            QObject::connect(&bridge, &SessionBridge::logMessage,
                             [&log](const QString& line) { log << line; });
            const auto said = [&log, &row]() {
                return log.filter(QString::fromUtf8(row.line)).size();
            };
            ASSERT_TRUE(
                bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
            bridge.readModuleCodes();
            const auto enhanced = [&bridge]() {
                const QVariantList d = bridge.diagnostics();
                return d.isEmpty() ? QVariantMap()
                                   : d.at(0).toMap().value("enhanced").toMap();
            };
            ASSERT_TRUE(spinUntil(
                [&]() { return enhanced().value("clearable").toBool(); },
                4000));
            EXPECT_EQ(bridge.clearModuleCodes(0).isEmpty(), row.files == 0);
            ASSERT_TRUE(spinUntil([&]() { return said() == 1; }, 6000))
                << row.line << "\n"
                << log.join('\n').toStdString();
            const QStringList saved =
                QDir(root.path())
                    .entryList({QStringLiteral("*.jsonl")}, QDir::Files);
            EXPECT_EQ(saved.size(), row.files) << row.line;
            if (row.files == 1) {
                ASSERT_TRUE(spinUntil(
                    [&]() {
                        return enhanced().value("clearable").toBool() &&
                               enhanced()
                                   .value("codes")
                                   .toStringList()
                                   .isEmpty();
                    },
                    6000));
                EXPECT_EQ(enhanced().value("clear").toString(),
                          QStringLiteral("cleared"));
                QFile file(root.path() + QLatin1Char('/') + saved.first());
                ASSERT_TRUE(file.open(QIODevice::ReadOnly));
                EXPECT_TRUE(
                    file.readAll().contains("\"type\":\"enhanced_codes\""));
            } else {
                EXPECT_TRUE(
                    log.filter(QStringLiteral("clear (UDS 14)")).isEmpty());
            }
            spinLoop(300);
            EXPECT_EQ(said(), 1) << row.line;
            ASSERT_TRUE(disconnectAndWait(bridge));
        }
    }
}

TEST(BridgeTest, EachModuleCodesOutcomeHasItsWords)
{
    {
        ecuio_module_codes_t r{};
        r.flags = ECUIO_MODULE_CODES_ASKABLE | ECUIO_MODULE_CODES_COMPLETE;
        r.rx_id = 0x7E9;
        r.read_id = 1;
        r.count_outcome = ECUIO_DIAG_UNANSWERED;
        r.list_outcome = ECUIO_DIAG_UNANSWERED;
        const ecuio_channel_diagnostics_t standard{};
        EXPECT_EQ(BridgeFormats::moduleCodesEntry(r, standard, QString())
                      .value("outcome")
                      .toString(),
                  QStringLiteral("no_response"));
        EXPECT_EQ(BridgeFormats::moduleCodesText(r, standard, QString())
                      .toStdString(),
                  "ECU 0x7E9 enhanced codes: no response");
        EXPECT_EQ(BridgeFormats::moduleCodesEntry(ecuio_module_codes_t{},
                                                  standard, QString())
                      .value("outcome")
                      .toString(),
                  QStringLiteral("not_read"));
    }
    {
        ecuio_module_codes_t r{};
        r.flags = ECUIO_MODULE_CODES_ASKABLE | ECUIO_MODULE_CODES_COMPLETE;
        r.rx_id = 0x7E9;
        r.read_id = 1;
        r.count_outcome = ECUIO_DIAG_REFUSED;
        r.list_outcome = ECUIO_DIAG_REFUSED;
        r.list_nrc = 0x7F;
        const ecuio_channel_diagnostics_t standard{};
        EXPECT_EQ(
            BridgeFormats::moduleCodesText(r, standard, QString())
                .toStdString(),
            "ECU 0x7E9 enhanced codes: refused (7F 19 7F): the module reads "
            "its codes only in its extended session");
        EXPECT_TRUE(
            BridgeFormats::moduleCodesText(r, standard, QStringLiteral("uri"))
                .endsWith(QStringLiteral(", connect with ?session=03")));
        EXPECT_TRUE(BridgeFormats::moduleCodesText(r, standard,
                                                   QStringLiteral("consent"))
                        .endsWith(QStringLiteral(
                            ", allow the plugin that declares it in "
                            "Settings, Plugins, then connect again")));
        EXPECT_TRUE(
            BridgeFormats::moduleCodesText(r, standard, QStringLiteral("read"))
                .endsWith(QStringLiteral(
                    ", read one of its signals to open its session")));
    }
    {
        ecuio_channel_support_t s{};
        s.session_idle = ECUIO_SESSION_IDLE_NOT_ALLOWED;
        EXPECT_EQ(BridgeFormats::sessionWay(s, true),
                  QStringLiteral("consent"));
        EXPECT_EQ(BridgeFormats::sessionWay(s, false),
                  QStringLiteral("consent"));
        s.session_idle = ECUIO_SESSION_IDLE_NOT_READ;
        EXPECT_EQ(BridgeFormats::sessionWay(s, true), QStringLiteral("read"));
        EXPECT_EQ(BridgeFormats::sessionWay(s, false), QStringLiteral("read"));
        for (const uint8_t idle :
             {ECUIO_SESSION_IDLE_NONE, ECUIO_SESSION_IDLE_DEFAULT,
              ECUIO_SESSION_IDLE_STANDARD, ECUIO_SESSION_IDLE_OFF}) {
            s.session_idle = idle;
            EXPECT_EQ(BridgeFormats::sessionWay(s, true),
                      QStringLiteral("uri"));
            EXPECT_EQ(BridgeFormats::sessionWay(s, false), QString());
        }
    }
    {
        const auto offered = [](const char* uri) {
            return BridgeFormats::sessionOffered(QString::fromLatin1(uri));
        };
        EXPECT_TRUE(offered("elm327://COM3?profile=uds-generic"));
        EXPECT_FALSE(offered("elm327://COM3?profile=uds-generic&session=03"));
        EXPECT_TRUE(
            offered("elm327://COM3?profile=uds-generic&serial=session"));
        EXPECT_FALSE(offered("elm327://COM3?profile=uds-generic&sessions=x"))
            << "a key core refuses selects no profile";
        EXPECT_FALSE(offered("elm327://COM3"));
        EXPECT_FALSE(offered("elm327://COM3?profile=obd2"));
        EXPECT_FALSE(offered("mock://demo?profile=uds-generic"));
    }
    {
        const ecuio_channel_diagnostics_t standard{};
        const auto entry = [&standard](uint32_t flags, uint8_t list,
                                       uint8_t clear, uint8_t nrc) {
            ecuio_module_codes_t r{};
            r.flags = flags;
            r.list_outcome = list;
            r.clear = clear;
            r.clear_nrc = nrc;
            r.read_id = 1;
            return BridgeFormats::moduleCodesEntry(r, standard, QString());
        };
        const uint32_t done = ECUIO_MODULE_CODES_COMPLETE;
        const struct {
            uint32_t flags;
            uint8_t list;
            bool clearable;
        } rows[] = {
            {done, ECUIO_DIAG_ANSWERED, true},
            {done, ECUIO_DIAG_REFUSED, false},
            {0, ECUIO_DIAG_ANSWERED, false},
            {done | ECUIO_MODULE_CODES_READING, ECUIO_DIAG_ANSWERED, false},
            {done | ECUIO_MODULE_CODES_CLEARING, ECUIO_DIAG_ANSWERED, false},
            {done | ECUIO_MODULE_CODES_NOT_OPENED, ECUIO_DIAG_ANSWERED, false},
        };
        for (const auto& row : rows) {
            EXPECT_EQ(
                entry(row.flags, row.list, 0, 0).value("clearable").toBool(),
                row.clearable)
                << row.flags << " " << int(row.list);
        }
        const QVariantMap refused =
            entry(done, ECUIO_DIAG_ANSWERED, ECUIO_CLEAR_REFUSED, 0x22);
        EXPECT_EQ(refused.value("clear").toString(), QStringLiteral("refused"));
        EXPECT_EQ(refused.value("clearNrc").toString(),
                  QStringLiteral("7F 14 22"));
        ecuio_module_codes_t r{};
        r.rx_id = 0x7E9;
        r.clear = ECUIO_CLEAR_NOT_READ;
        EXPECT_EQ(
            BridgeFormats::moduleClearText(r, 0).toStdString(),
            "ECU 0x7E9 clear (UDS 14): not sent: its codes were not read");
        r.clear = ECUIO_CLEAR_REFUSED;
        r.clear_nrc = 0x22;
        EXPECT_EQ(BridgeFormats::moduleClearText(r, 0).toStdString(),
                  "ECU 0x7E9 clear (UDS 14): refused (7F 14 22)");
    }
}
