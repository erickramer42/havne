#!/usr/bin/env python3
import json
import subprocess
import sys
import urllib.request

FLOOR = 90.0
TITLE = "Line coverage is below the 90% floor"
API = "https://api.codecov.io/api/v2/github/%s/repos/%s/"
USAGE = "usage: coverage_floor.py [check <owner/repo> | selftest]"


def coverage_of(doc):
    try:
        value = float(doc["totals"]["coverage"])
    except (KeyError, TypeError, ValueError):
        return None
    return value if 0.0 <= value <= 100.0 else None


def below(value, floor=FLOOR):
    return value < floor


def body_of(value, repo):
    return (
        "The weekly coverage check read %.2f%% on the default branch, under the %.0f%% floor "
        "(https://codecov.io/gh/%s). Nothing fails; this issue is the notice, "
        "and is updated while the number stays below the floor."
        % (value, FLOOR, repo)
    )


def fetch(repo):
    owner, name = repo.split("/", 1)
    with urllib.request.urlopen(API % (owner, name), timeout=30) as r:
        return json.load(r)


def gh(*args):
    done = subprocess.run(["gh", *args], capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if done.returncode != 0:
        print(done.stderr, file=sys.stderr)
        raise SystemExit(1)
    return done.stdout


def open_issue(repo, run):
    rows = json.loads(run("issue", "list", "--repo", repo, "--state", "open", "--search",
                          '"%s" in:title' % TITLE, "--json", "number,title"))
    for row in rows:
        if row["title"] == TITLE:
            return row["number"]
    return None


def check(repo, read=fetch, run=gh):
    value = coverage_of(read(repo))
    if value is None:
        print("coverage_floor: Codecov's answer holds no coverage number", file=sys.stderr)
        return 1
    print("coverage %.2f%%, floor %.0f%%" % (value, FLOOR))
    if not below(value):
        return 0
    number = open_issue(repo, run)
    if number is None:
        run("issue", "create", "--repo", repo, "--title", TITLE, "--body", body_of(value, repo))
    else:
        run("issue", "edit", str(number), "--repo", repo, "--body", body_of(value, repo))
    return 0


def selftest():
    assert coverage_of({"totals": {"coverage": 94.92}}) == 94.92
    assert coverage_of({"totals": {"coverage": "88.1"}}) == 88.1
    for bad in ({}, {"totals": None}, {"totals": {"coverage": None}}, {"totals": {"coverage": "x"}},
                {"totals": {"coverage": -1}}, {"totals": {"coverage": 101}}, None):
        assert coverage_of(bad) is None, bad
    assert below(89.99) and not below(90.0) and not below(94.92)
    assert below(0.0) and not below(100.0)

    def drive(value, existing):
        calls = []

        def run(*args):
            calls.append(args)
            if args[1] == "list":
                return json.dumps([{"number": 7, "title": TITLE}] if existing else
                                  [{"number": 3, "title": "another issue"}])
            return ""

        code = check("o/r", lambda repo: {"totals": {"coverage": value}}, run)
        return code, [c[1] for c in calls if c[1] != "list"], calls

    assert drive(94.9, True)[:2] == (0, []) and not drive(94.9, True)[2]
    assert drive(90.0, False)[:2] == (0, [])
    assert drive(89.9, False)[:2] == (0, ["create"])
    code, made, calls = drive(89.9, True)
    assert (code, made) == (0, ["edit"]) and calls[-1][2] == "7", calls
    assert check("o/r", lambda repo: {}, lambda *a: "") == 1
    print("coverage_floor selftest: ok")
    return 0


def main(argv):
    if argv == ["selftest"]:
        return selftest()
    if len(argv) == 2 and argv[0] == "check" and argv[1].count("/") == 1:
        return check(argv[1])
    print(USAGE, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
