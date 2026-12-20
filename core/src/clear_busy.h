#ifndef ECUIO_CLEAR_BUSY_H
#define ECUIO_CLEAR_BUSY_H

#include "error_detail.h"
#include "operation/operation_session.h"
#include "session.h"

/* clear_mutex held, after the report's checks: a stale report says so first */
inline ecuio_status_t ecuio_clear_pending(const ecuio_session* s)
{
    if (s->clear_requests != s->clear_ended) {
        ecuio_detail_set("a clear of trouble codes is under way in this "
                         "session");
        return ECUIO_ERR_IN_USE;
    }
    return ECUIO_OK;
}

/* clear_mutex held: a clear and a run's start shut each other out under it */
inline ecuio_status_t ecuio_clear_run_busy(const ecuio_session* s)
{
    const ecuio_operation::session_run* o =
        s->operation_live.load(std::memory_order_acquire);
    const uint8_t stage =
        o == nullptr ? ecuio_operation::kStageIdle : o->stage.load();
    if (s->operation_starting || stage == ecuio_operation::kStageArmed ||
        stage == ecuio_operation::kStageRunning) {
        ecuio_detail_set("a run is under way in this session");
        return ECUIO_ERR_IN_USE;
    }
    return ECUIO_OK;
}

/* A run's start holds the clears off from its checks to its arm */
struct ecuio_clear_hold {
    ecuio_session* s;
    bool taken = false;

    explicit ecuio_clear_hold(ecuio_session* session) : s(session)
    {
        const std::lock_guard<std::mutex> lock(s->clear_mutex);
        taken = s->clear_requests == s->clear_ended;
        s->operation_starting = taken;
    }
    ~ecuio_clear_hold()
    {
        if (taken) {
            const std::lock_guard<std::mutex> lock(s->clear_mutex);
            s->operation_starting = false;
        }
    }
    ecuio_clear_hold(const ecuio_clear_hold&) = delete;
    ecuio_clear_hold& operator=(const ecuio_clear_hold&) = delete;
};

#endif /* ECUIO_CLEAR_BUSY_H */
