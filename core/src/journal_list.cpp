#include "ecuio/operation.h"

#include "bounded_text.h"
#include "error_detail.h"
#include "folder_files.h"
#include "operation/operation_journal.h"
#include "sha256.h"
#include "store_file.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

using ecuio_operation::journal_head;
using ecuio_operation::journal_record;
using ecuio_store_file::file_read;

constexpr char kSuffix[] = ".havnejournal";
constexpr size_t kCopyChunk = 64 * 1024;

struct listed {
    std::string name;
    journal_record j;
};

struct file_closer {
    void operator()(FILE* f) const { std::fclose(f); }
};

enum class read_got : uint8_t { read, gone, unread };

ecuio_status_t refuse(ecuio_status_t st, const std::string& words)
{
    ecuio_detail_set("%s", words.c_str());
    return st;
}

bool journal_named(const std::string& n)
{
    const size_t s = sizeof kSuffix - 1;
    return n.size() >= s && n.compare(n.size() - s, s, kSuffix) == 0;
}

read_got read_journal(const std::string& folder, const std::string& name,
                      std::string* bytes, journal_record* j, std::string* why)
{
    uint32_t rx = 0;
    std::string key;
    if (!ecuio_operation::journal_name_read(name, &rx, &key)) {
        return read_got::unread;
    }
    const file_read r = ecuio_store_file::read_file(
        folder + "/" + name, ecuio_operation::kJournalMax, 0, bytes, why);
    if (r != file_read::read) {
        return r == file_read::none ? read_got::gone : read_got::unread;
    }
    uint8_t fingerprint[32];
    const bool ok =
        ecuio_operation::journal_read_any(*bytes, rx, key, j) &&
        j->head.operation.size() < sizeof(ecuio_journal_entry_t{}.operation) &&
        ecuio_operation::journal_fingerprint(j->head.fingerprint, fingerprint);
    *why = "doesn't read as a journal";
    return ok ? read_got::read : read_got::unread;
}

ecuio_status_t scan(const std::string& folder, std::vector<listed>* out,
                    uint32_t* skipped)
{
    std::vector<std::string> names;
    *skipped = 0;
    if (!ecuio_files::list_folder(folder, &names)) {
        return ecuio_files::exists(folder)
                   ? refuse(ECUIO_ERR_LOAD_FAILED,
                            "the journal folder can't be read")
                   : ECUIO_OK;
    }
    std::sort(names.begin(), names.end());
    for (std::string& n : names) {
        if (!journal_named(n)) {
            continue;
        }
        listed l;
        std::string bytes;
        std::string why;
        const read_got got = read_journal(folder, n, &bytes, &l.j, &why);
        if (got == read_got::read) {
            l.name = std::move(n);
            out->push_back(std::move(l));
        }
        *skipped += got == read_got::unread ? 1u : 0u;
    }
    return ECUIO_OK;
}

uint32_t state_of(ecuio_operation::journal_state s)
{
    switch (s) {
    case ecuio_operation::journal_state::writing:
        return ECUIO_JOURNAL_UNFINISHED;
    case ecuio_operation::journal_state::done:
        return ECUIO_JOURNAL_DONE;
    default:
        return ECUIO_JOURNAL_READY;
    }
}

template <size_t N> void put_text(char (&to)[N], const std::string& from)
{
    ecuio_copy_text(to, N, from.c_str());
}

void fill(const listed& l, ecuio_journal_entry_t* out)
{
    const journal_head& h = l.j.head;
    const ecuio_operation::journal_mark& m = l.j.mark;
    *out = ecuio_journal_entry_t{};
    out->struct_size = sizeof *out;
    out->state = state_of(m.state);
    out->flags = ecuio_operation::journal_flags(h) |
                 (m.erased == 0 ? ECUIO_RECOVERY_NOTHING_ERASED : 0u);
    out->rx = h.rx;
    out->utc = h.utc;
    out->ended = m.ended;
    out->attempts = h.recoveries;
    out->sectors = static_cast<uint16_t>(h.sectors.size());
    out->sectors_written = static_cast<uint16_t>(m.written);
    (void)ecuio_operation::journal_fingerprint(h.fingerprint, out->fingerprint);
    put_text(out->vin, h.vin);
    put_text(out->operation, h.operation);
    put_text(out->name, l.name);
    put_text(out->image, ecuio_operation::journal_image(h));
    put_text(out->part, h.part);
    put_text(out->hardware, h.hardware);
    put_text(out->ecu_name, h.ecu_name);
}

