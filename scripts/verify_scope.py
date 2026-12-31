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
import itertools
import os
import re
import sys
import tempfile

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
        sys.stdout.write(f"core={core}\nreason={why}\ntidy={ci_tidy(paths)}\nbuild={ci_build(paths)}\n"
                         f"safety={ci_safety(paths)}\n")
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
