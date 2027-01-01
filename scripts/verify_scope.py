# File/layer: scripts/verify_scope.py | Python 3.8+, no packages
# Testing: UNIT, its own self-test (ctest VerifyScopeTest.SelfTest); run by
#          scripts/verify.sh
#
# Which steps a change needs (verify.sh --changed) and which ctest regex
# names a list of suites (verify.sh --suite). The table is conservative:
# a path it doesn't name takes the full run, so a new kind of file costs
# time and never coverage. Only the full run counts as a verify for a PR.
#
#   python3 scripts/verify_scope.py classify < paths      one path per line
#   python3 scripts/verify_scope.py ci < paths            core=, tidy=, build=yes|no for CI
#   python3 scripts/verify_scope.py own < paths           own_<group>=yes|no for CI
#   python3 scripts/verify_scope.py suite Bridge,Qml,c_abi
#   python3 scripts/verify_scope.py selftest
#
# classify prints plan=full|areas|qml|scripts|none, reason=, tidy=yes|no and tidy_why=,
# and for plan=areas also regex= (the ctest -R that runs the areas' suites) and
# cross=yes|no (whether the x86 steps apply). Areas are the table below: a
# path in core/src, cli/, app/, a test file or one of the public headers named
# below maps to the groups of suites that read its output; a path the table
# doesn't name, a header added later among them, takes the full run. plan=qml
# also prints a regex= when every QML path is a tests/qml test file or kit:
# the QmlTest of each file that is, or derives from, a changed one.
# plan=scripts is a change of docs and of files that have their own self-test
# (a scripts/*.py that tests/CMakeLists.txt registers with a selftest argument,
# and the workflow files, which docs_only.py and this script read): no build,
# no x86 steps, and the regex= runs those self-tests alone. Any other path
# beside them takes the full run.
# suite prints the regex, then one line per name: the name, a tab and that
# name's own regex, which verify.sh uses to refuse a name matching nothing.

import importlib.util
import os
import re
import sys

FULL = "full"
QML = "qml"
NONE = "none"
AREAS = "areas"
SCRIPTS = "scripts"
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
RANK = {NONE: 0, QML: 1, AREAS: 2, FULL: 3}
DOCS_LINT = r"^DocsOnlyTest\.Lint$"
WORKFLOW_SCRIPTS = ("scripts/docs_only.py", "scripts/verify_scope.py")

CPP = (".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inc")
TIDY_CONFIG = (".clang-tidy", ".github/clang-tidy-requirements.txt")


def is_build_file(path):
    return os.path.basename(path) == "CMakeLists.txt" or path.endswith(".cmake")


def classify_path(path):
    """The steps one repo-relative path needs: FULL, QML or NONE"""
    if is_build_file(path):
        return FULL
    if path.startswith("docs/") or (path.startswith("changelog.d/") and path.endswith(".txt")):
        return NONE
    # tests/ can hold a fixture that a test reads, whatever its extension
    if path.endswith(".md") and not path.startswith("tests/"):
        return NONE
    # A new QML file also needs app/CMakeLists.txt, which takes the full run
    if path.endswith(".qml") and path.startswith(("app/qml/", "tests/qml/")):
        return QML
    return FULL



# Suite groups: the first pattern a ctest suite name (the text before the first
# dot) matches names its group; a name matching none is "engine", so a new
# suite is run by every area that runs the engine.
GROUPS = [
    ("abi", r"(Python|Exports|SchemaKeys)\w*|c_abi\w*"),
    ("pkg", r"(Wheel|Example|Notices|Sbom|Docs|Tidy|VerifyScope|Golden|RecordingCompare"
            r"|AbiReport|ApiCheck|PlainTextPin|VpicWmi|DtcTitles|Required"
            r"|SchemaFixtures|ProbeNotes|CtestIncludeNames|DiscoveryTimeout)\w*"),
    ("elm", r"(Elm327|Dvi|SerialPorts|CliElm327)\w*"),
    ("j2534", r"(J2534\w*|FakeFixture)"),
    ("can", r"(SocketCan|IsoTp|Vcan|SimBus|SimCarBus|CliCan)\w*"),
    ("sandbox", r"(Sandbox|Wasm|Wamr|Vendored)\w*"),
    ("bridge", r"(BridgeTest|RecordingViewTest|RecordingExportTest|ViewerFramesTest"
               r"|ReadOnceTest|FrameFilterTest|ObdbImportTest)"),
    ("cli", r"Cli\w*"),
    ("qml", r"QmlTest"),
    ("files", r"(Recorder|ArmedRecorder|Recording\w*|Export\w*|CsvExport|FolderExport|Scrub\w*"
              r"|FramesRead|Import\w*|Csv\w*|Candump|CheckRules|Health\w*)Test"),
    ("signals", r"(Signal\w*|Computed\w*|Condition\w*|Plugin\w*|Base64|Json)Test"),
]
# every group but abi and pkg: what a change to the engine can reach (abi's
# suites read the public headers, pkg's the packages)
INNER = ["engine", "files", "signals", "elm", "j2534", "can", "bridge", "cli", "qml"]

