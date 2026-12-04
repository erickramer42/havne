// File/layer: tests/test_qml.cpp | Qt Quick Test, QML tier
// Testing: QML: QmlTest.<name>, one per tests/qml/tst_*.qml (test_qml)

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStyleHints>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QKeyEvent>
#include <QLocale>
#include <QObject>
#include <QQmlEngine>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QWindow>
#include <QtQuickTest>
#include <QtGui/qtestsupport_gui.h>
#include <qpa/qwindowsysteminterface.h>

#include <ecuio/plugin.h>

#include "conditionstore.h"
#include "packed_plugin.h"
#include "pluginstore.h"
#include "recordingexport.h"
#include "recording_frameset.h"
#include "recordingimport.h"
#include "refusing_network.h"
#include "recordingview.h"
#include "storemigration.h"
#include "windowtheme.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "adapterrelay.h"
#include "bluetoothdevices.h"
#include "bridgesingleton.h"
#include "sessionbridge.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "ecuio/recording.h"
#include "ecuio/signals.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

Q_IMPORT_QML_PLUGIN(AppPlugin)

QT_BEGIN_NAMESPACE
// QtGui's hook for a test's mouse event with a timestamp of its own, the
// one QTest's clicks go through (qtestmouse.h)
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow* window, const QPointF& local,
                                      const QPointF& global,
                                      Qt::MouseButtons state,
                                      Qt::MouseButton button, QEvent::Type type,
                                      Qt::KeyboardModifiers mods,
                                      int timestamp);
QT_END_NAMESPACE

namespace {

// Test-only helpers, as the AppTest module's Harness singleton
class Harness : public QObject
{
    Q_OBJECT
    // The fake vendor DLL for a j2534:// URI; empty where there is none
    // (off Windows)
    Q_PROPERTY(QString fakeDllPath READ fakeDllPath CONSTANT)
    // The directory of the scrubbed recordings replay:// plays
    Q_PROPERTY(QString replayFixtures READ replayFixtures CONSTANT)
    // The directory of the recordings the Recordings page opens (ADR-0049)
    Q_PROPERTY(QString recordingFixtures READ recordingFixtures CONSTANT)
    // The synthetic OBDb set (tests/fixtures/obdb), as a picker's URL
    Q_PROPERTY(QUrl obdbFixture READ obdbFixture CONSTANT)

public:
    QString replayFixtures() const { return QString::fromStdString(ECUIO_REPLAY_FIXTURES); }
    QString recordingFixtures() const
    {
        return QString::fromStdString(ECUIO_RECORDING_FIXTURES);
    }

    // The shared layout corpus (tests/data/layouts, which havne-cli's
    // test_cli runs too): each case's name, and a case's file as a URL
    // (ext "json" for the layout, "expect.json" for its verdicts)
    Q_INVOKABLE QStringList layoutCases() const
    {
        QStringList names;
        const QStringList files = QDir(QString::fromStdString(ECUIO_LAYOUT_CORPUS))
                                      .entryList({QStringLiteral("*.expect.json")},
                                                 QDir::Files, QDir::Name);
        for (const QString& f : files) {
            names << f.chopped(QStringLiteral(".expect.json").size());
        }
        return names;
    }
    Q_INVOKABLE QUrl layoutUrl(const QString& name, const QString& ext) const
    {
        return QUrl::fromLocalFile(QString::fromStdString(ECUIO_LAYOUT_CORPUS + "/") + name +
                                   QLatin1Char('.') + ext);
    }

    QUrl obdbFixture() const
    {
        return QUrl::fromLocalFile(QString::fromStdString(ECUIO_OBDB_FIXTURE));
    }

    QString fakeDllPath() const
    {
#ifdef _WIN32
        return QString::fromUtf8(FAKE_J2534_DLL_PATH);
#else
        return {};
#endif
    }

    // Arms one of the fake's knobs (ECUIO_FAKE_*) in the OS environment,
    // which the surrogate child inherits at the next connect's spawn.
    // clearFakeKnobs() removes every knob armed.
    Q_INVOKABLE void armFakeKnob(const QString& name, const QString& value)
    {
#ifdef _WIN32
        SetEnvironmentVariableA(name.toUtf8().constData(), value.toUtf8().constData());
        if (!m_armed.contains(name)) m_armed << name;
#else
        Q_UNUSED(name)
        Q_UNUSED(value)
#endif
    }

