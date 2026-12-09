//

#include "view_read.h"
#include "view_lines.h"
#include "signal_pairs.h"

#include "common.h"

namespace cmd {

ecuio_status_t nth_pull(const Viewed& v, uint32_t n, bool* asked,
                        uint64_t* at_us)
{
    ecuio_stretch_rules_t rules = v.rules;
    rules.kinds = ECUIO_STRETCH_PULLS;
    const uint64_t end = v.info.duration_us + 1;
    uint32_t count = 0;
    ecuio_status_t rc = ecuio_recording_stretches_with(
        v.r.get(), &rules, 0, end, view_interrupted, asked, nullptr, 0, &count);
    if (rc != ECUIO_OK || count < n) {
        return rc;
    }
    std::vector<ecuio_recording_stretch_t> found(n);
    bool second = false;
    rc = ecuio_recording_stretches_with(v.r.get(), &rules, 0, end,
                                        view_second_interrupted, &second,
                                        found.data(), n, &count);
    if (rc == ECUIO_OK && count >= n) {
        *at_us = found[n - 1].from_us;
    }
    return rc;
}

ecuio_status_t closed_stats(const Viewed& v, const uint32_t* ids,
                            uint32_t count, uint64_t from_us, uint64_t to_us,
                            ecuio_recording_stats_t* out)
{
    if (from_us < to_us) {
        return ecuio_recording_stats(v.r.get(), ids, count, from_us, to_us,
                                     out);
    }
    std::vector<ecuio_recording_column_t> cols(count);
    const ecuio_status_t rc = ecuio_recording_query(
        v.r.get(), ids, count, from_us, from_us + 1, cols.data(), 1);
    for (uint32_t k = 0; rc == ECUIO_OK && k < count; ++k) {
        const bool text =
            (v.signals[ids[k]].flags & ECUIO_RECORDING_SIGNAL_TEXT) != 0;
        out[k] = cli::stats_of_instant(cols[k], text, from_us);
    }
    return rc;
}

ecuio_status_t own_columns(const Viewed& v, const cli::Axis& axis,
                           std::vector<ecuio_recording_column_t>& cols,
                           std::vector<double>& means)
{
    const size_t signals = v.shown.size();
    cols.assign(signals * axis.columns, {});
    std::vector<ecuio_recording_stats_t> stats(signals);
    for (uint32_t c = 0; c < axis.columns; ++c) {
        uint64_t from = 0;
        uint64_t to = 0;
        if (!cli::own_span(axis, v.offset_us, c, from, to)) {
            continue;
        }
        const ecuio_status_t rc =
            closed_stats(v, v.shown.data(), static_cast<uint32_t>(signals),
                         from, to, stats.data());
        if (rc != ECUIO_OK) {
            return rc;
        }
        for (size_t n = 0; n < signals; ++n) {
            cols[n * axis.columns + c] = cli::column_of_stats(stats[n]);
            means[n * axis.columns + c] = stats[n].mean;
        }
    }
    return ECUIO_OK;
}

ecuio_status_t add_end(const Viewed& v, const cli::Window& w,
                       std::vector<ecuio_recording_column_t>& cols)
{
    const size_t signals = v.shown.size();
    std::vector<ecuio_recording_column_t> got(signals);
    const ecuio_status_t rc = ecuio_recording_query(
        v.r.get(), v.shown.data(), static_cast<uint32_t>(signals), w.t1_us,
        w.t1_us + 1, got.data(), 1);
    for (size_t n = 0; rc == ECUIO_OK && n < signals; ++n) {
        cli::add_column(cols[(n + 1) * w.count - 1], got[n]);
    }
    return rc;
}

ecuio_status_t column_means(const Viewed& v, const cli::Window& w,
                            const cli::Axis& axis,
                            const std::vector<ecuio_recording_column_t>& cols,
                            std::vector<double>& means)
{
    const uint32_t axis_columns = axis.columns;
    const bool ends = cli::query_leaves_end(w, axis);
    const uint32_t partial = w.partial ? 1 : 0;
    std::vector<uint32_t> ids;
    std::vector<size_t> rows;
    std::vector<ecuio_recording_stats_t> stats;
    for (uint32_t j = 0; j < w.count; ++j) {
        ids.clear();
        rows.clear();
        for (size_t n = 0; n < v.shown.size(); ++n) {
            const ecuio_recording_signal_t& s = v.signals[v.shown[n]];
            double mean = NAN;
            if ((s.flags & ECUIO_RECORDING_SIGNAL_TEXT) != 0) {
                continue;
            }
            if (cli::mean_of_column(cols[n * w.count + j], mean)) {
                means[n * axis_columns + w.first + j] = mean;
            } else {
                ids.push_back(v.shown[n]);
                rows.push_back(n);
            }
        }
        uint64_t from = 0;
        uint64_t to = 0;
        bool spans = partial != 0 && j == 0
                         ? cli::column_span(0, w.partial_t1_us, 1, 0, from, to)
                         : cli::column_span(w.t0_us, w.t1_us, w.count - partial,
                                            j - partial, from, to);
        if (ends && j + 1 == w.count) {
            from = spans ? from : w.t1_us;
            to = w.t1_us;
            spans = true;
        }
        if (ids.empty() || !spans || from >= to) {
            continue;
        }
        stats.assign(ids.size(), ecuio_recording_stats_t{});
        const ecuio_status_t rc = ecuio_recording_stats(
            v.r.get(), ids.data(), static_cast<uint32_t>(ids.size()), from, to,
            stats.data());
        if (rc != ECUIO_OK) {
            return rc;
        }
        for (size_t k = 0; k < ids.size(); ++k) {
            means[rows[k] * axis_columns + w.first + j] = stats[k].mean;
        }
    }
    return ECUIO_OK;
}

const double* delta_source(const std::vector<Viewed>& views, uint32_t i,
                           uint32_t k, uint32_t columns,
                           const std::vector<std::vector<double>>& kept,
                           std::vector<std::vector<uint32_t>>& pairs,
                           uint32_t* from)
{
    const Viewed& v = views[i];
    for (uint32_t j = 0; j < i; ++j) {
        const Viewed& u = views[j];
        if (kept[j].empty()) {
            continue;
        }
        if (pairs[j].empty()) {
            pairs[j] = cli::pair_signals(
                static_cast<uint32_t>(v.signals.size()),
                [&](uint32_t n) -> const auto& { return v.signals[n]; },
                static_cast<uint32_t>(u.signals.size()),
                [&](uint32_t n) -> const auto& { return u.signals[n]; });
        }
        const uint32_t t = pairs[j][k];
        const auto at = std::find(u.shown.begin(), u.shown.end(), t);
        if (at == u.shown.end() ||
            (u.signals[t].flags & ECUIO_RECORDING_SIGNAL_TEXT) != 0 ||
            !cli::same_unit(v.signals[k], u.signals[t])) {
            continue;
        }
        *from = j;
        return kept[j].data() +
               static_cast<size_t>(at - u.shown.begin()) * columns;
    }
    return nullptr;
}

}
