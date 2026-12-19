//

#ifndef HAVNE_CLI_VIEW_READ_H
#define HAVNE_CLI_VIEW_READ_H

#include "commands.h"
#include "view_axis.h"

#include "ecuio/recording.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cmd {

struct Viewed {
    std::unique_ptr<ecuio_recording_t, RecordingCloser> r;
    ecuio_recording_info_t info{};
    ecuio_recording_signals_t signal_file{};
    ecuio_recording_conditions_t conditions{};
    std::vector<ecuio_recording_signal_t> signals;
    std::vector<uint32_t> shown;
    bool aligned = true;
    uint64_t align_host_us = ECUIO_RECORDING_NONE;
    int64_t offset_us = 0;
    std::string decoded;
    ecuio_stretch_rules_t rules{};

    uint32_t find(const std::string& text, bool* several = nullptr) const
    {
        uint32_t k = UINT32_MAX;
        const bool found =
            ecuio_recording_find_signal(r.get(), text.c_str(), &k) == ECUIO_OK;
        if (several != nullptr) {
            size_t named = 0;
            for (const ecuio_recording_signal_t& s : signals) {
                named +=
                    text == std::string(s.name, strnlen(s.name, sizeof s.name))
                        ? 1u
                        : 0u;
            }
            *several = !found && named > 1;
        }
        return found ? k : UINT32_MAX;
    }
};

ecuio_status_t nth_pull(const Viewed& v, uint32_t n, bool* asked,
                        uint64_t* at_us);

ecuio_status_t closed_stats(const Viewed& v, const uint32_t* ids,
                            uint32_t count, uint64_t from_us, uint64_t to_us,
                            ecuio_recording_stats_t* out);

ecuio_status_t own_columns(const Viewed& v, const cli::Axis& axis,
                           std::vector<ecuio_recording_column_t>& cols,
                           std::vector<double>& means);

ecuio_status_t add_end(const Viewed& v, const cli::Window& w,
                       std::vector<ecuio_recording_column_t>& cols);

ecuio_status_t column_means(const Viewed& v, const cli::Window& w,
                            const cli::Axis& axis,
                            const std::vector<ecuio_recording_column_t>& cols,
                            std::vector<double>& means);

const double* delta_source(const std::vector<Viewed>& views, uint32_t i,
                           uint32_t k, uint32_t columns,
                           const std::vector<std::vector<double>>& kept,
                           std::vector<std::vector<uint32_t>>& pairs,
                           uint32_t* from);

}

#endif
