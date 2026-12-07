
import os
import sys

sys.dont_write_bytecode = True

def main(argv):
    if len(argv) != 2:
        print("usage: run.py <test file>", file=sys.stderr)
        return 2
    try:
        import pytest
    except ImportError:
        if os.environ.get("ECUIO_PYTEST_REQUIRED") == "1":
            print("FAIL  pytest isn't installed for this Python, and ECUIO_PYTEST_REQUIRED is set")
            return 1
        print("skipped: pytest isn't installed for this Python")
        return 77

    class Outcomes:
        passed = skipped = failed = 0

        def pytest_collectreport(self, report):
            if report.skipped:   # a module-level skip: no vcan0, not Windows
                self.skipped += 1

        def pytest_runtest_logreport(self, report):
            if report.skipped:
                self.skipped += 1
            elif report.failed:
                self.failed += 1
            elif report.when == "call":
                self.passed += 1

    seen = Outcomes()
    rc = pytest.main(["-q", "-p", "no:cacheprovider", "-W", "error::pytest.PytestUnraisableExceptionWarning",
                      argv[1]], plugins=[seen])
    if rc in (0, 5) and seen.passed == 0 and seen.failed == 0 and seen.skipped > 0:
        return 77
    return int(rc)

if __name__ == "__main__":
    sys.exit(main(sys.argv))
