#!/usr/bin/env python3
"""The docs' havne-cli commands, run and checked against the built CLI.

  python3 -P scripts/doc_blocks.py run <havne-cli>   run every shell block of RUN_DOCS; check every havne-cli span
  python3 -P scripts/doc_blocks.py selftest

A shell block (sh, shell, console) in RUN_DOCS runs line by line, each line a havne-cli command, and must exit 0.
An `output` block right after it lists lines its output must hold, in order; `...` in a line matches anything. A
block that can't run says why on the line before it: <!-- doc-run: skip (<why>) -->. A block runs in an empty
folder, and a path of the repository (plugins/example-car) in it is read from where it is. In every user doc, each
havne-cli command in a span or a shell block names a real command and only options its usage lists.
"""
import os
import re
import shlex
import subprocess
import sys
import tempfile

RUN_DOCS = ("README.md", "docs/guides/user-guide.md", "docs/guides/plugins.md")
SHELL = ("sh", "shell", "console")
SKIP = re.compile(r"^<!-- doc-run: skip \((?P<why>[^)]*\S[^)]*)\) -->$")
FENCE = re.compile(r"^ {0,3}(`{3,})\s*([\w-]*)")
NOT_USER_DOCS = ("docs/adr/", "docs/releases/", "third_party/", "CHANGELOG.md")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def blocks(text):
    """(info, body lines, line number, the non-blank line before it) of each fenced block"""
    out, lines, i = [], text.splitlines(), 0
    while i < len(lines):
        mark = FENCE.match(lines[i])
        if not mark:
            i += 1
            continue
        start, before = i, next((x.strip() for x in reversed(lines[:i]) if x.strip()), "")
        i += 1
        body = []
        while i < len(lines) and not lines[i].strip().startswith(mark.group(1)):
            body.append(lines[i])
            i += 1
        out.append((mark.group(2), body, start + 1, before))
        i += 1
    return out


def runnable(text):
    """(line, commands, expected lines or None, skip reason or None) for each shell block"""
    found, all_blocks = [], blocks(text)
    for n, (info, body, line, before) in enumerate(all_blocks):
        if info not in SHELL:
            continue
        nxt = all_blocks[n + 1] if n + 1 < len(all_blocks) else None
        expected = nxt[1] if nxt and nxt[0] == "output" and nxt[2] - line - len(body) <= 3 else None
        skip = SKIP.match(before)
        commands = [c for c in (b.strip() for b in body) if c and not c.startswith("#")]
        found.append((line, commands, expected, skip.group("why") if skip else None))
    return found


def holds(output, expected):
    """The expected line that no later output line matches, or None"""
    rest = output.splitlines()
    for want in (e.strip() for e in expected):
        if not want or want == "...":
            continue
        pattern = re.compile(".*".join(re.escape(p) for p in want.split("...")))
        while rest and not pattern.fullmatch(rest[0].strip()):
            rest.pop(0)
        if not rest:
            return want
        rest.pop(0)
    return None


def from_repo(words, cwd):
    """A word naming a file or folder of the repository, and none of the block's own, as its absolute path"""
    return [os.path.join(ROOT, w) if "/" in w and not os.path.exists(os.path.join(cwd, w))
            and os.path.exists(os.path.join(ROOT, w)) else w for w in words]


def run_block(cli, line, commands, expected, cwd):
    fails, output = [], ""
    for command in commands:
        words = shlex.split(command, comments=True)
        if words[:1] != ["havne-cli"]:
            return [f"line {line}: `{command}` is no havne-cli command: mark the block doc-run: skip (<why>)"]
        words = from_repo(words, cwd)
        done = subprocess.run([cli] + words[1:], cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              timeout=120, stdin=subprocess.DEVNULL)
        output += done.stdout.decode("utf-8", "replace")
        if done.returncode:
            err = done.stderr.decode("utf-8", "replace").strip().splitlines()[-1:]
            fails.append(f"line {line}: `{command}` exited {done.returncode}: {' '.join(err)}")
    missing = holds(output, expected) if expected is not None and not fails else None
    if missing:
        fails.append(f"line {line}: the output holds no line `{missing}` after the ones before it")
    return fails


def cli_spans(text):
    spans = re.findall(r"`(havne-cli [^`\n]+)`", text)
    for info, body, _, _ in blocks(text):
        if info in SHELL:
            spans += [b.strip() for b in body if b.strip().startswith("havne-cli ")]
    return spans


def command_options(usage):
    """The options each command's usage lines list, a `<write options>` mention taking those lines' too"""
    chunks, name = {}, None
    for line in usage.splitlines():
        head = re.match(r"\s*(?:usage: )?havne-cli ([a-z][a-z-]*)", line)
        shared = re.match(r"\s*([a-z ]+ options):", line)
        if head or shared:
            name = head.group(1) if head else "<" + shared.group(1) + ">"
        if name:
            chunks[name] = chunks.get(name, "") + line + "\n"
    out = {}
    for name, text in chunks.items():
        named = set(re.findall(r"<[a-z ]+ options>", text))
        out[name] = set(re.findall(r"(--[a-z][a-z0-9-]*)", text + "".join(chunks.get(n, "") for n in named)))
    return out


