#include "../plugin/plugin_kernel_support.h"
#include "../sim/sim_kernel_image.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace session_operation;
using engine_talk_test::kMs;
using kernel_test::Kernel;

constexpr uint32_t kBytes = 0x4000;
constexpr uint16_t kBlock = 0x22;
constexpr int64_t kHeldUs = 6000 * kMs;
constexpr int64_t kBurstUs = 150 * kMs;
constexpr int64_t kEveryUs = 2000 * kMs;
const std::vector<size_t> kHeldAt = {100, 250, 400};
const char kNoKeepAlive[] = R"([{"request": "10 82"}])";

conversation_test::Made long_read(const std::string& functional = {},
                                  const char* more = "")
{
    Kernel k;
    k.blob.resize(2000);
    EXPECT_EQ(ecuio_sim_kernel_image(k.blob.data(), 2000), 2000u);
    if (!functional.empty()) {
        k.functional = functional;
    }
    k.ranges =
        R"({"step": "upload", "name": "code", "session": "programming", )"
        R"("address": "00080000", "bytes": )" +
        std::to_string(kBytes) +
        R"(, "address_bytes": 4, "size_bytes": 4, "dfi": "00"})" + more;
    conversation_test::Made m = made();
    m.operations = k.json();
    m.memory = k.map.json();
    m.files_extra = R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(k.blob) + "\"}";
    return m;
}

bool is_block_ask(const Bytes& q)
{
    return q.size() == 2 && q[0] == 0x36;
}

void hold_blocks(Bench& b, std::vector<int64_t>* asked_at)
{
    b.steps_while_out = true;
    b.node.s.kernel.on = true;
    b.node.s.memory.faults.block = kBlock;
    auto nth = std::make_shared<size_t>(0);
    b.script = [&b, asked_at, nth](const Bytes& q, size_t, Answer* out) {
        if (!is_block_ask(q) || !b.node.s.kernel.running) {
            return false;
        }
        const size_t n = ++*nth;
        if (std::find(kHeldAt.begin(), kHeldAt.end(), n) == kHeldAt.end()) {
            out->frames = {b.node.ask(q)};
            out->first_us = kBurstUs;
            return true;
        }
        asked_at->push_back(b.now);
        const Bytes wait = {0x7F, 0x36, 0x78};
        out->frames = {wait, wait, wait, b.node.ask(q)};
        out->pending_us = kHeldUs / 3;
        return true;
    };
}

size_t keepalives_in(const Bench& b, int64_t from, int64_t to)
{
    size_t n = 0;
    for (size_t i = 0; i < b.functional.size(); ++i) {
        n += b.functional[i].second == Bytes{0x3E, 0x80} &&
                     b.functional_at[i] > from && b.functional_at[i] <= to
                 ? 1u
                 : 0u;
    }
    return n;
}

ecuio_status_t start_read(Bench& b)
{
    const ecuio_operation_request_t q = request(ECUIO_OPERATION_MAY_UNLOCK);
    return ecuio_session_operation_start(b.s, &q, b.folder.str().c_str());
}
} // namespace

