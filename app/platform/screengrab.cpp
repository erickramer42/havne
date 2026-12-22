#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMetaObject>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QVariantMap>
#include <QWindow>

#include "bridge/bridgesingleton.h"
#include "bridge/sessionbridge.h"
#include "screengrab_gate.h"

namespace {

constexpr int SettleMs = 1500;
constexpr int GiveUpMs = 30000;
constexpr int DashboardPage = 1;
constexpr int LivePage = 2;
constexpr int DiagnosticsPage = 3;

class ScreenGrab : public QObject
{
public:
    ScreenGrab(QObject* root, SessionBridge* bridge,
               const screengrab::Request& request)
        : QObject(root), m_root(root), m_bridge(bridge), m_request(request)
    {}

    void start()
    {
        using screengrab::Screen;
        QTimer::singleShot(GiveUpMs, this, [this] {
            if (!m_done) {
                qWarning("screen grab: %s never showed",
                         qPrintable(QFileInfo(m_request.file).baseName()));
            }
        });
        const QSize size =
            screengrab::sizeFrom(qEnvironmentVariable("HAVNE_GRAB_SIZE"));
        if (size.isValid()) {
            m_phone = true;
            m_root->setProperty("testMobile", true);
            m_root->setProperty("width", size.width());
            m_root->setProperty("height", size.height());
        }
        const QSize window =
            screengrab::sizeFrom(qEnvironmentVariable("HAVNE_GRAB_WINDOW"));
        if (window.isValid()) {
            m_root->setProperty("width", window.width());
            m_root->setProperty("height", window.height());
        }
        m_root->setProperty("menuMock",
                            qEnvironmentVariable("HAVNE_GRAB_MENU"));
        if (m_request.screen == Screen::Connect) {
            if (!QMetaObject::invokeMethod(m_root, "openConnect")) {
                qWarning("screen grab: no openConnect on the root");
                return;
            }
            settle();
            return;
        }
        connect(m_bridge, &SessionBridge::connectResult, this,
                [this](const QString&, const QString& error) {
                    if (!error.isEmpty()) {
                        qWarning("screen grab: connect failed: %s",
                                 qPrintable(error));
                        return;
                    }
                    if (open()) {
                        settle();
                    }
                });
        m_bridge->connectSessionAsync(QStringLiteral("mock://demo"));
    }

private:
    bool open()
    {
        if (m_request.screen == screengrab::Screen::Consent) {
            return m_root->setProperty("reviewScreen", demoConsent());
        }
        using screengrab::Screen;
        const int page = m_request.screen == Screen::Live ? LivePage
                         : m_request.screen == Screen::Dashboard
                                 || m_request.screen == Screen::Drive
                             ? DashboardPage
                             : DiagnosticsPage;
        if (!QMetaObject::invokeMethod(m_root, "gotoPage",
                                       Q_ARG(QVariant, QVariant(page)))) {
            qWarning("screen grab: no gotoPage on the root");
            return false;
        }
        if (m_phone) {
            if (auto* dash = m_root->findChild<QQuickItem*>("dashboardPage")) {
                dash->setProperty("form", QStringLiteral("phone"));
            }
        }
        if (m_request.screen == Screen::Drive) {
            QTimer::singleShot(500, this, [this] { enterDrive(); });
        }
        return true;
    }

    void enterDrive()
    {
        const auto* page = m_root->findChild<QQuickItem*>("dashboardPage");
        auto* drive = page == nullptr
                          ? nullptr
                          : page->property("drivePart").value<QObject*>();
        if (drive == nullptr
            || !QMetaObject::invokeMethod(drive, "enterDrive")) {
            qWarning("screen grab: cannot enter drive");
            return;
        }
        if (qEnvironmentVariable("HAVNE_GRAB_BARS") != QLatin1String("down")) {
            drive->setProperty("barsUp", true);
            drive->setProperty("barsHeld", true);
        }
        const QSize size =
            screengrab::sizeFrom(qEnvironmentVariable("HAVNE_GRAB_SIZE"));
        if (size.isValid()) {
            m_root->setProperty("visibility", static_cast<int>(QWindow::Windowed));
            m_root->setProperty("width", size.width());
            m_root->setProperty("height", size.height());
        }
    }

