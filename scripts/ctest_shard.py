#!/usr/bin/env python3
import json
import re
import subprocess
import sys

DEFAULT_COST = 0.3


def read_costs(path):
    costs = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            name, _, seconds = line.strip().rpartition(" ")
            if name:
                costs[name] = float(seconds)
    return costs


def assign(names, costs, count):
    load = [0.0] * count
    bins = [[] for _ in range(count)]
    for name in sorted(names, key=lambda n: (-costs.get(n, DEFAULT_COST), n)):
        k = min(range(count), key=lambda i: (load[i], i))
        bins[k].append(name)
        load[k] += costs.get(name, DEFAULT_COST)
    return bins, load


def listed(build, config):
    cmd = ["ctest", "--test-dir", build, "-N", "--show-only=json-v1"]
    if config != "-":
        cmd += ["-C", config]
    out = subprocess.run(cmd, check=True, capture_output=True, stdin=subprocess.DEVNULL).stdout
    return [t["name"] for t in json.loads(out)["tests"]]


def plan(build, config, costs_path, index, count, out_path, exclude=None):
    names = listed(build, config)
    if exclude:
        names = [n for n in names if not re.search(exclude, n)]
    bins, load = assign(names, read_costs(costs_path), count)
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(n + "\n" for n in sorted(bins[index - 1])))
    print("shard %d/%d: %d of %d cases, planned %.0f s (all shards: %s)" % (
        index, count, len(bins[index - 1]), len(names), load[index - 1],
        ", ".join("%.0f" % x for x in load)))
    return 0


def selftest():
    names = ["T.big%d" % i for i in range(4)] + ["T.small%d" % i for i in range(40)] + ["T.new"]
    costs = {"T.big%d" % i: 100.0 for i in range(4)}
    costs.update({"T.small%d" % i: 1.0 for i in range(40)})
    bins, load = assign(names, costs, 4)
    assert sorted(n for b in bins for n in b) == sorted(names), "every case once"
    assert all(len(b) >= 1 for b in bins) and max(load) - min(load) <= 10.5, load
    assert assign(names, costs, 4) == assign(list(reversed(names)), costs, 4), "input order"
    flat, _ = assign(names, {}, 4)
    assert sorted(len(b) for b in flat) == [11, 11, 11, 12], "no costs: even counts"
    assert assign(["a"], {}, 3)[0] == [["a"], [], []]
    import os
    import tempfile
    with tempfile.TemporaryDirectory() as work:
        path = os.path.join(work, "costs.txt")
        with open(path, "w", encoding="utf-8") as f:
            f.write("A.b/1 12\nC.d 3\n")
        assert read_costs(path) == {"A.b/1": 12.0, "C.d": 3.0}
    print("ctest_shard selftest: ok")
    return 0


def main(argv):
    if len(argv) == 2 and argv[1] == "selftest":
        return selftest()
    if len(argv) in (8, 9) and argv[1] == "plan":
        return plan(argv[2], argv[3], argv[4], int(argv[5]), int(argv[6]), argv[7],
                    argv[8] if len(argv) == 9 else None)
    print("usage: ctest_shard.py plan <build-dir> <config|-> <costs> <k> <n> <out> [<exclude regex>] | selftest",
          file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
