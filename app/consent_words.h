#pragma once

#include "ecuio/core.h"

#include <QString>

#include <cstdint>

namespace consentwords {

QString phrase(uint8_t nrc);
QString outcome(const ecuio_channel_conversation_t& r);
QString unlock(ecuio_status_t rc, uint32_t waitMs, const QString& why,
               bool vehicleNamed);

} // namespace consentwords
