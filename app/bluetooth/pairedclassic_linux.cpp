#include "pairedclassic.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QMap>

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

static QVariant plain(const QVariant& v)
{
    return v.canConvert<QDBusVariant>() ? v.value<QDBusVariant>().variant() : v;
}

QVariantList pairedClassicDevices(bool* ok)
{
    QVariantList rows;
    *ok = false;
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.bluez"), QStringLiteral("/"),
        QStringLiteral("org.freedesktop.DBus.ObjectManager"),
        QStringLiteral("GetManagedObjects"));
    const QDBusReply<Objects> reply =
        QDBusConnection::systemBus().call(call, QDBus::Block, 3000);
    if (!reply.isValid()) {
        return rows;
    }
    *ok = true;
    const Objects objects = reply.value();
    for (const Interfaces& interfaces : objects) {
        const auto device =
            interfaces.constFind(QStringLiteral("org.bluez.Device1"));
        if (device == interfaces.cend()) {
            continue;
        }
        const QVariantMap& props = device.value();
        // trap: BlueZ gives Class to a BR/EDR device only; an LE-only one has none
        if (!plain(props.value(QStringLiteral("Paired"))).toBool() ||
            !props.contains(QStringLiteral("Class"))) {
            continue;
        }
        bool serial = false;
        for (const QString& uuid :
             plain(props.value(QStringLiteral("UUIDs"))).toStringList()) {
            serial = serial || isSerialProfileUuid(uuid);
        }
        rows.append(
            pairedRow(plain(props.value(QStringLiteral("Alias"))).toString(),
                      plain(props.value(QStringLiteral("Address"))).toString(),
                      plain(props.value(QStringLiteral("Class"))).toUInt(),
                      serial));
    }
    return rows;
}

QVariantMap bluetoothComPorts()
{
    return {};
}
