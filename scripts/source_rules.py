import contextlib
import io
import os
import re
import sys
import tempfile

USAGE = "usage: source_rules.py check [<root>] | selftest"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE_DIRS = ("core", "cli", "surrogate", "app", "tests", "fuzz")
QT_FREE_DIRS = ("core", "cli", "surrogate", "fuzz")
PRODUCT_DIRS = ("core", "cli", "surrogate", "app")
EXTENSIONS = (".c", ".cc", ".cpp", ".h", ".hpp", ".mm")

FLOW_ASSIGN = re.compile(r"(?<![\w])[\w\]\)]*\.flow\s*=(?!=)([^;]*);")
SHELL_DIRS = ("scripts", "tests", ".github")
EVAL_STATUS = re.compile(r"""\beval\s+"\$\((?:[^()]|\([^()]*\))*\)"\s*(?:\|\||&&)""")
QT_INCLUDE = re.compile(r"Qt\w*(/|$)|Q[A-Z]\w*$")
HEX = "0123456789abcdefABCDEF"

INTERNAL_HEADERS = {"internal.h", "j2534_surrogate.h", "j2534_ptypes.h", "surrogate_protocol.h"}
GENERATED_PUBLIC = {"version.h"}
SURROGATE_WIRE = {"j2534_ptypes.h", "surrogate_protocol.h"}
SURROGATE_ECUIO = SURROGATE_WIRE | {"j2534.h", "sur_fingerprint.h"}
SURROGATE_CORE = {"core/src/access_cut.h"}
TRANSPORTS = "core/src/transports/"
DECODERS = "core/src/signal/"
INCLUDE_ROOTS = ("core/src", "cli", "app")
FOLDERS = {
    "core/src/transports": ("elm327_", "j2534_", "socketcan_", "mock_", "replay_", "dvi_"),
    "core/src/request": ("request_",),
    "core/src/sim": ("sim_", "sim."),
    "core/src/signal": ("signal_", "signals.", "frame_decoder.", "def_index.", "computed."),
    "core/src/recording": ("recording_", "recorder"),
    "core/src/operation": ("operation_",),
    "core/src/plugin": ("plugin_", "plugin."),
    "cli/operation": ("operation_", "write_", "cmd_write", "cmd_dump"),
    "app/bridge": ("bridge_", "bridgeformats.", "bridgeseams.", "bridgesingleton.", "bridgestate.", "bridgetext."),
    "app/bluetooth": ("bt", "ble", "bluetooth", "pairedclassic"),
    "app/recording": ("recording",),
    "app/plugins": ("pluginstore",),
}

WRITERS = {
    "core/src/folder_files.h": "the partial-and-rename helpers and the lock file",
    "core/src/recording/recorder_text.cpp": "a recording's files, written as it records into its own new folder",
    "core/src/transports/elm327_log.cpp": "the wire log, appended as the session runs",
    "core/src/transports/j2534_surrogate_log.cpp": "the surrogate's session log, appended as the session runs",
    "core/src/transports/j2534_surrogate_posix.cpp": "the Linux surrogate's session log, appended as the session runs",
    "core/src/transports/elm327_port.cpp": "a serial port, not a file",
}
LOCALE_FREE = {"core/src/recording/recording_rows.h": "parse_number's C-locale fallback"}

PATH_A_APIS = (
    "CreateFile", "CreateFile2", "LoadLibrary", "LoadLibraryEx", "GetModuleFileName",
    "GetModuleHandle", "GetModuleHandleEx", "CreateProcess", "FindFirstFile", "FindFirstFileEx",
    "FindNextFile", "DeleteFile", "MoveFile", "MoveFileEx", "ReplaceFile", "CopyFile", "CopyFileEx",
    "GetFileAttributes", "GetFileAttributesEx", "SetFileAttributes", "CreateDirectory",
    "RemoveDirectory", "GetFullPathName", "GetTempPath", "GetTempFileName",
    "GetCurrentDirectory", "SetCurrentDirectory", "ShellExecute", "ShellExecuteEx",
    "GetLongPathName", "GetShortPathName", "SearchPath", "CreateHardLink", "CreateSymbolicLink",
    "GetDiskFreeSpaceEx", "GetVolumeInformation", "SetDllDirectory", "AddDllDirectory",
    "CreateNamedPipe", "WaitNamedPipe", "CallNamedPipe", "GetPrivateProfileString",
    "WritePrivateProfileString",
)

