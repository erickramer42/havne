#include "pacing_bench.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {
uint16_t id_of(const char* name)
{
    const ecuio_signal_set_t* set = nullptr;
    if (ecuio_profile_lookup("obd2", &set) != ECUIO_OK) {
        return 0;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        if (std::strcmp(set->defs[i].name, name) == 0) {
            return set->defs[i].id;
        }
    }
    return 0;
}

pacing::adapter_model vx_j2534()
{
    return pacing::adapter_model{};
}

pacing::adapter_model socketcan()
{
    pacing::adapter_model m;
    m.kind = pacing::adapter::socketcan;
    m.deliver_us = 0;
    return m;
}

struct row {
    row(const char* l, const pacing::adapter_model& m, int64_t gap, bool p,
        std::vector<uint16_t> pk, uint8_t frames = 0,
        std::vector<uint8_t> sup = {})
        : label(l), model(m), gap_ms(gap), pack(p), picks(std::move(pk)),
          pack_frames(frames), supported(std::move(sup))
    {}
    const char* label;
    pacing::adapter_model model;
    int64_t gap_ms;
    bool pack;
    std::vector<uint16_t> picks;
    uint8_t pack_frames;
    std::vector<uint8_t> supported;
};

pacing::bench_config config_of(const row& r, int64_t seconds)
{
    pacing::bench_config cfg;
    cfg.model = r.model;
    cfg.params.gap_us = r.gap_ms < 0 ? -1 : r.gap_ms * 1000;
    cfg.params.pack = r.pack;
    cfg.params.pack_frames = r.pack_frames;
    cfg.timing = pacing::car_idle();
    cfg.picks = r.picks;
    cfg.supported = r.supported;
    cfg.seconds = seconds;
    return cfg;
}

void print(const row& r, int64_t seconds)
{
    pacing::bench b(config_of(r, seconds));
    std::string why;
    if (!b.open(&why)) {
        std::printf("%-32s refused: %s\n", r.label, why.c_str());
        return;
    }
    const pacing::bench_result res = b.run();
    const cli::SummaryFigures f = cli::summary_figures(res.tally, r.picks);
    std::printf("%-32s %8.1f %8.1f %8.2f %4u %9.1f %9.1f %6llu\n", r.label,
                res.requests_per_s(), res.values_per_s(),
                f.signals > 0 ? res.values_per_s() / f.signals : 0.0, f.signals,
                f.median_p50_us / 1000.0, f.worst_p50_us / 1000.0,
                static_cast<unsigned long long>(res.timeouts));
}

struct module_spec {
    uint32_t rx;
    uint32_t rows;
    uint16_t text;
    uint32_t word_rows = 0;
    bool byte = false;
};

class modules
{
public:
    modules(const char* name, const std::vector<module_spec>& specs)
        : m_name(name)
    {
        for (uint32_t m = 0; m < specs.size(); ++m) {
            const module_spec& s = specs[m];
            m_channels.push_back(
                ecuio_channel_decl_t{s.rx, s.rx - 8, 0, 0, {}});
            for (uint32_t k = 0; k < s.rows; ++k) {
                const bool word = s.text == 0 || k < s.word_rows;
                m_defs.push_back(
                    did_def(m, s.rx, k, word ? 0 : s.text, s.byte));
            }
        }
        m_set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        m_set.count = static_cast<uint32_t>(m_defs.size());
        m_set.defs = m_defs.data();
        m_set.channel_count = static_cast<uint32_t>(m_channels.size());
        m_set.channels = m_channels.data();
        m_ok = ecuio_profile_register(m_name, &m_set, nullptr) == ECUIO_OK;
    }
    ~modules() { (void)ecuio_profile_unregister(m_name); }
    modules(const modules&) = delete;
    modules& operator=(const modules&) = delete;
    bool ok() const { return m_ok; }
    const char* name() const { return m_name; }

private:
    ecuio_signal_def_t did_def(uint32_t m, uint32_t rx, uint32_t k,
                               uint16_t text, bool byte)
    {
        ecuio_signal_def_t d{};
        d.id = static_cast<uint16_t>(m_defs.size() + 1);
        d.message_id = rx;
        d.mux_length = 3;
        d.mux_key = 0x62D200u | (m << 6) | k;
        d.kind = ECUIO_VALUE_UINT;
        if (text != 0) {
            d.kind = ECUIO_VALUE_TEXT;
        }
        d.byte_order = ECUIO_BYTE_ORDER_BE;
        d.start_byte = 3;
        d.bit_length = text != 0 ? 0 : byte ? 8 : 16;
        d.byte_length = text;
        d.scale = 1.0;
        std::snprintf(d.name, sizeof d.name, "M%X D%02u", m, k);
        return d;
    }

