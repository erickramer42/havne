//

#include "ecuio/conditions.h"

#include "condition_eval.h"
#include "error_detail.h"
#include "recording/recording_reader.h"

#include <memory>
#include <new>

namespace {

struct run {
    ecuio_recording_reader::frame_scan scan;
    std::unique_ptr<ecuio_condition_eval> eval;
    ecuio_recording_evaluate_callback_t callback;
    void* user_data;
    ecuio_recording_evaluation_t* summary;
    bool no_memory = false;

    explicit run(const ecuio_signal_set_t* set)
        : scan(set), callback(nullptr), user_data(nullptr), summary(nullptr)
    {
    }
};

int on_row(void* user_data, const ecuio_frame_t* frame, uint64_t host_us)
{
    run& r = *static_cast<run*>(user_data);
    try {
        r.scan.row() = *frame;
        const ecuio_frame_t* msg = r.scan.take(host_us);
        if (msg == nullptr) {
            return 0;
        }
        const uint32_t count = r.scan.decoder.decode(msg);
        const uint32_t events = r.eval->judge(
            msg->timestamp_us, r.scan.decoder.values.data(), count);
        for (uint32_t i = 0; i < events; ++i) {
            const ecuio_condition_event_t& e = r.eval->events[i];
            ++r.summary->events;
            if ((e.flags & ECUIO_CONDITION_FIRED) != 0) {
                ++r.summary->fired;
            }
            if (r.callback != nullptr && r.callback(r.user_data, &e) != 0) {
                return 1;
            }
        }
    } catch (const std::bad_alloc&) {
        r.no_memory = true;
        return 1;
    }
    return 0;
}

}

extern "C" ecuio_status_t
ecuio_recording_evaluate(const char* folder_utf8,
                         const ecuio_condition_set_t* set,
                         const ecuio_signal_set_t* signal_set,
                         const ecuio_signal_file_t* file,
                         ecuio_recording_evaluate_callback_t callback,
                         void* user_data, ecuio_recording_evaluation_t* summary)
{
    ecuio_recording_evaluation_t s{};
    if (summary != nullptr) {
        *summary = s;
    }
    if (folder_utf8 == nullptr || set == nullptr || signal_set == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    ecuio_detail_clear();
    if (file != nullptr && ecuio_signal_file_set(file) != signal_set) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    const int valid = ecuio_validate_signal_set(signal_set, nullptr);
    if (valid == ECUIO_VALIDATE_ERR_OUT_OF_MEMORY) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    if (valid != ECUIO_VALIDATE_OK) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_status_t status = ECUIO_ERR_OUT_OF_MEMORY;
    try {
        run r(signal_set);
        r.eval = ecuio_condition_eval::make(set, signal_set, file, 0, false);
        r.callback = callback;
        r.user_data = user_data;
        r.summary = &s;
        ecuio_frames_read_t read{};
        status = ecuio_recording_read_frames(folder_utf8, 0, 0, on_row, &r,
                                             &read);
        s.rows = read.rows;
        s.torn_rows = read.torn_rows;
        if (r.no_memory) {
            status = ECUIO_ERR_OUT_OF_MEMORY;
        }
    } catch (const std::bad_alloc&) {
        status = ECUIO_ERR_OUT_OF_MEMORY;
    } catch (...) {
        status = ECUIO_ERR_LOAD_FAILED;
    }
    if (summary != nullptr) {
        *summary = s;
    }
    return status;
}