    // Registers the mock's set with every def renamed ("Renamed RPM", ...)
    // as a profile, and returns its name ("" if refused): a set registered
    // without a signal file, whose rows have no ADR-0057 refs, so no
    // Dashboard gauge binds them though they carry the mock's IDs. The
    // registry keeps the set's pointer, so it lives as long as the
    // process.
    Q_INVOKABLE QString registerRenamedMock()
    {
        static std::vector<ecuio_signal_def_t> defs;
        static ecuio_signal_set_t set{};
        if (defs.empty()) {
            const ecuio_signal_set_t* mock = ecuio_mock_signal_set();
            defs.assign(mock->defs, mock->defs + mock->count);
            for (ecuio_signal_def_t& d : defs) {
                /* Room for the whole text, then cut to the field */
                char name[sizeof d.name + 8];
                std::snprintf(name, sizeof name, "Renamed %s", d.name);
                std::memcpy(d.name, name, sizeof d.name - 1);
                d.name[sizeof d.name - 1] = '\0';
            }
            set = *mock;
            set.defs = defs.data();
        }
        return ecuio_profile_register("renamed-mock", &set, nullptr) == ECUIO_OK
                   ? QStringLiteral("renamed-mock")
                   : QString();
    }

    // A click (a tap with touch) at (x, y) stamped stampMs, its release a
    // millisecond later, delivered at once: two stamped close can arrive a
    // slow frame apart, as a phone's taps do
    Q_INVOKABLE void clickStamped(QQuickItem* item, qreal x, qreal y,
                                  int stampMs, bool touch = false)
    {
        QQuickWindow* window = item ? item->window() : nullptr;
        if (!window)
            return;
        const QPointF at = item->mapToScene(QPointF(x, y));
        const QPointF global = window->mapToGlobal(at);
        if (touch) {
            static QPointingDevice* device = QTest::createTouchDevice();
            QWindowSystemInterface::TouchPoint point;
            point.area = QRectF(global.x() - 2, global.y() - 2, 4, 4);
            for (auto s : {QEventPoint::Pressed, QEventPoint::Released}) {
                point.state = s;
                QWindowSystemInterface::handleTouchEvent<
                    QWindowSystemInterface::SynchronousDelivery>(
                    window, ulong(stampMs++), device, {point});
            }
            return;
        }
        qt_handleMouseEvent(window, at, global, Qt::LeftButton, Qt::LeftButton,
                            QEvent::MouseButtonPress, Qt::NoModifier, stampMs);
        qt_handleMouseEvent(window, at, global, Qt::NoButton, Qt::LeftButton,
                            QEvent::MouseButtonRelease, Qt::NoModifier,
                            stampMs + 1);
    }

