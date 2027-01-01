#ifndef ECUIO_MOCK_REAL_H
#define ECUIO_MOCK_REAL_H

#include "ecuio/signals.h"

#include <cstdint>

constexpr uint32_t ECUIO_MOCK_REAL_ARB_ID = 0x0C1u;
constexpr uint32_t ECUIO_MOCK_REAL_QUIET_AFTER = 120u;
constexpr uint16_t ECUIO_MOCK_REAL_DUTY_ID = 17001;
constexpr uint16_t ECUIO_MOCK_REAL_CHARGE_ID = 17002;

constexpr uint16_t ECUIO_MOCK_REAL_REFUSED_ID = 18001;
constexpr uint32_t ECUIO_MOCK_REAL_REFUSED_KEY = 0x62F43Au;

const ecuio_signal_set_t* ecuio_mock_real_signal_set(void);

struct ecuio_uri_query;

ecuio_status_t ecuio_mock_real_asked(const ecuio_uri_query& query,
                                     const char* profile, bool* real);

#endif