FIX = {
    "cli-include": "havne-cli includes only core/CMakeLists.txt's ECUIO_PUBLIC_HEADERS, "
                   "its own files and system headers: make what it needs public, or move it into cli/",
    "core-include": "core never includes Qt or app/: keep it in app/, or hand core's part over the C ABI",
    "app-include": "the app reaches core only through the C ABI and parses no frames: add an ecuio_ "
                   "function to a header in ECUIO_PUBLIC_HEADERS (core/CMakeLists.txt) that hands "
                   "the app final display values, and keep the parsing in core/src",
    "transport-decode": "a transport encodes requests and hands raw frames to the session "
                        "(session.h), which decodes them: nothing in core/src/transports/ includes a header "
                        "from core/src/signal/; move the decoding into signal/frame_decoder.cpp and keep "
                        "the transport to bytes",
    "folder": "a core/src, cli or app file whose name starts with a prefix in FOLDERS here lives in that "
              "folder, where the folder rules (transport-decode) find it: move it there, or name it "
              "for the folder it is in",
    "surrogate-include": "the surrogate includes only " + ", ".join(sorted(SURROGATE_ECUIO))
                         + " and " + ", ".join(sorted(SURROGATE_CORE))
                         + ": a header both trees read for the pipe joins SURROGATE_WIRE here and "
                           "_app_shared_headers in the root CMakeLists.txt",
    "fingerprint": "the root CMakeLists.txt's _app_shared_headers and SURROGATE_WIRE here list "
                   "the same headers, so the fingerprint covers every header on the pipe",
    "header-list": "a header in core/include/ecuio is public (ECUIO_PUBLIC_HEADERS in "
                   "core/CMakeLists.txt: plain C, every declaration exported) or internal "
                   "(INTERNAL_HEADERS here), never both or neither",
    "bare-name": "prefix it ECUIO_ (public) or name it kLikeThis (internal): "
                 "bare QT_, MOCK_ and OBD2_ names meet Qt's and the profiles'",
    "whole-file": "write a whole file as folder_files.h does (partial_name, then rename_to); "
                  "a file written as it goes joins WRITERS here with its reason",
    "locale": "parse numbers without the locale (recording_rows.h's parse_number, "
              "std::from_chars for integers): the app's Qt sets the process's locale",
    "append-text": "an offset that adds up snprintf's returns runs past the buffer once a write truncates: "
                   "append with ecuio_append_text (core/src/bounded_text.h)",
    "eval-status": "eval \"$(cmd)\" || ... tests eval's status, which is 0 when cmd printed nothing and failed: "
                   "assign first (out=$(cmd) || fail), test that status, then eval \"$out\"",
    "flow-id": "a transport's Flow Control ID is the request's physical ID paired with the response ID "
               "(ISO 15765-4 6.3.2.1): assign it from isotp_flow_control_id(rx, tx) in isotp.h, "
               "never from a tx ID directly",
    "qml-testcase": "the QML test engine resolves TestCase's helpers (findChild, tryCompare, verify, ...) "
                    "globally, so app code calling one passes every QML case and throws only in the app: "
                    "reach the item through an id, a property or a Connections signal instead",
    "a-api": "call the W form with a UTF-16 path (win_utf8.h): an A call reads the "
             "ANSI code page",
}


def blank(text, keep_strings):
    """Comments (and strings unless kept) as spaces, newlines kept"""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif c == "R" and text.startswith('R"', i) and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")
                                                        or text[i - 1] in "uUL8"):
            k = text.find("(", i + 2)
            delim = text[i + 2:k] if k >= 0 else ""
            end = text.find(")" + delim + '"', k)
            j = n if k < 0 or end < 0 else end + len(delim) + 2
            piece = text[i:j]
            out.append(piece if keep_strings else re.sub(r"[^\n]", " ", piece))
            i = j
        elif c == "'" and 0 < i < n - 1 and text[i - 1] in HEX and text[i + 1] in HEX:
            out.append(c)
            i += 1
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            j = min(j, n)
            closed = j < n and text[j] == c
            j += closed
            piece = text[i:j]
            tail = c if closed else ""
            out.append(piece if keep_strings else c + re.sub(r"[^\n]", " ", piece[1:len(piece) - len(tail)]) + tail)
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def line_of(text, at):
    return text.count("\n", 0, at) + 1


def call_args(text, at):
    """The text between the "(" at at and its match"""
    depth, i, quote = 0, at, ""
    while i < len(text):
        if quote:
            if text[i] == "\\":
                i += 1
            elif text[i] == quote:
                quote = ""
        elif text[i] == '"':
            quote = '"'
        elif text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return text[at + 1:i]
        i += 1
    return text[at + 1:]


class Tree:
    def __init__(self, root):
        self.root = root
        self.public = self._public()

    def path(self, rel):
        return os.path.join(self.root, *rel.split("/"))

    def read(self, rel):
        with open(self.path(rel), encoding="utf-8", errors="replace") as f:
            return f.read()

    def _public(self):
        try:
            cmake = self.read("core/CMakeLists.txt")
        except OSError:
            return set()
        m = re.search(r"set\(ECUIO_PUBLIC_HEADERS(.*?)\)", cmake, re.S)
        return set(re.findall(r"include/ecuio/(\w+\.h)\b", m.group(1))) if m else set()

    def sources(self):
        for top in SOURCE_DIRS:
            for base, dirs, names in os.walk(self.path(top)):
                dirs[:] = sorted(d for d in dirs if not d.startswith(".") and d != "android-build")
                for name in sorted(names):
                    if name.endswith(EXTENSIONS):
                        yield os.path.relpath(os.path.join(base, name), self.root).replace(os.sep, "/")


    def qml_files(self):
        for base, dirs, names in os.walk(self.path("app/qml")):
            dirs[:] = sorted(d for d in dirs if not d.startswith("."))
            for name in sorted(names):
                if name.endswith(".qml"):
                    yield os.path.relpath(os.path.join(base, name), self.root).replace(os.sep, "/")

    def shell_scripts(self):
        for top in SHELL_DIRS:
            for base, dirs, names in os.walk(self.path(top)):
                dirs[:] = sorted(d for d in dirs if not d.startswith(".") and d != "android-build")
                for name in sorted(names):
                    if name.endswith(".sh"):
                        yield os.path.relpath(os.path.join(base, name), self.root).replace(os.sep, "/")


