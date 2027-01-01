#!/usr/bin/env python3
"""Check a Rive JSON manifest and compare or record approved VM bindings."""

import argparse
from contextlib import ExitStack, suppress
import json
import os
from pathlib import Path
import sys
import tempfile


ASSET_TYPES = ("image", "font", "audio", "blob", "script", "shader", "manifest", "other")
MODES = ("allow", "prefer-external", "require-external", "forbidden")
BINDING_FIELDS = ("file", "model", "field", "assetId")
SEVERITIES = ("info", "warning", "error")
DEFAULT_POLICY = {
    "schemaVersion": 1,
    "assets": {},
    "bindings": {"baseline": "approved", "onMissing": "error"},
    "diagnostics": {"groupBy": ["file", "code"], "examples": 1},
}


def expect(condition, message):
    if not condition:
        raise ValueError(message)


def object_at(value, where, required=(), optional=None):
    """Leave manifest metadata open, but check exact keys when optional is set."""
    expect(isinstance(value, dict), f"{where} must be an object")
    for key in required:
        expect(key in value, f"{where}.{key} is required")
    if optional is not None:
        for key in value:
            expect(key in required or key in optional, f"Unexpected field {where}.{key}")
    return value


def array_at(value, where):
    expect(isinstance(value, list), f"{where} must be an array")
    return value


def check_version(doc, name):
    version = doc.get("schemaVersion", 1)
    expect(type(version) is int and version == 1, f"{name}.schemaVersion must be 1")


def choice(value, options, where):
    expect(value in options, f"{where} must be one of {', '.join(options)}")


def validate_policy(config):
    object_at(config, "policy", tuple(DEFAULT_POLICY), ())
    check_version(config, "policy")
    modes = object_at(config["assets"], "assets", (), ("default", *ASSET_TYPES))
    for kind, mode in modes.items():
        choice(mode, MODES, f"assets.{kind}")

    rules = object_at(config["bindings"], "bindings", ("baseline", "onMissing"), ("onAdded",))
    choice(rules["baseline"], ("approved", "off"), "bindings.baseline")
    choice(rules["onMissing"], ("error", "warn", "off"), "bindings.onMissing")
    choice(rules.get("onAdded", "allow"), ("allow", "warn", "off"), "bindings.onAdded")

    options = object_at(config["diagnostics"], "diagnostics",
                        ("groupBy", "examples"), ("format",))
    keys = array_at(options["groupBy"], "diagnostics.groupBy")
    for key in keys:
        choice(key, ("file", "code"), "diagnostics.groupBy")
    expect(keys and len(set(keys)) == len(keys),
           "diagnostics.groupBy must be nonempty and unique")
    limit = options["examples"]
    expect(type(limit) is int and 0 <= limit <= 10,
           "diagnostics.examples must be an integer from 0 to 10")
    choice(options.get("format", "both"), ("text", "json", "both"), "diagnostics.format")


def approved_bindings(doc):
    object_at(doc, "baseline", ("schemaVersion", "bindings"), ())
    check_version(doc, "baseline")
    keys = set()
    for i, record in enumerate(array_at(doc["bindings"], "baseline.bindings")):
        where = f"baseline.bindings[{i}]"
        object_at(record, where, BINDING_FIELDS, ())
        key = tuple(record[field] for field in BINDING_FIELDS)
        expect(all(isinstance(v, str) and v for v in key), f"{where} requires nonempty strings")
        expect(key not in keys, f"Duplicate binding at {where}")
        keys.add(key)
    return keys


def records(keys):
    return [dict(zip(BINDING_FIELDS, key)) for key in sorted(keys)]


def asset_issues(file, data, modes):
    assets = data["assets"]
    counts = {"font": 0, "image": 0}
    if isinstance(assets, dict):
        items = sorted(assets.items())
    else:
        items = enumerate(array_at(assets, f"{file}.assets"))
    for key, asset in items:
        where = f"{file}.assets[{key}]"
        object_at(asset, where)
        kind = asset.get("type")
        if kind not in ASSET_TYPES:
            kind = "other"
        if kind in counts:
            counts[kind] += 1
        storage = asset.get("storage")
        if storage not in ("reference", "embedded"):
            storage = "unknown"
        elif "isEmbedded" in asset:
            expect(asset["isEmbedded"] is (storage == "embedded"),
                   f"{where}.storage conflicts with isEmbedded")
        default = "allow" if kind == "script" else modes.get("default", "allow")
        mode = modes.get(kind, default)
        if mode == "forbidden":
            severity, code = "error", "ASSET_FORBIDDEN"
        elif mode == "require-external" and storage != "reference":
            severity, code = "error", "ASSET_REQUIRE_EXTERNAL"
        elif mode == "prefer-external" and storage == "embedded":
            severity, code = "warning", "ASSET_PREFER_EXTERNAL"
        else:
            continue
        name = asset.get("name") or str(key)
        yield {"file": file, "code": code, "severity": severity, "type": kind,
               "storage": storage, "asset": key, "assetId": asset.get("assetId"),
               "message": f"{kind} {name} ({storage}) violates {mode}"}

    # Typed arrays can reveal an incomplete inventory, but never count them twice.
    for kind, count in counts.items():
        group = kind + "Assets"
        if group in data:
            expect(len(array_at(data[group], f"{file}.{group}")) == count,
                   f"{file}.assets and {group} disagree on the {kind} count")


