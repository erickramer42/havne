#ifndef ECUIO_RECOVERY_OPEN_H
#define ECUIO_RECOVERY_OPEN_H

#include "ecuio/operation.h"
#include "operation_journal.h"

#include <cstdint>

struct ecuio_session;

void ecuio_recovery_open(ecuio_session* s) noexcept;

/* What the report says of an unfinished journal, under support_mutex;
 * fill leaves the plan's index to its caller */
void ecuio_recovery_fill(ecuio_module_recovery_t& r,
                         const ecuio_operation::journal_record& j) noexcept;
void ecuio_recovery_needed(ecuio_session* s, uint32_t channel,
                           const ecuio_operation::journal_record& j) noexcept;

#endif /* ECUIO_RECOVERY_OPEN_H */