QML_TESTCASE = re.compile(
    r"(?<![\w.])(findChild|findChildren|tryCompare|tryVerify|mouseClick|mouseDoubleClick|mouseDrag|mouseMove"
    r"|mousePress|mouseRelease|mouseWheel|keyClick|keyPress|keyRelease|touchEvent|grabImage|waitForRendering"
    r"|expectFail|expectFailContinue|ignoreWarning|fuzzyCompare|verify|compare|wait|sleep|skip)\s*\(")
QML_STRING = re.compile(r'"(?:[^"\\]|\\.)*"|' + r"'(?:[^'\\]|\\.)*'")


def check_qml(tree, rel, found):
    for n, line in enumerate(tree.read(rel).splitlines(), 1):
        m = QML_TESTCASE.search(QML_STRING.sub('""', line).split("//")[0])
        if m:
            found.append((rel, n, "qml-testcase", m.group(1)))


def check_shell(tree, rel, found):
    for n, line in enumerate(tree.read(rel).splitlines(), 1):
        if not line.lstrip().startswith("#") and EVAL_STATUS.search(line):
            found.append((rel, n, "eval-status", line.strip()))


def resolve(tree, rel, target, quoted=True):
    """target's path from the root when rel's folder (quoted only) or its include root (core/src, cli) holds it,
    else None"""
    bases = [os.path.dirname(rel)] * quoted + [r for r in INCLUDE_ROOTS if rel.startswith(r + "/")]
    for base in bases:
        full = os.path.normpath(os.path.join(tree.path(base), target))
        if os.path.isfile(full):
            return os.path.relpath(full, tree.root).replace(os.sep, "/")
    return None


def misplaced(rel):
    """The folder rel's name belongs in when it lies elsewhere, else None"""
    folder, name = rel.rsplit("/", 1)
    for home, prefixes in FOLDERS.items():
        if rel.startswith(home.rsplit("/", 1)[0] + "/") and name.startswith(prefixes) and folder != home:
            return home
    return None


def includes(code):
    for m in re.finditer(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"\n]+)[>"]', code, re.M):
        yield m.start(), m.group(1) == '"', m.group(2).strip()


def judge_include(tree, rel, quoted, target):
    """The rule an include breaks, or None"""
    top = rel.split("/", 1)[0]
    if not quoted and top in ("cli", "surrogate") and (
            QT_INCLUDE.match(target) or target.split("/")[0] in SOURCE_DIRS):
        return top + "-include"
    ecuio = target[len("ecuio/"):] if target.startswith("ecuio/") else None
    local = resolve(tree, rel, target) if quoted else None
    if top == "core":
        if QT_INCLUDE.match(target) or (local or target).split("/")[0] == "app" \
                or "/app/" in "/" + target:
            return "core-include"
        found = local if quoted else resolve(tree, rel, target, quoted=False)
        if rel.startswith(TRANSPORTS) and found and found.startswith(DECODERS):
            return "transport-decode"
    elif top == "app":
        if ecuio is not None and local is None:
            return None if ecuio in tree.public or ecuio in GENERATED_PUBLIC else "app-include"
        if re.match(r"(?:\.\./)*(?:core|surrogate)/", local or target):
            return "app-include"
    elif top == "cli":
        if ecuio is not None and local is None:
            return None if ecuio in tree.public or ecuio in GENERATED_PUBLIC else "cli-include"
        if quoted and (local is None or not local.startswith("cli/")):
            return "cli-include"
    elif top == "surrogate":
        if ecuio is not None and local is None:
            return None if ecuio in SURROGATE_ECUIO else "surrogate-include"
        if quoted and (local is None or not (local.startswith("surrogate/") or local in SURROGATE_CORE)):
            return "surrogate-include"
    return None


def split_args(args):
    out, depth, quote, cur, i = [], 0, "", [], 0
    while i < len(args):
        c = args[i]
        if quote:
            cur.append(c)
            if c == "\\" and i + 1 < len(args):
                i += 1
                cur.append(args[i])
            elif c == quote:
                quote = ""
        elif c in "\"'":
            quote = c
            cur.append(c)
        elif c == "," and depth == 0:
            out.append("".join(cur))
            cur = []
        else:
            depth += (c in "([{") - (c in ")]}")
            cur.append(c)
        i += 1
    out.append("".join(cur))
    return out


def mode_argument(name, args):
    """An fopen-style call's mode argument; empty for open-style calls, judged by their flags"""
    if not re.search(r"fs?open|freopen", name):
        return ""
    parts = split_args(args)
    at = 2 if name.endswith("_s") else 1
    return parts[at] if at < len(parts) else ""


