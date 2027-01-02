// File/layer: fuzz/fuzz_obdb_import.cpp | C++17, Qt-free, libFuzzer
// Testing: FUZZ: fuzz_obdb_import

#include <ecuio/core.h>
#include <ecuio/obdb.h>
#include <ecuio/signal_sets.h>
#include <ecuio/signals.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace {

void check(bool ok)
{
    if (!ok) {
        abort();
    }
}

bool one_line(const char* s)
{
    return s != nullptr && strchr(s, '\n') == nullptr &&
           strchr(s, '\r') == nullptr;
}

struct Seen {
    uint32_t converted = 0;
    std::string all; /* every note, so two imports compare */
};

int note(const ecuio_obdb_note_t* n, void* user)
{
    auto* seen = static_cast<Seen*>(user);
    check(n->what <= ECUIO_OBDB_NOTE_FILE);
    check(one_line(n->signal) && one_line(n->key) && one_line(n->field) &&
          one_line(n->text));
    check(n->text[0] != '\0');
    check((n->what == ECUIO_OBDB_NOTE_SKIPPED) == (n->key[0] == '\0') ||
          n->what == ECUIO_OBDB_NOTE_FILE);
    seen->converted += n->what == ECUIO_OBDB_NOTE_CONVERTED ? 1u : 0u;
    seen->all += std::to_string(n->what) + ' ' + std::to_string(n->line) + ' ' +
                 n->signal + ' ' + n->key + ' ' + n->field + ' ' + n->text +
                 '\n';
    return 0;
}

std::string file_at(const char* bytes, size_t length,
                    ecuio_obdb_options_t options, uint32_t year)
{
    options.model_year = year;
    char* json = nullptr;
    size_t n = 0;
    if (ecuio_obdb_import(bytes, length, &options, nullptr, nullptr, &json,
                          &n) != ECUIO_OK) {
        return std::string();
    }
    std::string text(json, n);
    ecuio_obdb_free(json);
    return text;
}

void check_runs(const char* bytes, size_t length,
                const ecuio_obdb_options_t& options, ecuio_status_t imported)
{
    uint32_t count = 0;
    const ecuio_status_t s =
        ecuio_obdb_year_ranges(bytes, length, nullptr, 0, &count);
    if (s != ECUIO_OK) {
        check(s == ECUIO_ERR_INVALID_ARGUMENT || s == ECUIO_ERR_OUT_OF_MEMORY);
        check(imported != ECUIO_OK && count == 0);
        return;
    }
    std::vector<ecuio_obdb_years_t> runs(count);
    check(ecuio_obdb_year_ranges(bytes, length, runs.data(), count, &count) ==
          ECUIO_OK);
    check(count == runs.size() && count >= 1 &&
          count <= ECUIO_OBDB_YEAR_LAST - ECUIO_OBDB_YEAR_FIRST + 1);
    uint32_t next = ECUIO_OBDB_YEAR_FIRST;
    for (const ecuio_obdb_years_t& r : runs) {
        check(r.first == next && r.last >= r.first && r.reserved == 0);
        next = r.last + 1;
        const uint32_t y = options.model_year;
        if (y >= r.first && y <= r.last && r.first != r.last) {
            check(file_at(bytes, length, options, r.first) ==
                  file_at(bytes, length, options, r.last));
        }
    }
    check(next == ECUIO_OBDB_YEAR_LAST + 1);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (size == 0) {
        return 0;
    }
    ecuio_obdb_options_t options{};
    options.model_year =
        (data[0] & 0x7Fu) == 0 ? 0u : 1990u + (data[0] & 0x3Fu);
    options.flags = (data[0] & 0x80u) != 0 ? ECUIO_OBDB_ALONE : 0u;
    const char* bytes = reinterpret_cast<const char*>(data + 1);
    const size_t length = size - 1;

    Seen a;
    char* json_a = nullptr;
    size_t length_a = 0;
    const ecuio_status_t sa = ecuio_obdb_import(bytes, length, &options, note,
                                                &a, &json_a, &length_a);
    const std::string detail_a = ecuio_last_error_detail();
    Seen b;
    char* json_b = nullptr;
    size_t length_b = 0;
    const ecuio_status_t sb = ecuio_obdb_import(bytes, length, &options, note,
                                                &b, &json_b, &length_b);
    check(sa == sb);
    check(detail_a == ecuio_last_error_detail());
    check(a.all == b.all);
    check_runs(bytes, length, options, sa);

    if (sa != ECUIO_OK) {
        check(json_a == nullptr && json_b == nullptr);
        check(length_a == 0 && length_b == 0);
        check(sa == ECUIO_ERR_INVALID_ARGUMENT ||
              sa == ECUIO_ERR_OUT_OF_MEMORY);
        check(!detail_a.empty() && one_line(detail_a.c_str()));
        /* The output always loads: a refusal of its own is a bug */
        check(detail_a.find("the converted file is refused") != 0);
        return 0;
    }
    check(json_a != nullptr && json_b != nullptr);
    check(length_a == length_b && memcmp(json_a, json_b, length_a) == 0);
    check(strlen(json_a) == length_a);

    ecuio_signal_file_t* file = nullptr;
    check(ecuio_signal_file_load(json_a, length_a, &file) == ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_signal_file_set(file);
    uint32_t own = 0;
    for (uint32_t i = 0; i < set->count; ++i) {
        own += set->defs[i].id >= ECUIO_USER_SIG_ID_BASE ? 1u : 0u;
    }
    check(own == a.converted);
    check(own > 0);
    check((options.flags & ECUIO_OBDB_ALONE) == 0 || own == set->count);
    ecuio_signal_file_free(file);
    ecuio_obdb_free(json_a);
    ecuio_obdb_free(json_b);
    return 0;
}