# (path pattern, areas) in order, first match wins; an area is (groups, qml)
# where qml is "all", "none" or a word that a QmlTest's file must mention
def area(groups, qml="none"):
    return {"groups": groups, "qml": qml}


ENGINE_WIDE = area(INNER, "all")
SESSION_WIDE = area(INNER + ["abi"], "all")
OPERATION_GROUPS = ["engine", "elm", "j2534", "can", "bridge", "cli", "signals", "abi"]
AREA_TABLE = [
    (r"core/src/(operation_|dump_|core_operation|core_recovery|journal_list)\w*\.cpp$", area(OPERATION_GROUPS, "operation")),
    (r"core/src/(consent_|core_consent|unlock_line)\w*\.cpp$", area(OPERATION_GROUPS, "consent")),
    (r"core/src/(conversation|core_conversation)\w*\.cpp$", area(OPERATION_GROUPS, "conversation")),
    (r"core/src/store_file\.cpp$", area(OPERATION_GROUPS, "all")),
    (r"core/src/sha256\.(cpp|h)$", area(OPERATION_GROUPS, "all")),
    (r"core/src/obdb_import\.cpp$", area(["signals", "bridge", "cli", "abi"], "obdb")),
    (r"core/src/shared_core\.cpp$", area(["abi"], "none")),
    (r"core/src/(core|core_\w+|host_awake\w*|host_end_hold|host_power|replay_transport|session_focus|session_listeners|uri_profile)\.cpp$", SESSION_WIDE),
    (r"core/src/(elm327_|dvi_)|core/src/serial_ports\.", area(["elm", "bridge"], "elm327")),
    (r"core/src/j2534_|core/src/surrogate_log_names\.h|surrogate/[^/]*$",
     area(["j2534", "bridge"], "j2534")),
    (r"core/src/socketcan_", area(["can"], "none")),
    (r"core/src/(recording|recorder|export|import|csv|candump|pcapng|frames|frame_rows|scrub|health"
     r"|folder_files|dtc_titles)", area(["files", "bridge", "cli"], "all")),
    (r"core/src/(signal|computed|condition|live_check|frame_check|plugin|json|base64)", area(["signals", "files", "bridge", "cli"], "all")),
    (r"core/src/(wasm_|guest_abi)", area(["sandbox", "signals", "bridge"], "none")),
    (r"core/src/(request_|obd2|uds_|pid_support|refused_signals|sim|mock_|isotp|frame_decoder|frame_reassembly|talk_seam"
     r"|security_|tier2|profile_|diagnostics|vin|health|host_clock|queue|pull_queue|precise_wait)",
     ENGINE_WIDE),
    (r"core/include/ecuio/(internal|j2534)\.h$", area(INNER + ["abi"], "all")),
    (r"core/include/ecuio/(j2534_surrogate|surrogate_protocol)\.h$",
     area(["j2534", "bridge", "abi"], "j2534")),
    (r"core/include/ecuio/stream\.h$", area(["elm", "bridge", "qml", "abi"], "all")),
    (r"core/include/ecuio/serial\.h$", area(["elm", "bridge", "cli", "qml", "abi"], "all")),
    (r"core/include/ecuio/socketcan\.h$", area(["can", "bridge", "cli", "qml", "abi"], "all")),
    (r"cli/[^/]*\.(cpp|h)$", area(["cli"], "none")),
    (r"app/[^/]*\.(cpp|h|mm)$", area(["bridge", "qml"], "all")),
    (r"tests/test_(elm327|dvi)|tests/fake_dvi", area(["elm"])),
    (r"tests/test_cli_elm327|tests/fake_elm327", area(["elm", "bridge"])),
    (r"tests/(test_j2534|fake_j2534)", area(["j2534"])),
    (r"tests/test_(socketcan|vcan)", area(["can"])),
    (r"tests/test_bridge|tests/test_(one_store|store_)", area(["bridge"])),
    (r"tests/(test_cli|cli_[a-z0-9_]+\.(py|sh|cmake)|cli_[a-z0-9_]+_fixture\.cpp)", area(["cli"])),
    (r"tests/test_c_abi", area(["abi"])),
    (r"tests/test_(sandbox|wamr|wasm)", area(["sandbox"])),
    (r"tests/test_(signal|computed|condition|plugin)", area(["signals"])),
    (r"tests/test_(recording|recorder|armed|export|csv|import|candump|frames_read|health|scrub)",
     area(["files"])),
    (r"tests/test_(obd2|pacing|request|sim_|session_control|security|key_window|engine_talk|scan_retry|tier2|pick_only)",
     area(["engine"])),
]