    // The system's Back key, into a window as Android sends it (a keyClick
    // goes to the test's window); true when something in QML took it
    Q_INVOKABLE bool pressBack(QObject* window, bool autoRepeat = false)
    {
        auto* target = qobject_cast<QWindow*>(window);
        if (!target)
            return false;
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Back, Qt::NoModifier,
                        QString(), autoRepeat);
        QCoreApplication::sendEvent(target, &press);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Back, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &release);
        return press.isAccepted();
    }

    // An Export panel's exporter (its "exporter" child) holds each worker it
    // starts at core's first ask up to ms, as a long export would; 0 ends it
    Q_INVOKABLE void holdExports(QObject* exporter, int ms)
    {
        if (auto* e = qobject_cast<RecordingExport*>(exporter)) {
            e->setHoldForTesting(ms > 0
                                     ? RecordingExport::HoldForTesting::FirstAsk
                                     : RecordingExport::HoldForTesting::None,
                                 ms);
        }
    }
    // The workers that exporter has held so far; -1 for anything else
    Q_INVOKABLE int heldExports(QObject* exporter) const
    {
        const auto* e = qobject_cast<RecordingExport*>(exporter);
        return e != nullptr ? e->heldForTesting() : -1;
    }

    // The importer (Bridge.recordingImport) can't start its worker thread
    // while on, as a system out of threads
    Q_INVOKABLE void failImportThreads(QObject* importer, bool on)
    {
        if (auto* i = qobject_cast<RecordingImport*>(importer)) {
            i->setFailThreadForTesting(on);
        }
    }

    // A page's RecordingView (its "recordingView" or "compareView" child)
    // can't start its asks' task while on: every ask is refused with 0.
    // False for anything else
    Q_INVOKABLE bool refuseViewAsks(QObject* view, bool on)
    {
        auto* v = qobject_cast<RecordingView*>(view);
        if (v != nullptr) {
            v->setFailThreadForTesting(on);
        }
        return v != nullptr;
    }
    // The view's asks' task runs out of memory at each column means ask
    // while on. False for anything else
    Q_INVOKABLE bool loseViewMeans(QObject* view, bool on)
    {
        auto* v = qobject_cast<RecordingView*>(view);
        if (v != nullptr) {
            v->setLoseMeansForTesting(on);
        }
        return v != nullptr;
    }

    // The importer's next imports wait this long, or until a cancel,
    // before core's call (0: no wait)
    Q_INVOKABLE void holdImports(QObject* importer, int ms)
    {
        if (auto* i = qobject_cast<RecordingImport*>(importer)) {
            i->setHoldForTesting(ms);
        }
    }

    // The color scheme (Qt::ColorScheme as an int: 1 Light, 2 Dark) a
    // WindowTheme sets on a real window that follows theme, as main() makes
    // one; the platform's own scheme is put back after
    Q_INVOKABLE int colorSchemeFollowing(QObject* theme)
    {
        QQuickWindow window;
        const WindowTheme follower(theme, &window);
        const int scheme =
            static_cast<int>(QGuiApplication::styleHints()->colorScheme());
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Unknown);
        return scheme;
    }

    // The saved condition file written as text and read again as at the
    // start: core's refusal of it is the bridge's conditionsProblem. False
    // when it can't be written
    Q_INVOKABLE bool writeSavedConditions(const QString& text)
    {
        QFile f(ConditionStore::path());
        if (!QDir().mkpath(QFileInfo(f).absolutePath()) || !f.open(QIODevice::WriteOnly)) {
            return false;
        }
        f.write(text.toUtf8());
        f.close();
        BridgeSingleton::instance->reloadSavedConditionsForTesting();
        return true;
    }

    // The running recording's next write fails, as on a full disk
    Q_INVOKABLE void failRecordingWrites()
    {
        ecuio_recorder_test_fail_writes(
            BridgeSingleton::instance->recorderForTesting());
    }

    // Every value held reads as ms older, as if the session had gone quiet
    Q_INVOKABLE void ageValues(int ms)
    {
        BridgeSingleton::instance->signalModel()->ageValuesForTesting(ms);
    }

    // The rows named marked unasked, as the bridge marks them from core's
    // list on a session that asks (the mock asks nothing, so its list
    // stays empty and the bridge leaves the marks alone)
    Q_INVOKABLE void markUnasked(const QStringList& names)
    {
        SignalListModel* model = BridgeSingleton::instance->signalModel();
        std::vector<uint16_t> ids;
        for (int r = 0; r < model->rowCount(); ++r) {
            const QModelIndex i = model->index(r);
            if (names.contains(
                    model->data(i, SignalListModel::NameRole).toString())) {
                ids.push_back(static_cast<uint16_t>(
                    model->data(i, SignalListModel::IdRole).toUInt()));
            }
        }
        model->applyUnasked(ids);
    }

    // What the engines' URL interceptor has emptied so far
    Q_INVOKABLE int urlsRefused() const
    {
        return RefusingUrlInterceptor::refused();
    }

    // Whether the engines' network manager lets a request for the URL go on
    Q_INVOKABLE bool networkStays(const QUrl& url) const
    {
        return RefusingNetworkManager::stays(url);
    }

    // The interceptor's answer for a URL of the named kind: "string" (an
    // Image's source), "qml", "js" or "qmldir"
    Q_INVOKABLE QUrl intercepted(const QUrl& url, const QString& kind) const
    {
        RefusingUrlInterceptor interceptor;
        const auto type = kind == QLatin1String("qml")
                              ? QQmlAbstractUrlInterceptor::QmlFile
                          : kind == QLatin1String("js")
                              ? QQmlAbstractUrlInterceptor::JavaScriptFile
                          : kind == QLatin1String("qmldir")
                              ? QQmlAbstractUrlInterceptor::QmldirFile
                              : QQmlAbstractUrlInterceptor::UrlString;
        return interceptor.intercept(url, type);
    }

    Q_INVOKABLE bool namesAnotherHost(const QUrl& url) const
    {
        return RefusingUrlInterceptor::names_another_host(url);
    }

    // A file of text in a scratch folder of the harness's own, as a URL a
    // file dialog would give; an empty URL when it can't be written
    Q_INVOKABLE QUrl writeScratchFile(const QString& name, const QString& text)
    {
        QFile f(m_scratch.path() + QLatin1Char('/') + name);
        if (!m_scratch.isValid() || !f.open(QIODevice::WriteOnly)) {
            return {};
        }
        f.write(text.toUtf8());
        return QUrl::fromLocalFile(f.fileName());
    }

    // A recording folder of the harness's own holding frames.csv alone (and
    // the events.log that names its format): rows frames, the nth at
    // (n + 1) * stepUs microseconds, the folder's path, "" when it can't be
    // written
    Q_INVOKABLE QString writeFramesRecording(const QString& name, int rows,
                                             int stepUs)
    {
        const QString folder = m_scratch.path() + QLatin1Char('/') + name;
        if (!m_scratch.isValid() || !QDir().mkpath(folder)) {
            return {};
        }
        QFile events(folder + QStringLiteral("/events.log"));
        if (!events.open(QIODevice::WriteOnly)) {
            return {};
        }
        events.write(
            "ecuio session recording, format 2 (ADR-0049)\n"
            "started  2026-11-07 10:00:00.000 (local time)\n"
            "utc  2026-11-07T16:00:00.000Z\n"
            "core  0.5.0\n"
            "uri  elm327://COM3?profile=obd2\n"
            "profile  obd2\n"
            "frame flags  complete\n"
            "caller  havne-cli 0.5.0\n"
            "\n"
            "10:00:01.000  +1.000  end  havne-cli: seconds: 3 frames, 0 "
            "values, 0 records dropped, 0 notes dropped\n");
        QFile frames(folder + QStringLiteral("/frames.csv"));
        if (!frames.open(QIODevice::WriteOnly)) {
            return {};
        }
        QByteArray csv = "host_us,timestamp_us,id,flags,data\n";
        for (int n = 0; n < rows; ++n) {
            const qint64 host = static_cast<qint64>(n + 1) * stepUs;
            csv += QByteArray::number(host) + ',' +
                   QByteArray::number(host + 7) +
                   ",0x7E8,0x0,04 41 0C 0C 90 00 00 00\n";
        }
        frames.write(csv);
        return folder;
    }

    // A file's text, as a Save wrote it: "" when it can't be read
    Q_INVOKABLE QString readScratchFile(const QUrl& url) const
    {
        QFile f(url.toLocalFile());
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll())
                                           : QString();
    }

    // A made-up logger's CSV (tests/fixtures/import/csv/<logger>) imported
    // by its column map into the recordings folder the page lists, as
    // havne-cli import csv makes one (ADR-0054's appendix "the CSV import
    // as built"), named name: the folder, "" when the import is refused
    Q_INVOKABLE QString importCsvFixture(const QString& logger,
                                         const QString& name)
    {
        const QString base =
            QString::fromStdString(ECUIO_IMPORT_FIXTURES + "/csv/") + logger;
        QFile mapFile(base + QStringLiteral("/map.json"));
        if (!mapFile.open(QIODevice::ReadOnly)) {
            return {};
        }
        const QByteArray map = mapFile.readAll();
        const QString folder = m_recordingsRoot + QLatin1Char('/') + name;
        const QByteArray in = (base + QStringLiteral("/log.csv")).toUtf8();
        const QByteArray out = folder.toUtf8();
        ecuio_import_options_t o{};
        o.format = ECUIO_IMPORT_CSV;
        o.in_path_utf8 = in.constData();
        o.out_folder_utf8 = out.constData();
        o.column_map_utf8 = map.constData();
        ecuio_import_report_t r{};
        return ecuio_import(&o, &r) == ECUIO_OK ? folder : QString();
    }

    // The repository's example plugin, packed as a phone imports it
    // (tests/packed_plugin.h), written as a scratch file named name: its
    // URL, empty when it can't be; version replaces its own when given
    Q_INVOKABLE QUrl writeExamplePlugin(const QString& name,
                                        const QString& version = QString())
    {
        const QByteArray bytes = packed_plugin::example(version.toUtf8());
        return bytes.isEmpty()
                   ? QUrl()
                   : writeScratchFile(name, QString::fromUtf8(bytes));
    }

    // The first plugin format this Havne doesn't read
    Q_INVOKABLE int pluginFormatPast() const
    {
        return ECUIO_PLUGIN_FORMAT_MAX + 1;
    }

    // The plugin store's copies, by file name
    Q_INVOKABLE QStringList storedPlugins() const
    {
        return QDir(PluginStore::root())
            .entryList({QStringLiteral("*.havne-plugin.json")}, QDir::Files,
                       QDir::Name);
    }

    // The vehicle book's corpus (tests/data/vehiclebook), the contract
    // between the migration and VehicleBook's reader: each case's name,
    // and a case's text, ext "json" the earlier format's and
    // "expect.json" format 2's
    Q_INVOKABLE QStringList vehicleBookCases() const
    {
        QStringList out;
        const QString tail = QStringLiteral(".expect.json");
        const QStringList names = QDir(QString::fromStdString(ECUIO_VEHICLEBOOK_CORPUS))
                                      .entryList({QStringLiteral("*") + tail},
                                                 QDir::Files, QDir::Name);
        for (const QString& name : names) {
            out << name.chopped(tail.size());
        }
        return out;
    }
    Q_INVOKABLE QString vehicleBookText(const QString& name,
                                        const QString& ext) const
    {
        QFile f(QString::fromStdString(ECUIO_VEHICLEBOOK_CORPUS + "/") + name +
                QLatin1Char('.') + ext);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll())
                                           : QString();
    }

    // A signal file the store's move left behind, kept as the move keeps
    // one (under StoreMigration::unmigratedRoot, named by its hash): true
    // when written. keptUnmigrated lists the hashes kept
    Q_INVOKABLE bool keepUnmigrated(const QString& sha, const QString& text)
    {
        QDir().mkpath(StoreMigration::unmigratedRoot());
        QFile f(StoreMigration::unmigratedRoot() + QLatin1Char('/') + sha +
                QStringLiteral(".json"));
        const QByteArray bytes = text.toUtf8();
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    Q_INVOKABLE QStringList keptUnmigrated() const
    {
        return StoreMigration::unmigrated();
    }

    // The activity lines the store's move gave at this run's start
    Q_INVOKABLE QStringList storesMoved() const { return m_storesMoved; }
    void setStoresMoved(const QStringList& lines) { m_storesMoved = lines; }

    Q_INVOKABLE void clearFakeKnobs()
    {
#ifdef _WIN32
        for (const QString& name : std::as_const(m_armed)) {
            SetEnvironmentVariableA(name.toUtf8().constData(), nullptr);
        }
#endif
        m_armed.clear();
    }

    // Whether this tree builds havne-cli (none: its emulator's cases skip)
    Q_INVOKABLE bool hasHavneCli() const { return !havneCli().isEmpty(); }

    // An ELM327 adapter on loopback: havne-cli's emulator (ADR-0055) over
    // the simulated car's canned values, so a connect is kept on every
    // platform. Returns its elm327:// URI, or "" with emulatorWhy() saying
    // why; one at a time, stopped by stopElm327Emulator() or the harness.
    Q_INVOKABLE QString startElm327Emulator()
    {
        stopElm327Emulator();
        m_emulatorWhy.clear();
        const QString cli = havneCli();
        if (cli.isEmpty() || !QFileInfo::exists(cli)) {
            m_emulatorWhy =
                QStringLiteral("havne-cli isn't built beside the tests");
            return {};
        }
        m_emulator = std::make_unique<QProcess>();
        m_emulator->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_emulator->start(cli,
                          {QStringLiteral("sim"),
                           QStringLiteral("mock://emu?values=canned"),
                           QStringLiteral("--elm327"), QStringLiteral("tcp:0"),
                           QStringLiteral("--seconds"), QStringLiteral("120")});
        // Its elm327 line names the port the system picked
        QElapsedTimer waited;
        waited.start();
        QString uri;
        while (uri.isEmpty() && m_emulatorWhy.isEmpty()) {
            if (!m_emulator->canReadLine()) {
                const qint64 left = kEmulatorStartMs - waited.elapsed();
                if (left <= 0 || m_emulator->state() == QProcess::NotRunning ||
                    !m_emulator->waitForReadyRead(static_cast<int>(left))) {
                    if (!m_emulator->canReadLine())
                        m_emulatorWhy = emulatorStartFailure();
                }
                continue;
            }
            const QJsonObject line =
                QJsonDocument::fromJson(m_emulator->readLine()).object();
            const QString type = line.value(QStringLiteral("type")).toString();
            if (type == QLatin1String("elm327")) {
                uri = QStringLiteral("elm327://") +
                      line.value(QStringLiteral("listen")).toString();
            } else if (type == QLatin1String("error")) {
                m_emulatorWhy =
                    QStringLiteral(
                        "havne-cli's emulator refused to start: %1 (%2)")
                        .arg(line.value(QStringLiteral("message")).toString(),
                             line.value(QStringLiteral("detail")).toString());
            }
        }
        if (uri.isEmpty()) {
            stopElm327Emulator();
            return {};
        }
        connect(m_emulator.get(), &QProcess::readyReadStandardOutput, this,
                &Harness::readEmulator);
        readEmulator();
        return uri;
    }
    Q_INVOKABLE QString emulatorWhy() const { return m_emulatorWhy; }

    // A listener on the loopback that counts what connects: a case proves
    // the engine opened no connection by this count, not by a timeout
    Q_INVOKABLE int startListener()
    {
        if (m_listener == nullptr) {
            m_listener = new QTcpServer(this);
            connect(m_listener, &QTcpServer::newConnection, this, [this] {
                ++m_listenerConnections;
                while (QTcpSocket* s = m_listener->nextPendingConnection()) {
                    s->deleteLater();
                }
            });
        }
        m_listenerConnections = 0;
        return m_listener->isListening() ||
                       m_listener->listen(QHostAddress::LocalHost)
                   ? m_listener->serverPort()
                   : 0;
    }
    Q_INVOKABLE int listenerConnections() const
    {
        return m_listenerConnections;
    }

    // How many of the emulator's client lines carried this event
    // (connected, closed, refused): it serves one host at a time, so a
    // case waits for a closed before the next connect
    Q_INVOKABLE int emulatorClients(const QString& event) const
    {
        return m_clientEvents.value(event);
    }

    Q_INVOKABLE void stopElm327Emulator()
    {
        if (m_emulator) {
            m_emulator->disconnect(this);
            m_emulator->kill();
            m_emulator->waitForFinished(5000);
            m_emulator.reset();
        }
        m_clientEvents.clear();
    }

    // The folder the bridge lists recordings from (Setup's scratch one)
    void setRecordingsRoot(const QString& root) { m_recordingsRoot = root; }

private:
    // A cold first spawn on a loaded CI runner (Defender, Gatekeeper) can
    // pass 10 s; a pass returns on the first line
    static constexpr qint64 kEmulatorStartMs = 30000;

    static QString havneCli()
    {
        const char* path = std::getenv("HAVNE_CLI_PATH");
        return path != nullptr ? QString::fromUtf8(path) : QString();
    }

    // Why the emulator gave no port line: still running, never started,
    // or gone (a usage exit 2 writes no error line)
    QString emulatorStartFailure() const
    {
        if (m_emulator->state() != QProcess::NotRunning) {
            return QStringLiteral(
                       "havne-cli's emulator didn't say its port within %1 s")
                .arg(kEmulatorStartMs / 1000);
        }
        if (m_emulator->error() == QProcess::FailedToStart) {
            return QStringLiteral("havne-cli's emulator didn't start: %1")
                .arg(m_emulator->errorString());
        }
        return QStringLiteral(
                   "havne-cli's emulator %1 with code %2 before it said its "
                   "port")
            .arg(m_emulator->exitStatus() == QProcess::CrashExit
                     ? QStringLiteral("crashed")
                     : QStringLiteral("exited"))
            .arg(m_emulator->exitCode());
    }

    void readEmulator()
    {
        while (m_emulator && m_emulator->canReadLine()) {
            const QJsonObject line =
                QJsonDocument::fromJson(m_emulator->readLine()).object();
            if (line.value(QStringLiteral("type")).toString() ==
                QLatin1String("client")) {
                ++m_clientEvents[line.value(QStringLiteral("event"))
                                     .toString()];
            }
        }
    }

    QStringList m_armed;
    QTemporaryDir m_scratch;
    QString m_recordingsRoot;
    QStringList m_storesMoved;
    std::unique_ptr<QProcess> m_emulator;
    QString m_emulatorWhy;
    QTcpServer* m_listener = nullptr;
    int m_listenerConnections = 0;
    QHash<QString, int> m_clientEvents;
};

