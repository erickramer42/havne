#include "ecuio/plugin.h"
#include "ecuio/profile.h"

#include <cctype>
#include <cstdio>
#include <new>
#include <string>

namespace {

std::string hex(unsigned v, int digits)
{
    char b[16];
    std::snprintf(b, sizeof b, "0x%0*X", digits, v);
    return b;
}

std::string phrase(uint8_t nrc)
{
    std::string out;
    for (const char* c = ecuio_nrc_name(nrc); *c != '\0'; ++c) {
        if (std::isupper(static_cast<unsigned char>(*c)) != 0) {
            out += ' ';
        }
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
    }
    return out.empty() ? hex(nrc, 2) : out + " (" + hex(nrc, 2) + ")";
}

std::string seconds(uint32_t ms)
{
    return std::to_string((static_cast<uint64_t>(ms) + 999) / 1000) + " s";
}

std::string ending(const ecuio_channel_conversation_t& r)
{
    const std::string level = hex(r.level, 2);
    switch (r.unlock) {
    case ECUIO_UNLOCK_UNLOCKED:
        return "Unlocked, level " + level;
    case ECUIO_UNLOCK_FAILED: {
        std::string s =
            r.nrc != 0 ? "The module refused the key for level " + level +
                             ": " + phrase(r.nrc)
                       : "The module didn't take the key for level " + level;
        if (r.delay_left_ms > 0) {
            s += ". Try again in " + seconds(r.delay_left_ms);
        }
        return s;
    }
    case ECUIO_UNLOCK_ENDED:
        return r.nrc != 0 ? "The module refused the seed for level " + level +
                                ": " + phrase(r.nrc)
                          : "Canceled before the key was sent; level " +
                                level + " was not unlocked";
    case ECUIO_UNLOCK_LOST:
        return "Locked again; the module locks when a session ends";
    default:
        return {};
    }
}

std::string state(const ecuio_channel_conversation_t& r)
{
    switch (r.unlock) {
    case ECUIO_UNLOCK_WAITING:
    case ECUIO_UNLOCK_SEED:
    case ECUIO_UNLOCK_KEY:
        return "Unlocking...";
    case ECUIO_UNLOCK_ALREADY_UNLOCKED:
        return "Unlocked, level " + hex(r.level, 2);
    case ECUIO_UNLOCK_DELAYED:
        return "The module asks for a wait: " + seconds(r.delay_left_ms);
    default:
        return ending(r);
    }
}

}

extern "C" {

ecuio_status_t ecuio_unlock_line(const ecuio_channel_conversation_t* report,
                                 uint32_t kind, char* buf, size_t cap,
                                 size_t* length)
{
    if (report == nullptr || length == nullptr || (buf == nullptr && cap > 0)) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (kind != ECUIO_UNLOCK_LINE_STATE && kind != ECUIO_UNLOCK_LINE_END) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    std::string s;
    try {
        s = kind == ECUIO_UNLOCK_LINE_STATE ? state(*report) : ending(*report);
        if (kind == ECUIO_UNLOCK_LINE_END && !s.empty()) {
            s = "ECU " + hex(report->rx_id, 1) + ": " + s;
        }
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    *length = s.size();
    if (buf == nullptr) {
        return ECUIO_OK;
    }
    if (cap <= s.size()) {
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    s.copy(buf, s.size());
    buf[s.size()] = '\0';
    return ECUIO_OK;
}

}
