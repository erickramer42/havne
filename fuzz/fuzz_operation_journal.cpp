#include "json.h"
#include "operation/operation_journal.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <string>

#if defined(_WIN32)
#include <process.h>
#define ecuio_fuzz_getpid _getpid
#else
#include <unistd.h>
#define ecuio_fuzz_getpid getpid
#endif

namespace {

namespace fs = std::filesystem;
using namespace ecuio_operation;

constexpr uint32_t kRx = 0x7E8;

void check(bool ok)
{
    if (!ok) {
        abort();
    }
}

std::string g_folder;

void remove_folder()
{
    std::error_code ec;
    fs::remove_all(fs::u8path(g_folder), ec);
}

const std::string& folder()
{
    if (g_folder.empty()) {
        const char* tmp = getenv("TEMP");
        if (tmp == nullptr) {
            tmp = getenv("TMPDIR");
        }
        std::string base = tmp != nullptr ? tmp : "/tmp";
        for (char& c : base) {
            c = c == '\\' ? '/' : c;
        }
        while (base.size() > 1 && base.back() == '/') {
            base.pop_back();
        }
        g_folder = base + "/ecuio-fuzz-journal-" +
                   std::to_string(static_cast<long>(ecuio_fuzz_getpid()));
        std::error_code ec;
        fs::create_directories(fs::u8path(g_folder), ec);
        atexit(remove_folder);
    }
    return g_folder;
}

constexpr const char* kOtherKey = "0123456789abcdef";

void put(const std::string& text, const std::string& key = {})
{
    std::ofstream out(fs::u8path(journal_path(folder(), kRx, key)),
                      std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    check(out.good());
}

bool lower_hex(const std::string& s)
{
    return s.size() == 64 &&
           s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

void check_unfinished(const journal_record& j)
{
    const journal_head& h = j.head;
    const journal_mark& m = j.mark;
    check(m.state == journal_state::writing && h.rx == kRx);
    check(h.fingerprint.size() == 64 && h.utc >= 0);
    check(h.sectors.size() <= ECUIO_PLUGIN_MAX_SECTORS);
    for (const sector& c : h.sectors) {
        check(c.bytes >= 1 && c.bytes <= UINT32_MAX && c.address <= UINT32_MAX);
    }
    check(m.written <= h.sectors.size() && m.erased >= m.written &&
          m.erased <= h.sectors.size());
    check(h.images.size() <= ECUIO_PLUGIN_MAX_STEPS);
    for (const std::string& i : h.images) {
        check(i.size() == 64);
    }
    check(m.ident_count <= ECUIO_PLUGIN_MAX_IDENTS);
    for (uint32_t i = 0; i < m.ident_count; ++i) {
        const journal_ident& d = m.idents[i];
        check(d.did <= 0xFFFF && d.size >= 1 && d.size <= ECUIO_DUMP_IDENT_MAX);
        check(d.role >= ECUIO_DUMP_ROLE_HARDWARE &&
              d.role <= ECUIO_DUMP_ROLE_BASE);
    }
    check(!h.raw || !h.restore.empty());
    check(h.own.empty() || (h.own_restore && lower_hex(h.own)));
    check(m.ended == 0);
}

bool same(const journal_record& a, const journal_record& b)
{
    const journal_head& x = a.head;
    const journal_head& y = b.head;
    bool ok =
        x.operation == y.operation && x.fingerprint == y.fingerprint &&
        x.rx == y.rx && x.images == y.images && x.restore == y.restore &&
        x.raw == y.raw && x.own_restore == y.own_restore && x.own == y.own &&
        x.utc == y.utc && x.recoveries == y.recoveries && x.path == y.path &&
        x.file_bytes == y.file_bytes && x.file_modified == y.file_modified &&
        x.sectors.size() == y.sectors.size();
    for (size_t i = 0; ok && i < x.sectors.size(); ++i) {
        ok = x.sectors[i].address == y.sectors[i].address &&
             x.sectors[i].bytes == y.sectors[i].bytes;
    }
    const journal_mark& m = a.mark;
    const journal_mark& n = b.mark;
    ok = ok && m.state == n.state && m.written == n.written &&
         m.erased == n.erased && m.ident_count == n.ident_count &&
         m.matched == n.matched && m.ended == n.ended;
    for (uint32_t i = 0; ok && i < m.ident_count; ++i) {
        const journal_ident& d = m.idents[i];
        const journal_ident& e = n.idents[i];
        ok = d.did == e.did && d.role == e.role && d.size == e.size &&
             memcmp(d.value, e.value, d.size) == 0;
    }
    return ok;
}

void check_keyed(const std::string& text, const journal_record& any,
                 bool read, journal_found bare)
{
    const std::string key = journal_key(any.head.vin);
    journal_record keyed;
    journal_record other;
    std::string wrong = key.empty() ? std::string(kOtherKey) : key;
    wrong[0] = wrong[0] == 'f' ? '0' : 'f';
    check(journal_read_any(text, kRx, wrong, &other) == false &&
          same(other, journal_record{}));
    if (read) {
        check(key.empty() ? !journal_read_any(text, kRx, kOtherKey, &keyed)
                          : journal_read_any(text, kRx, key, &keyed) &&
                                same(any, keyed));
    } else {
        check(!journal_read_any(text, kRx, kOtherKey, &keyed) &&
              same(keyed, journal_record{}));
    }
    put(text, kOtherKey);
    const journal_view view = journal_judge(folder(), kRx, kOtherKey);
    check(view.found == bare);
    if (view.found == journal_found::unfinished) {
        check(same(view.record, any));
    }
    std::error_code ec;
    fs::remove(fs::u8path(journal_path(folder(), kRx)), ec);
    check(journal_judge(folder(), kRx).found == journal_found::none);
    check(journal_judge(folder(), kRx, kOtherKey).found == view.found);
    put(text);
    fs::remove(fs::u8path(journal_path(folder(), kRx, kOtherKey)), ec);
}

bool utf8_text(const std::string& s)
{
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    const unsigned char* end = p + s.size();
    while (p < end) {
        const size_t n = ecuio_json::utf8_length(p, end);
        if (n == 0) {
            return false;
        }
        p += n;
    }
    return true;
}

void check_path_text(const journal_record& a, const uint8_t* data, size_t size)
{
    journal_record with = a;
    with.head.path.assign(reinterpret_cast<const char*>(data),
                          size < 200 ? size : 200);
    const std::string text = journal_text(with.head, with.mark);
    journal_record back;
    check(journal_read_any(text, kRx, {}, &back) ==
          (utf8_text(with.head.path) && text.size() <= kJournalMax));
}

void check_words(const std::string& why)
{
    check(!why.empty() && why.find('\n') == std::string::npos);
    check(why.find(folder()) == std::string::npos);
}

} // namespace

void check_any(const std::string& text)
{
    uint32_t rx = 0;
    std::string key;
    if (journal_name_read(text, &rx, &key)) {
        check(journal_name(rx, key) == text);
    }
    journal_record any;
    std::string why;
    journal_record loaded;
    const journal_found got = journal_judge(folder(), kRx).found;
    if (!journal_read_any(text, kRx, {}, &any)) {
        check(got != journal_found::unfinished && same(any, journal_record{}));
        check_keyed(text, any, false, got);
        return;
    }
    check_keyed(text, any, true, got);
    check(any.mark.ended == 0 || any.mark.state == journal_state::done);
    if (any.mark.state == journal_state::writing) {
        check(journal_load(folder(), kRx, &loaded, &why) ==
                  journal_found::unfinished &&
              same(any, loaded));
    }
    const std::string written = journal_text(any.head, any.mark);
    journal_record again;
    check(written.size() > kJournalMax ||
          (journal_read_any(written, kRx, {}, &again) && same(any, again)));
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    const std::string text(reinterpret_cast<const char*>(data), size);
    put(text);
    check_any(text);
    journal_record a;
    journal_record b;
    std::string why;
    std::string again;
    const journal_found got = journal_load(folder(), kRx, &a, &why);
    check(journal_load(folder(), kRx, &b, &again) == got && same(a, b));
    const journal_view judged = journal_judge(folder(), kRx);
    const journal_found found = judged.found;
    check(found == got ||
          (got == journal_found::failed && found == journal_found::unfinished));
    if (got == journal_found::none) {
        check(same(a, journal_record{}));
        return 0;
    }
    check(why == again && (found != got || why == judged.why));
    check_words(why);
    check_words(judged.why);
    if (got == journal_found::failed) {
        check(same(a, journal_record{}));
        return 0;
    }
    check_unfinished(a);
    check_path_text(a, data, size);
    const std::string written = journal_text(a.head, a.mark);
    if (written.size() > kJournalMax) {
        return 0;
    }
    put(written);
    journal_record c;
    check(journal_load(folder(), kRx, &c, &again) ==
              journal_found::unfinished &&
          same(a, c));
    return 0;
}