// The corpus's two vehicles as an older Havne left them, in the settings
// folder a run starts from: the three signal files by the SHA-256 of
// their bytes, the earlier format's book, the saved addresses and the
// example plugin one vehicle picked
void stageOldStores(const QString& settingsDir)
{
    const QDir from(QString::fromStdString(ECUIO_VEHICLEBOOK_CORPUS + "/signals"));
    const QString to = settingsDir + QStringLiteral("/signals");
    QDir().mkpath(to);
    const QStringList names =
        from.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString& name : names) {
        QFile in(from.filePath(name));
        if (!in.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray bytes = in.readAll();
        const QString sha = QString::fromLatin1(
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256)
                .toHex());
        QFile out(to + QLatin1Char('/') + sha + QStringLiteral(".json"));
        if (out.open(QIODevice::WriteOnly)) {
            out.write(bytes);
        }
    }
    QFile book(QString::fromStdString(ECUIO_VEHICLEBOOK_CORPUS + "/two-vehicles.json"));
    QSettings prefs;
    if (book.open(QIODevice::ReadOnly)) {
        prefs.setValue(QStringLiteral("vehicles/document"),
                       QString::fromUtf8(book.readAll()));
    }
    prefs.setValue(QStringLiteral("session/uri"),
                   QStringLiteral("elm327://COM5?profile=user.shared-pids"));
    prefs.setValue(
        QStringLiteral("session/recentUris"),
        QStringLiteral("[\"elm327://COM5?profile=user.shared-pids\"]"));
    prefs.sync();
    PluginStore store;
    (void)store.import(packed_plugin::example());
}

