#include "operation_restore.h"

#include "consent_gate.h"
#include "conversation_registry.h"
#include "error_detail.h"
#include "folder_files.h"
#include "operation_flash_start.h"
#include "operation_identity.h"
#include "session.h"
#include "sha256.h"

#include <cstdio>
#include <cstring>
#include <memory>

namespace ecuio_operation {

std::atomic<int> identity_test_verdict{0};

namespace {

ecuio_status_t refuse(const std::string& words)
{
    ecuio_detail_set("%s", words.c_str());
    return ECUIO_ERR_INVALID_ARGUMENT;
}

struct file_closer {
    void operator()(FILE* f) const { std::fclose(f); }
};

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

ecuio_status_t open_raw(const plan& p, const char* path, restore_source* out)
{
    std::string why;
    const std::unique_ptr<FILE, file_closer> f(
        ecuio_files::open_file(path, false, &why));
    if (f == nullptr) {
        return refuse("the image can't be read: " + why);
    }
    const uint64_t want = image_bytes(p);
    out->bytes.resize(static_cast<size_t>(want) + 1);
    const size_t got =
        std::fread(out->bytes.data(), 1, out->bytes.size(), f.get());
    if (std::ferror(f.get()) != 0) {
        out->bytes.clear();
        return refuse("the image can't be read whole");
    }
    if (got != want) {
        out->bytes.clear();
        return refuse(
            "the image holds " + std::string(got > want ? "more" : "fewer") +
            " bytes than this plan's ranges (" + std::to_string(want) + ")");
    }
    out->bytes.resize(got);
    out->raw = true;
    out->name = ecuio_sha256::hex_of(out->bytes.data(), out->bytes.size());
    for (const step& s : p.steps) {
        out->checks |= s.dfi != 0 ? ECUIO_OPERATION_CHECK_DFI_CLAIMED : 0u;
    }
    return ECUIO_OK;
}

ecuio_status_t open_copy(const ecuio_conversation_part& part, const plan& p,
                         const std::string& folder, const char* name,
                         restore_source* out)
{
    ecuio_dump_info_t& info = out->record;
    info = ecuio_dump_info_t{};
    info.struct_size = sizeof info;
    const ecuio_status_t st =
        flash_current(folder, name, p, &out->bytes, &info);
    if (st != ECUIO_OK) {
        return st;
    }
    const std::string n = name;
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
    if (std::memcmp(info.fingerprint, part.fingerprint,
                    sizeof part.fingerprint) != 0) {
        out->checks |= ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION;
    }
    out->name = n;
    return ECUIO_OK;
}

} // namespace

ecuio_status_t restore_open(const ecuio_conversation_part& part, const plan& p,
                            const std::string& folder, const char* image,
                            bool raw, bool recover, restore_source* out)
{
    *out = restore_source{};
    if (!p.has_flash || (!p.writes.restore && !recover)) {
        return refuse("this plan writes no copy back: its plugin declares no "
                      "\"restore\"");
    }
    const ecuio_status_t st =
        raw ? open_raw(p, image, out) : open_copy(part, p, folder, image, out);
    if (st != ECUIO_OK) {
        return st;
    }
    hash_ranges(p, out);
    return ECUIO_OK;
}

ecuio_status_t restore_identity(const ecuio_session* s, const plan& p,
                                restore_source* src)
{
    identity_inputs in;
    in.p = &p;
    in.record = src->raw ? nullptr : &src->record;
    std::string why;
    const identity verdict = judge_identity(in, &why);
    if (verdict == identity::mismatch) {
        return refuse(why);
    }
    if (verdict == identity::match) {
        return ECUIO_OK;
    }
    if (!s->no_car_bus &&
        !g_ecuio_conversation_door.load(std::memory_order_relaxed)) {
        ecuio_detail_set("this Havne doesn't yet check that an image belongs "
                         "to the module, so it restores only on a bus no car "
                         "is on");
        return ECUIO_ERR_NOT_IMPLEMENTED;
    }
    src->checks |= ECUIO_OPERATION_CHECK_IDENT_UNCHECKED;
    return ECUIO_OK;
}

} // namespace ecuio_operation
