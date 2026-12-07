#include "consent_words.h"

#include "ecuio/signals.h"

#include "bridgetext.h"
#include "refused_signals.h" /* cli/: the negative codes' names */

namespace consentwords {

QString phrase(uint8_t nrc)
{
    const QString name = bridgetext::nrcWords(cli::nrc_name(nrc));
    const QString code = QStringLiteral("0x") + bridgetext::hexByte(nrc);
    return name.isEmpty() ? code : QStringLiteral("%1 (%2)").arg(name, code);
}

QString outcome(const ecuio_channel_conversation_t& r)
{
    const QString who =
        QStringLiteral("ECU %1: ").arg(bridgetext::hexId(r.rx_id));
    const QString level =
        QStringLiteral(", level %1").arg(bridgetext::hexByte(r.level));
    const QString refused = r.nrc != 0 ? phrase(r.nrc) : QString();
    switch (r.unlock) {
    case ECUIO_UNLOCK_UNLOCKED:
        return who + QStringLiteral("unlocked") + level;
    case ECUIO_UNLOCK_FAILED: {
        QString line =
            who +
            (r.nrc != 0
                 ? QStringLiteral("the module refused the key: ") + refused
                 : QStringLiteral("the module didn't take the key")) +
            level;
        if (r.delay_left_ms > 0) {
            line += QStringLiteral(", wait %1 s")
                        .arg((r.delay_left_ms + 999) / 1000);
        }
        return line;
    }
    case ECUIO_UNLOCK_ENDED:
        return who +
               (r.nrc != 0
                    ? QStringLiteral("the module refused the seed: ") + refused
                    : QStringLiteral("the unlock ended before a key went")) +
               level;
    case ECUIO_UNLOCK_LOST:
        return who + QStringLiteral("locked again, the session was lost");
    default:
        return {};
    }
}

QString unlock(ecuio_status_t rc, const ecuio_unlock_answer_t& answer,
               const QString& why)
{
    const uint32_t waitMs = answer.wait_ms;
    switch (rc) {
    case ECUIO_OK:
        return QStringLiteral("Unlock asked");
    case ECUIO_ERR_TOO_SOON:
        return waitMs > 0
                   ? QStringLiteral("Unlock refused: the module's delay runs, "
                                    "%1 s left")
                         .arg((waitMs + 999) / 1000)
                   : QStringLiteral("Unlock not asked: the module's identity "
                                    "is still being read. Try again");
    case ECUIO_ERR_REPORT_CHANGED:
        return QStringLiteral("Unlock not asked: the module's state changed. "
                              "Look, then try again");
    case ECUIO_ERR_INVALID_ARGUMENT:
        // Core's refusal for a module with no name speaks the CLI's
        // vocabulary (a label); the app's label is the picked vehicle's
        if ((answer.flags & ECUIO_UNLOCK_REFUSED_NO_NAME) != 0) {
            return QStringLiteral(
                "Unlock refused: nothing names this car. Pick or add the "
                "vehicle in Settings, Vehicle, or let identification read "
                "its VIN, then connect again");
        }
        [[fallthrough]];
    default:
        return QStringLiteral("Unlock refused: %1").arg(why);
    }
}

} // namespace consentwords
