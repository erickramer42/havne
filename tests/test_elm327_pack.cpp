
#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/profile.h"
#include "fake_elm327.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace {
#ifdef _WIN32
constexpr char kPort[] = "COM7";
#else
constexpr char kPort[] = "/dev/fake-elm327";
#endif

template <typename Done> bool wait_for(Done done, int ms)
{
    const auto until =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (!done()) {
        if (std::chrono::steady_clock::now() >= until) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

struct Session {
    ecuio_session_t* s = nullptr;
    ~Session() { ecuio_session_destroy(s); }
    ecuio_status_t create(const std::string& query)
    {
        const std::string uri = std::string("elm327://") + kPort + query;
        return ecuio_session_create(uri.c_str(), &s);
    }
};

uint32_t fake_counter(uint32_t fake_elm327::adapter::* field)
{
    uint32_t n = 0;
    fake_elm327::with([&](fake_elm327::adapter& a) { n = a.*field; });
    return n;
}

double median_request_gap_ms(const std::string& query, uint32_t prompt_ms,
                             size_t n)
{
    fake_elm327::installed installed;
    fake_elm327::with([prompt_ms](fake_elm327::adapter& a) {
        a.k.multi_frame_prompt_ms = prompt_ms;
    });
    Session s;
    EXPECT_EQ(s.create(query), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_session_start(s.s), ECUIO_OK);
    EXPECT_TRUE(wait_for(
        [] {
            return fake_counter(&fake_elm327::adapter::requests) >=
                   fake_elm327::adapter::kRecordDepth;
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
    constexpr uint32_t kPromptMs = 200;
    constexpr size_t kLast = 24;
    const double six =
        median_request_gap_ms("?identify=0&diagnose=0", kPromptMs, kLast);
    const double one = median_request_gap_ms(
        "?identify=0&diagnose=0&packframes=1", kPromptMs, kLast);
    EXPECT_GE(six, kPromptMs) << "a pack of six waits out the prompt";
    EXPECT_LT(one, kPromptMs / 2.0) << "a one-frame pack doesn't";
}