    const char* m_name;
    std::vector<ecuio_signal_def_t> m_defs;
    std::vector<ecuio_channel_decl_t> m_channels;
    ecuio_signal_set_t m_set{};
    bool m_ok = false;
};

std::vector<module_spec> four_specs(bool mixed)
{
    return {{0x7E8, 40, 0},
            {0x7E9, 20, 10, mixed ? 10u : 0u},
            {0x7EA, 8, 16},
            {0x7EB, 4, 0, 0, true}};
}

pacing::bench_config four_config(const char* profile, int64_t seconds,
                                 uint64_t seed)
{
    pacing::bench_config cfg;
    cfg.profile = profile;
    cfg.model = vx_j2534();
    cfg.model.lost_under_segments = true;
    cfg.timing = pacing::car_idle();
    cfg.timing.seed = seed;
    cfg.params.identify = false;
    cfg.params.diagnose = false;
    cfg.seconds = seconds;
    return cfg;
}

void print_four(const char* label, bool mixed, int64_t seconds)
{
    const modules set("pacing-four", four_specs(mixed));
    pacing::bench b(four_config(set.name(), seconds, 1));
    std::string why;
    if (!set.ok() || !b.open(&why)) {
        std::printf("%-32s refused: %s\n", label, why.c_str());
        return;
    }
    const pacing::bench_result res = b.run();
    const cli::SummaryFigures f = cli::summary_figures(res.tally, {});
    std::printf("%-32s %8.1f %8.1f %4u %9.1f %9.1f %9.1f %5llu %5llu\n",
                label, res.requests_per_s(), res.values_per_s(), f.signals,
                f.median_p50_us / 1000.0, f.worst_p50_us / 1000.0,
                f.worst_p99_us / 1000.0,
                static_cast<unsigned long long>(res.lost),
                static_cast<unsigned long long>(res.timeouts));
}

struct car_row {
    row shape;
    double car;
};

void print_car(const car_row& c)
{
    pacing::bench_config cfg = config_of(c.shape, 60);
    cfg.timing = pacing::car_1118();
    pacing::bench b(cfg);
    std::string why;
    if (!b.open(&why)) {
        std::printf("%-32s refused: %s\n", c.shape.label, why.c_str());
        return;
    }
    const pacing::bench_result res = b.run();
    const double model = res.requests_per_s();
    std::printf("%-32s %8.1f %8.1f %+7.1f%% %9.1f %9.1f\n", c.shape.label,
                model, c.car, 100.0 * (model - c.car) / c.car,
                cli::summary_figures(res.tally, {}).worst_p50_us / 1000.0,
                res.values_per_s());
}

pacing::sim_timing replies_at(double p50_ms, double p99_ms)
{
    pacing::sim_timing t = pacing::car_idle();
    t.p50_us = static_cast<int64_t>(p50_ms * 1000);
    t.p99_us = static_cast<int64_t>(p99_ms * 1000);
    return t;
}

struct t6_row {
    const char* label;
    std::vector<module_spec> specs;
    pacing::adapter_model model;
    int64_t gap_ms;
    size_t summed;
    double car;
};

void print_t6(const t6_row& r, int64_t seconds)
{
    const modules set("pacing-t6", r.specs);
    pacing::bench_config cfg;
    cfg.profile = set.name();
    cfg.model = r.model;
    cfg.params.gap_us = r.gap_ms < 0 ? -1 : r.gap_ms * 1000;
    cfg.timing = pacing::car_1118();
    cfg.module_timing = {{0x728, replies_at(12.5, 20.0)},
                         {0x768, replies_at(19.5, 26.0)}};
    cfg.seconds = seconds;
    pacing::bench b(cfg);
    std::string why;
    if (!set.ok() || !b.open(&why)) {
        std::printf("%-32s refused: %s\n", r.label, why.c_str());
        return;
    }
    const pacing::bench_result res = b.run();
    double model = 0.0;
    std::string each;
    for (size_t m = 0; m < res.answered.size(); ++m) {
        const double v = static_cast<double>(res.answered[m]) / seconds;
        model += m < r.summed ? v : 0.0;
        each += (m > 0 ? " " : "") + std::to_string(static_cast<int>(v));
    }
    std::printf("%-32s %8.1f %8.1f %+7.1f%% %5llu %5llu  %s\n", r.label, model,
                r.car, 100.0 * (model - r.car) / r.car,
                static_cast<unsigned long long>(res.timeouts),
                static_cast<unsigned long long>(res.lost), each.c_str());
}