def check_file(tree, rel, found):
    text = tree.read(rel)
    code = blank(text, keep_strings=True)
    bare = blank(text, keep_strings=False)
    top = rel.split("/", 1)[0]
    home = misplaced(rel)
    if home:
        found.append((rel, 1, "folder", f"belongs in {home}/"))

    for at, quoted, target in includes(code):
        rule = judge_include(tree, rel, quoted, target)
        if rule:
            found.append((rel, line_of(code, at), rule, f"#include {target}"))

    names = r"(?:QT|MOCK|OBD2)" if top in QT_FREE_DIRS else r"(?:MOCK|OBD2)"
    for m in re.finditer(r"\b" + names + r"_[A-Z0-9_]*[A-Z0-9]\b", bare):
        found.append((rel, line_of(bare, m.start()), "bare-name", m.group(0)))
    if top not in QT_FREE_DIRS:
        for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+(QT_\w+)", bare, re.M):
            found.append((rel, line_of(bare, m.start()), "bare-name", m.group(1)))

    if top in PRODUCT_DIRS:
        for m in re.finditer(r"\b(" + "|".join(PATH_A_APIS) + r")A\s*\(", bare):
            found.append((rel, line_of(bare, m.start()), "a-api", m.group(1) + "A"))

    if top in APPEND_DIRS:
        check_append(bare, rel, found)
    if top != "core":
        return
    if rel.startswith(TRANSPORTS):
        for m in FLOW_ASSIGN.finditer(bare):
            if "isotp_flow_control_id(" not in m.group(1):
                found.append((rel, line_of(bare, m.start()), "flow-id", m.group(0).strip()))
    if rel not in LOCALE_FREE:
        for m in re.finditer(r"(?<![\w.>])(?:std::)?(strtod|strtof|strtold|atof|stod|stof|stold|sscanf|swscanf)\s*\(",
                             bare):
            found.append((rel, line_of(bare, m.start()), "locale", m.group(1)))
    if rel not in WRITERS:
        for m in re.finditer(r"\b(?:std::)?w?(?:ofstream|fstream)\b", bare):
            found.append((rel, line_of(bare, m.start()), "whole-file", m.group(0)))
        opener = (r"(?:(?<![\w.>])(?:::)?(?:fopen|_wfopen|_wfsopen|_fsopen|fopen_s|_wfopen_s|freopen|_wfreopen"
                  r"|open|_open|_wopen|_sopen_s|_wsopen_s|CreateFileW|CreateFile2)\s*)\(")
        for m in re.finditer(opener, bare):
            args = call_args(code, m.end() - 1)
            call = re.sub(r"\W", "", bare[m.start():m.end() - 1])
            mode = mode_argument(call, args)
            modes = re.findall(r'L?"([^"]*)"', mode)
            if any(re.search(r"[wa+]", s) for s in modes) or (mode.strip() and '"' not in mode) or re.search(
                    r"\b_?O_(?:WRONLY|RDWR|CREAT|APPEND|TRUNC)\b|\bGENERIC_(?:WRITE|ALL)\b"
                    r"|\bFILE_(?:WRITE|APPEND)_DATA\b", args):
                found.append((rel, line_of(bare, m.start()), "whole-file", bare[m.start():m.end() - 1].strip()))


APPEND_DIRS = ("core", "cli")
SNPRINTF = re.compile(r"_?v?snprintf(?:_s)?$")
CAST_CALLS = {"static_cast", "reinterpret_cast", "const_cast", "dynamic_cast"}
TYPE_WORDS = {"int", "long", "short", "char", "unsigned", "signed", "size_t", "ssize_t", "ptrdiff_t",
              "double", "float", "bool", "auto", "const"}
LEADING = {"else", "do", "return", "throw", "co_return", "case"}
HEADED = {"if", "while", "for", "switch"}
BINARY = {",": 1, "||": 4, "&&": 5, "|": 6, "^": 7, "&": 8, "==": 9, "!=": 9, "<": 10, ">": 10, "<=": 10,
          ">=": 10, "<<": 11, ">>": 11, "+": 12, "-": 12, "*": 13, "/": 13, "%": 13}
ASSIGN = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="}
TOKEN = re.compile(r"""\s+|[A-Za-z_]\w*|\d[\w.']*|"[^"\n]*"|'[^'\n]*'|::|->|\+\+|--|<<=|>>=|[<>=!+\-*/%&|^]=|<<|>>|&&|\|\||.""")


class Unparsed(Exception):
    pass


def tokens(bare):
    """(text, line) pairs of the code, preprocessor lines dropped"""
    out, line = [], 1
    code = re.sub(r"^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", lambda m: re.sub(r"[^\n]", " ", m.group(0)), bare, flags=re.M)
    for m in TOKEN.finditer(code):
        if m.group(0).isspace():
            line += m.group(0).count("\n")
        else:
            out.append((m.group(0), line))
    return out


