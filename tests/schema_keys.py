import json
import os
import re
import sys

LOADERS = ("core/src/signal/signal_file.cpp", "core/src/signal/signal_file_parts.cpp",
           "core/src/signal/signal_file_source.cpp", "core/src/signal/signal_file_merged.cpp",
           "core/src/plugin/plugin_manifest.cpp",
           "core/src/plugin/plugin_conversation.cpp", "core/src/plugin/plugin_publisher.cpp",
           "core/src/plugin/plugin_operations.cpp",
           "core/src/plugin/plugin_operation_closing.cpp", "core/src/plugin/plugin.cpp",
           "core/src/plugin/plugin_memory.cpp", "core/src/plugin/plugin_format4.cpp",
           "core/src/plugin/plugin_kline.cpp",
           "core/src/condition_file.cpp")
RULES = "core/src/signal/signal_file_rules.cpp"
SCHEMAS = ("signal-file", "plugin-manifest", "plugin-manifest-4", "plugin-fixtures", "condition-file")

CALLS = {
    ("signal_file_parts.cpp", '"an ECU"', 1): ("signal-file", "/$defs/ecu"),
    ("signal_file_parts.cpp", "what + \"'s read\"", 1): ("signal-file", "/$defs/read"),
    ("signal_file_parts.cpp", "what + \"'s field\"", 1): ("signal-file", "/$defs/textField"),
    ("signal_file_parts.cpp", "what + \"'s field\"", 2): ("signal-file", "/$defs/enumField"),
    ("signal_file_parts.cpp", "what + \"'s field\"", 3): ("signal-file", "/$defs/numberField"),
    ("signal_file_parts.cpp", "what + \"'s gauge\"", 1): ("signal-file", "/$defs/gauge"),
    ("signal_file_source.cpp", '"\\"source\\""', 1): ("signal-file", "/$defs/source"),
    ("signal_file.cpp", '"the file"', 1): ("signal-file", ""),
    ("signal_file_merged.cpp", '"a part"', 1): ("signal-file", "/$defs/part"),
    ("signal_file_merged.cpp", '"a part\'s plugin"', 1):
        ("signal-file", "/$defs/partPlugin"),
    ("signal_file.cpp", "what", 1): ("signal-file", "/$defs/computedSignal"),
    ("signal_file.cpp", "what", 2): ("signal-file", "/$defs/textSignal"),
    ("signal_file.cpp", "what", 3): ("signal-file", "/$defs/enumSignal"),
    ("signal_file.cpp", "what", 4): ("signal-file", "/$defs/numberSignal"),
    ("plugin_manifest.cpp", '"the manifest"', 1): ("plugin-manifest", ""),
    ("plugin_manifest.cpp", '"\\"requires\\""', 1): ("plugin-manifest", "/properties/requires"),
    ("plugin_manifest.cpp", '"a variant"', 1): ("plugin-manifest", "/$defs/variant"),
    ("plugin_manifest.cpp", '"a match"', 1): ("plugin-manifest", "/$defs/match"),
    ("plugin_manifest.cpp", '"a data file"', 1): ("plugin-manifest", "/$defs/dataFile"),
    ("plugin_conversation.cpp", '"\\"conversation\\""', 1):
        ("plugin-manifest", "/$defs/conversation"),
    ("plugin_conversation.cpp", '"the conversation\'s code"', 1): ("plugin-manifest", "/$defs/code"),
    ("plugin_conversation.cpp", '"a service"', 1): ("plugin-manifest", "/$defs/service"),
    ("plugin_conversation.cpp", '"a security level"', 1):
        ("plugin-manifest", "/$defs/securityLevel"),
    ("plugin_conversation.cpp", '"a binary file"', 1): ("plugin-manifest", "/$defs/binaryFile"),
    ("plugin_publisher.cpp", '"\\"publisher\\""', 1): ("plugin-manifest", "/$defs/publisher"),
    ("plugin_operations.cpp", '"an operation"', 1): ("plugin-manifest", "/$defs/operation"),
    ("plugin_operations.cpp", '"an identification"', 1):
        ("plugin-manifest", "/$defs/operationIdent"),
    ("plugin_operations.cpp", '"a step"', 1): ("plugin-manifest", "/$defs/operationStep"),
    ("plugin_operations.cpp", '"the kernel"', 1): ("plugin-manifest", "/$defs/operationKernel"),
    ("plugin_operations.cpp", '"the kernel\'s ram"', 1): ("plugin-manifest", "/$defs/operationRam"),
    ("plugin_operations.cpp", '"a functional request"', 1):
        ("plugin-manifest", "/$defs/operationFunctional"),
    ("plugin_operations.cpp", '"a download"', 1): ("plugin-manifest", "/$defs/operationDownload"),
    ("plugin_operations.cpp", '"a routine"', 1): ("plugin-manifest", "/$defs/operationRoutine"),
    ("plugin_operations.cpp", '"the flash"', 1): ("plugin-manifest", "/$defs/operationFlash"),
    ("plugin_operations.cpp", '"a sector"', 1): ("plugin-manifest", "/$defs/operationSector"),
    ("plugin_memory.cpp", '"a memory map"', 1): ("plugin-manifest", "/$defs/memoryMap"),
    ("plugin_memory.cpp", '"a memory range"', 1): ("plugin-manifest", "/$defs/memoryRange"),
    ("plugin_operation_closing.cpp", '"a closing step"', 1):
        ("plugin-manifest", "/$defs/operationClosing"),
    ("plugin_operations.cpp", "\"a flash's step\"", 1): ("plugin-manifest", "/$defs/operationImage"),
    ("plugin_manifest.cpp", '"a format 4 manifest"', 1): ("plugin-manifest-4", ""),
    ("plugin_conversation.cpp", '"a format 4 conversation"', 1):
        ("plugin-manifest-4", "/$defs/conversation"),
    ("plugin_conversation.cpp", '"a format 4 security level"', 1):
        ("plugin-manifest-4", "/$defs/securityLevel"),
    ("plugin_memory.cpp", '"a format 4 memory map"', 1): ("plugin-manifest-4", "/$defs/memoryMap"),
    ("plugin_memory.cpp", '"a format 4 memory range"', 1):
        ("plugin-manifest-4", "/$defs/memoryRange"),
    ("plugin_memory.cpp", '"a memory map\'s file window"', 1):
        ("plugin-manifest-4", "/$defs/fileWindow"),
    ("plugin_memory.cpp", '"a file mark"', 1): ("plugin-manifest-4", "/$defs/fileMark"),
    ("plugin_operations.cpp", '"a format 4 kernel"', 1):
        ("plugin-manifest-4", "/$defs/operationKernel"),
    ("plugin_format4.cpp", '"a format 4 operation"', 1): ("plugin-manifest-4", "/$defs/operation"),
    ("plugin_format4.cpp", '"a format 4 flash"', 1):
        ("plugin-manifest-4", "/$defs/operationFlash"),
    ("plugin_kline.cpp", '"a kwp2000 ECU"', 1): ("plugin-manifest-4", "/$defs/klineEcu"),
    ("plugin_kline.cpp", '"an engine_speed"', 1): ("plugin-manifest-4", "/$defs/engineSpeed"),
    ("plugin_kline.cpp", '"the codes"', 1): ("plugin-manifest-4", "/$defs/codes"),
    ("plugin_kline.cpp", '"a kwp2000 operation"', 1):
        ("plugin-manifest-4", "/$defs/klineOperation"),
    ("plugin_kline.cpp", '"the timing"', 1): ("plugin-manifest-4", "/$defs/klineTiming"),
    ("plugin_memory.cpp", '"a kwp2000 memory map"', 1): ("plugin-manifest-4", "/$defs/klineMap"),
    ("plugin_memory.cpp", '"a kwp2000 memory range"', 1):
        ("plugin-manifest-4", "/$defs/klineRange"),
    ("plugin_memory.cpp", '"a shape"', 1): ("plugin-manifest-4", "/$defs/shape"),
    ("plugin_memory.cpp", '"a segment"', 1): ("plugin-manifest-4", "/$defs/segment"),
    ("plugin.cpp", '"a fixture file"', 1): ("plugin-fixtures", ""),
    ("plugin.cpp", '"a value fixture"', 1): ("plugin-fixtures", "/$defs/value"),
    ("condition_file.cpp", '"the file"', 1): ("condition-file", ""),
    ("condition_file.cpp", '"\\"checks\\""', 1): ("condition-file", "/$defs/checks"),
    ("condition_file.cpp", "what", 1): ("condition-file", "/$defs/signalTerm"),
    ("condition_file.cpp", "what", 2): ("condition-file", "/$defs/linkTerm"),
    ("condition_file.cpp", "what", 3): ("condition-file", "/$defs/checkTerm"),
    ("condition_file.cpp", "what", 4): ("condition-file", "/$defs/condition"),
    ("condition_file.cpp", "w", 1): ("condition-file", "/$defs/join"),
    ("condition_file.cpp", "a", 1): ("condition-file", "/$defs/alert"),
    ("condition_file.cpp", "r", 1): ("condition-file", "/$defs/record"),
}

