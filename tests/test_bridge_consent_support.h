#pragma once

#ifdef _WIN32

#include "conversation_session_support.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>

#include "sessionbridge.h"
#include "bridge_support.h"

#include <algorithm>
#include <string>

// The bridge, its log, and the plugin imported into the case's store
struct ConsentCase {
    SettingsDirScope scope;
    FakeHooks hooks;
    QTemporaryDir folder;
    QString profile;
    QString print; // 64 hex digits
    QStringList log;
    bool identify = false; // the session asks the car's identification

    // package (made3() by default) into the store bridge reads; false on
    // a failure, said
    bool
    setUp(SessionBridge& bridge,
          const std::string& package = conversation_session::made3().json())
    {
        if (!scope.valid() || !folder.isValid() || !hooks.load()) {
            ADD_FAILURE() << "no scratch folder or fake page";
            return false;
        }
        watch(bridge);
        const QString path =
            folder.filePath(QStringLiteral("talker.havne-plugin.json"));
        QFile f(path);
        const std::string& text = package;
        if (!f.open(QIODevice::WriteOnly) ||
            f.write(text.data(), static_cast<qint64>(text.size())) !=
                static_cast<qint64>(text.size())) {
            ADD_FAILURE() << "the package didn't write";
            return false;
        }
        f.close();
        const QVariantMap entry =
            bridge.importPlugin(QUrl::fromLocalFile(path));
        const QStringList profiles =
            entry.value(QStringLiteral("profiles")).toStringList();
        if (!entry.value(QStringLiteral("ok")).toBool() || profiles.isEmpty()) {
            ADD_FAILURE() << entry.value(QStringLiteral("words"))
                                 .toString()
                                 .toStdString();
            return false;
        }
        profile = profiles.first();
        print = entry.value(QStringLiteral("fingerprint")).toString();
        EXPECT_TRUE(entry.value(QStringLiteral("conversation")).toBool());
        EXPECT_EQ(entry.value(QStringLiteral("publisher")).toString(),
                  QStringLiteral("Made-up Tools"));
        return true;
    }

    void watch(SessionBridge& bridge)
    {
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [this](const QString& line) { log << line; });
    }

    QString uri() const
    {
        return QStringLiteral("j2534://%1?profile=%2%3&diagnose=0&gap=150")
            .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH), profile,
                 identify ? QString() : QStringLiteral("&identify=0"));
    }

    bool logged(const QString& start) const
    {
        return std::any_of(log.begin(), log.end(), [&](const QString& l) {
            return l.startsWith(start);
        });
    }
};

inline bool waitsForConsent(SessionBridge& bridge)
{
    return spinUntil([&]() { return bridge.consent()->waiting(); }, 10000, 10);
}

inline bool connects(SessionBridge& bridge)
{
    return spinUntil(
        [&]() { return bridge.connected() && !bridge.connecting(); }, 10000,
        10);
}

inline bool answersConsent(SessionBridge& bridge, const QString& uri,
                           bool allow)
{
    bridge.connectSessionAsync(uri);
    if (!waitsForConsent(bridge)) {
        return false;
    }
    bridge.consent()->answer(allow);
    return connects(bridge);
}

// Whether channel 0's module is talked to within ms
inline bool talks(SessionBridge& bridge, int ms)
{
    return spinUntil(
        [&]() {
            const QVariantList c = bridge.consent()->conversations();
            return !c.isEmpty() &&
                   c.first()
                           .toMap()
                           .value(QStringLiteral("state"))
                           .toString() == QLatin1String("talking");
        },
        ms, 20);
}

inline QVariantList recordsOf(SessionBridge& bridge)
{
    bridge.consent()->refresh();
    EXPECT_TRUE(
        spinUntil([&]() { return !bridge.consent()->busy(); }, 5000, 10));
    return bridge.consent()->records();
}

#endif // _WIN32