class Expr:
    """One statement parsed into tuples (kind, line, ...): id, call, cast, un, bin, tern, assign, idx"""

    def __init__(self, toks):
        self.t, self.i = toks, 0

    def peek(self, k=0):
        return self.t[self.i + k][0] if self.i + k < len(self.t) else ""

    def take(self):
        if self.i >= len(self.t):
            raise Unparsed()
        self.i += 1
        return self.t[self.i - 1]

    def expect(self, tok):
        if self.take()[0] != tok:
            raise Unparsed()

    def parse(self):
        node = self.binary(1)
        if self.i != len(self.t):
            raise Unparsed()
        return node

    def binary(self, floor):
        left = self.unary()
        while True:
            op = self.peek()
            if op in ASSIGN and floor <= 2:
                line = self.take()[1]
                left = ("assign", line, op, left, self.binary(2))
            elif op == "?" and floor <= 3:
                line = self.take()[1]
                yes = self.binary(1)
                self.expect(":")
                left = ("tern", line, left, yes, self.binary(3))
            elif BINARY.get(op, 0) >= floor and op in BINARY:
                line = self.take()[1]
                left = ("bin", line, op, left, self.binary(BINARY[op] + 1))
            else:
                return left

    def is_cast(self):
        j, words = self.i + 1, []
        while j < len(self.t) and re.fullmatch(r"[A-Za-z_]\w*|::|\*|&", self.t[j][0]):
            words.append(self.t[j][0])
            j += 1
        named = [w for w in words if w[0].isalpha() or w[0] == "_"]
        if not named or j + 1 >= len(self.t) or self.t[j][0] != ")":
            return False
        typed = named[-1].endswith("_t") if "::" in words else (
            len(named) > 1 or named[0] in TYPE_WORDS or named[0].endswith("_t"))
        return typed and bool(re.match(r"[\w(\"'~!:]", self.t[j + 1][0]))

    def unary(self):
        tok = self.peek()
        if tok in ("-", "+", "!", "~", "*", "&", "++", "--"):
            line = self.take()[1]
            return ("un", line, self.unary())
        if tok == "(" and self.is_cast():
            while self.take()[0] != ")":
                pass
            return ("cast", self.t[self.i - 1][1], self.unary())
        return self.postfix(self.primary())

    def primary(self):
        tok, line = self.take()
        if tok == "(":
            inner = self.binary(1)
            self.expect(")")
            return inner
        if tok == "::":
            return self.primary()
        if not re.match(r"[\w\"']", tok):
            raise Unparsed()
        name = tok
        while self.peek() == "::" and re.match(r"[A-Za-z_]", self.peek(1)[:1] or " "):
            self.take()
            name = self.take()[0]
        if name in CAST_CALLS and self.peek() == "<":
            depth = 0
            while True:
                piece = self.take()[0]
                depth += (piece == "<") - (piece == ">") - 2 * (piece == ">>")
                if depth <= 0:
                    break
            self.expect("(")
            inner = self.binary(1)
            self.expect(")")
            return ("cast", line, inner)
        while re.match(r"[A-Za-z_]", name) and re.match(r"[A-Za-z_]", self.peek()[:1] or " "):
            name = self.take()[0]
        return ("id", line, name)

    def postfix(self, node):
        while True:
            tok = self.peek()
            if tok == "(":
                line = self.take()[1]
                args = []
                while self.peek() != ")":
                    args.append(self.binary(2))
                    if self.peek() == ",":
                        self.take()
                self.take()
                node = ("call", line, node[2] if node[0] == "id" else "", args)
            elif tok == "[":
                line = self.take()[1]
                inner = self.binary(1)
                self.expect("]")
                node = ("idx", line, node, inner)
            elif tok in (".", "->"):
                self.take()
                member = self.take()
                node = ("id", member[1], member[0])
            elif tok in ("++", "--"):
                self.take()
            else:
                return node


def strip_casts(node):
    while node[0] == "cast":
        node = node[2]
    return node


def sized_call(node):
    """True for an snprintf-family call that writes, not the nullptr, 0 size query"""
    node = strip_casts(node)
    if node[0] != "call" or not SNPRINTF.match(node[2]):
        return False
    first = [x[2] if x[0] == "id" else "" for x in node[3][:2]]
    return not (len(first) == 2 and first[0] in ("nullptr", "NULL", "0") and first[1] == "0")


def names_in(node):
    """Names an expression reads without passing through a call, so a clamp like min(n, room) is clean"""
    if node[0] == "id":
        return {node[2]}
    if node[0] == "call":
        return set()
    return {x for part in node[2:] if isinstance(part, tuple) for x in names_in(part)}


def held_sum(node, held):
    """True when node is an `=` whose right side adds a held snprintf return to another operand"""
    lhs, rhs = node[3], strip_casts(node[4])
    if rhs[0] != "bin" or rhs[2] != "+":
        return False
    ops = [strip_casts(rhs[3]), strip_casts(rhs[4])]
    return any(o[0] == "id" and o[2] in held and o[2] != lhs[2] for o in ops)


def sums(node, held, hits):
    if isinstance(node, list):
        for item in node:
            sums(item, held, hits)
        return
    kind = node[0]
    if kind == "bin" and node[2] == "+" and (sized_call(node[3]) or sized_call(node[4])):
        hits.add(node[1])
    elif kind == "assign" and node[2] == "+=" and (sized_call(node[4]) or names_in(node[4]) & held):
        hits.add(node[1])
    elif kind == "assign" and node[2] == "=":
        if held_sum(node, held):
            hits.add(node[1])
        if node[3][0] == "id" and sized_call(node[4]):
            held.add(node[3][2])
    for part in node[2:]:
        if isinstance(part, (tuple, list)):
            sums(part, held, hits)


def statements(toks):
    """(tokens, depth) per statement, control headers split out; empty tokens mark a brace"""
    cur, depth, i = [], 0, 0
    while i < len(toks):
        tok = toks[i][0]
        if tok in ";{}":
            if cur:
                yield cur, depth
            cur = []
            if tok != ";":
                depth += 1 if tok == "{" else -1
                yield [], depth
        elif tok in HEADED and all(t[0] in LEADING for t in cur) and i + 1 < len(toks) and toks[i + 1][0] == "(":
            j, level = i + 1, 0
            while j < len(toks):
                level += (toks[j][0] == "(") - (toks[j][0] == ")")
                if level == 0:
                    break
                j += 1
            part = []
            for piece in toks[i + 2:j] + [(";", 0)]:
                if piece[0] == ";":
                    if part:
                        yield part, depth
                    part = []
                else:
                    part.append(piece)
            cur, i = [], j
        else:
            cur.append(toks[i])
        i += 1
    if cur:
        yield cur, depth


def check_append(bare, rel, found):
    lines, scopes = set(), [set()]
    for toks, depth in statements(tokens(bare)):
        del scopes[depth + 1:]
        while len(scopes) < depth + 1:
            scopes.append(set(scopes[-1]))
        while toks and toks[0][0] in LEADING:
            toks = toks[1:]
        if not toks:
            continue
        try:
            tree = Expr(toks).parse()
        except Unparsed:
            continue
        sums(tree, scopes[-1], lines)
    for line in sorted(lines):
        found.append((rel, line, "append-text", "an snprintf return added to an offset"))


