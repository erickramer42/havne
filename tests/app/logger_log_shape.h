
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <cmath>
#include <cstdint>
#include <random>

namespace loggerlog {

struct Spec {
    const char* name;
    const char* unit;
    int decimals;
    double base;
    double amp;
};

inline const Spec* specs(int* count)
{
    static const Spec all[] = {
        {"Engine speed", "rpm", 0, 800, 3000},
        {"Vehicle speed", "km/h", 1, 0, 120},
        {"Throttle position", "%", 1, 0, 100},
        {"Boost", "bar", 2, 0, 1.5},
        {"Coolant temp", "C", 1, 40, 50},
        {"Oil temp", "C", 1, 40, 70},
        {"Intake air temp", "C", 1, 15, 20},
        {"Fuel rail pressure", "kPa", 0, 250, 300},
        {"Manifold pressure", "kPa", 1, 30, 200},
        {"Air flow", "g/s", 2, 2, 150},
        {"Lambda", "", 3, 0.8, 0.4},
        {"Ignition advance", "deg", 1, 0, 40},
        {"Battery", "V", 2, 12, 2.5},
        {"Fuel level", "%", 1, 20, 60},
        {"Torque", "Nm", 0, 0, 400},
        {"Load", "%", 1, 10, 90},
        {"Gear", "", 0, 1, 5},
        {"Knock count", "", 0, 0, 3},
        {"Injector pulse", "ms", 2, 1, 12},
        {"Wastegate duty", "%", 1, 0, 100},
        {"Oil pressure", "kPa", 0, 100, 400},
        {"Exhaust temp", "C", 0, 200, 600},
        {"Ambient pressure", "kPa", 1, 98, 4},
        {"Steering angle", "deg", 1, -90, 180},
        {"Brake pressure", "bar", 1, 0, 60},
        {"Yaw rate", "deg/s", 1, -20, 40},
        {"Lateral accel", "g", 2, -0.8, 1.6},
        {"Wheel speed FL", "km/h", 1, 0, 120},
        {"Wheel speed FR", "km/h", 1, 0, 121},
        {"Wheel speed RL", "km/h", 1, 0, 119},
        {"Wheel speed RR", "km/h", 1, 0, 120},
        {"Cam angle", "deg", 1, -20, 40},
        {"Fuel trim", "%", 1, -10, 20},
        {"Mode", "OL/CL", -1, 0, 0},
        {"Drive mode", "", -1, 0, 0},
        {"Fault state", "", -1, 0, 0},
    };
    *count = static_cast<int>(sizeof(all) / sizeof(all[0]));
    return all;
}

constexpr int kRows = 3000;
constexpr int kKnockColumn = 17;

struct Log {
    QByteArray csv;
    QStringList headers;
    QStringList names;
    QStringList units;
    QList<bool> text;
    QList<qint64> ms;
    QList<QStringList> cells;
    qint64 values = 0;
};

inline QString header(const Spec& s)
{
    const QString unit = QString::fromLatin1(s.unit);
    return QString::fromLatin1(s.name) +
           (unit.isEmpty() ? QString() : QStringLiteral(" (") + unit + QLatin1Char(')'));
}

inline Log make()
{
    int n = 0;
    const Spec* all = specs(&n);
    Log log;
    std::mt19937 rng(20270101u);
    QByteArray out;
    out += "Logger export 2.3\r\nBench session at 10 Hz\r\n";
    out += "Time (ms)";
    for (int i = 0; i < n; ++i) {
        log.headers << header(all[i]);
        log.names << QString::fromLatin1(all[i].name);
        log.units << QString::fromLatin1(all[i].unit);
        log.text << (all[i].decimals < 0);
        out += ',' + header(all[i]).toLatin1();
    }
    out += ",\r\n";
    static const char* const modes[] = {"Normal", "Sport", "Eco"};
    qint64 t = 0;
    for (int r = 0; r < kRows; ++r) {
        t += r == 0 ? 0 : 100 + static_cast<qint64>(rng() % 25) - 12 + (r % 97 == 0 ? 100 : 0);
        log.ms << t;
        QStringList row;
        out += QByteArray::number(t);
        for (int i = 0; i < n; ++i) {
            const Spec& s = all[i];
            QString cell;
            const double noise = static_cast<double>(rng() % 1000) / 1000.0 - 0.5;
            const bool blank = r > 5 && rng() % 67 == 0;
            if (i == kKnockColumn) {
                if (r % 30 == 5) {
                    cell = QString::number(static_cast<int>(rng() % 4));
                }
            } else if (s.decimals < 0) {
                if (!blank) {
                    cell = i == 33 ? QString::fromLatin1(std::sin(t / 9000.0) >= 0 ? "OL" : "CL")
                         : i == 34 ? QString::fromLatin1(modes[(r / 400) % 3])
                                   : QString::fromLatin1(r % 211 == 0 ? "WARN" : "OK");
                }
            } else if (!blank) {
                const double wave = 0.5 + 0.5 * std::sin(t / 1000.0 / (5 + (i * 7) % 35) + i * 0.7);
                cell = QString::number(s.base + s.amp * wave + noise * s.amp * 0.02, 'f', s.decimals);
            }
            if (!cell.isEmpty()) {
                ++log.values;
            }
            row << cell;
            out += ',' + cell.toLatin1();
        }
        out += ",\r\n";
        log.cells << row;
    }
    log.csv = out;
    return log;
}

}
