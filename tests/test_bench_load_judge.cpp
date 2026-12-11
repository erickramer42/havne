
#include <gtest/gtest.h>

#include "bench_load_judge.h"

using bench_judge::best;
using bench_judge::kRecordedLoopShareLinux;
using bench_judge::kRecordedLoopShareOther;
using bench_judge::recordedShare;
using bench_judge::recordedShareHolds;

namespace {
const std::vector<double> kUnrecorded = {330000.0, 322000.0, 328000.0};

std::vector<double> recordedAt(double share)
{
    return {330000.0 * share, 322000.0 * share * 0.97, 328000.0 * share * 0.98};
}
}  // namespace