def check_lists(tree, found):
    folder = tree.path("core/include/ecuio")
    present = {n for n in os.listdir(folder) if n.endswith(".h")} if os.path.isdir(folder) else set()
    for name in sorted(present - tree.public - INTERNAL_HEADERS):
        found.append((f"core/include/ecuio/{name}", 1, "header-list", "neither public nor internal"))
    for name in sorted(tree.public & INTERNAL_HEADERS):
        found.append(("core/CMakeLists.txt", 1, "header-list", f"{name} is public and internal"))
    for name in sorted((tree.public | INTERNAL_HEADERS) - present):
        found.append(("core/CMakeLists.txt", 1, "header-list", f"{name} is listed but missing"))
    try:
        root = tree.read("CMakeLists.txt")
    except OSError:
        return
    m = re.search(r"set\(_app_shared_headers(.*?)\)", root, re.S)
    hashed = set(re.findall(r"include/ecuio/(\w+\.h)\b", m.group(1))) if m else set()
    if hashed != SURROGATE_WIRE:
        found.append(("CMakeLists.txt", line_of(root, m.start()) if m else 1, "fingerprint",
                      f"hashes {sorted(hashed)}, the pipe's headers are {sorted(SURROGATE_WIRE)}"))


def check(root=ROOT):
    tree = Tree(root)
    found = []
    check_lists(tree, found)
    for rel in tree.sources():
        check_file(tree, rel, found)
    for rel in tree.shell_scripts():
        check_shell(tree, rel, found)
    for rel in tree.qml_files():
        check_qml(tree, rel, found)
    return found


def report(found):
    for rel, line, rule, what in found:
        print(f"{rel}:{line}: {rule}: {what}")
    for rule in sorted({f[2] for f in found}):
        print(f"fix ({rule}): {FIX[rule]}")


SELFTEST_FILES = {
    "CMakeLists.txt": "set(_app_shared_headers\n  core/include/ecuio/j2534_ptypes.h\n"
                      "  core/include/ecuio/surrogate_protocol.h\n)\n",
    "core/CMakeLists.txt": "set(ECUIO_PUBLIC_HEADERS\n    include/ecuio/core.h\n    include/ecuio/j2534.h\n)\n",
    "core/include/ecuio/core.h": "#define ECUIO_X 1\n",
    "core/include/ecuio/internal.h": "",
    "core/include/ecuio/j2534.h": "",
    "core/include/ecuio/j2534_ptypes.h": "",
    "core/include/ecuio/j2534_surrogate.h": "",
    "core/include/ecuio/surrogate_protocol.h": "",
    "core/src/access_cut.h": "",
    "core/src/sha256.h": "",
    "core/src/recording/recording_rows.h": "double d = std::strtod(t, nullptr);\n",
    "core/src/folder_files.h": 'int fd = open(p, O_WRONLY | O_CREAT);\n',
    "core/src/session.h": "",
    "core/src/signal/frame_decoder.h": "",
    "core/src/signal/signal_expr.h": "",
    "core/src/transports/elm327_clean.h": "",
    "cli/own.h": "",
}

SELFTEST_CLEAN = {
    "core/src/clean.cpp": (
        '#include "ecuio/core.h"\n#include "sha256.h"\n'
        '// QT_X MOCK_Y fopen(p, "w") strtod( CreateFileA(\n'
        'const char* s = "MOCK_Y fopen(p, \\"w\\")";\n'
        'auto r = R"x(OBD2_Z strtod()x";\n'
        'constexpr int kMockDiagId = 1; int ECUIO_MOCK_SIG_RPM_ID_2 = 0;\n'
        'FILE* f = std::fopen(p, "rb"); FILE* g = fopen_s_wrapper(p);\n'
        'FILE* d = fopen("data.csv", "r"); FILE* e = fopen_s(&h, "data.csv", "rb");\n'
        'int fd = open(p, O_RDONLY);\nowners().open(a, "w"); j.open(k, \'w\');\n'
        'long n = std::strtoul(t, nullptr, 10); double x = parse_number(t);\n'
        'HANDLE e = CreateEventA(nullptr, TRUE, FALSE, nullptr);\n'
        'DWORD v = GetEnvironmentVariableA("X", b, 4);\n'
        'HANDLE h = CreateFileW(w, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);\n'),
    "app/qml/Clean.qml": 'Item { // findChild( here\n  property string s: "tryCompare(x)"\n'
                         '  function f(o) { return o.findChild("a") + o.verify(1) + children.compare(2) }\n}\n',
    "cli/clean.cpp": '#include "own.h"\n#include "ecuio/core.h"\n#include <ecuio/version.h>\n'
                     '#include <windows.h>\n#include <vector>\n',
    "surrogate/main.cpp": '#include "ecuio/j2534.h"\n#include "ecuio/j2534_ptypes.h"\n'
                          '#include "ecuio/surrogate_protocol.h"\n#include "ecuio/sur_fingerprint.h"\n'
                          '#include "../core/src/access_cut.h"\n#include <windows.h>\n',
    "app/clean.cpp": '#include <QString>\n#include "ecuio/core.h"\n#include <ecuio/version.h>\n#include "own.h"\n'
                     'QT_BEGIN_NAMESPACE\nint x = QT_VERSION_CHECK(6, 12, 0);\n',
    "core/src/transports/elm327_clean.cpp": '#include "session.h"\n#include "isotp.h"\n#include "elm327_clean.h"\n',
    "core/src/signal/frame_decoder.cpp": '#include "frame_decoder.h"\n#include "def_index.h"\n',
    "core/src/request/request_clean.cpp": ('#include "sha256.h"\n#include "signal/signal_expr.h"\n'
                                           '#include "transports/elm327_clean.h"\n'),
    "cli/view/clean.cpp": '#include "own.h"\n#include "../own.h"\n',
    "cli/append_clean.cpp": (
        'void h(char* out, size_t cap) {\n    size_t at = 0;\n    ecuio_append_text(out, cap, at, "%d", 1);\n'
        '    const int w = std::snprintf(out, cap, "x");\n    if (w < 0) return;\n    at += put(out, cap);\n'
        '    const size_t len = 1 + snprintf(nullptr, 0, "x");\n    const int need = 1 + std::snprintf(nullptr, 0, "x");\n'
        '    for (int i = 0; i < w; ++i) at = at + 1;\n    if (at + 1 > cap) return;\n'
        '    at += (std::min)(static_cast<size_t>(w), cap);\n}\n'),
    "core/src/transports/dvi_clean.cpp": (
        'void f() {\n    df.flow = isotp_flow_control_id(t->rx_ids[c], t->tx_ids[c]);\n'
        '    ok = a.flow == b;\n    // df.flow = t->tx_ids[c];\n    w.flow = isotp_flow_control_id(\n        r, t);\n}\n'),
    "scripts/clean.sh": ('# eval "$(scripts/msvc_env.sh x64)" || exit 1\n'
                         'env=$(scripts/msvc_env.sh "$arch") && eval "$env" || exit 1\n'
                         'eval "$(scripts/msvc_env.sh x64)"\n'),
    "cli/notes.txt": 'n += snprintf(out + n, cap - n, "x");\n',
    "app/elsewhere.cpp": 'n += snprintf(out + n, cap - n, "x");\n',
    "tests/clean.cpp": '#include "../core/src/sha256.h"\nqputenv("QT_FORCE_STDERR_LOGGING", "1");\n',
}

