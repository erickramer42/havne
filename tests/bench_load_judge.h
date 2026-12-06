
#pragma once

#include <algorithm>
#include <vector>

namespace bench_judge {
constexpr double kRecordedLoopShareLinux = 0.66;
constexpr double kRecordedLoopShareOther = 0.6;

constexpr double minRecordedLoopShare()
{
#if defined(__linux__) && !defined(__ANDROID__)
    return kRecordedLoopShareLinux;
#else
    return kRecordedLoopShareOther;
#endif
}

inline double best(const std::vector<double>& rates)
{
    return rates.empty() ? 0.0 : *std::max_element(rates.begin(), rates.end());
}

inline double recordedShare(const std::vector<double>& recorded,
                            const std::vector<double>& unrecorded)
{
    const double base = best(unrecorded);
    return base > 0.0 ? best(recorded) / base : 0.0;
}

inline bool recordedShareHolds(double share, double floor)
{
    return share >= floor;
}
}  // namespace bench_judge
