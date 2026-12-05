#ifndef ECUIO_RECOVERY_OPEN_H
#define ECUIO_RECOVERY_OPEN_H

#include "ecuio/operation.h"
#include "operation_journal.h"

#include <cstdint>

struct ecuio_session;

/* The start's, after the bind and before the worker: each module with an
 * unfinished journal in the session's journal folder is held */
void ecuio_recovery_open(ecuio_session* s) noexcept;

/* Once the identification has settled: a held journal begun on another
 * car or module holds nothing. True when module c's hold was lifted now */
bool ecuio_recovery_judge(ecuio_session* s, uint32_t channel) noexcept;

/* What the report says of an unfinished journal, under support_mutex;
 * fill leaves the plan's index to its caller */
void ecuio_recovery_fill(ecuio_module_recovery_t& r,
                         const ecuio_operation::journal_record& j) noexcept;
void ecuio_recovery_needed(ecuio_session* s, uint32_t channel,
                           const ecuio_operation::journal_record& j) noexcept;

#endif /* ECUIO_RECOVERY_OPEN_H */
