"""Asset policy checks. Run with python3 test/asset_policy.py, without a build."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / "tools/rive_policy.py"
EXAMPLE = ROOT / "examples/asset-policy.json"
GOLDEN = ROOT / "test/expected/all.json"
sys.dont_write_bytecode = True
sys.path.insert(0, str(CLI.parent))
import rive_policy


def policy(**assets):
    return {
        "schemaVersion": 1,
        "assets": assets,
        "bindings": {"baseline": "approved", "onMissing": "error"},
        "diagnostics": {"groupBy": ["file", "code"], "examples": 1},
    }


def manifest(**data):
    return {"schemaVersion": 1, "riveMeta": {"sample": data}}


def binding(*names, asset_id=42, **extra):
    return {
        "assetId": asset_id,
        "sources": [{"kind": "vm", "path": {"names": list(names)}}],
        **extra,
    }


def entry(model="Model", field="text", asset_id="42", file="sample"):
    return {"file": file, "model": model, "field": field, "assetId": asset_id}


def baseline(*entries):
    return {"schemaVersion": 1, "bindings": list(entries)}


class AssetPolicyTests(unittest.TestCase):
    def test_modes_for_all_types(self):
        for kind in ("image", "font", "audio", "blob", "script", "shader",
                     "manifest", "other"):
            assets = [{"type": kind, "storage": storage}
                      for storage in ("embedded", "reference", "unknown")]
            for mode, counts in [("allow", (0, 0)), ("prefer-external", (0, 1)),
                                 ("require-external", (2, 0)), ("forbidden", (3, 0))]:
                with self.subTest(kind=kind, mode=mode):
                    report, _ = rive_policy.evaluate(
                        manifest(assets=assets), policy(**{kind: mode}))
                    self.assertEqual((report["errors"], report["warnings"]), counts)

    def test_default_and_fallbacks(self):
        assets = {
            "inline": {"type": "script", "storage": "embedded"},
            "legacy": {"type": "font", "isEmbedded": False},
            "new": {"type": "future", "storage": "unrecognized"},
            "empty": {},
            "override": {"type": "audio"},
        }
        config = policy(default="forbidden", font="require-external",
                        other="require-external", audio="allow")
        report, _ = rive_policy.evaluate(manifest(assets=assets), config)
        self.assertEqual(report["errors"], 3)
        issues = report["groups"][0]["diagnostics"]
        self.assertEqual(sorted(d["type"] for d in issues), ["font", "other", "other"])
        self.assertTrue(all(d["storage"] == "unknown" for d in issues))
        report, _ = rive_policy.evaluate(manifest(assets=assets), policy(default="forbidden"))
        self.assertEqual(report["errors"], 4)

    def test_empty_inputs_and_assets(self):
        for meta in ({}, {"a": {"assets": []}, "b": {"assets": {}}}):
            report, current = rive_policy.evaluate({"riveMeta": meta}, policy(default="forbidden"))
            self.assertEqual(report["groups"], [])
            self.assertEqual(current, baseline())

    def test_only_proven_vm_paths_and_file_asset_ids_survive(self):
        unknown = {"kind": "unknown", "path": {"names": ["Incorrect", "field"]}}
        runs = [
            binding("Root", "Nested", "text", fontAssetId=2),
            binding("Nested", "text", fontAssetId=7, asset_id="42"),
            binding("NoModel"), binding("", "field"), binding("NoField", ""),
            binding("MissingId", "text", asset_id=None, fontAssetId=1),
            binding("Unresolved", "text", unresolved=["UNRESOLVED_VM_PATH"]),
            binding("Incomplete", "text", complete=False),
            {"assetId": 18, "sources": [unknown, {"kind": "vm"}, {"kind": "static"}]},
            {"fontAssetId": 23, "sources": binding("NoId", "text")["sources"]},
            binding("Знак", "数字", asset_id=0),
        ]
        runs[0]["sources"].append(binding("Another", "field")["sources"][0])
        data = manifest(textBindings=runs, complete=False)
        data["riveMeta"]["aU1"] = {"textBindings": [binding("Nested", "text")]}
        _, current = rive_policy.evaluate(data, policy())
        self.assertEqual(current, baseline(entry("Nested", file="aU1"), entry("Another", "field"),
                                           entry("Nested"), entry("Знак", "数字", "0")))

    def test_missing_and_added_by_full_identity(self):
        old = baseline(entry(), entry(file="removed"))
        data = manifest(textBindings=[binding("Root", "Model", "text", asset_id=43)])
        for missing in ("error", "warn", "off"):
            for added in ("allow", "warn", "off"):
                with self.subTest(missing=missing, added=added):
                    config = policy()
                    config["bindings"].update(onMissing=missing, onAdded=added)
                    result, _ = rive_policy.evaluate(data, config, old)
                    self.assertEqual(result["errors"], 2 if missing == "error" else 0)
                    self.assertEqual(result["warnings"], 2 * (missing == "warn") + (added == "warn"))
                    self.assertEqual(result["missingBindings"], [entry(file="removed"), entry()])
                    self.assertEqual(result["addedBindings"], [entry(asset_id="43")])
        config["bindings"]["baseline"] = "off"
        result, _ = rive_policy.evaluate(data, config, old)
        self.assertEqual(result["missingBindings"], [])
        self.assertEqual(result["addedBindings"], [])

    def test_grouping_and_per_binding_deduplication(self):
        issue = {"code": "PATH", "severity": "warning", "message": "unknown", "bindingIndex": 0}
        data = manifest(
            diagnostics=[issue, issue, {"code": "NOTE", "severity": "info", "message": "ok"}],
            textBindings=[{"unresolved": ["PATH", "STYLE"]}, {"unresolved": ["PATH"]}],
        )
        data["riveMeta"]["another"] = {
            "diagnostics": [dict(issue, severity="error")],
            "textBindings": [{"unresolved": ["PATH"]}],
        }
        for keys, sizes in [(["file", "code"], [1, 1, 2, 1]), (["code"], [1, 3, 1]),
                            (["file"], [1, 4]), (["code", "file"], [1, 1, 2, 1])]:
            config = policy()
            config["diagnostics"].update(groupBy=keys, examples=0)
            report, _ = rive_policy.evaluate(data, config)
            self.assertEqual((report["errors"], report["warnings"]), (1, 3))
            self.assertEqual([g["count"] for g in report["groups"]], sizes)
            for group in report["groups"]:
                self.assertEqual(group["examples"], [])
                self.assertEqual(len(group["diagnostics"]), group["count"])
                self.assertEqual(set(group) & {"file", "code"}, set(keys))


class PolicyCliTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.input = self.save("input.json", manifest(assets=[]))
        self.config = self.save("policy.json", policy())
        self.output = self.root / "report.json"
        self.snapshot = self.root / "baseline.json"

    def save(self, name, data):
        path = self.root / name
        path.write_text(json.dumps(data), encoding="utf-8")
        return path

    def cli(self, *args, status=0):
        result = subprocess.run([sys.executable, CLI, *args], cwd=self.root, timeout=10,
                                capture_output=True, encoding="utf-8")
        self.assertEqual(result.returncode, status, result.stderr + result.stdout)
        self.assertNotIn("Traceback", result.stderr)
        if status == 2:
            self.assertTrue(result.stderr)
            self.assertFalse(result.stdout)
        return result.stdout

    def test_generator_golden_and_canonical_example(self):
        original = GOLDEN.read_bytes()
        args = ["--manifest", GOLDEN, "--write-baseline", self.snapshot]
        first = self.cli(*args)
        saved = self.snapshot.read_bytes()
        self.assertEqual(self.cli(*args), first)
        self.assertEqual(self.snapshot.read_bytes(), saved)
        entries = json.loads(saved)["bindings"]
        self.assertIn(entry("Button", "State_1", "37631", "rewards"), entries)
        self.assertEqual(len(entries), 4)
        self.cli("--manifest", GOLDEN, "--policy", EXAMPLE, "--baseline", self.snapshot,
                 "--output", self.output, status=1)
        report = json.loads(self.output.read_bytes())
        self.assertGreater(report["errors"], 0)
        self.assertEqual(report["warnings"], 4)
        self.assertEqual(report["missingBindings"], [])
        self.assertEqual(GOLDEN.read_bytes(), original)

    def test_summary_without_destinations(self):
        stdout = self.cli("--manifest", self.input)
        text, compact = stdout.splitlines()
        self.assertIn("errors=0", text)
        self.assertEqual(json.loads(compact), {"errors": 0, "warnings": 0, "groups": []})
        self.assertFalse(self.output.exists() or self.snapshot.exists())

    def test_baseline_comparison_without_policy_and_no_approval_on_failure(self):
        saved = self.save("baseline.json", baseline(entry()))
        output = self.save("new.json", baseline(entry(file="keep")))
        before = output.read_bytes()
        self.cli("--manifest", self.input, "--baseline", saved, "--output", self.output,
                 "--write-baseline", output, status=1)
        report = json.loads(self.output.read_bytes())
        self.assertEqual(report["missingBindings"], [entry()])
        self.assertEqual(report["errors"], 1)
        self.assertEqual(output.read_bytes(), before)

    def test_compact_formats_and_full_deterministic_report(self):
        assets = {str(i): {"name": f"font-{i}", "type": "font", "storage": "embedded"}
                  for i in range(12)}
        config = policy(font="prefer-external")
        for fmt, limit in [("text", 0), ("json", 10), ("both", 1)]:
            config["diagnostics"].update(format=fmt, examples=limit)
            self.save("policy.json", config)
            self.save("input.json", manifest(assets=assets))
            args = ["--manifest", self.input, "--policy", self.config, "--output", self.output]
            stdout = self.cli(*args)
            full = self.output.read_bytes()
            self.save("input.json", manifest(assets=dict(reversed(list(assets.items())))))
            self.assertEqual(self.cli(*args), stdout)
            self.assertEqual(self.output.read_bytes(), full)
            report = json.loads(full)
            self.assertEqual(report["warnings"], 12)
            group, = report["groups"]
            self.assertEqual(len(group["diagnostics"]), 12)
            self.assertEqual(len(group["examples"]), limit)
            self.assertIn("sample", stdout)
            self.assertIn("12", stdout)
            if fmt == "json":
                summary = json.loads(stdout)
                self.assertNotIn("diagnostics", summary["groups"][0])
                self.assertEqual(len(summary["groups"][0]["examples"]), limit)
            else:
                self.assertFalse(stdout.startswith("{"))
                self.assertEqual("font-" in stdout, bool(limit))

    def test_malformed_documents_preserve_both_destinations(self):
        args = ["--manifest", self.input, "--policy", self.config,
                "--output", self.output, "--write-baseline", self.snapshot]
        for path in (self.output, self.snapshot):
            path.write_bytes(b"keep")
        for bad in ([], {}, dict(policy(), extra=1), dict(policy(), schemaVersion=True),
                    policy(texture="allow"), policy(audio="external"),
                    dict(policy(), bindings={"baseline": "off"}),
                    dict(policy(), bindings={"baseline": "approved", "onMissing": "ignore"}),
                    dict(policy(), diagnostics={"groupBy": ["file", "file"], "examples": 0}),
                    dict(policy(), diagnostics={"groupBy": ["file"], "examples": 1, "format": "xml"})):
            self.save("policy.json", bad)
            self.cli(*args, status=2)
        for limit in (-1, 11, False, "1"):
            config = policy()
            config["diagnostics"]["examples"] = limit
            self.save("policy.json", config)
            self.cli(*args, status=2)
        self.save("policy.json", policy())
        for bad in ({}, [], {"riveMeta": []}, {"riveMeta": {"file": None}},
                    dict(manifest(), schemaVersion=2), manifest(assets="invalid"),
                    manifest(assets=[None]), manifest(textBindings={}), manifest(diagnostics=[{}]),
                    manifest(textBindings=[{"sources": "vm"}])):
            self.save("input.json", bad)
            self.cli(*args, status=2)
        for raw in (b'{"riveMeta":', b'{"riveMeta":{},"riveMeta":{}}',
                    b'{"riveMeta":{},"other":NaN}'):
            self.input.write_bytes(raw)
            self.cli(*args, status=2)
        self.save("input.json", manifest(assets={}))
        for bad in (None, baseline(entry(), entry()), baseline(entry(asset_id=12)),
                    baseline(entry(model="")), baseline(dict(entry(), fontAssetId=1))):
            self.cli(*args, "--baseline", self.save("old.json", bad), status=2)
        self.cli("--manifest", "missing.json", status=2)
        self.cli("--policy", self.config, status=2)
        self.assertEqual(self.output.read_bytes(), b"keep")
        self.assertEqual(self.snapshot.read_bytes(), b"keep")

    def test_second_replace_failure_rolls_back_first(self):
        replace = Path.replace

        def fail_on_snapshot(temp, target):
            if target == self.snapshot:
                raise OSError("second replace failed")
            return replace(temp, target)

        self.snapshot.write_bytes(b"old baseline")
        for exists in (False, True):
            if exists:
                self.output.write_bytes(b"old report")
            files = set(self.root.iterdir())
            with patch.object(Path, "replace", fail_on_snapshot), self.assertRaises(OSError):
                rive_policy.publish([(self.output, {}), (self.snapshot, baseline())])
            self.assertEqual(set(self.root.iterdir()), files)
            self.assertEqual(self.snapshot.read_bytes(), b"old baseline")
            if exists:
                self.assertEqual(self.output.read_bytes(), b"old report")

    def test_symlink_loop_is_an_input_error(self):
        loop = self.root / "loop"
        loop.symlink_to(loop.name)
        self.cli("--manifest", self.input, "--output", loop, status=2)
        self.assertTrue(loop.is_symlink())

    def test_atomic_replacement_and_protected_paths(self):
        original = self.input.read_bytes()
        riv = self.root / "original.riv"
        riv.write_bytes(b"RIVE")
        for option, target in [("--output", self.input), ("--write-baseline", self.input),
                               ("--output", riv), ("--write-baseline", riv)]:
            self.cli("--manifest", self.input, option, target, status=2)
        self.assertEqual(self.input.read_bytes(), original)
        self.assertEqual(riv.read_bytes(), b"RIVE")
        for path in (self.snapshot, self.output):
            path.write_bytes(b"previous")
            os.link(path, path.with_suffix(".old"))
        args = ["--manifest", self.input, "--write-baseline", self.snapshot, "--output"]
        self.cli(*args, self.snapshot, status=2)
        self.cli(*args, self.root, status=2)
        self.assertEqual(self.snapshot.read_bytes(), b"previous")
        self.cli(*args, self.output)
        for path in (self.snapshot, self.output):
            self.assertEqual(path.with_suffix(".old").read_bytes(), b"previous")
            self.assertEqual(json.loads(path.read_bytes())["schemaVersion"], 1)


if __name__ == "__main__":
    unittest.main()
