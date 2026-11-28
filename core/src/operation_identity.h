#ifndef ECUIO_OPERATION_IDENTITY_H
#define ECUIO_OPERATION_IDENTITY_H

#include "ecuio/dump.h"
#include "operation_plan.h"

#include <atomic>
#include <string>

namespace ecuio_operation {

enum class identity : uint8_t { unchecked, match, mismatch };

/* Only what core read of the module and what the plan declares */
struct identity_inputs {
    const plan* p = nullptr;
    const ecuio_dump_info_t* record = nullptr; /* nullptr for a raw image */
};

/* TEST-ONLY: 0 none, else 1 + the verdict */
extern std::atomic<int> identity_test_verdict;

/* Unchecked until core reads the module's ids: no default stands in */
inline identity judge_identity(const identity_inputs& in, std::string* why)
{
    (void)in;
    const int v = identity_test_verdict.load(std::memory_order_relaxed);
    if (v == 1 + static_cast<int>(identity::mismatch)) {
        *why = "the image's module isn't this one";
        return identity::mismatch;
    }
    return v == 1 + static_cast<int>(identity::match) ? identity::match
                                                      : identity::unchecked;
}

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_IDENTITY_H */
