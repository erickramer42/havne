# Performance

Measurements of the stack's cost, each dated with how it was taken (machine, build, runs). Each section names its bench or test and how to run it. The benches are built with the tests and never run by ctest.

### Cost per frame, by profile size

Result: the worker's lookup and decode cost about 0.13 microseconds a frame at any profile size, and the GUI thread's tick grows linearly with it (about 19 microseconds at 1000 defs).

`tests/bench/bench_bridge.cpp` and the headers beside it, `tests/bench_bridge_*.h` (target `bench_bridge`), measure each thread's work per frame through the bridge, by the size of the session's profile:
- **On the worker** ([ADR-0024](adr/core.md)): `onFrame` (the frame's 4 KB copy and the queued call), core's lookup of the defs the frame can match (by its CAN ID and key, `core/src/signal/def_index.h`) and their decode into a batch, and the bridge's staging of that batch.
- **On the GUI thread:** the drain (the queued call, the frame log and the counters), and one 100 ms tick's update of a model of N rows.

Recording is off and no view is attached. The defs sit four to a CAN ID, 16 bits each, as a passive-bus profile packs them. A raw session, which decodes nothing, is the baseline.

```sh
build/tests/Release/bench_bridge.exe [frames per run, default 20000]
```

On the dev machine, 2026-10-31 (Release; three runs of 20,000 frames each, the range across them):

| Defs | Worker: lookup and decode, microseconds a frame | GUI thread: one tick's update, microseconds |
|---|---|---|
| 9 | 0.08 | 0.3 |
| 100 | 0.13 to 0.15 | 1.9 to 2.2 |
| 250 | 0.13 to 0.14 | 4.8 to 5.8 |
| 500 | 0.13 to 0.16 | 9.5 to 10.9 |
| 1000 | 0.13 | 18.6 to 19.6 |

- **The lookup and decode cost the same at any profile size:** a frame is checked only against the defs on its CAN ID with its key, so the cost follows the values a frame carries, not the profile.
- **The 4 KB copy is the worker's largest cost:** `onFrame` takes 0.9 to 1.9 microseconds at any profile size.
- **The GUI thread's drain stays under 0.4 us** from a raw session to 1000 defs, because the decode runs on the worker. The tick's update is linear in the profile: under 0.02 % of the GUI thread at 1000 defs and 10 Hz. Each window keeps every signal's newest, lowest and highest value ([ADR-0005](adr/core.md)).
- **Not measured:** a QML view attached to the models; text defs.

### Load test: the replay fixture through the bridge

Result: the worker sustains 450,000 to 483,000 frames a second looping under `obd2` (650,000 to 710,000 with no decode), more than 80 times a fully loaded classic CAN bus (about 4,500 frames a second).

`bench_bridge --load` replays the engine-start fixture (7,074 frames over 297 s recorded, under `obd2`, RPM peaking at 1,261.25) through a real `SessionBridge`: once at full speed, once at 100x (paced, about 3 s), and looping at full speed for 3 s. Each run reports the bridge's own delivery figures, the ones the activity log's "Delivery:" line gives at every disconnect:
- **Worker frames/s:** frames through the worker's whole path: the replay's read, core's decode and the bridge's two callbacks.
- **Frame to GUI thread:** from `onFrame` on the worker to the frame log's handler on the GUI thread.
- **Value to model:** from `onValues` on the worker to the 100 ms tick that puts the value in the model the pages draw from.

Latencies are read at the top of a histogram bucket, at most 12.5 % above the true value; the maximum is exact. QML's painting isn't included: the bench runs headless.

Three `--load` runs on the dev machine, 2026-12-05, Windows 11, MSVC Release (ranges across the runs, each looping row its first pass; milliseconds as median / p99):

| Run | Frames handled / dropped | Worker frames/s | Frame to GUI thread | Value to model | Chart's peak, rpm |
|---|---|---|---|---|---|
| Full speed, one pass (19-22 ms) | 7,074 / 0 | | 0.06-0.07 / 1.02-1.28 | 98 / 100-101 | 1,261.25 |
| 100x, one pass (2.98 s) | 7,074 / 0 | | 0.02 / 0.17 | 49-53 / 100 | 1,261.25 |
| Full speed, looping 3 s | 1.56-1.69 million / 0 | 450,000-483,000 | 0.12-0.13 / 0.77-0.83 | 82-90 / 101-102 | |

- **Two ratios gate CI** whatever the runner's speed, each comparing the bench with itself: core's decode at 1,000 defs within 3x its cost at 9 (1.52 to 1.70x on the dev machine), and the looping run under `obd2` at least 0.5 of the same run under `raw` (0.73 to 0.77), each side's best of three passes. With the decode visiting every def instead of the ones the index finds, both failed (27x, 0.48).
- **Recorded runs:** the looping run and the 100x pass run again with core's recorder attached ([ADR-0049](adr/recordings.md)). The looping pair runs three times, unrecorded and recorded alternated, and the best recorded run gates CI at 0.6 of the best unrecorded one (0.82 to 0.87 on the dev machine; Linux's floor is 0.66, `tests/bench/bench_load_judge.h` holds both); the 100x one must write all 7,074 frames and 7,061 values with no record dropped. When the first three pairs miss the floor, three more run and the best of all six a side is judged, so a runner busy for one block doesn't fail it and a regression, which slows every pair, still does. On a shared runner the share measures the runner as much as the recorder (Linux read 0.79 to 0.95, Windows 0.68 to 0.95 over 63 runs), so the gate is for a gross regression: a 25% loss from a typical share still trips it.
- **The looping runs pass the staging's capacity:** at about 450,000 frames a second the bridge counts most values past it, as [ADR-0024](adr/core.md) bounds it; the model still gets each signal's newest value every tick, and only the one-pass runs are held to timing every value. At full speed the staging holds 16,384 values a window, 164,000 a second, against about as many values as frames arriving (the fixture carries 7,061 values in 7,074 frames). The pages and the recording lose nothing: each window keeps every signal's newest, lowest and highest value, and core writes the recording from the worker, past the staging.
- **At full speed the in-flight cap can drop frames:** the cap ([ADR-0003](adr/core.md)) can drop frames at full speed, since a one-pass run sends the 7,074 frames in about 20 ms, faster than the GUI thread drains them; these runs dropped none. When a frame is dropped, its values still reach the pages ([ADR-0024](adr/core.md)); every one-pass run timed all 7,061 values and kept the peak.
- **Values wait for the tick, by design** ([ADR-0005](adr/core.md)): paced, the median is about half a tick and p99 a tick plus the timer's jitter. Frames reach the GUI thread in under a quarter of a millisecond at the median, and within 1.3 ms at p99 even at full speed.
- **In CI:** `win-build` and `linux-build` run `bench_bridge --load` on every run and put its table in the run's summary. The step fails on a broken invariant (a one-pass run must account for every frame, time every value and keep the 1,261.25 rpm peak) or a bound: at least 10,000 frames a second through the worker, and at 100x a p99 under 500 ms to the GUI thread and 1,000 ms to the model. The bounds sit far from the dev machine's figures because shared runners vary; they catch a regression of an order of magnitude. macOS doesn't run it: its runner wakes timers 100-200 ms late.