CROSS = re.compile(r"^(surrogate/|core/src/(transports/j2534|surrogate_|access_cut)|core/include/ecuio/(j2534|surrogate_protocol)"
                   r"|(python/)?tests/.*j2534)")
APP = re.compile(r"^(app/|core/include/|tests/qml/|tests/app/test_qml)")


def needs(pattern, paths):
    return any(pattern.match(p) for p in paths)


FOLDER = re.compile(r"^(core/src|cli)/\w+/(?=[^/]+$)"
                    r"|^(tests)/(?:core/\w+|core|cli|app|fakes|bench)/(?=[^/]+$)"
                    r"|^(app)/(?:bridge|bluetooth|conditions|operation|platform|plugins|recording|signals)/(?=[^/]+$)")


def by_name(path):
    """path with its core/src, cli, tests or app folder dropped, so the table reads file names"""
    return FOLDER.sub(lambda m: next(g for g in m.groups() if g) + "/", path)


def area_of(path):
    """The area a path maps to, or None (a path the table doesn't name)"""
    for pattern, spec in AREA_TABLE:
        if re.match(pattern, by_name(path)):
            return spec
    return None


INCLUDE_DIRS = ("core", "cli", "app", "tests", "surrogate")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def includers(root):
    """{header file name: the source files that include it} over the C and C++ trees"""
    users = {}
    for top in INCLUDE_DIRS:
        for folder, _, names in os.walk(os.path.join(root, top)):
            for name in names:
                if not name.endswith(CPP):
                    continue
                rel = os.path.relpath(os.path.join(folder, name), root).replace(os.sep, "/")
                for inc in set(INCLUDE_RE.findall(read(root, rel))):
                    users.setdefault(os.path.basename(inc), []).append(rel)
    return users


def test_area(path, root):
    """The area of a test source the table doesn't name: the groups of its own suites"""
    suites = re.findall(r"^\s*TEST(?:_F|_P)?\(\s*(\w+)\s*,", read(root, path), re.M)
    return area(sorted({group_of(s) for s in suites}), "none") if suites else None


def header_areas(path, users, seen=(), root=None):
    """The areas of a core/src header: those of the files that include it, through
    other headers; None when any includer, or the header itself, maps to nothing"""
    spec = area_of(path)
    if spec:
        return [spec]
    if by_name(path).startswith("tests/bench_"):
        return []
    if path.startswith("tests/") and path.endswith(".cpp"):
        spec = test_area(path, root or ROOT)
        return [spec] if spec else None
    if not path.endswith(".h") or path in seen:
        return None if not path.endswith(".h") else []
    found = users.get(os.path.basename(path))
    if not found:
        return None
    specs = []
    for user in found:
        got = header_areas(user, users, seen + (path,), root)
        if got is None:
            return None
        specs += got
    return specs


