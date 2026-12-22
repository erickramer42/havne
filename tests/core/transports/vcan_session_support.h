
#ifndef ECUIO_TESTS_VCAN_SESSION_SUPPORT_H
#define ECUIO_TESTS_VCAN_SESSION_SUPPORT_H

#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <initializer_list>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace vcan_bus {
inline bool put(int fd, uint32_t id, std::initializer_list<uint8_t> data)
{
    can_frame f{};
    f.can_id = id;
    f.len = 8;
    std::memset(f.data, kPad, sizeof f.data);
    std::copy_n(data.begin(), std::min<size_t>(data.size(), sizeof f.data),
                f.data);
    return ::write(fd, &f, sizeof f) == static_cast<ssize_t>(sizeof f);
}

class SocketSession
{
public:
    explicit SocketSession(const std::string& query)
    {
        const std::string uri =
            std::string("socketcan://") + interface_name() + query;
        status_ = ecuio_session_create(uri.c_str(), &s_);
        detail_ = ecuio_last_error_detail();
    }
    ~SocketSession()
    {
        if (s_ != nullptr) {
            ecuio_session_close(s_);
            ecuio_session_destroy(s_);
        }
    }
    SocketSession(const SocketSession&) = delete;
    SocketSession& operator=(const SocketSession&) = delete;
    ecuio_status_t status() const { return status_; }
    const std::string& detail() const { return detail_; }
    ecuio_session_t* get() const { return s_; }

protected:
    ecuio_session_t* s_ = nullptr;
    ecuio_status_t status_ = ECUIO_ERR_NO_TRANSPORT;
    std::string detail_;
};

struct Values {
    std::mutex mutex;
    std::map<uint16_t, double> number;
    std::map<uint16_t, std::string> text;
    static void on_values(const ecuio_value_batch_t* b, void* user)
    {
        auto* self = static_cast<Values*>(user);
        std::lock_guard<std::mutex> lock(self->mutex);
        for (uint32_t i = 0; i < b->count; ++i) {
            const ecuio_value_t& v = b->values[i];
            if (v.text != nullptr) {
                self->text[v.signal_id] = std::string(v.text, v.text_len);
            } else {
                self->number[v.signal_id] = v.value;
            }
        }
    }
    void listen(ecuio_session_t* s)
    {
        ASSERT_EQ(ecuio_register_values_callback(s, &Values::on_values, this),
                  ECUIO_OK);
    }
    bool has(uint16_t id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return number.count(id) != 0 || text.count(id) != 0;
    }
    bool has_all(const std::vector<uint16_t>& ids)
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (uint16_t id : ids) {
            if (number.count(id) == 0 && text.count(id) == 0) {
                return false;
            }
        }
        return true;
    }
    double number_of(uint16_t id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return number.count(id) != 0 ? number[id] : -1.0;
    }
    std::string text_of(uint16_t id)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return text.count(id) != 0 ? text[id] : std::string();
    }
};
}

#endif
