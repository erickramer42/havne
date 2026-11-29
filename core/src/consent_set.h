#ifndef ECUIO_CONSENT_SET_H
#define ECUIO_CONSENT_SET_H

#include "ecuio/plugin.h"

#include <cstdint>

namespace ecuio_consent {

/* 0 for a class core has no lines for */
inline uint32_t set_of_class(uint32_t op_class)
{
    switch (op_class) {
    case ECUIO_OPERATION_CLASS_READ:
        return ECUIO_CONSENT_SET_READ;
    case ECUIO_OPERATION_CLASS_WRITE:
        return ECUIO_CONSENT_SET_WRITE;
    default:
        return 0;
    }
}

} // namespace ecuio_consent

#endif /* ECUIO_CONSENT_SET_H */
