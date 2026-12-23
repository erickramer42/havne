
#ifndef HAVNE_CLI_TRIAGE_LINES_H
#define HAVNE_CLI_TRIAGE_LINES_H

#include "jsonl.h"

#include "ecuio/core.h"
#include "ecuio/recording.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace cli {

inline constexpr size_t kTriageLineBytes = 32 * 1024;

struct TriageModule {
    uint32_t rx_id = 0;
    ecuio_channel_identity_t identity{};
    ecuio_channel_diagnostics_t diagnostics{};
    ecuio_module_codes_t codes{};
    ecuio_channel_support_t support{};
    uint32_t probe = ECUIO_DID_READ_NONE;
    uint8_t probe_nrc = 0;
};

enum class TriageState { answering, bootloader, refusing, silent, unprobed };

struct TriageLost {
    uint32_t code = 0;
    uint32_t from = 0;
};

struct TriageWord {
    TriageState state = TriageState::silent;
    std::vector<std::string> reasons;
};

inline bool triage_identity_done(ecuio_status_t got,
                                 const ecuio_channel_identity_t& id)
{
    return got != ECUIO_OK || (id.flags & ECUIO_IDENTITY_COMPLETE) != 0;
}

inline bool triage_lost_code(uint32_t two_bytes)
{
    return two_bytes >= 0xC100 && two_bytes <= 0xC2FF;
}

inline bool triage_lost_names(uint32_t two_bytes, uint32_t rx_id)
{
    return two_bytes == 0xC100 && (rx_id == 0x7E8 || rx_id == 0x18DAF110);
}

inline std::string triage_code_text(uint32_t two_bytes)
{
    char t[8] = {};
    (void)ecuio_dtc_format(static_cast<uint16_t>(two_bytes), t, sizeof t);
    return t;
}

inline std::vector<TriageLost>
triage_lost(const std::vector<TriageModule>& modules)
{
    std::vector<TriageLost> out;
    const auto add = [&out](uint32_t code, uint32_t from) {
        for (const TriageLost& l : out) {
            if (l.code == code && l.from == from) {
                return;
            }
        }
        out.push_back({code, from});
    };
    for (const TriageModule& m : modules) {
        for (const ecuio_dtc_list_t& list : m.diagnostics.lists) {
            const uint32_t n = list.held < ECUIO_DIAG_MAX_DTCS
                                   ? list.held
                                   : ECUIO_DIAG_MAX_DTCS;
            for (uint32_t i = 0; list.outcome == ECUIO_DIAG_ANSWERED && i < n;
                 ++i) {
                if (triage_lost_code(list.codes[i])) {
                    add(list.codes[i], m.rx_id);
                }
            }
        }
        const bool j2012 = m.codes.format == ECUIO_DTC_FORMAT_J2012 ||
                           m.codes.format == ECUIO_DTC_FORMAT_ISO14229 ||
                           m.codes.format == ECUIO_DTC_FORMAT_J2012_WWH;
        const uint32_t n = m.codes.held < ECUIO_MODULE_CODES_MAX
                               ? m.codes.held
                               : ECUIO_MODULE_CODES_MAX;
        for (uint32_t i = 0; j2012 && i < n; ++i) {
            const uint32_t two = m.codes.codes[i].code >> 8;
            if (triage_lost_code(two)) {
                add(two, m.rx_id);
            }
        }
    }
    return out;
}

inline std::string triage_hex(uint32_t v)
{
    char t[16];
    std::snprintf(t, sizeof t, "0x%X", static_cast<unsigned>(v));
    return t;
}

inline std::string triage_byte(uint8_t v)
{
    char t[4];
    std::snprintf(t, sizeof t, "%02X", static_cast<unsigned>(v));
    return t;
}

inline bool triage_session_nrc(uint8_t nrc)
{
    return nrc == 0x7E || nrc == 0x7F;
}

struct TriageReads {
    bool positive = false;
    bool refused = false;
    bool session_nrc = false;
    std::string first_nrc;
};

