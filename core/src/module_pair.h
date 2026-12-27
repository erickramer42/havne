#ifndef ECUIO_MODULE_PAIR_H
#define ECUIO_MODULE_PAIR_H

#include "error_detail.h"
#include "isotp.h"
#include "session.h"

#include <cstdint>

inline ecuio_status_t ecuio_refuse_unpaired(const ecuio_session* s, uint32_t c)
{
    if (c < s->module_rx.size() && c < s->module_tx.size() &&
        isotp_physical_pair(s->module_rx[c], s->module_tx[c])) {
        return ECUIO_OK;
    }
    ecuio_detail_set("channel %u's request ID isn't one module's own (a "
                     "functional ID, or not its reply ID's pair): it is "
                     "never unlocked, written, reset or cleared",
                     static_cast<unsigned>(c));
    return ECUIO_ERR_INVALID_ARGUMENT;
}

#endif