### Recording's cost on the worker

Result: recorded, the bridge's worker kept 0.96 of its rate; core's recording costs 31 to 47 ns a frame.

`bench_bridge --record` first runs the load test's looping run through a `SessionBridge`, recorded and unrecorded alternated, five of 3 s each, with the process held to one logical processor on each of three physical cores (Windows and Linux; elsewhere the bench says it isn't, and where the threads land moves the figures by tens of percent). That is the run [ADR-0049](adr/recordings.md)'s 10% is judged on, and the bench fails below 0.9. On the dev machine, 2026-11-03 (frames a second through the worker, median and range):

| Run | Worker frames/s |
|---|---|
| Not recorded | 534,618 (515,656 to 542,733) |
| Recorded | 514,763 (495,563 to 556,927) |

Then it replays the engine-start fixture under `obd2` on core's own session, looping at full speed, to a frame callback that counts and a values callback that does nothing, alternated the same way on two physical cores; and two recorded passes, at full speed and at 100x, must put every frame and value in the files with none dropped. Exit status 1 on a failed check; not run in CI. On the dev machine, 2026-11-02:

| Run | Worker frames/s |
|---|---|
| Not recorded | 5.08 million (4.85 to 5.11) |
| Recorded | 4.18 million (4.08 to 4.28) |

