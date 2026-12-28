
import os
import sys

sys.dont_write_bytecode = True

def main(argv):
    only = groups = None
    if len(argv) == 4 and argv[2] == "--only":
        only = set(argv[3].split(","))
    elif len(argv) > 3 and argv[2] == "--groups":
        groups = [set(g.split(",")) for g in argv[3:]]
    elif len(argv) != 2:
        print("usage: run.py <test file> [--only <test>,... | --groups <test>,... ...]", file=sys.stderr)
        return 2
    try:
        import pytest
    except ImportError:
        optional = os.environ.get("ECUIO_OPTIONAL_PACKAGES", "").replace(",", " ").split()
        if "pytest" not in optional or os.environ.get("ECUIO_PYTEST_REQUIRED") == "1":
            print("FAIL  pytest isn't installed for this Python (a test lists a package "
                  "optional with ECUIO_OPTIONAL_PACKAGES=pytest; ECUIO_PYTEST_REQUIRED=1 overrides)")
            return 1
        print("skipped: pytest isn't installed for this Python")
        return 77

    class Outcomes:
        passed = skipped = failed = 0

        def pytest_collectreport(self, report):
            if report.skipped:
                self.skipped += 1

        def pytest_runtest_logreport(self, report):
            if report.skipped:
                self.skipped += 1
            elif report.failed:
                self.failed += 1
            elif report.when == "call":
                self.passed += 1

    class Select:
        def pytest_collection_modifyitems(self, items):
            items[:] = [i for i in items if i.originalname in only]

    class Names:
        found = set()

        def pytest_collection_modifyitems(self, items):
            self.found.update(i.originalname for i in items)

    if groups is not None:
        names = Names()
        rc = pytest.main(["-q", "--collect-only", "-p", "no:cacheprovider", argv[1]], plugins=[names])
        if rc not in (0, 5):
            return int(rc)
        if not names.found:
            return 77
        bad =[f"{n}: in no group" for n in sorted(names.found) if not any(n in g for g in groups)]
        bad += [f"{n}: in groups {[i + 1 for i, g in enumerate(groups) if n in g]}"
                for n in sorted(names.found) if sum(n in g for g in groups) > 1]
        bad += [f"{n}: not a test" for n in sorted(set().union(*groups) - names.found)]
        for line in bad:
            print("FAIL  " + line)
        return 1 if bad else 0

    seen = Outcomes()
    rc = pytest.main(["-q", "-p", "no:cacheprovider", "-W", "error::pytest.PytestUnraisableExceptionWarning",
                      argv[1]], plugins=[seen] + ([Select()] if only else []))
    if rc in (0, 5) and seen.passed == 0 and seen.failed == 0 and seen.skipped > 0:
        return 77
    return int(rc)

if __name__ == "__main__":
    sys.exit(main(sys.argv))
