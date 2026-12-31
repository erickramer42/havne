#include <QAccessible>
#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMutex>
#include <QPointer>
#include <QPointingDevice>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QWindow>

#include <functional>
#include <memory>

#include "bridge/bridgesingleton.h"
#include "bridge/sessionbridge.h"
#include "featuredrive_gate.h"
#include "screengrab_gate.h"

namespace {

constexpr int LogKeep = 2000;
constexpr int SettleMs = 80;
constexpr int PollMs = 50;
constexpr int PickGiveUpMs = 3000;
constexpr int ConnectGiveUpMs = 20000;
constexpr qint64 LineMax = 1 << 20;
constexpr int ListViewContain = 4;

using Answer = std::function<void(const QJsonObject&)>;
using Done = std::function<void(const QString& error)>;

QJsonObject failed(const QString& why)
{
    return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), why}};
}

QJsonObject fine(QJsonObject more = {})
{
    more.insert(QStringLiteral("ok"), true);
    return more;
}

QString refusedUri()
{
    return QStringLiteral("refused: only mock://, replay:// or the fake J2534 DLL");
}

void refuseEveryOtherUriBeforeCore(SessionBridge* bridge)
{
    bridge->setStreamPreparer([inner = bridge->streamPreparer()](const QString& uri) {
        if (!featuredrive::uriAllowed(uri)) {
            return refusedUri();
        }
        return inner ? inner(uri) : QString();
    });
}

struct Kept {
    QMutex lock;
    QStringList warnings;
    QStringList activity;
    qint64 warningsSeen = 0;
    qint64 activitySeen = 0;
};

Kept& kept()
{
    static Kept k;
    return k;
}

void keep(QStringList& list, qint64& seen, const QString& line)
{
    list.append(line);
    ++seen;
    if (list.size() > LogKeep) {
        list.removeFirst();
    }
}

QtMessageHandler g_previous = nullptr;