SELFTEST_BROKEN = {
    "cli/a.cpp": ('#include "ecuio/internal.h"\n#include "../core/src/sha256.h"\n'
                  '#include <ecuio/j2534_ptypes.h>\n#include "nowhere.h"\n#include <QString>\n'
                  '#include <core/src/sha256.h>\n#include <QtCore>\n',
                  ["cli-include"] * 7),
    "core/src/a.cpp": ('#include <QString>\n#include <QtCore/QObject>\n#include <QtGui>\n#include "../../app/x.h"\n'
                       'constexpr int MOCK_DIAG_ID = 1;\n#define QT_THING 2\nint y = OBD2_Z;\n'
                       'FILE* f = std::fopen(p, "wb");\nFILE* g = _wfsopen(w, L"a+", 0);\nFILE* q = fopen_s(&h, "data.csv", "w");\n'
                       'FILE* v = fopen(p, mode);\nFILE* m = fopen(p, MODE_WRITE);\nFILE* r = fopen(")", "w");\n'
                       'int fd = open(p,\n    O_WRONLY | O_CREAT, 0600);\n'
                       'HANDLE h = CreateFileW(w,\n  GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);\n'
                       'std::ofstream out(p);\ndouble d = std::strtod(t, nullptr);\ndouble e = atof(t);\n'
                       'int k = sscanf(t, "%lf", &d);\nHMODULE m = LoadLibraryA(p);\n'
                       'HANDLE c = ::CreateFileA(p, 0, 0, 0, 0, 0, 0);\n',
                       ["core-include"] * 4 + ["bare-name"] * 3 + ["whole-file"] * 9 + ["locale"] * 3
                       + ["a-api"] * 2),
    "surrogate/b.cpp": ('#include "ecuio/core.h"\n#include "../core/src/sha256.h"\n#include "own.h"\n#include <QtWidgets>\n',
                        ["surrogate-include"] * 4),
    "app/b.cpp": ('#define QT_MINE 1\nint MOCK_A = 0;\nint z = GetFileAttributesA(p);\n',
                  ["bare-name", "bare-name", "a-api"]),
    "app/c.cpp": ('#include "ecuio/internal.h"\n#include "../core/src/sha256.h"\n#include <core/src/sha256.h>\n'
                  '#include "../surrogate/x.h"\n#include <ecuio/j2534_ptypes.h>\n', ["app-include"] * 5),
    "core/src/transports/replay_transport.cpp": ('#include "signal/frame_decoder.h"\n#include "session.h"\n'
                                                 '#include "../signal/signal_expr.h"\n'
                                                 '#include <signal/signal_expr.h>\n', ["transport-decode"] * 3),
    "core/src/elm327_stray.cpp": ("", ["folder"]),
    "core/src/sim/request_operation_stray.h": ("", ["folder"]),
    "cli/write_stray.h": ("", ["folder"]),
    "cli/view/b.cpp": ('#include "../../core/src/sha256.h"\n#include "../core/src/sha256.h"\n', ["cli-include"] * 2),
    "core/src/chain.h": ('void f(char* out, size_t cap) {\n    int n = std::snprintf(out, cap, "a");\n'
                         '    n += std::snprintf(out + n, cap - n, "b");\n}\n', ["append-text"]),
    "core/src/split.cpp": ('void g(char* t, size_t cap, int at) {\n    at +=\n        snprintf(t + at, cap - at, "%d", 1);\n'
                           '    at += vsnprintf(t + at, cap - at, "x", ap);\n'
                           '    at += static_cast<int>(::snprintf(t + at, cap - at, "y"));\n'
                           '    at = static_cast<int>(at + std::snprintf(t + at, cap - at, "z"));\n'
                           '    at += (int)snprintf(t + at, cap - at, "a");\n'
                           '    at += ::std::snprintf(t + at, cap - at, "b");\n'
                           '    at += _snprintf(t + at, cap - at, "c");\n'
                           '    if (at) at += snprintf_s(t + at, cap - at, "d");\n}\n', ["append-text"] * 8),
    "core/src/held.cpp": ('void k(char* t, size_t cap, size_t at) {\n    const int w = snprintf(t, cap, "x");\n'
                          '    at += static_cast<size_t>(w);\n    at = at + w;\n    at = w + at;\n'
                          '    at += (w > 0) ? w : 0;\n    a[i] + snprintf(t, cap, "y");\n}\n', ["append-text"] * 5),
    "core/src/transports/dvi_flow.cpp": (
        'void f() {\n    df.flow = t->tx_ids[c];\n    g.flow=0x7DF;\n    h[2].flow = tx;\n}\n', ["flow-id"] * 3),
    "core/src/flow_outside.cpp": ("void f() { df.flow = 1; }\n", []),
    "scripts/bad.sh": ('eval "$(scripts/msvc_env.sh "$arch")" || { exit 1; }\n'
                       '  eval "$(a $(b))" && echo ok\n', ["eval-status"] * 2),
    "core/include/ecuio/stray.h": ("", ["header-list"]),
    "app/qml/Bad.qml": ("Item { Component.onCompleted: { var c = findChild(this, \"x\"); tryCompare(c, \"a\", 1) } }\n",
                        ["qml-testcase"]),
    "app/sep.cpp": ("int a = 0xFF'FF; int MOCK_A = 0;\n#define QT_MINE 1\n", ["bare-name"] * 2),
}


