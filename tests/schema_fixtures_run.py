import concurrent.futures as cf
import glob
import itertools
import json
import os
import re
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
from schema_cli import Cli  # noqa: E402
from schema_fixtures import *  # noqa: E402,F401,F403
from schema_fixtures_format4 import FORMAT4  # noqa: E402


def main():
    args = sys.argv[1:]
    part, parts = 0, 1
    if args and re.fullmatch(r"\d+/\d+", args[-1]):
        part, parts = (int(n) for n in args.pop().split("/"))
        part -= 1
    if len(args) not in (1, 2) or not 0 <= part < parts:
        print("usage: schema_fixtures_run.py <source dir> [<havne-cli>] [<part>/<parts>]")
        return 2
    try:
        import jsonschema
        from referencing import Registry, Resource
    except ImportError as e:
        why = f"jsonschema can't be imported ({e}): pip install -r .github/jsonschema-requirements.txt"
        optional = os.environ.get("ECUIO_OPTIONAL_PACKAGES", "").replace(",", " ").split()
        if "jsonschema" not in optional or os.environ.get("ECUIO_SCHEMA_REQUIRED") == "1":
            print("FAIL  " + why + " (a test lists a package optional with "
                  "ECUIO_OPTIONAL_PACKAGES=jsonschema; ECUIO_SCHEMA_REQUIRED=1 overrides)")
            return 1
        print("SKIP  " + why)
        return SKIP

    root = args[0]
    fixtures = os.path.join(root, "tests", "fixtures")
    schemas = {}
    for name in ("signal-file", "plugin-manifest", "plugin-manifest-4", "plugin-fixtures",
                 "condition-file"):
        with open(os.path.join(root, "schema", name + ".schema.json"), encoding="utf-8") as f:
            schemas[name] = json.load(f)
        jsonschema.Draft202012Validator.check_schema(schemas[name])
    registry = Registry().with_resources(
        (s["$id"], Resource.from_contents(s)) for s in schemas.values())
    validators = {name: jsonschema.Draft202012Validator(s, registry=registry)
                  for name, s in schemas.items()}
    validators["data-file"] = jsonschema.Draft202012Validator(
        {"$ref": schemas["plugin-manifest"]["$id"] + "#/$defs/dataFile"}, registry=registry)
    validators["page-file"] = jsonschema.Draft202012Validator(
        {"$ref": schemas["plugin-manifest"]["$id"] + "#/$defs/pageFile"}, registry=registry)

    failures = []
    checked = 0

    def load(path):
        with open(path, encoding="utf-8") as f:
            return json.load(f)

    def validate(kind, path, doc=None):
        nonlocal checked
        if part:
            return
        checked += 1
        errors = list(validators[kind].iter_errors(load(path) if doc is None else doc))
        rel = os.path.relpath(path, root).replace("\\", "/")
        for e in errors:
            where = "/".join(str(p) for p in e.absolute_path)
            failures.append(f"{rel} at /{where}: {e.message}")

    refused = {os.path.normpath(os.path.join(fixtures, p)) for p in REFUSED}

    for pattern in ("tests/fixtures/signal-files/*.json", "tests/fixtures/signals/*.json",
                    "tests/golden/obdb/*.json"):
        for path in sorted(glob.glob(os.path.join(root, pattern))):
            if os.path.normpath(path) not in refused:
                validate("signal-file", path)

    for path in sorted(glob.glob(os.path.join(root, "docs/examples/*.json"))):
        validate("condition-file" if "havne_conditions" in load(path) else "signal-file", path)

    for path in sorted(glob.glob(os.path.join(fixtures, "conditions", "*.json"))):
        if os.path.normpath(path) not in refused:
            validate("condition-file", path)

    for path in sorted(glob.glob(os.path.join(root, "plugins", "*", "manifest.json")) +
                       glob.glob(os.path.join(fixtures, "plugins", "*", "manifest.json"))):
        validate("plugin-manifest", path)
        manifest = load(path)
        folder = os.path.dirname(path)
        data = {f for v in manifest.get("variants", []) for f in v.get("files", [])}
        for rel in sorted(data):
            validate("data-file", os.path.join(folder, rel))
        for rel in manifest.get("fixtures", []):
            validate("plugin-fixtures", os.path.join(folder, rel))
        for rel in manifest.get("pages", []):
            validate("page-file", os.path.join(folder, rel))
    for path in sorted(glob.glob(os.path.join(fixtures, "plugins", "*.json"))):
        validate("plugin-manifest", path)

    cli = None
    scratch = tempfile.mkdtemp(prefix="havne-schema-")
    if len(args) == 2:
        cli = Cli(args[1], scratch)
    pool = cf.ThreadPoolExecutor(max_workers=4)
    pending = []
    try:
        listed = {os.path.normpath(p) for p in
                  glob.glob(os.path.join(fixtures, "schema", "*.json"))}
        for p in sorted(listed - refused):
            if not part:
                failures.append(f"{os.path.relpath(p, root)} has no entry in REFUSED")
        units = itertools.count()
        for rel, (kind, keyword, words) in sorted(REFUSED.items()):
            if next(units) % parts != part:
                continue
            path = os.path.join(fixtures, rel)
            checked += 1
            found = keywords(validators[kind].iter_errors(load(path)))
            if keyword not in found:
                failures.append(f"tests/fixtures/{rel}: the schema refuses it by "
                                f"{sorted(found) or 'nothing'}, not {keyword}")
            if cli is not None:
                def refused_by_cli(ok, detail, rel=rel, words=words):
                    if ok or words not in detail:
                        return (f"tests/fixtures/{rel}: havne-cli says "
                                f"{'it reads' if ok else repr(detail)}, not {words!r}")
                    return None
                pending.append((pool.submit(cli.check, kind, path=path), refused_by_cli))

        cases = (list(CASES) + FORMAT2 + FORMAT3 + MERGED_SET + CONDITION_CASES +
                 CONVERSATION + PAGES + PUBLISHER + OPERATIONS + KERNELS +
                 FLASHES + FORMAT4)
        for p, accepted in PATHS:
            doc = changed(PACKED, ["variants", 0, "files"], [p])
            doc["files"] = {p: PACKED["files"]["a.json"]}
            cases.append((f"the path {p[:24]!r}", PACKED, None, doc, accepted))
        for what, base, path, value, accepted in cases:
            if next(units) % parts != part:
                continue
            doc = value if path is None else changed(base, path, value)
            kind = ("signal-file" if base is SIGNAL_FILE else
                    "condition-file" if base is CONDITION_FILE else
                    "plugin-manifest-4" if doc.get("havne_plugin") == 4 else "plugin-manifest")
            checked += 1
            valid = validators[kind].is_valid(doc)
            if valid != accepted:
                failures.append(f"{what}: the schema {'takes' if valid else 'refuses'} it")
            if cli is not None:
                def read_as_schema(ok, detail, what=what, accepted=accepted):
                    if ok != accepted:
                        return (f"{what}: havne-cli {'reads' if ok else 'refuses'} it"
                                f"{'' if ok else ': ' + detail}")
                    return None
                pending.append((pool.submit(cli.check, kind, doc), read_as_schema))
        for future, judge in pending:
            failure = judge(*future.result())
            if failure:
                failures.append(failure)
    finally:
        pool.shutdown(wait=True, cancel_futures=True)
        for f in glob.glob(os.path.join(scratch, "*.json")):
            os.remove(f)
        os.rmdir(scratch)

    for f in failures:
        print("FAIL  " + f)
    if failures:
        return 1
    print(f"ok  {checked} files and cases, "
          f"{'each checked by havne-cli too' if cli else 'the schema alone (no havne-cli)'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