void onMessage(QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
{
    if (type != QtDebugMsg && type != QtInfoMsg) {
        QString line = msg;
        if (ctx.file != nullptr && *ctx.file != '\0') {
            line += QStringLiteral(" (%1:%2)").arg(QString::fromUtf8(ctx.file)).arg(ctx.line);
        }
        Kept& k = kept();
        const QMutexLocker locker(&k.lock);
        keep(k.warnings, k.warningsSeen, line);
    }
    if (g_previous != nullptr) {
        g_previous(type, ctx, msg);
    }
}

void collect(QQuickItem* item, QList<QQuickItem*>& out)
{
    out.append(item);
    for (QQuickItem* child : item->childItems()) {
        collect(child, out);
    }
}

QList<QQuickItem*> allItems()
{
    QList<QQuickItem*> out;
    for (QWindow* w : QGuiApplication::topLevelWindows()) {
        if (auto* q = qobject_cast<QQuickWindow*>(w); q != nullptr && q->isVisible()) {
            collect(q->contentItem(), out);
        }
    }
    return out;
}

QQuickWindow* mainWindow()
{
    for (QWindow* w : QGuiApplication::topLevelWindows()) {
        if (auto* q = qobject_cast<QQuickWindow*>(w)) {
            return q;
        }
    }
    return nullptr;
}

QString stringOf(const QObject* o, const char* name)
{
    const QVariant v = o->property(name);
    return v.metaType().id() == QMetaType::QString ? v.toString() : QString();
}

QString textOf(const QObject* o)
{
    for (const char* name : {"text", "displayText", "label", "title"}) {
        const QString s = stringOf(o, name);
        if (!s.isEmpty()) {
            return s;
        }
    }
    return {};
}

QString labelOf(QObject* o)
{
    QString label = stringOf(o, "label");
    if (label.isEmpty()) {
        label = textOf(o);
    }
    if (label.isEmpty()) {
        if (QAccessibleInterface* a = QAccessible::queryAccessibleInterface(o)) {
            label = a->text(QAccessible::Name);
        }
    }
    return label;
}

QString describe(const QObject* o)
{
    if (o == nullptr) {
        return QStringLiteral("nothing");
    }
    for (const QObject* at = o; at != nullptr; at = at->parent()) {
        if (!at->objectName().isEmpty()) {
            return at == o ? at->objectName()
                           : QStringLiteral("%1 in %2").arg(
                                 QString::fromUtf8(o->metaObject()->className()),
                                 at->objectName());
        }
    }
    return QString::fromUtf8(o->metaObject()->className());
}

bool within(const QQuickItem* inner, const QQuickItem* outer)
{
    for (const QQuickItem* at = inner; at != nullptr; at = at->parentItem()) {
        if (at == outer) {
            return true;
        }
    }
    return false;
}

struct Choice {
    QQuickItem* item = nullptr;
    QString error;
};

// trap: a swipe view keeps its next page visible beside the window; only a vertical scroll brings an item in
bool pagedOut(const QQuickItem* item)
{
    const QQuickWindow* window = item->window();
    if (window == nullptr) {
        return false;
    }
    const qreal x = item->mapToScene(QPointF(item->width() / 2, 0)).x();
    return x < 0 || x > window->width();
}

Choice choose(const QJsonObject& req, bool firstShown = false)
{
    const QString pattern = req.value(QStringLiteral("object")).toString();
    const int nth = req.value(QStringLiteral("nth")).toInt(-1);
    QList<QQuickItem*> found;
    QList<QQuickItem*> shown;
    for (QQuickItem* item : allItems()) {
        if (featuredrive::nameMatches(pattern, item->objectName())) {
            found.append(item);
            if (item->isVisible() && !pagedOut(item)) {
                shown.append(item);
            }
        }
    }
    const QList<QQuickItem*>& pool = shown.isEmpty() ? found : shown;
    if (pool.isEmpty()) {
        return {nullptr, QStringLiteral("not found: %1").arg(pattern)};
    }
    if (nth >= 0) {
        return nth < pool.size()
                   ? Choice{pool[nth], {}}
                   : Choice{nullptr, QStringLiteral("only %1 match").arg(pool.size())};
    }
    if (shown.size() > 1 && !firstShown) {
        QStringList names;
        for (const QQuickItem* i : std::as_const(shown).first(qMin<qsizetype>(shown.size(), 5))) {
            names << i->objectName();
        }
        return {nullptr, QStringLiteral("%1 shown match (%2): give --nth or --text")
                             .arg(shown.size())
                             .arg(names.join(QStringLiteral(", ")))};
    }
    return {pool.first(), {}};
}

QJsonObject readOf(const QQuickItem* item)
{
    QJsonObject out{{QStringLiteral("object"), item->objectName()},
                    {QStringLiteral("found"), true},
                    {QStringLiteral("visible"), item->isVisible()},
                    {QStringLiteral("enabled"), item->isEnabled()},
                    {QStringLiteral("text"), textOf(item)}};
    const QVariant checked = item->property("checked");
    if (checked.isValid()) {
        out.insert(QStringLiteral("checked"), checked.toBool());
    }
    return out;
}

void bringIntoView(QQuickItem* item)
{
    for (QQuickItem* up = item->parentItem(); up != nullptr; up = up->parentItem()) {
        if (!up->inherits("QQuickFlickable")) {
            continue;
        }
        const QRectF r = item->mapRectToItem(up, item->boundingRect());
        const qreal h = up->height();
        qreal shift = 0;
        if (r.top() < 0 || r.height() > h) {
            shift = r.top();
        } else if (r.bottom() > h) {
            shift = r.bottom() - h;
        }
        if (shift == 0) {
            continue;
        }
        const qreal originY = up->property("originY").toReal();
        const qreal most = qMax(originY, originY + up->property("contentHeight").toReal() - h);
        const qreal y = qBound(originY, up->property("contentY").toReal() + shift, most);
        up->setProperty("contentY", y);
    }
}

void click(QQuickItem* item, const Done& done)
{
    QQuickWindow* window = item->window();
    if (window == nullptr || !item->isVisible()) {
        done(QStringLiteral("not visible"));
        return;
    }
    const QPointF at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    if (!QRectF(QPointF(0, 0), window->size()).contains(at)) {
        done(QStringLiteral("outside the window"));
        return;
    }
    const QPointF global = window->mapToGlobal(at);
    const QPointingDevice* mouse = QPointingDevice::primaryPointingDevice();
    QMouseEvent press(QEvent::MouseButtonPress, at, at, global, Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier, mouse);
    QCoreApplication::sendEvent(window, &press);
    QObject* grabber = press.points().isEmpty()
                           ? nullptr
                           : press.exclusiveGrabber(press.points().constFirst());
    if (grabber == nullptr && !press.points().isEmpty()) {
        const auto passive = press.passiveGrabbers(press.points().constFirst());
        if (!passive.isEmpty()) {
            grabber = passive.constFirst();
        }
    }
    auto* taker = qobject_cast<QQuickItem*>(grabber);
    if (taker == nullptr && grabber != nullptr) {
        taker = qobject_cast<QQuickItem*>(grabber->parent());
    }
    const bool enabled = item->isEnabled();
    QMouseEvent release(QEvent::MouseButtonRelease, at, at, global, Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier, mouse);
    QCoreApplication::sendEvent(window, &release);
    // trap: the item's own container takes a disabled item's press, so only a taker outside it is a cover
    if (taker != nullptr && within(taker, item)) {
        done({});
    } else if (taker != nullptr && !within(item, taker)) {
        done(QStringLiteral("covered: the press went to %1").arg(describe(grabber)));
    } else if (!enabled) {
        done(QStringLiteral("disabled: the press did nothing"));
    } else {
        done(QStringLiteral("the press went to %1").arg(describe(grabber)));
    }
}

void press(QQuickItem* item, const Done& done)
{
    if (!item->isVisible()) {
        done(QStringLiteral("not visible"));
        return;
    }
    bringIntoView(item);
    QPointer<QQuickItem> guard(item);
    QTimer::singleShot(SettleMs, qApp, [guard, done] {
        if (guard.isNull()) {
            done(QStringLiteral("gone before the press"));
            return;
        }
        click(guard.data(), done);
    });
}

void sendKey(QQuickWindow* window, int key, Qt::KeyboardModifiers mods, const QString& text)
{
    QKeyEvent down(QEvent::KeyPress, key, mods, text);
    QCoreApplication::sendEvent(window, &down);
    QKeyEvent up(QEvent::KeyRelease, key, mods, text);
    QCoreApplication::sendEvent(window, &up);
}

void clearField(QQuickWindow* window)
{
    sendKey(window, Qt::Key_A, Qt::ControlModifier, {});
    sendKey(window, Qt::Key_Backspace, Qt::NoModifier, {});
}

int keyOf(QChar c)
{
    const QChar u = c.toUpper();
    return u.unicode() < 0x80 && u.isPrint() ? u.unicode() : Qt::Key_unknown;
}

void waitFor(std::function<bool()> test, int giveUpMs, std::function<void(bool)> then)
{
    auto* timer = new QTimer(qApp);
    timer->setInterval(PollMs);
    auto left = std::make_shared<int>(giveUpMs);
    QObject::connect(timer, &QTimer::timeout, timer, [timer, test, then, left] {
        *left -= PollMs;
        const bool ok = test();
        if (ok || *left <= 0) {
            timer->stop();
            timer->deleteLater();
            then(ok);
        }
    });
    timer->start();
}

class Channel : public QObject
{
public:
    Channel(const QString& token, QObject* parent) : QObject(parent), m_token(token)
    {
        m_server.setSocketOptions(QLocalServer::UserAccessOption);
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket* s = m_server.nextPendingConnection()) {
                connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
                connect(s, &QLocalSocket::readyRead, this, [this, s] { readFrom(s); });
            }
        });
    }

    bool listen(const QString& name)
    {
        QLocalServer::removeServer(name);
        return m_server.listen(name);
    }

