
#pragma once

#include <QDir>
#include <QString>

namespace screengrab {

enum class Screen { None, Consent, Dashboard, Diagnostics, Connect };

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
    return Screen::None;
}

inline const char* pageObjectName(Screen screen)
{
    switch (screen) {
    case Screen::Dashboard:
        return "dashboardPage";
    case Screen::Diagnostics:
        return "diagnosticsPage";
    case Screen::Connect:
        return "settingsPage";
    default:
        return "";
    }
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