def blank_checks():
    fails = []
    for text in ("int a = 0xFF'FF;\nint b;\n", "int a = 1'000;\nint b;\n", "char c = 'x'; char d = '\\'';\nint b;\n",
                 "const char* s = \"open\n;\nint b;\n", "char c = 'x\nint b;\n"):
        for keep in (True, False):
            out = blank(text, keep)
            if len(out) != len(text) or [i for i, c in enumerate(out) if c == "\n"] != \
                    [i for i, c in enumerate(text) if c == "\n"]:
                fails.append(f"blank({text!r}, {keep}) moved a newline: {out!r}")
    return fails


def write_tree(root, files):
    for rel, text in files.items():
        full = os.path.join(root, *rel.split("/"))
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)


def fix_checks(planted):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        report(planted)
    fails = [f"{rule}: no planted case shows its fix" for rule in sorted(set(FIX) - {f[2] for f in planted})]
    return fails + [f"{rule}: the refusal does not name its fix" for rule in sorted(FIX)
                    if f"fix ({rule}): {FIX[rule]}" not in out.getvalue()]


def selftest():
    fails = blank_checks()
    with tempfile.TemporaryDirectory() as root:
        write_tree(root, {**SELFTEST_FILES, **SELFTEST_CLEAN})
        for f in check(root):
            fails.append(f"clean tree: {f}")
        write_tree(root, {rel: text for rel, (text, _) in SELFTEST_BROKEN.items()})
        got, planted = {}, check(root)
        for rel, _, rule, _ in planted:
            got.setdefault(rel, []).append(rule)
        for rel, (_, want) in SELFTEST_BROKEN.items():
            have = sorted(got.pop(rel, []))
            if have != sorted(want):
                fails.append(f"{rel}: got {have}, want {sorted(want)}")
        for rel, rules in got.items():
            fails.append(f"{rel}: unexpected {rules}")
        write_tree(root, {"CMakeLists.txt": "set(_app_shared_headers\n  core/include/ecuio/j2534_ptypes.h\n)\n",
                          "core/CMakeLists.txt": "set(ECUIO_PUBLIC_HEADERS\n include/ecuio/core.h\n include/ecuio/j2534.h\n"
                                                 " include/ecuio/internal.h\n include/ecuio/gone.h\n)\n"})
        planted += check(root)
        fails += fix_checks(planted)
        lists = sorted((rel, rule, what) for rel, _, rule, what in check(root)
                       if rule in ("fingerprint", "header-list") and rel != "core/include/ecuio/stray.h")
        want = [("CMakeLists.txt", "fingerprint",
                 "hashes ['j2534_ptypes.h'], the pipe's headers are ['j2534_ptypes.h', 'surrogate_protocol.h']"),
                ("core/CMakeLists.txt", "header-list", "gone.h is listed but missing"),
                ("core/CMakeLists.txt", "header-list", "internal.h is public and internal")]
        if lists != want:
            fails.append(f"lists: got {lists}, want {want}")
    for f in fails:
        print("FAIL", f)
    print("selftest:", "failed" if fails else "ok")
    return 1 if fails else 0


def main(argv):
    if len(argv) >= 2 and argv[1] == "selftest":
        return selftest()
    if len(argv) >= 2 and argv[1] == "check":
        found = check(argv[2] if len(argv) > 2 else ROOT)
        report(found)
        print(f"source rules: {len(found)} finding{'s' if len(found) != 1 else ''}")
        return 1 if found else 0
    print(USAGE, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
