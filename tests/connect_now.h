#pragma once

#include <QEventLoop>
#include <QObject>
#include <QString>
#include <QTimer>

#include "bridge/sessionbridge.h"

inline QString connectNow(SessionBridge& bridge, const QString& uri,
                          int timeout_ms = 10000)
{
    if (bridge.connected() || bridge.connecting()) {
        return {};
    }
    if (bridge.disconnecting()) {
        return QStringLiteral("Disconnect in progress");
    }
    QEventLoop loop;
    bool done = false;
    QString error;
    const QMetaObject::Connection result =
        QObject::connect(&bridge, &SessionBridge::connectResult, &loop,
                         [&](const QString&, const QString& e) {
                             done = true;
                             error = e;
                             loop.quit();
                         });
    bridge.connectSessionAsync(uri);
    if (!done && bridge.connecting()) {
        QTimer::singleShot(timeout_ms, &loop, &QEventLoop::quit);
        loop.exec();
    }
    QObject::disconnect(result);
    if (done) {
        return error;
    }
    return bridge.connecting() ? QStringLiteral("Connect timed out")
                               : QString();
}
