#ifndef ECUIO_SIM_NODE_CODES_H
#define ECUIO_SIM_NODE_CODES_H

#include "sim_impl.h"

#include <cstdint>

namespace ecuio_sim_impl {

inline const ecuio_mock_code* codes_table(const sim_node& n, uint32_t* count)
{
    const bool engine_codes = n.role == sim_role::engine;
    const bool module_codes = n.role == sim_role::module && !n.from_set;
    *count =
        engine_codes
            ? uint32_t{sizeof ECUIO_MOCK_CODES / sizeof ECUIO_MOCK_CODES[0]}
        : module_codes ? uint32_t{sizeof ECUIO_SIM_MODULE_CODES /
                                  sizeof ECUIO_SIM_MODULE_CODES[0]}
                       : 0u;
    return engine_codes ? ECUIO_MOCK_CODES : ECUIO_SIM_MODULE_CODES;
}

inline uint32_t answer_codes(const ecuio_sim* s, const sim_node& n,
                             const uint8_t* req, uint32_t len, uint8_t* out)
{
    const ecuio_sim_codes_form form =
        ecuio_sim_codes_form_of(s->ecu.config.codes, n.reply_id);
    uint32_t count = 0;
    const ecuio_mock_code* table = codes_table(n, &count);
    constexpr uint32_t kMost = 16;
    ecuio_mock_code held[kMost + 2] = {};
    uint32_t k = 0;
    for (uint32_t i = 0; i < count && i < kMost; ++i) {
        if (((n.codes_gone >> i) & 1u) == 0) {
            held[k++] = table[i];
        }
    }
    if (n.session.boot.lost) {
        held[k++] = {ECUIO_SIM_LOST_CODE, ECUIO_SIM_LOST_STATUS};
    }
    if (n.session.boot.stored) {
        held[k++] = {ECUIO_SIM_RETURN_CODE, ECUIO_SIM_LOST_STATUS};
    }
    return ecuio_sim_codes_answer(form, held, k, n.session.extended, req, len,
                                  out);
}

/* a functional 14 clears and answers nothing */
inline uint32_t clear_codes(ecuio_sim* s, sim_node& n, const uint8_t* req,
                            uint32_t len, bool functional, uint8_t* out)
{
    using ecuio_sim_detail::refuse;
    const ecuio_sim_codes_form form =
        ecuio_sim_codes_form_of(s->ecu.config.codes, n.reply_id);
    const uint8_t nrc = len != ECUIO_CLEAR_UDS_LEN              ? 0x13
                        : form == ecuio_sim_codes_form::refused ? 0x11
                        : form == ecuio_sim_codes_form::keeps   ? 0x22
                                                                : 0;
    if (form == ecuio_sim_codes_form::silent) {
        return 0;
    }
    if (nrc != 0) {
        return functional ? 0 : refuse(ECUIO_CLEAR_UDS_SERVICE, nrc, out);
    }
    const uint32_t group =
        (uint32_t{req[1]} << 16) | (uint32_t{req[2]} << 8) | req[3];
    uint32_t count = 0;
    const ecuio_mock_code* table = codes_table(n, &count);
    uint32_t gone = 0;
    for (uint32_t i = 0; i < count && i < 32; ++i) {
        if (group == ECUIO_MODULE_CLEAR_ALL || table[i].code == group) {
            gone |= 1u << i;
        }
    }
    const bool all = group == ECUIO_MODULE_CLEAR_ALL;
    const bool lost = n.session.boot.lost && group == ECUIO_SIM_LOST_CODE;
    const bool stored = n.session.boot.stored && group == ECUIO_SIM_RETURN_CODE;
    if (gone == 0 && !all && !lost && !stored) {
        return functional ? 0 : refuse(ECUIO_CLEAR_UDS_SERVICE, 0x31, out);
    }
    n.codes_gone |= gone;
    n.session.boot.lost = n.session.boot.lost && !all && !lost;
    n.session.boot.stored = n.session.boot.stored && !all && !stored;
    if (all && n.role == sim_role::engine && !n.from_set) {
        s->ecu.cleared = true;
    }
    if (functional) {
        return 0;
    }
    out[0] = 0x54;
    return 1;
}

/* Another module beside a bootloader: a quieter leaves it U0100 */
inline uint32_t other_module(ecuio_sim_boot& w, const ecuio_sim_restart& r,
                             int64_t now_us, bool functional,
                             const uint8_t* req, uint32_t len, uint8_t* out,
                             bool* cleared)
{
    ecuio_sim_boot_judge_return(w, r, now_us);
    const bool quiet = len == 2 && req[0] == 0x10 && req[1] == 0x82;
    const bool keep = len == 2 && req[0] == 0x3E && req[1] == 0x80;
    if (functional && (quiet || (keep && ecuio_sim_boot_held_at(w, now_us)))) {
        w.held_us = now_us;
    }
    if (!functional && len == 2 && req[0] == 0x10 && req[1] == 0x01) {
        w.left_us = now_us;
    }
    const uint32_t m =
        ecuio_sim_boot_clear(w, req, len, functional, out, cleared);
    if (!*cleared && functional) {
        w.lost = w.lost || quiet;
    }
    return m;
}

} // namespace ecuio_sim_impl

#endif /* ECUIO_SIM_NODE_CODES_H */
