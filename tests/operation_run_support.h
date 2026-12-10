#ifndef ECUIO_TESTS_OPERATION_RUN_SUPPORT_H
#define ECUIO_TESTS_OPERATION_RUN_SUPPORT_H

#include "operation_run.h"
#include "sim_memory_support.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace operation_run_test {
using ecuio_operation::plan;
using ecuio_operation::run;
using ecuio_operation::run_action;
using ecuio_operation::run_end;
using ecuio_operation::run_request;
using ecuio_operation::run_stage;
using ecuio_operation::run_wait;
using ecuio_operation::step;
using sim_memory_test::Bytes;
using sim_memory_test::kBase;

struct Sink {
    bool full = false;
    std::vector<Bytes> got;
    std::vector<Bytes> idents;

    explicit Sink(size_t steps) { got.resize(steps); }
    bool room(size_t) const { return !full; }
    void data(uint32_t step, uint64_t offset, const uint8_t* p, size_t n)
    {
        Bytes& to = got[step];
        EXPECT_EQ(offset, to.size()) << "each byte once, in order";
        to.insert(to.end(), p, p + n);
    }
    void ident(uint32_t index, const uint8_t* p, size_t n)
    {
        EXPECT_EQ(index, idents.size());
        idents.emplace_back(p, p + n);
    }
};

inline step read_step(uint64_t address, uint64_t bytes, uint32_t chunk)
{
    step s;
    s.kind = ECUIO_STEP_READ;
    s.address = address;
    s.bytes = bytes;
    s.chunk = chunk;
    s.name = "read";
    return s;
}

inline step upload_step(uint64_t address, uint64_t bytes)
{
    step s;
    s.kind = ECUIO_STEP_UPLOAD;
    s.address = address;
    s.bytes = bytes;
    s.size_bytes = 4;
    s.name = "upload";
    return s;
}

inline plan plan_of(std::vector<step> steps, bool idents = true)
{
    plan p;
    p.level = 0x01;
    p.steps = std::move(steps);
    if (idents) {
        p.idents = {
            {ECUIO_SIM_HARDWARE_DID, ECUIO_DUMP_ROLE_HARDWARE, false, {}},
            {ECUIO_SIM_SOFTWARE_DID, ECUIO_DUMP_ROLE_SOFTWARE, false, {}}};
    }
    return p;
}

struct Drive {
    using Script = std::function<bool(const Bytes& request, size_t nth,
                                      Bytes* reply, uint32_t* waited)>;

    plan p;
    run r;
    sim_memory_test::Ecu ecu;
    std::unique_ptr<Sink> sink;
    std::vector<Bytes> sent;
    std::vector<uint32_t> entered;
    Script script;
    std::function<void(Drive&)> before_next;
    std::function<void(Drive&)> while_out;
    bool enter_fails = false;
    int holds = 0;
    int waited_on = 0;

    explicit Drive(plan made) : p(std::move(made))
    {
        ecuio_operation::begin(r, p);
        sink = std::make_unique<Sink>(p.steps.size());
    }

    Bytes ecu_answer(const Bytes& request)
    {
        if (request[0] != 0x22) {
            return ecu.ask(request);
        }
        uint8_t out[3 + ECUIO_SIM_IDENT_BYTES];
        const auto did = static_cast<uint16_t>(request[1] << 8 | request[2]);
        const uint32_t n = ecuio_sim_memory_did(ecu.m, true, did, out);
        return n != 0 ? Bytes(out, out + n) : sim_memory_test::nrc(0x22, 0x31);
    }

    void send(const run_request& q)
    {
        const Bytes request(q.bytes, q.bytes + q.size);
        sent.push_back(request);
        Bytes answer;
        uint32_t waited = 10;
        if (!script || !script(request, sent.size() - 1, &answer, &waited)) {
            answer = ecu_answer(request);
        }
        if (while_out) {
            while_out(*this);
        }
        if (answer.empty()) {
            ecuio_operation::silence(r);
        } else if (ecuio_operation::reply(r, answer.data(), answer.size(),
                                          waited,
                                          *sink) == run_wait::keep_waiting) {
            ++waited_on;
            answer = ecu_answer(request);
            EXPECT_EQ(ecuio_operation::reply(r, answer.data(), answer.size(),
                                             waited + 10, *sink),
                      run_wait::go_on);
        }
    }

    run_end go()
    {
        for (int guard = 0; guard < 400000; ++guard) {
            if (before_next) {
                before_next(*this);
            }
            run_request q;
            switch (ecuio_operation::next(r, q, *sink)) {
            case run_action::done:
                return r.result;
            case run_action::hold:
                ++holds;
                sink->full = false;
                break;
            case run_action::enter:
                entered.push_back(q.session);
                if (enter_fails) {
                    ecuio_operation::not_entered(r, run_end::unlock_refused);
                } else {
                    ecuio_operation::entered(r);
                }
                break;
            case run_action::send:
                send(q);
                break;
            case run_action::leave:
                ecuio_operation::left(r);
                break;
            }
        }
        ADD_FAILURE() << "the run never ended";
        return r.result;
    }

    size_t count(uint8_t service) const
    {
        size_t n = 0;
        for (const Bytes& q : sent) {
            n += q[0] == service ? 1u : 0u;
        }
        return n;
    }
};

inline Bytes region(uint32_t address, uint32_t size)
{
    Bytes b = sim_memory_test::data_of(address, size, ECUIO_SIM_DEFAULT_VIN);
    b.erase(b.begin());
    return b;
}
} // namespace operation_run_test

#endif /* ECUIO_TESTS_OPERATION_RUN_SUPPORT_H */
