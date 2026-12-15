#include "ecuio/j2534_ptypes.h"
#include "surrogate_host.h"
#include "surrogate_test.h"

#include <cstdlib>
#include <cstring>

namespace {

uint32_t g_reply_twice = 0;
uint32_t g_skew = 0;
bool g_split_read = false;

uint32_t knob(const char* name, bool* set)
{
    char value[16] = {};
    *set = host_env(name, value, sizeof(value));
    return *set ? static_cast<uint32_t>(strtoul(value, nullptr, 0)) : 0;
}

}

void sur_test_read_knobs(uint32_t* fingerprint)
{
    bool set = false;
    const uint32_t fp = knob("ECUIO_SUR_TEST_FINGERPRINT", &set);
    if (set) {
        *fingerprint = fp;
        stage("fingerprint %08x (ECUIO_SUR_TEST_FINGERPRINT)",
              static_cast<unsigned>(fp));
    }
    g_reply_twice = knob("ECUIO_SUR_TEST_REPLY_TWICE", &set);
    if (set) {
        if (g_reply_twice == ECUIO_SUR_OP_READ) g_reply_twice = 0;
        stage("the first reply to opcode %u goes twice "
              "(ECUIO_SUR_TEST_REPLY_TWICE)",
              static_cast<unsigned>(g_reply_twice));
    }
    g_skew = knob("ECUIO_SUR_TEST_SKEW", &set);
    if (set) {
        if (g_skew == ECUIO_SUR_OP_OPEN || g_skew == ECUIO_SUR_OP_SHUTDOWN) {
            g_skew = 0;
        }
        stage("the first reply to opcode %u is skewed past the wire's "
              "limits (ECUIO_SUR_TEST_SKEW)",
              static_cast<unsigned>(g_skew));
    }
}

size_t sur_test_first_read(size_t want)
{
    if (g_split_read) {
        return want;
    }
    g_split_read = true;
    bool set = false;
    const size_t n = knob("ECUIO_SUR_TEST_SPLIT_REQUEST", &set);
    if (!set || n == 0 || n >= want) {
        return want;
    }
    stage("the first request is read in two pieces, %lu bytes then the "
          "rest (ECUIO_SUR_TEST_SPLIT_REQUEST)",
          static_cast<unsigned long>(n));
    return n;
}

bool sur_test_skew(uint32_t opcode, ecuio_sur_response_t* resp)
{
    if (g_skew == 0 || opcode != g_skew) {
        return false;
    }
    g_skew = 0;
    if (opcode == ECUIO_SUR_OP_READ) {
        resp->num_frames = ECUIO_SUR_MAX_FRAMES_PER_READ + 1;
    } else if (opcode == ECUIO_SUR_OP_IOCTL) {
        resp->data_len = ECUIO_SUR_IOCTL_DATA_MAX + 1;
    } else {
        resp->num_frames = 1;
    }
    return true;
}

bool sur_test_reply_twice(uint32_t opcode)
{
    if (g_reply_twice == 0 || opcode != g_reply_twice) {
        return false;
    }
    g_reply_twice = 0;
    return true;
}

void sur_test_inject(const ecuio_sur_request_t& req, ecuio_sur_response_t* resp)
{
    typedef void (*fn_inject)(const unsigned char*, unsigned long,
                              unsigned long, unsigned long, unsigned long);
    const auto inject = reinterpret_cast<fn_inject>(host_symbol("InjectFrame"));
    if (inject == nullptr) {
        return;
    }
    const uint32_t len = req.u.inject.len > ECUIO_SUR_MSG_MAX
                             ? ECUIO_SUR_MSG_MAX
                             : req.u.inject.len;
    inject(req.u.inject.data, len, req.u.inject.timestamp,
           req.u.inject.rx_flags, 0);
    resp->status = ECUIO_PT_STATUS_NOERROR;
}
