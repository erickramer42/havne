#include "memory_gate.h"
#include "operation/operation_flash.h"
#include "operation/operation_kernel_read.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

namespace {

using namespace ecuio_operation;
using bytes = std::vector<uint8_t>;

constexpr int kStepsMost = 1000000;
constexpr int kPendingMost = 8;
constexpr uint64_t kBase = 0x80000;
constexpr uint64_t kStepGap = 0x40000;
constexpr uint64_t kBootBytes = 0x1000;
constexpr uint16_t kErase = 0xFF00;
constexpr uint16_t kCheck = 0xFF01;
constexpr uint64_t kRam = 0xF00000;
constexpr uint64_t kRamBytes = 0x4000;
constexpr uint16_t kStart = 0x0301;

void check(bool ok)
{
    if (!ok) {
        abort();
    }
}

struct reader {
    const uint8_t* p = nullptr;
    size_t n = 0;
    uint8_t byte()
    {
        if (n == 0) {
            return 0;
        }
        --n;
        return *p++;
    }
    uint32_t pair(uint8_t mask)
    {
        const uint32_t low = byte();
        return low | static_cast<uint32_t>(byte() & mask) << 8;
    }
};

uint8_t image_at(uint64_t flat, bool copy)
{
    return static_cast<uint8_t>(flat * (copy ? 29 : 13) + (flat >> 8) + 5);
}

enum class start : uint8_t { fresh, listed };

struct setup {
    plan p;
    start how = start::fresh;
    bool copy = false;
    uint32_t wire = 0;
    uint16_t block_named = 0;
    uint8_t mask = 0;
    bytes source;
    std::vector<sector> list;
};

bool plan_from(reader& in, setup& u)
{
    const uint8_t shape = in.byte();
    const uint32_t steps = 1 + (shape & 1u);
    const uint32_t per = 1 + ((shape >> 1) & 3u);
    const uint64_t sector_bytes = 1 + in.pair(0x0F);
    const uint8_t sizes = in.byte();
    u.wire = in.pair(0x0F);
    u.block_named = static_cast<uint16_t>(in.pair(0x0F));
    u.mask = in.byte();
    u.copy = (shape & 0x20) != 0;
    u.how = ((shape >> 6) & 3u) == 2 ? start::listed : start::fresh;
    plan& p = u.p;
    p.kind = ECUIO_OPERATION_KIND_FLASH;
    p.has_flash = true;
    p.leave = ECUIO_OPERATION_LEAVE_RESET;
    p.writes.erase = kErase;
    p.writes.check = kCheck;
    p.writes.boot.push_back({kBase - kBootBytes, kBootBytes});
    p.has_map = true;
    p.memory.id = "fuzz-map";
    p.memory.did = 0xD220;
    p.memory.values.push_back({0xA5});
    p.memory.erases.push_back(kErase);
    p.memory.ranges.push_back(
        {ECUIO_MEMORY_BOOT, kBase - kBootBytes, kBootBytes, 0, ""});
    ecuio_operation::ident hardware;
    hardware.did = p.memory.did;
    hardware.values = p.memory.values;
    p.idents.push_back(hardware);
    for (uint32_t k = 0; k <= (sizes & 3u); ++k) {
        p.writes.pass.push_back(static_cast<uint8_t>(0xA5 ^ k));
    }
    uint64_t flat = 0;
    for (uint32_t i = 0; i < steps; ++i) {
        step s;
        s.kind = ECUIO_STEP_DOWNLOAD;
        s.session = ECUIO_STEP_SESSION_PROGRAMMING;
        s.address = kBase + kStepGap * i;
        s.address_bytes = (shape & 0x10) != 0 ? 3 : 4;
        s.size_bytes = static_cast<uint8_t>(1 + ((sizes >> 2) & 3u));
        s.dfi = (shape & 0x08) != 0 && i == 0 ? 0x11 : 0x00;
        s.name = i == 0 ? "code" : "data";
        s.bytes = per * sector_bytes;
        s.blob.resize(s.bytes);
        for (uint64_t k = 0; k < s.bytes; ++k) {
            s.blob[k] = image_at(flat + k, false);
        }
        for (uint32_t k = 0; k < per; ++k) {
            p.writes.sectors.push_back(
                {s.address + k * sector_bytes, sector_bytes});
        }
        p.memory.ranges.push_back(
            {ECUIO_MEMORY_FLASH, s.address, s.bytes, sector_bytes, ""});
        flat += s.bytes;
        p.steps.push_back(std::move(s));
    }
    if ((sizes & 0x10) != 0) {
        p.has_kernel = true;
        kernel& k = p.helper;
        k.ram_address = kRam;
        k.ram_bytes = kRamBytes;
        k.address = kRam;
        k.starts = {kStart};
        k.routine = kStart;
        k.blob.assign(1 + (sizes >> 5) * 97u, 0x5A);
        p.memory.ranges.push_back({ECUIO_MEMORY_RAM, kRam, kRamBytes, 0, ""});
    }
    if (flash_fault(p) != nullptr || map_fault(p.memory) != nullptr ||
        plan_map_fault(p) != nullptr ||
        (p.has_kernel && kernel_fault(p) != nullptr)) {
        return false;
    }
    if (u.copy) {
        u.source.resize(flat);
        for (uint64_t k = 0; k < flat; ++k) {
            u.source[k] = image_at(k, true);
        }
    }
    for (size_t c = 0; c < p.writes.sectors.size(); ++c) {
        if ((u.mask >> c) & 1u) {
            u.list.push_back(p.writes.sectors[c]);
        }
    }
    return true;
}

std::vector<flash_sector> expected(const setup& u)
{
    std::vector<flash_sector> out;
    uint64_t flat = 0;
    for (size_t i = 0; i < u.p.steps.size(); ++i) {
        const step& s = u.p.steps[i];
        for (const sector& c : u.p.writes.sectors) {
            if (c.address < s.address || c.address >= s.address + s.bytes) {
                continue;
            }
            flash_sector f;
            f.step = static_cast<uint32_t>(i);
            f.address = c.address;
            f.bytes = c.bytes;
            f.offset = c.address - s.address;
            f.flat = flat + f.offset;
            const size_t index =
                static_cast<size_t>(&c - u.p.writes.sectors.data());
            const bool differs = ((u.mask >> index) & 1u) != 0;
            if (u.how != start::listed || differs) {
                out.push_back(f);
            }
        }
        flat += s.bytes;
    }
    return out;
}

void put(bytes& q, uint64_t v, unsigned n)
{
    for (unsigned i = n; i > 0; --i) {
        q.push_back(static_cast<uint8_t>(v >> (8 * (i - 1))));
    }
}

struct model {
    const setup* u = nullptr;
    std::vector<flash_sector> chosen;
    flash_stage at = flash_stage::erase;
    flash_end end = flash_end::none;
    uint8_t nrc = 0;
    size_t k = 0;
    bool floor = false;
    bool journal_owed = true;
    bool pause_owed = false;
    bool resent = false;
    bool cancel = false;
    bool cancel_out = false;
    uint32_t pauses = 0;
    uint32_t block = 0;
    uint8_t counter = 0;
    uint64_t sent = 0;
    uint64_t written = 0;
    uint32_t done_sectors = 0;
    bytes last;