- **Recording costs this worker 31 to 47 ns a frame**, about 20 ns of it on every frame and the rest on each record written. The check bounds the nanoseconds against regressions: at most 75 a frame, which a busy loop on every recorded frame fails.
- **The writer** wrote about a million frame rows a second on a core of its own, and dropped records, each counted, when fed faster.
- **Both recorded passes were whole:** all 7,074 frames and 7,061 values, none dropped.

### Opening a recording

Result: an hour opens in 5.9 to 10.0 ms (the fixture's) and 114 to 213 ms (dense), on the laptop and the test phone.

`tests/bench/bench_recording.cpp` (target `bench_recording`, Qt-free) writes two hours into a scratch folder and opens each five times, printing the median, fastest, slowest and first open and the reader's tables against [ADR-0049](adr/recordings.md) section 5's bound: section 9's hour (the replay fixture's values laid down twelve times, `tests/core/recording/recording_hour.h`) and a dense one, 50 number signals at 10 Hz. `--open <folder>` times any recording instead. It exits 1 past `--bound` seconds (2 by default; 10 for the phone) or the table bound. On the phone it runs from an NDK build of core alone, which builds only this target (`BUILD_TESTING` on, so `tests/` is configured; building another test would run it on the host to list its cases):

```sh
cmake -B build-android-bench -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=31 \
  -DHAVNE_BUILD_CORE_ONLY=ON -DBUILD_TESTING=ON
cmake --build build-android-bench --target bench_recording
adb push build-android-bench/tests/bench_recording /data/local/tmp/
adb push tests/fixtures/replay/2026-10-25-engine-start /data/local/tmp/
adb shell /data/local/tmp/bench_recording --fixture /data/local/tmp/2026-10-25-engine-start \
  --scratch /data/local/tmp --bound 10
```

Medians, 2026-11-03, the files in the system's cache:

| Hour | Rows | `signals.csv` | Laptop (MSVC) | Laptop (GCC, WSL) | Test phone | Test phone, shared storage |
|---|---|---|---|---|---|---|
| The fixture's, 130 signals | 84,732 | 2.8 MB | 8.9 ms | 5.9 ms | 9.1 ms | 10.0 ms |
| Dense, 50 signals at 10 Hz | 1,800,000 | 50.2 MB | 167 ms | 114 ms | 204 ms | 213 ms |

The app's own open of a recording of 640,000 frames under obd2 (131 signals, 25-28 MB of `frames.csv`), files in the system's cache, on the laptop, 2026-11-18:

| Span | Core: open, then the check | The Recordings page: click to the check shown |
|---|---|---|
| 12.8 h | 73 ms, 276 ms | 1.6 s |
| 38 min | 62 ms, 240 ms | 1.8-3.2 s |
| 1.2 s | 58 ms, 223 ms | 1.5 s |

The open and the check run off the GUI thread, which answered within 35 ms throughout (190 ms with 12,900 findings).

### Dashboard: a plugin's pages in the Add page list

