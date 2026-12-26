#ifndef ECUIO_OPERATION_RESTORE_H
#define ECUIO_OPERATION_RESTORE_H

#include "ecuio/core.h"
#include "ecuio/dump.h"
#include "ecuio/operation.h"
#include "operation_identity.h"
#include "operation_plan.h"

#include <cstdint>
#include <string>
#include <vector>

struct ecuio_conversation_part;
struct ecuio_session;

namespace ecuio_operation {

struct restore_source {
    std::vector<uint8_t> bytes;      /* the images end to end */
    std::vector<std::string> images; /* each range's SHA-256, hex */
    std::string name;                /* the copy's, or a raw image's SHA-256 */
    bool raw = false;
    bool journal_file = false;
    std::string path;
    uint64_t file_bytes = 0; /* the file's stamp before its read; 0 none */
    int64_t file_modified = 0;
    uint32_t checks = 0;
    ecuio_dump_info_t record{}; /* a copy's */
    module_ids ids;
    ident_expect expect;
    bool car = false; /* unmatched, the run ends before the floor */
    bool flash = false;
    std::string own_sha;
};

struct file_names {
    const char* sha256 = nullptr;
    const char* own_sha256 = nullptr;
};

/* noun opens the words: "the image", "your restore file" */
ecuio_status_t raw_open(const plan& p, const char* path, const char* noun,
                        restore_source* out);

ecuio_status_t copy_fits(const ecuio_conversation_part& part, const plan& p,
                         const ecuio_dump_info_t& info, const std::string& n);

ecuio_status_t restore_open(const ecuio_conversation_part& part, const plan& p,
                            const std::string& folder, const char* image,
                            bool raw, bool recover, restore_source* out);

/* A recovery's car-link rule is its journal's (flash_recovery_journal) */
ecuio_status_t restore_identity(const ecuio_session* s, const plan& p,
                                bool recover, restore_source* src);

ecuio_status_t image_read(const char* path, std::vector<uint8_t>* out);

bool read_back_held(const plan& p, const std::vector<plan>& ops);

ecuio_status_t flash_plan_picked(const ecuio_session* s,
                                 const ecuio_operation_request_t& q,
                                 uint32_t channel, const std::string& folder,
                                 const char* image, const file_names* named,
                                 const plan** p);

std::string lower_hex(const char* hex);
ecuio_status_t file_named(const file_names* named, restore_source* src);

bool car_link(const ecuio_session* s);

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_RESTORE_H */
