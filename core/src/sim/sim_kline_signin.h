#ifndef ECUIO_SIM_KLINE_SIGNIN_H
#define ECUIO_SIM_KLINE_SIGNIN_H

#include "sim_kline_read.h"
#include "sim_kline_state.h"

#include <cstdint>
#include <cstring>

// trap: a throwaway key made up for the simulator, published, no family's
constexpr uint64_t ECUIO_SIM_KLINE_THROWAWAY_MODULUS = 0x3FFEAAAE9D344459ull;
constexpr uint64_t ECUIO_SIM_KLINE_THROWAWAY_PUBLIC = 65537;
constexpr uint64_t ECUIO_SIM_KLINE_THROWAWAY_PRIVATE = 0x0211183E3903DCC1ull;

namespace ecuio_sim_kline_signin_detail {

constexpr uint64_t digest(const uint8_t* bytes, uint32_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint32_t i = 0; i < n; ++i) {
        h = (h ^ bytes[i]) * 0x100000001B3ull;
    }
    return h;
}

static_assert(ECUIO_SIM_KLINE_THROWAWAY_MODULUS < (uint64_t{1} << 62),
              "times() doubles under the modulus with no wider type");

constexpr uint64_t times(uint64_t a, uint64_t b, uint64_t m)
{
    uint64_t r = 0;
    while (b != 0) {
        if ((b & 1) != 0) {
            r = (r + a) % m;
        }
        a = (a + a) % m;
        b >>= 1;
    }
    return r;
}

constexpr uint64_t power(uint64_t base, uint64_t e, uint64_t m)
{
    uint64_t r = 1 % m;
    base %= m;
    while (e != 0) {
        if ((e & 1) != 0) {
            r = times(r, base, m);
        }
        base = times(base, base, m);
        e >>= 1;
    }
    return r;
}

constexpr uint64_t sign(uint64_t d)
{
    return power(d % ECUIO_SIM_KLINE_THROWAWAY_MODULUS,
                 ECUIO_SIM_KLINE_THROWAWAY_PRIVATE,
                 ECUIO_SIM_KLINE_THROWAWAY_MODULUS);
}

}

inline void ecuio_sim_kline_throwaway_key(const uint8_t* seed, uint32_t n,
                                          uint8_t* out)
{
    namespace detail = ecuio_sim_kline_signin_detail;
    uint64_t s = detail::sign(detail::digest(seed, n));
    for (uint32_t i = ECUIO_SIM_KLINE_SIGNIN_OUT_BYTES; i-- > 0;) {
        out[i] = static_cast<uint8_t>(s);
        s >>= 8;
    }
}