`DashEdits.loadPluginPages` reads each page of each loaded plugin at the list's open, so a page's name is known before it is shown. 3 plugins x 16 pages x 24 cells (the bounds' worst case) opened the list in 92 ms in `test_qml` (offscreen, software renderer, Release).

### Drawing a recording

Result: charts drawn a second are 141 and 124 on the laptop and 61-62 on the phone, its ceiling.

The Recordings page's frame test (developer mode, **Frame test** under the chart) plots four signals and moves the view every frame for six seconds, panning for half and zooming for half, then writes, on the page and in the activity log, the frames the window showed in each half, the charts drawn a second and how long a chart's paint took. Charts drawn are the measure: the chart draws on the GUI thread, so each one is in the next frame. To run it on `bench_recording --keep`'s two hours, copy each kept folder into the app's recordings folder with a `frames.csv` of the header row alone (the list shows only folders that have one), open it, and remove the copies after. Charts drawn a second ([ADR-0049](adr/recordings.md) "the viewer"), 2026-11-03:

| Hour | Laptop, 1020 px plot, 144 Hz screen | Test phone, 344 px plot, 120 Hz screen |
|---|---|---|
| The fixture's | 141 | 61-62 |
| Dense, 50 signals at 10 Hz | 124 | 62 |

The phone's frame callback runs about 62 times a second, its ceiling. A chart drawn with antialiasing on cost the phone's dense hour two thirds of its rate, so the chart draws without it while the view moves and once with it at rest. The traces are a Qt Quick Shape, drawn on the GPU, over the Canvas that draws the rest: on the phone the GUI thread's time on the CPU after a tap fell from 142-158 ms to 43-73 ms against traces on the Canvas, and a swipe showed 35-38 frames against 12-16.

### Reply timing against the fakes

Result: on Linux the stack adds about 0.1 ms, and on Windows J2534 reads a 4 ms reply at the reply.

`tests/bench/bench_timing.cpp` (target `bench_timing`; [ADR-0042](adr/recordings-store.md)) runs an `obd2` session, the rotation alone, through each transport the platform has against the fakes' ECU, then prints the session's timing report: the fake J2534 DLL as the VX (each reply 4 ms after its write), the fake ELM327 (4 ms after its request), and on Linux SocketCAN on `vcan0` against the fakes' ECU through the kernel's ISO-TP (at once). The fakes answer from canned bytes at a fixed delay, so the spread is the stack's, not an ECU's. Latency is on the host's clock; the intervals are PID 0C's (RPM), on the clock the table names.

```sh
build/tests/Release/bench_timing.exe [seconds per transport, default 60]
```

On the dev machine, 60 to 180 s per transport, packing on, 92 requests in the rotation:

| Transport | Fake's delay | Latency P50 (lowest to highest request) / P99 / max, ms | PID 0C's interval P50 / P99 / P99.9, s (clock) | ISO-TP |
|---|---|---|---|---|
| J2534, the fake as the VX (Windows) | 4 ms | 6.7 to 7.2 / 9.2 / 9.5 | 0.164 / 0.180 / n/a (adapter) | the adapter's |
| ELM327, the fake (Windows) | 4 ms | 4.6 / 6.1 / 6.5 | 0.164 / 0.180 / n/a (host) | none dropped |
| ELM327, the fake (Linux, WSL) | 4 ms | 4.1 / 4.2 / 4.2 | 0.148 / 0.164 / 0.246 (host) | none dropped |
| SocketCAN, `vcan0` (Linux, WSL) | none | 0.1 to 0.2 / 0.4 / 4.7 | 0.148 / 0.164 / 0.164 (kernel) | none dropped |

- **On Linux the stack adds about 0.1 ms:** the ELM327 fake's 4 ms reads 4.1 at the median and 4.2 at p99, and SocketCAN through the kernel's ISO-TP answers in 0.1 to 0.2 ms.
- **On Windows, J2534 reads a 4 ms reply at the reply:** the VX holds a read for its timeout unless the batch fills, so the surrogate's call asks for one message and the read answers with it, on the surrogate's 1 ms timer. A read held to its 10 ms slice reads the same reply at 11.3, and at Windows' default 15.6 ms step at 16.4 ([ADR-0042](adr/recordings-store.md)); a read asked to wait 0 ms, which the VX holds about 50 ms, reads a reply past the slice about 50 ms late.
- **The refresh interval follows the latency:** the rotation is the same 92 requests, packed, so PID 0C refreshes every 0.148 s where a reply takes 4 ms, 0.164 s where it takes 5 to 11, and every 0.23 to 0.25 s where it took 16 ms. P99.9 needs 1,000 intervals, which 180 s gives only on Linux.

### The pacing model (virtual time)

`tests/bench/bench_pacing.cpp` (target `bench_pacing`) drives the request engine on a simulated clock against the simulated car: each transport's worker is modeled by its own calls (`tests/bench/pacing_bench.h`), each module's reply timing is drawn from the test car's (request to first frame P50 3.46 ms, P99 10.93 ms), the replies share one 500 kbit/s bus, and the replies are counted by `log`'s own tally. A run gives the same figures on every machine. `PacingTest` (`test_pacing`) pins the engine's pacing against it in CI. The J2534 model (the OBDX Pro VX) and the MX+ model are fitted to the car's runs and to a bus capture of them; the VX in ELM mode is fitted to its current firmware on the desk bus; SocketCAN keeps its earlier constants. `bench_pacing` prints the car's runs against the model after its main table. [ADR-0042](adr/recordings-store.md) says what the model includes and when a pacing change ships on its figures.

```sh
build/tests/Release/bench_pacing.exe [seconds, default 70]
```

Replies a second from the engine ECU against the car, 60 s each (the model's J2534 write takes 0.6 ms, the VX takes no other write for 2.5 ms after one starts, and its delivery is drawn, P50 0.48 ms and P99 8 ms; the MX+ link takes 1 ms each way, a character 87 us and a command 2 ms, a wait for the next request wakes 0.6 ms late, and 2.4% of exchanges, 10% after the link idled 5 ms or more, take 25 ms longer):

| Run | Car | Model | Off by |
|---|---|---|---|
| D1, VX, obd2 packed, no frame limit | 58.7 | 57.1 | -2.7% |
| D2, VX, `pack=0` | 140.8 | 147.0 | +4.4% |
| D4, VX, `gap=0`, no frame limit | 52.7 | 57.1 | +8.4% |
| D5, VX, `gap=20`, no frame limit | 48.2 | 48.8 | +1.2% |
| D6, VX, `pack=0`, RPM | 140.3 | 148.2 | +5.6% |
| D7, VX, `pack=0`, eight signals | 138.4 | 148.2 | +7.1% |
| D9, VX, one DID, a Single Frame on 0x7E9 | 147 | 147.8 | +0.5% |
| D10, VX, one DID, segmented, on 0x7E8 | 80 | 84.6 | +5.8% |
| D12, VX, Single Frame DIDs on 0x7E8 | 140.5 | 148.3 | +5.5% |
| D15, D12 at `gap=0` | 160.1 | 157.0 | -1.9% |
| D3, MX+, obd2 | 40.9 | 41.6 | +1.7% |
| D8, MX+, `gap=0` | 41.9 | 41.7 | -0.5% |

`PacingTest` holds the pinned runs within 10% of the car (D3 within 5%) and D15 at least 4% over D12. Every pinned run asked one module, so each VX run is also checked to be the same run with `?hold=0`; the ELM327 model never reads the hold.

What the model doesn't cover:
- **The VX at `gap=0` (D4):** the ECU's first frame came later on the car (P50 5.05 against 3.80 ms); the model's reply timing doesn't follow the pace.
- **How the MX+'s exchange splits:** the car's figures fix the exchange's total time, not its parts.
- **One reply timing for most modules:** each module draws from the engine ECU's timing at idle but the two light modules of T6's P3 (0x728 at P50 12.5 ms, 0x768 at 19.5 ms, as T6's latencies put them); the car's second module in D11 answered faster.
- **The worker's timing jitter:** at a fixed floor two modules can lock into one phase (the second loses 1.4% in the model against 19-24% on the car at `gap=27`); at the default floor no phase forms.

The VX in ELM mode: a six-PID pack of three frames, typed with its count digit, prompts at a median 2.7 ms after its write on the current firmware, and `PacingTest` holds the model's within 10%. The older firmware prompts about 100 ms late after a reply of more than one frame ([ADR-0056](adr/app.md)), which the bench's `late_prompt_us_before_fw_1_1_12_447` and the fake ELM327's `multi_frame_prompt_ms_before_fw_1_1_12_447` keep for the cases that pin `?packframes=` against it.

The rate classes on the car (T6, `obd2` whole and packed through the VX in ELM mode): the car asked 46.9 requests a second against the model's 48.1; a slow lap is 14.9 requests on the car and 15.8 in the model; the fast class refreshes at a P50 of 62-65 ms (model 57-66 ms) and the slowest signal at 318 ms. `PacingTest` holds T6's pace in ELM mode within 10% and both laps within 1.5 requests. The J2534 run's 48.2 did not repeat: the 12-15 visit's P1 through the VX asked 57.9 requests a second against the model's 57.1.

T6's rows on the car (the 12-15 and 12-19 visits, values a second over 70 s; `bench_pacing` prints them last, `test_pacing_t6.cpp` holds the starred ones within 10%, and J2534's default two-frame packs over the unlimited run, [ADR-0015](adr/requests.md)). The P4 soaks ran 1800 s with no timeout and none lost; the model has no drift, so its figure is P2's at `gap=0`. Through the VX the last 5 minutes ran 6.9% over the first (idle settling); through the MX+ no drift past 5%.

| Row | Car | Model | Off by |
|---|---|---|---|
| P1, VX, `obd2` packed, no frame limit* | 392.2 | 400.8 | +2.2% |
| P1, VX, `obd2` packed, two frames (the default)* | 410.3 | 408.5 | -0.4% |
| P2, VX, 41 one-frame DIDs | 149.5 | 148.3 | -0.8% |
| P2, VX, `gap=0` | 160.3 | 156.4 | -2.4% |
| P3, VX, the two 41-DID modules* | 234.6 | 242.2 | +3.2% |
| P3, VX, all four modules* | 352.5 | 344.1 | -2.4% |
| S1, VX, 9 and 3 two-frame DIDs, the hold on* | 87.7 | 84.8 | -3.3% |
| S1, `?hold=0`* | 86.6 | 86.6 | 0.0% |
| P4, VX, P2 at `gap=0` | 154.6 | 156.4 | +1.2% |
| P2, MX+* | 42.6 | 44.0 | +3.3% |
| P2, MX+, `gap=0`* | 85.6 | 81.7 | -4.6% |
| P4, MX+, P2 at `gap=0` | 86.1 | 81.7 | -5.1% |
| P3, MX+ | 41.2 | 42.7 | +3.7% |
| K1, MX+, a three-frame DID with no count digit* | 12.6 | 13.2 | +4.9% |

- **The VX serves several modules one write at a time:** P3's two heavy modules answered 117 a second each against 150 alone, and its four modules about 352 a second in all. The model put the pair at 288 to 308 until the VX took no other write for 2.5 ms after one starts; one module never waits on it.
- **The MX+'s default floor:** 20 ms runs from one request to the next (the wire log's send-to-send P50 21.1 ms). What the model lacked: the wait wakes about 1 ms past the floor, and an exchange takes about 25 ms longer on 10% of requests after an idle link (2.4% back to back; at `gap=0` the exchange's P50 is 9.9 ms).
- **The MX+'s wait with no count digit** is about 55 ms on this car (K1: P50 78.7 ms a read), not 20 ms. At a period over the floor (one three-frame DID, the extended session, `?gap=` 2000 to 4500 ms), the DID's P50 interval was twice the period on the car (4106.9, 6207.5, 8226.4 and 9235.0 ms), as the identity reads and keep-alives take every other turn; the model gives 2.4% to 2.9% under each, and `test_pacing_t6.cpp` holds them within 10%.
- **ATST06 (no default change):** capping the wait at 24 ms gives K1 22.2 reads a second in the model against 13.2 (+68%), but P2 and P3 move under 2%: their only asks with no digit are the six identity DIDs a connect. AT ST is also the first reply's timeout, and P3's slow module (0x768) answered through the VX at about 20 ms P50, 27 ms P99 and 33 ms at most, so ST06 would turn its slow replies into NO DATA. ATST19 with adaptive timing stays; a gain for picks of DIDs that span frames would come from a per-module wait fitted to its learned slowest reply.

Two modules through the VX (Known Issue #42): with `lost_under_segments` on (a Single Frame reply that ends while another module's segmented reply is on the bus is lost, and a First Frame that starts then gets no flow control), D11's shape (a segmented DID on 0x7E8, a one-frame DID on 0x7E9, `?hold=0`) answers 84.4 a second on 0x7E8 against the car's 83.7, asks 17.5 on 0x7E9 against 18.0, and answers 0.467 of 0x7E9's against 0.551. `PacingTest` pins the two rates within 10% and the share within 0.15; the model loses more than the car did because its second module's reply timing is the engine ECU's. With two segmented modules (T6's S1), the hold on lost none on the car and in the model; with `?hold=0` about 400 of 6,475 First Frames got no flow control from the VX on the car, which timed out 628 requests in 70 s and left 86.6 values a second, about what the hold gives. The model gives 86.6 and 9.6 timeouts a second against the car's 9.0; `test_pacing_t6.cpp` holds the rate within 10% and the timeouts within 1.5 a second.

The hold's order, per signal (model only): with modules sharing the bus by signal (each row's age ranks its channel, Single Frames first), four unequal modules through the VX give 146.0 values a second, the worst signal's P50 at 721 ms and none lost; `bench_pacing`'s "unequal modules" rows are these figures. Modules that answer nothing, beside modules that answer, cost the others little under the quiet rule: `tests/core/test_pacing_quiet.cpp` holds the hold's segmented rows within 10% of their pace beside 1, 4 and 14 absent modules, and `tests/core/test_pacing_stall.cpp` the Dashboard's four-module scenario through the MX+ (every value's P50 90.1 ms, worst 164 ms, against bounds of 150 and 200 ms).

### The signal-file loader at 16,384 signals

`PluginTest.AVariantHoldsMoreSignalsThanOneFileMay` takes 0.43-0.45 s (desktop, Release). A reverse chain of 16,384 computed signals is refused in 31 ms.

### A car-sized set, no car

Result: 4,000 signals over 18 modules hold 502 KB in a session beyond an empty one (125.5 bytes a signal), a pick of 20 is stepped in 241 ns and taken in 0.75 ms, a focus change is 0.79 ms at the median, and the loader takes 20 ms for 4,000 signals and 201 ms for 16,384.

`build/tests/Release/bench_car.exe` (`tests/bench/bench_car.cpp` and `tests/bench/bench_car_set.h`; target `bench_car`, Qt-free) with its defaults: 4,000 signals over 18 modules, 7 repetitions after a warm-up. Medians of three runs on a Windows 11 desktop (x64, MSVC Release, idle), 2026-11-22. The figures are the model's inputs, from a generated set (made-up DIDs, one signal in ten computed) on `mock://`: no car has measured them. `bench_car` counts bytes with an `operator new` of its own, prints no timing from a build without NDEBUG unless `--allow-debug` is given, and exits 1 only on a wrong answer.

**Sizes** (`sizeof`, x64; ADR-0065's "To measure"):

| State | Bytes | Times 18 modules |
|---|---|---|
| Engine channel (`ecuio_engine_channel`) | 2,592 | 46,656 |
| Support report (`ecuio_channel_support_t`) | 152 | 2,736 |
| Identity report (`ecuio_channel_identity_t`) | 1,184 | 21,312 |
| Diagnostics report (`ecuio_channel_diagnostics_t`) | 552 | 9,936 |
| Health report's module (`ecuio_health::ecu`) | 592 | 10,656 |
| ISO-TP receive slot (`isotp_rx_slot`) | 4,120 | 74,160 |
| ISO-TP send state (`isotp_tx`) | 4,136 | 74,448 |

A request row (`ecuio_request`) is 19 bytes. An empty session (the default `mock://` profile, no set) holds 153,103 bytes live; the 4,000-signal set holds 655,168 (3,600 request rows over 18 modules), so the set adds 502,065 bytes: 27,893 a module, 125.5 a signal.

**Rotation and focus** (on the calling thread, no transport). A set that derives more than 1,024 requests (this one, 3,600) is pick-only: no row is asked until a focus picks.

| Measure | Result |
|---|---|
| A step with nothing picked (3,600 rows passed) | 4,686 ns |
| A step with a pick of 20 on one module (the 3,580 parked rows passed) | 241 ns |
| A step over a set the rotation holds whole (1,100 signals, 990 rows, all asked) | 24 ns |
| `ecuio_session_set_focus`, a pick of 20 | 49 us median, 227 us worst |
| `ecuio_take_focus`, the pick | 754 us median, about 1.1 ms worst |
| `ecuio_take_focus`, its end | 398 us median, 721 us worst |
| One focus change (a new pick of 20 over another, set and taken) | 787 us median, 1,240 us worst |

**The loader's build** (`ecuio_signal_file_load_with` at a set's bounds, the load alone; median and worst of 7):

| Signals | Text | Median | Worst |
|---|---|---|---|
| 1,000 | 142,849 bytes | 4.3 ms | 5.9 ms |
| 4,000 | 575,077 bytes | 19.9 ms | 21.4 ms |
| 16,384 | 2,366,247 bytes | 200.7 ms | 206.9 ms |

Past 4,000 signals the cost grows faster than the count. A variant's file as `ecuio_signal_file_text` writes it takes about 265 bytes a signal for the generated set and 91 for `example-car`'s `whole` variant.

### The merge of two parts

Result: merging the example car's variant with a second file of a thousand signals takes 9.7 ms.

The shared core called through ctypes (`ecuio_signal_file_merge`, [ADR-0065](adr/app.md)), Windows 11 desktop, MSVC Release, 2026-11-22: `plugins/example-car`'s variant written as one file (9.9 KB) and a format 3 file of a thousand number signals on a module of its own (150 KB), with obd2 under them. The median of 30 merges is 9.7 ms (9.3 to 13.6), after 4.2 ms to load the two parts; the merged text is 278 KB.

### Connect cost: a surrogate per session

Result: a create and close takes 18 to 28 ms against the x64 fake.

Every J2534 session spawns its surrogate ([ADR-0025](adr/j2534-backend.md)). Against the x64 fake, a create and close (`J2534ConnectTest.InfoCarriesTheUrisBaudAndChannel`, which spawns, handshakes, opens, connects, reads the battery and the versions, then closes) takes 18 to 28 ms, warm or cold, Release. A first run after a build reads up to 89 ms, the exe's file not yet cached. A real adapter's `PassThruOpen` adds its own time on top. Reads cost a pipe round trip each, negligible at the transport's read cap ([ADR-0014](adr/j2534.md)).

### The sandbox's worst case

Result: a call at the default budget takes at most 3.9 ms on x64 and 11.1 ms on the x86 core; one `br_table` walk past the budget takes under a millisecond.

Windows 11 desktop, MSVC Release, the default budget of 1,000,000 units ([ADR-0066](adr/writes.md)). The dearest module, after the metering of work beyond dispatch (a plain loop), takes 3.9 ms on x64 and 11.1 ms on the x86 core. The longest single step is one `br_table` walking every cached record a module can hold under the 8 MiB making bound: 0.52 ms at 180,000 records on x64, 0.63 ms at 220,000 on the x86 core. That is how far past its budget a call can run. The phone's figures are owed when a front end reaches the sandbox.

### MSVC build time under sccache

Result: `win-build`'s "Build full app" step takes about 3 minutes when the compiler cache holds the tree's own entry (99.6% hits) and 28 to 34 minutes when it holds little (23 to 28% hits); a dev seed alone gave 23 to 46%.

GitHub's `windows-latest` runner, MSVC 2022, Ninja under sccache, shard 1/4 of CI's `win-build` (every shard builds the whole app), step durations from the run logs, 2026-11-30:

| Cache tier at the start | Compile requests | Hits | "Build full app" |
|---|---|---|---|
| own branch | 997 | 993 (99.6%) | 2 min 55 s |
| dev seed | 997 | 456 (45.7%) | 12 min 28 s |
| own branch, stale | 974 | 275 (28.2%) | 28 min 12 s |
| dev seed | 1,058 | 247 (23.4%) | 31 min 48 s |
| dev seed | 1,059 | 244 (23.0%) | 34 min 25 s |

The step's median over the 178 successful runs since 2026-11-25 is 9 min 29 s, its fastest 2 min 35 s and its slowest 34 min 25 s.
