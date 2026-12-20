#include "consent_words.h"

#include "ecuio/plugin.h"

namespace consentwords {

QString line(const ecuio_channel_conversation_t& r, uint32_t kind)
{
    char buf[256];
    size_t n = 0;
    return ecuio_unlock_line(&r, kind, buf, sizeof buf, &n) == ECUIO_OK
               ? QString::fromUtf8(buf, static_cast<qsizetype>(n))
               : QString();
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
