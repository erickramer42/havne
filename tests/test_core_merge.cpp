// File/layer: tests/test_core_merge.cpp | GTest, UNIT tier, headless CI job
// Testing: UNIT: MergeSessionTest (test_core)
//
// ecuio_signal_file_merge where test_core holds the seam (ADR-0065
// section 9): every allocation of a merge failed once, and a session on
// a merged set decoding a value from each part.

#include "core_test_support.h"

#include <ecuio/signal_sets.h>
#include <ecuio/signals.h>

#include <string>

using namespace core_test;

void fail_new_on_this_thread(unsigned long n);
unsigned long news_on_this_thread();

namespace {

const char* const kFirst = R"({"havne_signals": 2, "name": "First",
 "source": {"name": "Havne's tests", "license": "CC-BY-SA-4.0"},
 "extends": "obd2",
 "ecus": [{"id": "pcm", "rx": "7E8"}, {"id": "tcm", "rx": "7E9", "name": "Transaxle"}],
 "signals": [
 {"key": "oil", "name": "Oil", "read": {"service": "22", "number": "D100"},
  "field": {"byte": 0}, "unit": "deg C"},
 {"key": "gear", "name": "Gear", "kind": "enum", "ecu": "tcm",
  "read": {"service": "22", "number": "D200"}, "field": {"byte": 0},
  "values": {"0": "Park", "1": "Drive"}},
 {"key": "old", "name": "Old", "ecu": "tcm",
  "read": {"service": "22", "number": "D201"}, "field": {"byte": 0}},
 {"key": "double", "name": "Double", "kind": "computed", "expr": "oil * 2"}]})";

const char* const kSecond = R"({"havne_signals": 3, "name": "Second",
 "source": {"name": "Havne's tests"}, "needs": ["oil", "absent"],
 "ecus": [{"id": "trans", "rx": "7E9"}],
 "signals": [
 {"key": "fresh", "name": "Fresh", "read": {"service": "22", "number": "D201"},
  "field": {"byte": 0}},
 {"key": "sum", "name": "Sum", "kind": "computed", "expr": "oil + fresh"},
 {"key": "lost", "name": "Lost", "kind": "computed", "expr": "absent + 1"}]})";

ecuio_signal_file_t* loaded(const char* text)
{
    ecuio_signal_file_t* f = nullptr;
    EXPECT_EQ(ecuio_signal_file_load(text, std::strlen(text), &f), ECUIO_OK)
        << ecuio_last_error_detail();
    return f;
}

std::string text_of(const ecuio_signal_file_t* f)
{
    size_t length = 0;
    const char* text = ecuio_signal_file_text(f, &length);
    return std::string(text, length);
}

} // namespace

/* Every allocation of a merge failed in turn: the call answers OK with
 * the whole set or OUT_OF_MEMORY with none, and throws nothing */
TEST(MergeSessionTest, EveryAllocationFailedOnceIsOutOfMemoryOrTheWholeSet)
{
    ecuio_signal_file_t* first = loaded(kFirst);
    ecuio_signal_file_t* second = loaded(kSecond);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    const ecuio_signal_file_t* parts[] = {first, second};

    ecuio_signal_file_t* whole = nullptr;
    const unsigned long before = news_on_this_thread();
    ASSERT_EQ(ecuio_signal_file_merge(parts, 2, nullptr, &whole), ECUIO_OK)
        << ecuio_last_error_detail();
    const unsigned long news = news_on_this_thread() - before;
    const std::string text = text_of(whole);
    const uint32_t notes = ecuio_signal_file_note_count(whole);
    EXPECT_EQ(notes, 2u) << "a replacement and a signal left out";
    ecuio_signal_file_free(whole);
    ASSERT_GT(news, 100u);

    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        ecuio_signal_file_t* out = reinterpret_cast<ecuio_signal_file_t*>(1);
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        fail_new_on_this_thread(n);
        try {
            rc = ecuio_signal_file_merge(parts, 2, nullptr, &out);
        } catch (...) {
            threw = true;
        }
        fail_new_on_this_thread(0);
        ASSERT_FALSE(threw) << "the merge threw at allocation " << n;
        if (rc == ECUIO_OK) {
            ASSERT_NE(out, nullptr) << "at " << n;
            ASSERT_EQ(text_of(out), text) << "at " << n;
            ASSERT_EQ(ecuio_signal_file_note_count(out), notes) << "at " << n;
            ecuio_signal_file_free(out);
        } else {
            ++refused;
            ASSERT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            ASSERT_EQ(out, nullptr) << "at " << n;
        }
    }
    EXPECT_GT(refused, news / 2) << "most allocations are needed";
    ecuio_signal_file_free(first);
    ecuio_signal_file_free(second);
}