def vm_bindings(file, binding, where):
    asset_id = binding["assetId"]
    if asset_id is not None:
        expect(isinstance(asset_id, str) or
               (type(asset_id) is int and 0 <= asset_id <= 4294967295),
               f"Invalid {where}.assetId")
    complete = binding["complete"]
    expect(isinstance(complete, bool), f"{where}.complete must be a boolean")
    sources = array_at(binding["sources"], f"{where}.sources")
    expect(sources, f"{where}.sources must not be empty")
    for i, source in enumerate(sources):
        location = f"{where}.sources[{i}]"
        object_at(source, location, ("kind",))
        if source["kind"] != "vm":
            continue
        flow = source.get("flow")
        choice(flow, ("toTarget", "toSource", "twoWay"), f"{location}.flow")
        path = object_at(source.get("path"), f"{location}.path")
        names = array_at(path.get("names", []), f"{location}.path.names")
        expect(all(isinstance(n, str) for n in names), f"Invalid {location}.path.names")
        if (flow == "toTarget" and complete and not binding["unresolved"]
                and asset_id not in (None, "")
                and len(names) >= 2 and all(names[-2:])):
            yield file, names[-2], names[-1], str(asset_id)


def analyze_bindings(file, data, issues, current):
    bindings = array_at(data["textBindings"], f"{file}.textBindings")
    diagnostics = array_at(data.get("diagnostics", []), f"{file}.diagnostics")
    # The generator also lists each indexed diagnostic in the run's unresolved array.
    indexed = {}
    for i, issue in enumerate(diagnostics):
        where = f"{file}.diagnostics[{i}]"
        object_at(issue, where, ("code", "severity", "message"))
        code = issue["code"]
        expect(isinstance(code, str) and code, f"Invalid {where}.code")
        expect(isinstance(issue["message"], str), f"Invalid {where}.message")
        choice(issue["severity"], SEVERITIES, f"{where}.severity")
        issue = dict(sorted(issue.items()), file=file)
        if "bindingIndex" not in issue:
            issues.append(issue)
            continue
        index = issue["bindingIndex"]
        expect(type(index) is int and 0 <= index < len(bindings), f"Invalid {where}.bindingIndex")
        previous = indexed.get((index, code))
        rank = SEVERITIES.index(issue["severity"])
        if previous is None or rank > SEVERITIES.index(previous["severity"]):
            indexed[index, code] = issue

    for index, binding in enumerate(bindings):
        where = f"{file}.textBindings[{index}]"
        object_at(binding, where, ("sources", "complete", "unresolved", "assetId"))
        for code in array_at(binding["unresolved"], f"{where}.unresolved"):
            expect(isinstance(code, str) and code, f"Invalid {where}.unresolved code")
            indexed.setdefault((index, code), {
                "file": file, "code": code, "severity": "warning",
                "bindingIndex": index, "message": f"Unresolved binding {index}",
            })
        current.update(vm_bindings(file, binding, where))
    issues.extend(indexed.values())


def grouped(issues, options):
    keys = options["groupBy"]
    buckets = {}
    for issue in issues:
        key = tuple(issue[k] for k in keys)
        buckets.setdefault(key, []).append(issue)
    groups = []
    for key, items in sorted(buckets.items()):
        groups.append({**dict(zip(keys, key)), "count": len(items),
                       "examples": items[:options["examples"]], "diagnostics": items})
    return groups


def analyze_manifest(manifest, modes):
    object_at(manifest, "manifest", ("riveMeta",))
    check_version(manifest, "manifest")
    meta = object_at(manifest["riveMeta"], "riveMeta")
    for i, item in enumerate(array_at(manifest.get("inputs", []), "inputs")):
        key = object_at(item, f"inputs[{i}]", ("key",))["key"]
        expect(isinstance(key, str) and key in meta,
               f"Missing riveMeta entry for inputs[{i}].key {key!r}")
    issues, current = [], set()
    for file, data in sorted(meta.items()):
        expect(file, "Empty riveMeta key")
        object_at(data, f"riveMeta.{file}", ("assets", "textBindings"))
        issues.extend(asset_issues(file, data, modes))
        analyze_bindings(file, data, issues, current)
    return issues, current


