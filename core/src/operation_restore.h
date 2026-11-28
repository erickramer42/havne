#ifndef ECUIO_OPERATION_RESTORE_H
#define ECUIO_OPERATION_RESTORE_H

#include "ecuio/core.h"
#include "ecuio/dump.h"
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
    uint32_t checks = 0;
    ecuio_dump_info_t record{}; /* a copy's */
};

/* The image a restore writes, judged against the plan before anything is
 * sent: a copy in folder by its name, or with raw a file by its path */
ecuio_status_t restore_open(const ecuio_conversation_part& part, const plan& p,
                            const std::string& folder, const char* image,
                            bool raw, restore_source* out);

/* A mismatch refused; an image unchecked goes only where no car is */
ecuio_status_t restore_identity(const ecuio_session* s, const plan& p,
                                restore_source* src);

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_RESTORE_H */
