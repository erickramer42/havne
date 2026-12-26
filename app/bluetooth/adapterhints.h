#pragma once

#include <QString>
#include <QStringList>

inline bool likelyAdapterName(const QString& name)
{
    static const QStringList words = {
        QStringLiteral("obd"),      QStringLiteral("elm"),
        QStringLiteral("v-link"),   QStringLiteral("vlink"),
        QStringLiteral("vgate"),    QStringLiteral("icar"),
        QStringLiteral("viecar"),   QStringLiteral("veepeak"),
        QStringLiteral("carista"),  QStringLiteral("bluedriver"),
        QStringLiteral("konnwei"),  QStringLiteral("scantool"),
        QStringLiteral("foseal"),   QStringLiteral("kiwi"),
        QStringLiteral("mx+"),      QStringLiteral("can-"),
        QStringLiteral("vehicle")};
    for (const QString& word : words) {
        if (name.contains(word, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

inline bool isSerialProfileUuid(const QString& uuid)
{
    return uuid.startsWith(QStringLiteral("00001101-"), Qt::CaseInsensitive);
}