    bool shown() const
    {
        const char* name = screengrab::pageObjectName(m_request.screen);
        if (*name == '\0') {
            return m_root->property("consentOpen").toBool();
        }
        const auto* page = m_root->findChild<QQuickItem*>(name);
        return page != nullptr && page->isVisible();
    }

    static QVariantMap demoConsent()
    {
        const QVariantList lines{QVariantMap{
            {QStringLiteral("heading"), QStringLiteral("What it does")},
            {QStringLiteral("text"),
             QStringLiteral("Talks to your car's modules on your behalf.")},
            {QStringLiteral("action"), false}}};
        return {
            {QStringLiteral("id"), QStringLiteral("demo.plugin")},
            {QStringLiteral("name"), QStringLiteral("Demo plugin")},
            {QStringLiteral("version"), QStringLiteral("1.0")},
            {QStringLiteral("title"),
             QStringLiteral("Allow Demo plugin 1.0 to talk to your car?")},
            {QStringLiteral("allow"), QStringLiteral("Allow")},
            {QStringLiteral("lines"), lines},
            {QStringLiteral("publisher"),
             QVariantMap{{QStringLiteral("name"), QStringLiteral("Demo")},
                         {QStringLiteral("contact"),
                          QStringLiteral("demo@example.invalid")},
                         {QStringLiteral("license"), QStringLiteral("MIT")}}},
            {QStringLiteral("terms"), QStringLiteral("Demo terms.")},
            {QStringLiteral("fingerprint"), QStringLiteral("00")},
            {QStringLiteral("fingerprintShort"), QStringLiteral("0000")},
            {QStringLiteral("review"), true},
            {QStringLiteral("reading"), false}};
    }

    void settle()
    {
        if (m_settling) {
            return;
        }
        m_settling = true;
        QTimer::singleShot(SettleMs, this, [this] { grab(); });
    }

    void grab()
    {
        auto* window = qobject_cast<QQuickWindow*>(m_root);
        if (window == nullptr) {
            return;
        }
        if (!shown()) {
            qWarning("screen grab: %s is not the screen shown, nothing saved",
                     qPrintable(QFileInfo(m_request.file).baseName()));
            return;
        }
        QImage image = window->grabWindow();
        if (image.size() != window->size()) {
            image = image.scaled(window->size(), Qt::IgnoreAspectRatio,
                                 Qt::SmoothTransformation);
        }
        const QString part = m_request.file + QStringLiteral(".part");
        if (!image.save(part, "PNG")) {
            qWarning("screen grab: cannot write %s", qPrintable(part));
            return;
        }
        QFile::remove(m_request.file);
        m_done = QFile::rename(part, m_request.file);
    }

    QObject* m_root;
    SessionBridge* m_bridge;
    screengrab::Request m_request;
    bool m_phone = false;
    bool m_settling = false;
    bool m_done = false;
};

QObject* shownWindow()
{
    for (QWindow* w : QGuiApplication::topLevelWindows()) {
        if (qobject_cast<QQuickWindow*>(w) != nullptr) {
            return w;
        }
    }
    return nullptr;
}

void arm()
{
    const auto request =
        screengrab::requestFrom(qEnvironmentVariable("HAVNE_GRAB_DIR"),
                                qEnvironmentVariable("HAVNE_GRAB_SCREEN"));
    if (request.unknown) {
        qWarning("screen grab: unknown screen '%s'",
                 qPrintable(qEnvironmentVariable("HAVNE_GRAB_SCREEN")));
        return;
    }
    if (request.screen == screengrab::Screen::None) {
        return;
    }
    auto* poll = new QTimer(qApp);
    poll->setInterval(100);
    QObject::connect(poll, &QTimer::timeout, poll, [poll, request] {
        QObject* root = shownWindow();
        if (root == nullptr || BridgeSingleton::instance == nullptr) {
            return;
        }
        poll->stop();
        (new ScreenGrab(root, BridgeSingleton::instance, request))->start();
    });
    poll->start();
}

}

Q_COREAPP_STARTUP_FUNCTION(arm)
