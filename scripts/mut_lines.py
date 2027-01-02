#!/usr/bin/env python3
import argparse
import concurrent.futures as cf
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

NL = "\n"
CR = "\r"
SERIAL = re.compile(r"Vcan|SocketCan|SimBus|Sim\w*BusTest|IsoTpConformance|CliClearRun|CliDumpTest")
OPS = [
    (re.compile(r"(?<![<>=!])==(?!=)"), "!="),
    (re.compile(r"!="), "=="),
    (re.compile(r"(?<![<>-])<=(?!=)"), "<"),
    (re.compile(r"(?<![<>-])>=(?!=)"), ">"),
    (re.compile(r"(?<![<>=-])<(?![<=])"), "<="),
    (re.compile(r"(?<![<>=-])>(?![>=])"), ">="),
    (re.compile(r"&&"), "||"),
    (re.compile(r"\|\|"), "&&"),
    (re.compile(r"\breturn true\b"), "return false"),
    (re.compile(r"\breturn false\b"), "return true"),
    (re.compile(r"\btrue\b"), "false"),
    (re.compile(r"\bfalse\b"), "true"),
    (re.compile(r"\"([^\"\\]{2,})\""), lambda m: '"' + m.group(1)[:-1] + 'Q"'),
    (re.compile(r"(?<![\w.])(\d+)(?![\w.x])"), lambda m: str(int(m.group(1)) + 1)),
    (re.compile(r"(?<![+\-])\+(?![+=])"), "-"),
    (re.compile(r"(?<![+\-])-(?![\-=>])"), "+"),
    (re.compile(r"^(\s*)(\w[\w:.\->]*\(.*\);)\s*$"), lambda m: m.group(1) + "(void)0; // " + m.group(2)),
]


def skip_line(t):
    s = t.strip()
    return (not s or s.startswith(("//", "#", "/*", "*")) or s in ("{", "}", "};")
            or "static_assert" in s or "assert(" in s)


def mutants_of(text):
    if skip_line(text):
        return []
    out = []
    for rx, rep in OPS:
        for m in rx.finditer(text):
            new = text[:m.start()] + (rep(m) if callable(rep) else rep) + text[m.end():]
            if new != text:
                out.append(new)
            break
        if len(out) >= 2:
            break
    return out


def killed(rc):
    return isinstance(rc, int) and rc not in (0, 77)


def timed_out(results):
    return sorted(c for c, r in results.items() if r == "timeout")


TIMEOUT_CAP = 3


class Run:
    """One mutant's cases. A case starts only while the run is open: fewer than
    TIMEOUT_CAP of its cases have timed out (a mutant that never ends would
    otherwise run every case to its limit) and the tree's deadline, if any, has
    not passed. A case under way is never cut short: it ends at its own limit."""

    def __init__(self, tree):
        self.tree = tree
        self.timeouts = 0
        self.late = False
        self.lock = threading.Lock()

    def capped(self):
        return self.timeouts >= TIMEOUT_CAP

    def admit(self):
        with self.lock:
            if self.tree.late():
                self.late = True
            return not self.late and not self.capped()

    def note(self, rc):
        if rc == "timeout":
            with self.lock:
                self.timeouts += 1


def shard_plan(plan, shard, shards):
    load = {}
    for p in plan:
        load[p["file"]] = load.get(p["file"], 0) + 1
    bins = [[0, set()] for _ in range(shards)]
    for f in sorted(sorted(load), key=lambda f: -load[f]):
        bmin = min(bins, key=lambda x: x[0])
        bmin[0] += load[f]
        bmin[1].add(f)
    return [p for p in plan if p["file"] in bins[shard][1]]


def read_lines(path):
    return path.read_bytes().decode("utf-8", "surrogateescape").split(NL)


def write_lines(path, lines):
    path.write_bytes(NL.join(lines).encode("utf-8", "surrogateescape"))


