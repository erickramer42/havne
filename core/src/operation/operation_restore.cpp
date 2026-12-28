#include "operation_restore.h"

#include "consent_gate.h"
#include "conversation_registry.h"
#include "error_detail.h"
#include "folder_files.h"
#include "json.h"
#include "operation_flash_start.h"
#include "operation_identity.h"
#include "operation_pick.h"
#include "session.h"
#include "sha256.h"

#include <cstdio>
#include <cstring>
#include <memory>

namespace ecuio_operation {

namespace {

ecuio_status_t refuse(const std::string& words)
{
    ecuio_detail_set("%s", words.c_str());
    return ECUIO_ERR_INVALID_ARGUMENT;
}

struct file_closer {
    void operator()(FILE* f) const { std::fclose(f); }
};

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

void hash_ranges(const plan& p, restore_source* out)
{
    out->images.clear();
    uint64_t at = 0;
    for (const step& s : p.steps) {
        out->images.push_back(ecuio_sha256::hex_of(
            out->bytes.data() + at, static_cast<size_t>(s.bytes)));
        at += s.bytes;
    }
}

std::string q(const std::string& text)
{
    return "'" + text + "'";
}

bool cut_regions(const plan& p, std::vector<uint8_t>* bytes)
{
    std::vector<uint8_t> cut;
    cut.reserve(static_cast<size_t>(image_bytes(p)));
    for (const step& s : p.steps) {
        if (s.address < p.memory.window_address ||
            s.address - p.memory.window_address > bytes->size() ||
            s.bytes > bytes->size() - (s.address - p.memory.window_address)) {
            return false;
        }
        const auto from =
            static_cast<std::ptrdiff_t>(s.address - p.memory.window_address);
        cut.insert(cut.end(), bytes->begin() + from,
                   bytes->begin() + from +
                       static_cast<std::ptrdiff_t>(s.bytes));
    }
    bytes->swap(cut);
    return true;
}

} // namespace

ecuio_status_t raw_open(const plan& p, const char* path, const char* noun,
                        restore_source* out)
{
    const std::string what = noun;
    std::string why;
    const std::string full = ecuio_files::absolute(path);
    if (!utf8_text(full)) {
        return refuse(what + "'s path isn't UTF-8 text: the journal can't "
                             "name it, so move or rename the file");
    }
    const std::unique_ptr<FILE, file_closer> f(
        ecuio_files::open_file(path, false, &why));
    if (f == nullptr) {
        return refuse(what + " can't be read: " + why);
    }
    const uint64_t want = file_bytes_of(p);
    out->bytes.resize(static_cast<size_t>(want) + 1);
    const size_t got =
        std::fread(out->bytes.data(), 1, out->bytes.size(), f.get());
    if (std::ferror(f.get()) != 0) {
        out->bytes.clear();
        return refuse(what + " can't be read whole");
    }
    if (got != want) {
        out->bytes.clear();
        return refuse(what + " holds " +
                      std::string(got > want ? "more" : "fewer") +
                      " bytes than this plan's " +
                      (p.memory.has_window ? "file window (" : "ranges (") +
                      std::to_string(want) + ")");
    }
    out->bytes.resize(got);
    out->raw = true;
    out->path = full;
    out->name = ecuio_sha256::hex_of(out->bytes.data(), out->bytes.size());
    if (const char* fault = p.by_file ? file_fault(p, out->bytes) : nullptr) {
        out->bytes.clear();
        return refuse(what + " doesn't fit the plan's memory map " +
                      q(p.memory.id) + ": " + fault);
    }
    if (p.by_file && p.memory.has_window && !cut_regions(p, &out->bytes)) {
        out->bytes.clear();
        return refuse(what + " doesn't hold the plan's regions inside the "
                             "map's file window: nothing was sent");
    }
    for (const step& s : p.steps) {
        out->checks |= s.dfi != 0 ? ECUIO_OPERATION_CHECK_DFI_CLAIMED : 0u;
    }
    return ECUIO_OK;
}

namespace {

ecuio_status_t open_copy(const ecuio_conversation_part& part, const plan& p,
                         const std::string& folder, const char* name,
                         restore_source* out)
{
    if (p.by_file) {
        return refuse("a format 4 flash is restored from a file the person "
                      "picks, never from a copy: nothing was sent");
    }
    ecuio_dump_info_t& info = out->record;
    info = ecuio_dump_info_t{};
    info.struct_size = sizeof info;
    const ecuio_status_t st =
        flash_current(folder, name, p, &out->bytes, &info, &out->ids);
    if (st != ECUIO_OK) {
        return st;
    }
    const std::string n = name;
    const ecuio_status_t fits = copy_fits(part, p, info, n);
    if (fits != ECUIO_OK) {
        return fits;
    }
    if (std::memcmp(info.fingerprint, part.fingerprint,
                    sizeof part.fingerprint) != 0) {
        out->checks |= ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION;
    }
    out->name = n;
    return ECUIO_OK;
}

} // namespace

ecuio_status_t copy_fits(const ecuio_conversation_part& part, const plan& p,
                         const ecuio_dump_info_t& info, const std::string& n)
{
    if (info.tx_id != p.tx_id) {
        return refuse("the copy " + n + " was read from another module");
    }
    if (part.plugin_id != info.plugin_id) {
        return refuse("the copy " + n + " was read with the plugin " +
                      std::string(info.plugin_id) +
                      ": restore it with that plugin");
    }
    for (const step& s : p.steps) {
        if (s.dfi != 0) {
            char words[160];
            std::snprintf(words, sizeof words,
                          "this plan sends its image in format %02X, and a "
                          "copy Havne read is plain: restore an image already "
                          "in that form",
                          s.dfi);
            return refuse(words);
        }
    }
    return ECUIO_OK;
}

ecuio_status_t restore_open(const ecuio_conversation_part& part, const plan& p,
                            const std::string& folder, const char* image,
                            bool raw, bool recover, restore_source* out)
{
    *out = restore_source{};
    if (!p.has_flash) {
        return refuse("this plan writes no image: it isn't a flash");
    }
    if (!raw && !p.writes.restore && !recover) {
        return refuse("this plan writes no copy back: its plugin declares no "
                      "\"restore\"");
    }
    (void)ecuio_files::stamp_of(raw ? std::string(image) : folder + "/" + image,
                                &out->file_bytes, &out->file_modified);
    const ecuio_status_t st = raw ? raw_open(p, image, "the image", out)
                                  : open_copy(part, p, folder, image, out);
    if (st != ECUIO_OK) {
        return st;
    }
    hash_ranges(p, out);
    return ECUIO_OK;
}

std::string lower_hex(const char* hex)
{
    std::string out = hex != nullptr ? hex : "";
    for (char& c : out) {
        c = c >= 'A' && c <= 'F' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return out;
}

ecuio_status_t file_named(const file_names* named, restore_source* src)
{
    if (named == nullptr) {
        return ECUIO_OK;
    }
    src->flash = true;
    src->own_sha = lower_hex(named->own_sha256);
    if (lower_hex(named->sha256) != src->name) {
        *src = restore_source{};
        return refuse("the file's SHA-256 isn't the one named: it changed "
                      "after it was picked, and nothing was sent");
    }
    return ECUIO_OK;
}

bool car_link(const ecuio_session* s)
{
    return !s->no_car_bus &&
           !g_ecuio_conversation_door.load(std::memory_order_relaxed);
}

ecuio_status_t restore_identity(const ecuio_session* s, const plan& p,
                                bool recover, restore_source* src)
{
    if (src->raw && !src->flash && !src->journal_file && car_link(s)) {
        ecuio_detail_set("a raw image reaches a car's bus only held to the "
                         "SHA-256 its person gave: flash the file by its "
                         "path and SHA-256");
        return ECUIO_ERR_NOT_IMPLEMENTED;
    }
    if (recover || src->raw) {
        return ECUIO_OK;
    }
    src->car = car_link(s);
    src->expect = expect_of(p, src->ids);
    if (src->expect.compared) {
        return ECUIO_OK;
    }
    if (src->car) {
        ecuio_detail_set("the copy shares neither a hardware id nor its memory "
                         "map's id with this plan, so it can't be matched to "
                         "the module: this Havne restores it only on a bus no "
                         "car is on");
        return ECUIO_ERR_NOT_IMPLEMENTED;
    }
    src->checks |= ECUIO_OPERATION_CHECK_IDENT_UNCHECKED;
    return ECUIO_OK;
}

} // namespace ecuio_operation