namespace ecuio_sim_kline_detail {

inline void signin_between(ecuio_sim_kline& k, uint8_t sid)
{
    if (sid != 0x31 && sid != 0x3E) {
        k.challenged = false;
    }
}

inline void next_random(ecuio_sim_kline& k)
{
    for (uint8_t& b : k.random) {
        k.random_state ^= k.random_state << 13;
        k.random_state ^= k.random_state >> 7;
        k.random_state ^= k.random_state << 17;
        b = static_cast<uint8_t>(k.random_state >> 32);
    }
}

inline bool signed_right(const ecuio_sim_kline& k, const uint8_t* out)
{
    namespace sd = ecuio_sim_kline_signin_detail;
    const ecuio_sim_kline_signin_config& c = k.config.signin;
    uint8_t seed[ECUIO_SIM_KLINE_NONCE_BYTES + ECUIO_SIM_KLINE_REPLY_MAX + 2 +
                 ECUIO_SIM_KLINE_RANDOM_BYTES];
    std::memcpy(seed, k.nonce, ECUIO_SIM_KLINE_NONCE_BYTES);
    uint32_t n = ECUIO_SIM_KLINE_NONCE_BYTES;
    const uint8_t ask[2] = {0x1A, c.identity};
    n += identify(k, ask, 2, seed + n);
    seed[n++] = 0x71;
    seed[n++] = c.request;
    std::memcpy(seed + n, k.random, ECUIO_SIM_KLINE_RANDOM_BYTES);
    n += ECUIO_SIM_KLINE_RANDOM_BYTES;
    uint64_t s = 0;
    for (uint32_t i = 0; i < ECUIO_SIM_KLINE_SIGNIN_OUT_BYTES; ++i) {
        s = (s << 8) | out[i];
    }
    const uint64_t m = ECUIO_SIM_KLINE_THROWAWAY_MODULUS;
    return s < m && sd::power(s, ECUIO_SIM_KLINE_THROWAWAY_PUBLIC, m) ==
                        sd::digest(seed, n) % m;
}

inline uint32_t signin_wrong(ecuio_sim_kline& k, int64_t now_us, uint8_t* out)
{
    if (++k.signin_wrong < ECUIO_SIM_SECURITY_WRONG_MAX) {
        return refuse(0x31, ECUIO_SIM_NRC_INVALID_KEY, out);
    }
    k.signin_wrong = ECUIO_SIM_SECURITY_WRONG_MAX - 1;
    k.signin_delayed = true;
    const int64_t delay = k.config.signin.delay_us;
    k.signin_until_us = now_us > INT64_MAX - delay ? INT64_MAX : now_us + delay;
    return refuse(0x31, ECUIO_SIM_NRC_ATTEMPTS, out);
}

inline uint32_t signin(ecuio_sim_kline& k, int64_t now_us, const uint8_t* req,
                       uint32_t len, uint8_t* out)
{
    const ecuio_sim_kline_signin_config& c = k.config.signin;
    if (!c.on) {
        return refuse(0x31, ECUIO_SIM_NRC_NOT_SUPPORTED, out);
    }
    const bool open = k.challenged && now_us - k.challenged_us <= c.window_us;
    k.challenged = false;
    if (len < 2) {
        return refuse(0x31, ECUIO_SIM_NRC_LENGTH, out);
    }
    const bool asking = req[1] == c.request;
    if (!asking && req[1] != c.answer) {
        return refuse(0x31, ECUIO_SIM_NRC_RANGE, out);
    }
    if (in_session(k)) {
        return refuse(0x31, ECUIO_SIM_KLINE_NRC_MODE, out);
    }
    if (engine_running(k)) {
        return refuse(0x31, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    if (k.signin_delayed && now_us < k.signin_until_us) {
        return refuse(0x31, ECUIO_SIM_NRC_DELAY, out);
    }
    k.signin_delayed = false;
    if (asking) {
        if (len != 2u + c.prefix_len + ECUIO_SIM_KLINE_NONCE_BYTES) {
            return refuse(0x31, ECUIO_SIM_NRC_LENGTH, out);
        }
        if (std::memcmp(req + 2, c.prefix, c.prefix_len) != 0) {
            return refuse(0x31, ECUIO_SIM_NRC_RANGE, out);
        }
        if (k.signed_in) {
            return refuse(0x31, ECUIO_SIM_NRC_SEQUENCE, out);
        }
        std::memcpy(k.nonce, req + 2 + c.prefix_len,
                    ECUIO_SIM_KLINE_NONCE_BYTES);
        next_random(k);
        k.challenged = true;
        k.challenged_us = now_us;
        out[0] = 0x71;
        out[1] = c.request;
        std::memcpy(out + 2, k.random, ECUIO_SIM_KLINE_RANDOM_BYTES);
        return 2 + ECUIO_SIM_KLINE_RANDOM_BYTES;
    }
    if (!open) {
        return refuse(0x31, ECUIO_SIM_NRC_SEQUENCE, out);
    }
    if (len != 2 + ECUIO_SIM_KLINE_SIGNIN_OUT_BYTES) {
        return refuse(0x31, ECUIO_SIM_NRC_LENGTH, out);
    }
    if (!signed_right(k, req + 2)) {
        return signin_wrong(k, now_us, out);
    }
    k.signin_wrong = 0;
    k.signed_in = true;
    ++k.signins;
    out[0] = 0x71;
    out[1] = c.answer;
    return 2;
}

}

#endif
