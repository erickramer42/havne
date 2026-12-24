"""docs_map.py selftest: the map's judgments and the gaps' rules on made-up inputs."""
import importlib.util
import os
import sys


def gaps_module():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "docs_gaps.py")
    spec = importlib.util.spec_from_file_location("docs_gaps", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def map_cases(m, check):
    entries = [{"paths": ["cli/operation/cmd_dump*"], "docs": ["docs/guides/user-guide.md#copy"], "covers": ["havne-cli dump"]},
               {"paths": ["core/include/ecuio/core.h"], "docs": ["docs/adr/*.md"]}]
    check("untouched", m.missing_docs(entries, ["core/src/x.cpp"]), [])
    check("doc changed too", m.missing_docs(entries, ["cli/operation/cmd_dump.cpp", "docs/guides/user-guide.md"]), [])
    check("doc missing", m.missing_docs(entries, ["cli/operation/cmd_dump.cpp", "docs/addresses.md"]),
          [(["docs/guides/user-guide.md#copy"], ["cli/operation/cmd_dump.cpp"])])
    check("doc glob", m.missing_docs(entries, ["core/include/ecuio/core.h", "docs/adr/core.md"]), [])
    check("waiver", m.waiver("text\nDocs: none (a rename, nothing user-visible)\n"), "a rename, nothing user-visible")
    check("empty waiver", m.waiver("Docs: none ()"), None)
    check("no waiver", m.waiver("Docs: later"), None)
    files = ["cli/operation/cmd_dump.cpp", "core/include/ecuio/core.h", "docs/guides/user-guide.md", "docs/adr/core.md"]
    check("lint clean", m.lint_entries(entries, files, lambda f: {"copy"}), [])
    check("lint anchor", len(m.lint_entries(entries, files, lambda f: set())), 1)
    check("lint glob", len(m.lint_entries([{"paths": ["nope/*"], "docs": ["docs/guides/user-guide.md"]}], files,
                                          lambda f: set())), 1)
    check("coverage", m.lint_coverage(entries, ["havne-cli dump", "havne-cli flash"], ["app/qml/HomePage.qml"]),
          ["havne-cli flash is in no entry's covers: map it to its doc",
           "app/qml/HomePage.qml is in no entry's paths: map it to its doc"])
    check("schemes", m.schemes('{"mock://", "mock", X}, {"dvi://", "dvi"}'), ["dvi://", "mock://"])
    check("subcommands", m.subcommands('{"view", cmd_view},\nif (command == "vin" && argc)\ncommand == "--help"'),
          ["havne-cli stream", "havne-cli view", "havne-cli vin"])


def gaps_cases(g, check):
    check("adr", g.adr_gaps(["## ADR-0001: a\n## ADR-0002: b\n"], "see ADR-0001"), ["adr ADR-0002"])
    check("scheme", g.scheme_gaps(["dvi://", "mock://"], "### mock://\n`dvi://` in text\n"), ["scheme dvi://"])
    check("command", g.command_gaps(["havne-cli dump", "havne-cli dumps"], "`havne-cli dumps verify`"),
          ["command havne-cli dump"])
    check("abi", g.abi_functions(["int ecuio_a(void);\nvoid ecuio_b (int);\n#define ECUIO_C 1"]),
          ["ecuio_a", "ecuio_b"])
    check("abi gap", g.abi_gaps(["ecuio_a", "ecuio_ab"], "ecuio_ab()"), ["abi ecuio_a"])
    fragments = {"feat-a.txt": "- `dvi://` reads", "fix-b.txt": "- `?gap=` takes", "fix-c.txt": "- no span",
                 "refactor-d.txt": "- `x_y` moves"}
    check("fragments", g.fragment_gaps(fragments, "dvi:// is here"), ["fragment fix-b.txt"])
    check("judge", g.judge(["a", "b"], ["b", "c"]), (["a"], ["c"]))
    check("folded", g.folded("fragment no-such-fragment.txt"), True)
    check("baseline file", g.baseline_arg(["--baseline", "b.txt"], "d.txt"), "b.txt")
    check("baseline default", g.baseline_arg(["--baseline", "--write"], "d.txt"), "d.txt")
    check("no baseline", g.baseline_arg(["--write"], "d.txt"), None)


def run(m):
    fails = []

    def check(what, got, want):
        if got != want:
            fails.append(f"{what}: got {got!r}, want {want!r}")

    map_cases(m, check)
    gaps_cases(gaps_module(), check)
    for line in fails:
        print("FAIL", line, file=sys.stderr)
    print(f"docs_map selftest: {len(fails)} failure(s)")
    return 1 if fails else 0
