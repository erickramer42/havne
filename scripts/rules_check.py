#!/usr/bin/env python3
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

TRANSPORTS = {
    "elm327": ("core/src/transports/elm327_transport.cpp", "ecuio_elm327_query_keys"),
    "j2534": ("core/src/transports/j2534_transport.cpp", "ecuio_j2534_query_keys"),
    "socketcan": ("core/src/transports/socketcan_transport.cpp", "ecuio_socketcan_query_keys"),
    "dvi": ("core/src/transports/dvi_transport.cpp", "ecuio_dvi_query_keys"),
}
QUOTED = re.compile(r'"([^"\n]*)"')


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def request_keys(params_text):
    return sorted(set(re.findall(r'\bq\.is\("(\w+)"\)', params_text)))


def transport_keys(text, symbol):
    m = re.search(re.escape(symbol) + r"\[\]\s*=\s*\{(.*?)\};", text, re.S)
    return set(QUOTED.findall(m.group(1))) if m else set()


def scrub_keys(text):
    m = re.search(r"kept_query_key.*?kKeys\[\]\s*=\s*\{(.*?)\};", text, re.S)
    return set(QUOTED.findall(m.group(1))) if m else set()


def scheme_keys(text, scheme):
    m = re.search(r'"%s":\s*\[(.*?)\]' % scheme, text, re.S)
    return set(QUOTED.findall(m.group(1))) if m else set()


def scan_request_keys(params, transports, scrub, qml):
    keys = request_keys(params)
    if not keys:
        return ["no request keys found in core/src/request/request_params.h: the pattern stopped matching, "
                "so the check would pass on nothing: match request_keys in scripts/rules_check.py "
                "to the file's form"]
    out = []
    for key in keys:
        for name, text in transports.items():
            if key not in transport_keys(text, TRANSPORTS[name][1]):
                out.append("request key '%s' is read in core/src/request/request_params.h but missing "
                           "from %s's key list (%s): add it there" % (key, name, TRANSPORTS[name][0]))
        if key not in scrub_keys(scrub):
            out.append("request key '%s' is missing from kept_query_key in core/src/scrub.cpp: "
                       "add it, or a scrubbed URI drops it" % key)
        for name in transports:
            if key not in scheme_keys(qml, name):
                out.append("request key '%s' is missing from schemeKeys['%s'] in "
                           "app/qml/SettingsUri.qml: add it, or Settings strips it" % (key, name))
    return out


KEY_CONST = re.compile(r'constexpr const char\* (k\w+Key)\s*=\s*"([a-z][a-z ]*[a-z]  )";')
HEAD_WRITE = re.compile(r'(?:lines \+=|return|e \+=)\s+(?:[\w.]+ \? "[a-z ]+  " : )?"([a-z][a-z ]*[a-z])  ')


def recorder_head_words(rows_text, recorder_text):
    consts = dict(KEY_CONST.findall(rows_text))
    words = {name: value.strip() for name, value in consts.items()}
    literals = set(HEAD_WRITE.findall(recorder_text))
    for pair in re.findall(r'\? "([a-z ]+)  " : "([a-z ]+)  "', recorder_text):
        literals |= set(pair)
    return words, literals


def scan_head_lines(rows_text, recorder_text, export_text):
    m = re.search(r"::head_line\(.*?\n\}\n", export_text, re.S)
    body = m.group(0) if m else ""
    words, literals = recorder_head_words(rows_text, recorder_text)
    if not words or not literals or not body:
        return ["no header lines found in the recorder or recording_export::head_line: a pattern "
                "stopped matching, so the check would pass on nothing: match KEY_CONST and HEAD_WRITE "
                "in scripts/rules_check.py to the recorder's form"]
    out = []
    for const in sorted(words):
        if const not in body and ('"%s  "' % words[const]) not in body:
            out.append("header line '%s' (rows::%s) is written by the recorder but has no entry in "
                       "recording_export::head_line (core/src/export_events.cpp): keep or drop it "
                       "there on purpose" % (words[const], const))
    for word in sorted(literals):
        if ('"%s  ' % word) not in body:
            out.append("header line '%s' is written by core/src/recording/recorder_text.cpp but has no entry "
                       "in recording_export::head_line (core/src/export_events.cpp): add it to "
                       "kKept or handle it" % word)
    return out


END_DEF = re.compile(r"#define\s+ECUIO_OPERATION_END_(\w+)\s+\d+u")
CHECK_DEF = re.compile(r"#define\s+ECUIO_OPERATION_CHECK_(\w+)\b")
CHECK_READINGS = {"RPM", "KMH", "VOLTS", "VOLTS_FROM_ECU"}


def word_list(text, anchor):
    m = re.search(re.escape(anchor) + r".*?\{(.*?)\};", text, re.S)
    return QUOTED.findall(m.group(1)) if m else []