OPEN = {
    ("plugin-manifest", "/$defs/pageFile"):
        "a page is a layout file, which keeps keys it doesn't know (ADR-0057)",
    ("plugin-manifest-4", "/$defs/code"):
        "the keys of plugin-manifest.schema.json's code, checked there; a folder may leave the hash out",
}

WORDS = [
    ("core/src/signal/signal_file.cpp", r'e\.kind != "([a-z]+)"',
     ("signal-file", "/$defs/signal/allOf/0/properties/kind/enum")),
    ("core/src/signal/signal_file_parts.cpp", r'service->text == "([0-9A-F]+)"',
     ("signal-file", "/$defs/read/properties/service/enum")),
    ("core/src/signal/signal_file_parts.cpp", r'order->text [!=]= "([a-z]+)"',
     ("signal-file", "/$defs/order/enum")),
    ("core/src/signal/signal_file.cpp", r'extends->text != "([a-z0-9]+)"',
     ("signal-file", "/$defs/extends/enum")),
    ("core/src/plugin/plugin_manifest.cpp", r't\.text != "([a-z]+)"',
     ("plugin-manifest", "/properties/tiers/items/enum")),
]

LISTS = [
    ("core/src/condition_file.cpp", r"kLinkWords\[\] = \{(.*?)\};",
     ("condition-file", "/$defs/linkTerm/properties/link/enum")),
    ("core/src/condition_file.cpp", r"kCheckWords\[\] = \{(.*?)\};",
     ("condition-file", "/$defs/checkTerm/properties/check/enum")),
    ("core/src/condition_file.cpp", r"kLevelWords\[\] = \{(.*?)\};",
     ("condition-file", "/$defs/alert/properties/level/enum")),
    ("core/src/plugin/plugin_operations.cpp", r'required\(v, "step", "a step"\),\s*\{(.*?)\}',
     ("plugin-manifest", "/$defs/operationStep/properties/step/enum")),
    ("core/src/plugin/plugin_operations.cpp", r'required\(v, "session", what\),\s*\{(.*?)\}',
     ("plugin-manifest", "/$defs/operationStep/properties/session/enum")),
    ("core/src/plugin/plugin_format4.cpp", r'word_of\(protocol,\s*\{(.*?)\}',
     ("plugin-manifest-4", "/properties/protocol/enum")),
    ("core/src/plugin/plugin_format4.cpp", r'required\(op, "kind", what\),\s*\{(.*?)\}',
     ("plugin-manifest-4", "/$defs/operation/properties/kind/enum")),
    ("core/src/plugin/plugin_format4.cpp", r'required\(op, "method", what\),\s*\{(.*?)\}',
     ("plugin-manifest-4", "/$defs/operation/properties/method/enum")),
    ("core/src/plugin/plugin_format4.cpp", r'word_of\(\*session,\s*\{(.*?)\}',
     ("plugin-manifest-4", "/$defs/operation/properties/session/enum")),
    ("core/src/plugin/plugin_conversation.cpp", r"kBinaryKinds\[\] = \{(.*?)\};",
     ("plugin-manifest", "/$defs/binaryFile/properties/kind/enum")),
    ("core/src/plugin/plugin_operations.cpp", r'required\(op, "kind", what\),\s*\{(.*?)\}',
     ("plugin-manifest", "/$defs/operation/properties/kind/enum")),
    ("core/src/plugin/plugin_operations.cpp",
     r'required\(v, "role", "an identification"\),\s*\{(.*?)\}',
     ("plugin-manifest", "/$defs/operationIdent/properties/role/enum")),
]


