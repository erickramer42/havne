#ifndef HAVNE_CLI_OPERATION_RUN_H
#define HAVNE_CLI_OPERATION_RUN_H

#include "confirm_lines.h"

#include "commands.h"
#include "common.h"

#include "ecuio/core.h"
#include "ecuio/operation.h"
#include "ecuio/plugin.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace cmd {

constexpr unsigned long kTalkingMs = 60 * 1000;
constexpr uint32_t kClearBits = ECUIO_CONFIRM_CLEAR |
                                ECUIO_CONFIRM_CLEAR_EVERY |
                                ECUIO_CONFIRM_CLEAR_MODULES;

int dump_usage(const char* words);
bool plan_at(uint32_t i, ecuio_plugin_operation_t* o);
bool plan_loads_kernel(uint32_t i);
int pick_plan(OperationArgs* a);
bool stdin_is_terminal();
bool said_yes(const char* asked);
uint32_t closing_confirm(uint32_t index);
uint32_t run_flags(const OperationArgs& a);
int check_run_words(const OperationArgs& a, bool write);
void write_run_lines(Output& out, const ecuio_session_t* session,
                     const OperationArgs& a, uint32_t channel,
                     cli::Confirm kind);
bool ask_run(OperationArgs* a, bool write);
void write_confirm(Output& out, const std::vector<cli::ConfirmLine>& lines);
void write_plan(Output& out, uint32_t index);
bool arm_store(Output& out, ecuio_session_t* session, const OperationArgs& a);
bool plan_channel(Output& out, ecuio_session_t* session, uint32_t index,
                  uint32_t channels, uint32_t* channel);
bool await_talking(Output& out, ecuio_session_t* session, uint32_t channel);
bool cancel_at(const char* where);
void heed_session_end(const ecuio_session_t* session);
ecuio_operation_state_t follow(Output& out, ecuio_session_t* session,
                               uint32_t index);
using PlanRun = std::function<int(Output&, ecuio_session_t*, uint32_t)>;
int run_operation(const OperationArgs& a, const PlanRun& plan);

} // namespace cmd

#endif // HAVNE_CLI_OPERATION_RUN_H