def scan_operation_words(operation_h, recorder_text, cli_words):
    ends = END_DEF.findall(operation_h)
    checks = set(CHECK_DEF.findall(operation_h)) - CHECK_READINGS
    recorder = word_list(recorder_text, "kEnds[]")
    spoken = word_list(cli_words, "dump_end_word")
    if not ends or not checks or not recorder or not spoken:
        return ["no operation ends or check bits found: a pattern stopped matching, so the "
                "check would pass on nothing: match END_DEF, CHECK_DEF and the word lists in "
                "scripts/rules_check.py to the headers again"]
    out = []
    if len(recorder) != len(ends):
        out.append("operation.h has %d ends but kEnds in core/src/recording/recorder_text.cpp has %d "
                   "words: a new end needs its words there" % (len(ends), len(recorder)))
    if len(spoken) != len(ends):
        out.append("operation.h has %d ends but dump_end_word in cli/operation/operation_words.h has %d "
                   "words: a new end needs its words there" % (len(ends), len(spoken)))
    for bit in sorted(checks):
        if "ECUIO_OPERATION_CHECK_%s," % bit not in cli_words:
            out.append("check bit ECUIO_OPERATION_CHECK_%s has no entry in kDumpWarnings "
                       "(cli/operation/operation_words.h): add its words there" % bit)
    return out


DEF_DIR = re.compile(r"(?:target_compile_definitions|add_compile_definitions|COMPILE_DEFINITIONS)"
                     r"[^)]*\)", re.S)
PATHY = re.compile(r"\$\{(?:CMAKE_\w*SOURCE_DIR|CMAKE_\w*BINARY_DIR|PROJECT_\w*DIR|\w*_DIR|\w*_PATH)\}"
                   r"|\$<TARGET_FILE|\b[A-Za-z]:[\\/]|=\s*\\?\"?/(?:usr|home|opt|tmp)/")


def scan_definition_paths(name, text):
    out = []
    for m in DEF_DIR.finditer(text):
        if PATHY.search(m.group(0)):
            line = text.count("\n", 0, m.start()) + 1
            out.append("%s:%d: a path in a compile definition: pass it in ctest's environment "
                       "(set_tests_properties ENVIRONMENT) and read it with getenv, so a moved tree "
                       "or a cached build keeps working" % (name, line))
    return out


def cli_top_blocks(text):
    stack = []
    out = []
    for no, line in enumerate(text.split("\n"), 1):
        if re.match(r"^namespace\s*(\w*)\s*\{", line):
            stack.append(("ns", re.match(r"^namespace\s*(\w*)", line).group(1)))
            continue
        if line.startswith("}") and not line.startswith("};"):
            if stack:
                stack.pop()
            continue
        if line.startswith("};"):
            if stack:
                stack.pop()
            continue
        if stack and stack[-1][0] == "block":
            continue
        if line.startswith("{") or (line and not line[0].isspace() and line.rstrip().endswith("{")
                                    and not line.startswith("#")):
            if stack and stack[-1] == ("ns", "cmd"):
                head = line
                back = no - 2
                lines = text.split("\n")
                if line.startswith("{"):
                    parts = []
                    while (back >= 0 and lines[back].strip() and not lines[back].startswith(("}", "//", "/*", " *"))
                           and not lines[back].rstrip().endswith("*/")):
                        parts.insert(0, lines[back])
                        back -= 1
                    head = " ".join(parts)
                out.append((no, head))
            stack.append(("block", ""))
    return out


FUNC_NAME = re.compile(r"(\w+)\s*\(")
SKIP_HEAD = re.compile(r"^\s*(?:struct|class|enum|union|extern|template|typedef|using)\b")


def scan_cli_linkage(name, text, header_text):
    out = []
    for no, head in cli_top_blocks(text):
        if SKIP_HEAD.match(head) or "(" not in head or re.match(r"^\s*(?:static|inline)\b", head):
            continue
        m = FUNC_NAME.findall(head.split("(")[0] + "(")
        if not m:
            continue
        fn = m[-1]
        if not re.search(r"\b%s\b" % re.escape(fn), header_text):
            out.append("%s:%d: %s has external linkage in namespace cmd and no header declares it: "
                       "move it into the unnamed namespace, or declare it in a cli/*.h" % (name, no, fn))
    return out


def scan_cli_blocks(texts):
    if any(cli_top_blocks(t) for t in texts):
        return []
    return ["no top-level block found in namespace cmd across cli/*.cpp: the linkage scan has nothing "
            "to check: point cli_top_blocks at the new layout"]


def scan_cross_regex(verify_text, docs_text):
    m = re.search(r'-R "(J2534Routing\|[^"]+)"', verify_text)
    if not m:
        return ["scripts/verify.sh: the cross-arch ctest regex was not found: match scan_cross_regex "
                "in scripts/rules_check.py to verify.sh's -R line"]
    if m.group(1) not in docs_text:
        return ["docs/development.md does not carry verify.sh's cross-arch regex '%s': "
                "copy it there" % m.group(1)]
    return []