def evaluate(manifest, policy, baseline=None):
    """Return a full diagnostics report and a canonical snapshot of this manifest."""
    validate_policy(policy)
    approved = approved_bindings(baseline) if baseline is not None else None
    try:
        issues, current = analyze_manifest(manifest, policy["assets"])
    except ValueError as error:
        raise ValueError(f"{error}. Use the full generator JSON "
                         "(-t templates/json_template.mustache).") from error

    rules = policy["bindings"]
    missing, added = [], []
    if approved is not None and rules["baseline"] == "approved":
        missing = records(approved - current)
        added = records(current - approved)
        for entries, mode, code in ((missing, rules["onMissing"], "BINDING_MISSING"),
                                    (added, rules.get("onAdded", "allow"), "BINDING_ADDED")):
            if mode in ("error", "warn"):
                for entry in entries:
                    issues.append({**entry, "code": code,
                                   "severity": "error" if mode == "error" else "warning",
                                   "message": "{model}.{field} -> {assetId}".format(**entry)})

    report = {
        "schemaVersion": 1,
        "errors": sum(d["severity"] == "error" for d in issues),
        "warnings": sum(d["severity"] == "warning" for d in issues),
        "groups": grouped(issues, policy["diagnostics"]),
        "missingBindings": missing,
        "addedBindings": added,
    }
    return report, {"schemaVersion": 1, "bindings": records(current)}


def summary(report, options, has_output):
    fmt = options.get("format", "both")
    lines = []
    if fmt in ("text", "both"):
        for group in report["groups"]:
            label = " ".join(f"{key}={group[key]}" for key in options["groupBy"])
            lines.append(f"{label} count={group['count']}")
            for item in group["examples"]:
                lines.append("  {severity} {file} {code} {message}".format(**item))
        lines.append("errors={errors} warnings={warnings}".format(**report))
    if fmt == "json" or (fmt == "both" and not has_output):
        groups = [{k: v for k, v in g.items() if k != "diagnostics"} for g in report["groups"]]
        lines.append(json.dumps({"errors": report["errors"], "warnings": report["warnings"],
                                 "groups": groups}, ensure_ascii=False, separators=(",", ":")))
    return "\n".join(lines)


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        expect(key not in result, f"Duplicate JSON key {key!r}")
        result[key] = value
    return result


def invalid_number(value):
    raise ValueError(f"Invalid JSON number {value}")


def load(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique_object,
                          parse_constant=invalid_number)
    except ValueError as error:
        raise ValueError(f"{path} {error}") from error


def validate_destinations(args):
    used = {p.resolve() for p in (args.manifest, args.policy, args.baseline) if p}
    for path in (args.output, args.write_baseline):
        if path is None:
            continue
        expect(not path.is_symlink(), f"Cannot replace a symlink: {path}")
        target = path.resolve()
        expect(target not in used, f"Input or output path reused: {path}")
        expect(path.suffix.lower() != ".riv" and target.suffix.lower() != ".riv",
               f"Cannot write a .riv file: {path}")
        expect(not path.exists() or path.is_file(), f"Not a file: {path}")
        used.add(target)


def publish(documents):
    """Publish a report and/or baseline, rolling back the report on a second failure."""
    # Stage both documents on their destination filesystems before replacing either.
    with ExitStack() as stack:
        staged = []
        for path, doc in documents:
            path.parent.mkdir(parents=True, exist_ok=True)
            directory = stack.enter_context(tempfile.TemporaryDirectory(dir=path.parent))
            temp = Path(directory) / "new"
            content = json.dumps(doc, ensure_ascii=False, indent=2, allow_nan=False)
            temp.write_bytes((content + "\n").encode("utf-8"))
            staged.append((path, temp))

        if not staged:
            return
        first, temp = staged[0]
        backup = temp.with_name("previous")
        if len(staged) > 1 and first.exists():
            os.link(first, backup, follow_symlinks=False)
        temp.replace(first)
        try:
            for path, temp in staged[1:]:
                temp.replace(path)
        except OSError:
            if backup.exists():
                backup.replace(first)
            else:
                first.unlink()
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--manifest", type=Path, required=True, help="generator JSON manifest")
    parser.add_argument("--policy", type=Path, help="asset and binding rules")
    parser.add_argument("--baseline", type=Path, help="approved bindings to compare")
    parser.add_argument("--write-baseline", type=Path, help="record bindings if checks pass")
    parser.add_argument("--output", type=Path, help="write the full diagnostics JSON")
    args = parser.parse_args()
    try:
        validate_destinations(args)
        policy = load(args.policy) if args.policy else DEFAULT_POLICY
        approved = load(args.baseline) if args.baseline else None
        if args.baseline:
            expect(approved is not None, "baseline must be an object")
        report, current = evaluate(load(args.manifest), policy, approved)
        compact = summary(report, policy["diagnostics"], args.output is not None)
        documents = []
        if args.output:
            documents.append((args.output, report))
        if args.write_baseline and not report["errors"]:
            documents.append((args.write_baseline, current))
        expect(sys.stdout is not None, "stdout is unavailable")
        try:
            print(compact, flush=True)
        except OSError:
            # A second failed flush during interpreter shutdown overrides exit code 2.
            with suppress(OSError):
                sys.stdout.close()
            raise
        publish(documents)
        return 1 if report["errors"] else 0
    except (OSError, ValueError, RuntimeError) as error:
        # Older Python versions report symlink loops in Path.resolve as RuntimeError.
        print(f"{parser.prog}: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
