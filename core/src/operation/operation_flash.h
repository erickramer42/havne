#ifndef ECUIO_OPERATION_FLASH_H
#define ECUIO_OPERATION_FLASH_H

#include "flash_verify.h"
#include "memory_map.h"
#include "operation_plan.h"
#include "request/request_talk.h"
#include "uds_ids.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ecuio_operation {

constexpr uint32_t kFlashWireMost = ECUIO_ENGINE_WRITE_MAX;
constexpr uint32_t kFlashPauseMs = 2000;
constexpr uint32_t kFlashPausesMost = 30;

struct gate_sector {
    uint64_t address = 0;
    uint64_t bytes = 0;
    uint8_t address_bytes = 0;
    uint8_t size_bytes = 0;
    uint8_t dfi = 0;
};

enum class gate_out : uint8_t { none, erase, open, block, exit, check };

struct flash_gate {
    const plan* p = nullptr;
    gate_sector allowed[ECUIO_PLUGIN_MAX_SECTORS] = {};
    uint32_t count = 0;
    gate_out out = gate_out::none;
    uint32_t out_sector = 0;
    uint32_t out_len = 0;
    uint8_t out_counter = 0;
    int32_t erased = -1;
    bool open = false;
    uint64_t acked = 0;
    uint64_t block_most = 0;
    uint8_t counter = 0;
    bool checked = false;
};

inline uint64_t gate_read(const uint8_t* at, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) {
        v = v << 8 | at[i];
    }
    return v;
}

inline bool gate_in_boot(const plan& p, uint64_t address, uint64_t bytes)
{
    for (const sector& b : p.writes.boot) {
        if (overlap(sector{address, bytes}, b)) {
            return true;
        }
    }
    return false;
}

inline bool flash_gate_begin(flash_gate& g, const plan& p, const sector* chosen,
                             uint32_t n)
{
    g = flash_gate{};
    g.p = &p;
    for (uint32_t i = 0; i < n && i < ECUIO_PLUGIN_MAX_SECTORS; ++i) {
        const sector& c = chosen[i];
        bool declared = false;
        for (const sector& d : p.writes.sectors) {
            declared =
                declared || (d.address == c.address && d.bytes == c.bytes);
        }
        const step* home = nullptr;
        for (const step& s : p.steps) {
            if (c.address >= s.address && c.address - s.address < s.bytes) {
                home = &s;
            }
        }
        if (!declared || home == nullptr || c.bytes == 0 ||
            c.address + (c.bytes - 1) > most_of(home->address_bytes) ||
            c.bytes > most_of(home->size_bytes) ||
            gate_in_boot(p, c.address, c.bytes) || !p.has_map ||
            !sector_in_map(p.memory, c.address, c.bytes)) {
            return false;
        }
        g.allowed[g.count++] = {c.address, c.bytes, home->address_bytes,
                                home->size_bytes, home->dfi};
    }
    return n <= ECUIO_PLUGIN_MAX_SECTORS;
}