    uint32_t wire() const { return (std::min)(u->wire, kFlashWireMost); }

    uint8_t sid() const
    {
        return at == flash_stage::open    ? 0x34
               : at == flash_stage::block ? 0x36
               : at == flash_stage::exit  ? 0x37
                                          : 0x31;
    }

    uint8_t image(uint64_t offset) const
    {
        const flash_sector& f = chosen[k];
        return u->copy ? u->source[f.flat + offset]
                       : u->p.steps[f.step].blob[f.offset + offset];
    }

    bytes ranged(uint8_t head) const
    {
        const flash_sector& f = chosen[k];
        const step& s = u->p.steps[f.step];
        bytes q = {head};
        q.push_back(
            static_cast<uint8_t>((s.size_bytes << 4) | s.address_bytes));
        put(q, f.address, s.address_bytes);
        put(q, f.bytes, s.size_bytes);
        return q;
    }

    void stop(flash_end e, uint8_t code = 0)
    {
        at = flash_stage::done;
        end = e;
        nrc = code;
    }

    void journal()
    {
        check(journal_owed && (at == flash_stage::erase || floor) &&
              at != flash_stage::done);
        journal_owed = false;
    }

    bytes judge(const bytes& q)
    {
        check(at != flash_stage::done && !pause_owed);
        check(!journal_owed || (at != flash_stage::erase && !floor));
        last = q;
        if (at == flash_stage::erase) {
            bytes want = {0x31, 0x01, kErase >> 8, kErase & 0xFF};
            const bytes tail = ranged(0);
            want.insert(want.end(), tail.begin() + 1, tail.end());
            check(q == want);
            return {0x71, 0x01, kErase >> 8, kErase & 0xFF};
        }
        if (at == flash_stage::open) {
            bytes want = ranged(0x34);
            want.insert(want.begin() + 1, u->p.steps[chosen[k].step].dfi);
            check(q == want);
            return {0x74, 0x20, static_cast<uint8_t>(u->block_named >> 8),
                    static_cast<uint8_t>(u->block_named)};
        }
        if (at == flash_stage::block) {
            const uint64_t left = chosen[k].bytes - sent;
            const uint64_t n = (std::min)(left, uint64_t{block});
            check(q.size() == 2 + n && q.size() <= wire() && q[0] == 0x36 &&
                  q[1] == counter && n >= 1);
            for (uint64_t i = 0; i < n; ++i) {
                check(q[2 + i] == image(sent + i));
            }
            return {0x76, counter};
        }
        if (at == flash_stage::exit) {
            check(q == bytes{0x37});
            return {0x77};
        }
        check(q == bytes{0x31, 0x01, kCheck >> 8, kCheck & 0xFF});
        bytes right = q;
        right[0] = 0x71;
        right.insert(right.end(), u->p.writes.pass.begin(),
                     u->p.writes.pass.end());
        return right;
    }

