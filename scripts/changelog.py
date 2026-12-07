# File/layer: scripts/changelog.py | Python 3.8+, no packages
# Testing: UNIT, its own self-test, run with the check by ci.yml's scope
#          job on every event
#
# A PR adds changelog.d/<branch-slug>.txt instead of editing CHANGELOG.md:
# "### Added|Changed|Fixed|Removed|Security|Deprecated" lines, each followed
# by "- " bullets. render prints CHANGELOG.md's Unreleased section with the
# fragments merged in by section, fold writes that into CHANGELOG.md and
# deletes the fragments (the release commit).
#
#   python3 -P scripts/changelog.py check | render | fold | selftest

import glob
import os
import sys

SECTIONS = ("Added", "Changed", "Fixed", "Removed", "Security", "Deprecated")
HEAD = "## [Unreleased]"
FRAGMENTS = os.path.join("changelog.d", "*.txt")


def parse(text, name):
    """(sections {name: [bullets]}, problems) for one fragment's text"""
    sections, problems, current = {}, [], None
    for number, line in enumerate(text.split("\n"), 1):
        where = f"{name}:{number}"
        if not line.isascii():
            problems.append(f"{where}: non-ASCII character or em dash")
        elif line.startswith("### "):
            current = line[4:].strip()
            if current not in SECTIONS:
                problems.append(f"{where}: unknown section '{current}', use one of {', '.join(SECTIONS)}")
                sections.setdefault("", [])
                current = ""
            else:
                sections.setdefault(current, [])
        elif line.startswith("- "):
            if current is None:
                problems.append(f"{where}: a bullet before any ### section")
            else:
                sections[current].append(line)
        elif line.strip():
            problems.append(f"{where}: only ### headings and '- ' bullets, one bullet to a line")
    sections.pop("", None)
    if not sections and not problems:
        problems.append(f"{name}: no section")
    return sections, problems


def merge(base, extra):
    for key, bullets in extra.items():
        base.setdefault(key, []).extend(bullets)
    return base


def split_changelog(text):
    """(lines before, Unreleased sections, lines after) around the Unreleased section"""
    lines = text.split("\n")
    start = lines.index(HEAD)
    end = next((i for i in range(start + 1, len(lines)) if lines[i].startswith("## [")), len(lines))
    sections, current = {}, None
    for line in lines[start + 1:end]:
        if line.startswith("### "):
            current = line[4:].strip()
            sections[current] = []
        elif current is not None and line.strip():
            if line.startswith("- "):
                sections[current].append(line)
            else:
                sections[current][-1] += "\n" + line
    return lines[:start], sections, lines[end:]


def unreleased(sections):
    out = [HEAD, ""]
    for key in sorted(sections, key=lambda k: SECTIONS.index(k) if k in SECTIONS else -1):
        if sections[key]:
            out += [f"### {key}", ""] + sections[key] + [""]
    return out


def read_fragments():
    merged, problems, paths = {}, [], sorted(glob.glob(FRAGMENTS))
    for path in paths:
        with open(path, encoding="utf-8", errors="replace", newline="") as handle:
            sections, bad = parse(handle.read().replace("\r\n", "\n"), path.replace("\\", "/"))
        problems += bad
        merge(merged, sections)
    return merged, problems, paths


def render(text, fragments):
    """(whole CHANGELOG text, Unreleased section text) with the fragments merged in"""
    before, sections, after = split_changelog(text)
    merge(sections, fragments)
    section = unreleased(sections)
    return "\n".join(before + section + after), "\n".join(section).rstrip("\n")


def selftest():
    fails = []

    def check(what, got, want):
        if got != want:
            fails.append(f"{what}: got {got!r}, want {want!r}")

    check("good", parse("### Fixed\n\n- a\n- b\n", "f"), ({"Fixed": ["- a", "- b"]}, []))
    check("unknown section", len(parse("### Nope\n- a\n", "f")[1]), 1)
    check("names the line", parse("### Added\nprose\n", "x.txt")[1][0].split(":")[:2], ["x.txt", "2"])
    check("bullet first", len(parse("- a\n", "f")[1]), 1)
    check("non-ASCII", len(parse("### Added\n- caf\u00e9 \u2014 b\n", "f")[1]), 1)
    check("empty", len(parse("", "f")[1]), 1)
    log = ("# C\n\n## [Unreleased]\n\n### Added\n\n- old\n  more\n\n### Fixed\n\n- f0\n\n"
           "## [1.0.0] - d\n\n### Added\n\n- x\n")
    frag = merge(parse("### Added\n- n1\n### Changed\n- c1\n", "a")[0], parse("### Added\n- n2\n", "b")[0])
    want = ("# C\n\n## [Unreleased]\n\n### Added\n\n- old\n  more\n- n1\n- n2\n\n### Changed\n\n- c1\n\n"
            "### Fixed\n\n- f0\n\n## [1.0.0] - d\n\n### Added\n\n- x\n")
    check("render", render(log, frag)[0], want)
    check("section", render(log, {})[1], "## [Unreleased]\n\n### Added\n\n- old\n  more\n\n### Fixed\n\n- f0")
    for line in fails:
        print("FAIL", line, file=sys.stderr)
    print(f"changelog selftest: {len(fails)} failure(s)")
    return 1 if fails else 0


def main(argv):
    command = argv[1] if len(argv) == 2 else ""
    if command == "selftest":
        return selftest()
    if command in ("check", "render", "fold"):
        fragments, problems, paths = read_fragments()
        for line in problems:
            print("FAIL", line, file=sys.stderr)
        if problems:
            return 1
        if command == "check":
            print(f"changelog: {len(paths)} fragment(s), 0 problem(s)")
            return 0
        with open("CHANGELOG.md", encoding="utf-8", newline="") as handle:
            whole, section = render(handle.read().replace("\r\n", "\n"), fragments)
        if command == "render":
            print(section)
            return 0
        with open("CHANGELOG.md", "w", encoding="utf-8", newline="\n") as handle:
            handle.write(whole)
        for path in paths:
            os.remove(path)
        print(f"changelog: folded {len(paths)} fragment(s)")
        return 0
    print("usage: changelog.py check | render | fold | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