inline int32_t gate_named(const flash_gate& g, const uint8_t* at, uint32_t n)
{
    const unsigned size_bytes = n < 1 ? 0 : at[0] >> 4;
    const unsigned address_bytes = n < 1 ? 0 : at[0] & 0x0Fu;
    if (n < 1 || n != 1u + address_bytes + size_bytes) {
        return -1;
    }
    const uint64_t address = gate_read(at + 1, address_bytes);
    const uint64_t bytes = gate_read(at + 1 + address_bytes, size_bytes);
    for (uint32_t i = 0; i < g.count; ++i) {
        const gate_sector& c = g.allowed[i];
        if (c.address == address && c.bytes == bytes &&
            c.address_bytes == address_bytes && c.size_bytes == size_bytes) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

inline int32_t gate_erased(const flash_gate& g, const uint8_t* at, uint32_t n)
{
    if (g.p->memory.erase_alfid) {
        return gate_named(g, at, n);
    }
    for (uint32_t i = 0; i < g.count; ++i) {
        const gate_sector& c = g.allowed[i];
        if (n == 0u + c.address_bytes + c.size_bytes &&
            gate_read(at, c.address_bytes) == c.address &&
            gate_read(at + c.address_bytes, c.size_bytes) == c.bytes) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

inline bool gate_routine(const flash_gate& g, const uint8_t* pdu, uint32_t len,
                         uint16_t id)
{
    return len >= 4 && pdu[0] == 0x31 && pdu[1] == 0x01 &&
           pdu[2] == static_cast<uint8_t>(id >> 8) &&
           pdu[3] == static_cast<uint8_t>(id) && g.p != nullptr;
}

inline bool gate_resend(const flash_gate& g, gate_out kind, uint32_t sector,
                        uint32_t len, uint8_t counter)
{
    return g.out == kind && g.out_sector == sector && g.out_len == len &&
           g.out_counter == counter;
}

inline bool gate_mark(flash_gate& g, gate_out kind, uint32_t sector,
                      uint32_t len = 0, uint8_t counter = 0)
{
    if (g.out != gate_out::none &&
        !gate_resend(g, kind, sector, len, counter)) {
        return false;
    }
    g.out = kind;
    g.out_sector = sector;
    g.out_len = len;
    g.out_counter = counter;
    return true;
}

inline bool gate_read_back(const flash_gate& g, const uint8_t* pdu,
                           uint32_t len)
{
    if (pdu[0] == 0x36 || pdu[0] == 0x37) {
        return len == (pdu[0] == 0x36 ? 2u : 1u);
    }
    const bool upload = pdu[0] == 0x35;
    const uint32_t head = upload ? 3 : 2;
    if ((!upload && pdu[0] != 0x23) || len < head || (upload && pdu[1] != 0)) {
        return false;
    }
    const unsigned size_bytes = pdu[head - 1] >> 4;
    const unsigned address_bytes = pdu[head - 1] & 0x0Fu;
    if (address_bytes < 1 || address_bytes > 4 || size_bytes < 1 ||
        size_bytes > 4 || len != head + address_bytes + size_bytes) {
        return false;
    }
    const uint64_t address = gate_read(pdu + head, address_bytes);
    const uint64_t bytes = gate_read(pdu + head + address_bytes, size_bytes);
    for (uint32_t i = 0; i < g.count; ++i) {
        const gate_sector& c = g.allowed[i];
        if (bytes != 0 && address >= c.address && bytes <= c.bytes &&
            address - c.address <= c.bytes - bytes) {
            return true;
        }
    }
    return false;
}

inline bool flash_gate_pass(flash_gate& g, const uint8_t* pdu, uint32_t len)
{
    if (g.p == nullptr || len < 1) {
        return false;
    }
    if (g.checked) {
        return gate_read_back(g, pdu, len);
    }
    const flash& f = g.p->writes;
    if (gate_routine(g, pdu, len, f.erase)) {
        const int32_t at = gate_erased(g, pdu + 4, len - 4);
        return at >= 0 && !g.open &&
               gate_mark(g, gate_out::erase, static_cast<uint32_t>(at));
    }
    if (gate_routine(g, pdu, len, f.check)) {
        return len == 4 && !g.open && gate_mark(g, gate_out::check, 0);
    }
    switch (pdu[0]) {
    case 0x34: {
        const int32_t at = len >= 2 ? gate_named(g, pdu + 2, len - 2) : -1;
        return at >= 0 && at == g.erased && !g.open &&
               pdu[1] == g.allowed[at].dfi &&
               gate_mark(g, gate_out::open, static_cast<uint32_t>(at));
    }
    case 0x36: {
        const uint32_t data = len >= 2 ? len - 2 : 0;
        return g.open && data >= 1 && pdu[1] == g.counter &&
               data + 2u <= g.block_most &&
               g.acked + data <= g.allowed[g.erased].bytes &&
               gate_mark(g, gate_out::block, static_cast<uint32_t>(g.erased),
                         data, pdu[1]);
    }
    case 0x37:
        return len == 1 && g.open && g.acked == g.allowed[g.erased].bytes &&
               gate_mark(g, gate_out::exit, static_cast<uint32_t>(g.erased));
    default:
        return false;
    }
}

inline void flash_gate_answered(flash_gate& g, const uint8_t* d, size_t n)
{
    if (g.out == gate_out::none || n < 1) {
        return;
    }
    const gate_out was = g.out;
    switch (was) {
    case gate_out::erase:
        if (n < 4 || d[0] != 0x71 || d[1] != 0x01 ||
            d[2] != static_cast<uint8_t>(g.p->writes.erase >> 8) ||
            d[3] != static_cast<uint8_t>(g.p->writes.erase)) {
            return;
        }
        g.erased = static_cast<int32_t>(g.out_sector);
        break;
    case gate_out::open: {
        const unsigned sized = n >= 2 ? d[1] >> 4 : 0;
        if (d[0] != 0x74 || sized < 1 || sized > 4 || n != 2u + sized) {
            return;
        }
        g.block_most = gate_read(d + 2, sized);
        g.open = true;
        g.acked = 0;
        g.counter = 1;
        break;
    }
    case gate_out::block:
        if (n != 2 || d[0] != 0x76 || d[1] != g.out_counter) {
            return;
        }
        g.acked += g.out_len;
        ++g.counter;
        break;
    case gate_out::exit:
        if (d[0] != 0x77) {
            return;
        }
        g.open = false;
        g.erased = -1;
        break;
    default:
        if (d[0] != 0x71) {
            return;
        }
        g.checked = was == gate_out::check;
        break;
    }
    g.out = gate_out::none;
}

enum class flash_stage : uint8_t {
    erase,
    open,
    block,
    exit,
    check,
    read_back,
    done
};

enum class flash_end : uint8_t {
    none,
    written,
    refused,
    no_answer,
    bad_reply,
    canceled,
    check_failed,
    file,      /* the journal couldn't be written before the floor */
    link_lost, /* a request couldn't be handed to the adapter */
    outside_plan,
    read_back,
};

enum class flash_action : uint8_t {
    send,
    journal, /* flush the journal, then journaled() */
    pause,   /* wait kFlashPauseMs, then next() */
    done,
};

struct flash_sector {
    uint32_t step = 0;
    uint64_t address = 0;
    uint64_t bytes = 0;
    uint64_t offset = 0; /* into its step's image */
    uint64_t flat = 0;   /* into the images end to end */
};

struct flash_run {
    const plan* p = nullptr;
    flash_stage at = flash_stage::erase;
    flash_end result = flash_end::none;
    uint8_t nrc = 0;
    bool floor = false;
    bool asked = false;
    bool erase_sent = false;
    bool canceled = false;
    bool open = false;
    bool journal_due = true;
    bool resent = false;
    bool paused = false;
    uint32_t pauses = 0;
    uint32_t wire_max = 0;
    uint32_t block = 0;
    uint8_t counter = 0;
    uint32_t chosen = 0;
    uint32_t sector = 0;
    uint64_t sent = 0;
    uint64_t written = 0;
    uint32_t done_sectors = 0;
    const uint8_t* source =
        nullptr; /* the images end to end; else the plan's */
    flash_sector sectors[ECUIO_PLUGIN_MAX_SECTORS] = {};
    flash_gate gate;
    flash_verify v;
    bool verified = false;
    bool erased = false;
    bool wrote = false;
    bool journal_named_none = false;
    bool plan_imageless = false;
};

/* Where a sector lies among the plan's images, laid end to end */
inline bool flash_locate(const plan& p, const sector& c, flash_sector* out,
                         uint64_t* flat)
{
    uint64_t base = 0;
    for (uint32_t i = 0; i < p.steps.size(); ++i) {
        const step& s = p.steps[i];
        if (c.address >= s.address && c.address - s.address < s.bytes) {
            out->step = i;
            out->address = c.address;
            out->bytes = c.bytes;
            out->offset = c.address - s.address;
            out->flat = base + out->offset;
            *flat = out->flat;
            return true;
        }
        base += s.bytes;
    }
    return false;
}

inline const uint8_t* flash_image(const plan& p, const uint8_t* source,
                                  const flash_sector& f)
{
    return source != nullptr ? source + f.flat
                             : p.steps[f.step].blob.data() + f.offset;
}

/* The sectors to write: every one of the plan's that its images hold */
inline uint32_t flash_select(const plan& p, flash_sector* out)
{
    uint32_t n = 0;
    for (const sector& c : p.writes.sectors) {
        flash_sector f;
        uint64_t flat = 0;
        if (flash_locate(p, c, &f, &flat)) {
            out[n++] = f;
        }
    }
    return n;
}

inline void flash_stop(flash_run& r, flash_end e, uint8_t nrc = 0)
{
    r.at = flash_stage::done;
    r.result = e;
    r.nrc = nrc;
    r.asked = false;
}

inline void flash_gated(flash_run& r, const plan& p)
{
    sector list[ECUIO_PLUGIN_MAX_SECTORS];
    for (uint32_t i = 0; i < r.chosen; ++i) {
        list[i] = sector{r.sectors[i].address, r.sectors[i].bytes};
    }
    if (!flash_gate_begin(r.gate, p, list, r.chosen)) {
        flash_stop(r, flash_end::outside_plan);
    }
}

inline void flash_begin(flash_run& r, const plan& p, uint32_t wire_max,
                        const uint8_t* source = nullptr)
{
    r = flash_run{};
    r.p = &p;
    r.source = source;
    r.wire_max = wire_max < kFlashWireMost ? wire_max : kFlashWireMost;
    r.chosen = flash_select(p, r.sectors);
    r.at = r.chosen == 0 ? flash_stage::check : flash_stage::erase;
    flash_gated(r, p);
}

inline void flash_begin_from(flash_run& r, const plan& p, uint32_t wire_max,
                             const std::vector<sector>& list,
                             const uint8_t* source = nullptr)
{
    r = flash_run{};
    r.p = &p;
    r.source = source;
    r.wire_max = wire_max < kFlashWireMost ? wire_max : kFlashWireMost;
    bool placed = !list.empty() && list.size() <= ECUIO_PLUGIN_MAX_SECTORS;
    for (const sector& c : list) {
        uint64_t flat = 0;
        if (r.chosen < ECUIO_PLUGIN_MAX_SECTORS &&
            flash_locate(p, c, &r.sectors[r.chosen], &flat)) {
            ++r.chosen;
        } else {
            placed = false;
        }
    }
    r.at = r.chosen == 0 ? flash_stage::check : flash_stage::erase;
    flash_gated(r, p);
    if (!placed) {
        flash_stop(r, flash_end::outside_plan);
    }
    r.journal_named_none = list.empty();
    r.plan_imageless = restore_only(p);
}

inline const char* flash_unsent_words(const flash_run& r)
{
    if (r.journal_named_none && r.plan_imageless) {
        return "the journal names no sector to recover: flash a file of "
               "your own over it with this plan to write every sector; "
               "nothing was sent";
    }
    return r.journal_named_none
               ? "the journal names no sector to recover: flash the plan's "
                 "image over it to write every sector; nothing was sent"
               : "a sector the run would write isn't its plan's, or its "
                 "memory map doesn't allow it: nothing was sent";
}

inline uint32_t flash_block_bytes(const flash_run& r)
{
    const uint64_t left = r.sectors[r.sector].bytes - r.sent;
    return static_cast<uint32_t>(left < r.block ? left : r.block);
}

inline uint8_t flash_service(const flash_run& r)
{
    switch (r.at) {
    case flash_stage::read_back:
        return verify_service(r.v);
    case flash_stage::open:
        return 0x34;
    case flash_stage::block:
        return 0x36;
    case flash_stage::exit:
        return 0x37;
    default:
        return 0x31;
    }
}

/* out holds kFlashWireMost bytes */
inline uint32_t flash_request(const flash_run& r, uint8_t* out)
{
    if (r.at == flash_stage::read_back) {
        return verify_request(r.v, out);
    }
    uint8_t* at = out;
    *at++ = flash_service(r);
    if (r.at == flash_stage::block) {
        const flash_sector& c = r.sectors[r.sector];
        const uint32_t n = flash_block_bytes(r);
        *at++ = r.counter;
        std::memcpy(at, flash_image(*r.p, r.source, c) + r.sent, n);
        return static_cast<uint32_t>(at - out) + n;
    }
    if (r.at == flash_stage::exit) {
        return 1;
    }
    const bool check = r.at == flash_stage::check;
    if (r.at != flash_stage::open) {
        const uint16_t id = check ? r.p->writes.check : r.p->writes.erase;
        *at++ = 0x01;
        *at++ = static_cast<uint8_t>(id >> 8);
        *at++ = static_cast<uint8_t>(id);
    } else {
        *at++ = r.p->steps[r.sectors[r.sector].step].dfi;
    }
    if (check) {
        return static_cast<uint32_t>(at - out);
    }
    const flash_sector& c = r.sectors[r.sector];
    const step& s = r.p->steps[c.step];
    if (r.at == flash_stage::open || r.p->memory.erase_alfid) {
        *at++ = static_cast<uint8_t>((s.size_bytes << 4) | s.address_bytes);
    }
    at = put_be(at, c.address, s.address_bytes);
    at = put_be(at, c.bytes, s.size_bytes);
    return static_cast<uint32_t>(at - out);
}

/* What to do now; call it only while no request is out */
inline flash_action flash_next(flash_run& r, uint8_t* out, uint32_t* len)
{
    *len = 0;
    if (r.at == flash_stage::done) {
        return flash_action::done;
    }
    if (r.journal_due && (r.at == flash_stage::erase || r.floor)) {
        return flash_action::journal;
    }
    if (r.paused) {
        r.paused = false;
        return flash_action::pause;
    }
    *len = flash_request(r, out);
    r.asked = true;
    return flash_action::send;
}

/* The journal holds what the run is about to do */
inline void flash_journaled(flash_run& r)
{
    r.journal_due = false;
}

/* A 74's maxNumberOfBlockLength counts the 36 and its counter */
inline bool flash_opened(flash_run& r, const uint8_t* d, size_t n)
{
    const size_t sized = n >= 2 ? d[1] >> 4 : 0;
    if (d[0] != 0x74 || sized < 1 || sized > 4 || n != 2 + sized) {
        return false;
    }
    uint64_t most = 0;
    for (size_t i = 0; i < sized; ++i) {
        most = most << 8 | d[2 + i];
    }
    if (most > r.wire_max) {
        most = r.wire_max;
    }
    if (most < 3) {
        return false;
    }
    r.block = static_cast<uint32_t>(most - 2);
    r.counter = 1;
    r.sent = 0;
    r.open = true;
    r.at = flash_stage::block;
    return true;
}

inline bool flash_routine_echo(const flash_run& r, const uint8_t* d, size_t n,
                               uint16_t id)
{
    return n >= 4 && d[0] == 0x71 && d[1] == 0x01 &&
           d[2] == static_cast<uint8_t>(id >> 8) &&
           d[3] == static_cast<uint8_t>(id) && r.p != nullptr;
}

inline void flash_checked(flash_run& r, const uint8_t* d, size_t n)
{
    const std::vector<uint8_t>& pass = r.p->writes.pass;
    if (!flash_routine_echo(r, d, n, r.p->writes.check)) {
        flash_stop(r, flash_end::bad_reply);
        return;
    }
    const bool passed = n >= 4 + pass.size() &&
                        std::memcmp(d + 4, pass.data(), pass.size()) == 0;
    if (passed && r.v.count != 0) {
        verify_begin(r.v);
        r.at = flash_stage::read_back;
        return;
    }
    flash_stop(r, passed ? flash_end::written : flash_end::check_failed);
}

inline void flash_read_back_plan(flash_run& r, const std::vector<plan>& ops,
                                 uint32_t written_before = 0)
{
    sector list[ECUIO_PLUGIN_MAX_SECTORS];
    const uint8_t* images[ECUIO_PLUGIN_MAX_SECTORS];
    for (uint32_t i = 0; i < r.chosen; ++i) {
        list[i] = sector{r.sectors[i].address, r.sectors[i].bytes};
        images[i] = flash_image(*r.p, r.source, r.sectors[i]);
    }
    verify_plan(r.v, ops, *r.p, list, images, r.chosen, written_before);
}

inline void flash_read_back_taken(flash_run& r, const uint8_t* d, size_t n)
{
    verify_taken(r.v, d, n);
    if (r.v.stage != verify_stage::done) {
        return;
    }
    if (r.v.fault != verify_fault::none) {
        flash_stop(r, flash_end::read_back);
        return;
    }
    r.verified = verify_whole(r.v);
    flash_stop(r, flash_end::written);
}

inline void flash_unread(flash_run& r, uint8_t nrc)
{
    verify_unread(r.v);
    flash_stop(r, flash_end::read_back, nrc);
}

inline void flash_block_taken(flash_run& r)
{
    const uint32_t n = flash_block_bytes(r);
    r.sent += n;
    r.written += n;
    r.wrote = true;
    ++r.counter;
    r.resent = false;
    r.pauses = 0;
    if (r.sent == r.sectors[r.sector].bytes) {
        r.at = flash_stage::exit;
    }
}

inline void flash_positive(flash_run& r, const uint8_t* d, size_t n)
{
    switch (r.at) {
    case flash_stage::erase:
        if (!flash_routine_echo(r, d, n, r.p->writes.erase)) {
            flash_stop(r, flash_end::bad_reply);
            return;
        }
        r.erased = true;
        r.at = flash_stage::open;
        return;
    case flash_stage::open:
        if (!flash_opened(r, d, n)) {
            flash_stop(r, flash_end::bad_reply);
        }
        return;
    case flash_stage::block:
        if (n != 2 || d[0] != 0x76 || d[1] != r.counter) {
            flash_stop(r, flash_end::bad_reply);
            return;
        }
        flash_block_taken(r);
        return;
    case flash_stage::exit:
        if (d[0] != 0x77) {
            flash_stop(r, flash_end::bad_reply);
            return;
        }
        r.open = false;
        ++r.done_sectors;
        r.journal_due = true;
        r.at = ++r.sector < r.chosen ? flash_stage::erase : flash_stage::check;
        return;
    case flash_stage::read_back:
        flash_read_back_taken(r, d, n);
        return;
    default:
        flash_checked(r, d, n);
        return;
    }
}

/* A refused 36: 73 sends the block once more, 92 and 93 wait and send it
 * again up to kFlashPausesMost times; any other code ends the run */
inline void flash_refused_block(flash_run& r, uint8_t nrc)
{
    if (nrc == 0x73 && !r.resent) {
        r.resent = true;
        return;
    }
    if ((nrc == 0x92 || nrc == 0x93) && r.pauses < kFlashPausesMost) {
        ++r.pauses;
        r.paused = true;
        return;
    }
    flash_stop(r, flash_end::refused, nrc);
}

inline bool flash_moves_floor(const flash_run& r)
{
    return r.at == flash_stage::erase || r.at == flash_stage::open;
}

inline bool flash_erase_out(const flash_run& r)
{
    return r.floor || r.erase_sent;
}

inline const char* flash_checked_words(const flash_run& r)
{
    return r.verified        ? " and checked"
           : r.v.count != 0 ? ", partly read back"
                            : ", not read back";
}

inline void flash_refused(flash_run& r, uint8_t nrc)
{
    r.asked = false;
    if (r.at == flash_stage::block && r.floor) {
        flash_refused_block(r, nrc);
    } else if (r.at == flash_stage::read_back) {
        flash_unread(r, nrc);
    } else {
        flash_stop(r, flash_end::refused, nrc);
    }
    if (r.canceled && r.at != flash_stage::done) {
        flash_stop(r, flash_end::canceled);
    }
}

inline void flash_reply(flash_run& r, const uint8_t* d, size_t n)
{
    if (!r.asked) {
        return;
    }
    const uint8_t sid = flash_service(r);
    if (uds_pending_for(sid, d, n)) {
        r.floor = r.floor || flash_moves_floor(r);
        return;
    }
    if (uds_negative_for(sid, d, n)) {
        flash_refused(r, d[2]);
        return;
    }
    r.asked = false;
    r.floor = r.floor || flash_moves_floor(r);
    if (n == 0 && r.at == flash_stage::read_back) {
        flash_unread(r, 0);
        return;
    }
    if (n == 0) {
        flash_stop(r, flash_end::bad_reply);
        return;
    }
    flash_gate_answered(r.gate, d, n);
    flash_positive(r, d, n);
    if (r.canceled && r.at != flash_stage::done) {
        flash_stop(r, flash_end::canceled);
    }
}

inline void flash_busy_refused(flash_run& r)
{
    if (r.asked) {
        flash_refused(r, ECUIO_NRC_BUSY_REPEAT_REQUEST);
    }
}

/* No answer came: one that may have reached the module moves the floor */
inline void flash_silence(flash_run& r)
{
    if (!r.asked) {
        return;
    }
    r.asked = false;
    r.floor = r.floor || flash_moves_floor(r);
    if (r.at == flash_stage::read_back && !r.canceled) {
        flash_unread(r, 0);
        return;
    }
    flash_stop(r, r.canceled ? flash_end::canceled : flash_end::no_answer);
}

inline bool flash_send_ok(flash_run& r, const uint8_t* pdu, uint32_t len)
{
    if (flash_gate_pass(r.gate, pdu, len)) {
        return true;
    }
    flash_stop(r, flash_end::outside_plan);
    return false;
}

inline void flash_cancel(flash_run& r)
{
    if (r.at == flash_stage::done) {
        return;
    }
    if (r.asked) {
        r.canceled = true;
    } else {
        flash_stop(r, flash_end::canceled);
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_FLASH_H */
