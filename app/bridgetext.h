// File/layer: app/bridgetext.h | Qt6 Core, app layer, C++17
// Testing: BRIDGE: BridgeTest (test_bridge)

#pragma once

#include <QString>
#include <QDir>
#include <QLocale>
#include <QStandardPaths>
#include <QtGlobal>

#include "ecuio/core.h"
#include "refused_signals.h"

// What the bridge's source files say in more than one of them: a path for
// display, a failed call in words, the activity log's numbers. Internal:
// only the bridge's own .cpp files include it.
namespace bridgetext {

// A file or folder for display: relative to Documents when under it,
// so the account name stays out of the log and the page
inline QString documentsRelative(const QString& path)
{
    const QString docs =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!docs.isEmpty()) {
        const QString rel = QDir(docs).relativeFilePath(path);
        if (QDir::isRelativePath(rel) && !rel.startsWith(QLatin1String(".."))) {
            return QDir::toNativeSeparators(QStringLiteral("Documents/") + rel);
        }
    }
    return QDir::toNativeSeparators(path);
}

// A failed create or start, in words: the status, then core's detail
// (which URI key, which vendor call, the vendor's text) when it has one.
// Call it on the thread that made the call: the detail is thread-local.
inline QString failureText(ecuio_status_t rc)
{
    QString status = QString::fromUtf8(ecuio_status_string(rc));
    const char* detail = ecuio_last_error_detail();
    if (detail == nullptr || detail[0] == '\0') {
        return status;
    }
    return status + QStringLiteral(": ") + QString::fromUtf8(detail);
}

inline QString nrcWords(const char* name)
{
    QString out;
    for (const QChar c : QString::fromLatin1(name)) {
        if (c.isUpper()) {
            out += QLatin1Char(' ');
        }
        out += c.toLower();
    }
    return out;
}

inline QString nrcText(uint8_t nrc)
{
    return nrcWords(cli::nrc_name(nrc));
}

inline QString timeoutLine(bool refused)
{
    return refused ? QStringLiteral("Link: nothing left to read, the vehicle "
                                    "refused every request")
                   : QStringLiteral("Link: vehicle not responding");
}

// The activity log's numbers: an ID or count as 0x7E8, a byte as 0C.
inline QString hexId(uint32_t v)
{
    return QStringLiteral("0x") + QString::number(v, 16).toUpper();
}

inline QString hexByte(uint8_t b)
{
    return QStringLiteral("%1").arg(static_cast<uint>(b), 2, 16,
                                    QLatin1Char('0')).toUpper();
}

// "1 signal", "2 signals": the activity log's count of a file's signals
inline QString signalCountText(int count)
{
    return count == 1 ? QStringLiteral("1 signal")
                      : QStringLiteral("%1 signals").arg(count);
}

// Core's words for a refused call, else its status
inline QString detailOr(ecuio_status_t rc)
{
    const char* detail = ecuio_last_error_detail();
    return detail != nullptr && detail[0] != '\0'
               ? QString::fromUtf8(detail)
               : QString::fromUtf8(ecuio_status_string(rc));
}

// As the QML's valueText: Qt.locale() is QLocale()'s default
inline QString valueText(double value, int decimals, const QString& unit)
{
    const QString number = QLocale().toString(value, 'f', decimals);
    return unit.isEmpty() ? number : number + QLatin1Char(' ') + unit;
}

// A clear's vehicle speed in the unit system, converted by core
// (ADR-0022): "48 km/h", "30 mph"; "" if core can't convert it.
// QML's key for a clear's outcome, its NRC as "7F xx yy" where one came
inline QString clearOutcome(uint8_t clear, uint8_t nrc, uint8_t service,
                            QString* nrcText)
{
    const auto refusal = [&](uint8_t by, bool always) {
        if (always || nrc != 0) {
            *nrcText =
                QStringLiteral("7F %1 %2").arg(hexByte(by), hexByte(nrc));
        }
    };
    switch (clear) {
    case ECUIO_CLEAR_CLEARED:
        return QStringLiteral("cleared");
    case ECUIO_CLEAR_REFUSED:
        refusal(service, true);
        return QStringLiteral("refused");
    case ECUIO_CLEAR_UNANSWERED:
        return QStringLiteral("unanswered");
    case ECUIO_CLEAR_ENGINE_RUNNING:
        return QStringLiteral("engineRunning");
    case ECUIO_CLEAR_NO_ENGINE_SPEED:
        refusal(0x01, false);
        return QStringLiteral("noEngineSpeed");
    case ECUIO_CLEAR_REPORT_CHANGED:
        return QStringLiteral("reportChanged");
    case ECUIO_CLEAR_MOVING:
        return QStringLiteral("moving");
    case ECUIO_CLEAR_NO_VEHICLE_SPEED:
        refusal(0x01, false);
        return QStringLiteral("noVehicleSpeed");
    case ECUIO_CLEAR_NOT_EMISSIONS:
        return QStringLiteral("notEmissions");
    case ECUIO_CLEAR_NOT_OPENED:
        return QStringLiteral("notOpened");
    case ECUIO_CLEAR_NOT_READ:
        return QStringLiteral("notRead");
    default:
        return QStringLiteral("none");
    }
}

inline QString clearSpeedText(uint32_t kmh, uint32_t units)
{
    ecuio_display_value_t out{};
    if (ecuio_display_convert("km/h", 0, kmh, units, &out) !=
        ECUIO_DISPLAY_OK) {
        return {};
    }
    return QStringLiteral("%1 %2")
        .arg(qRound(out.value))
        .arg(QString::fromUtf8(out.unit));
}

} // namespace bridgetext
