#ifndef HAVNE_CLI_DID_LINES_H
#define HAVNE_CLI_DID_LINES_H

#include "jsonl.h"

#include "ecuio/core.h"
#include "ecuio/profile.h"

#include <cstdint>

namespace cli {

inline constexpr size_t kDidLineBytes = 32 * 1024;

inline const char* did_outcome_word(uint32_t state)
{
    switch (state) {
    case ECUIO_DID_READ_WAITING:
        return "no_answer_in_time";
    case ECUIO_DID_READ_ANSWERED:
        return "answered";
    case ECUIO_DID_READ_REFUSED:
        return "refused";
    case ECUIO_DID_READ_UNANSWERED:
        return "unanswered";
    case ECUIO_DID_READ_UNSENT:
        return "unsent";
    case ECUIO_DID_READ_BUSY:
        return "busy";
    case ECUIO_DID_READ_TOO_LONG:
        return "too_long";
    case ECUIO_DID_READ_NOT_ALLOWED:
        return "not_allowed";
    default:
        return "none";
    }
}

inline void did_records(Line& l, const ecuio_did_answer_t& a)
{
    const uint32_t n =
        a.asked_count < ECUIO_DID_READ_MAX ? a.asked_count : ECUIO_DID_READ_MAX;
    l.key("records");
    l.ch('[');
    bool first = true;
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t at = a.record_offset[k];
        if (at == 0 || at + a.record_length[k] > a.reply_length) {
            continue;
        }
        l.raw(first ? "{" : ",{");
        first = false;
        l.key("did");
        l.hex_id(a.asked[k]);
        l.key("record");
        l.hex_bytes(a.reply + at, a.record_length[k]);
        l.ch('}');
    }
    l.ch(']');
    l.key("not_echoed");
    l.ch('[');
    first = true;
    for (uint32_t k = 0; k < n; ++k) {
        if (a.record_offset[k] == 0) {
            l.raw(first ? "" : ",");
            first = false;
            l.hex_id(a.asked[k]);
        }
    }
    l.ch(']');
    if ((a.flags & ECUIO_DID_ANSWER_AMBIGUOUS) != 0) {
        l.key("ambiguous");
        l.raw("true");
    }
    if ((a.flags & ECUIO_DID_ANSWER_UNMATCHED) != 0) {
        l.key("unmatched");
        l.raw("true");
    }
}

inline void did_line(Line& l, uint32_t rx, const ecuio_did_read_t& q,
                     const ecuio_did_answer_t& a)
{
    l.raw("{\"type\":\"dids\"");
    l.key("rx");
    l.hex_id(rx);
    l.key("read");
    l.u64(a.read_id);
    l.key("request");
    l.hex_bytes(q.request, q.length);
    l.key("outcome");
    l.string(did_outcome_word(a.state), SIZE_MAX);
    l.key("elapsed_us");
    l.u64(a.elapsed_us);
    if (a.reply_length > 0) {
        l.key("reply");
        l.hex_bytes(a.reply, a.reply_length);
    }
    if (a.state == ECUIO_DID_READ_REFUSED) {
        l.key("nrc");
        l.hex_id(a.nrc);
        l.key("nrc_name");
        l.string(ecuio_nrc_name(static_cast<uint8_t>(a.nrc)), SIZE_MAX);
    }
    if (a.state == ECUIO_DID_READ_ANSWERED) {
        did_records(l, a);
    }
    l.ch('}');
}

}

#endif