class undo
{
public:
    undo() { files_.reserve(4); }
    undo(const undo&) = delete;
    undo& operator=(const undo&) = delete;
    ~undo()
    {
        if (kept_) {
            return;
        }
        try {
            for (const std::string& f : files_) {
                ecuio_files::remove_file(f);
            }
            if (!folder_.empty()) {
                ecuio_files::remove_folder(folder_);
            }
            // NOLINTNEXTLINE(bugprone-empty-catch): a name that can't be widened
        } catch (const std::bad_alloc&) {
        }
    }
    void made(std::string path) { files_.push_back(std::move(path)); }
    const std::string& last() const { return files_.back(); }
    void moved(std::string&& path) { files_.back() = std::move(path); }
    void made_folder(const std::string& dest) { folder_ = dest; }
    void keep() { kept_ = true; }

private:
    std::vector<std::string> files_;
    std::string folder_;
    bool kept_ = false;
};

struct image_source {
    std::string path;
    std::string out;
    std::string sha;
};

ecuio_status_t image_of(const std::string& folder, const journal_head& h,
                        image_source* src)
{
    if (!h.restore.empty() && !h.raw) {
        if (h.restore == "." || h.restore == ".." ||
            h.restore.find_first_of("/\\:") != std::string::npos) {
            return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                          "the journal names its copy by a path");
        }
        src->path = folder + "/" + h.restore;
        src->out = h.restore;
        return ECUIO_OK;
    }
    const std::string& sha = h.raw ? h.restore : h.own;
    if (sha.empty()) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the journal names no image to export: its flash took "
                      "no restore file of yours");
    }
    if (sha.size() != 64 ||
        sha.find_first_not_of("0123456789abcdef") != std::string::npos ||
        h.path.empty()) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the journal names its image by no SHA-256 or no file");
    }
    src->path = h.path;
    src->out = sha + ".bin";
    src->sha = sha;
    return ECUIO_OK;
}

class out_file
{
public:
    out_file(const std::string& dest, const std::string& name, undo* u)
        : final_(dest + "/" + name), u_(u)
    {}

    ecuio_status_t open()
    {
        std::string partial;
        std::string why;
        f_.reset(ecuio_files::partial_file(final_, &partial, &why));
        if (f_ == nullptr) {
            return refuse(ECUIO_ERR_LOAD_FAILED,
                          "the export can't be written: " + why);
        }
        u_->made(std::move(partial));
        partial_ = u_->last();
        return ECUIO_OK;
    }

    ecuio_status_t put(const void* data, size_t n)
    {
        return std::fwrite(data, 1, n, f_.get()) == n
                   ? ECUIO_OK
                   : refuse(ECUIO_ERR_LOAD_FAILED,
                            "the export can't be written: " +
                                ecuio_files::errno_words(errno));
    }

    ecuio_status_t close()
    {
        std::string why;
        const bool flushed = ecuio_store_file::flush_to_disk(f_.get());
        if (std::fclose(f_.release()) != 0 || !flushed) {
            return refuse(ECUIO_ERR_LOAD_FAILED,
                          "the export can't be written: " +
                              ecuio_files::errno_words(errno));
        }
        if (!ecuio_files::rename_to(partial_, final_, false, &why)) {
            return refuse(ECUIO_ERR_LOAD_FAILED,
                          "the export can't be put in place: " + why);
        }
        u_->moved(std::move(final_));
        return ECUIO_OK;
    }

private:
    std::string final_;
    std::string partial_;
    undo* u_;
    std::unique_ptr<FILE, file_closer> f_;
};

ecuio_status_t copy_image(const image_source& src, const std::string& dest,
                          undo* u)
{
    bool none = false;
    std::string why;
    const std::unique_ptr<FILE, file_closer> in(
        ecuio_files::open_existing(src.path, &none, &why));
    if (in == nullptr) {
        return refuse(ECUIO_ERR_LOAD_FAILED,
                      none ? std::string("the journal's image is gone")
                           : "the journal's image can't be read: " + why);
    }
    std::vector<uint8_t> buf(kCopyChunk);
    out_file out(dest, src.out, u);
    ecuio_status_t st = out.open();
    ecuio_sha256::hasher hash;
    for (size_t n = 1; st == ECUIO_OK && n > 0;) {
        n = std::fread(buf.data(), 1, buf.size(), in.get());
        if (std::ferror(in.get()) != 0) {
            return refuse(ECUIO_ERR_LOAD_FAILED,
                          "the journal's image can't be read whole");
        }
        hash.add(buf.data(), n);
        st = out.put(buf.data(), n);
    }
    if (st != ECUIO_OK) {
        return st;
    }
    uint8_t digest[32];
    hash.finish(digest);
    if (!src.sha.empty() && ecuio_sha256::hex(digest) != src.sha) {
        return refuse(ECUIO_ERR_LOAD_FAILED,
                      "the journal's image has changed since the flash");
    }
    return out.close();
}

