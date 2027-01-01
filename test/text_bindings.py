"""CLI regression checks using samples and the pinned Rive runtime fixtures."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "rive-runtime/tests/unit_tests/assets"
SAMPLES = ROOT / "samples"
BINARY = ROOT / "build/out/release/rive_code_generator"


def cli(binary, output, inputs):
    command = [binary, "-t", ROOT / "templates/json_template.mustache", "-o", output]
    for path in inputs:
        command.extend(["-i", path])
    return command


def generate(binary, output, inputs):
    result = subprocess.run(cli(binary, output, inputs), timeout=30,
                            check=True, capture_output=True)
    return output.read_bytes(), result.stderr


def check(binary, work):
    # Replace an unnamed run's six bytes without changing its encoded length.
    raw = ' &Я"\n'
    unicode_file = work / "unicode.riv"
    sample = (SAMPLES / "text_runs.riv").read_bytes()
    unicode_file.write_bytes(sample.replace(b"hello ", raw.encode("utf-8")))

    # A DataBindContext targeting a text property on a nested artboard is
    # discarded by Rive. The synchronous import still reports success.
    skipped = work / "skipped.riv"
    nested = (SAMPLES / "nested_text.riv").read_bytes()
    first_host_end = bytes.fromhex("c5 01 01 00 5f 05 01")
    assert nested.count(first_host_end) == 1
    bad_bind = bytes.fromhex("bf 03 ca 04 8c 02 cc 04 02 00 01 00")
    # Emit more than a pipe buffer of warnings to exercise concurrent draining.
    dropped = 3000
    skipped.write_bytes(nested.replace(
        first_host_end, first_host_end[:4] + bad_bind * dropped + first_host_end[4:]))

    inputs = [
        ASSETS / "nested_artboard_cycle.riv",
        ASSETS / "data_bind_keyframes_test.riv",
        ASSETS / "relative_data_binding.riv",
        ASSETS / "script_string_converter_test.riv",
        ASSETS / "text_style_keyed_font.riv",
        ASSETS / "text_style_global_list.riv",
        ASSETS / "text_input_scroll.riv",
        ASSETS / "text_input_tray.riv",
        ASSETS / "text_variation_modifier_hug.riv",
        skipped,
        unicode_file,
        SAMPLES / "text_runs.riv",
        SAMPLES / "nested_text.riv",
        SAMPLES / "rewards.riv",
    ]
    output = work / "one.json"
    content, errors = generate(binary, output, inputs)
    assert content == generate(binary, work / "two.json", inputs)[0]
    manifest = json.loads(content)
    assert manifest["schemaVersion"] == 1
    meta = manifest["riveMeta"]
    assert len(meta) == len(inputs)
    assert errors.count(b"Failed to import object of type 447") == dropped
    assert not meta["skipped"]["complete"]
    assert all("IMPORT_INCOMPLETE" in b["unresolved"]
               for b in meta["skipped"]["textBindings"])

    text = meta["unicode"]
    assert text["complete"]
    assert {raw, " ", "Text run 2\n"} <= {b["text"] for b in text["textBindings"]}
    nested_runs = meta["nestedText"]["textBindings"]
    assert any(not b["runName"] and b["instancePath"] and
               not b["instancePath"][0]["name"] for b in nested_runs)
    assert any([h["id"] for h in b["instancePath"]] == [3, 1] for b in nested_runs)

    # Inter has the same ID in both files. Only one has embedded bytes.
    assert meta["textRuns"]["fontAssets"][0]["isEmbedded"]
    assert not meta["textRuns"]["externalFontAssets"]
    assert meta["nestedText"]["externalFontAssets"] == meta["nestedText"]["fontAssets"]
    for key in ("textRuns", "nestedText", "rewards"):
        fonts = {f["index"]: f for f in meta[key]["fontAssets"]}
        for binding in meta[key]["textBindings"]:
            font = fonts[binding["fontAssetId"]]
            assert str(binding["assetId"]) == font["assetId"]
            assert binding["fontName"] == font["name"]

    # Change only a binding, keeping all input and template hashes intact.
    verify = [*cli(binary, output, inputs), "--check"]
    subprocess.run(verify, timeout=30, check=True, capture_output=True)
    edited = content.replace(b'"fontName":"Inter"', b'"fontName":"Other"', 1)
    assert edited != content
    output.write_bytes(edited)
    stale = subprocess.run(verify, timeout=30, capture_output=True)
    assert stale.returncode == 1 and b"out of date" in stale.stderr
    assert output.read_bytes() == edited

    cycle = meta["nestedArtboardCycle"]
    assert not cycle["complete"] and cycle["diagnostics"]
    assert not meta["textStyleGlobalList"]["complete"]
    assert any(d["code"] == "DYNAMIC_LIST"
               for d in meta["textStyleGlobalList"]["diagnostics"])
    font = meta["textStyleKeyedFont"]["textBindings"][0]
    assert not font["complete"] and "DYNAMIC_STYLE" in font["unresolved"]

    for key in ("textInputScroll", "textInputTray"):
        assert not meta[key]["complete"]
        assert any(d["code"] == "UNSUPPORTED_TEXT_INPUT" and "objectId" in d
                   for d in meta[key]["diagnostics"])
    # A separate editable input does not affect the analyzed static runs.
    assert all(b["complete"] for b in meta["textInputTray"]["textBindings"])
    modified = meta["textVariationModifierHug"]
    assert not modified["complete"]
    assert any(d["code"] == "TEXT_VARIATION_MODIFIER" and d["bindingIndex"] == 0
               for d in modified["diagnostics"])
    run = modified["textBindings"][0]
    assert not run["complete"] and "TEXT_VARIATION_MODIFIER" in run["unresolved"]

    keyed = meta["dataBindKeyframesTest"]["textBindings"][0]
    assert "BOUND_KEYFRAME" in keyed["unresolved"]
    assert any(s["kind"] == "keyed" and s["values"] == ["keyframe-text", "keyframe-text-end"]
               for s in keyed["sources"])
    relative = meta["relativeDataBinding"]["textBindings"][0]
    assert "RELATIVE_VM_PATH" in relative["unresolved"]
    assert relative["sources"][0]["kind"] == "unknown"
    assert relative["sources"][0]["path"]["mode"] == "relative"
    scripted = meta["scriptStringConverterTest"]["textBindings"]
    assert any({s["kind"] for s in b["sources"]} == {"vm", "script"}
               and not b["complete"] for b in scripted)


if __name__ == "__main__":
    output = ROOT / "test/output"
    output.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as directory:
        check(Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else BINARY, Path(directory))
    print("Text binding checks passed")
