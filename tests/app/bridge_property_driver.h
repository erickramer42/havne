#pragma once

#ifdef _WIN32

#include "bridge_property_support.h"
#include "../property_rounds.h"

#include <QElapsedTimer>

#include <cstdint>
#include <cstdlib>
#include <map>

namespace bridge_property {

using Steps = std::vector<std::string>;

struct Spec {
    std::string package;
    bool flash = false;
    int budgetMs = 4000;
    const std::vector<Invariant>* checks = nullptr;
};

inline uint64_t draw(uint64_t& state)
{
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

inline int weightOf(const char* feature, const World& w)
{
    static const std::map<std::string, int> low = {{"Disconnect", 1},
                                                   {"Consent decline", 1},
                                                   {"Close", 1},
                                                   {"Consent review", 1},
                                                   {"Write leave", 1},
                                                   {"Cancel", 1},
                                                   {"fake: time passes", 1},
                                                   {"Read", 2}};
    const std::string f = feature;
    if (questionOpen(w) && f.rfind("Operation", 0) == 0) {
        return 10;
    }
    if (f == "fake: the run ends" && running(w)) {
        return 10;
    }
    if (f == "Read" && !w.op()->held().isEmpty()) {
        return 10;
    }
    if (f == "fake: the module goes silent mid-write" ||
        f == "Flash\xE2\x80\xA6") {
        return 6;
    }
    const auto it = low.find(f);
    return it == low.end() ? 4 : it->second;
}

inline const char* pick(const World& w, uint64_t& rng)
{
    std::vector<const Action*> open;
    int total = 0;
    for (const Action& a : alphabet()) {
        if (a.pre(w)) {
            open.push_back(&a);
            total += weightOf(a.feature, w);
        }
    }
    if (open.empty()) {
        return nullptr;
    }
    int at = static_cast<int>(draw(rng) % static_cast<uint64_t>(total));
    for (const Action* a : open) {
        at -= weightOf(a->feature, w);
        if (at < 0) {
            return a->feature;
        }
    }
    return open.back()->feature;
}

using Next = std::function<const char*(World&, size_t)>;

inline QStringList drive(const Spec& spec, const Next& next, Steps* ran)
{
    World w;
    if (!w.up(spec.package)) {
        return {QStringLiteral("the world didn't come up")};
    }
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    std::unique_ptr<FakeEnvArm> flash;
    if (spec.flash) {
        flash = std::make_unique<FakeEnvArm>("ECUIO_FAKE_FLASH", "1");
    }
    const std::vector<Invariant>& checks =
        spec.checks != nullptr ? *spec.checks : invariants();
    QStringList broke;
    for (size_t n = 0; broke.isEmpty(); ++n) {
        const char* feature = next(w, n);
        if (feature == nullptr) {
            break;
        }
        ran->push_back(feature);
        broke = step(w, n, feature, checks);
    }
    return broke;
}

inline QStringList explore(const Spec& spec, uint64_t seed, size_t length,
                           Steps* ran)
{
    uint64_t rng = seed;
    QElapsedTimer clock;
    clock.start();
    return drive(
        spec,
        [&](World& w, size_t n) -> const char* {
            if (n >= length || clock.elapsed() > spec.budgetMs) {
                return nullptr;
            }
            return pick(w, rng);
        },
        ran);
}

inline QStringList replay(const Spec& spec, const Steps& steps, Steps* ran)
{
    size_t at = 0;
    return drive(
        spec,
        [&](World& w, size_t) -> const char* {
            while (at < steps.size()) {
                const Action* a = actionNamed(steps[at].c_str());
                const std::string& feature = steps[at++];
                if (a != nullptr && a->pre(w)) {
                    return feature.c_str();
                }
            }
            return nullptr;
        },
        ran);
}

inline QString invariantOf(const Spec& spec, const QStringList& broke)
{
    if (broke.isEmpty()) {
        return {};
    }
    const std::vector<Invariant>& checks =
        spec.checks != nullptr ? *spec.checks : invariants();
    for (const Invariant& i : checks) {
        if (broke.first().contains(
                QStringLiteral(": %1: ").arg(QString::fromLatin1(i.name)))) {
            return QString::fromLatin1(i.name);
        }
    }
    return broke.first();
}

inline Steps shrink(const Spec& spec, Steps steps, const QString& invariant,
                    int budgetMs)
{
    QElapsedTimer clock;
    clock.start();
    bool again = true;
    while (again && clock.elapsed() < budgetMs) {
        again = false;
        for (size_t i = steps.size(); i-- > 0 && clock.elapsed() < budgetMs;) {
            Steps shorter = steps;
            shorter.erase(shorter.begin() + static_cast<std::ptrdiff_t>(i));
            Steps ran;
            if (invariantOf(spec, replay(spec, shorter, &ran)) == invariant) {
                steps = ran;
                again = true;
                break;
            }
        }
    }
    return steps;
}

inline QString joined(const Steps& steps)
{
    QStringList out;
    for (const std::string& s : steps) {
        out << QStringLiteral("\"%1\"").arg(QString::fromStdString(s));
    }
    return out.join(QStringLiteral(", "));
}

inline QString seedSweep(const Spec& spec, uint64_t first, uint32_t count,
                         size_t length, int shrinkMs)
{
    for (uint32_t k = 0; k < count; ++k) {
        const uint64_t seed = first + k;
        Steps ran;
        const QStringList broke = explore(spec, seed, length, &ran);
        if (broke.isEmpty()) {
            continue;
        }
        const QString name = invariantOf(spec, broke);
        Steps again;
        const bool repeats =
            invariantOf(spec, replay(spec, ran, &again)) == name;
        const Steps small = repeats ? shrink(spec, again, name, shrinkMs) : ran;
        return QStringLiteral("seed %1 broke %2 (%3)\nshrunk to %4 of %5 "
                              "steps%6: {%7}")
            .arg(seed)
            .arg(name, broke.join(QLatin1Char(' ')))
            .arg(small.size())
            .arg(ran.size())
            .arg(repeats ? QString() : QStringLiteral(" (didn't repeat)"),
                 joined(small));
    }
    return {};
}

inline uint64_t seedFromEnv(uint64_t fallback)
{
    const char* text = std::getenv("ECUIO_PROPERTY_SEED");
    return text != nullptr ? std::strtoull(text, nullptr, 10) : fallback;
}

}

#endif