inline TriageReads triage_reads(const TriageModule& m)
{
    TriageReads r;
    const auto outcome = [&](uint8_t answered_if, uint8_t refused_if,
                             uint8_t got, uint8_t sid, uint8_t nrc) {
        if (got == answered_if) {
            r.positive = true;
        } else if (got == refused_if) {
            r.refused = true;
            r.session_nrc = r.session_nrc || triage_session_nrc(nrc);
            if (r.first_nrc.empty()) {
                r.first_nrc = "7F " + triage_byte(sid) + " " + triage_byte(nrc);
            }
        }
    };
    const uint32_t items = m.identity.items < ECUIO_IDENTITY_MAX_ITEMS
                               ? m.identity.items
                               : ECUIO_IDENTITY_MAX_ITEMS;
    for (uint32_t i = 0; i < items; ++i) {
        const ecuio_identity_item_t& it = m.identity.list[i];
        outcome(ECUIO_IDENTITY_ANSWERED, ECUIO_IDENTITY_REFUSED, it.outcome,
                it.request[0], it.nrc);
    }
    const ecuio_channel_diagnostics_t& d = m.diagnostics;
    outcome(ECUIO_DIAG_ANSWERED, ECUIO_DIAG_REFUSED, d.readiness, 0x01,
            d.readiness_nrc);
    static const uint8_t kListSid[ECUIO_DIAG_LISTS] = {0x03, 0x07, 0x0A};
    for (uint32_t k = 0; k < ECUIO_DIAG_LISTS; ++k) {
        outcome(ECUIO_DIAG_ANSWERED, ECUIO_DIAG_REFUSED, d.lists[k].outcome,
                kListSid[k], d.lists[k].nrc);
    }
    outcome(ECUIO_DIAG_ANSWERED, ECUIO_DIAG_REFUSED, m.codes.count_outcome,
            0x19, m.codes.count_nrc);
    outcome(ECUIO_DIAG_ANSWERED, ECUIO_DIAG_REFUSED, m.codes.list_outcome,
            0x19, m.codes.list_nrc);
    return r;
}

inline TriageWord triage_judge(const TriageModule& m,
                               const std::vector<TriageLost>& lost)
{
    TriageWord w;
    const TriageReads reads = triage_reads(m);
    const bool positive = reads.positive;
    const bool refused = reads.refused;
    const bool session_nrc = reads.session_nrc;
    const std::string& first_nrc = reads.first_nrc;
    std::string peers;
    for (const TriageLost& l : lost) {
        if (l.from != m.rx_id && triage_lost_names(l.code, m.rx_id)) {
            peers += (peers.empty() ? "" : ", ") + triage_code_text(l.code) +
                     " from " + triage_hex(l.from);
        }
    }
    if (positive) {
        w.state = TriageState::answering;
        if (!peers.empty()) {
            w.reasons.push_back("peers still hold " + peers +
                                ", from before it answered");
        }
        return w;
    }
    w.reasons.push_back("no default-session read answered");
    const uint8_t ss = m.support.session_state;
    const bool session = ss == ECUIO_SESSION_STATE_ENTERED ||
                         ss == ECUIO_SESSION_STATE_REFUSED ||
                         ss == ECUIO_SESSION_STATE_ABANDONED;
    const bool probed = m.probe == ECUIO_DID_READ_ANSWERED ||
                        m.probe == ECUIO_DID_READ_REFUSED;
    if (m.probe == ECUIO_DID_READ_ANSWERED) {
        w.reasons.push_back("answers tester present (7E 00)");
    } else if (m.probe == ECUIO_DID_READ_REFUSED) {
        w.reasons.push_back("refuses tester present (7F 3E " +
                            triage_byte(m.probe_nrc) + ")");
    } else if (m.probe == ECUIO_DID_READ_UNANSWERED) {
        w.reasons.push_back("no answer to tester present");
    }
    if (session) {
        w.reasons.push_back("answers the session request");
    }
    if (refused) {
        w.reasons.push_back("refuses its reads (" + first_nrc + ")");
    }
    if (!peers.empty()) {
        w.reasons.push_back("peers report it lost: " + peers);
    }
    if (probed || session || session_nrc || (refused && !peers.empty())) {
        w.state = TriageState::bootloader;
    } else if (refused) {
        w.state = TriageState::refusing;
    } else if (m.probe == ECUIO_DID_READ_NONE) {
        w.state = TriageState::unprobed;
        w.reasons.push_back("tester present not sent");
    } else {
        w.state = TriageState::silent;
    }
    return w;
}

