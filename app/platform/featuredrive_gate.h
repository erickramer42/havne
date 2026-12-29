
#pragma once

#include <QFileInfo>
#include <QString>
#include <QStringList>

namespace featuredrive {

constexpr int MinTokenLength = 16;

inline bool uriAllowed(const QString& uri)
{
    if (uri.startsWith(QLatin1String("mock://"))
        || uri.startsWith(QLatin1String("replay://"))) {
        return true;
    }
    if (!uri.startsWith(QLatin1String("j2534://"))) {
        return false;
    }
    const QString path = uri.mid(8).section(QLatin1Char('?'), 0, 0);
    const QFileInfo file(path);
    const QString base = file.completeBaseName().toLower();
    const QString suffix = file.suffix().toLower();
    return (base == QLatin1String("fake_j2534")
            || base == QLatin1String("libfake_j2534"))
           && (suffix == QLatin1String("dll") || suffix == QLatin1String("so")
               || suffix == QLatin1String("dylib"));
}

inline bool nameMatches(const QString& pattern, const QString& name)
{
    if (pattern.isEmpty() || name.isEmpty()) {
        return false;
    }
    for (const QString& alt : pattern.split(QLatin1Char('|'))) {
        const QStringList parts = alt.split(QLatin1Char('*'));
        if (parts.size() == 1) {
            if (alt == name) {
                return true;
            }
            continue;
        }
        if (!name.startsWith(parts.first()) || !name.endsWith(parts.last())
            || name.size() < parts.first().size() + parts.last().size()) {
            continue;
        }
        qsizetype at = parts.first().size();
        const qsizetype end = name.size() - parts.last().size();
        bool ok = true;
        for (qsizetype i = 1; i + 1 < parts.size() && ok; ++i) {
            const qsizetype found = name.indexOf(parts[i], at);
            ok = found >= 0 && found + parts[i].size() <= end;
            at = found + parts[i].size();
        }
        if (ok) {
            return true;
        }
    }
    return false;
}

inline bool channelOn(const QString& name, const QString& token)
{
    return !name.isEmpty() && token.size() >= MinTokenLength;
}

}
