#ifndef ECUIO_RUN_HOLDS_H
#define ECUIO_RUN_HOLDS_H

#include "error_detail.h"
#include "operation/operation_session.h"
#include "session.h"

#include <atomic>
#include <cstdint>

// trap: a side talk in the slot between two run steps ends a flash link_lost
inline bool ecuio_run_holds(const ecuio_session* s)
{
    const ecuio_operation::session_run* o =
        s->operation_live.load(std::memory_order_acquire);
    const uint8_t stage =
        o == nullptr ? ecuio_operation::kStageIdle
                     : o->stage.load(std::memory_order_acquire);
    return stage == ecuio_operation::kStageArmed ||
           stage == ecuio_operation::kStageRunning;
}

inline ecuio_status_t ecuio_refuse_run_holds(const ecuio_session* s)
{
    if (ecuio_run_holds(s)) {
        ecuio_detail_set("a run is under way in this session");
        return ECUIO_ERR_IN_USE;
    }
    return ECUIO_OK;
}

#endif