def address_limit(mem_mb):
    """Bytes of address space one test may use, or None for no limit: off (0)
    or not Linux. This script's build never takes a sanitizer (configure sets
    the flags), so there is no shadow map to leave room for."""
    if mem_mb <= 0 or not sys.platform.startswith("linux"):
        return None
    return mem_mb << 20


LAUNCHER = (
    "import os, resource, sys\n"
    "n = int(sys.argv[1])\n"
    "hard = resource.getrlimit(resource.RLIMIT_AS)[1]\n"
    "if hard != resource.RLIM_INFINITY:\n"
    "    n = min(n, hard)\n"
    "resource.setrlimit(resource.RLIMIT_AS, (n, n))\n"
    "os.execvp(sys.argv[2], sys.argv[2:])\n"
)


def limited(cmd, nbytes):
    """The test's command behind a launcher that sets the address-space limit
    and execs it: an allocation past the limit fails there (bad_alloc, abort),
    so a mutant that eats memory kills its test instead of the runner. The
    limit is set in a fresh process, not by preexec_fn between fork and exec
    in a worker thread, and is clamped to the hard limit the runner inherited."""
    if nbytes is None or not cmd:
        return list(cmd)
    return [sys.executable, "-I", "-c", LAUNCHER, str(nbytes)] + list(cmd)


class Tree:
    def __init__(self, src, build, timeout, jobs, mem_limit=None):
        self.src, self.b, self.timeout, self.jobs = src, build, timeout, jobs
        self.mem_limit = mem_limit
        self.nolimit = set()
        self.tests = {}
        self.deadline = None

    def late(self):
        return self.deadline is not None and time.time() > self.deadline

    def sh(self, cmd):
        return subprocess.run(cmd, capture_output=True, text=True, stdin=subprocess.DEVNULL)

    def build(self, targets=None):
        cmd = ["cmake", "--build", str(self.b), "-j", str(self.jobs)]
        if targets:
            cmd += ["--target"] + sorted(targets)
        return self.sh(cmd)

    def load_tests(self):
        data = json.loads(subprocess.run(["ctest", "--show-only=json-v1"], cwd=self.b, capture_output=True,
                                         text=True, check=True, stdin=subprocess.DEVNULL).stdout)
        for t in data["tests"]:
            props = {p["name"]: p["value"] for p in t.get("properties", [])}
            self.tests[t["name"]] = {"command": t.get("command", []), "env": props.get("ENVIRONMENT", []),
                                     "cwd": props.get("WORKING_DIRECTORY", str(self.b))}

    def run_test(self, name, mutant):
        t = self.tests[name]
        env = dict(os.environ)
        env.pop("ECUIO_MUTANT", None)
        if mutant is not None:
            env["ECUIO_MUTANT"] = str(mutant)
        for kv in t["env"]:
            k, _, v = kv.partition("=")
            env[k] = v
        limit = None if name in self.nolimit else self.mem_limit
        try:
            return subprocess.run(limited(t["command"], limit), cwd=t["cwd"], env=env, capture_output=True,
                                  stdin=subprocess.DEVNULL, timeout=self.timeout).returncode
        except subprocess.TimeoutExpired:
            return "timeout"

    def baseline(self, names):
        """Run the cases once with no mutant active. One that fails only under
        the address-space limit (Python cases, a big fixture) runs without it
        from here on, so a failure the limit causes is never counted as a
        mutant's kill. Returns those cases."""
        if self.mem_limit is None:
            return []
        first = self.run_many(sorted(names))
        bad = [n for n, r in first.items() if killed(r)]
        self.mem_limit, keep = None, self.mem_limit
        try:
            again = self.run_many(bad)
        finally:
            self.mem_limit = keep
        freed = sorted(n for n in bad if again.get(n) == 0)
        self.nolimit.update(freed)
        return freed

    def run_many(self, names, mutant=None, run=None):
        """The cases' results by name. With a Run, a case it no longer admits
        is not started and is left out of the result."""
        def one(n):
            if run is not None and not run.admit():
                return None
            rc = self.run_test(n, mutant)
            if run is not None:
                run.note(rc)
            return rc
        par = [n for n in names if n in self.tests and not SERIAL.search(n)]
        ser = [n for n in names if n in self.tests and SERIAL.search(n)]
        rcs = {}
        with cf.ThreadPoolExecutor(self.jobs) as ex:
            for n, rc in zip(par, ex.map(one, par)):
                rcs[n] = rc
        for n in ser:
            rcs[n] = one(n)
        return {n: rc for n, rc in rcs.items() if rc is not None}

    def targets_of(self, names):
        out = set()
        for n in names:
            cmd = self.tests.get(n, {}).get("command", [])
            for w in cmd:
                if w.startswith(str(self.b)) and os.access(w, os.X_OK) and not w.endswith((".py", ".cmake", ".sh")):
                    out.add(os.path.basename(w))
            if cmd and not cmd[0].startswith(str(self.b)):
                out.update(("havne-cli", "ecuio"))
        return out


