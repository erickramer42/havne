#ifndef ECUIO_CORE_CHECKS_H
#define ECUIO_CORE_CHECKS_H

#include "condition_eval.h"
#include "live_check.h"

#include "ecuio/conditions.h"
#include "ecuio/core.h"

#include <memory>

struct ecuio_session;

uint32_t ecuio_check_kinds(const ecuio_session* session);

struct ecuio_check_choice {
    bool change = false;
    bool running = false;
    bool isotp = false;
    uint64_t generation = 0;
    ecuio_check_options_t options{};
};

ecuio_check_choice ecuio_check_choose(ecuio_session* session, bool terms,
                                      const ecuio_check_options_t& set_checks,
                                      std::unique_ptr<ecuio_live_check>& next);

void ecuio_check_chosen(ecuio_session* session, const ecuio_check_choice& c);

ecuio_check_summary_t ecuio_check_summary_now(const ecuio_session* session);

void ecuio_check_frame(ecuio_session* session, ecuio_live_check& check,
                       ecuio_condition_eval* conditions,
                       const ecuio_frame_t& frame);

void ecuio_check_link(ecuio_session* session, ecuio_live_check& check,
                      ecuio_condition_eval* conditions, uint64_t t);

void ecuio_check_seed(ecuio_condition_eval& conditions,
                      const ecuio_live_check* check);

void ecuio_check_deliver(ecuio_session* session, ecuio_live_check& check);

#endif
