#ifndef ECUIO_OPERATION_FLASH_START_H
#define ECUIO_OPERATION_FLASH_START_H

#include "ecuio/core.h"
#include "ecuio/dump.h"
#include "operation_identity.h"
#include "operation_plan.h"

#include <cstdint>
#include <string>
#include <vector>

struct ecuio_session;

namespace ecuio_operation {

struct session_run;
struct journal_head;

/* Whether the transport's writes carry a flash's longest request: an
 * erase's 31 01 <routine> <ALFID> <address> <size> */
ecuio_status_t flash_fits(const plan& p, uint32_t write_bound);

/* The images' bytes end to end, from the copy name in folder */
ecuio_status_t flash_current(const std::string& folder, const char* name,
                             const plan& p, std::vector<uint8_t>* out,
                             ecuio_dump_info_t* info = nullptr,
                             module_ids* ids = nullptr);

struct own_file {
    bool confirmed = false;
    std::string sha256;
    std::string path;
};

ecuio_status_t flash_journal(const ecuio_session* s, session_run& o,
                             const plan& p, const std::string& folder,
                             const own_file& own, uint32_t channel,
                             uint32_t* sectors, uint64_t* bytes);

bool flash_file_at_hand(const ecuio_session* s, const std::string& folder,
                        const journal_head& h);

ecuio_status_t flash_journal_map(const ecuio_session* s, uint32_t rx,
                                 const std::string& folder, uint32_t channel,
                                 uint32_t candidate, std::string* map);

ecuio_status_t flash_source_judged(const plan& p, uint32_t flags,
                                   const char* copy, bool restore);

ecuio_status_t same_car_judged(const plan& p, uint32_t flags, bool restore,
                               bool file);

/* The attempt is counted in the journal before anything is sent */
ecuio_status_t flash_recovery_journal(const ecuio_session* s, session_run& o,
                                      const plan& p, const std::string& folder,
                                      uint32_t* sectors, uint64_t* bytes);

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_FLASH_START_H */