ecuio_status_t copy_journal(const std::string& bytes, const std::string& name,
                            const std::string& dest, undo* u)
{
    out_file out(dest, name, u);
    ecuio_status_t st = out.open();
    st = st == ECUIO_OK ? out.put(bytes.data(), bytes.size()) : st;
    return st == ECUIO_OK ? out.close() : st;
}

ecuio_status_t dest_ready(const std::string& dest, undo* u)
{
    uint64_t bytes = 0;
    int64_t modified = 0;
    if (ecuio_files::stamp_of(dest, &bytes, &modified)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the export's folder is a file");
    }
    if (ecuio_files::exists(dest)) {
        return ECUIO_OK;
    }
    std::string why;
    if (!ecuio_files::make_folder(dest, &why)) {
        return refuse(ECUIO_ERR_LOAD_FAILED,
                      "the export's folder can't be made: " + why);
    }
    u->made_folder(dest);
    return ECUIO_OK;
}

ecuio_status_t journal_export(const std::string& folder,
                              const std::string& name, const std::string& dest)
{
    uint32_t rx = 0;
    std::string key;
    if (!ecuio_operation::journal_name_read(name, &rx, &key)) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "a journal is named as the list gives it, not by a "
                      "path");
    }
    std::string bytes;
    journal_record j;
    std::string why;
    const read_got got = read_journal(folder, name, &bytes, &j, &why);
    if (got != read_got::read) {
        return refuse(ECUIO_ERR_LOAD_FAILED,
                      "the journal " + (got == read_got::gone
                                            ? std::string("is gone")
                                            : why));
    }
    image_source src;
    ecuio_status_t st = image_of(folder, j.head, &src);
    if (st != ECUIO_OK) {
        return st;
    }
    undo u;
    st = dest_ready(dest, &u);
    st = st == ECUIO_OK ? copy_image(src, dest, &u) : st;
    st = st == ECUIO_OK ? copy_journal(bytes, name, dest, &u) : st;
    if (st == ECUIO_OK) {
        u.keep();
    }
    return st;
}

}

extern "C" {

ecuio_status_t ecuio_journal_count(const char* folder_utf8, uint32_t* count,
                                   uint32_t* skipped)
{
    ecuio_detail_clear();
    if (folder_utf8 == nullptr || count == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    try {
        std::vector<listed> all;
        uint32_t left = 0;
        const ecuio_status_t st = scan(folder_utf8, &all, &left);
        if (st != ECUIO_OK) {
            return st;
        }
        *count = static_cast<uint32_t>(all.size());
        if (skipped != nullptr) {
            *skipped = left;
        }
        return ECUIO_OK;
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
}

ecuio_status_t ecuio_journal_get(const char* folder_utf8, uint32_t index,
                                 ecuio_journal_entry_t* out)
{
    ecuio_detail_clear();
    if (folder_utf8 == nullptr || out == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out->struct_size < sizeof *out) {
        return refuse(ECUIO_ERR_INVALID_ARGUMENT,
                      "the entry's struct_size is smaller than the struct");
    }
    try {
        std::vector<listed> all;
        uint32_t skipped = 0;
        const ecuio_status_t st = scan(folder_utf8, &all, &skipped);
        if (st != ECUIO_OK) {
            return st;
        }
        if (index >= all.size()) {
            ecuio_detail_set("the folder has no journal %u", index);
            return ECUIO_ERR_INVALID_ARGUMENT;
        }
        fill(all[index], out);
        return ECUIO_OK;
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
}

ecuio_status_t ecuio_journal_export(const char* folder_utf8,
                                    const char* name_utf8,
                                    const char* dest_folder_utf8)
{
    ecuio_detail_clear();
    if (folder_utf8 == nullptr || name_utf8 == nullptr ||
        dest_folder_utf8 == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    try {
        return journal_export(folder_utf8, name_utf8, dest_folder_utf8);
    } catch (const std::bad_alloc&) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
}
}