def expand(names, tests):
    out = []
    for n in names:
        out += [n] if n in tests else [t for t in tests if t.startswith(n + ".")]
    return list(dict.fromkeys(out))


def judge(tree, entry, p, mutant):
    """Fill the entry from the mutant's cases and return it, or return None
    when the tree's deadline passed before every case had started: the line is
    then not judged. After TIMEOUT_CAP timed-out cases no more start (the
    remaining ones included); the timeouts seen are kept, and the mutant is
    never counted as killed by them, nor as unique."""
    run = Run(tree)
    cr = tree.run_many(p["cands"], mutant, run)
    entry["cases_run"] = len(cr)
    entry["cand_kills"] = [c for c, r in cr.items() if killed(r)]
    timeouts = timed_out(cr)
    if entry["cand_kills"] and not run.late and not run.capped():
        rr = tree.run_many(p["remaining"], mutant, run)
        timeouts += timed_out(rr)
        entry["remaining_kills"] = [c for c, r in rr.items() if killed(r)][:3]
        entry["unique"] = not entry["remaining_kills"] and not run.capped() and not run.late
    if run.late:
        return None
    if timeouts:
        entry["timeouts"] = timeouts
    return entry


def selftest():
    assert killed(1) and killed(-9) and not killed(0) and not killed(77)
    assert not killed("timeout")
    assert timed_out({"a": "timeout", "b": 1, "c": 0}) == ["a"]
    assert expand(["A.x", "B", "Bx"], {"A.x": 0, "B.y": 0, "B.z": 0, "Bxy.q": 0}) == ["A.x", "B.y", "B.z"]

    class Stub:
        def late(self):
            return False

        def run_many(self, names, mutant=None, run=None):
            return {n: "timeout" if n.startswith("slow") else 0 for n in names}

    e = judge(Stub(),{}, {"cands": ["slow1", "ok"], "remaining": []}, 1)
    assert e["cand_kills"] == [] and e["timeouts"] == ["slow1"] and "unique" not in e

    class Fake(Tree):
        """A tree whose cases answer from `rc` (0 when unnamed) and are counted as they start."""

        def __init__(self, src, jobs=1, past_at=None):
            super().__init__(src, src, 120, jobs)
            self.rc, self.started, self.past_at = {}, [], past_at

        def build(self, targets=None):
            return subprocess.CompletedProcess([], 0)

        def run_test(self, name, mutant):
            self.started.append(name)
            if len(self.started) == self.past_at:
                self.deadline = time.time() - 1
            return self.rc.get(name, 0)

    with tempfile.TemporaryDirectory() as d:
        src = Path(d)
        body = "int f() {\n    return a == b;\n    return c == d;\n}\n"
        (src / "f.cpp").write_text(body)

        def fake(names, **kw):
            t = Fake(src, **kw)
            t.tests = {n: {} for n in names}
            return t

        def plan_of(cands, remaining=(), line=2):
            return {"file": "f.cpp", "line": line, "cands": list(cands), "remaining": list(remaining)}

        names = ["c1", "c2", "c3", "c4", "r1", "r2"]
        t = fake(names)
        t.rc = {"c1": "timeout", "c2": "timeout", "c3": "timeout"}
        e = rebuild_line(t, plan_of(names[:4], names[4:]), None)
        assert t.started == ["c1", "c2", "c3"], t.started
        assert e["mutant"] and e["cand_kills"] == [] and e["timeouts"] == ["c1", "c2", "c3"] and e["cases_run"] == 3
        assert (src / "f.cpp").read_text() == body
        t = fake(names)
        t.rc = {"c1": 1, "c2": "timeout", "c3": "timeout", "c4": "timeout", "r1": 1}
        e = rebuild_line(t, plan_of(names[:4], names[4:]), None)
        assert t.started == ["c1", "c2", "c3", "c4"], "the remaining cases start no more after 3 timeouts"
        assert e["cand_kills"] == ["c1"] and e["timeouts"] == ["c2", "c3", "c4"]
        assert "unique" not in e and "remaining_kills" not in e
        t = fake(names)
        t.rc = {"c1": 1, "c2": "timeout", "c3": "timeout", "r1": 1}
        e = rebuild_line(t, plan_of(names[:4], names[4:]), None)
        assert len(t.started) == 6 and e["timeouts"] == ["c2", "c3"] and e["remaining_kills"] == ["r1"]
        assert e["unique"] is False
        t = fake(names, jobs=4)
        t.rc = {n: "timeout" for n in names}
        e = rebuild_line(t, plan_of(names[:4], names[4:]), None)
        assert TIMEOUT_CAP <= len(t.started) <= TIMEOUT_CAP + 3 and len(e["timeouts"]) == len(t.started)
        t = fake(names)
        e = rebuild_line(t, plan_of(names[:4], names[4:]), None)
        assert len(t.started) == 4 and e["cand_kills"] == [] and "timeouts" not in e, "a plain survivor is kept"

        t = fake(names, past_at=2)
        assert rebuild_line(t, plan_of(names[:4], names[4:]), None) is None, "the deadline ends a rebuilt mutant"
        assert t.started == ["c1", "c2"] and (src / "f.cpp").read_text() == body
        t = fake(names, past_at=1)
        t.rc = {"c1": 1}
        assert rebuild_line(t, plan_of(names[:1], names[1:]), None) is None, "past the deadline before the remaining ones"
        assert t.started == ["c1"]
        res = {}
        t = fake(names, past_at=2)
        assert judge_file(t, None, "f.cpp", [plan_of(names[:4], names[4:], 2), plan_of(["c1"], [], 3)], 1, res,
                          lambda: None) == {}
        assert res == {} and t.started == ["c1", "c2"] and (src / "f.cpp").read_text() == body

        class Schema:
            @staticmethod
            def apply(path, muts, first_id):
                Path(path).write_text(Path(path).read_text() + "// wrapped\n")
                return {first_id + k: ln for k, (ln, _) in enumerate(muts)}, []

        t = fake(names, past_at=4)
        two = [plan_of(names[:3], (), 2), plan_of(names[:3], (), 3)]
        done, fallback = wrap_file(Schema, t, "f.cpp", two, 1)
        assert done == {} and fallback == {2, 3} and t.started == ["c1", "c2", "c3", "c1"], t.started
        assert (src / "f.cpp").read_text() == body
        res = {}
        t = fake(names, past_at=4)
        assert judge_file(t, Schema, "f.cpp", two, 1, res, lambda: None) == {} and res == {}
        assert (src / "f.cpp").read_text() == body
        t = fake(names, past_at=6)
        done, fallback = wrap_file(Schema, t, "f.cpp", two, 1)
        assert sorted(done) == [2] and fallback == {3} and done[2]["method"] == "schema", "a judged line is kept"
        t = fake(names)
        t.rc = {"c1": "timeout", "c2": "timeout", "c3": "timeout"}
        done, fallback = wrap_file(Schema, t, "f.cpp", two, 1)
        assert sorted(done) == [2, 3] and done[2]["timeouts"] == ["c1", "c2", "c3"] and not fallback
        assert t.started == ["c1", "c2", "c3"] * 3, "one baseline pass, then three cases per mutant"
        assert (src / "f.cpp").read_text() == body
    assert address_limit(0) is None and address_limit(-1) is None
    assert limited(["a", "b"], None) == ["a", "b"]
    assert limited(["a", "b"], 5)[-3:] == ["5", "a", "b"]

    class Lim(Tree):
        def run_test(self, name, mutant):
            if self.mem_limit and name in ("big", "fixed") and name not in self.nolimit:
                return 1
            return 0 if name != "broken" else 2

    lt = Lim(Path("."), Path("."), 60, 1, 512 << 20)
    lt.tests = {n: {} for n in ("big", "fixed", "ok", "broken")}
    assert lt.baseline(["big", "fixed", "ok", "broken", "missing"]) == ["big", "fixed"]
    assert lt.nolimit == {"big", "fixed"} and lt.mem_limit == 512 << 20
    assert Lim(Path("."), Path("."), 60, 1).baseline(["big"]) == []
    if sys.platform.startswith("linux"):
        assert address_limit(512) == 512 << 20
        hog = [sys.executable, "-c", "s = ''\nwhile True:\n    s += 'x' * 100000000"]
        tree = Tree(Path("."), Path("."), 60, 1, address_limit(512))
        tree.tests = {"hog": {"command": hog, "env": [], "cwd": "."},
                      "idle": {"command": [sys.executable, "-c", "pass"], "env": [], "cwd": "."}}
        rc = tree.run_many(["hog", "idle"])
        assert killed(rc["hog"]) and rc["idle"] == 0, rc
        tree.mem_limit = None
        tree.tests["hog"]["command"] = [sys.executable, "-c", "bytearray(1 << 30)"]
        assert tree.run_many(["hog"]) == {"hog": 0}
        tree.mem_limit = address_limit(512)
        assert killed(tree.run_many(["hog"])["hog"])
        assert tree.baseline(["hog", "idle"]) == ["hog"] and tree.run_many(["hog"]) == {"hog": 0}
        tree.mem_limit = 1 << 20
        assert killed(tree.run_many(["idle"])["idle"])
        assert tree.baseline(["idle"]) == ["idle"] and tree.run_many(["idle"]) == {"idle": 0}
        under = "import resource, subprocess, sys\nresource.setrlimit(resource.RLIMIT_AS, (2 << 30, 2 << 30))\n" \
                "sys.exit(subprocess.call(sys.argv[1:]))"
        assert subprocess.call([sys.executable, "-c", under] + limited([sys.executable, "-c", "pass"], 3 << 30)) == 0
    print("mut_lines selftest: ok")
    return 0


