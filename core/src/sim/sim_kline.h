#ifndef ECUIO_SIM_KLINE_H
#define ECUIO_SIM_KLINE_H

#include "sim_kline_codes.h"
#include "sim_kline_flash.h"
#include "sim_kline_read.h"
#include "sim_kline_signin.h"
#include "sim_kline_state.h"

#include <cstdint>

inline void ecuio_sim_kline_power_cycle(ecuio_sim_kline& k)
{
    ecuio_sim_kline_detail::restart(k);
}

namespace ecuio_sim_kline_detail {

inline uint32_t application(ecuio_sim_kline& k, int64_t now_us,
                            const uint8_t* req, uint32_t len, uint8_t* out)
{
    switch (req[0]) {
    case 0x10:
        return application_session(k, req, len, out);
    case 0x11:
        return reset(k, req, len, out);
    case 0x12:
        return freeze_frame(k, req, len, out);
    case 0x13:
        return codes_only(k, req, len, out);
    case 0x14:
        return clear(k, req, len, out);
    case 0x17:
        return code_status(k, req, len, out);
    case 0x18:
        return codes_by_status(k, req, len, out);
    case 0x1A:
        return identify(k, req, len, out);
    case 0x21:
        return local(k, req, len, out);
    case 0x22:
        return common(k, req, len, out);
    case 0x23:
        return read(k, req, len, out);
    case 0x27:
        return security(k, now_us, req, len, out);
    case 0x2C:
        return define(k, req, len, out);
    case 0x31:
        return signin(k, now_us, req, len, out);
    case 0x35:
        return upload_open(k, req, len, out);
    case 0x36:
        return upload_block(k, len, out);
    case 0x37:
        return upload_finish(k, len, out);
    case 0x83:
        return timing(k, req, len, out);
    default:
        return refuse(req[0], ECUIO_SIM_NRC_NOT_SUPPORTED, out);
    }
}

}

inline uint32_t ecuio_sim_kline_answer(ecuio_sim_kline& k, int64_t now_us,
                                       const uint8_t* req, uint32_t len,
                                       uint8_t* out)
{
    namespace detail = ecuio_sim_kline_detail;
    if (!k.on || len == 0) {
        return 0;
    }
    if (detail::in_session(k) && !k.erasing &&
        now_us - k.heard_us >= ECUIO_SIM_S3_US) {
        detail::end_session(k);
    }
    k.heard_us = now_us;
    const uint8_t sid = req[0];
    if (sid != 0x27 && sid != 0x3E) {
        ecuio_sim_security_between(k.security);
    }
    detail::signin_between(k, sid);
    if (sid == 0x3E) {
        if (len > 2) {
            return detail::refuse(sid, ECUIO_SIM_NRC_LENGTH, out);
        }
        if (len == 2 && req[1] != 0x01 && req[1] != 0x02) {
            return detail::refuse(sid, ECUIO_SIM_NRC_SUBFUNCTION, out);
        }
        if (len == 2 && req[1] == 0x02) {
            return 0;
        }
        out[0] = 0x7E;
        return 1;
    }
    if (k.erasing && sid != 0x33) {
        return detail::refuse(sid, ECUIO_SIM_KLINE_NRC_BUSY, out);
    }
    if (k.running) {
        return detail::application(k, now_us, req, len, out);
    }
    if (k.uploading && (sid == 0x31 || sid == 0x33 || sid == 0x34)) {
        return detail::refuse(sid, ECUIO_SIM_NRC_CONDITIONS, out);
    }
    switch (sid) {
    case 0x10:
        return detail::session(k, req, len, out);
    case 0x11:
        return detail::reset(k, req, len, out);
    case 0x1A:
        return detail::identify(k, req, len, out);
    case 0x23:
        return detail::read(k, req, len, out);
    case 0x27:
        return detail::security(k, now_us, req, len, out);
    case 0x31:
        return detail::routine(k, req, len, out);
    case 0x33:
        return detail::poll(k, req, len, out);
    case 0x34:
        return detail::open(k, req, len, out);
    case 0x35:
        return detail::upload_open(k, req, len, out);
    case 0x36:
        return k.uploading ? detail::upload_block(k, len, out)
                           : detail::block(k, req, len, out);
    case 0x37:
        return k.uploading ? detail::upload_finish(k, len, out)
                           : detail::finish(k, len, out);
    case 0x83:
        return detail::timing(k, req, len, out);
    default:
        return detail::refuse(sid, ECUIO_SIM_NRC_NOT_SUPPORTED, out);
    }
}

#endif
