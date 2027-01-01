import itertools
import os
import re
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from verify_scope import *  # noqa: E402,F401,F403


def selftest():
    fails = []

    def check(what, got, want):
        if got != want:
            fails.append(f"{what}: got {got!r}, want {want!r}")

    for paths, want in [
        (["app/qml/Main.qml", "docs/ci.md"], "no"),
        (["app/bridge/sessionbridge.cpp", "tests/app/test_bridge_session.cpp", "tests/qml/tst_settings.qml"], "no"),
        (["tests/app/test_store_migration.cpp"], "no"),
        (["app/CMakeLists.txt"], "yes"),
        (["app/android/AndroidManifest.xml"], "yes"),
        (["core/src/sim/sim.cpp", "app/qml/Main.qml"], "yes"),
        (["tests/core/test_core.cpp"], "yes"),
        ([".github/workflows/ci.yml"], "yes"),
        ([], "yes"),
    ]:
        check(f"ci {paths}", ci_core(paths)[0], want)
    check("ci README", ci_core(["README.md"])[0], "yes")
    check("ci reference page", ci_core(["docs/reference/cli.md"])[0], "yes")
    for paths, want in [
        (["core/src/operation/operation_journal.cpp"], "yes"),
        (["core/src/plugin/plugin_operations.cpp"], "yes"),
        (["core/src/request/request_operation_steps.h"], "yes"),
        (["core/src/dump_file.cpp"], "yes"),
        (["core/src/core_operation_flash.cpp"], "yes"),
        (["core/src/core_recovery.cpp"], "yes"),
        (["core/src/transports/flash_x.cpp"], "yes"),
        (["verification/tla/FlashSequence.tla"], "yes"),
        (["cli/operation/operation_run.cpp"], "yes"),
        (["cli/operation/cmd_dump.cpp"], "yes"),
        (["core/src/consent_store.cpp"], "yes"),
        (["core/src/core_consent.cpp"], "yes"),
        (["core/src/security_store_owner.h"], "yes"),
        (["core/src/unlock_line.cpp"], "yes"),
        (["core/src/journal_list.cpp"], "yes"),
        (["core/include/ecuio/operation.h"], "yes"),
        (["core/include/ecuio/dump.h"], "yes"),
        (["core/include/ecuio/dump_stream.h", "core/src/consented.cpp"], "no"),
        (["docs/ci.md", "cli/x/write_y.cpp"], "yes"),
        (["core/src/candump.h", "core/src/sim/sim.cpp", "docs/adr/0072-flash.md"], "no"),
        ([".github/workflows/ci.yml"], "no"),
        ([], "no"),
    ]:
        check(f"ci safety {paths}", ci_safety(paths), want)
    for paths, tidy_want, build_want in [
        (["app/qml/Main.qml"], "no", "yes"),
        (["python/havne/_session.py", "tests/test_python.py"], "no", "yes"),
        (["scripts/verify.sh", "README.md"], "no", "yes"),
        (["core/src/sim/sim.cpp"], "yes", "yes"),
        (["tests/CMakeLists.txt"], "yes", "yes"),
        (["fuzz/fuzz_vin.cpp"], "yes", "no"),
        (["fuzz/seeds.py"], "no", "no"),
        (["fuzz/CMakeLists.txt"], "yes", "yes"),
        (["fuzz/seeds.py", "core/src/sim/sim.cpp"], "yes", "yes"),
        ([".github/workflows/ci.yml"], "yes", "yes"),
        (["scripts/verify_scope.py"], "yes", "yes"),
        ([], "yes", "yes"),
    ]:
        check(f"ci tidy {paths}", ci_tidy(paths), tidy_want)
        check(f"ci build {paths}", ci_build(paths), build_want)
    both = {"mutate": "yes", "sanitize": "yes"}
    code = {"mutate": "no", "sanitize": "yes"}
    neither = {"mutate": "no", "sanitize": "no"}
    for paths, want in [
        (["core/src/sim/sim.cpp"], both),
        (["core/src/sim/sim.cpp", "docs/ci.md"], both),
        (["core/include/ecuio/ecuio.h"], code),
        (["cli/main.cpp"], code),
        (["app/bridge/bridge_files.cpp", "app/main.cpp"], neither),
        (["app/bridge/bridge_files.cpp", "cli/main.cpp"], code),
        (["surrogate/main.cpp"], code),
        (["app/qml/Main.qml", "tests/qml/tst_settings.qml"], neither),
        (["docs/ci.md", "README.md", "changelog.d/a-branch.txt"], neither),
        (["tests/core/test_core.cpp", "python/havne/_session.py"], neither),
        (["app/CMakeLists.txt"], both),
        (["cmake/x.cmake"], both),
        ([".github/workflows/mutation.yml"], both),
        (["scripts/diff_cover.py"], both),
        ([], both),
    ]:
        check(f"ci measure {paths}", ci_measure(paths), want)
    for paths, qml_want, deep_want in [
        (["app/qml/Main.qml"], "yes", "no"),
        (["tests/qml/tst_settings.qml", "docs/ci.md"], "yes", "no"),
        (["app/bridge/bridge_files.cpp", "tests/app/test_qml.cpp"], "no", "no"),
        ([".github/workflows/ci.yml"], "no", ".github/workflows/ci.yml"),
        (["scripts/configure_tree.sh", ".github/workflows/ci.yml"], "no",
         ".github/workflows/ci.yml,scripts/configure_tree.sh"),
        ([".github/workflows/heavy.yml", ".github/workflows/ci.yml"], "no",
         ".github/workflows/ci.yml,.github/workflows/heavy.yml"),
        ([".github/workflows/nightly.yml", "scripts/verify.sh"], "no", "no"),
        ([], "no", "no"),
    ]:
        check(f"ci qml {paths}", ci_qml(paths), qml_want)
        check(f"ci deep {paths}", ci_deep(paths), deep_want)
    none = dict(load="no", fuzz="no", mac="no")
    everything = {group: "yes" for group in none}
    for paths, want in [
        (["docs/ci.md", "tests/core/test_core.cpp"], none),
        (["surrogate/main.cpp"], none),
        (["core/src/transports/j2534_loader.cpp"], none),
        (["core/src/sim/sim.cpp"], none),
        (["fuzz/fuzz_vin.cpp"], {**none, "fuzz": "yes"}),
        (["core/include/ecuio/ecuio.h"], {**none, "fuzz": "yes", "mac": "yes"}),
        (["core/src/transports/elm327_tcp.cpp"], {**none, "mac": "yes"}),
        (["core/src/host_awake.cpp"], {**none, "mac": "yes"}),
        (["packaging/linux/make-appimage.sh"], {**none, "mac": "yes"}),
        (["app/macos/Info.plist.in"], {**none, "mac": "yes"}),
        (["app/qml/Main.qml"], {**none, "mac": "yes"}),
        (["cli/main.cpp"], {**none, "mac": "yes"}),
        (["app/bridge/bridge_files.cpp"], {**none, "load": "yes", "mac": "yes"}),
        (["tests/bench/bench_bridge.cpp"], {**none, "load": "yes"}),
        (["tests/app/test_bridge_session.cpp"], none),
        (["CMakeLists.txt"], everything),
        ([".github/workflows/ci.yml"], everything),
        (["tests/CMakeLists.txt"], none),
        ([], none),
    ]:
        check(f"own {paths}", ci_own(paths), want)
    for path, want in [
        ("docs/testing.md", NONE),
        ("docs/bench-sessions/2026-10-20/wire.log", NONE),
        ("docs/CMakeLists.txt", FULL),
        ("README.md", NONE),
        ("changelog.d/a-branch.txt", NONE),
        ("changelog.d/CMakeLists.txt", FULL),
        ("plugins/README.md", NONE),
        ("core/notes.md", NONE),
        ("tests/fixtures/sample.md", FULL),
        ("app/qml/Main.qml", QML),
        ("tests/qml/tst_phone.qml", QML),
        ("app/qml/CMakeLists.txt", FULL),
        ("tests/qml/helper.js", FULL),
        ("app/other/Thing.qml", FULL),
        ("Main.qml", FULL),
        ("core/src/session.cpp", FULL),
        ("core/include/ecuio/core.h", FULL),
        ("surrogate/main.cpp", FULL),
        ("CMakeLists.txt", FULL),
        ("tests/notices_match.cmake", FULL),
        ("scripts/verify.sh", FULL),
        ("LICENSE", FULL),
        (".github/workflows/ci.yml", FULL),
        ("app/bridge/sessionbridge.cpp", FULL),
    ]:
        check(path, classify_path(path), want)

    check("no paths", plan([])[0], NONE)
    check("docs only", plan(["docs/a.md", "README.md"])[::3], (SCRIPTS, False))
    check("docs only runs the docs lint", plan(["docs/a.md"])[2], DOCS_LINT)
    check("QML only", plan(["app/qml/A.qml", "tests/qml/tst_a.qml"])[0], QML)
    check("QML and docs", plan(["docs/a.md", "app/qml/A.qml"])[0], QML)
    check("docs then QML then C++", plan(["docs/a.md", "app/qml/A.qml", "core/a.cpp"])[0], FULL)
    check("C++ first", plan(["core/a.cpp", "docs/a.md"])[0], FULL)
    check("full names its path", plan(["docs/a.md", "core/a.cpp"])[1],
          "core/a.cpp is outside the table of areas")
    check("a build file says so", plan(["app/CMakeLists.txt"])[1], "app/CMakeLists.txt changes the build")
    check("one file", plan(["docs/a.md"])[1], "only docs and markdown changed (1 file): runs the docs link and anchor lint")
    check("two files", plan(["docs/a.md", "b.md"])[1], "only docs and markdown changed (2 files): runs the docs link and anchor lint")

    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    universe = suite_universe(root)
    for name in ["CoreTest", "BridgeTest", "Elm327SessionTest", "QmlTest", "CliGoldenTest", "c_abi"]:
        check("universe has " + name, name in universe, True)

    def areas(*paths):
        kind, _, regex, cross = plan(list(paths), root)
        return kind, regex, cross

    kind, regex, cross = areas("core/src/transports/elm327_worker.cpp")
    check("elm327 is areas", kind, AREAS)
    check("elm327 runs its suites", bool(re.search(regex, "Elm327SessionTest.X")), True)
    check("elm327 runs the bridge", bool(re.search(regex, "BridgeTest.X")), True)
    check("elm327 skips j2534", bool(re.search(regex, "J2534HealthTest.X")), False)
    check("elm327 skips python", bool(re.search(regex, "PythonTest.x")), False)
    check("elm327 skips the cross-arch steps and every QmlTest", (cross, bool(re.search(regex, "QmlTest.elm327"))),
          (False, False))
    check("a public header takes only the QML that names its word",
          [bool(re.search(areas("core/include/ecuio/j2534_surrogate.h")[1], "QmlTest." + n))
           for n in qml_files(root, "j2534")[:1] + ["dashboard"]], [True, False])
    for paths, want in [(["surrogate/surrogate_win.cpp"], True), (["core/src/transports/j2534_client.cpp"], True),
                        (["core/include/ecuio/j2534_ptypes.h"], True), (["core/src/surrogate_log_names.h"], True),
                        (["tests/core/transports/test_j2534_health.cpp"], True), (["tests/fakes/fake_j2534.cpp"], True),
                        (["core/src/transports/elm327_worker.cpp", "app/bridge/x.cpp"], False)]:
        check(f"cross {paths}", needs(CROSS, paths), want)
    for paths, want in [(["app/bridge/x.cpp"], True), (["core/include/ecuio/core.h"], True), (["tests/qml/tst_a.qml"], True),
                        (["core/src/sim/sim.cpp", "cli/main.cpp", "tests/app/test_bridge.cpp"], False)]:
        check(f"app {paths}", needs(APP, paths), want)
    check("the text names the app", classify_text("cli/log/cmd_log.cpp\n", root).split("\n")[4], "app=no")
    kind, regex, cross = areas("cli/log/cmd_log.cpp")
    check("cli is areas without cross", (kind, cross), (AREAS, False))
    check("cli runs the cli", bool(re.search(regex, "CliLogRunTest.x")), True)
    check("cli skips the bridge", bool(re.search(regex, "BridgeTest.x")), False)
    kind, regex, cross = areas("core/src/request/request_engine.h")
    check("the engine runs the bridge and skips QML", (all(re.search(regex, n) for n in
          ["BridgeTest.x", "Elm327SessionTest.x", "RequestEngineTest.x"]), bool(re.search(regex, "QmlTest.home"))), (True, False))
    check("the engine skips python and the sandbox", any(re.search(regex, n) for n in
          ["PythonTest.x", "SandboxTest.x", "c_abi"]), False)
    mapped = {"internal.h", "j2534.h", "j2534_surrogate.h", "surrogate_protocol.h", "stream.h",
              "serial.h", "socketcan.h"}
    headers = sorted(os.listdir(os.path.join(root, "core", "include", "ecuio")))
    for h in headers:
        got = areas("core/include/ecuio/" + h)
        check("header " + h, got[0], AREAS if h in mapped else FULL)
        if h in mapped:
            check("header " + h + " reaches the ABI suites",
                  all(re.search(got[1], n) for n in ["c_abi", "ExportsTest.x", "PythonTest.x"]), True)
            check("header " + h + " takes the cross-arch steps only for J2534", got[2], h.startswith(("j2534", "surrogate")))
            check("header " + h + " runs QmlTest", bool(re.search(got[1], "QmlTest.home")), True)
    with tempfile.TemporaryDirectory() as tmp:
        for rel, text in [("core/src/elm327_a.cpp", '#include "mine.h"\n#include "chain.h"'),
                          ("cli/cmd_a.cpp", '#include "mine.h"'), ("core/src/unlisted.cpp", '#include "bare.h"\n#include "loop_a.h"'),
                          ("core/src/chain.h", '#include "deep.h"'), ("core/src/sim_b.cpp", '#include "deep.h"'),
                          ("core/src/loop_a.h", '#include "loop_b.h"'), ("core/src/loop_b.h", '#include "loop_a.h"'),
                          ("core/src/mine.h", ""), ("core/src/deep.h", ""), ("core/src/lone.h", ""),
                          ("core/src/bare.h", ""), ("core/src/note.txt", '#include "lone.h"')]:
            os.makedirs(os.path.dirname(os.path.join(tmp, rel)), exist_ok=True)
            with open(os.path.join(tmp, rel), "w", encoding="utf-8") as f:
                f.write(text)
        users = includers(tmp)

        def derived(path):
            got = header_areas(path, users)
            return None if got is None else sorted({g for s in got for g in s["groups"]})

        check("a header takes its includers' areas", derived("core/src/mine.h"), ["bridge", "cli", "elm"])
        check("a header reaches through a header", derived("core/src/deep.h"),
              sorted(set(INNER) | {"elm", "bridge"}))
        check("a header an unlisted file includes is full", derived("core/src/bare.h"), None)
        check("a header nothing includes is full", derived("core/src/lone.h"), None)
        check("a cycle of headers with no source is full", derived("core/src/loop_a.h"), None)
    real = includers(root)
    core_files = sorted(os.path.relpath(os.path.join(d, n), root).replace(os.sep, "/")
                        for d, _, names in os.walk(os.path.join(root, "core", "src")) for n in names)
    check("every core/src file maps to an area", [n for n in core_files
          if n.endswith(CPP) and not area_of(n) and not (n.endswith(".h") and header_areas(n, real, root=root))], [])
    for path, runs, skips in [
            ("core/src/dump_file.cpp", ["J2534OperationTest.x", "CliDumpTest.x", "c_abi", "SessionOperationTest.x"],
             ["RecorderTest.x", "SandboxTest.x", "DocsTest.x"]),
            ("core/src/consent_store.cpp", ["ConsentStoreTest.x", "BridgeTest.x", "PluginPublisherTest.x"], ["RecorderTest.x", "SandboxTest.x"]),
            ("core/src/conversation_registry.cpp", ["ConversationRegistryTest.x", "Elm327SessionTest.x"], ["RecorderTest.x", "SandboxTest.x"]),
            ("core/src/core_operation.cpp", ["SessionOperationTest.x", "SocketCanOperationTest.x"], ["RecorderTest.x", "SandboxTest.x"]),
            ("core/src/core.cpp", ["RecorderTest.x", "PythonTest.x", "BridgeTest.x", "CoreTest.x"], ["SandboxTest.x", "DocsTest.x"]),
            ("core/src/shared_core.cpp", ["c_abi_shared", "PythonTest.x"], ["CoreTest.x", "BridgeTest.x"]),
            ("core/src/civil_days.h", ["RecorderTest.x", "CoreTest.x"], ["SandboxTest.x", "DocsTest.x"])]:
        got = areas(path)
        check(path + " is areas", got[0], AREAS)
        check(path + " runs", [bool(re.search(got[1], n)) for n in runs], [True] * len(runs))
        check(path + " skips", [bool(re.search(got[1], n)) for n in skips], [False] * len(skips))
    check("a header added later is full", areas("core/include/ecuio/new_thing.h")[0], FULL)
    check("a name that only starts like a header is full", areas("core/include/ecuio/serial.hpp")[0], FULL)
    check("a header beside a mapped path is full", areas("core/include/ecuio/serial.h", "core/include/ecuio/core.h")[0], FULL)
    check("serial.h runs the elm, bridge and cli suites", all(re.search(areas("core/include/ecuio/serial.h")[1], n)
          for n in ["Elm327SessionTest.x", "BridgeTest.x", "CliLogRunTest.x"]), True)
    check("serial.h skips the J2534 suites", bool(re.search(areas("core/include/ecuio/serial.h")[1], "J2534HealthTest.x")), False)
    check("a surrogate header runs the J2534 suites and skips the elm ones",
          (bool(re.search(areas("core/include/ecuio/surrogate_protocol.h")[1], "J2534HealthTest.x")),
           bool(re.search(areas("core/include/ecuio/surrogate_protocol.h")[1], "Elm327SessionTest.x"))), (True, False))
    check("an unlisted core file is full", areas("core/src/not_listed.cpp")[0], FULL)
    check("an unlisted test file is full", areas("tests/fakes/fake_ecu.h")[0], FULL)
    got = areas("tests/core/test_core_replay.cpp", "changelog.d/x.txt")
    check("an unlisted test source runs its own suites", (got[0], bool(re.search(got[1], "CoreTest.x")),
          bool(re.search(got[1], "CliLogRunTest.x"))), (AREAS, True, False))
    check("a test source that is gone is full", areas("tests/core/test_gone.cpp")[0], FULL)
    check("one unlisted path makes it full", areas("cli/log/cmd_log.cpp", "core/src/not_listed.cpp")[0], FULL)
    check("a build file makes it full", areas("cli/log/cmd_log.cpp", "cli/CMakeLists.txt")[0], FULL)
    kind, regex, cross = areas("app/bridge/sessionbridge.cpp", "app/qml/A.qml")
    check("app C++ with QML", (kind, cross, bool(re.search(regex, "QmlTest.home"))), (AREAS, False, True))
    check("the QML words come from the files", bool(qml_files(root, "elm327")), True)

    tests_dir = os.path.join(root, "tests", "qml")
    some = sorted(fn for fn in os.listdir(tests_dir) if fn.startswith("tst_") and fn.endswith(".qml"))[0]
    kind, _, regex, cross = plan(["tests/qml/" + some], root)
    check("one QML test file runs its own test", (kind, regex, cross), (QML, r"^QmlTest\.(" + some[4:-4] + ")$", False))
    check("a QML test is anchored", bool(re.search(regex, "QmlTest." + some[4:-4] + "_more")), False)
    kit = "PhoneKit"
    files = {fn: read(root, "tests/qml/" + fn) for fn in os.listdir(tests_dir)}
    derived, todo = {kit}, [kit]
    while todo:
        k = todo.pop()
        for fn, text in files.items():
            if fn.endswith("Kit.qml") and fn[:-4] not in derived and re.search(r"\b" + k + r"\s*\{", text):
                derived.add(fn[:-4])
                todo.append(fn[:-4])
    users = sorted(fn[4:-4] for fn, text in files.items() if fn.startswith("tst_")
                   and any(re.search(r"\b" + k + r"\s*\{", text) for k in derived))
    check("a kit runs the files that derive from it", plan(["tests/qml/" + kit + ".qml"], root)[2],
          r"^QmlTest\.(" + "|".join(users) + ")$")
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, "tests", "qml"))
        for fn, text in [("AKit.qml", "TestCase {}"), ("BKit.qml", "AKit { id: t }"),
                         ("tst_one.qml", "BKit {}"), ("tst_two.qml", "AKit {\n}"), ("tst_three.qml", "TestCase {}"),
                         ("Helper.qml", "Item {}")]:
            with open(os.path.join(tmp, "tests", "qml", fn), "w", encoding="utf-8") as f:
                f.write(text)
        check("a kit reaches a kit's files", qml_tests_named(tmp, ["tests/qml/AKit.qml"]), ["one", "two"])
        with open(os.path.join(tmp, "tests", "qml", "AKit.qml"), "w", encoding="utf-8") as f:
            f.write("TestCase { property string w: 'deepword'; BKit {} }")
        check("a word in a nested kit reaches the test, cycles end", qml_files(tmp, "deepword"), ["one", "two"])
        with open(os.path.join(tmp, "tests", "qml", "AKit.qml"), "w", encoding="utf-8") as f:
            f.write("TestCase {}")
        check("a test file alone", qml_tests_named(tmp, ["tests/qml/tst_three.qml"]), ["three"])
        check("a kit nobody derives from", qml_tests_named(tmp, ["tests/qml/tst_three.qml", "tests/qml/BKit.qml"]),
              ["one", "three"])
        check("a helper beside a test file keeps every QmlTest",
              qml_tests_named(tmp, ["tests/qml/tst_three.qml", "tests/qml/Helper.qml"]), None)
    check("app QML runs every QML test", plan(["app/qml/Main.qml", "tests/qml/" + some], root)[2:], ("", False))
    check("a QML file that isn't a test or kit runs every QML test", plan(["tests/qml/helper.qml"], root)[2], "")
    check("a QML test and docs", plan(["docs/a.md", "tests/qml/" + some], root)[0], QML)
    check("the text names the regex", classify_text("tests/qml/" + some + "\n", root).split("\n")[2],
          "regex=" + r"^QmlTest\." + "(" + some[4:-4] + ")$")

    def own(*paths):
        kind, _, regex, cross = plan(list(paths), root)
        return kind, regex, cross

    kind, regex, cross = own("scripts/docs_only.py")
    check("a script with a self-test is scripts without cross", (kind, cross), (SCRIPTS, False))
    check("a script runs its own self-test", bool(re.search(regex, "DocsOnlyTest.SelfTest")), True)
    check("a script skips the others", any(re.search(regex, n) for n in
          ["VerifyScopeTest.SelfTest", "CoreTest.x", "BridgeTest.x", "QmlTest.home", "DocsOnlyTest.SelfTestMore"]), False)
    check("scripts and docs", own("docs/a.md", "scripts/verify_scope.py", "README.md")[:1], (SCRIPTS,))
    regex = own("docs/a.md", "scripts/docs_only.py")[1]
    check("docs beside a script run the docs lint and its self-test", (bool(re.search(regex, "DocsOnlyTest.Lint")),
          bool(re.search(regex, "DocsOnlyTest.SelfTest"))), (True, True))
    kinds_own = {"docs/a.md": ["DocsOnlyTest.Lint"], "README.md": ["DocsOnlyTest.Lint"],
                 "scripts/docs_only.py": ["DocsOnlyTest.SelfTest"],
                 "scripts/api_check.py": ["ApiCheckTest.SelfTest"],
                 ".github/workflows/ci.yml": ["DocsOnlyTest.SelfTest", "VerifyScopeTest.SelfTest"]}
    for a, b in itertools.combinations(kinds_own, 2):
        mixed = own(a, b)
        check(f"{a} with {b} is scripts", mixed[0], SCRIPTS)
        for n in kinds_own[a] + kinds_own[b]:
            check(f"{a} with {b} runs {n}", bool(re.search(mixed[1], n)), True)
    check("a script alone skips the docs lint",bool(re.search(own("scripts/docs_only.py")[1], "DocsOnlyTest.Lint")), False)
    check("two scripts run both self-tests", all(re.search(own("scripts/api_check.py", "scripts/abi_report.py")[1], n)
          for n in ["ApiCheckTest.SelfTest", "AbiReportTest.SelfTest"]), True)
    kind, regex, cross = own(".github/workflows/ci.yml", ".github/workflows/release.yaml")
    check("workflows run the scripts that read them", (kind, cross, bool(re.search(regex, "DocsOnlyTest.SelfTest")),
          bool(re.search(regex, "VerifyScopeTest.SelfTest")), bool(re.search(regex, "ApiCheckTest.SelfTest"))),
          (SCRIPTS, False, True, True, False))
    check("a workflow beside a script", own(".github/workflows/ci.yml", "scripts/tidy_cache.py")[0], SCRIPTS)
    check("a workflow's other files are full", own(".github/workflows/notes.txt")[0], FULL)
    check("a script with no self-test is full", own("scripts/verify.sh")[0], FULL)
    check("a shell script with a registered self-test is scripts", own("scripts/tidy-size-ratchet.sh")[0], SCRIPTS)
    check("a script nobody registers is full", own("scripts/not_registered.py")[0], FULL)
    check("one script without a self-test makes it full", own("scripts/docs_only.py", "scripts/not_registered.py")[0], FULL)
    check("a script beside C++ is full", own("scripts/docs_only.py", "core/src/sim/sim.cpp")[0], FULL)
    check("a script beside a build file is full", own("scripts/docs_only.py", "cli/CMakeLists.txt")[0], FULL)
    check("a script beside QML is full", own("scripts/docs_only.py", "app/qml/A.qml")[0], FULL)
    check("a script beside a test source is full", own("scripts/docs_only.py", "tests/core/test_core.cpp")[0], FULL)
    check("a script's reason", plan(["scripts/docs_only.py"], root)[1],
          "only docs, scripts and workflows with their own self-tests changed (1 file)")
    check("the text names the regex", classify_text("scripts/docs_only.py\n", root).split("\n")[2],
          r"regex=^(DocsOnlyTest\.SelfTest)$")
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, "tests"))
        with open(os.path.join(tmp, "tests", "CMakeLists.txt"), "w", encoding="utf-8") as f:
            f.write("add_test(NAME ATest.SelfTest\n    COMMAND ${P} ${S}/scripts/a.py selftest)\n"
                    "add_test(NAME BTest.SelfTest COMMAND ${P} ${S}/scripts/b.py -I --selftest)\n"
                    "add_test(NAME BTest.Check COMMAND ${P} ${S}/scripts/b.py check)\n"
                    "add_test(NAME CTest.Two COMMAND ${P} ${S}/scripts/c.py selftest)\n"
                    "add_test(NAME CTest.Three COMMAND ${P} ${S}/scripts/c.py selftest)\n")
        check("the self-tests come from the CMake file", script_tests(tmp),
              {"scripts/a.py": ["ATest.SelfTest"], "scripts/b.py": ["BTest.SelfTest"],
               "scripts/c.py": ["CTest.Two", "CTest.Three"]})
        check("a regex names each test once", scripts_regex(tmp, ["scripts/c.py", "scripts/c.py", "scripts/a.py"]),
              r"^(ATest\.SelfTest|CTest\.Three|CTest\.Two)$")
        check("a path with none has no regex", scripts_regex(tmp, ["scripts/a.py", "scripts/z.py"]), None)
        check("a shell script's test must be registered", scripts_regex(tmp, ["scripts/tidy-size-ratchet.sh"]), None)
        with open(os.path.join(tmp, "tests", "CMakeLists.txt"), "a", encoding="utf-8") as f:
            f.write("add_test(NAME ShellScriptsTest.SelfTest\n    COMMAND ${P} ${S}/t.py)\n")
        check("a registered shell script's test", scripts_regex(tmp, ["scripts/tidy-size-ratchet.sh"]),
              r"^(ShellScriptsTest\.SelfTest)$")

    for paths, want in [
        (["docs/a.md"], "no"),
        (["app/qml/A.qml"], "no"),
        ([], "no"),
        (["scripts/verify.sh"], "no"),
        (["core/a.cpp"], "yes"),
        (["core/a.c"], "yes"),
        (["core/include/ecuio/core.h"], "yes"),
        (["app/CMakeLists.txt"], "yes"),
        (["cmake/x.cmake"], "yes"),
        ([".clang-tidy"], "yes"),
        ([".github/clang-tidy-requirements.txt"], "yes"),
        (["docs/a.md", "tests/a.hpp"], "yes"),
    ]:
        check(f"tidy {paths}", tidy(paths)[0], want)

    check("the text", classify_text("app/qml/A.qml\n\napp/qml/A.qml\r\ndocs/b.md\n"),
          "plan=qml\nreason=only QML changed, or QML and docs (2 files)\ntidy=no\ntidy_why=no C++ changed\n")
    check("the text of nothing", classify_text(""),
          "plan=none\nreason=nothing changed\ntidy=no\ntidy_why=no C++ changed\n")
    check("a form feed and a next line are inside a path",
          classify_text("docs/a\x0cb.md\ndocs/c\x85d.md\n").split("\n")[1],
          "reason=only docs and markdown changed (2 files): runs the docs link and anchor lint")
    check("a path's trailing space is its own",
          classify_text("README.md \n").split("\n")[0], "plan=full")

    for spec, want in [
        ("Bridge,Qml", r"^(BridgeTest|QmlTest)\."),
        ("Bridge", r"^BridgeTest\."),
        ("BridgeTest", r"^BridgeTest\."),
        ("FakeFixture", r"^FakeFixture\."),
        ("c_abi", r"^c_abi$"),
        ("c_abi,c_abi_shared", r"^(c_abi|c_abi_shared)$"),
        ("Bridge,c_abi", r"^(BridgeTest\.|c_abi$)"),
        ("Bridge,Qml,c_abi,c_abi_shared", r"^((BridgeTest|QmlTest)\.|(c_abi|c_abi_shared)$)"),
        (" Bridge , Qml ", r"^(BridgeTest|QmlTest)\."),
        ("Bridge,Bridge", r"^BridgeTest\."),
    ]:
        check(spec, suite_regex(spec)[0], want)
    check("each name's regex", suite_regex("Bridge,c_abi")[1],
          [("Bridge", r"^BridgeTest\."), ("c_abi", r"^c_abi$")])

    for spec in ["", "Bridge,", ",Qml", "Bridge,,Qml", "Bridge.Foo", "^Bridge", "Br idge"]:
        try:
            got = suite_regex(spec)
        except ValueError:
            continue
        fails.append(f"'{spec}' was accepted: {got!r}")

    for line in fails:
        print("FAIL", line, file=sys.stderr)
    print(f"verify_scope selftest: {len(fails)} failed")
    return 1 if fails else 0
