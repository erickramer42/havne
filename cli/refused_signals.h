// File/layer: cli/refused_signals.h | havne-cli and the app, the signals an ECU refuses (ADR-0051)
// Testing: UNIT: CliRefusedTest (test_cli); BRIDGE: BridgeTest (test_bridge)
//

#ifndef HAVNE_CLI_REFUSED_SIGNALS_H
#define HAVNE_CLI_REFUSED_SIGNALS_H

#include "jsonl.h"

#include "ecuio/core.h"
#include "ecuio/signals.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace cli {

// The bytes a refused line takes, room for each signal's entry and each
// ECU's count past them
inline size_t refused_line_bytes(size_t count, size_t more = 0)
{
    return 64 + count * 160 + more * 48;
}

// havne-cli's refused line: {"type":"refused","signals":[{"id","request",
// "reply","nrc"}]}, the request and its reply in frames.csv's form, nrc
// the code's name or null; an emptied list is []. With refusals past a
// report's list, "more":[{"ecu","refused"}] after: each such ECU's ID in
// frames.csv's form and how many more it refused, whose signals the list
// can't name.
inline void refused_line(Line& l, const std::vector<RefusedSignal>& refused,
                         const std::vector<RefusedMore>& more = {})
{
    l.raw("{\"type\":\"refused\"");
    l.key("signals");
    l.ch('[');
    for (size_t i = 0; i < refused.size(); ++i) {
        const RefusedSignal& r = refused[i];
        if (i) {
            l.ch(',');
        }
        l.ch('{');
        l.key("id");
        l.u64(r.id);
        l.key("request");
        l.hex_bytes(r.request, r.length);
        const uint8_t reply[3] = {0x7F, r.request[0], r.nrc};
        l.key("reply");
        l.hex_bytes(reply, sizeof reply);
        l.key("nrc");
        const char* name = nrc_name(r.nrc);
        if (*name == '\0') {
            l.raw("null");
        } else {
            l.string(name, std::strlen(name));
        }
        l.ch('}');
    }
    l.ch(']');
    if (!more.empty()) {
        l.key("more");
        l.ch('[');
        for (size_t i = 0; i < more.size(); ++i) {
            if (i) {
                l.ch(',');
            }
            l.ch('{');
            l.key("ecu");
            l.hex_id(more[i].rx_id);
            l.key("refused");
            l.u64(more[i].count);
            l.ch('}');
        }
        l.ch(']');
    }
    l.ch('}');
}

} // namespace cli

#endif /* HAVNE_CLI_REFUSED_SIGNALS_H */
