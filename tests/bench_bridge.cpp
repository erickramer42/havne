
#include <QCoreApplication>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "sessionbridge.h"
#include "ecuio/conditions.h"
#include "ecuio/internal.h"   /* ecuio_session_dispatch_callbacks */
#include "ecuio/profile.h"
#include "ecuio/recording.h"
#include "ecuio/signals.h"

#include "bench_bridge_common.h"
#include "bench_bridge_frame.h"
#include "bench_bridge_conditions.h"
#include "bench_bridge_decode.h"
#include "bench_bridge_load.h"
#include "bench_bridge_record.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "--load") == 0) {
        if (argc == 2) {
            return loadTest(false) ? 0 : 1;
        }
        if (argc == 4 && std::strcmp(argv[2], "--conditions") == 0 &&
            (std::strcmp(argv[3], "typical") == 0 ||
             std::strcmp(argv[3], "largest") == 0)) {
            const bool largest = std::strcmp(argv[3], "largest") == 0;
            return loadTest(false,
                            largest ? largestConditions() : typicalConditions(),
                            largest
                                ? "the largest set, 64 conditions of 4 terms, "
                                  "attached through the bridge"
                                : "the typical set, 8 conditions, attached "
                                  "through the bridge")
                       ? 0
                       : 1;
        }
        std::fprintf(stderr,
                     "bench_bridge: --load [--conditions typical|largest]\n");
        return 2;
    }
    if (argc > 1 && std::strcmp(argv[1], "--record") == 0) {
        return recordTest() ? 0 : 1;
    }
    if (argc > 1 && std::strcmp(argv[1], "--decode") == 0) {
        return decodeTest() ? 0 : 1;
    }
    const int frames = argc > 1 ? std::max(1000, std::atoi(argv[1])) : 20000;

    std::printf("%d frames a run, median of %d runs. us a frame: the GUI "
                "thread's drain; on the worker, onFrame, core's decode and "
                "the bridge's staging; us a tick for the model's update\n",
                frames, kRuns);
    std::printf("%6s  %10s  %10s  %10s  %10s  %10s\n", "defs", "GUI us",
                "onFrame us", "decode us", "stage us", "tick us");

    const PerFrame rawRun = measure("mock://bench?profile=raw", frames, 0);
    std::printf("%6s  %10.2f  %10.2f  %10s  %10s  %10s\n", "raw", rawRun.drain,
                rawRun.worker, "-", "-", "-");

    for (int n : {9, 50, 100, 250, 500, 1000}) {
        std::vector<ecuio_signal_def_t> defs = makeDefs(n);
        ecuio_signal_set_t set{};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = static_cast<uint32_t>(n);
        set.defs = defs.data();
        const std::string name = "bench" + std::to_string(n);
        ecuio_validation_t why{};
        if (ecuio_profile_register(name.c_str(), &set, &why) != ECUIO_OK) {
            std::fprintf(stderr, "%s refused: code %d at def %u\n",
                         name.c_str(), why.code, why.index);
            return 1;
        }
        const int ids = (n + kDefsPerId - 1) / kDefsPerId;
        const QString uri = QString("mock://bench?profile=%1").arg(name.c_str());
        const PerFrame run = measure(uri, frames, ids);
        const ValuesPath values = valuesMicros(uri, frames, ids);
        std::printf("%6d  %10.2f  %10.2f  %10.2f  %10.2f  %10.1f\n", n,
                    run.drain, run.worker, values.decode, values.stage,
                    tickMicros(set));
        ecuio_profile_unregister(name.c_str());
    }

    return loadTest(true) ? 0 : 1;
}