def rebuild_line(tree, p, method):
    """The line's entry, or None when the tree's deadline ended it under way:
    the source line is put back either way."""
    path = tree.src / p["file"]
    lines = read_lines(path)
    idx = p["line"] - 1
    entry = {"mutant": None}
    if method:
        entry["method"] = method
    if idx >= len(lines):
        return entry
    orig = lines[idx]
    for mut in mutants_of(orig.rstrip(CR)):
        lines[idx] = mut
        write_lines(path, lines)
        try:
            if tree.build(tree.targets_of(p["cands"] + p["remaining"])).returncode:
                continue
            entry["mutant"] = mut.strip()
            if judge(tree, entry, p, None) is None:
                return None
        finally:
            lines[idx] = orig
            write_lines(path, lines)
        break
    return entry


def wrap_build(ms, tree, path, orig_bytes, by_line, first_id):
    text = orig_bytes.decode("utf-8", "surrogateescape").replace("\r\n", "\n").split("\n")
    pick = {ln: 0 for ln in by_line}
    fallback = set()
    targets = tree.targets_of(sorted({c for p in by_line.values() for c in p["cands"] + p["remaining"]}))
    for _ in range(3):
        muts, chosen = [], {}
        for ln in sorted(by_line):
            if ln in fallback or ln - 1 >= len(text):
                continue
            cands = mutants_of(text[ln - 1].rstrip(CR))
            if pick[ln] < len(cands):
                muts.append((ln, cands[pick[ln]]))
                chosen[ln] = cands[pick[ln]]
            elif cands:
                fallback.add(ln)
        path.write_bytes(orig_bytes)
        ids, unwrapped = ms.apply(str(path), muts, first_id)
        fallback.update(unwrapped)
        r = tree.build(targets)
        if r.returncode == 0:
            return ids, chosen, fallback
        bad = ms.blame(ms.error_lines(r.stdout + r.stderr, str(path)), set(ids.values()))
        if not bad:
            break
        for ln in bad:
            pick[ln] += 1
    fallback.update(ids.values())
    return {}, chosen, fallback


