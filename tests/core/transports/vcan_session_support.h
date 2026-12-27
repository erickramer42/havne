
#ifndef ECUIO_TESTS_VCAN_SESSION_SUPPORT_H
#define ECUIO_TESTS_VCAN_SESSION_SUPPORT_H

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace vcan_bus {
inline bool put(int fd, uint32_t id, const std::vector<uint8_t>& data)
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

inline int32_t state_of(const SocketSession& s, uint32_t* episodes = nullptr)
{
    int32_t last = -1;
    uint32_t count = 0;
    EXPECT_EQ(ecuio_session_get_error_state(s.get(), &last, &count), ECUIO_OK);
    if (episodes != nullptr) {
        *episodes = count;
    }
    return last;
}

class Unproven
{
public:
    explicit Unproven(int64_t quiet_us)
    {
        ecuio_socketcan_set_vcan_unproven(quiet_us);
    }
    ~Unproven() { ecuio_socketcan_set_vcan_unproven(0); }
    Unproven(const Unproven&) = delete;
    Unproven& operator=(const Unproven&) = delete;
};

inline ecuio_signal_def_t did_def(uint16_t id, uint32_t rx, uint16_t did,
                                  const char* name,
                                  uint8_t kind = ECUIO_VALUE_UINT,
                                  uint8_t bits = 8, double scale = 1.0,
                                  double offset = 0.0)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_length = 3;
    d.mux_key = 0x620000u | did;
    d.kind = kind;
    d.byte_order =
        kind == ECUIO_VALUE_TEXT ? ECUIO_BYTE_ORDER_LE : ECUIO_BYTE_ORDER_BE;
    d.start_byte = 3;
    d.bit_length = kind == ECUIO_VALUE_TEXT ? 0 : bits;
    d.scale = scale;
    d.offset = offset;
    std::snprintf(d.name, sizeof d.name, "%s", name);
    return d;
}

struct DidProfile {
    std::string name;
    std::vector<ecuio_signal_def_t> defs;
    std::vector<ecuio_channel_decl_t> channels;
    ecuio_signal_set_t set{};

    DidProfile(const char* n, std::vector<ecuio_signal_def_t> d,
               std::vector<ecuio_channel_decl_t> c)
        : name(n), defs(std::move(d)), channels(std::move(c))
    {
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = static_cast<uint32_t>(defs.size());
        set.defs = defs.data();
        set.channel_count = static_cast<uint32_t>(channels.size());
        set.channels = channels.data();
        ecuio_validation_t why{};
        EXPECT_EQ(ecuio_profile_register(name.c_str(), &set, &why), ECUIO_OK)
            << why.code << " at " << why.index;
    }
    ~DidProfile()
    {
        EXPECT_EQ(ecuio_profile_unregister(name.c_str()), ECUIO_OK);
    }
    DidProfile(const DidProfile&) = delete;
    DidProfile& operator=(const DidProfile&) = delete;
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
    bool has(uint16_t id) { return has_all({id}); }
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
