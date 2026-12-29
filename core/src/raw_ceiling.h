#ifndef ECUIO_RAW_CEILING_H
#define ECUIO_RAW_CEILING_H

#include <cstdint>

constexpr bool ecuio_raw_report_sub(uint8_t sub)
{
    return (sub >= 0x01 && sub <= 0x1A) || sub == 0x42 || sub == 0x55 ||
           sub == 0x56;
}

constexpr bool ecuio_raw_allowed(const uint8_t* pdu, uint32_t len)
{
    if (pdu == nullptr || len < 2) {
        return false;
    }
    const uint8_t sub = pdu[1];
    switch (pdu[0]) {
    case 0x10:
        return len == 2 && (sub == 0x01 || sub == 0x03);
    case 0x3E:
        return len == 2 && (sub == 0x00 || sub == 0x80);
    case 0x19:
        return ecuio_raw_report_sub(sub);
    case 0x22:
        return len >= 3 && (len & 1u) == 1u;
    case 0x24:
        return len == 3;
    default:
        return false;
    }
}

constexpr bool ecuio_raw_suppressed(const uint8_t* pdu, uint32_t len)
{
    return len == 2 && pdu[0] == 0x3E && pdu[1] == 0x80;
}

// trap: a module leaves a DID it doesn't know out of its 62, so a 22 of more DIDs echoes the service alone (ecuio_talk_dids_asked)
constexpr uint8_t ecuio_raw_echo(const uint8_t* pdu, uint32_t len)
{
    const uint8_t want = pdu[0] == 0x22 ? (len > 3 ? 1 : 3)
                         : pdu[0] == 0x24 ? 3
                                          : 2;
    return len < want ? static_cast<uint8_t>(len) : want;
}

constexpr unsigned ecuio_raw_count(uint8_t sid)
{
    unsigned n = 0;
    for (unsigned sub = 0; sub <= 0xFF; ++sub) {
        const uint8_t two[2] = {sid, static_cast<uint8_t>(sub)};
        n += ecuio_raw_allowed(two, 2) ? 1u : 0u;
    }
    return n;
}

constexpr bool ecuio_raw_ceiling_holds()
{
    constexpr uint8_t probes[] = {0x00, 0x01, 0x02, 0x03, 0x42, 0x80, 0xFF};
    for (unsigned sid = 0; sid <= 0xFF; ++sid) {
        const bool listed = sid == 0x10 || sid == 0x19 || sid == 0x22 ||
                            sid == 0x24 || sid == 0x3E;
        for (const uint8_t sub : probes) {
            const uint8_t three[3] = {static_cast<uint8_t>(sid), sub, 0x00};
            if (!listed && (ecuio_raw_allowed(three, 2) ||
                            ecuio_raw_allowed(three, 3))) {
                return false;
            }
        }
    }
    return ecuio_raw_count(0x10) == 2 && ecuio_raw_count(0x3E) == 2 &&
           ecuio_raw_count(0x19) == 29 && ecuio_raw_count(0x22) == 0 &&
           ecuio_raw_count(0x24) == 0;
}

namespace ecuio_raw_detail {
constexpr uint8_t k1002[2] = {0x10, 0x02};
constexpr uint8_t k1003[2] = {0x10, 0x03};
constexpr uint8_t k2701[2] = {0x27, 0x01};
constexpr uint8_t k2EF1[4] = {0x2E, 0xF1, 0x90, 0x00};
constexpr uint8_t k1101[2] = {0x11, 0x01};
constexpr uint8_t k3101[4] = {0x31, 0x01, 0xFF, 0x00};
constexpr uint8_t k14[4] = {0x14, 0xFF, 0xFF, 0xFF};
constexpr uint8_t k2201[2] = {0x22, 0xF1};
constexpr uint8_t k22F1[3] = {0x22, 0xF1, 0x90};
constexpr uint8_t k22Two[5] = {0x22, 0x12, 0x34, 0xF1, 0x95};
constexpr uint8_t k1982[3] = {0x19, 0x82, 0xFF};
}

static_assert(ecuio_raw_echo(ecuio_raw_detail::k22F1, 3) == 3 &&
                  ecuio_raw_echo(ecuio_raw_detail::k22Two, 5) == 1,
              "one DID is matched on its echo, more on any DID asked");

static_assert(ecuio_raw_ceiling_holds() &&
                  ecuio_raw_allowed(ecuio_raw_detail::k1003, 2) &&
                  ecuio_raw_allowed(ecuio_raw_detail::k22F1, 3) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k1002, 2) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k2701, 2) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k2EF1, 4) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k1101, 2) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k3101, 4) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k14, 4) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k2201, 2) &&
                  !ecuio_raw_allowed(ecuio_raw_detail::k1982, 3),
              "the raw ceiling is read-only: no write, reset, clear, unlock "
              "or programming session");

#endif