def wrap_file(ms, tree, f, ps, first_id):
    path = tree.src / f
    orig_bytes = path.read_bytes()
    by_line = {p["line"]: p for p in ps}
    done = {}
    try:
        ids, chosen, fallback = wrap_build(ms, tree, path, orig_bytes, by_line, first_id)
        if ids:
            base = tree.run_many(sorted({c for ln in ids.values() for c in by_line[ln]["cands"]}))
            if any(killed(r) for r in base.values()):
                fallback.update(ids.values())
                ids = {}
        pending = sorted(ids.items())
        for k, (i, ln) in enumerate(pending):
            entry = {"mutant": chosen[ln].strip(), "method": "schema", "id": i}
            if judge(tree, entry, by_line[ln], i) is None:
                fallback.update(l for _, l in pending[k:])
                break
            done[ln] = entry
    finally:
        path.write_bytes(orig_bytes)
    return done, fallback - set(done)


def judge_file(tree, ms, f, ps, first_id, res, saved):
    """Judge one file's lines into res, calling saved() after each. A line the
    tree's deadline ended under way, or before it began, is left out of res (the
    gate lists it as not judged). Returns the lines the schema pass judged."""
    done, fallback = wrap_file(ms, tree, f, ps, first_id) if ms else ({}, {p["line"] for p in ps})
    for p in sorted(ps, key=lambda p: p["line"]):
        ln = p["line"]
        entry = done.get(ln)
        if entry is None and ln in fallback:
            if tree.late():
                continue
            entry = rebuild_line(tree, p, "rebuild" if ms else None)
            if entry is None:
                continue
        elif entry is None:
            entry = {"mutant": None}
        res[f"{f}:{ln}"] = entry
        saved()
    return done


