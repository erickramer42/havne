// File/layer: app/main.cpp | Qt6 Gui/Qml/Quick, app entry point, C++17
// Testing: Manual smoke; BENCH (the phone run sheet); CI android-build
//          (compiles it)

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlExtensionPlugin>
#include <QQuickStyle>
#include <QSettings>
#include <QStringList>
#include <QStyleHints>
#include <QTranslator>
#include <QWindow>

#include <memory>
#include <utility>

#ifdef Q_OS_ANDROID
#include "platform/accessiblehold.h"
#include "platform/androidsession.h"
#include "bluetooth/btrelay.h"
#endif
#include "bluetooth/adapterrelay.h"
#include "bluetooth/bluetoothdevices.h"
#include "bridge/bridgesingleton.h"
#include "bridge/carryover.h"
#include "operation/operationflow.h"
#include "platform/sessionendguard.h"
#include "recording/recording_frameset.h"
#include "recording/recordingexport.h"
#include "bluetooth/refusing_network.h"
#include "bridge/sessionbridge.h"
#if defined(Q_OS_ANDROID) || defined(Q_OS_WIN) || defined(Q_OS_LINUX)
#include "platform/windowtheme.h"
#endif
#include "ecuio/version.h"

// The App module is a static library (app/CMakeLists.txt); this pulls
// in its plugin, which registers the module's types
Q_IMPORT_QML_PLUGIN(AppPlugin)

#ifdef Q_OS_ANDROID
// No drawing while the app isn't active. With the event loops kept running
// in the background (ADR-0029), Qt 6.12's Android plugin destroys
// the window's surface as the screen goes off, then still delivers an expose
// that draws; the draw waits for a new surface, which Android doesn't make
// with the screen off, and the drawing thread stops until the screen comes
// back. With the basic render
// loop every draw starts from these two events on the GUI thread; Qt sends
// a new expose when the app is active again, so the page redraws then.
class NoDrawWhileInactive : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if ((event->type() == QEvent::Expose ||
             event->type() == QEvent::UpdateRequest) &&
            QGuiApplication::applicationState() != Qt::ApplicationActive) {
            return true;
        }
        return QObject::eventFilter(watched, event);
    }
};
#endif

static bool loadMainWindow(RefusingEngine& engine)
{
#ifdef Q_OS_ANDROID
    AccessibleHold accessibleHoldBeforeAnyQml;
#endif
    engine.loadFromModule("App", "Main");
    if (engine.rootObjects().isEmpty()) {
        return false;
    }
#ifdef Q_OS_ANDROID
    accessibleHoldBeforeAnyQml.windowLoaded();
#endif
    return true;
}

// Barlow (bundled; Theme loads the same files) is the application's
// font, since a Text takes no family from a window; if Regular fails
// to load the platform's font stays, as in Theme.fontFamily
static void useBarlow()
{
    bool barlow = false;
    for (const char *file : {"Barlow-Regular", "Barlow-Medium", "Barlow-SemiBold", "Barlow-Bold"}) {
        const QString path = QStringLiteral(":/qt/qml/App/fonts/%1.ttf").arg(QLatin1String(file));
        const bool loaded = QFontDatabase::addApplicationFont(path) >= 0;
        if (QLatin1String(file) == QLatin1String("Barlow-Regular")) {
            barlow = loaded;
        }
    }
    if (barlow) {
        QFont font = QGuiApplication::font();
        font.setFamily(QStringLiteral("Barlow"));
        QGuiApplication::setFont(font);
    }
}

static void installTranslation(QTranslator& translator)
{
    if (translator.load(QLocale(), QStringLiteral("havne"), QStringLiteral("_"),
                        QStringLiteral(":/i18n"))) {
        QCoreApplication::installTranslator(&translator);
    }
}

// Dark, the default look, for the first frame: a dark title bar on
// Windows and Android's system bars drawn for a dark app, not over a
// white strip;
// WindowTheme follows the look from then on
static void setFirstLook()
{
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    useBarlow();
}

// trap: the guard holds the main window, so it must go before the engine
static std::unique_ptr<SessionEndGuard> guardSessionEnd(
    QGuiApplication& app, SessionBridge& bridge, RefusingEngine& engine)
{
    auto* operation = qobject_cast<OperationFlow*>(
        bridge.property("operation").value<QObject*>());
    if (operation == nullptr) {
        bridge.logEvent(QStringLiteral(
            "The session-end guard is off: the bridge has no operation flow"));
    }
    auto guard = std::make_unique<SessionEndGuard>(
        [operation] { return operation != nullptr && operation->writing(); },
        [operation] {
            return operation != nullptr && operation->stopForEndQuery();
        },
        qobject_cast<QWindow*>(engine.rootObjects().constFirst()));
    if (operation != nullptr) {
        QObject::connect(operation, &OperationFlow::stateChanged, guard.get(),
                         &SessionEndGuard::refresh);
    }
    QObject::connect(&app, &QGuiApplication::commitDataRequest, guard.get(),
                     &SessionEndGuard::commitData, Qt::DirectConnection);
    app.installNativeEventFilter(guard.get());
    return guard;
}

