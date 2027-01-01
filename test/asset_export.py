"""Asset inventory and byte-for-byte export through the public CLI."""

from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "rive-runtime/tests/unit_tests/assets"
TEMPLATE = ROOT / "templates/json_template.mustache"
EMBEDDED = ROOT / "samples/text_runs.riv"
REFERENCE = ROOT / "samples/nested_text.riv"
INTER = EMBEDDED.read_bytes()[100:100 + 35388]
BINARY = ROOT / "build/out/release/rive_code_generator"


def images(payloads):
    # Minimal RIVE 7.6. ImageAsset (105), name (203), FileAssetContents
    # (106), bytes (212). Short lengths each fit in one varint byte.
    data = b"RIVE\x07\x06\0\0\x17\0"
    name = b"/C:\\..\\../volumePNG.png"
    for payload in payloads:
        data += b"\x69\xcb\x01" + bytes([len(name)]) + name + b"\0"
        data += b"\x6a\xd4\x01" + bytes([len(payload)]) + payload + b"\0"
    return data + b"\x01\0"


class AssetExport(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)
        self.output = self.work / "manifest.json"
        self.export = self.work / "export"

    def generate(self, *inputs, export=True, check=False, fail=False, **kwargs):
        command = [BINARY, "-o", self.output, "-t", TEMPLATE, "--input-root", ROOT]
        for path in inputs:
            command.extend(["-i", path])
        if export:
            command.extend(["--export-assets", self.export])
        if check:
            command.append("--check")
        result = subprocess.run(command, timeout=30, capture_output=True, **kwargs)
        self.assertEqual(result.returncode, int(fail), result.stderr.decode())
        if fail:
            return result.stderr
        manifest = json.loads(self.output.read_bytes())
        self.assertEqual(manifest["templateSha256"], sha256(TEMPLATE.read_bytes()).hexdigest())
        for item in manifest["inputs"]:
            self.assertEqual(item["sha256"], sha256((ROOT / item["path"]).read_bytes()).hexdigest())
        return manifest["riveMeta"]

    def test_inventory(self):
        meta = self.generate(EMBEDDED, REFERENCE, export=False)
        for key, embedded in (("textRuns", True), ("nestedText", False)):
            entry = meta[key]
            font = entry["assets"]["inter"]
            expected = dict(index=0, storage="embedded" if embedded else "reference",
                            isEmbedded=embedded, size=len(INTER) if embedded else None,
                            format="ttf" if embedded else None, externalizable=True)
            for asset in [font, *entry["fontAssets"], *entry["externalFontAssets"]]:
                self.assertLessEqual(expected.items(), asset.items())
                self.assertNotIn("exportedPath", asset)
        self.generate(REFERENCE, EMBEDDED, export=False, check=True)
        self.assertFalse(self.export.exists())

    def test_export_inter_and_skip_reference(self):
        meta = self.generate(EMBEDDED, REFERENCE)
        path = "textRuns/0-Inter-594377.ttf"
        self.assertEqual(meta["textRuns"]["assets"]["inter"]["exportedPath"], path)
        self.assertEqual(meta["textRuns"]["fontAssets"][0]["exportedPath"], path)
        self.assertNotIn("exportedPath", meta["nestedText"]["assets"]["inter"])
        self.assertNotIn("exportedPath", meta["nestedText"]["externalFontAssets"][0])
        self.assertEqual((self.export / path).read_bytes(), INTER)
        self.assertEqual([p for p in self.export.rglob("*") if p.is_file()], [self.export / path])

    def test_formats_paths_and_key_collisions(self):
        payloads = {"webp": b"RIFF\x04\0\0\0WEBP", "jpeg": b"\xff\xd8\xff\xe0",
                    "png": b"\x89PNG\r\n\x1a\n", "otf": b"OTTO",
                    "ogg": b"OggS", "mp3": b"ID3", "flac": b"fLaC", "unknown": b"R"}
        inputs = [self.work / name for name in ("a-b.riv", "a_b.riv")]
        for path in inputs:
            path.write_bytes(images(payloads.values()))
        meta = self.generate(*inputs)
        self.assertEqual(list(meta), ["aB", "aBU1"])
        for key, entry in meta.items():
            assets = sorted(entry["imageAssets"], key=lambda a: a["index"])
            self.assertEqual([a["format"] for a in assets], list(payloads))
            for index, asset in enumerate(assets):
                path = asset["exportedPath"]
                extension = "bin" if asset["format"] == "unknown" else asset["format"]
                self.assertRegex(path, rf"^{key}/{index}-[a-zA-Z0-9_-]+\.{extension}$")
                self.assertTrue(asset["externalizable"])
                self.assertEqual((self.export / path).read_bytes(), payloads[asset["format"]])
        original = self.output.read_bytes()
        self.export = self.work / "reverse"
        self.generate(*reversed(inputs))
        self.assertEqual(self.output.read_bytes(), original)

    def test_many_staged_files_in_one_directory(self):
        # A single _wmktemp_s pattern runs out of names at 26 files on Windows.
        source = self.work / "batch.riv"
        payloads = [bytes([index]) for index in range(64)]
        source.write_bytes(images(payloads))
        assets = self.generate(source)["batch"]["imageAssets"]
        self.assertEqual(len(assets), len(payloads))
        self.assertEqual(len(list((self.export / "batch").iterdir())), len(payloads))
        for asset in assets:
            path = self.export / asset["exportedPath"]
            self.assertEqual(path.read_bytes(), payloads[asset["index"]])

    def test_runtime_assets(self):
        files = [FIXTURES / name for name in ("data_bind_blob_test.riv",
                 "luau_shader_signed.riv", "animascript_audio_owner.riv")]
        meta = self.generate(*files)
        cases = [
            ("dataBindBlobTest", "blob", "unknown", True, files[0], 881352, 4948),
            ("dataBindBlobTest", "script", "lua-bytecode", False, files[0], 876785, 4522),
            ("luauShaderSigned", "shader", "rstb", False, files[1], 1989, 3897),
            ("animascriptAudioOwner", "audio", "wav", True, files[2], 58, 38796),
        ]
        for key, kind, fmt, external, source, start, size in cases:
            asset, = [a for a in meta[key]["assets"].values() if a.get("size") == size]
            self.assertEqual((asset["type"], asset["format"], asset["externalizable"]),
                             (kind, fmt, external))
            self.assertEqual((self.export / asset["exportedPath"]).read_bytes(),
                             source.read_bytes()[start:start + size])
        for file in meta.values():
            for asset in file["assets"].values():
                if asset["type"] in ("script", "shader"):
                    self.assertFalse(asset["externalizable"])

    def test_check_is_read_only(self):
        self.output.write_bytes(b"old")
        errors = self.generate(EMBEDDED, check=True, fail=True)
        self.assertIn(b"--check", errors)
        self.assertIn(b"--export-assets", errors)
        self.assertEqual(self.output.read_bytes(), b"old")
        self.assertFalse(self.export.exists())

    def test_no_overwrites_or_partial_exports(self):
        self.output.write_bytes(b"old")
        target = self.export / "textRuns/0-Inter-594377.ttf"
        target.parent.mkdir(parents=True)
        target.write_bytes(b"existing")
        self.generate(ROOT / "samples/rewards.riv", EMBEDDED, fail=True)
        self.assertEqual(target.read_bytes(), b"existing")
        self.assertEqual(self.output.read_bytes(), b"old")
        self.assertEqual(sorted(self.export.rglob("*")), [target.parent, target])
        self.export = self.work / "new"
        self.output = self.export / "textRuns/0-Inter-594377.ttf"
        self.generate(EMBEDDED, fail=True)
        self.assertFalse(self.export.exists())
        self.output = self.work / "input.riv"
        self.output.write_bytes(EMBEDDED.read_bytes())
        self.generate(self.output, fail=True)
        self.assertEqual(self.output.read_bytes(), EMBEDDED.read_bytes())
        self.assertFalse(self.export.exists())

    def test_symlinks(self):
        outside = self.work / "outside"
        outside.mkdir()
        self.export.symlink_to(outside, target_is_directory=True)
        self.generate(EMBEDDED, fail=True)
        self.export.unlink()
        self.export.mkdir()
        (self.export / "textRuns").symlink_to(outside, target_is_directory=True)
        self.generate(EMBEDDED, fail=True)
        self.assertEqual(list(outside.iterdir()), [])
        self.assertFalse(self.output.exists())

    @unittest.skipIf(sys.platform == "win32", "requires POSIX file size limits")
    def test_failed_write_rolls_back(self):
        import resource

        self.output.write_bytes(b"old")
        small = self.work / "a.riv"
        small.write_bytes(images([b"abc"]))
        # Fail after a small asset, then after all assets on the JSON write.
        for inputs in ((small, EMBEDDED), (small,)):
            self.generate(*inputs, fail=True, preexec_fn=lambda: resource.setrlimit(
                resource.RLIMIT_FSIZE, (1024, 1024)))
            self.assertEqual(self.output.read_bytes(), b"old")
            self.assertEqual(set(self.work.iterdir()), {small, self.output})


if __name__ == "__main__":
    if len(sys.argv) > 1:
        BINARY = Path(sys.argv.pop(1)).resolve()
    unittest.main()
