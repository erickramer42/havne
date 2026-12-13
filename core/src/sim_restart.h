#ifndef ECUIO_SIM_RESTART_H
#define ECUIO_SIM_RESTART_H

#include <cstdint>

struct ecuio_sim_restart {
    bool on = false;
    bool never = false;
    bool keyoff = false;
    uint16_t routine = 0;
    int64_t up_us = 0;
    int64_t down_us = 6000000;
    int64_t short_us = 0;
    int64_t short_down_us = 600000;
    int64_t answered_us = -1;
    int64_t gone_us = -1;
    int64_t back_us = -1;
    bool short_way = false;
    bool returned = false;
    uint32_t restarts = 0;
    uint32_t short_restarts = 0;
    uint32_t wake_drops = 0;
    uint32_t wakes = 0;
};

inline bool ecuio_sim_restart_drops_wake(ecuio_sim_restart& r,
                                         const uint8_t* req, uint32_t len)
{
    if (r.answered_us < 0 || len != 2 || req[0] != 0x10 || req[1] != 0x01 ||
        r.wakes >= 32u) {
        return false;
    }
    return ((r.wake_drops >> r.wakes++) & 1u) != 0;
}

inline bool ecuio_sim_restart_gone(const ecuio_sim_restart& r, int64_t now_us)
{
    return r.gone_us >= 0 && now_us >= r.gone_us && now_us < r.back_us;
}

inline bool ecuio_sim_restart_back(ecuio_sim_restart& r, int64_t now_us)
{
    if (r.back_us < 0 || now_us < r.back_us || r.returned) {
        return false;
    }
    r.returned = true;
    ++(r.short_way ? r.short_restarts : r.restarts);
    return true;
}

inline bool ecuio_sim_restart_asks(const ecuio_sim_restart& r,
                                   const uint8_t* req, uint32_t len)
{
    const bool reset = len == 2 && req[0] == 0x11 && req[1] == 0x01;
    const bool routine = r.routine != 0 && len == 4 && req[0] == 0x31 &&
                         req[1] == 0x01 &&
                         ((uint32_t{req[2]} << 8) | req[3]) == r.routine;
    return r.on && (reset || routine);
}

inline void ecuio_sim_restart_begin(ecuio_sim_restart& r, int64_t now_us)
{
    r.answered_us = now_us;
    r.short_way = false;
    r.returned = false;
    r.gone_us = r.never ? -1 : now_us + r.up_us;
    r.back_us = r.never ? -1 : r.gone_us + r.down_us;
}

inline void ecuio_sim_restart_keyoff(ecuio_sim_restart& r, int64_t now_us,
                                     const uint8_t* req, uint32_t len)
{
    if (r.keyoff && r.gone_us < 0 && len == 2 && req[0] == 0x10 &&
        req[1] == 0x01) {
        ecuio_sim_restart_begin(r, now_us);
    }
}

inline void ecuio_sim_restart_left(ecuio_sim_restart& r, int64_t now_us)
{
    if (r.short_us == 0 || r.answered_us < 0 || r.short_way || r.returned ||
        now_us - r.answered_us >= r.short_us) {
        return;
    }
    r.short_way = true;
    r.gone_us = now_us + 1;
    r.back_us = now_us + r.short_down_us;
}

#endif /* ECUIO_SIM_RESTART_H */
