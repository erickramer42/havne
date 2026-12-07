import os
import re
import sys

ENV = "ECUIO_MUTANT"
MACRO = "ECUIO_MUTANT"

HEADER = """#ifndef ECUIO_MUTANT_ON_H
#define ECUIO_MUTANT_ON_H
#include <stdlib.h>
static inline int ecuio_mutant_on_(int n) {
    static int id = -1;
    if (id < 0) {
#ifdef _MSC_VER
#pragma warning(suppress : 4996)
#endif
        const char *e = getenv("ECUIO_MUTANT");
        id = e ? atoi(e) : 0;
    }
    return id == n;
}
#define ECUIO_MUTANT(n) ecuio_mutant_on_(n)
#endif
"""

ASSIGN_OPS = ("<<=", ">>=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "=")
STATEMENT = re.compile(
    r"^(?:return\b.*"
    r"|[\w:.\->\[\]*&()]+\s*(?:<<=|>>=|[-+*/%&|^]?=)(?!=).*"
    r"|(?:\+\+|--)?[\w:.\->\[\]]+(?:\+\+|--)?"
    r"|[\w:.\->]+(?:<[^;]*>)?\(.*\))\s*;$")
NOT_WRAPPABLE = re.compile(r"^\s*(?:case\b|default\s*:|#|template\b|static_assert\b|using\b|typedef\b)"
                           r"|\bconstexpr\b|\bconsteval\b|\bR\"|\\\s*$")
DELETED = re.compile(r"^(\s*)\(void\)0; // ")
OPEN = {"(": ")", "[": "]", "{": "}"}
CLOSE = {v: k for k, v in OPEN.items()}


def code_mask(s):
    out = []
    quote = None
    i = 0
    while i < len(s):
        c = s[i]
        if quote:
            out.append(False)
            if c == "\\" and i + 1 < len(s):
                out.append(False)
                i += 2
                continue
            if c == quote:
                quote = None
        elif c in "\"'":
            quote = c
            out.append(False)
        elif s.startswith("//", i):
            out.extend([None] * (len(s) - i))
            break
        else:
            out.append(True)
        i += 1
    return out


def strip_comment(s):
    m = code_mask(s)
    end = m.index(None) if None in m else len(s)
    s = s[:end].rstrip()
    while s.endswith("*/"):
        start = s.rfind("/*")
        if start < 0 or not all(code_mask(s)[:start] or [True]):
            break
        s = s[:start].rstrip()
    return s


def operand(s, mask, p, end):
    lo, saved = 0, []
    for i in range(p):
        if not mask[i]:
            continue
        c, two = s[i], s[i:i + 2]
        if c in OPEN:
            saved.append(lo)
            lo = i + 1
        elif c in CLOSE:
            lo = saved.pop() if saved else None
        elif two in ("&&", "||"):
            lo = i + 2
        elif c in "?,;" or (c == ":" and two != "::" and s[i - 1:i + 1] != "::"):
            lo = i + 1
    if lo is None:
        return None
    for i in range(p, end):
        if mask[i] and (s[i:i + 2] in ("&&", "||") or s[i] in "?,;"):
            return None
    depth, hi = 0, len(s)
    for i in range(end, len(s)):
        if not mask[i]:
            continue
        c, two = s[i], s[i:i + 2]
        if c in OPEN:
            depth += 1
        elif c in CLOSE:
            if depth == 0:
                hi = i
                break
            depth -= 1
        elif depth == 0 and (two in ("&&", "||") or c in "?,;"
                             or (c == ":" and two != "::" and s[i - 1:i + 1] != "::")):
            hi = i
            break
    if hi == len(s) and s.rstrip().endswith('"'):
        return None
    if not s[:lo].strip() and s[lo:hi].lstrip().startswith('"'):
        return None
    head = s[lo:p].lstrip()
    if head.startswith("return "):
        lo = s.index("return ", lo) + len("return ")
    return lo, hi


def span(a, b):
    p = 0
    while p < min(len(a), len(b)) and a[p] == b[p]:
        p += 1
    q = 0
    while q < min(len(a), len(b)) - p and a[-1 - q] == b[-1 - q]:
        q += 1
    return p, len(a) - q, len(b) - q


def groups(s, mask):
    stack, out = [], []
    for i, c in enumerate(s):
        if not mask[i]:
            continue
        if c in OPEN:
            stack.append((c, i))
        elif c in CLOSE:
            if not stack:
                continue
            if stack[-1][0] != CLOSE[c]:
                return None
            out.append((stack.pop()[1], i))
    return out


def separators(s, mask, lo, hi):
    depth, out = 0, []
    for i in range(lo, hi):
        if not mask[i]:
            continue
        c = s[i]
        if c in OPEN:
            depth += 1
        elif c in CLOSE:
            depth -= 1
        elif depth == 0 and c in ",;":
            out.append(i)
    return out


def assignment_end(s, mask, lo, hi):
    depth = 0
    i = lo
    found = None
    while i < hi:
        if mask[i]:
            c = s[i]
            if c in OPEN:
                depth += 1
            elif c in CLOSE:
                depth -= 1
            elif depth == 0 and c == "=":
                prev = s[i - 1] if i > lo else ""
                nxt = s[i + 1] if i + 1 < len(s) else ""
                if nxt != "=" and prev not in "=!<>":
                    found = i + 1
                elif nxt != "=" and prev in "<>" and i - 2 >= lo and s[i - 2] == prev:
                    found = i + 1
        i += 1
    return found


def angles_balanced(t):
    opens = len(re.findall(r"(?<=\w)<(?![<=])", t))
    closes = len(re.findall(r"(?<=[\w>*&])>(?![>=])", t))
    return opens == closes


def wrap_segment(orig, mut, n, lo, hi, p, d):
    seg_o = orig[lo:hi]
    seg_m = mut[lo:hi + d]
    lead = len(seg_o) - len(seg_o.lstrip())
    trail = len(seg_o) - len(seg_o.rstrip())
    core_o = seg_o.strip()
    core_m = seg_m[lead:len(seg_m) - trail] if trail else seg_m[lead:]
    if not core_o or core_o == core_m or not angles_balanced(core_o) or not angles_balanced(core_m):
        return None
    return (orig[:lo + lead] + f"({MACRO}({n}) ? ({core_m.strip()}) : ({core_o}))"
            + orig[hi - trail:])


def wrap_statement(orig, mut, n):
    body = strip_comment(orig).strip()
    indent = orig[:len(orig) - len(orig.lstrip())]
    dm = DELETED.match(mut)
    mbody = "(void)0;" if dm else strip_comment(mut).strip()
    if not STATEMENT.match(body) or not mbody.endswith(";") or body == mbody:
        return None
    return f"{indent}if ({MACRO}({n})) {{ {mbody} }} else {{ {body} }}"


def wrap_line(orig, mut, n):
    if orig == mut or NOT_WRAPPABLE.search(orig) or NOT_WRAPPABLE.search(mut):
        return None
    whole = wrap_statement(orig, mut, n)
    if whole is not None:
        return whole
    if DELETED.match(mut):
        return None
    o, m = strip_comment(orig), strip_comment(mut)
    p, end_o, end_m = span(o, m)
    if end_o > len(o) or end_m > len(m) or p >= len(o):
        return None
    mask = code_mask(o)
    gs = groups(o, mask)
    if gs is None:
        return None
    d = end_m - end_o
    inside = [(a, b) for a, b in gs if a < p and b >= end_o]
    if inside:
        a, b = max(inside, key=lambda g: g[0])
        cuts = [a] + separators(o, mask, a + 1, b) + [b]
        for lo, hi in zip(cuts, cuts[1:]):
            if lo < p and end_o <= hi:
                lo += 1
                eq = assignment_end(o, mask, lo, hi)
                if eq is not None and eq <= p:
                    lo = eq
                return wrap_segment(o, m, n, lo, hi, p, d)
        return None
    body = o.rstrip()
    if body.endswith(";"):
        eq = assignment_end(o, mask, 0, len(body) - 1)
        if eq is not None and eq <= p and end_o <= len(body) - 1:
            return wrap_segment(o, m, n, eq, len(body) - 1, p, d)
    r = operand(o, mask, p, end_o)
    if r is None:
        return None
    lo, hi = r
    eq = assignment_end(o, mask, lo, hi)
    if eq is not None and eq <= p:
        lo = eq
    if hi < end_o or lo > p:
        return None
    return wrap_segment(o, m, n, lo, hi, p, d)


def constant_bodies(lines):
    out = set()
    for i, line in enumerate(lines):
        code = strip_comment(line)
        if not re.search(r"\bconste(?:xpr|val)\b", code) or "(" not in code or code.rstrip().endswith(";"):
            continue
        depth, opened = 0, False
        for j in range(i, min(len(lines), i + 400)):
            text = strip_comment(lines[j])
            mask = code_mask(text)
            for k, c in enumerate(text):
                if mask[k] and c == "{":
                    depth += 1
                    opened = True
                elif mask[k] and c == "}":
                    depth -= 1
            out.add(j + 1)
            if opened and depth <= 0:
                break
            if not opened and j > i + 3:
                break
    return out


def blame(errors, wrapped, reach=3):
    out = set()
    for e in errors:
        if e in wrapped:
            out.add(e)
            continue
        near = [w for w in wrapped if abs(w - e) <= reach]
        if near:
            out.add(min(near, key=lambda w: (abs(w - e), w)))
    return out


def apply(path, muts, first_id):
    data = open(path, "rb").read().decode("utf-8", "surrogateescape")
    nl = "\r\n" if "\r\n" in data else "\n"
    lines = data.split(nl)
    ids, fallback = {}, []
    n = first_id
    constant = constant_bodies(lines)
    for line_no, mut in muts:
        orig = lines[line_no - 1]
        new = None if line_no in constant else wrap_line(orig, mut, n)
        if new is None:
            fallback.append(line_no)
            continue
        lines[line_no - 1] = new
        ids[n] = line_no
        n += 1
    open(path, "wb").write(nl.join(lines).encode("utf-8", "surrogateescape"))
    return ids, fallback


def error_lines(output, path):
    base = os.path.normcase(os.path.normpath(path))
    out = set()
    pat = r"^\s*(?:\d+>)?(\S.*?)(?::(\d+):(?:\d+:)?|\((\d+)(?:,\d+)?\)\s*:) (?:fatal )?error"
    for m in re.finditer(pat, output, re.M):
        f = os.path.normcase(os.path.normpath(m.group(1)))
        if f == base or base.endswith(os.sep + f) or f.endswith(os.sep + base):
            out.add(int(m.group(2) or m.group(3)))
    return out


CASES = [
    ("    return a == b;", "    return a != b;",
     "    if (ECUIO_MUTANT(7)) { return a != b; } else { return a == b; }"),
    ("    x = y + 1;  // why", "    x = y + 2;  // why",
     "    if (ECUIO_MUTANT(7)) { x = y + 2; } else { x = y + 1; }"),
    ("    send(frame);", "    (void)0; // send(frame);",
     "    if (ECUIO_MUTANT(7)) { (void)0; } else { send(frame); }"),
    ("    if (a == b && c) {", "    if (a != b && c) {",
     "    if ((ECUIO_MUTANT(7) ? (a != b && c) : (a == b && c))) {"),
    ("    } else if (n < 3) {", "    } else if (n <= 3) {",
     "    } else if ((ECUIO_MUTANT(7) ? (n <= 3) : (n < 3))) {"),
    ("    f(a, b == c, d);", "    f(a, b != c, d);",
     "    if (ECUIO_MUTANT(7)) { f(a, b != c, d); } else { f(a, b == c, d); }"),
    ("    const int k = a + 1;", "    const int k = a - 1;",
     "    const int k = (ECUIO_MUTANT(7) ? (a - 1) : (a + 1));"),
    ("    auto v = g(x, \"ab,c\");", "    auto v = g(x, \"ab,Q\");",
     "    auto v = g(x, (ECUIO_MUTANT(7) ? (\"ab,Q\") : (\"ab,c\")));"),
    ("    for (int i = 0; i < n; ++i) {", "    for (int i = 0; i <= n; ++i) {",
     "    for (int i = 0; (ECUIO_MUTANT(7) ? (i <= n) : (i < n)); ++i) {"),
    ("    for (int i = 0; i < n; ++i) {", "    for (int i = 1; i < n; ++i) {",
     "    for (int i = (ECUIO_MUTANT(7) ? (1) : (0)); i < n; ++i) {"),
    ("    bool ok = x.size() > 2 &&", "    bool ok = x.size() >= 2 &&",
     "    bool ok = (ECUIO_MUTANT(7) ? (x.size() >= 2) : (x.size() > 2)) &&"),
    ("    if (p->n == 0) {", "    if (p->n != 0) {",
     "    if ((ECUIO_MUTANT(7) ? (p->n != 0) : (p->n == 0))) {"),
    ("    case 3:", "    case 4:", None),
    ("    static constexpr int kMax = 8;", "    static constexpr int kMax = 9;", None),
    ("    std::array<int, 3> a{};", "    std::array<int, 4> a{};", None),
    ("    int n = 3;", "    (void)0; // int n = 3;", None),
    ("        a == b) {", "        a != b) {",
     "        (ECUIO_MUTANT(7) ? (a != b) : (a == b))) {"),
    ("    return false;   /* why */", "    return true;   /* why */",
     "    if (ECUIO_MUTANT(7)) { return true; } else { return false; }"),
    ("        h.state == ECUIO_X ||", "        h.state != ECUIO_X ||",
     "        (ECUIO_MUTANT(7) ? (h.state != ECUIO_X) : (h.state == ECUIO_X)) ||"),
    ("        : kmh >= 255.0f ? 255", "        : kmh > 255.0f ? 255",
     "        : (ECUIO_MUTANT(7) ? (kmh > 255.0f) : (kmh >= 255.0f)) ? 255"),
    ("    return a == 3 &&", "    return a != 3 &&",
     "    return (ECUIO_MUTANT(7) ? (a != 3) : (a == 3)) &&"),
    ("    return a &&", "    return a ||", None),
    ("            (b >> 3))) != 0) &&", "            (b >> 3))) == 0) &&", None),
    ("        f((\"pairs \"", "        f((\"pairsQ\"", None),
    ("                \"of the signals\");", "                \"of the signalQ\");", None),
]


def selftest():
    bad = 0
    for orig, mut, want in CASES:
        got = wrap_line(orig, mut, 7)
        if got != want:
            bad += 1
            print(f"FAIL {orig!r} -> {mut!r}\n  want {want!r}\n  got  {got!r}")
    errs = error_lines("core/src/a.h:12:5: error: x\ncore/src/b.h:3:1: error: y\n"
                       "/t/core/src/a.h:40:2: fatal error: z\n"
                       "  3>core/src/a.h(51,9): error C2065: w\n", "/t/core/src/a.h")
    if errs != {12, 40, 51}:
        bad += 1
        print(f"FAIL error_lines {sorted(errs)}")
    body = constant_bodies(["int a;", "constexpr int f(int x)", "{", "    return x + 1;", "}",
                            "static constexpr int k = 3;", "int g() {", "    return 2;", "}"])
    if body != {2, 3, 4, 5}:
        bad += 1
        print(f"FAIL constant_bodies {sorted(body)}")
    blamed = blame({10, 21, 50}, {9, 11, 20, 30})
    if blamed != {9, 20}:
        bad += 1
        print(f"FAIL blame {sorted(blamed)}")
    print(f"{len(CASES) + 3 - bad}/{len(CASES) + 3} passed")
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import mut_lines
    return 1 if bad else mut_lines.selftest()


def main(argv):
    if argv[1:2] == ["selftest"]:
        return selftest()
    if argv[1:2] == ["header"] and len(argv) == 3:
        open(argv[2], "w", newline="\n").write(HEADER)
        return 0
    print("usage: mut_schema.py selftest | header <path>", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
