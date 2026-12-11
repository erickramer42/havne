#pragma once

#include <QLatin1String>
#include <QString>

inline QString counted(quint64 n, const char* one, const char* many)
{
    return QStringLiteral("%1 %2").arg(n).arg(
        QLatin1String(n == 1 ? one : many));
}
