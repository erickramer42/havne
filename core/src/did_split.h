#ifndef ECUIO_DID_SPLIT_H
#define ECUIO_DID_SPLIT_H

#include "ecuio/core.h"

#include <cstdint>

namespace ecuio_did {

inline bool echo_at(const uint8_t* reply, uint32_t len, uint32_t p,
                    uint16_t did)
{
    return p + 2 <= len &&
           reply[p] == static_cast<uint8_t>(uint32_t{did} >> 8u) &&
           reply[p + 1] == static_cast<uint8_t>(did);
}

inline bool kept_of(const uint16_t* asked, uint32_t n, uint32_t drop,
                    uint16_t* kept, uint32_t* count)
{
    *count = 0;
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t k = 0; k < i; ++k) {
            if (asked[k] == asked[i] &&
                ((drop >> k) & 1u) != ((drop >> i) & 1u)) {
                return false;
            }
        }
        if (((drop >> i) & 1u) == 0) {
            kept[(*count)++] = asked[i];
        }
    }
    return true;
}

struct table {
    uint8_t ways[ECUIO_DID_READ_MAX][ECUIO_DID_REPLY_MAX + 1];
};

inline uint32_t count_splits(const uint8_t* reply, uint32_t len,
                             const uint16_t* kept, uint32_t m, table& t)
{
    if (m == 0) {
        return len == 1 ? 1u : 0u;
    }
    for (uint32_t i = m; i-- > 0;) {
        uint32_t after = 0;
        for (uint32_t p = len + 1; p-- > 1;) {
            if (i + 1 < m && p + 3 <= len) {
                after += t.ways[i + 1][p + 3];
                after = after > 2 ? 2u : after;
            }
            const bool here = echo_at(reply, len, p, kept[i]);
            const uint32_t w = !here       ? 0u
                               : i + 1 < m ? after
                                           : (p + 3 <= len ? 1u : 0u);
            t.ways[i][p] = static_cast<uint8_t>(w);
        }
    }
    return t.ways[0][1];
}

inline void place(uint32_t len, uint32_t drop, uint32_t m, const table& t,
                  ecuio_did_answer_t* a)
{
    uint32_t p = 1;
    uint32_t i = 0;
    uint32_t last = 0;
    bool open = false;
    for (uint32_t k = 0; k < a->asked_count; ++k) {
        if (((drop >> k) & 1u) != 0) {
            continue;
        }
        if (open) {
            a->record_length[last] =
                static_cast<uint16_t>(p - a->record_offset[last]);
        }
        a->record_offset[k] = static_cast<uint16_t>(p + 2);
        last = k;
        open = true;
        ++i;
        uint32_t q = p + 3;
        while (i < m && q <= len && t.ways[i][q] == 0) {
            ++q;
        }
        p = q;
    }
    if (open) {
        a->record_length[last] =
            static_cast<uint16_t>(len - a->record_offset[last]);
    }
}

inline void split(ecuio_did_answer_t* a, table& t)
{
    const uint8_t* reply = a->reply;
    const uint32_t len = a->reply_length;
    const uint32_t n = a->asked_count;
    for (uint32_t k = 0; k < ECUIO_DID_READ_MAX; ++k) {
        a->record_offset[k] = 0;
        a->record_length[k] = 0;
    }
    if (len == 0 || len > ECUIO_DID_REPLY_MAX || reply[0] != 0x62 ||
        n > ECUIO_DID_READ_MAX) {
        a->flags |= ECUIO_DID_ANSWER_UNMATCHED;
        return;
    }
    int best_kept = -1;
    uint32_t best_drop = 0;
    uint32_t ties = 0;
    for (uint32_t drop = 0; drop < (1u << n); ++drop) {
        uint16_t kept[ECUIO_DID_READ_MAX];
        uint32_t m = 0;
        if (!kept_of(a->asked, n, drop, kept, &m) ||
            static_cast<int>(m) < best_kept) {
            continue;
        }
        const uint32_t ways = count_splits(reply, len, kept, m, t);
        if (ways == 0) {
            continue;
        }
        if (static_cast<int>(m) > best_kept) {
            best_kept = static_cast<int>(m);
            best_drop = drop;
            ties = ways;
        } else {
            ties += ways;
        }
    }
    if (best_kept < 0) {
        a->flags |= ECUIO_DID_ANSWER_UNMATCHED;
        return;
    }
    if (ties > 1) {
        a->flags |= ECUIO_DID_ANSWER_AMBIGUOUS;
    }
    uint16_t kept[ECUIO_DID_READ_MAX];
    uint32_t m = 0;
    (void)kept_of(a->asked, n, best_drop, kept, &m);
    (void)count_splits(reply, len, kept, m, t);
    place(len, best_drop, m, t, a);
}

}

#endif
