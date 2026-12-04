import argparse
import os
import re
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
DEFAULT = TOOLS.parent / "coordination.md"


def load_limits():
    src = (TOOLS / "coord_check.py").read_text(encoding="utf-8")
    src = re.sub(r"^sys\.exit\(main\(\)\)\s*$", "", src, flags=re.M)
    ns = {"__file__": str(TOOLS / "coord_check.py"), "__name__": "coord_check"}
    exec(compile(src, "coord_check.py", "exec"), ns)
    return ns["MAX_LINES"], ns["MAX_BYTES"], ns["MAX_LINE"]


def limit_problems(text, limits):
    max_lines, max_bytes, max_line = limits
    lines = text.split("\n")
    out = []
    if len(text.splitlines()) > max_lines:
        out.append(f"lines over {max_lines}")
    if len(text.encode()) > max_bytes:
        out.append(f"bytes over {max_bytes}")
    out += [f"line over {max_line} chars: {ln[:40]}" for ln in lines if len(ln) > max_line]
    return out


def read_doc(path):
    raw = Path(path).read_bytes().decode("utf-8")
    eol = "\r\n" if "\r\n" in raw else "\n"
    return raw.replace("\r\n", "\n"), eol


def write_doc(path, text, eol):
    tmp = str(path) + ".tmp"
    with open(tmp, "wb") as f:
        f.write(text.replace("\n", eol).encode("utf-8"))
    os.replace(tmp, path)


def section_bounds(lines, prefix):
    start = next((i for i, ln in enumerate(lines) if ln.startswith(prefix)), None)
    if start is None:
        return None
    end = next((i for i in range(start + 1, len(lines)) if lines[i].startswith("## ")), len(lines))
    return start, end


def cell_row(name, model, task):
    return f"| {name} | {model} | {task} |"


def set_session(text, name, task, model):
    """Set the Task (and optionally Model) cell of a Sessions row, adding the row if missing."""
    if "|" in task or "\n" in task or (model and "|" in model):
        raise ValueError("text must not contain '|' or newlines")
    lines = text.split("\n")
    bounds = section_bounds(lines, "## Sessions")
    if bounds is None:
        raise ValueError("no '## Sessions' section")
    start, end = bounds
    last_row = start
    for i in range(start + 1, end):
        if not lines[i].startswith("|"):
            continue
        last_row = i
        cells = [c.strip() for c in lines[i].strip().strip("|").split("|")]
        if len(cells) >= 3 and cells[0] == name:
            lines[i] = cell_row(name, model or cells[1], task)
            return "\n".join(lines)
    lines.insert(last_row + 1, cell_row(name, model or "-", task))
    return "\n".join(lines)


def replace_once(text, old, new):
    """Replace an exact substring that occurs exactly once."""
    n = text.count(old)
    if n != 1:
        raise ValueError(f"<old> found {n} times, need exactly 1")
    return text.replace(old, new)


def trim_once(text):
    lines = text.split("\n")
    bounds = section_bounds(lines, "## Now")
    if bounds is None:
        return None
    start, end = bounds
    cands = [i for i in range(start + 1, end)
             if "; " in lines[i] and "owner" not in lines[i].lower()]
    if not cands:
        return None
    i = max(cands, key=lambda k: len(lines[k]))
    old = lines[i]
    cut = old.rstrip()
    stop = "." if cut.endswith(".") else ""
    new = cut[:cut.rfind("; ")].rstrip() + stop
    lines[i] = new
    return "\n".join(lines), old[old.rfind("; "):]


def fit(text, limits):
    max_bytes = limits[1]
    trimmed = []
    while len(text.encode()) > max_bytes:
        step = trim_once(text)
        if step is None:
            return None, trimmed
        text, dropped = step
        trimmed.append(dropped.strip())
    return text, trimmed


def apply(path, edit):
    limits = load_limits()
    text, eol = read_doc(path)
    before = set(limit_problems(text, limits))
    try:
        new = edit(text)
    except ValueError as e:
        print(f"refused: {e}", file=sys.stderr)
        return 1
    new, trimmed = fit(new, limits)
    for t in trimmed:
        print(f"trimmed from ## Now: {t}")
    if new is None:
        print(f"refused: still over {limits[1]} bytes, file unchanged", file=sys.stderr)
        return 1
    added = [p for p in limit_problems(new, limits) if p not in before]
    if added:
        print("refused, file unchanged: " + "; ".join(added), file=sys.stderr)
        return 1
    if new == text:
        print("no change")
        return 0
    write_doc(path, new, eol)
    print(f"ok: {len(new.encode())} bytes, {len(new.splitlines())} lines")
    return 0


def parser():
    p = argparse.ArgumentParser(description="Edit the coordination board within its limits.")
    p.add_argument("--file", dest="file_main", help="board file (default Testing/coordination.md)")
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("session", help="set a Sessions row's Task")
    s.add_argument("name")
    s.add_argument("text")
    s.add_argument("--model")
    r = sub.add_parser("replace", help="exact one-time substring replace")
    r.add_argument("old")
    r.add_argument("new")
    for sp in (s, r):
        sp.add_argument("--file", dest="file_sub")
    return p


def main():
    a = parser().parse_args()
    path = a.file_sub or a.file_main or str(DEFAULT)
    if a.cmd == "session":
        return apply(path, lambda t: set_session(t, a.name, a.text, a.model))
    return apply(path, lambda t: replace_once(t, a.old, a.new))


if __name__ == "__main__":
    sys.exit(main())