// The example plugin's kept copy as a Havne past this one's format would
// have left it: named by its own hash, a format core no longer loads. The
// store reads its copies once, at its first list, so this runs before the
// bridge is made
void stageUnloadablePluginCopy()
{
    QByteArray bytes = packed_plugin::example();
    bytes.replace("\"havne_plugin\": 1,",
                  "\"havne_plugin\": " +
                      QByteArray::number(ECUIO_PLUGIN_FORMAT_MAX + 1) + ",");
    const QString sha = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    QDir().mkpath(PluginStore::root());
    QFile copy(PluginStore::root() + QLatin1Char('/') + sha +
               QStringLiteral(".havne-plugin.json"));
    if (copy.open(QIODevice::WriteOnly)) {
        copy.write(bytes);
    }
}

// The relay's adapter as main() makes it on the phone, opening at once:
// with it the relay is available, and Settings shows its box
class OpenAdapter : public RelayAdapter
{
public:
    void open() override { opened(); }
    void write(const QByteArray&) override {}
    void close() override {}
};

class Setup : public QObject
{
    Q_OBJECT

public:
    Setup()
    {
        // Constructed before the test run starts. With no console (ctest,
        // a pipe), Qt on Windows sends warnings and the test log to the
        // debugger instead, and a failure would print nothing.
        if (!qEnvironmentVariableIsSet("QT_FORCE_STDERR_LOGGING")) {
            qputenv("QT_FORCE_STDERR_LOGGING", "1");
        }
        // Whole collections, as main() sets them: Qt 6.12's incremental
        // collector can crash sweeping a QVariantMap's JS wrapper
        if (!qEnvironmentVariableIsSet("QV4_GC_TIMELIMIT")) {
            qputenv("QV4_GC_TIMELIMIT", "0");
        }
    }

public slots:
    // Every engine the tests make has main()'s network manager
    void qmlEngineAvailable(QQmlEngine* engine)
    {
        engine->setNetworkAccessManagerFactory(&m_networkFactory);
        engine->addUrlInterceptor(&m_urlInterceptor);
    }