void print_t6_rows(int64_t seconds)
{
    const pacing::adapter_model mx = pacing::elm327_bluetooth();
    pacing::adapter_model unheld = vx_j2534();
    unheld.hold = false;
    unheld.lost_under_segments = true;
    const std::vector<module_spec> p2 = {{0x7E8, 41, 0}};
    const std::vector<module_spec> p3 = {
        {0x7E8, 41, 0}, {0x7E9, 41, 0}, {0x728, 2, 0}, {0x768, 2, 0}};
    const std::vector<module_spec> s1 = {{0x7E8, 9, 7}, {0x7E9, 3, 7}};
    const std::vector<t6_row> rows = {
        {"P2-VX", p2, vx_j2534(), -1, 1, 149.5},
        {"P2-VX, gap=0", p2, vx_j2534(), 0, 1, 160.3},
        {"P3-VX, the heavy pair", p3, vx_j2534(), -1, 2, 234.6},
        {"P3-VX, all four", p3, vx_j2534(), -1, 4, 352.5},
        {"S1-on, 9+3 two-frame DIDs", s1, vx_j2534(), -1, 2, 87.7},
        {"S1-off, hold=0", s1, unheld, -1, 2, 86.6},
        {"P4-VX, P2 at gap=0", p2, vx_j2534(), 0, 1, 154.6},
        {"P4-MX, P2 at gap=0", p2, mx, 0, 1, 86.1},
        {"P2-MX", p2, mx, -1, 1, 42.6},
        {"P2-MX, gap=0", p2, mx, 0, 1, 85.6},
        {"P3-MX, all four", p3, mx, -1, 4, 41.2},
        {"K1, a 3-frame DID, MX+", {{0x7E8, 1, 14}}, mx, -1, 1, 12.6},
    };
    std::printf("\n%-32s %8s %8s %8s %5s %5s  %s\n", "T6 on the car (val/s)",
                "model", "car", "off", "t/out", "lost", "each module");
    for (const t6_row& r : rows) {
        print_t6(r, seconds);
    }
}

void print_k1_periods()
{
    const modules set("pacing-t6-k1", {{0x7E8, 1, 17}});
    std::printf("\n%-32s %8s %8s %8s %5s\n", "K1 at ?gap=, session 03", "model",
                "car", "off", "t/out");
    const std::pair<int64_t, double> rows[] = {
        {2000, 4106.9}, {3000, 6207.5}, {4000, 8226.4}, {4500, 9235.0}};
    for (const auto& [period_ms, car_ms] : rows) {
        pacing::bench_config cfg;
        cfg.profile = "uds-generic&did=7E8:D200";
        cfg.sim_keys = std::string("profile=") + set.name() + "&sessions=1";
        cfg.model = pacing::elm327_bluetooth();
        cfg.timing = pacing::car_1118();
        cfg.params.session = ECUIO_SESSION_EXTENDED;
        cfg.params.gap_us = period_ms * 1000;
        cfg.seconds = 60;
        pacing::bench b(cfg);
        std::string why;
        const std::string label =
            "the DID's P50 interval, gap=" + std::to_string(period_ms);
        if (!set.ok() || !b.open(&why)) {
            std::printf("%-32s refused: %s\n", label.c_str(), why.c_str());
            continue;
        }
        const pacing::bench_result res = b.run();
        const double model =
            cli::summary_figures(res.tally, {}).worst_p50_us / 1000.0;
        std::printf("%-32s %8.1f %8.1f %+7.1f%% %5llu\n", label.c_str(), model,
                    car_ms, 100.0 * (model - car_ms) / car_ms,
                    static_cast<unsigned long long>(res.timeouts));
    }
}
} // namespace

