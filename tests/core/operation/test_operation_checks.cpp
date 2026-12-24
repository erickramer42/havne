#include "../../../core/src/operation/operation_checks.h"
#include "../../../core/src/request/request_talk.h"
#include "../case_rows.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {
using ecuio_operation::check_begin;
using ecuio_operation::check_end;
using ecuio_operation::check_next;
using ecuio_operation::check_reply;
using ecuio_operation::check_request;
using ecuio_operation::check_silence;
using ecuio_operation::checks;

using Bytes = std::vector<uint8_t>;

std::pair<uint32_t, uint8_t> next_of(const checks& k)
{
    check_request q;
    if (!check_next(k, q)) {
        return {UINT32_MAX, 0xFF};
    }
    EXPECT_EQ(q.bytes[0], 0x01);
    return {q.module, q.bytes[1]};
}

void reply(checks& k, const Bytes& d)
{
    check_reply(k, d.data(), d.size());
}

TEST(OperationChecksTest, AWriteGoesOnlyOverAProvenLink)
{
    for (const char* proven : {"j2534", "mock", "replay"}) {
        EXPECT_EQ(ecuio_write_link_refusal(proven, false), nullptr) << proven;
    }
    EXPECT_EQ(ecuio_write_link_refusal("socketcan", true), nullptr);
    for (const char* other : {"dvi", "elm327", "", "j2534x"}) {
        EXPECT_NE(ecuio_write_link_refusal(other, true), nullptr) << other;
    }
    EXPECT_NE(ecuio_write_link_refusal("socketcan", false), nullptr);
}

TEST(OperationChecksTest, OnlyTheFourReadingsPassTheDoor)
{
    for (unsigned sid = 0; sid < 256; ++sid) {
        for (unsigned pid = 0; pid < 256; ++pid) {
            const bool want = sid == 0x01 && (pid == 0x0C || pid == 0x0D ||
                                              pid == 0x40 || pid == 0x42);
            EXPECT_EQ(ecuio_check_allowed(static_cast<uint8_t>(sid),
                                          static_cast<uint8_t>(pid)),
                      want)
                << sid << " " << pid;
        }
    }
    ecuio_engine_talk_state t;
    ecuio_key_window w;
    const uint8_t rpm[] = {0x01, 0x0C};
    const uint8_t clear[] = {0x04, 0x00};
    ecuio_talk_request q;
    q.kind = ecuio_talk_kind::check;
    q.pdu = clear;
    q.len = 2;
    q.echo = 2;
    EXPECT_EQ(ecuio_engine_talk(t, w, 60, q, 0), ecuio_talk_offer::refused);
    q.pdu = rpm;
    q.echo = 1;
    EXPECT_EQ(ecuio_engine_talk(t, w, 60, q, 0), ecuio_talk_offer::refused);
    q.echo = 2;
    const uint8_t pack[] = {0x01, 0x0C, 0x0D};
    q.pdu = pack;
    q.len = 3;
    EXPECT_EQ(ecuio_engine_talk(t, w, 60, q, 0), ecuio_talk_offer::refused)
        << "one PID a check";
    q.pdu = rpm;
    q.len = 2;
    EXPECT_EQ(ecuio_engine_talk(t, w, 60, q, 0), ecuio_talk_offer::taken);
    q.kind = ecuio_talk_kind::plain;
    ecuio_engine_talk_state plain;
    EXPECT_EQ(ecuio_engine_talk(plain, w, 60, q, 0), ecuio_talk_offer::refused)
        << "service 01 isn't the guest's";
}