inline const char* triage_state_word(TriageState s)
{
    switch (s) {
    case TriageState::answering:
        return "answering";
    case TriageState::bootloader:
        return "bootloader";
    case TriageState::refusing:
        return "refusing";
    case TriageState::unprobed:
        return "unprobed";
    default:
        return "not_answering";
    }
}

inline const char* triage_verdict(TriageState s)
{
    switch (s) {
    case TriageState::answering:
        return "answers its reads";
    case TriageState::bootloader:
        return "answers, likely in its bootloader: recoverable over OBD by a "
               "flash tool";
    case TriageState::refusing:
        return "answers, refuses every read";
    case TriageState::unprobed:
        return "no read answered, not probed";
    default:
        return "not answering";
    }
}

inline bool triage_item_shared(const ecuio_identity_item_t& it)
{
    if (it.outcome != ECUIO_IDENTITY_ANSWERED) {
        return false;
    }
    const uint32_t key =
        it.length >= 3 ? (uint32_t{it.request[1]} << 8) | it.request[2] : 0;
    if (it.request[0] == 0x09 && it.length >= 2 && it.request[1] == 0x02) {
        return false;
    }
    if (it.request[0] == 0x22 && (key == 0xF190 || key == 0xF18C)) {
        return false;
    }
    const uint32_t n = it.text_length < ECUIO_IDENTITY_TEXT_LEN
                           ? it.text_length
                           : ECUIO_IDENTITY_TEXT_LEN - 1;
    return ecuio_text_has_vin_shaped(it.text, n) == 0;
}

inline std::string triage_item_name(const ecuio_identity_item_t& it)
{
    const char* name = ecuio_identity_request_name(it.request, it.length);
    if (*name != '\0') {
        return name;
    }
    std::string key;
    for (uint8_t k = 0; k < it.length && k < sizeof it.request; ++k) {
        key += (k ? " " : "") + triage_byte(it.request[k]);
    }
    return key;
}

inline std::string triage_item_text(const ecuio_identity_item_t& it)
{
    const uint32_t n = it.text_length < ECUIO_IDENTITY_TEXT_LEN
                           ? it.text_length
                           : ECUIO_IDENTITY_TEXT_LEN - 1;
    return std::string(it.text, n);
}

inline std::vector<std::string> triage_codes(const TriageModule& m)
{
    std::vector<std::string> out;
    for (const ecuio_dtc_list_t& list : m.diagnostics.lists) {
        const uint32_t n =
            list.held < ECUIO_DIAG_MAX_DTCS ? list.held : ECUIO_DIAG_MAX_DTCS;
        for (uint32_t i = 0; list.outcome == ECUIO_DIAG_ANSWERED && i < n;
             ++i) {
            out.push_back(triage_code_text(list.codes[i]));
        }
    }
    const uint32_t n = m.codes.held < ECUIO_MODULE_CODES_MAX
                           ? m.codes.held
                           : ECUIO_MODULE_CODES_MAX;
    for (uint32_t i = 0; i < n; ++i) {
        char t[ECUIO_DTC_UDS_TEXT_LEN + 1] = {};
        (void)ecuio_dtc_format_uds(m.codes.codes[i].code, m.codes.format, t,
                                   sizeof t);
        out.push_back(t);
    }
    return out;
}

inline void triage_line(Line& l, const TriageModule& m, const TriageWord& w)
{
    l.raw("{\"type\":\"triage\"");
    l.key("rx");
    l.hex_id(m.rx_id);
    l.key("state");
    l.string(triage_state_word(w.state), SIZE_MAX);
    l.key("verdict");
    l.string(triage_verdict(w.state), SIZE_MAX);
    l.key("reasons");
    l.ch('[');
    for (size_t i = 0; i < w.reasons.size(); ++i) {
        l.raw(i ? "," : "");
        l.string(w.reasons[i].c_str(), SIZE_MAX);
    }
    l.ch(']');
    l.key("ids");
    l.ch('{');
    const uint32_t items = m.identity.items < ECUIO_IDENTITY_MAX_ITEMS
                               ? m.identity.items
                               : ECUIO_IDENTITY_MAX_ITEMS;
    for (uint32_t i = 0; i < items; ++i) {
        const ecuio_identity_item_t& it = m.identity.list[i];
        if (triage_item_shared(it)) {
            l.key(triage_item_name(it).c_str());
            l.string(triage_item_text(it).c_str(), SIZE_MAX);
        }
    }
    l.ch('}');
    l.key("codes");
    l.ch('[');
    const std::vector<std::string> codes = triage_codes(m);
    for (size_t i = 0; i < codes.size(); ++i) {
        l.raw(i ? "," : "");
        l.string(codes[i].c_str(), SIZE_MAX);
    }
    l.ch(']');
    l.ch('}');
}