def schema_module(tree_src):
    for d in (Path(__file__).resolve().parent, tree_src / "scripts"):
        if (d / "mut_schema.py").exists():
            sys.path.insert(0, str(d))
            import mut_schema
            return mut_schema
    return None


def configure(tree, ms):
    tree.b.mkdir(parents=True, exist_ok=True)
    cmd = ["cmake", "-S", str(tree.src), "-B", str(tree.b), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
           "-DHAVNE_BUILD_CORE_ONLY=ON"]
    cxx = "-D_GLIBCXX_ASSERTIONS"
    if ms:
        hdr = tree.b / "mutant_on.h"
        hdr.write_text(ms.HEADER)
        cxx += f" -include {hdr}"
    cmd.append(f"-DCMAKE_CXX_FLAGS={cxx}")
    for step in (cmd, None):
        r = tree.sh(step) if step else tree.build()
        if r.returncode:
            sys.exit(r.stdout[-3000:] + r.stderr[-3000:])


def save(outp, res):
    tmp = outp.with_suffix(".tmp")
    tmp.write_text(json.dumps(res))
    os.replace(tmp, outp)


def run(a):
    src = Path(a.tree).resolve()
    ms = schema_module(src)
    shard, shards = (int(x) for x in a.shard.split("/"))
    plan = shard_plan(json.load(open(a.plan)), shard, shards)
    tree = Tree(src, src / ("build-mut-schema" if ms else "build-mut"), a.timeout, a.jobs,
                address_limit(a.mem_mb))
    configure(tree, ms)
    tree.load_tests()
    for p in plan:
        p["cands"], p["remaining"] = expand(p["cands"], tree.tests), expand(p["remaining"], tree.tests)
    freed = tree.baseline({c for p in plan for c in p["cands"] + p["remaining"]})
    if freed:
        print(f"[{shard}] fail under the address-space limit with no mutant, run without it: {', '.join(freed)}",
              flush=True)
    outp = Path(a.out)
    res = json.loads(outp.read_text()) if outp.exists() else {}
    save(outp, res)
    t0 = time.time()
    files = {}
    for p in plan:
        if f"{p['file']}:{p['line']}" not in res:
            files.setdefault(p["file"], []).append(p)
    print(f"[{shard}] {sum(map(len, files.values()))} lines in {len(files)} files,"
          f" {'schemata' if ms else 'rebuilds only'}", flush=True)
    first_id = 1

    tree.deadline = t0 + a.stop_after if a.stop_after else None

    for f, ps in files.items():
        if tree.late():
            print(f"[{shard}] stopped at {a.stop_after} s", flush=True)
            break
        t1 = time.time()
        done = judge_file(tree, ms, f, ps, first_id, res, lambda: save(outp, res))
        first_id += len(ps) + 1
        u = sum(1 for e in res.values() if e.get("unique"))
        print(f"[{shard}] {f}: {len(done)} by schema, {len(ps) - len(done)} other, {int(time.time() - t1)} s;"
              f" unique so far {u} ({int(time.time() - t0)} s)", flush=True)