int main(int argc, char** argv)
{
    const int64_t seconds = argc > 1 ? std::atoll(argv[1]) : 70;
    const std::vector<uint16_t> rpm = {id_of("RPM")};
    const std::vector<uint8_t> car = pacing::test_car_pids();
    const pacing::adapter_model elm = pacing::vx_elm_mode();
    const pacing::adapter_model mx = pacing::elm327_bluetooth();
    const auto whole = static_cast<uint8_t>(ECUIO_REQUEST_PACK_FRAMES_MAX);
    const std::vector<row> rows = {
        {"VX J2534, obd2 whole", vx_j2534(), -1, true, {}},
        {"VX J2534, obd2 whole, pack=0", vx_j2534(), -1, false, {}},
        {"VX J2534, obd2 whole, gap=0", vx_j2534(), 0, true, {}},
        {"VX J2534, obd2 whole, gap=20", vx_j2534(), 20, true, {}},
        {"VX J2534, RPM, pack=0", vx_j2534(), -1, false, rpm},
        {"VX J2534, obd2, packframes=1", vx_j2534(), -1, true, {}, 1},
        {"VX J2534, obd2, no limit", vx_j2534(), -1, true, {}, whole},
        {"VX J2534, the car", vx_j2534(), -1, true, {}, 0, car},
        {"VX J2534, the car, packframes=1", vx_j2534(), -1, true, {}, 1, car},
        {"VX J2534, the car, no limit", vx_j2534(), -1, true, {}, whole, car},
        {"SocketCAN, obd2 whole", socketcan(), -1, true, {}},
        {"SocketCAN, obd2, gap=0", socketcan(), 0, true, {}},
        {"MX+ ELM327, obd2 whole", pacing::elm327_bluetooth(), -1, true, {}},
        {"MX+ ELM327, obd2, pack=0", pacing::elm327_bluetooth(), -1, false, {}},
        {"MX+ ELM327, RPM, pack=0", pacing::elm327_bluetooth(), -1, false, rpm},
        {"VX ELM, obd2 whole", pacing::vx_elm_mode(), -1, true, {}},
        {"VX ELM, obd2 whole, pack=0", pacing::vx_elm_mode(), -1, false, {}},
        {"VX ELM, RPM, pack=0", pacing::vx_elm_mode(), -1, false, rpm},
        {"VX ELM, obd2, packframes=1", elm, -1, true, {}, 1},
        {"VX ELM, the car", elm, -1, true, {}, 0, car},
        {"VX ELM, the car, packframes=1", elm, -1, true, {}, 1, car},
        {"MX+ ELM327, the car", mx, -1, true, {}, 0, car},
        {"MX+ ELM327, obd2, packframes=1", mx, -1, true, {}, 1},
    };
    std::printf("%-32s %8s %8s %8s %4s %9s %9s %6s\n", "run", "req/s",
                "values/s", "sweeps/s", "sigs", "P50 ms", "worst ms", "t/out");
    for (const row& r : rows) {
        print(r, seconds);
    }

    std::printf("\n%-32s %8s %8s %4s %9s %9s %9s %5s %5s\n", "unequal modules",
                "req/s", "values/s", "sigs", "P50 ms", "worst ms", "P99 ms",
                "lost", "t/out");
    print_four("VX J2534, four modules, unequal", false, seconds);
    print_four("VX J2534, four modules, mixed", true, seconds);

    const std::vector<uint16_t> eight = {id_of("RPM"),
                                         id_of("Engine Load"),
                                         id_of("Coolant Temp"),
                                         id_of("Vehicle Speed"),
                                         id_of("Intake Air Temp"),
                                         id_of("Throttle Position"),
                                         id_of("MAF"),
                                         id_of("Timing Advance")};
    const std::vector<car_row> cars = {
        {{"D1 VX, obd2", vx_j2534(), -1, true, {}, whole, car}, 58.7},
        {{"D2 VX, obd2, pack=0", vx_j2534(), -1, false, {}, 0, car}, 140.8},
        {{"D4 VX, obd2, gap=0", vx_j2534(), 0, true, {}, whole, car}, 52.7},
        {{"D5 VX, obd2, gap=20", vx_j2534(), 20, true, {}, whole, car}, 48.2},
        {{"D6 VX, RPM, pack=0", vx_j2534(), -1, false, rpm, 0, car}, 140.3},
        {{"D7 VX, 8 signals, pack=0", vx_j2534(), -1, false, eight, 0, car},
         138.4},
        {{"D3 MX+, obd2", mx, -1, true, {}, 0, car}, 40.9},
        {{"D8 MX+, obd2, gap=0", mx, 0, true, {}, 0, car}, 41.9},
        {{"T6 VX ELM, obd2 (worst 318)", elm, -1, true, {}, 0, car}, 46.9},
        {{"P1-VX, obd2", vx_j2534(), -1, true, {}, whole, car}, 57.9},
        {{"P1-VX-pf2, obd2 (the default)", vx_j2534(), -1, true, {}, 0, car},
         85.5},
    };
    std::printf("\n%-32s %8s %8s %8s %9s %9s\n", "the car's run (req/s)",
                "model", "car", "off", "worst ms", "values/s");
    for (const car_row& c : cars) {
        print_car(c);
    }
    print_t6_rows(seconds);
    print_k1_periods();
    return 0;
}