def strip_comments(text):
    """C++ text with its comments blanked, strings kept"""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            out.append("\n" * text.count("\n", i, n if j < 0 else j))
            i = n if j < 0 else j + 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def call_args(text, start):
    """The top-level arguments of the call whose '(' is at start"""
    args = []
    depth = 0
    i = start
    begin = start + 1
    while i < len(text):
        c = text[i]
        if c == '"':
            i += 1
            while text[i] != '"':
                i += 2 if text[i] == "\\" else 1
        elif c in "({[":
            depth += 1
        elif c in ")}]":
            depth -= 1
            if depth == 0:
                args.append(text[begin:i])
                return args
        elif c == "," and depth == 1:
            args.append(text[begin:i])
            begin = i + 1
        i += 1
    raise ValueError("a call with no closing parenthesis")


def loader_calls(root):
    """Each only_keys call: (file, context, place) -> (keys, line)"""
    found = {}
    for rel in LOADERS:
        with open(os.path.join(root, rel), encoding="utf-8") as f:
            text = strip_comments(f.read())
        name = os.path.basename(rel)
        places = {}
        for m in re.finditer(r"\bonly_keys\s*\(", text):
            if re.search(r"\bvoid\s+$", text[:m.start()]):
                continue
            args = call_args(text, m.end() - 1)
            line = text.count("\n", 0, m.start()) + 1
            if len(args) != 3 or not args[1].strip().startswith("{"):
                raise ValueError(f"{name} line {line}: an only_keys call "
                                 f"this test can't read: {args}")
            keys = re.findall(r'"((?:[^"\\]|\\.)*)"', args[1])
            context = " ".join(args[2].split())
            places[context] = places.get(context, 0) + 1
            found[(name, context, places[context])] = (keys, line)
    return found