TEST(OperationChecksTest, ARunsOwnSessionTalkIsItsFourRequestsAlone)
{
    for (unsigned sid = 0; sid < 256; ++sid) {
        for (unsigned sub = 0; sub < 256; ++sub) {
            const bool want = (sid == 0x10 && (sub == 0x02 || sub == 0x01)) ||
                              (sid == 0x11 && sub == 0x01) ||
                              (sid == 0x3E && sub == 0x00);
            EXPECT_EQ(ecuio_operation_session_allowed(
                          static_cast<uint8_t>(sid), static_cast<uint8_t>(sub)),
                      want)
                << sid << " " << sub;
        }
    }
    ecuio_key_window w;
    ecuio_talk_request q;
    q.kind = ecuio_talk_kind::session;
    q.len = 2;
    q.echo = 2;
    const uint8_t extended[] = {0x10, 0x03};
    q.pdu = extended;
    ecuio_engine_talk_state t;
    EXPECT_EQ(ecuio_engine_talk(t, w, 60, q, 0), ecuio_talk_offer::refused)
        << "10 03 is the engine's own";
    const uint8_t longer[] = {0x10, 0x02, 0x00};
    q.pdu = longer;
    q.len = 3;
    EXPECT_EQ(ecuio_engine_talk(t, w, 60, q, 0), ecuio_talk_offer::refused);
    const uint8_t programming[] = {0x10, 0x02};
    q.pdu = programming;
    q.len = 2;
    EXPECT_EQ(ecuio_engine_talk(t, w, 60, q, 0), ecuio_talk_offer::taken);
    const uint8_t reset[] = {0x11, 0x01};
    q.pdu = reset;
    ecuio_engine_talk_state second;
    EXPECT_EQ(ecuio_engine_talk(second, w, 60, q, 0), ecuio_talk_offer::taken);
    q.pdu = programming;
    q.kind = ecuio_talk_kind::plain;
    ecuio_engine_talk_state plain;
    EXPECT_EQ(ecuio_engine_talk(plain, w, 60, q, 0), ecuio_talk_offer::refused)
        << "a session request is never the guest's";
    {
        for (const uint32_t engine : {1u, UINT32_MAX}) {
            checks k;
            check_begin(k, engine, 1, false);
            EXPECT_EQ(next_of(k), std::make_pair(1u, uint8_t{0x0C}));
            check_silence(k);
            EXPECT_EQ(next_of(k), std::make_pair(1u, uint8_t{0x0C}));
            reply(k, {0x41, 0x0C, 0x00, 0x00});
            EXPECT_EQ(next_of(k), std::make_pair(1u, uint8_t{0x0D}));
        }
    }
}

CASE_ROWS(engine_module, checks);

CASE_ROW(engine_module, a_speed_no_module_reads_asked_twice_refuses, k)
{
    check_begin(k, 3, 1, false);
    std::vector<std::pair<uint32_t, uint8_t>> asked;
    for (int i = 0; i < 4; ++i) {
        asked.push_back(next_of(k));
        if (i % 2 == 0) {
            check_silence(k);
        } else {
            reply(k, {0x7F, 0x01, 0x12});
        }
    }
    const std::vector<std::pair<uint32_t, uint8_t>> want{
        {3u, 0x0C}, {1u, 0x0C}, {3u, 0x0C}, {1u, 0x0C}};
    EXPECT_EQ(asked, want) << "the engine module first, each asked twice";
    EXPECT_EQ(next_of(k).second, 0xFF) << "nothing past the rpm";
    EXPECT_EQ(k.result, check_end::no_engine_speed);
    EXPECT_EQ(ecuio_operation::check_verdict(k), check_end::no_engine_speed);

    check_begin(k, UINT32_MAX, 0, false);
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    check_silence(k);
    EXPECT_EQ(next_of(k), std::make_pair(0u, uint8_t{0x0D}));
    check_silence(k);
    EXPECT_EQ(k.result, check_end::no_vehicle_speed) << "a write's";
    check_begin(k, UINT32_MAX, 0, false);
    k.stops_moving = false;
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    check_silence(k);
    EXPECT_EQ(next_of(k).second, 0xFF) << "a dump's speed is asked once";
    EXPECT_EQ(ecuio_operation::check_verdict(k), check_end::none);
}

CASE_ROW(engine_module, the_second_ask_reads_and_the_checks_give_up_unread, k)
{
    check_begin(k, UINT32_MAX, 0, false);
    check_silence(k);
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    EXPECT_TRUE(k.has_rpm);
    EXPECT_EQ(next_of(k).second, 0x0D);
    reply(k, {0x41, 0x0D, 0x00});
    EXPECT_EQ(ecuio_operation::check_verdict(k), check_end::none);
    check_begin(k, UINT32_MAX, 0, false);
    ecuio_operation::check_give_up(k);
    EXPECT_EQ(ecuio_operation::check_verdict(k), check_end::no_engine_speed);
    check_begin(k, UINT32_MAX, 0, false);
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    ecuio_operation::check_give_up(k);
    EXPECT_EQ(ecuio_operation::check_verdict(k), check_end::no_vehicle_speed);
}