def span_fails(span, usage):
    words = span.replace("\\", " ").split()
    if len(words) < 2 or words[1].startswith("-"):
        return []
    known = re.findall(r"havne-cli ([a-z][a-z-]*)", usage)
    if words[1] not in known and not words[1].startswith("<"):
        return [f"`{span}`: havne-cli has no command {words[1]}"]
    options = command_options(usage).get(words[1], set())
    return [f"`{span}`: havne-cli's usage lists no {w}" for w in words[2:]
            if re.fullmatch(r"--[a-z][a-z0-9-]*", w.split("=")[0]) and w.split("=")[0] not in options]


def user_docs():
    out = subprocess.run(["git", "ls-files", "-z", "--", "*.md"], stdout=subprocess.PIPE, check=True, stdin=subprocess.DEVNULL).stdout
    paths = out.decode("utf-8", "surrogateescape").split("\0")
    return sorted(p for p in paths if p and not p.startswith(NOT_USER_DOCS))


def run(cli):
    cli = os.path.abspath(cli)
    usage = subprocess.run([cli, "--help"], stdout=subprocess.PIPE, check=True, stdin=subprocess.DEVNULL).stdout.decode("utf-8", "replace")
    fails, ran = [], 0
    for doc in user_docs():
        with open(doc, encoding="utf-8") as handle:
            text = handle.read()
        fails += [f"{doc}: {f}" for s in cli_spans(text) for f in span_fails(s, usage)]
        if doc not in RUN_DOCS:
            continue
        for line, commands, expected, skip in runnable(text):
            if skip is None:
                with tempfile.TemporaryDirectory() as cwd:
                    fails += [f"{doc}: {f}" for f in run_block(cli, line, commands, expected, cwd)]
                ran += 1
    for line in fails:
        print("FAIL", line, file=sys.stderr)
    print(f"doc blocks: {ran} run, {len(fails)} problem(s)")
    return 1 if fails else 0


def selftest():
    fails = []

    def check(what, got, want):
        if got != want:
            fails.append(f"{what}: got {got!r}, want {want!r}")

    doc = ("a\n\n<!-- doc-run: skip (needs a car) -->\n```sh\nhavne-cli stream elm327://COM5\n```\n"
           "```sh\nhavne-cli dtc P0420  # a code\n# note\n```\n\n```output\n{...P0420...}\n```\n"
           "```sh\nhavne-cli x\n```\n<!-- doc-run: skip () -->\n```sh\nls\n```\n")
    got = runnable(doc)
    check("skip", got[0][3], "needs a car")
    check("commands", got[1][1], ["havne-cli dtc P0420  # a code"])
    check("output", got[1][2], ["{...P0420...}"])
    check("no output", got[2][2], None)
    check("empty why", got[3][3], None)
    check("repo path", from_repo(["havne-cli", "plugins", "plugins/README.md", "out/x", "-v"], ROOT),
          ["havne-cli", "plugins", "plugins/README.md", "out/x", "-v"])
    check("repo path from elsewhere", from_repo(["a", "plugins/README.md", "out/x"], os.path.join(ROOT, "docs"))[1:],
          [os.path.join(ROOT, "plugins/README.md"), "out/x"])
    check("holds", holds("a\n{\"code\":\"P0420\"}\n", ["{...P0420...}"]), None)
    check("order", holds("b\na\n", ["a", "b"]), "b")
    check("wildcard line", holds("x\n", ["...", "x"]), None)
    usage = "usage: havne-cli stream <uri> [--values] [--count N]\n       havne-cli dtc <code>\n"
    check("known", span_fails("havne-cli stream mock://demo --values --count 2", usage), [])
    check("bad option", len(span_fails("havne-cli stream mock://demo --nope", usage)), 1)
    check("bad command", len(span_fails("havne-cli streem x", usage)), 1)
    check("help", span_fails("havne-cli --help", usage), [])
    check("not another's", len(span_fails("havne-cli dtc P0420 --values", usage)), 1)
    shared = "usage: havne-cli flash <uri> [<write options>]\n  write options: [--parked]\n"
    check("shared options", span_fails("havne-cli flash x --parked", shared), [])
    check("spans", cli_spans("`havne-cli dtc P0420` and\n```sh\nhavne-cli stream x\nsudo y\n```\n"),
          ["havne-cli dtc P0420", "havne-cli stream x"])
    for line in fails:
        print("FAIL", line, file=sys.stderr)
    print(f"doc_blocks selftest: {len(fails)} failure(s)")
    return 1 if fails else 0


def main(argv):
    if argv[:1] == ["run"] and len(argv) == 2:
        return run(argv[1])
    if argv == ["selftest"]:
        return selftest()
    print(__doc__.strip(), file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
