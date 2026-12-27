#pragma once

#include "adapterhints.h"

#include <QString>
#include <QVariantList>
#include <QVariantMap>

QVariantList pairedClassicDevices(bool* ok);

QVariantMap bluetoothComPorts();

inline QVariantMap pairedRow(const QString& name, const QString& address,
                             quint32 deviceClass, bool serial = false)
{
    const quint32 major = (deviceClass >> 8) & 0x1f;
    return QVariantMap{
        {QStringLiteral("name"), name.isEmpty() ? address : name},
        {QStringLiteral("address"), address},
        {QStringLiteral("other"), major == 4 || major == 7 || major == 9},
        {QStringLiteral("likely"), serial || likelyAdapterName(name)},
        {QStringLiteral("kind"), QStringLiteral("bt")}};
}
