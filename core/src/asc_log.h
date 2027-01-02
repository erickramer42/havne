#ifndef ECUIO_ASC_LOG_H
#define ECUIO_ASC_LOG_H

#include "access_cut.h"
#include "ecuio/core.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace ecuio_asc {

inline bool unwritable(const ecuio_frame_t& f)
{
    return (f.flags & (ECUIO_FRAME_FLAG_FD | ECUIO_FRAME_FLAG_ERROR)) != 0 ||
           f.data_length > 8 || ecuio_kline_frame(f.arbitration_id, f.flags);
}

inline void head(std::string& out, uint64_t utc_us, const std::string& note)
{
    static const char* const days[] = {"Sun", "Mon", "Tue", "Wed",
                                       "Thu", "Fri", "Sat"};
    static const char* const months[] = {"Jan", "Feb", "Mar", "Apr",
                                         "May", "Jun", "Jul", "Aug",
                                         "Sep", "Oct", "Nov", "Dec"};
    const uint64_t secs = utc_us / 1000000u;
    const auto ms = static_cast<unsigned>((utc_us / 1000u) % 1000u);
    const auto days_since = static_cast<int64_t>(secs / 86400u);
    const auto in_day = static_cast<unsigned>(secs % 86400u);
    const int64_t z = days_since + 719468;
    const int64_t era = z / 146097;
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned day = doy - (153 * mp + 2) / 5 + 1;
    const unsigned month = mp < 10 ? mp + 3 : mp - 9;
    const int64_t year =
        static_cast<int64_t>(yoe) + era * 400 + (month <= 2 ? 1 : 0);
    const unsigned hour = in_day / 3600u;
    char buf[160];
    std::snprintf(buf, sizeof buf, "%s %s %2u %02u:%02u:%02u.%03u %s %lld\n",
                  days[(static_cast<uint64_t>(days_since) + 4u) % 7u],
                  months[month - 1], day, hour % 12u == 0 ? 12u : hour % 12u,
                  (in_day / 60u) % 60u, in_day % 60u, ms,
                  hour < 12 ? "am" : "pm", static_cast<long long>(year));
    out += "date ";
    out += buf;
    out += "base hex  timestamps absolute\n";
    out += "no internal events logged\n";
    out += "Begin Triggerblock ";
    out += buf;
    if (utc_us == 0) {
        out += "// the recording holds no start time: the date above is the "
               "epoch's, not when it was made\n";
    }
    out += "// ";
    out += note;
    out += '\n';
}

inline void tail(std::string& out)
{
    out += "End TriggerBlock\n";
}

inline void comment(std::string& out, const std::string& text)
{
    out += "// ";
    for (char c : text) {
        out += (c == '\n' || c == '\r') ? ' ' : c;
    }
    out += '\n';
}

inline void frame(std::string& out, const ecuio_frame_t& f, uint64_t t_us,
                  bool tx)
{
    char buf[160];
    const bool ext = (f.flags & ECUIO_FRAME_FLAG_EXTENDED) != 0;
    const bool rtr = (f.flags & ECUIO_FRAME_FLAG_REMOTE) != 0;
    char id[16];
    std::snprintf(id, sizeof id, ext ? "%Xx" : "%X",
                  ext ? f.arbitration_id & 0x1FFFFFFFu
                      : f.arbitration_id & 0x7FFu);
    int n = std::snprintf(
        buf, sizeof buf, "%11.6f 1  %-15s %s   %c %u",
        static_cast<double>(t_us) / 1e6, id, tx ? "Tx" : "Rx",
        rtr ? 'r' : 'd', static_cast<unsigned>(f.data_length));
    out.append(buf, static_cast<size_t>(n));
    if (!rtr) {
        for (uint32_t i = 0; i < f.data_length && i < 8; ++i) {
            n = std::snprintf(buf, sizeof buf, " %02X", f.data[i]);
            out.append(buf, static_cast<size_t>(n));
        }
    }
    out += '\n';
}

}

#endif
