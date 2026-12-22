"""What no doc covers: ADRs, address schemes, havne-cli commands, C ABI functions and changelog.d fragments.

Run through `docs_map.py gaps`. A gap listed in the baseline is known; a new one, or a baseline line that is
no longer a gap, fails.
"""
import glob
import os
import re
import subprocess
import sys

NOT_USER_DOCS = ("docs/adr/", "docs/releases/", "third_party/", "CHANGELOG.md")
USER_VISIBLE = ("feat-", "fix-")
SPAN = re.compile(r"`([^`\n]{3,})`")


def read(path):
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def md_files():
    out = subprocess.run(["git", "ls-files", "-z", "--", "*.md"], stdout=subprocess.PIPE, check=True, stdin=subprocess.DEVNULL).stdout
    return sorted(p for p in out.decode("utf-8", "surrogateescape").split("\0") if p)


def user_docs():
    return {p: read(p) for p in md_files() if not p.startswith(NOT_USER_DOCS)}


def adr_gaps(adr_texts, user_text):
    ids = sorted(set(re.findall(r"^## (ADR-\d{4})", "\n".join(adr_texts), re.MULTILINE)))
    return [f"adr {i}" for i in ids if not re.search(rf"\b{i}\b", user_text)]


def scheme_gaps(schemes, addresses):
    heads = re.findall(r"^#{2,4} .*$", addresses, re.MULTILINE)
    return [f"scheme {s}" for s in schemes if not any(s in h for h in heads)]


def command_gaps(commands, user_text):
    return [f"command {c}" for c in commands if not re.search(re.escape(c) + r"(?![\w-])", user_text)]


def abi_functions(header_texts):
    found = set()
    for text in header_texts:
        found.update(re.findall(r"\b(ecuio_[a-z0-9_]+)\s*\(", text))
    return sorted(found)


def abi_gaps(functions, all_docs_text):
    return [f"abi {f}" for f in functions if not re.search(rf"\b{f}\b", all_docs_text)]


def fragment_spans(text):
    return [s for s in SPAN.findall(text) if not s.startswith("-")]


def fragment_gaps(fragments, user_text):
    """A feat or fix fragment is covered when one of its code spans is in a user doc; one with no span is not judged"""
    out = []
    for name, text in sorted(fragments.items()):
        if not name.startswith(USER_VISIBLE):
            continue
        spans = fragment_spans(text)
        if spans and not any(s in user_text for s in spans):
            out.append(f"fragment {name}")
    return out


def find_gaps(docs_map):
    users = user_docs()
    user_text = "\n".join(users.values())
    adr_texts = [read(p) for p in sorted(glob.glob("docs/adr/*.md"))]
    all_text = user_text + "\n".join(adr_texts)
    headers = [read("core/include/ecuio/" + h) for h in docs_map.PUBLIC_HEADERS]
    fragments = {os.path.basename(p): read(p) for p in glob.glob("changelog.d/*.txt")}
    return (adr_gaps(adr_texts, user_text)
            + scheme_gaps(docs_map.schemes(read("core/src/uri_profile.cpp")), read("docs/addresses.md"))
            + command_gaps(docs_map.subcommands(read("cli/main.cpp")), user_text)
            + abi_gaps(abi_functions(headers), all_text)
            + fragment_gaps(fragments, user_text))


def read_baseline(path):
    if not os.path.exists(path):
        return []
    return [line.strip() for line in read(path).splitlines() if line.strip()]


def folded(gap):
    return gap.startswith("fragment ") and not os.path.exists("changelog.d/" + gap.split(" ", 1)[1])


def judge(gaps, baseline):
    new = [g for g in gaps if g not in baseline]
    stale = [b for b in baseline if b not in gaps and not folded(b)]
    return new, stale


def baseline_arg(argv, default):
    if "--baseline" not in argv:
        return None
    rest = argv[argv.index("--baseline") + 1:]
    return rest[0] if rest and not rest[0].startswith("--") else default


def main(argv, baseline_path, docs_map):
    gaps = find_gaps(docs_map)
    baseline_path = baseline_arg(argv, baseline_path) or baseline_path
    if "--write" in argv:
        with open(baseline_path, "w", encoding="utf-8", newline="\n") as handle:
            handle.write("".join(g + "\n" for g in gaps))
        print(f"docs gaps: {len(gaps)} written to the baseline")
        return 0
    if "--baseline" not in argv:
        print("\n".join(gaps))
        print(f"docs gaps: {len(gaps)}", file=sys.stderr)
        return 0
    new, stale = judge(gaps, read_baseline(baseline_path))
    for gap in new:
        print(f"::error title=Undocumented::{gap}: no doc covers it; document it (scripts/docs_gaps.py says how each "
              "kind is judged)")
    for gap in stale:
        print(f"::error title=Stale docs gap::{gap} is documented now: drop its line from the baseline")
    print(f"docs gaps: {len(gaps)} known, {len(new)} new, {len(stale)} stale")
    return 1 if new or stale else 0