def pointer(doc, ptr):
    node = doc
    for part in ptr.split("/")[1:]:
        part = part.replace("~1", "/").replace("~0", "~")
        node = node[int(part)] if isinstance(node, list) else node[part]
    return node


def strings_of(node):
    if isinstance(node, str):
        yield node
    elif isinstance(node, dict):
        for v in node.values():
            yield from strings_of(v)
    elif isinstance(node, list):
        for v in node:
            yield from strings_of(v)


def object_schemas(node, ptr=""):
    """Every pointer to a subschema of type object with properties"""
    found = []
    if isinstance(node, dict):
        if node.get("type") == "object" and "properties" in node:
            found.append(ptr)
        for k, v in node.items():
            found += object_schemas(v, ptr + "/" + k.replace("~", "~0").replace("/", "~1"))
    elif isinstance(node, list):
        for i, v in enumerate(node):
            found += object_schemas(v, f"{ptr}/{i}")
    return found


def main():
    if len(sys.argv) != 2:
        print("usage: schema_keys.py <source dir>")
        return 2
    root = sys.argv[1]
    schemas = {}
    for s in SCHEMAS:
        with open(os.path.join(root, "schema", s + ".schema.json"), encoding="utf-8") as f:
            schemas[s] = json.load(f)
    failures = []

    calls = loader_calls(root)
    for key, (keys, line) in sorted(calls.items()):
        name, context, place = key
        if key not in CALLS:
            failures.append(f"{name} line {line}: only_keys(..., {context}) "
                            f"(call {place} with that context) maps to no "
                            f"schema object: add it to CALLS")
            continue
        schema, ptr = CALLS[key]
        where = f"{schema}.schema.json#{ptr}"
        obj = pointer(schemas[schema], ptr)
        props = set(obj.get("properties", {}))
        want = set(keys) | {"notes"}
        if props != want:
            only_loader = sorted(want - props)
            only_schema = sorted(props - want)
            failures.append(f"{name} line {line} vs {where}: keys only the "
                            f"loader takes {only_loader}, only the schema "
                            f"takes {only_schema}")
        if obj.get("additionalProperties") is not False:
            failures.append(f"{where}: additionalProperties isn't false")
        if set(obj.get("patternProperties", {})) != {"^x-"}:
            failures.append(f"{where}: patternProperties isn't \"^x-\" alone")
        if obj.get("properties", {}).get("notes") != {
                "$ref": ("#" if schema == "signal-file" else
                         "signal-file.schema.json#") + "/$defs/notes"}:
            failures.append(f"{where}: \"notes\" isn't the shared notes")
    for key, (schema, ptr) in sorted(CALLS.items()):
        if key not in calls:
            failures.append(f"CALLS maps {key} to {schema}.schema.json#{ptr}, "
                            f"but no only_keys call has that context and place")

    mapped = {(s, p) for s, p in CALLS.values()} | set(OPEN)
    for s in SCHEMAS:
        for ptr in object_schemas(schemas[s]):
            if (s, ptr) not in mapped:
                failures.append(f"{s}.schema.json#{ptr} is an object with "
                                f"properties that no only_keys call maps to")

    with open(os.path.join(root, RULES), encoding="utf-8") as f:
        sf = f.read()
    body = re.search(r"void only_keys\(.*?\n\}", sf, re.S)
    if body is None or 'm.key == "notes"' not in body.group(0) \
            or 'compare(0, 2, "x-")' not in body.group(0):
        failures.append("only_keys doesn't allow \"notes\" and \"x-\" keys "
                        "as the schemas' notes and ^x- do: change both")

    words = list(WORDS)
    with open(os.path.join(root, "core/src/signal/signals.cpp"), encoding="utf-8") as f:
        names = re.search(r"kNames\[\] = \{(.*?)\};", f.read(), re.S)
    groups = [g.lower() for g in re.findall(r'"([^"]*)"', names.group(1))] if names else []
    for src, pattern, (schema, ptr) in words:
        with open(os.path.join(root, src), encoding="utf-8") as f:
            have = set(re.findall(pattern, strip_comments(f.read())))
        spelled = pointer(schemas[schema], ptr)
        spelled = set(spelled) if isinstance(spelled, list) else {spelled}
        if not have:
            failures.append(f"{src}: nothing matches {pattern}: the loader "
                            f"moved, so find its list again")
        elif have != spelled:
            failures.append(f"{src}'s {sorted(have)} vs {schema}.schema.json#"
                            f"{ptr}'s {sorted(spelled)}")
    for src, pattern, (schema, ptr) in LISTS:
        with open(os.path.join(root, src), encoding="utf-8") as f:
            body = re.search(pattern, strip_comments(f.read()), re.S)
        have = re.findall(r'"([^"]*)"', body.group(1)) if body else []
        spelled = pointer(schemas[schema], ptr)
        if not have:
            failures.append(f"{src}: nothing matches {pattern}: the loader "
                            f"moved, so find its list again")
        elif have != spelled:
            failures.append(f"{src}'s {have} vs {schema}.schema.json#"
                            f"{ptr}'s {spelled}")
    spelled = set(pointer(schemas["signal-file"], "/$defs/group/enum"))
    if not groups or set(groups) != spelled:
        failures.append(f"core/src/signal/signals.cpp's groups {groups} vs "
                        f"signal-file.schema.json#/$defs/group/enum's {sorted(spelled)}")

    with open(os.path.join(root, "core/include/ecuio/profile.h"), encoding="utf-8") as f:
        bound = re.search(r"#define ECUIO_MODULE_MAX_REQUESTS (\d+)", f.read())
    if bound is None:
        failures.append("profile.h defines no ECUIO_MODULE_MAX_REQUESTS: find it again")
    else:
        stated = False
        for s in SCHEMAS:
            for text in strings_of(schemas[s]):
                for n in re.findall(r"at most (?:ECUIO_MODULE_MAX_REQUESTS "
                                    r"\(profile\.h, )?(\d+)\)? requests\b", text):
                    stated = stated or s == "signal-file"
                    if n != bound.group(1):
                        failures.append(f"{s}.schema.json says {n} requests, "
                                        f"profile.h's ECUIO_MODULE_MAX_REQUESTS "
                                        f"is {bound.group(1)}")
        if not stated:
            failures.append("signal-file.schema.json states no request bound "
                            "(\"at most N requests\"): find it again")

    with open(os.path.join(root, "core/include/ecuio/signals.h"), encoding="utf-8") as f:
        channels = re.search(r"#define ECUIO_MAX_CHANNELS (\d+)", f.read())
    if channels is None:
        failures.append("signals.h defines no ECUIO_MAX_CHANNELS: find it again")
    else:
        want = channels.group(1)
        stated = False
        for s in SCHEMAS:
            for text in strings_of(schemas[s]):
                for n in re.findall(r"at most (?:ECUIO_MAX_CHANNELS "
                                    r"\(signals\.h, )?(\d+)\)? ECUs\b", text):
                    stated = stated or s == "signal-file"
                    if n != want:
                        failures.append(f"{s}.schema.json says {n} ECUs, "
                                        f"signals.h's ECUIO_MAX_CHANNELS is {want}")
        if not stated:
            failures.append("signal-file.schema.json states no ECU bound "
                            "(\"at most N ECUs\"): find it again")
        most = pointer(schemas["signal-file"], "/$defs/ecus").get("maxItems")
        if str(most) != want:
            failures.append(f"signal-file.schema.json#/$defs/ecus takes {most} "
                            f"ECUs, signals.h's ECUIO_MAX_CHANNELS is {want}")

    for f in failures:
        print("FAIL  " + f)
    if failures:
        return 1
    print(f"ok  {len(calls)} only_keys calls, each its schema object's keys; "
          f"{len(words) + len(LISTS) + 1} word lists; the request and ECU "
          f"bounds")
    return 0


if __name__ == "__main__":
    sys.exit(main())
