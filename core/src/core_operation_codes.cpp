#include "ecuio/operation.h"
#include "operation/operation_session.h"
#include "session.h"

#include <mutex>

extern "C" ecuio_status_t
ecuio_session_get_operation_code(const ecuio_session_t* session, uint32_t index,
                                 ecuio_operation_code_t* out)
{
    if (session == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out->struct_size < sizeof *out) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const ecuio_operation::session_run* o =
        session->operation_live.load(std::memory_order_acquire);
    if (o == nullptr) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const std::lock_guard<std::mutex> lock(session->support_mutex);
    if (index >= o->view.codes) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    *out = o->codes_view[index];
    out->struct_size = sizeof *out;
    return ECUIO_OK;
}