private:
    void readFrom(QLocalSocket* s)
    {
        while (s->canReadLine()) {
            const QByteArray line = s->readLine(LineMax).trimmed();
            if (!line.isEmpty()) {
                handle(s, line);
            }
        }
        if (s->bytesAvailable() > LineMax) {
            s->abort();
        }
    }

    void handle(QLocalSocket* s, const QByteArray& line)
    {
        QPointer<QLocalSocket> to(s);
        const Answer answer = [to](const QJsonObject& out) {
            if (!to.isNull()) {
                to->write(QJsonDocument(out).toJson(QJsonDocument::Compact) + '\n');
                to->flush();
            }
        };
        const QJsonObject req = QJsonDocument::fromJson(line).object();
        if (req.value(QStringLiteral("token")).toString() != m_token) {
            answer(failed(QStringLiteral("refused: wrong token")));
            s->disconnectFromServer();
            return;
        }
        run(req, answer);
    }

    void run(const QJsonObject& req, const Answer& answer)
    {
        const QString cmd = req.value(QStringLiteral("cmd")).toString();
        if (cmd == QLatin1String("ping")) {
            answer(fine({{QStringLiteral("pid"), QCoreApplication::applicationPid()},
                         {QStringLiteral("window"), mainWindow() != nullptr}}));
        } else if (cmd == QLatin1String("connect")) {
            connectTo(req.value(QStringLiteral("uri")).toString(), answer);
        } else if (cmd == QLatin1String("list")) {
            list(req, answer);
        } else if (cmd == QLatin1String("log")) {
            log(answer);
        } else if (cmd == QLatin1String("file")) {
            answerDialog(req.value(QStringLiteral("file")).toString(), answer);
        } else if (cmd == QLatin1String("quit")) {
            answer(fine());
            QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        } else if (cmd == QLatin1String("shot") && req.value(QStringLiteral("object")).toString().isEmpty()) {
            shot(nullptr, req, answer);
        } else if (cmd == QLatin1String("read") || cmd == QLatin1String("press")
                   || cmd == QLatin1String("type") || cmd == QLatin1String("pick")
                   || cmd == QLatin1String("shot")) {
            const Choice c = choose(req, cmd == QLatin1String("read"));
            if (c.item == nullptr) {
                answer(cmd == QLatin1String("read") && c.error.startsWith(QLatin1String("not found"))
                           ? fine({{QStringLiteral("found"), false},
                                   {QStringLiteral("visible"), false},
                                   {QStringLiteral("enabled"), false}})
                           : failed(c.error));
                return;
            }
            if (cmd == QLatin1String("read")) {
                answer(fine(readOf(c.item)));
            } else if (cmd == QLatin1String("press")) {
                press(c.item, [answer](const QString& e) {
                    answer(e.isEmpty() ? fine() : failed(e));
                });
            } else if (cmd == QLatin1String("type")) {
                type(c.item, req, answer);
            } else if (cmd == QLatin1String("pick")) {
                pick(c.item, req.value(QStringLiteral("option")).toString(), answer);
            } else {
                shot(c.item, req, answer);
            }
        } else {
            answer(failed(QStringLiteral("unknown command: %1").arg(cmd)));
        }
    }

    static void connectTo(const QString& uri, const Answer& answer)
    {
        SessionBridge* bridge = BridgeSingleton::instance;
        if (!featuredrive::uriAllowed(uri)) {
            answer(failed(refusedUri()));
            return;
        }
        if (bridge == nullptr) {
            answer(failed(QStringLiteral("no bridge yet")));
            return;
        }
        auto* context = new QObject(bridge);
        connect(bridge, &SessionBridge::connectResult, context,
                [context, answer](const QString& to, const QString& error) {
                    context->deleteLater();
                    answer(error.isEmpty() ? fine({{QStringLiteral("uri"), to}}) : failed(error));
                });
        QTimer::singleShot(ConnectGiveUpMs, context, [context, answer] {
            context->deleteLater();
            answer(failed(QStringLiteral("no connect result in %1 s").arg(ConnectGiveUpMs / 1000)));
        });
        bridge->connectSessionAsync(uri);
    }

    static void answerDialog(const QString& path, const Answer& answer)
    {
        QQuickWindow* window = mainWindow();
        if (window == nullptr || path.isEmpty()) {
            answer(failed(QStringLiteral("no window or no file")));
            return;
        }
        for (QObject* o : window->findChildren<QObject*>()) {
            const bool folder = o->inherits("QQuickFolderDialog");
            if ((!folder && !o->inherits("QQuickFileDialog")) || !o->property("visible").toBool()) {
                continue;
            }
            // trap: accept() takes the non-native dialog's own pick over selectedFile, so close it and answer as it would
            QMetaObject::invokeMethod(o, "close");
            o->setProperty(folder ? "selectedFolder" : "selectedFile", QUrl::fromLocalFile(path));
            QMetaObject::invokeMethod(o, "accepted", Qt::QueuedConnection);
            answer(fine({{QStringLiteral("dialog"), o->property("title").toString()}}));
            return;
        }
        answer(failed(QStringLiteral("no file dialog is open")));
    }

    static void list(const QJsonObject& req, const Answer& answer)
    {
        const QString pattern = req.value(QStringLiteral("object")).toString();
        QJsonArray items;
        for (QQuickItem* item : allItems()) {
            if (featuredrive::nameMatches(pattern, item->objectName())) {
                items.append(QJsonObject{{QStringLiteral("object"), item->objectName()},
                                         {QStringLiteral("label"), labelOf(item)},
                                         {QStringLiteral("visible"), item->isVisible()}});
            }
        }
        answer(fine({{QStringLiteral("items"), items}}));
    }

    static void log(const Answer& answer)
    {
        Kept& k = kept();
        const QMutexLocker locker(&k.lock);
        answer(fine({{QStringLiteral("warnings"), QJsonArray::fromStringList(k.warnings)},
                     {QStringLiteral("activity"), QJsonArray::fromStringList(k.activity)},
                     {QStringLiteral("warningsSeen"), k.warningsSeen},
                     {QStringLiteral("activitySeen"), k.activitySeen}}));
    }

    static void type(QQuickItem* item, const QJsonObject& req, const Answer& answer)
    {
        const QString text = req.value(QStringLiteral("text")).toString();
        const bool enter = req.value(QStringLiteral("enter")).toBool();
        QPointer<QQuickItem> guard(item);
        press(item, [guard, text, enter, answer](const QString& e) {
            if (!e.isEmpty() || guard.isNull()) {
                answer(failed(e.isEmpty() ? QStringLiteral("gone") : e));
                return;
            }
            QQuickWindow* window = guard->window();
            if (window == nullptr || !within(window->activeFocusItem(), guard.data())) {
                answer(failed(QStringLiteral("the press gave it no keyboard focus")));
                return;
            }
            clearField(window);
            for (const QChar c : text) {
                sendKey(window, keyOf(c), Qt::NoModifier, QString(c));
            }
            if (enter) {
                sendKey(window, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
            }
            answer(fine({{QStringLiteral("text"), textOf(guard.data())}}));
        });
    }

    static void pick(QQuickItem* combo, const QString& option, const Answer& answer)
    {
        auto* popup = combo->property("popup").value<QObject*>();
        int index = -1;
        if (popup == nullptr
            || !QMetaObject::invokeMethod(combo, "find", Q_RETURN_ARG(int, index),
                                          Q_ARG(QString, option))) {
            answer(failed(QStringLiteral("not a list to pick from")));
            return;
        }
        if (index < 0) {
            QStringList options;
            const int count = combo->property("count").toInt();
            for (int i = 0; i < count && i < 8; ++i) {
                QString text;
                QMetaObject::invokeMethod(combo, "textAt", Q_RETURN_ARG(QString, text), Q_ARG(int, i));
                options << text;
            }
            answer(failed(QStringLiteral("no option '%1' (has: %2)")
                              .arg(option, options.join(QStringLiteral(" | ")))));
            return;
        }
        QPointer<QQuickItem> guard(combo);
        QPointer<QObject> pop(popup);
        const auto choose = [guard, pop, index, answer] {
            if (guard.isNull() || pop.isNull()) {
                answer(failed(QStringLiteral("gone")));
                return;
            }
            auto* view = pop->property("contentItem").value<QQuickItem*>();
            if (view == nullptr) {
                answer(failed(QStringLiteral("the list has no view")));
                return;
            }
            QMetaObject::invokeMethod(view, "positionViewAtIndex", Q_ARG(int, index),
                                      Q_ARG(int, ListViewContain));
            QQuickItem* row = nullptr;
            QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row),
                                      Q_ARG(int, index));
            if (row == nullptr) {
                answer(failed(QStringLiteral("the option's row is not shown")));
                return;
            }
            press(row, [guard, index, answer](const QString& e) {
                if (!e.isEmpty() || guard.isNull()) {
                    answer(failed(e.isEmpty() ? QStringLiteral("gone") : e));
                    return;
                }
                waitFor([guard, index] {
                    return guard.isNull() || guard->property("currentIndex").toInt() == index;
                }, PickGiveUpMs, [guard, answer](bool ok) {
                    answer(ok && !guard.isNull()
                               ? fine({{QStringLiteral("text"), textOf(guard.data())}})
                               : failed(QStringLiteral("the pick did not take")));
                });
            });
        };
        if (popup->property("opened").toBool()) {
            choose();
            return;
        }
        press(combo, [pop, choose, answer](const QString& e) {
            if (!e.isEmpty()) {
                answer(failed(e));
                return;
            }
            waitFor([pop] { return pop.isNull() || pop->property("opened").toBool(); },
                    PickGiveUpMs, [choose, answer](bool ok) {
                        if (ok) {
                            choose();
                        } else {
                            answer(failed(QStringLiteral("the list never opened")));
                        }
                    });
        });
    }

    static void shot(QQuickItem* item, const QJsonObject& req, const Answer& answer)
    {
        QQuickWindow* window = item != nullptr ? item->window() : mainWindow();
        const QString file = req.value(QStringLiteral("file")).toString();
        if (window == nullptr || file.isEmpty()) {
            answer(failed(QStringLiteral("no window or no file")));
            return;
        }
        if (item != nullptr && !item->isVisible()) {
            answer(failed(QStringLiteral("not visible")));
            return;
        }
        QImage image = window->grabWindow();
        if (item != nullptr) {
            const qreal scale = window->width() > 0 ? qreal(image.width()) / window->width() : 1;
            const QRectF r = item->mapRectToScene(item->boundingRect());
            image = image.copy(QRectF(r.topLeft() * scale, r.size() * scale).toAlignedRect());
        }
        const QString part = file + QStringLiteral(".part");
        if (image.isNull() || !image.save(part, "PNG")) {
            answer(failed(QStringLiteral("cannot write %1").arg(part)));
            return;
        }
        QFile::remove(file);
        if (!QFile::rename(part, file)) {
            answer(failed(QStringLiteral("cannot write %1").arg(file)));
            return;
        }
        answer(fine({{QStringLiteral("file"), file},
                     {QStringLiteral("size"),
                      QStringLiteral("%1x%2").arg(image.width()).arg(image.height())}}));
    }

    QLocalServer m_server;
    QString m_token;
};

