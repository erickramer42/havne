// File/layer: core/src/obd2_reply.h | C++17, Qt-free, ALL platforms (internal)
// Testing: UNIT: Obd2ReplyTest, Obd2TableTest (test_obd2); CoreTest
//          (test_core)
//
// A Service 01 positive reply's records (ADR-0039): J1979
// lets one request carry up to six PIDs, and the ECU answers
// 41 PID data PID data ..., each record as long as its PID's data. Core's
// decode splits such a reply into its records and decodes each as if it
// were its own reply, so every def's key and start byte stay as they are
// and the wire stays as the ECU sent it. Pure: no session, no allocation.

#ifndef ECUIO_OBD2_REPLY_H
#define ECUIO_OBD2_REPLY_H

#include <cstdint>

/* The data bytes J1979 gives each Service 01 PID's record, 0 for a PID
 * it doesn't define here. Typed from tests/fixtures/obd2/service01.csv
 * and checked against it by Obd2TableTest, never generated from it. */
constexpr uint8_t ECUIO_OBD2_PID_BYTES[256] = {
             4, 4, 2, 2, 1, 1, 2, 2, 2, 2, 1, 1, 2, 1, 1, 1,
    /* 10 */ 2, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2,
    /* 20 */ 4, 2, 2, 2, 4, 4, 4, 4, 4, 4, 4, 4, 1, 1, 1, 1,
    /* 30 */ 1, 2, 2, 1, 4, 4, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2,
    /* 40 */ 4, 4, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 4,
    /* 50 */ 4, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2, 2, 1,
    /* 60 */ 4, 1, 1, 2, 5, 2, 5, 3, 7, 7, 5, 5, 5, 11, 9, 3,
    /* 70 */ 10, 6, 5, 5, 5, 7, 7, 5, 9, 9, 7, 7, 9, 1, 1, 13,
    /* 80 */ 4, 41, 41, 9, 1, 10, 5, 5, 13, 41, 41, 7, 17, 1, 1, 7,
    /* 90 */ 3, 5, 2, 3, 12, 0, 0, 0, 9, 9, 6, 4, 17, 4, 2, 9,
    /* A0 */ 4, 9, 2, 9, 4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0,
    /* B0 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* C0 */ 4, 0, 0, 2, 8, 4, 7, 2, 1, 0, 0, 0, 0, 0, 0, 0,
    /* D0 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* E0 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* F0 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

/* The most records one reply is split into: J1979's six, with room for
 * a reply to the walk's bitmaps and an ECU that answers more */
constexpr uint32_t ECUIO_OBD2_MAX_RECORDS = 16;

/* One record: its PID, and its data bytes' place in the reply */
struct ecuio_obd2_record {
    uint8_t pid;
    uint16_t start;   /* the first data byte's index in the reply */
    uint16_t bytes;
};

enum class ecuio_obd2_reply : uint8_t {
    whole,     /* not a Service 01 reply to split: decode it as it came */
    split,     /* two or more records, filling the reply exactly */
    unsplit,   /* longer than its first record, but its records don't
                  split: its first record decodes, the rest don't */
};

// trap: a trim's second byte is bank 3 or 4 (06-09, 55-58), and a car without that bank answers one byte
constexpr bool ecuio_obd2_trim_may_lack_its_second_byte(uint8_t pid)
{
    return (pid >= 0x06u && pid <= 0x09u) || (pid >= 0x55u && pid <= 0x58u);
}

// trap: a pack holds two records, five bytes or more, so a trim's three-byte reply is its own
constexpr bool ecuio_obd2_reply_is_its_pids_own(uint8_t pid, uint32_t len)
{
    return len == 2u + ECUIO_OBD2_PID_BYTES[pid] ||
           (len == 3 && ecuio_obd2_trim_may_lack_its_second_byte(pid));
}

namespace ecuio_obd2_detail {

struct split_walk {
    const uint8_t* reply;
    uint32_t len;
    const uint8_t* learned;
    ecuio_obd2_record* out;
    bool seen[256];
};

inline bool split_from(split_walk& w, uint32_t at, uint32_t count,
                       uint32_t* n)
{
    if (at == w.len) {
        *n = count;
        return true;
    }
    const uint8_t pid = w.reply[at];
    const uint32_t known =
        w.learned[pid] != 0 ? w.learned[pid] : ECUIO_OBD2_PID_BYTES[pid];
    if (known == 0 || w.seen[pid] || count == ECUIO_OBD2_MAX_RECORDS) {
        return false;
    }
    w.seen[pid] = true;
    // trap: a trim never seen alone (learned 0) tries one byte first, as most cars answer and a late recording holds only packs; one seen alone tries that length, then the other
    const bool trim = ecuio_obd2_trim_may_lack_its_second_byte(pid);
    const uint32_t first = trim && w.learned[pid] == 0 ? 1u : known;
    const uint32_t lengths[2] = {first, first == 1u ? 2u : 1u};
    for (uint32_t k = 0; k < (trim ? 2u : 1u); ++k) {
        const uint32_t bytes = lengths[k];
        if (at + 1 + bytes <= w.len) {
            w.out[count] = {pid, static_cast<uint16_t>(at + 1),
                            static_cast<uint16_t>(bytes)};
            if (split_from(w, at + 1 + bytes, count + 1, n)) {
                return true;
            }
        }
    }
    w.seen[pid] = false;
    return false;
}

}

/* What reply (len bytes) holds. learned[pid] is a PID's data length as
 * this ECU sends it alone, where shorter than J1979's (0 = the table's).
 * A reply no longer than its first PID's length is that PID's alone (core
 * sees the length, not the request), so it teaches a shorter length (the
 * test car's PID 55: bank 1's byte, no bank 3) and the table's again when
 * it isn't. A longer reply is split by those lengths: each PID known and seen
 * once, at most ECUIO_OBD2_MAX_RECORDS, ending exactly at the end; the
 * records go to out (*n). A reply that won't split is the first PID's
 * alone when within the table's length (a longer one than this ECU sent
 * before), else unsplit. */
// trap: a trim (06-09, 55-58) keeps in learned the length it answered alone, the table's 2 too: its 0 means only "never seen alone"
inline ecuio_obd2_reply ecuio_obd2_split(const uint8_t* reply, uint16_t len,
                                         uint8_t* learned,
                                         ecuio_obd2_record* out, uint32_t* n)
{
    *n = 0;
    if (len < 3 || reply[0] != 0x41u) {
        return ecuio_obd2_reply::whole;
    }
    const uint8_t first = reply[1];
    const uint16_t table = ECUIO_OBD2_PID_BYTES[first];
    const bool trim = ecuio_obd2_trim_may_lack_its_second_byte(first);
    const uint16_t known =
        learned[first] != 0 && !trim ? learned[first] : table;
    const uint16_t data = static_cast<uint16_t>(len - 2);
    const auto alone = [&]() {
        learned[first] =
            data < table || trim ? static_cast<uint8_t>(data) : 0;
        return ecuio_obd2_reply::whole;
    };
    if (known == 0) {
        return ecuio_obd2_reply::whole;
    }
    if (data <= known) {
        return alone();
    }
    ecuio_obd2_detail::split_walk w{reply, len, learned, out, {}};
    if (ecuio_obd2_detail::split_from(w, 1, 0, n)) {
        return ecuio_obd2_reply::split;
    }
    return data <= table ? alone() : ecuio_obd2_reply::unsplit;
}

// trap: only J1979's own field is judged (a whole sensor of 66, two bytes, of 67 and 68, one; the trim byte of 14-1B); any other def of those bytes decodes, a bit run (ECUIO_BYTE_ORDER_BE_BITS, whose bit_offset is its top bit) never J1979's own
inline bool ecuio_obd2_field_unused(const uint8_t* record, uint16_t len,
                                    uint16_t at, uint8_t bit_offset,
                                    uint16_t bits, bool bit_run = false)
{
    if (at < 3 || at >= len || record[0] != 0x41u || bit_offset != 0 ||
        bit_run) {
        return false;
    }
    const uint8_t pid = record[1];
    if (pid >= 0x14u && pid <= 0x1Bu) {
        return at == 3 && bits == 8 && record[at] == 0xFFu;
    }
    if (pid < 0x66u || pid > 0x68u) {
        return false;
    }
    const uint32_t width = pid == 0x66u ? 2u : 1u;
    const uint32_t bit = (at - 3u) / width;
    return bits == 8u * width && (at - 3u) % width == 0 && bit < 8 &&
           ((record[2] >> bit) & 1u) == 0;
}

#endif /* ECUIO_OBD2_REPLY_H */
