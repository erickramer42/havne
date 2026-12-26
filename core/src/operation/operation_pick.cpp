#include "conversation_registry.h"
#include "error_detail.h"
#include "flash_verify.h"
#include "folder_files.h"
#include "operation_flash_start.h"
#include "operation_pick.h"
#include "operation_restore.h"
#include "session.h"
#include "sha256.h"

#include <cstdio>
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

}

constexpr const char* kNoReadBack =
    "no read-back plan yet (format 4 dump plans): the flash would end "
    "unverified, and nothing was sent";

bool read_back_held(const plan& p, const std::vector<plan>& ops)
{
    for (const step& t : p.steps) {
        if (t.dfi != 0) {
            return false;
        }
    }
    for (const sector& c : p.writes.sectors) {
        if (verify_step_for(ops, p, c.address, c.bytes) == nullptr) {
            return false;
        }
    }
    return !p.writes.sectors.empty();
}

ecuio_status_t image_read(const char* path, std::vector<uint8_t>* out)
{
    std::string why;
    const std::unique_ptr<FILE, file_closer> f(
        ecuio_files::open_file(path, false, &why));
    if (f == nullptr) {
        return refuse("the image can't be read: " + why);
    }
    const long length =
        std::fseek(f.get(), 0, SEEK_END) == 0 ? std::ftell(f.get()) : -1;
    if (length < 0 || std::fseek(f.get(), 0, SEEK_SET) != 0) {
        return refuse("the image can't be read whole");
    }
    if (static_cast<unsigned long>(length) > ECUIO_DUMP_IMAGE_MAX) {
        return refuse("the image is larger than any plan writes");
    }
    out->resize(static_cast<size_t>(length));
    const size_t got = std::fread(out->data(), 1, out->size(), f.get());
    uint8_t more = 0;
    if (got != out->size() || std::ferror(f.get()) != 0 ||
        std::fread(&more, 1, 1, f.get()) != 0) {
        out->clear();
        return refuse("the image can't be read whole");
    }
    return ECUIO_OK;
}

ecuio_status_t flash_plan_picked(const ecuio_session* s,
                                 const ecuio_operation_request_t& q,
                                 uint32_t channel, const std::string& folder,
                                 const char* image, const file_names* named,
                                 const plan** p)
{
    if (!unpicked(**p)) {
        return ECUIO_OK;
    }
    const ecuio_conversation_part& part = *s->conversation;
    const uint32_t operation = q.operation;
    const uint32_t flags = q.flags;
    const uint32_t candidate = (flags & ECUIO_OPERATION_RECOVER_CANDIDATE) != 0
                                   ? q.candidate
                                   : UINT32_MAX;
    if ((flags & ECUIO_OPERATION_RECOVER) != 0) {
        std::string map;
        const ecuio_status_t held =
            flash_journal_map(s, (*p)->rx_id, folder, channel, candidate, &map);
        if (held != ECUIO_OK) {
            return held;
        }
        const plan* began = ecuio_part_plan_in(part, operation, map);
        if (began == nullptr) {
            return refuse("the journal names no map this plugin has: "
                          "recovery needs the map the flash began with, and "
                          "nothing was sent");
        }
        if (!read_back_held(*began, part.operations)) {
            return refuse(kNoReadBack);
        }
        *p = began;
        return ECUIO_OK;
    }
    if (image == nullptr || named == nullptr || named->sha256 == nullptr ||
        (flags & ECUIO_OPERATION_RAW_IMAGE) == 0) {
        return refuse("a format 4 flash writes a file the person picks and "
                      "names by its SHA-256: flash that file");
    }
    std::vector<uint8_t> file;
    const ecuio_status_t st = image_read(image, &file);
    if (st != ECUIO_OK) {
        return st;
    }
    if (lower_hex(named->sha256) !=
        ecuio_sha256::hex_of(file.data(), file.size())) {
        return refuse("the file's SHA-256 isn't the one named: it changed "
                      "after it was picked, and nothing was sent");
    }
    const pick found = pick_map(part.picks, operation, file);
    if (found.map == kNoMap) {
        return refuse(found.words);
    }
    *p = &part.picks[found.map][operation];
    if ((*p)->idents.empty()) {
        return refuse("the plan names no identifier to bind the module to: "
                      "nothing was sent");
    }
    if (!read_back_held(**p, part.operations)) {
        return refuse(kNoReadBack);
    }
    return ECUIO_OK;
}

}
