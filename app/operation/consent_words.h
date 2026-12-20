#pragma once

#include "ecuio/core.h"

#include <QString>

#include <cstdint>

namespace consentwords {

QString line(const ecuio_channel_conversation_t& r, uint32_t kind);
QString unlock(ecuio_status_t rc, const ecuio_unlock_answer_t& answer,
               const QString& why);

} // namespace consentwords
