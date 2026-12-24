#ifndef ECUIO_FLASH_VERIFY_H
#define ECUIO_FLASH_VERIFY_H

#include "operation/operation_plan.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ecuio_operation {

constexpr uint32_t kVerifyBlockMost = 4095;

enum class verify_stage : uint8_t { read, open, block, exit, done };

enum class verify_fault : uint8_t { none, differ, unread };

struct verify_read {
    const step* how = nullptr;
    uint64_t address = 0;
    uint64_t bytes = 0;
    const uint8_t* image = nullptr;
};

struct flash_verify {
    verify_read reads[ECUIO_PLUGIN_MAX_SECTORS] = {};
    uint32_t count = 0;
    uint32_t written = 0;
    uint32_t at = 0;
    verify_stage stage = verify_stage::done;
    uint64_t offset = 0;
    uint32_t block = 0;
    uint8_t counter = 0;
    verify_fault fault = verify_fault::none;
    uint64_t fault_at = 0;
};

inline const step* verify_step_for(const std::vector<plan>& ops,
                                   const plan& flash, uint64_t address,
                                   uint64_t bytes)
{
    for (const plan& q : ops) {
        if (q.has_flash || q.has_kernel || q.rx_id != flash.rx_id ||
            q.level != flash.level) {
            continue;
        }
        for (const step& s : q.steps) {
            if (s.session == ECUIO_STEP_SESSION_PROGRAMMING &&
                (s.kind == ECUIO_STEP_READ || s.kind == ECUIO_STEP_UPLOAD) &&
                address >= s.address && bytes <= s.bytes &&
                address - s.address <= s.bytes - bytes &&
                (s.kind == ECUIO_STEP_READ || s.dfi == 0)) {
                return &s;
            }
        }
    }
    return nullptr;
}

inline void verify_plan(flash_verify& v, const std::vector<plan>& ops,
                        const plan& flash, const sector* sectors,
                        const uint8_t* const* images, uint32_t n,
                        uint32_t written_before = 0)
{
    v = flash_verify{};
    v.written = written_before;
    for (uint32_t i = 0; i < n; ++i) {
        const step* home = nullptr;
        for (const step& s : flash.steps) {
            if (sectors[i].address >= s.address &&
                sectors[i].address - s.address < s.bytes) {
                home = &s;
            }
        }
        ++v.written;
        if (home == nullptr || home->dfi != 0) {
            continue;
        }
        const step* how =
            verify_step_for(ops, flash, sectors[i].address, sectors[i].bytes);
        if (how != nullptr) {
            v.reads[v.count++] = {how, sectors[i].address, sectors[i].bytes,
                                  images[i]};
        }
    }
}

inline bool verify_whole(const flash_verify& v)
{
    return v.written != 0 && v.count == v.written;
}

inline void verify_settle(flash_verify& v)
{
    v.offset = 0;
    v.stage = v.at == v.count                              ? verify_stage::done
              : v.reads[v.at].how->kind == ECUIO_STEP_READ ? verify_stage::read
                                                           : verify_stage::open;
}

inline void verify_begin(flash_verify& v)
{
    v.at = 0;
    v.fault = verify_fault::none;
    verify_settle(v);
}

inline uint32_t verify_want(const flash_verify& v)
{
    const verify_read& r = v.reads[v.at];
    const uint64_t most =
        v.stage == verify_stage::read ? r.how->chunk : v.block;
    const uint64_t left = r.bytes - v.offset;
    return static_cast<uint32_t>(left < most ? left : most);
}

inline uint8_t verify_service(const flash_verify& v)
{
    switch (v.stage) {
    case verify_stage::read:
        return 0x23;
    case verify_stage::open:
        return 0x35;
    case verify_stage::block:
        return 0x36;
    default:
        return 0x37;
    }
}

inline uint32_t verify_request(const flash_verify& v, uint8_t* out)
{
    uint8_t* at = out;
    *at++ = verify_service(v);
    if (v.stage == verify_stage::block) {
        *at++ = v.counter;
    }
    if (v.stage != verify_stage::read && v.stage != verify_stage::open) {
        return static_cast<uint32_t>(at - out);
    }
    const verify_read& r = v.reads[v.at];
    const bool read = v.stage == verify_stage::read;
    if (!read) {
        *at++ = r.how->dfi;
    }
    *at++ =
        static_cast<uint8_t>((r.how->size_bytes << 4) | r.how->address_bytes);
    at = put_be(at, r.address + (read ? v.offset : 0), r.how->address_bytes);
    at = put_be(at, read ? verify_want(v) : r.bytes, r.how->size_bytes);
    return static_cast<uint32_t>(at - out);
}

inline void verify_unread(flash_verify& v)
{
    v.fault = verify_fault::unread;
    v.fault_at = v.at < v.count ? v.reads[v.at].address + v.offset : 0;
    v.stage = verify_stage::done;
}

inline void verify_data(flash_verify& v, const uint8_t* d, uint32_t n)
{
    const verify_read& r = v.reads[v.at];
    const uint8_t* want = r.image + v.offset;
    for (uint32_t i = 0; i < n; ++i) {
        if (d[i] != want[i]) {
            v.fault = verify_fault::differ;
            v.fault_at = r.address + v.offset + i;
            v.stage = verify_stage::done;
            return;
        }
    }
    v.offset += n;
    ++v.counter;
    if (v.offset != r.bytes) {
        return;
    }
    if (v.stage == verify_stage::read) {
        ++v.at;
        verify_settle(v);
    } else {
        v.stage = verify_stage::exit;
    }
}

inline bool verify_opened(flash_verify& v, const uint8_t* d, size_t n)
{
    const size_t sized = n >= 2 ? d[1] >> 4 : 0;
    if (d[0] != 0x75 || sized < 1 || sized > 4 || n != 2 + sized) {
        return false;
    }
    uint64_t most = 0;
    for (size_t i = 0; i < sized; ++i) {
        most = most << 8 | d[2 + i];
    }
    if (most < 3 || most > kVerifyBlockMost) {
        return false;
    }
    v.block = static_cast<uint32_t>(most - 2);
    v.counter = 1;
    v.stage = verify_stage::block;
    return true;
}

inline void verify_taken(flash_verify& v, const uint8_t* d, size_t n)
{
    const uint32_t want = verify_want(v);
    switch (v.stage) {
    case verify_stage::read:
        if (n != 1u + want || d[0] != 0x63) {
            verify_unread(v);
            return;
        }
        verify_data(v, d + 1, want);
        return;
    case verify_stage::open:
        if (!verify_opened(v, d, n)) {
            verify_unread(v);
        }
        return;
    case verify_stage::block:
        if (n != 2u + want || d[0] != 0x76 || d[1] != v.counter) {
            verify_unread(v);
            return;
        }
        verify_data(v, d + 2, want);
        return;
    case verify_stage::exit:
        if (d[0] != 0x77) {
            verify_unread(v);
            return;
        }
        ++v.at;
        verify_settle(v);
        return;
    default:
        return;
    }
}

}

#endif