inline std::string triage_text(const std::vector<TriageModule>& modules)
{
    const std::vector<TriageLost> lost = triage_lost(modules);
    std::string t = "Havne module triage (reads only: no clear, no write)\n";
    for (const TriageModule& m : modules) {
        const TriageWord w = triage_judge(m, lost);
        t += "\nModule " + triage_hex(m.rx_id) + ": " +
             triage_verdict(w.state) + "\n";
        for (const std::string& r : w.reasons) {
            t += "  - " + r + "\n";
        }
        std::string ids;
        const uint32_t items = m.identity.items < ECUIO_IDENTITY_MAX_ITEMS
                                   ? m.identity.items
                                   : ECUIO_IDENTITY_MAX_ITEMS;
        for (uint32_t i = 0; i < items; ++i) {
            const ecuio_identity_item_t& it = m.identity.list[i];
            if (triage_item_shared(it)) {
                ids += (ids.empty() ? "" : "; ") + triage_item_name(it) + " " +
                       triage_item_text(it);
            }
        }
        if (!ids.empty()) {
            t += "  ids: " + ids + "\n";
        }
        const std::vector<std::string> codes = triage_codes(m);
        std::string c;
        for (const std::string& code : codes) {
            c += (c.empty() ? "" : " ") + code;
        }
        t += "  codes: " + (c.empty() ? std::string("none read") : c) + "\n";
    }
    if (!lost.empty()) {
        t += "\nLost communication reported:";
        for (const TriageLost& l : lost) {
            t += " " + triage_code_text(l.code) + " from " +
                 triage_hex(l.from) + ";";
        }
        t.back() = '\n';
    }
    return t;
}

struct TriageExpected {
    std::string id;
    uint32_t rx_id = 0;
};

struct TriageGap {
    std::string id;
    uint32_t rx_id = 0;
    const char* state = "silent";
};

inline const char* triage_gap_state(TriageState s)
{
    switch (s) {
    case TriageState::bootloader:
        return "in its bootloader";
    case TriageState::refusing:
        return "refusing every read";
    case TriageState::unprobed:
        return "not probed";
    default:
        return "silent";
    }
}

inline std::vector<TriageGap>
triage_gaps(const std::vector<TriageExpected>& expected,
            const std::vector<TriageModule>& modules)
{
    const std::vector<TriageLost> lost = triage_lost(modules);
    std::vector<TriageGap> gaps;
    for (const TriageExpected& e : expected) {
        const TriageModule* found = nullptr;
        for (const TriageModule& m : modules) {
            found = m.rx_id == e.rx_id ? &m : found;
        }
        if (found == nullptr) {
            gaps.push_back({e.id, e.rx_id, "not asked"});
            continue;
        }
        const TriageState s = triage_judge(*found, lost).state;
        if (s != TriageState::answering) {
            gaps.push_back({e.id, e.rx_id, triage_gap_state(s)});
        }
    }
    return gaps;
}

inline std::string triage_gap_words(const TriageGap& g)
{
    return "expected at " + triage_hex(g.rx_id) + ", " + g.state;
}

inline std::string triage_gaps_text(const std::vector<TriageGap>& gaps)
{
    std::string t;
    for (const TriageGap& g : gaps) {
        t += "\nModule " + g.id + ": " + triage_gap_words(g) + "\n";
    }
    return t;
}

inline void triage_gap_line(Line& l, const TriageGap& g)
{
    l.raw("{\"type\":\"triage-gap\"");
    l.key("ecu");
    l.string(g.id.c_str(), SIZE_MAX);
    l.key("rx");
    l.hex_id(g.rx_id);
    l.key("state");
    l.string(g.state, SIZE_MAX);
    l.key("words");
    l.string(triage_gap_words(g).c_str(), SIZE_MAX);
    l.ch('}');
}
}

#endif