    bool echoes(const bytes& d, uint16_t id) const
    {
        return d.size() >= 4 && d[0] == 0x71 && d[1] == 0x01 &&
               d[2] == (id >> 8) && d[3] == (id & 0xFF);
    }

    void opened(const bytes& d)
    {
        const size_t sized = d.size() >= 2 ? d[1] >> 4 : 0;
        uint64_t most = 0;
        for (size_t i = 0; i < sized && 2 + i < d.size(); ++i) {
            most = most << 8 | d[2 + i];
        }
        most = (std::min)(most, uint64_t{wire()});
        if (d[0] != 0x74 || sized < 1 || sized > 4 || d.size() != 2 + sized ||
            most < 3) {
            stop(flash_end::bad_reply);
            return;
        }
        block = static_cast<uint32_t>(most - 2);
        counter = 1;
        sent = 0;
        at = flash_stage::block;
    }

    void positive(const bytes& d)
    {
        switch (at) {
        case flash_stage::erase:
            if (!echoes(d, kErase)) {
                stop(flash_end::bad_reply);
                return;
            }
            at = flash_stage::open;
            return;
        case flash_stage::open:
            opened(d);
            return;
        case flash_stage::block: {
            if (d.size() != 2 || d[0] != 0x76 || d[1] != counter) {
                stop(flash_end::bad_reply);
                return;
            }
            const uint64_t n =
                (std::min)(chosen[k].bytes - sent, uint64_t{block});
            sent += n;
            written += n;
            ++counter;
            resent = false;
            pauses = 0;
            at = sent == chosen[k].bytes ? flash_stage::exit : at;
            return;
        }
        case flash_stage::exit:
            if (d[0] != 0x77) {
                stop(flash_end::bad_reply);
                return;
            }
            ++done_sectors;
            journal_owed = true;
            at = ++k < chosen.size() ? flash_stage::erase : flash_stage::check;
            return;
        default:
            if (!echoes(d, kCheck)) {
                stop(flash_end::bad_reply);
                return;
            }
            stop(d.size() >= 4 + u->p.writes.pass.size() &&
                         std::equal(u->p.writes.pass.begin(),
                                    u->p.writes.pass.end(), d.begin() + 4)
                     ? flash_end::written
                     : flash_end::check_failed);
            return;
        }
    }