    void applicationAvailable()
    {
        // HAVNE_TEST_LOCALE (for example "C") runs a file under that locale, as CI
        // does; the readouts group digits with the default locale
        if (qEnvironmentVariableIsSet("HAVNE_TEST_LOCALE")) {
            QLocale::setDefault(QLocale(qEnvironmentVariable("HAVNE_TEST_LOCALE")));
        }
        // Main.qml stores its zoom with Settings; here that goes to a
        // scratch ini file, never the user's Havne settings
        QCoreApplication::setOrganizationName(QStringLiteral("Havne"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
        // The plugin store there too (PluginStore::root), as
        // HAVNE_SETTINGS_DIR puts a second instance's
        qputenv("HAVNE_SETTINGS_DIR", m_settingsDir.path().toUtf8());
        QQuickStyle::setStyle(QStringLiteral("Basic"));   // as main() sets it

        // A run of tst_storemove.qml starts where an older Havne left
        // off: the store reads its mark once, so nothing can be staged
        // after the move below
        const QStringList args = QCoreApplication::arguments();
        const bool staged =
            std::any_of(args.begin(), args.end(), [](const QString& a) {
                return a.endsWith(QStringLiteral("tst_storemove.qml"));
            });
        if (staged) {
            stageOldStores(m_settingsDir.path());
        }
        if (std::any_of(args.begin(), args.end(), [](const QString& a) {
                return a.endsWith(QStringLiteral("tst_settings_unloadable.qml"));
            })) {
            stageUnloadablePluginCopy();
        }

        m_bridge = std::make_unique<SessionBridge>();
        // As main() does, before any page reads the vehicle book
        {
            QSettings preferences;
            m_harness.setStoresMoved(m_bridge->migrateStores(preferences));
        }
        // Settings lists the recordings: here an empty scratch folder,
        // never the user's Documents
        m_bridge->setRecordingsRootForTesting(m_recordingsDir.path());
        m_harness.setRecordingsRoot(m_recordingsDir.path());
        BridgeSingleton::instance = m_bridge.get();
        SessionBridge* bridge = m_bridge.get();
        RecordingFrameSet::setSignalFileText(
            [bridge](const ecuio_signal_set_t* set) {
                return bridge->signalFileTextOfSet(set);
            });
        // As main() wires it: a bt: URI is refused before core is asked
        m_bluetooth = std::make_unique<BluetoothDevices>();
        BluetoothDevices::instance = m_bluetooth.get();
        m_bluetooth->attachTo(m_bridge.get());
        m_relay = std::make_unique<AdapterRelay>();
        m_relay->setFactory([](const QString&) {
            return std::unique_ptr<RelayAdapter>(new OpenAdapter);
        });
        AdapterRelay::instance = m_relay.get();
        qmlRegisterSingletonInstance("AppTest", 1, 0, "Harness", &m_harness);
    }

    void cleanupTestCase()
    {
        m_harness.clearFakeKnobs();
        RecordingFrameSet::setSignalFileText({});
        m_bridge.reset();   // ends a session a test left up, joining its threads
        BridgeSingleton::instance = nullptr;
        m_bluetooth.reset(); // after the bridge: its sessions are closed
        BluetoothDevices::instance = nullptr;
        m_relay.reset();
        AdapterRelay::instance = nullptr;
    }

private:
    QTemporaryDir m_settingsDir;
    QTemporaryDir m_recordingsDir;
    RefusingNetworkFactory m_networkFactory;
    RefusingUrlInterceptor m_urlInterceptor;
    Harness m_harness;
    std::unique_ptr<BluetoothDevices> m_bluetooth;
    std::unique_ptr<SessionBridge> m_bridge;
    std::unique_ptr<AdapterRelay> m_relay;
};

}  // namespace

int main(int argc, char** argv)
{
    QTEST_SET_MAIN_SOURCE_PATH
    Setup setup;
    const std::string sourceDir = ECUIO_QML_TESTS;
    return quick_test_main_with_setup(argc, argv, "app", sourceDir.c_str(),
                                      &setup);
}

#include "test_qml.moc"
