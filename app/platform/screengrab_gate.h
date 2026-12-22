
#pragma once

#include <QDir>
#include <QSize>
#include <QString>

namespace screengrab {

enum class Screen { None, Consent, Dashboard, Diagnostics, Connect, Live, Drive };

struct Request {
    Screen screen = Screen::None;
    QString file;
    bool unknown = false;
};

inline Screen screenNamed(const QString& name)
{
    if (name == QLatin1String("consent"))
        return Screen::Consent;
    if (name == QLatin1String("dashboard"))
        return Screen::Dashboard;
    if (name == QLatin1String("diagnostics"))
        return Screen::Diagnostics;
    if (name == QLatin1String("connect"))
        return Screen::Connect;
    if (name == QLatin1String("live"))
        return Screen::Live;
    if (name == QLatin1String("drive"))
        return Screen::Drive;
    return Screen::None;
}

inline const char* pageObjectName(Screen screen)
{
    switch (screen) {
    case Screen::Dashboard:
    case Screen::Drive:
        return "dashboardPage";
    case Screen::Live:
        return "livePage";
    case Screen::Diagnostics:
        return "diagnosticsPage";
    case Screen::Connect:
        return "settingsPage";
    default:
        return "";
    }
}

inline QSize sizeFrom(const QString& text)
{
    const auto parts = text.split(QLatin1Char('x'));
    bool okW = false;
    bool okH = false;
    const int w = parts.size() == 2 ? parts[0].toInt(&okW) : 0;
    const int h = parts.size() == 2 ? parts[1].toInt(&okH) : 0;
    return okW && okH && w > 0 && h > 0 ? QSize(w, h) : QSize();
}

inline Request requestFrom(const QString& dir, const QString& name)
{
    Request r;
    if (dir.isEmpty() || name.isEmpty()) {
        return r;
    }
    r.screen = screenNamed(name);
    r.unknown = r.screen == Screen::None;
    if (!r.unknown) {
        r.file = QDir(dir).filePath(name + QLatin1String(".png"));
    }
    return r;
}

}