CASE_ROW(engine_module, only_a_held_engine_modules_refusal_reads_stopped, k)
{
    check_begin(k, UINT32_MAX, 0, false);
    k.erased = 0;
    reply(k, {0x7F, 0x01, 0x11});
    EXPECT_EQ(next_of(k).second, 0x0D);
    reply(k, {0x7F, 0x01, 0x11});
    EXPECT_EQ(ecuio_operation::check_verdict(k), check_end::none);
    EXPECT_FALSE(k.has_rpm || k.has_kmh) << "a refusal is no reading";
    EXPECT_TRUE(k.rpm_refused && k.kmh_refused);
    check_begin(k, UINT32_MAX, 0, false);
    k.erased = 0;
    reply(k, {0x7F, 0x01, 0x11});
    reply(k, {0x41, 0x0D, 0x00});
    EXPECT_EQ(ecuio_operation::check_verdict(k), check_end::no_engine_speed)
        << "its program answered after: the refusal reads nothing";
    check_begin(k, UINT32_MAX, 0, false);
    k.erased = 0;
    reply(k, {0x7F, 0x01, 0x78});
    check_silence(k);
    check_silence(k);
    EXPECT_EQ(k.result, check_end::no_engine_speed) << "silence, held or not";
    check_begin(k, 3, 0, false);
    k.erased = 3;
    reply(k, {0x7F, 0x01, 0x11});
    EXPECT_EQ(next_of(k), std::make_pair(3u, uint8_t{0x0D}));
    check_begin(k, 3, 0, false);
    reply(k, {0x7F, 0x01, 0x11});
    reply(k, {0x7F, 0x01, 0x11});
    reply(k, {0x7F, 0x01, 0x11});
    reply(k, {0x7F, 0x01, 0x11});
    EXPECT_EQ(k.result, check_end::no_engine_speed) << "an unheld one's";
    check_begin(k, 3, 0, false);
    k.erased = 0;
    reply(k, {0x7F, 0x01, 0x11});
    EXPECT_EQ(next_of(k), std::make_pair(0u, uint8_t{0x0C}))
        << "another module's refusal is no reading";
    check_begin(k, UINT32_MAX, 0, false);
    k.erased = 0;
    reply(k, {0x7F, 0x22, 0x11});
    EXPECT_FALSE(k.has_rpm) << "another service's refusal";
    check_begin(k, UINT32_MAX, 0, false);
    k.erased = 0;
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    reply(k, {0x7F, 0x01, 0x11});
    EXPECT_FALSE(k.has_kmh) << "a program that answers may drive";
}

CASE_ROW(engine_module, any_engine_speed_above_zero_is_running, k)
{
    check_begin(k, UINT32_MAX, 0, false);
    reply(k, {0x41, 0x0C, 0x00, 0x01});
    EXPECT_EQ(k.result, check_end::engine_running);
    EXPECT_EQ(k.rpm, 1u) << "a quarter rpm is one, never zero";
    EXPECT_EQ(next_of(k).second, 0xFF);
    check_begin(k, UINT32_MAX, 0, false);
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    EXPECT_EQ(k.result, check_end::none);
    reply(k, {0x41, 0x0D, 0x01});
    EXPECT_EQ(k.result, check_end::moving);
    EXPECT_EQ(k.kmh, 1u);
}

CASE_ROW(engine_module, an_answer_of_the_wrong_shape_is_no_reading, k)
{
    check_begin(k, UINT32_MAX, 0, false);
    reply(k, {0x41, 0x0C, 0x05});
    EXPECT_FALSE(k.has_rpm);
    EXPECT_EQ(next_of(k).second, 0x0C);
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    reply(k, {0x41, 0x0C, 0x05});
    reply(k, {0x41, 0x0D});
    EXPECT_FALSE(k.has_kmh);
    EXPECT_EQ(k.result, check_end::no_vehicle_speed);
}