def merge(a):
    res = {}
    for f in a.parts:
        for k, v in json.load(open(f)).items():
            if k in res and res[k] != v:
                sys.exit(f"{k}: two shards judged it")
            res[k] = v
    save(Path(a.out), res)
    plan = json.load(open(a.plan)) if a.plan else []
    left = sum(1 for p in plan if f"{p['file']}:{p['line']}" not in res)
    mutated = [e for e in res.values() if e.get("mutant")]
    print(f"| Lines judged | With a mutant | Candidates kill | Unique | Unjudged |\n|---|---|---|---|---|\n"
          f"| {len(res)} | {len(mutated)} | {sum(1 for e in mutated if e.get('cand_kills'))} |"
          f" {sum(1 for e in mutated if e.get('unique'))} | {left} |")


def main(argv):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--tree", required=True)
    r.add_argument("--plan", required=True)
    r.add_argument("--out", required=True)
    r.add_argument("--shard", default="0/1")
    r.add_argument("--timeout", type=int, default=120)
    r.add_argument("--mem-mb", type=int, default=3072,
                   help="address space per test on Linux, in MiB; 0 for none")
    r.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    r.add_argument("--stop-after", type=int, default=0)
    m = sub.add_parser("merge")
    m.add_argument("--plan")
    m.add_argument("out")
    m.add_argument("parts", nargs="+")
    sub.add_parser("selftest")
    a = ap.parse_args(argv[1:])
    if a.cmd == "selftest":
        sys.exit(selftest())
    (run if a.cmd == "run" else merge)(a)


if __name__ == "__main__":
    main(sys.argv)