TEST(SessionOperationTest,
     TheKeepAliveHoldsTheProgrammingSessionThroughLongWaits)
{
    {
        SCOPED_TRACE("with no keep-alive the first long wait loses it");
        Bench quiet;
        std::vector<int64_t> lost;
        hold_blocks(quiet, &lost);
        ASSERT_NO_FATAL_FAILURE(quiet.start(long_read(kNoKeepAlive)));
        ASSERT_EQ(start_read(quiet), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t ended = quiet.until_ended(20000);
        EXPECT_NE(ended.end, ECUIO_OPERATION_END_SAVED) << ended.words;
        EXPECT_EQ(lost.size(), 1u) << ended.words;
        EXPECT_EQ(keepalives_in(quiet, 0, quiet.now), 0u);
        EXPECT_FALSE(quiet.node.s.programming) << "S3 ran out";
        EXPECT_TRUE(quiet.files().empty());
    }
    Bench b;
    std::vector<int64_t> held;
    hold_blocks(b, &held);
    ASSERT_NO_FATAL_FAILURE(b.start(long_read()));
    ASSERT_EQ(start_read(b), ECUIO_OK) << ecuio_last_error_detail();
    const int64_t began = b.now;
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    ASSERT_EQ(held.size(), kHeldAt.size());
    EXPECT_GT(b.now - began, 3 * ECUIO_SIM_S3_US);
    for (const int64_t t : held) {
        EXPECT_GE(keepalives_in(b, t, t + kHeldUs), 2u)
            << "the module's S3 outlasted by its wait at " << t;
    }
    size_t first = 0;
    while (first < b.functional.size() &&
           b.functional[first].second != Bytes{0x3E, 0x80}) {
        ++first;
    }
    ASSERT_LT(first, b.functional.size());
    for (size_t i = first + 1; i < b.functional.size(); ++i) {
        const int64_t at = b.functional_at[i];
        EXPECT_LE(at - b.functional_at[i - 1],
                  kEveryUs + kEveryUs / 4 + 2 * ECUIO_ENGINE_GAP_US + 100 * kMs)
            << i;
        const size_t last = b.functional_after[i] - 1;
        const bool waiting = std::any_of(held.begin(), held.end(),
                                         [at](int64_t t) {
                                             return at > t && at <= t + kHeldUs;
                                         });
        if (!waiting && is_block_ask(b.sent[last])) {
            EXPECT_GE(at - b.sent_at[last], kBurstUs)
                << i << ": never while a block's reply streams in";
        }
    }
    size_t blocks = 0;
    for (const Bytes& q : b.sent) {
        blocks += is_block_ask(q) ? 1u : 0u;
    }
    EXPECT_EQ(blocks, kBytes / (kBlock - 2u))
        << "the code read once, no block asked again";
    EXPECT_EQ(b.node.s.kernel.downloads, 1u);
    EXPECT_EQ(b.node.s.kernel.starts, 1u);
    const std::vector<std::string> names = b.files();
    ASSERT_EQ(names.size(), 1u);
    EXPECT_EQ(image_at((b.folder.path / names[0]).generic_u8string()),
              memory_of(ECUIO_SIM_DEFAULT_VIN, 0x00080000, kBytes));
}

TEST(SessionOperationTest, TheKeepAliveEndsAtTheLastBlock)
{
    Bench b;
    b.steps_while_out = true;
    b.node.s.kernel.on = true;
    b.script = [&b](const Bytes& q, size_t, Answer* out) {
        if (q != Bytes{0x37}) {
            return false;
        }
        const Bytes wait = {0x7F, 0x37, 0x78};
        out->frames = {wait, wait, wait, b.node.ask(q)};
        out->pending_us = 1500 * kMs;
        return true;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(
        long_read({}, R"(, {"step": "upload", "name": "data", "session": )"
                      R"("programming", "address": "00088000", "bytes": 4096, )"
                      R"("address_bytes": 4, "size_bytes": 4, "dfi": "00"})")));
    ASSERT_EQ(start_read(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const auto opened =
        std::find_if(b.sent.begin(), b.sent.end(),
                     [](const Bytes& q) { return q[0] == 0x35; });
    const size_t first_exit = static_cast<size_t>(
        std::find(opened, b.sent.end(), Bytes{0x37}) - b.sent.begin());
    size_t last = 0;
    for (size_t i = 0; i < b.sent.size(); ++i) {
        last = is_block_ask(b.sent[i]) ? i : last;
    }
    ASSERT_LT(first_exit, last) << "two ranges";
    size_t between = 0;
    for (size_t i = 0; i < b.functional.size(); ++i) {
        if (b.functional[i].second != Bytes{0x3E, 0x80}) {
            continue;
        }
        between += b.functional_after[i] == first_exit + 1 ? 1u : 0u;
        EXPECT_LE(b.functional_after[i], last)
            << "a keep-alive after the last 36, at " << b.functional_at[i];
    }
    EXPECT_GT(between, 0u) << "kept through the first range's 37";
}