void armDrive()
{
    const QString name = qEnvironmentVariable("HAVNE_DRIVE");
    const QString token = qEnvironmentVariable("HAVNE_DRIVE_TOKEN");
    if (name.isEmpty()) {
        return;
    }
    qunsetenv("HAVNE_DRIVE_TOKEN");
    if (!featuredrive::channelOn(name, token)) {
        qWarning("feature drive: HAVNE_DRIVE_TOKEN is missing or short, the channel stays off");
        return;
    }
    QStandardPaths::setTestModeEnabled(true);
    g_previous = qInstallMessageHandler(onMessage);
    auto* channel = new Channel(token, qApp);
    if (!channel->listen(name)) {
        qWarning("feature drive: cannot listen on %s", qPrintable(name));
        return;
    }
    // trap: queued now, so it runs after main() gives the bridge its preparer and before QML's Qt.callLater reconnect on open
    QMetaObject::invokeMethod(qApp, [] {
        SessionBridge* bridge = BridgeSingleton::instance;
        if (bridge == nullptr) {
            qWarning("feature drive: no bridge to guard, the app quits");
            QCoreApplication::exit(1);
            return;
        }
        refuseEveryOtherUriBeforeCore(bridge);
        // trap: the test mode leaves Documents as it is, so a driven run would record into, and list, the user's own recordings
        const QString prefs = qEnvironmentVariable("HAVNE_SETTINGS_DIR");
        if (!prefs.isEmpty()) {
            bridge->setRecordingsRootForTesting(prefs + QStringLiteral("/recordings"));
        }
    }, Qt::QueuedConnection);
    const QSize size = screengrab::sizeFrom(qEnvironmentVariable("HAVNE_DRIVE_SIZE"));
    const bool phone = qEnvironmentVariable("HAVNE_DRIVE_FORM") == QLatin1String("phone");
    auto* poll = new QTimer(qApp);
    poll->setInterval(PollMs);
    QObject::connect(poll, &QTimer::timeout, poll, [poll, size, phone] {
        QQuickWindow* window = mainWindow();
        SessionBridge* bridge = BridgeSingleton::instance;
        if (window == nullptr || bridge == nullptr) {
            return;
        }
        poll->stop();
        poll->deleteLater();
        if (phone) {
            window->setProperty("testMobile", true);
            window->setProperty("driveMobile", true);
        }
        if (size.isValid()) {
            window->resize(size);
        }
        QObject::connect(bridge, &SessionBridge::logMessage, qApp, [](const QString& line) {
            Kept& k = kept();
            const QMutexLocker locker(&k.lock);
            keep(k.activity, k.activitySeen, line);
        });
    });
    poll->start();
}

}

Q_COREAPP_STARTUP_FUNCTION(armDrive)
