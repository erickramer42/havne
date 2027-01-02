
#include "signallistmodel.h"
#include "bridge/sessionbridge.h"

#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <limits>

bool SignalListModel::plotted(const Entry& e)
{
    return e.subscribed && !e.isText && !e.hidden && e.histCount != 0;
}

qint64 SignalListModel::newestMs() const
{
    qint64 newest = -1;
    for (const Entry& e : m_entries) {
        if (plotted(e)) {
            const uint32_t last = (e.histHead + HistoryCapacity - 1) % HistoryCapacity;
            newest = std::max(newest, e.history[last].timestampMs);
        }
    }
    return newest;
}

qint64 SignalListModel::nowMs() const
{
    return m_clock.elapsed();
}

QVariantList SignalListModel::chartData(qint64 windowMs, int columns, qint64 endMs) const
{
    const qint64 newest = std::max(newestMs(), endMs);
    const qint64 from = windowMs > 0 ? newest - windowMs
                                     : std::numeric_limits<qint64>::min();
    const double sliceMs = (windowMs > 0 && columns > 0)
                               ? static_cast<double>(windowMs) / columns : 0.0;

    QVariantList out;
    for (size_t row = 0; row < m_entries.size(); ++row) {
        const Entry& e = m_entries[row];
        if (!plotted(e)) continue;

        const ecuio_display_value_t now = shown(e, e.value);
        QVariantMap m;
        m["id"] = e.id;
        m["row"] = static_cast<int>(row);
        m["name"] = QString::fromUtf8(e.name);
        m["unit"] = QString::fromUtf8(now.unit);
        m["decimals"] = static_cast<int>(now.decimal_places);
        m["value"] = now.value;

        QVariantList samples;
        for (const Sample* s : sliced(e, from, sliceMs)) {
            samples.append(static_cast<double>(s->timestampMs));
            samples.append(now.converted ? shown(e, s->value).value : s->value);
        }
        if (samples.isEmpty()) {
            continue;
        }
        m["samples"] = samples;
        out.append(m);
    }
    return out;
}

std::vector<const SignalListModel::Sample*>
SignalListModel::sliced(const Entry& e, qint64 from, double sliceMs,
                        qint64 breakMs)
{
    std::vector<const Sample*> out;
    const Sample* low = nullptr;
    const Sample* high = nullptr;
    const auto flush = [&]() {
        if (low != nullptr) {
            const Sample* a =
                low->timestampMs <= high->timestampMs ? low : high;
            const Sample* b = a == low ? high : low;
            out.push_back(a);
            if (b != a) {
                out.push_back(b);
            }
        }
        low = high = nullptr;
    };
    const uint32_t start = (e.histCount == HistoryCapacity) ? e.histHead : 0;
    qint64 slice = -1;
    const Sample* last = nullptr;
    bool lastOut = false;
    for (uint32_t i = 0; i < e.histCount; ++i) {
        const Sample& s = e.history[(start + i) % HistoryCapacity];
        if (s.timestampMs < from) {
            continue;
        }
        if (breakMs > 0) {
            const bool stalled =
                last != nullptr && s.timestampMs - last->timestampMs > breakMs;
            const bool number = std::isfinite(s.value);
            if (stalled || !number) {
                flush();
                slice = -1;
            }
            if (stalled) {
                out.push_back(nullptr);
            }
            last = &s;
            lastOut = !number;
            if (!number) {
                out.push_back(&s);
                continue;
            }
        }
        last = &s;
        if (sliceMs <= 0.0) {
            out.push_back(&s);
            continue;
        }
        const qint64 k = static_cast<qint64>(
            std::floor(static_cast<double>(s.timestampMs) / sliceMs));
        if (k != slice) {
            flush();
            slice = k;
        }
        if (low == nullptr || s.value < low->value) {
            low = &s;
        }
        if (high == nullptr || s.value > high->value) {
            high = &s;
        }
    }
    if (sliceMs > 0.0) {
        if (last != nullptr && !lastOut && last != low && last != high) {
            flush();
            out.push_back(last);
        } else {
            flush();
        }
    }
    return out;
}

QList<double> SignalListModel::trace(int id, qint64 windowMs, int columns) const
{
    QList<double> out;
    if (id < 0 || id > 0xFFFF) {
        return out;
    }
    const int row = m_rowOfId.value(static_cast<uint16_t>(id), -1);
    if (row < 0) {
        return out;
    }
    const Entry& e = m_entries[static_cast<size_t>(row)];
    if (e.isText || e.histCount == 0) {
        return out;
    }
    const uint32_t newest =
        (e.histHead + HistoryCapacity - 1) % HistoryCapacity;
    const qint64 from = windowMs > 0 ? e.history[newest].timestampMs - windowMs
                                     : std::numeric_limits<qint64>::min();
    const double sliceMs = (windowMs > 0 && columns > 0)
                               ? static_cast<double>(windowMs) / columns
                               : 0.0;
    const bool converted = shown(e, e.value).converted;
    const std::vector<const Sample*> picked =
        sliced(e, from, sliceMs, SessionBridge::valueStaleMs());
    out.reserve(static_cast<qsizetype>(picked.size() * 2));
    double lastTs = 0.0;
    for (const Sample* s : picked) {
        if (s == nullptr) {
            out.append(lastTs);
            out.append(std::numeric_limits<double>::quiet_NaN());
            continue;
        }
        lastTs = static_cast<double>(s->timestampMs);
        out.append(lastTs);
        out.append(converted ? shown(e, s->value).value : s->value);
    }
    return out;
}
