#ifndef HAVNE_CLI_DEF_BY_ID_H
#define HAVNE_CLI_DEF_BY_ID_H

#include "ecuio/signals.h"

#include <cstdint>

namespace cli {

inline const ecuio_signal_def_t* def_by_id(const ecuio_signal_set_t* set,
                                           uint32_t id)
{
    if (set == nullptr || set->defs == nullptr) {
        return nullptr;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        if (set->defs[i].id == id) {
            return &set->defs[i];
        }
    }
    return nullptr;
}

}

#endif