    void refused(uint8_t code)
    {
        if (at == flash_stage::block && floor && code == 0x73 && !resent) {
            resent = true;
            return;
        }
        if (at == flash_stage::block && floor &&
            (code == 0x92 || code == 0x93) && pauses < kFlashPausesMost) {
            ++pauses;
            pause_owed = true;
            return;
        }
        stop(flash_end::refused, code);
    }

    bool moves() const
    {
        return at == flash_stage::erase || at == flash_stage::open;
    }

    bool answer(const bytes& d)
    {
        const bool negative = d.size() == 3 && d[0] == 0x7F && d[1] == sid();
        if (negative && d[2] == 0x78) {
            floor = floor || moves();
            return false;
        }
        if (d.empty()) {
            floor = floor || moves();
            stop(flash_end::bad_reply);
            return true;
        }
        if (!negative) {
            floor = floor || moves();
            positive(d);
        } else {
            refused(d[2]);
        }
        if (cancel_out && at != flash_stage::done) {
            stop(flash_end::canceled);
        }
        return true;
    }

    void silence()
    {
        floor = floor || moves();
        stop(cancel_out ? flash_end::canceled : flash_end::no_answer);
    }
};

bool scripted(reader& in, uint8_t sid, bytes* answer)
{
    const uint8_t op = in.byte();
    switch (op % 8) {
    case 3:
        return false;
    case 4: {
        static const uint8_t kCodes[] = {0x78, 0x73, 0x92, 0x93};
        const uint8_t c = in.byte();
        *answer = {0x7F, sid, (c & 0xC0) == 0x40 ? kCodes[c & 3] : c};
        return true;
    }
    case 5:
        answer->back() ^= static_cast<uint8_t>(1u << (op >> 5));
        return true;
    case 6:
        if ((op & 0x80) != 0) {
            answer->push_back(0x00);
        } else {
            answer->pop_back();
        }
        return true;
    case 7:
        answer->clear();
        for (unsigned i = in.byte() % 8u; i > 0; --i) {
            answer->push_back(in.byte());
        }
        return true;
    default:
        return true;
    }
}

void agree(const flash_run& r, const model& m)
{
    check(r.at == m.at && r.result == m.end && r.floor == m.floor &&
          r.done_sectors == m.done_sectors && r.written == m.written &&
          r.journal_due == m.journal_owed);
    check(m.end != flash_end::refused || r.nrc == m.nrc);
}

void exchange(reader& in, flash_run& r, model& m, const bytes& q,
              uint8_t control)
{
    const bytes right = m.judge(q);
    if (control == 0xFE) {
        m.cancel = m.cancel_out = true;
        flash_cancel(r);
    }
    for (int waits = 0;; ++waits) {
        bytes answer = right;
        if (waits >= kPendingMost || !scripted(in, q[0], &answer)) {
            const bool floor = r.floor;
            flash_silence(r);
            m.silence();
            check(!floor || r.floor);
            return;
        }
        const bool floor = r.floor;
        flash_reply(r, answer.data(), answer.size());
        check(!floor || r.floor);
        const bool settled = m.answer(answer);
        check(r.asked != settled);
        if (settled) {
            return;
        }
    }
}

bool helper_ran(reader& in, const setup& u)
{
    const kernel& k = u.p.helper;
    helper_run h;
    helper_gate g;
    uint8_t q[kWireMost];
    for (int steps = 0; steps < kStepsMost; ++steps) {
        const uint32_t len = helper_request(k, h, q);
        check(wire_ok(g, u.p, q, len));
        check(!wire_ok(g, u.p, q, len, false, true));
        bytes answer = {static_cast<uint8_t>(q[0] + 0x40)};
        if (q[0] == 0x34) {
            answer.push_back(0x20);
            answer.push_back(static_cast<uint8_t>(u.block_named >> 8));
            answer.push_back(static_cast<uint8_t>(u.block_named));
        } else if (q[0] == 0x36) {
            answer.push_back(q[1]);
        } else if (q[0] == 0x31) {
            answer.insert(answer.end(), q + 1, q + 4);
        }
        if (in.byte() == 0xFD) {
            answer.back() ^= 0x01;
        }
        wire_answered(g, u.p, answer.data(), answer.size());
        const helper_took t =
            helper_take(k, h, u.wire, answer.data(), answer.size());
        if (t == helper_took::bad) {
            return false;
        }
        if (t == helper_took::started) {
            check(h.running && h.sent == k.blob.size() && !g.open);
            return true;
        }
    }
    check(false);
    return false;
}

void no_helper_again(const setup& u)
{
    if (!u.p.has_kernel) {
        return;
    }
    helper_gate g;
    bytes open = {0x34, 0x00, 0x44};
    put(open, kRam, 4);
    put(open, u.p.helper.blob.size(), 4);
    const bytes start = {0x31, 0x01, kStart >> 8, kStart & 0xFF};
    check(wire_ok(g, u.p, open.data(), 11));
    check(!wire_ok(g, u.p, open.data(), 11, false, true));
    check(!wire_ok(g, u.p, start.data(), 4, false, true));
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    reader in{data, size};
    setup u;
    if (!plan_from(in, u)) {
        return 0;
    }
    if (u.p.has_kernel && !helper_ran(in, u)) {
        return 0;
    }
    const uint8_t* source = u.copy ? u.source.data() : nullptr;
    flash_run r;
    if (u.how == start::listed) {
        flash_begin_from(r, u.p, u.wire, u.list, source);
    } else {
        flash_begin(r, u.p, u.wire, source);
    }
    model m;
    m.u = &u;
    m.chosen = expected(u);
    m.at = m.chosen.empty() ? flash_stage::check : flash_stage::erase;
    const bool named_none = u.how == start::listed && u.list.empty();
    if (named_none) {
        m.stop(flash_end::outside_plan);
    }
    check(r.journal_named_none == named_none);
    check(r.chosen == m.chosen.size());
    for (uint32_t i = 0; i < r.chosen; ++i) {
        const flash_sector& x = r.sectors[i];
        const flash_sector& y = m.chosen[i];
        check(x.step == y.step && x.address == y.address &&
              x.bytes == y.bytes && x.offset == y.offset && x.flat == y.flat);
    }
    uint8_t out[kFlashWireMost];
    for (int steps = 0;; ++steps) {
        check(steps < kStepsMost);
        agree(r, m);
        const uint8_t control = in.byte();
        if (control == 0xFF) {
            m.cancel = true;
            flash_cancel(r);
            if (m.at != flash_stage::done) {
                m.stop(flash_end::canceled);
            }
        }
        uint32_t len = 0;
        const flash_action a = flash_next(r, out, &len);
        if (a == flash_action::done) {
            check(m.at == flash_stage::done && len == 0);
            break;
        }
        if (a == flash_action::journal) {
            m.journal();
            flash_journaled(r);
        } else if (a == flash_action::pause) {
            check(m.pause_owed);
            m.pause_owed = false;
        } else {
            check(len >= 1 && len <= kFlashWireMost);
            if (m.at == flash_stage::erase) {
                no_helper_again(u);
            }
            exchange(in, r, m, bytes(out, out + len), control);
        }
    }
    agree(r, m);
    uint32_t len = 0;
    check(flash_next(r, out, &len) == flash_action::done && len == 0);
    check(r.result != flash_end::canceled || m.cancel);
    if (r.result == flash_end::written) {
        uint64_t whole = 0;
        for (const flash_sector& f : m.chosen) {
            whole += f.bytes;
        }
        check(r.done_sectors == r.chosen && r.written == whole);
    }
    return 0;
}
