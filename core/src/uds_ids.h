#ifndef ECUIO_UDS_IDS_H
#define ECUIO_UDS_IDS_H

#include <cstddef>
#include <cstdint>

constexpr uint8_t ECUIO_NEGATIVE_RESPONSE = 0x7F;
constexpr uint8_t ECUIO_NRC_SERVICE_NOT_SUPPORTED = 0x11;
constexpr uint8_t ECUIO_NRC_SUBFUNCTION_NOT_SUPPORTED = 0x12;
constexpr uint8_t ECUIO_NRC_REQUEST_OUT_OF_RANGE = 0x31;
constexpr uint8_t ECUIO_NRC_BUSY_REPEAT_REQUEST = 0x21;
constexpr uint8_t ECUIO_NRC_SECURITY_ACCESS_DENIED = 0x33;
constexpr uint8_t ECUIO_NRC_RESPONSE_PENDING = 0x78;
constexpr uint8_t ECUIO_NRC_SUBFUNCTION_NOT_IN_ACTIVE_SESSION = 0x7E;
constexpr uint8_t ECUIO_NRC_NOT_IN_ACTIVE_SESSION = 0x7F;

inline bool uds_negative_for(uint8_t sid, const uint8_t* d, size_t n)
{
    return n == 3 && d[0] == ECUIO_NEGATIVE_RESPONSE && d[1] == sid;
}

inline bool uds_pending_for(uint8_t sid, const uint8_t* d, size_t n)
{
    return uds_negative_for(sid, d, n) && d[2] == ECUIO_NRC_RESPONSE_PENDING;
}

#endif