def read(root, rel):
    with open(os.path.join(root, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def suite_universe(root):
    """The ctest suite names the tree registers, read from the test sources"""
    names = set()
    tests = os.path.join(root, "tests")
    for folder, _, files in os.walk(tests):
        for fn in files:
            if fn.startswith("test_") and fn.endswith(".cpp"):
                names.update(re.findall(r"^\s*TEST(?:_F|_P)?\(\s*(\w+)\s*,", read(folder, fn), re.M))
    cm = read(root, "tests/CMakeLists.txt")
    names.update(re.findall(r"add_test\(\s*NAME\s+(\w+)[.\s$]", cm))
    names.add("QmlTest")
    return names


def group_of(name):
    for group, pattern in GROUPS:
        if re.fullmatch(pattern, name):
            return group
    return "engine"


def qml_files(root, word):
    """The QmlTest names (file stems) whose file mentions word"""
    d = os.path.join(root, "tests", "qml")
    kits = {fn[:-4]: read(root, "tests/qml/" + fn) for fn in os.listdir(d) if fn.endswith("Kit.qml")}

    def text(fn):
        own = read(root, "tests/qml/" + fn)
        seen, todo, out = set(), [own], [own]
        while todo:
            cur = todo.pop()
            for n, t in kits.items():
                if n not in seen and re.search(r"\b" + n + r"\s*\{", cur):
                    seen.add(n)
                    out.append(t)
                    todo.append(t)
        return "".join(out)
    return sorted(fn[4:-4] for fn in os.listdir(d) if fn.startswith("tst_") and fn.endswith(".qml")
                  and word.lower() in text(fn).lower())


def areas_regex(root, specs, app=True):
    """The ctest -R regex for the union of the areas; QmlTest only with app"""
    groups, qml_all, words = set(), False, set()
    for spec in specs:
        groups.update(spec["groups"])
        if not app:
            continue
        if spec["qml"] == "all":
            qml_all = True
        elif spec["qml"] != "none":
            words.add(spec["qml"])
    suites = sorted(n for n in suite_universe(root) if group_of(n) in groups and n != "QmlTest"
                    and not n.startswith("c_abi"))
    # lower-case names are whole tests, not suites (c_abi, c_abi_shared)
    whole = sorted(n for n in suite_universe(root) if group_of(n) in groups and n.startswith("c_abi"))
    parts = []
    if suites:
        parts.append("(" + "|".join(suites) + r")\.")
    if whole:
        parts.append("(" + "|".join(whole) + ")$")
    qml = sorted({s for w in words for s in qml_files(root, w)})
    if app and ("qml" in groups or qml_all):
        parts.append(r"QmlTest\.")
    elif qml:
        parts.append(r"QmlTest\.(" + "|".join(qml) + ")$")
    return "^(" + "|".join(parts) + ")"


def qml_tests_named(root, paths):
    """The QmlTest names to run when every QML path is a test file under
    tests/qml (tst_<name>.qml, or a kit a test file derives from); None when
    any path is app QML or another file, which no table maps to its tests."""
    d = os.path.join(root, "tests", "qml")
    files = {fn: read(root, "tests/qml/" + fn) for fn in os.listdir(d) if fn.endswith(".qml")}
    stems, kits = set(), set()
    for p in paths:
        base = p[len("tests/qml/"):] if p.startswith("tests/qml/") else ""
        if base not in files:
            return None
        if base.startswith("tst_"):
            stems.add(base[4:-4])
        elif base.endswith("Kit.qml"):
            kits.add(base[:-4])
        else:
            return None
    # a kit reaches the test files that derive from it, and the kits that do
    seen = set()
    while kits - seen:
        kit = (kits - seen).pop()
        seen.add(kit)
        for fn, text in files.items():
            if re.search(r"\b" + kit + r"\s*\{", text):
                if fn.startswith("tst_"):
                    stems.add(fn[4:-4])
                elif fn.endswith("Kit.qml"):
                    kits.add(fn[:-4])
    return sorted(stems)


SHELL_SELFTESTS = {
    "scripts/verify-turn.sh": "TurnScriptsTest.SelfTest",
    "scripts/out_dirs.sh": "TurnScriptsTest.SelfTest",
    "scripts/msvc_env.sh": "MsvcEnvTest.SelfTest",
    "scripts/configure_tree.sh": "ConfigureTreeTest.SelfTest",
    "scripts/tidy-size-ratchet.sh": "ShellScriptsTest.SelfTest",
}


def script_tests(root):
    """{scripts/<file>: the test names that run its selftest}, from tests/CMakeLists.txt"""
    found = {}
    text = read(root, "tests/CMakeLists.txt")
    for name, body in re.findall(r"add_test\(\s*NAME\s+(\S+)(.*?)\)", text, re.S):
        if re.search(r"\bselftest\b", body):
            for script in re.findall(r"scripts/([\w.]+\.py)", body):
                found.setdefault("scripts/" + script, []).append(name)
    for script, name in SHELL_SELFTESTS.items():
        if re.search(r"add_test\(\s*NAME\s+" + re.escape(name) + r"\b", text):
            found.setdefault(script, []).append(name)
    return found


def scripts_regex(root, paths, lint_docs=False):
    """The ctest -R regex of the self-tests of paths (and the docs lint when lint_docs), or None when any path has none"""
    tests = script_tests(root)
    names = {"DocsOnlyTest.Lint"} if lint_docs else set()
    for p in paths:
        if p.startswith(".github/workflows/") and p.endswith((".yml", ".yaml")):
            got = [n for s in WORKFLOW_SCRIPTS for n in tests.get(s, [])]
        else:
            got = tests.get(p)
        if not got:
            return None
        names.update(got)
    return "^(" + "|".join(re.escape(n) for n in sorted(names)) + ")$"


def plural(count, noun):
    return f"{count} {noun}" if count == 1 else f"{count} {noun}s"


def plan(paths, root=None):
    """(plan, reason, regex, cross) for the changed paths; regex and cross are for AREAS"""
    if not paths:
        return NONE, "nothing changed", "", False
    kinds = [classify_path(p) for p in paths]
    worst = max(kinds, key=RANK.get)
    if worst == NONE:
        return SCRIPTS, "only docs and markdown changed (" + plural(len(paths), "file") + "): runs the docs link and anchor lint", \
            DOCS_LINT, False
    try:
        own = scripts_regex(root or ROOT, [p for p, k in zip(paths, kinds) if k != NONE], NONE in kinds)
    except OSError:
        own = None
    if own:
        return SCRIPTS, "only docs, scripts and workflows with their own self-tests changed (" \
            + plural(len(paths), "file") + ")", own, False
    if worst == QML:
        reason = "only QML changed, or QML and docs (" + plural(len(paths), "file") + ")"
        try:
            names = qml_tests_named(root or ROOT, [p for p, k in zip(paths, kinds) if k == QML])
        except OSError:
            names = None
        if names:
            return QML, reason + ": runs " + plural(len(names), "QmlTest"), \
                "^QmlTest\\.(" + "|".join(names) + ")$", False
        return QML, reason, "", False
    first = next(p for p, k in zip(paths, kinds) if k == FULL)
    if is_build_file(first):
        return FULL, first + " changes the build", "", False
    if any(is_build_file(p) for p in paths):
        return FULL, next(p for p in paths if is_build_file(p)) + " changes the build", "", False
    specs = []
    for p, k in zip(paths, kinds):
        if k == FULL:
            spec = area_of(p)
            if spec is None and p.startswith("core/src/") and p.endswith(".h"):
                try:
                    derived = header_areas(p, includers(root or ROOT), root=root)
                except OSError:
                    derived = None
                if derived:
                    specs += derived
                    continue
            if spec is None and p.startswith("tests/") and p.endswith(".cpp"):
                try:
                    spec = test_area(p, root or ROOT)
                except OSError:
                    spec = None
            if spec is None:
                return FULL, p + " is outside the table of areas", "", False
            specs.append(spec)
        elif k == QML:
            specs.append(area(["qml"], "all"))
    try:
        regex = areas_regex(root or ROOT, specs, needs(APP, paths))
    except OSError:
        return FULL, "the suites can't be read from the tests", "", False
    return AREAS, "areas of " + plural(len(paths), "changed file"), regex, needs(CROSS, paths)


def tidy(paths):
    """(applies, why): clang-tidy's inputs are C and C++, its config and the build"""
    hits = [p for p in paths
            if p.endswith(CPP) or p in TIDY_CONFIG or is_build_file(p)]
    if hits:
        return "yes", hits[0] + " changed (" + plural(len(hits), "C++ or build file") + ")"
    return "no", "no C++ changed"


def docs_only_module():
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "docs_only.py")
    spec = importlib.util.spec_from_file_location("docs_only", here)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def ci_core(paths):
    """(yes|no, reason): whether a change can reach CI's Qt-free jobs; a page
    core-and-tests checks against the code (docs_only.RUNS_CODE) does"""
    if not paths:
        return "yes", "no changed path to judge"
    runs_code = docs_only_module().runs_code
    for p in paths:
        if runs_code(p):
            return "yes", p + " is checked against the code by core-and-tests"
        kind = classify_path(p)
        if kind in (NONE, QML):
            continue
        spec = area_of(p)
        if is_build_file(p) or spec is None or not set(spec["groups"]) <= {"bridge", "qml"}:
            return "yes", p + " can reach core's jobs"
    return "no", "only the app, its tests, QML and docs changed"


CI_FILES = (".github/workflows/ci.yml", "scripts/verify_scope.py")


def ci_tidy(paths):
    """yes|no: whether clang-tidy has an input (the file-length ratchet runs in scope)"""
    if not paths or any(p in CI_FILES for p in paths):
        return "yes"
    return tidy(paths)[0]


def ci_build(paths):
    """yes|no: whether the app's build and ctest have anything to build or run; the
    libFuzzer harnesses are built by the fuzz job alone"""
    if not paths or any(p in CI_FILES or is_build_file(p) or not p.startswith("fuzz/") for p in paths):
        return "yes"
    return "no"


SAFETY = re.compile(
    r"^(core/src/(.*(flash|recovery)|operation/|plugin/plugin_operation|request/request_operation"
    r"|core_operation|dump_|consent_|core_consent\.|security_|unlock_line|journal_list)"
    r"|core/include/ecuio/(operation|dump)\.h$|verification/tla/|cli/operation/(operation_run|cmd_dump)"
    r"|cli/[^/]+/write_)")


def ci_safety(paths):
    """yes|no: whether a change touches dump, flash, consent, security-store or unlock code"""
    return "yes" if any(SAFETY.match(p) for p in paths) else "no"


MEASURE_ROOTS = ("core/", "cli/", "surrogate/")
MEASURE_FILES = ("scripts/verify_scope.py", "scripts/diff_cover.py", "scripts/mut_gate.py", "scripts/mut_lines.py")


def ci_measure(paths):
    """{mutate, sanitize: yes|no}: whether a change gives the measuring jobs of a
    pull request with no safety or abi label (mutation, sanitizers, diff-coverage)
    anything to measure: mutate for core/src, sanitize for C or C++ of core, cli
    or surrogate (the sanitizer build is core-only, so it measures no app line); a build file, a workflow or one of those scripts, and no
    path at all, answer yes to both"""
    if not paths or any(p in MEASURE_FILES or p.startswith(".github/") or is_build_file(p) for p in paths):
        return {"mutate": "yes", "sanitize": "yes"}
    return {
        "mutate": "yes" if any(p.startswith("core/src/") for p in paths) else "no",
        "sanitize": "yes" if any(p.startswith(MEASURE_ROOTS) and p.endswith(CPP) for p in paths) else "no",
    }


QML_PATHS = ("app/qml/", "tests/qml/")


def ci_qml(paths):
    """yes|no: whether a change touches the QML or its tests, which macos-build's
    QML shard runs on a pull request"""
    return "yes" if any(p.startswith(QML_PATHS) for p in paths) else "no"


DEEP_FILES = (".github/workflows/ci.yml", ".github/workflows/heavy.yml", "scripts/configure_tree.sh")


def ci_deep(paths):
    """the changed files that ask for a manual deep run before the merge, comma
    separated, or no"""
    hit = [p for p in DEEP_FILES if p in paths]
    return ",".join(hit) if hit else "no"


OWN_TABLE = [
    ("load", r"tests/bench_bridge|app/bridge"),
    ("fuzz", r"fuzz/|core/include/"),
    ("mac", r"app/|cli/|packaging/|third_party/|core/include/"
            r"|core/src/(elm327_(port|tcp|transport|stream|listen)|serial_ports|host_|win_utf8|store_file|dump_file|folder_files)"),
]


def ci_own(paths):
    """{group: yes|no}: whether a change touches the files of a job a plain PR skips"""
    out = {}
    for group, pattern in OWN_TABLE:
        hit = any(
            (is_build_file(p) and not p.startswith(("docs/", "tests/")))
            or p in CI_FILES
            or re.match(pattern, by_name(p))
            for p in paths
        )
        out[group] = "yes" if hit else "no"
    return out


def classify_text(text, root=None):
    # By line feed alone: splitlines() also splits on what a path may hold
    lines = (line.rstrip("\r") for line in text.split("\n"))
    paths = list(dict.fromkeys(line for line in lines if line))
    kind, reason, regex, cross = plan(paths, root)
    applies, why = tidy(paths)
    extra = ""
    if kind == AREAS:
        app = "yes" if needs(APP, paths) else "no"
        extra = f"regex={regex}\ncross={'yes' if cross else 'no'}\napp={app}\n"
    elif kind in (QML, SCRIPTS) and regex:
        extra = f"regex={regex}\n"
    return f"plan={kind}\nreason={reason}\n{extra}tidy={applies}\ntidy_why={why}\n"


def suite_name(name):
    """(test-name stem, whether it is a whole test's name) for one --suite name"""
    if not re.fullmatch(r"[A-Za-z0-9_]+", name):
        raise ValueError(f"'{name}' isn't a suite name (-R takes a regex)")
    # c_abi and c_abi_shared are single tests, not gtest suites with cases
    if name.islower():
        return name, True
    if name.endswith(("Test", "Fixture")):
        return name, False
    return name + "Test", False


def alternatives(names):
    return names[0] if len(names) == 1 else "(" + "|".join(names) + ")"


def suite_regex(spec):
    """(the regex for every name, [(name, its own regex)])"""
    names = list(dict.fromkeys(n.strip() for n in spec.split(",")))
    suites, whole, each = [], [], []
    for name in names:
        stem, is_whole = suite_name(name)
        (whole if is_whole else suites).append(stem)
        each.append((name, "^" + stem + ("$" if is_whole else r"\.")))
    dotted = alternatives(suites) + r"\." if suites else ""
    exact = alternatives(whole) + "$" if whole else ""
    if dotted and exact:
        return "^(" + dotted + "|" + exact + ")", each
    return "^" + (dotted or exact), each


def selftest():
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "verify_scope_selftest.py")
    spec = importlib.util.spec_from_file_location("verify_scope_selftest", here)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.selftest()


