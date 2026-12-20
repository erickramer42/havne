#ifndef ECUIO_RECOVERY_OPEN_H
#define ECUIO_RECOVERY_OPEN_H

#include "ecuio/operation.h"
#include "operation/operation_journal.h"

#include <cstdint>
#include <string>

struct ecuio_session;
struct ecuio_recovery_slot;

constexpr char kEcuioHeldWords[] =
    "keep the ignition on, don't disconnect the adapter or battery, don't "
    "start the engine: recover now";

void ecuio_recovery_open(ecuio_session* s) noexcept;

// trap: support_mutex held; made may throw bad_alloc
ecuio_module_recovery_t* ecuio_recovery_of(ecuio_session* s, uint32_t channel,
                                           const std::string& key) noexcept;
ecuio_module_recovery_t& ecuio_recovery_made(ecuio_session* s, uint32_t channel,
                                             const std::string& key);
void ecuio_recovery_began(ecuio_session* s, uint32_t channel,
                          const std::string& key, const char* folder,
                          const ecuio_operation::journal_began& began);
// trap: began.utc is non-zero only where open_run bounded the channel
void ecuio_recovery_ran(ecuio_session* s, uint32_t channel,
                        const std::string& key,
                        const ecuio_operation::journal_began& began) noexcept;
void ecuio_recovery_place(ecuio_session* s) noexcept;
ecuio_module_recovery_t ecuio_recovery_shown(const ecuio_session* s,
                                             uint32_t channel,
                                             const std::string& car_key);

const ecuio_recovery_slot* ecuio_recovery_candidate(const ecuio_session* s,
                                                    uint32_t channel,
                                                    uint32_t index);

/* What the report says of an unfinished journal, under support_mutex;
 * fill leaves the plan's index to its caller */
void ecuio_recovery_fill(ecuio_module_recovery_t& r,
                         const ecuio_operation::journal_record& j) noexcept;

#endif /* ECUIO_RECOVERY_OPEN_H */