def scan_kits(files, roots):
    out = []
    kits = {n for n in files if not n.startswith("tst_")}
    for n in sorted(kits):
        if not n.endswith("Kit.qml"):
            out.append("tests/qml/%s: rename it <Name>Kit.qml (a helper) or tst_<name>.qml "
                       "(a test)" % n)
    kit_names = {n[:-4] for n in kits}
    for n in sorted(files):
        if not n.startswith("tst_"):
            continue
        root = roots.get(n, "")
        if root != "TestCase" and root not in kit_names:
            out.append("tests/qml/%s: its root is %s: derive it from TestCase or a <Name>Kit.qml "
                       "in tests/qml" % (n, root))
        elif root != "TestCase":
            stem = n[4:-4].split("_")[0].lower()
            if not root[:-3].lower().startswith(stem) and not stem.startswith(root[:-3].lower()):
                out.append("tests/qml/%s: derives %s, whose name does not share the file's prefix "
                           "'%s': name the kit for its tests" % (n, root, stem))
    return out


def qml_roots(directory):
    files = sorted(p.name for p in directory.glob("*.qml"))
    roots = {}
    for n in files:
        m = re.search(r"^([A-Za-z]+)\s*\{", (directory / n).read_text(encoding="utf-8"), re.M)
        roots[n] = m.group(1) if m else ""
    return files, roots


NEEDLE = bytes([99, 108, 97, 117, 100, 101])
NON_ALNUM = re.compile(rb"[^a-z0-9]+")


def scan_tool_name(name, data):
    if NEEDLE in NON_ALNUM.sub(b"", name.encode("utf-8").lower()) or             NEEDLE in NON_ALNUM.sub(b"", data.lower()):
        return ["%s: names the assistant or its config folder (a split or joined string counts): "
                "drop the name, and keep tool config out of git (.git/info/exclude)" % name]
    return []


def tracked_files():
    import subprocess
    run = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z"], capture_output=True, stdin=subprocess.DEVNULL)
    if run.returncode != 0:
        return None
    return [n for n in run.stdout.decode("utf-8").split(chr(0)) if n]


def scan_tool_names():
    return scan_tool_names_from(tracked_files())


def scan_tool_names_from(names):
    if not names:
        return ["git ls-files failed or listed nothing: the tool-name scan could not run: run it "
                "from a git checkout with git on PATH"]
    out = []
    for n in names:
        p = ROOT / n
        data = p.read_bytes() if p.is_file() else b""
        out += scan_tool_name(n, data)
    return out


def cmake_inputs(root):
    return [p for p in sorted((root / "tests").rglob("CMakeLists.txt")) +
            sorted((root / "cmake").glob("*")) if p.is_file()]


def scan_sets_empty(root):
    out = []
    if not cmake_inputs(root):
        out.append("no tests/**/CMakeLists.txt or cmake/* files found: the path scan has nothing to read: point scripts/rules_check.py at their new folder")
    if not list((root / "cli").rglob("*.cpp")) or not list((root / "cli").rglob("*.h")):
        out.append("no cli/*.cpp or cli/*.h files found: the linkage scan has nothing to read: point scripts/rules_check.py at their new folder")
    if not list((root / "tests" / "qml").glob("*.qml")):
        out.append("no tests/qml/*.qml files found: the kit scan has nothing to read: point scripts/rules_check.py at their new folder")
    return out


def check():
    out = []
    out += scan_tool_names()
    transports = {n: read(p) for n, (p, _) in TRANSPORTS.items()}
    out += scan_request_keys(read("core/src/request/request_params.h"), transports,
                             read("core/src/scrub.cpp"), read("app/qml/SettingsUri.qml"))
    out += scan_head_lines(read("core/src/recording/recording_rows.h"), read("core/src/recording/recorder_text.cpp"),
                           read("core/src/export_events.cpp"))
    out += scan_operation_words(read("core/include/ecuio/operation.h"),
                                read("core/src/recording/recorder_text.cpp"),
                                read("cli/operation/operation_words.h"))
    out += scan_sets_empty(ROOT)
    cmake_files = cmake_inputs(ROOT)
    for p in cmake_files:
        if p.is_file():
            rel = p.relative_to(ROOT).as_posix()
            out += scan_definition_paths(rel, read(rel))
    headers = "\n".join(p.read_text(encoding="utf-8", errors="replace")
                        for p in (ROOT / "cli").rglob("*.h"))
    cli_sources = sorted((ROOT / "cli").rglob("*.cpp"))
    cli_texts = [p.read_text(encoding="utf-8", errors="replace") for p in cli_sources]
    out += scan_cli_blocks(cli_texts)
    for p, text in zip(cli_sources, cli_texts):
        out += scan_cli_linkage(p.relative_to(ROOT).as_posix(), text, headers)
    out += scan_cross_regex(read("scripts/verify.sh"), read("docs/development.md"))
    files, roots = qml_roots(ROOT / "tests" / "qml")
    out += scan_kits(files, roots)
    return out


