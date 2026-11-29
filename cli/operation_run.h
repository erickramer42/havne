#ifndef HAVNE_CLI_OPERATION_RUN_H
#define HAVNE_CLI_OPERATION_RUN_H

#include "commands.h"
#include "common.h"

#include "ecuio/core.h"
#include "ecuio/operation.h"
#include "ecuio/plugin.h"

#include <cstdint>

namespace cmd {

constexpr unsigned long kTalkingMs = 60 * 1000;

int dump_usage(const char* words);
bool plan_at(uint32_t i, ecuio_plugin_operation_t* o);
int pick_plan(OperationArgs* a);
bool stdin_is_terminal();
int confirm_parked(OperationArgs* a);
void write_plan(Output& out, uint32_t index);
bool arm_store(Output& out, ecuio_session_t* session, const OperationArgs& a);
bool plan_channel(Output& out, ecuio_session_t* session, uint32_t index,
                  uint32_t channels, uint32_t* channel);
bool await_talking(Output& out, ecuio_session_t* session, uint32_t channel);
bool cancel_at(const char* where);
ecuio_operation_state_t follow(Output& out, ecuio_session_t* session,
                               uint32_t index);

} // namespace cmd

#endif // HAVNE_CLI_OPERATION_RUN_H
