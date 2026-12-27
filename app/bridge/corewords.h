#pragma once

#include <QString>

#include "ecuio/core.h"

inline QString detailOr(const QString& fallback)
{
    const char* detail = ecuio_last_error_detail();
    return detail != nullptr && detail[0] != '\0' ? QString::fromUtf8(detail)
                                                  : fallback;
}

inline QString detailOr(ecuio_status_t rc)
{
    return detailOr(QString::fromUtf8(ecuio_status_string(rc)));
}

inline QString failureText(ecuio_status_t rc)
{
    const QString status = QString::fromUtf8(ecuio_status_string(rc));
    const QString detail = detailOr(QString());
    return detail.isEmpty() ? status : status + QStringLiteral(": ") + detail;
}
