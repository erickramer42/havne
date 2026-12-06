#pragma once

#include "ecuio/core.h"

#include <QString>

#include <cstdint>

namespace consentwords {

QString phrase(uint8_t nrc);
QString outcome(const ecuio_channel_conversation_t& r);
QString unlock(ecuio_status_t rc, const ecuio_unlock_answer_t& answer,
               const QString& why);

} // namespace consentwords
