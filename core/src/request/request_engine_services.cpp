#include "request_engine.h"

uint8_t ecuio_engine_drop_reason(uint8_t nrc)
{
    switch (nrc) {
    case ECUIO_NRC_SUBFUNCTION_NOT_SUPPORTED:
    case ECUIO_NRC_REQUEST_OUT_OF_RANGE:
        return ECUIO_DROP_NOT_SUPPORTED;
    case ECUIO_NRC_SERVICE_NOT_SUPPORTED:
        return ECUIO_DROP_SERVICE;
    case ECUIO_NRC_SECURITY_ACCESS_DENIED:
    case ECUIO_NRC_NOT_IN_ACTIVE_SESSION:
        return ECUIO_DROP_ACCESS;
    default:
        return 0;
    }
}