CASE_ROW(engine_module, the_ecus_voltage_is_asked_only_where_it_is_listed, k)
{
    check_begin(k, 2, 0, true);
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    reply(k, {0x41, 0x0D, 0x00});
    EXPECT_EQ(next_of(k), std::make_pair(2u, uint8_t{0x40}));
    reply(k, {0x41, 0x40, 0xBF, 0xFF, 0xFF, 0xFF});
    EXPECT_EQ(next_of(k), std::make_pair(0u, uint8_t{0x40}))
        << "the engine module lists no 42";
    reply(k, {0x41, 0x40, 0x40, 0x00, 0x00, 0x00});
    EXPECT_EQ(next_of(k), std::make_pair(0u, uint8_t{0x42}));
    reply(k, {0x41, 0x42, 0x31, 0x38});
    EXPECT_TRUE(k.has_volts);
    EXPECT_EQ(k.volts_mv, 12600u);
    EXPECT_EQ(next_of(k).second, 0xFF);
}

CASE_ROW(engine_module, a_moving_dump_goes_on_to_the_voltage, k)
{
    check_begin(k, UINT32_MAX, 0, true);
    k.stops_moving = false;
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    reply(k, {0x41, 0x0D, 0x0C});
    EXPECT_TRUE(k.moving_seen && k.result == check_end::none);
    EXPECT_EQ(next_of(k), std::make_pair(0u, uint8_t{0x40}));
}

CASE_ROW(engine_module, a_voltage_unanswered_asks_the_next_modules_list, k)
{
    check_begin(k, 2, 0, true);
    reply(k, {0x41, 0x0C, 0x00, 0x00});
    reply(k, {0x41, 0x0D, 0x00});
    reply(k, {0x41, 0x40, 0x40, 0x00, 0x00, 0x00});
    EXPECT_EQ(next_of(k), std::make_pair(2u, uint8_t{0x42}));
    check_silence(k);
    EXPECT_EQ(next_of(k), std::make_pair(0u, uint8_t{0x40}));
    check_silence(k);
    EXPECT_EQ(next_of(k).second, 0xFF);
    EXPECT_FALSE(k.has_volts);
}

TEST(OperationChecksTest, TheEngineModuleIsAskedBeforeTheTarget)
{
    CASE_ROWS_RUN(engine_module);
}
} // namespace

TEST(OperationChecksTest, AKernelReadsBatteryIsJudgedAsADumpsAtItsStart)
{
    using ecuio_operation::volts;
    using ecuio_operation::volts_take;
    volts v;
    v.write = true;
    v.ram_only = true;
    volts_take(v, 11790, false);
    EXPECT_TRUE(v.low_warn) << "the dump's warn under 11.8 V";
    volts_take(v, 11400, false);
    EXPECT_TRUE(v.low_warn);
    EXPECT_FALSE(v.refused_low) << "no write's floor";
    volts_take(v, 11800, false);
    EXPECT_FALSE(v.low_warn) << "nor the write's warn under 12.0 V";
    for (const uint32_t high : {16100u, 24000u}) {
        volts_take(v, high, false);
        EXPECT_TRUE(v.high_warn) << high;
        EXPECT_FALSE(v.refused_high) << "a supply's fault is warned";
    }
    volts_take(v, 11000, true);
    EXPECT_FALSE(v.sagged);
    volts_take(v, 10999, true);
    EXPECT_TRUE(v.sagged) << "a sag warns as a dump's";

    volts write;
    write.write = true;
    volts_take(write, 11900, false);
    EXPECT_TRUE(write.low_warn) << "a write's warn under 12.0 V";
    volts_take(write, 11400, false);
    EXPECT_TRUE(write.refused_low) << "a write's start under 11.5 V";
    volts_take(write, 16100, false);
    EXPECT_TRUE(write.refused_high) << "a write's start over 16 V";
    volts_take(write, 10999, true);
    EXPECT_FALSE(write.sagged) << "a write is judged once, at its start";
}