def main(argv):
    command = argv[1] if len(argv) > 1 else ""
    if command == "selftest" and len(argv) == 2:
        return selftest()
    if command == "classify" and len(argv) == 2:
        data = sys.stdin.buffer.read().decode("utf-8", "replace")
        sys.stdout.write(classify_text(data))
        return 0
    if command == "ci" and len(argv) == 2:
        data = sys.stdin.buffer.read().decode("utf-8", "replace")
        paths = [line.rstrip("\r") for line in data.split("\n") if line.rstrip("\r")]
        core, why = ci_core(paths)
        measure = ci_measure(paths)
        sys.stdout.write(f"core={core}\nreason={why}\ntidy={ci_tidy(paths)}\nbuild={ci_build(paths)}\n"
                         f"safety={ci_safety(paths)}\nmutate={measure['mutate']}\nsanitize={measure['sanitize']}\n"
                         f"qml={ci_qml(paths)}\ndeep={ci_deep(paths)}\n")
        return 0
    if command == "own" and len(argv) == 2:
        data = sys.stdin.buffer.read().decode("utf-8", "replace")
        paths = [line.rstrip("\r") for line in data.split("\n") if line.rstrip("\r")]
        for group, value in ci_own(paths).items():
            sys.stdout.write(f"own_{group}={value}\n")
        return 0
    if command == "suite" and len(argv) == 3:
        try:
            regex, each = suite_regex(argv[2])
        except ValueError as error:
            print(f"verify_scope: {error}", file=sys.stderr)
            return 2
        print(regex)
        for name, one in each:
            print(f"{name}\t{one}")
        return 0
    print("usage: verify_scope.py classify | ci | own | suite <names> | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
