
#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "../../fakes/fake_elm327.h"
#include "test_elm327_support.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace {
double median_request_gap_ms(const std::string& query, uint32_t prompt_ms,
                             size_t n)
{
    fake_elm327::installed installed;
    fake_elm327::with([prompt_ms](fake_elm327::adapter& a) {
        a.k.multi_frame_prompt_ms_before_fw_1_1_12_447 = prompt_ms;
    });
    Session s;
    EXPECT_EQ(s.create(uri(query)), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_session_start(s.s), ECUIO_OK);
    EXPECT_TRUE(wait_for(
        [] {
            return on_fake<uint32_t>([](fake_elm327::adapter& a) {
                       return a.requests;
                   }) >= fake_elm327::adapter::kRecordDepth;
        },
        20000));
    std::vector<int64_t> at;
    fake_elm327::with([&](fake_elm327::adapter& a) {
        at.assign(a.request_us, a.request_us + a.kRecordDepth);
    });
    std::vector<int64_t> gaps;
    for (size_t i = at.size() - n; i < at.size(); ++i) {
        gaps.push_back(at[i] - at[i - 1]);
    }
    std::sort(gaps.begin(), gaps.end());
    return static_cast<double>(gaps[gaps.size() / 2]) / 1000.0;
}
} // namespace

TEST(Elm327PackTest, OneFramePacksMissTheVxsLatePrompt)
{
    constexpr uint32_t kOldFwPromptMs = 200;
    constexpr size_t kLast = 24;
    const double six =
        median_request_gap_ms("?identify=0&diagnose=0", kOldFwPromptMs, kLast);
    const double one = median_request_gap_ms(
        "?identify=0&diagnose=0&packframes=1", kOldFwPromptMs, kLast);
    EXPECT_GE(six, kOldFwPromptMs) << "a pack of six waits out the prompt";
    EXPECT_LT(one, kOldFwPromptMs / 2.0) << "a one-frame pack doesn't";
}
