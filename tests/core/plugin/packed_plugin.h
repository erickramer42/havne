
#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>
#include "../../test_paths.h"

namespace packed_plugin {
inline QByteArray readText(const QString& relative)
{
    QFile f(QString::fromStdString(ECUIO_PLUGINS_DIR + "/example-sim/") + relative);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

inline QByteArray example(const QByteArray& version = QByteArray())
{
    QByteArray m = readText(QStringLiteral("manifest.json")).trimmed();
    const QByteArray base = readText(QStringLiteral("data/base.json"));
    const QByteArray my2019 = readText(QStringLiteral("data/my2019.json"));
    const int fixtures = m.indexOf("\"fixtures\"");
    const int comma = m.lastIndexOf(',', fixtures);
    const int close = m.indexOf(']', fixtures);
    if (m.isEmpty() || base.isEmpty() || my2019.isEmpty() || fixtures < 0 ||
        comma < 0 || close < 0 || !m.endsWith('}')) {
        return {};
    }
    m.remove(comma, close + 1 - comma);
    if (!version.isEmpty()) {
        m.replace("\"version\": \"1.0.0\"", "\"version\": \"" + version + "\"");
    }
    m.chop(1);
    return m.trimmed() + ",\n  \"files\": {\"data/base.json\": " + base +
           ", \"data/my2019.json\": " + my2019 + "}\n}\n";
}
} // namespace packed_plugin