def selftest():
    params = read("core/src/request/request_params.h")
    transports = {n: read(p) for n, (p, _) in TRANSPORTS.items()}
    scrub, qml = read("core/src/scrub.cpp"), read("app/qml/SettingsUri.qml")
    rows, rec, exp = (read("core/src/recording/recording_rows.h"), read("core/src/recording/recorder_text.cpp"),
                      read("core/src/export_events.cpp"))
    verify, docs = read("scripts/verify.sh"), read("docs/development.md")
    op_h, op_words = read("core/include/ecuio/operation.h"), read("cli/operation/operation_words.h")
    headers = "\n".join(p.read_text(encoding="utf-8", errors="replace")
                        for p in (ROOT / "cli").rglob("*.h"))
    files, roots = qml_roots(ROOT / "tests" / "qml")

    def need(label, found, fix):
        if not found:
            print("selftest: %s: the planted violation passed" % label)
            return 1
        if not any(fix in f for f in found):
            print("selftest: %s: the refusal does not name its fix: %s" % (label, found))
            return 1
        return 0

    bad = 0
    bad += need("request key", scan_request_keys(
        params + '\nq.is("newkey")', transports, scrub, qml), ": add it")
    bad += need("head line", scan_head_lines(rows, rec, exp.replace('"focus  ",', "")), "export_events.cpp): ")
    bad += need("definition path", scan_definition_paths(
        "t", "target_compile_definitions(x PRIVATE DIR=\"${CMAKE_SOURCE_DIR}/a\")"), "read it with getenv")
    bad += need("cli linkage", scan_cli_linkage(
        "x.cpp", "namespace cmd {\n\nint zzplanted_helper(int a)\n{\n    return a;\n}\n\n}\n", headers),
        "move it into the unnamed namespace")
    bad += need("empty cli blocks", scan_cli_blocks(["int x;\n", ""]), "point cli_top_blocks")
    if scan_cli_blocks(["namespace cmd {\n\nint f(int a)\n{\n    return a;\n}\n\n}\n"]):
        print("selftest: cli blocks: a file with a block was refused")
        bad += 1
    bad += need("cross regex", scan_cross_regex(verify, docs.replace("Conversation|Modules", "Conversation")), "copy it there")
    bad += need("kit name", scan_kits(files + ["Helper.qml"], roots), "rename it")
    bad += need("kit prefix", scan_kits(files, dict(roots, **{"tst_theme.qml": "SettingsKit"})), "name the kit")
    if scan_kits(["ThemeKit.qml", "tst_Theme.qml"], {"tst_Theme.qml": "ThemeKit"}):
        print("selftest: kit stem: a capitalized stem was compared against a lowercased root")
        bad += 1
    planted = ('DIR = "/" + ".%s" + "%s" + "/"' % (NEEDLE[:2].decode(), NEEDLE[2:].decode())).encode()
    bad += need("tool name in content", scan_tool_name("scripts/hooks/deny.py", planted), "out of git")
    bad += need("tool name in path", scan_tool_name("scripts/hooks/" + NEEDLE.decode() + "_deny.py", b""), "out of git")
    bad += need("operation end", scan_operation_words(
        op_h + "\n#define ECUIO_OPERATION_END_ZZ 21u", rec, op_words), "needs its words there")
    bad += need("operation check", scan_operation_words(
        op_h + "\n#define ECUIO_OPERATION_CHECK_ZZ 0x40000u", rec, op_words), "add its words there")
    bad += need("empty operation words", scan_operation_words("", "", ""), "match END_DEF")
    bad += need("empty request keys", scan_request_keys("", transports, scrub, qml), "match request_keys")
    bad += need("empty head lines", scan_head_lines("", "", ""), "match KEY_CONST")
    import tempfile
    with tempfile.TemporaryDirectory() as empty:
        got = scan_sets_empty(Path(empty))
        if len(got) != 3:
            print("selftest: empty scan sets: %d of 3 missing directories reported" % len(got))
            bad += 1
    bad += need("tool names without git", scan_tool_names_from(None), "git checkout")
    bad += need("tool names empty list", scan_tool_names_from([]), "git checkout")
    return 1 if bad else 0


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ("check", "selftest"):
        print("usage: rules_check.py check | selftest")
        return 2
    if sys.argv[1] == "selftest":
        return selftest()
    bad = selftest()
    if bad:
        return bad
    found = check()
    for line in found:
        print(line)
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