int main(int argc, char *argv[])
{
    // Qt 6.12's incremental collector can crash sweeping a QVariantMap's JS
    // wrapper whose map is gone; whole collections (a time limit of 0) don't
    if (!qEnvironmentVariableIsSet("QV4_GC_TIMELIMIT")) {
        qputenv("QV4_GC_TIMELIMIT", "0");
    }
#ifdef Q_OS_ANDROID
    // Qt Quick's basic render loop: every draw on the GUI thread, started
    // by an event NoDrawWhileInactive sees. A frame the threaded loop's
    // render thread began as the screen went off stalled, the GUI thread
    // waiting on it
    if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP")) {
        qputenv("QSG_RENDER_LOOP", "basic");
    }
#endif
    QGuiApplication app(argc, argv);
    app.setOrganizationName("Havne");
    app.setApplicationName("Havne");
    app.setApplicationVersion(QStringLiteral(ECUIO_VERSION_STRING));

    QTranslator translator;
    installTranslation(translator);
    setFirstLook();

    // HAVNE_SETTINGS_DIR puts this instance's preferences in an ini file
    // there, so a scripted run neither reads nor changes the user's (the
    // registry on Windows)
    const QString settingsDir = qEnvironmentVariable("HAVNE_SETTINGS_DIR");
    if (!settingsDir.isEmpty()) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir);
    }
    // The earlier product name's preferences, copied once into an empty
    // store before anything reads it (ADR-0001)
    const int carriedOver =
        carryOverSettings(earlierProductName(), earlierProductName(),
                          app.organizationName(), app.applicationName());

    QQuickStyle::setStyle("Basic");

    // An export, import or report killed mid-way leaves its temporary copy
    // behind
    RecordingExport::removeStaleCopies(QDir::tempPath(),
                                       QDateTime::currentDateTimeUtc());

    // Declared before the bridge, so it outlives the bridge's sessions:
    // the Bluetooth links' streams unregister when it goes (ADR-0028)
    BluetoothDevices bluetooth;
    BluetoothDevices::instance = &bluetooth;

    // Declared before the engine, so it outlives everything QML holds.
    SessionBridge bridge;
    BridgeSingleton::instance = &bridge;
    // Keys a frames open through a registered profile by its signal file
    RecordingFrameSet::setSignalFileText(
        [&bridge](const ecuio_signal_set_t* set) {
            return bridge.signalFileTextOfSet(set);
        });
    bluetooth.attachTo(&bridge);
    // A paired adapter relayed to a computer over USB (ADR-0047): the
    // phone's build alone has a factory, so elsewhere it can't start
    AdapterRelay relay;
    AdapterRelay::instance = &relay;
#ifdef Q_OS_ANDROID
    relay.setFactory([](const QString& address) {
        return std::unique_ptr<RelayAdapter>(new BtRelayAdapter(address));
    });
#endif
#ifdef Q_OS_ANDROID
    // The foreground service while an adapter session is up or a relay
    // runs (ADR-0029)
    AndroidSession androidSession(&bridge, &relay);
#endif

    // The vehicles' signal files moved into the plugin store, once, before
    // any page reads the vehicle book (ADR-0064)
    QStringList storesMoved;
    {
        QSettings preferences;
        storesMoved = bridge.migrateStores(preferences);
    }

    RefusingEngine engine;
    if (!loadMainWindow(engine)) {
        qCritical("=== QML FAILED TO LOAD ===");
        return -1;
    }
    if (carriedOver > 0) {
        bridge.logEvent(
            QStringLiteral("Preferences carried over from %1: %2 settings")
                .arg(earlierProductName())
                .arg(carriedOver));
    }
    for (const QString& line : std::as_const(storesMoved)) {
        bridge.logEvent(line);
    }
    const auto sessionEnd = guardSessionEnd(app, bridge, engine);
    // On Linux the color scheme alone: never the window's frame
#if defined(Q_OS_ANDROID) || defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    if (auto *window =
            qobject_cast<QWindow *>(engine.rootObjects().constFirst())) {
        if (auto* theme = engine.singletonInstance<QObject*>("App", "Theme")) {
            new WindowTheme(theme, window);
        }
#ifdef Q_OS_ANDROID
        window->installEventFilter(new NoDrawWhileInactive(window));
#endif
    }
#endif

    return app.exec();
}
