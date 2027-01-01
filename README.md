<h1 align="center">
  <a href="https://github.com/rive-app/rive-code-generator-wip">
    Rive Code Generator
  </a>
</h1>

<p align="center">
  <strong>Simplify Rive integration at runtime:</strong><br>
  Generate type-safe wrappers for Rive files.
</p>

<p align="center">
  <a href="https://github.com/rive-app/rive-code-generator-wip/blob/main/LICENSE">
    <img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="Rive Code Generator is released under the MIT license." />
  </a>
  <a href="https://github.com/rive-app/rive-code-generator-wip/actions">
    <img src="https://github.com/rive-app/rive-code-generator-wip/actions/workflows/build_rive_code_generator.yaml/badge.svg" alt="Current GitHub Actions build status." />
  </a>
  <a href="https://github.com/rive-app/rive-code-generator-wip/releases">
    <img src="https://img.shields.io/github/v/release/rive-app/rive-code-generator-wip" alt="Latest GitHub release." />
  </a>
  <a href="./CONTRIBUTING.MD">
    <img src="https://img.shields.io/badge/PRs-welcome-brightgreen.svg" alt="PRs welcome!" />
  </a>
</p>

<h3 align="center">
  <a href="#releases">Releases</a>
  <span> · </span>
  <a href="#build-from-source">Build from Source</a>
  <span> · </span>
  <a href="#usage">Usage</a>
  <span> · </span>
  <a href="#custom-templates">Custom Templates</a>
  <span> · </span>
  <a href="#contribute">Contribute</a>
  <span> · </span>
  <a href="#license">License</a>
</h3>

This tool parses Rive (`.riv`) files and extracts component names, artboards, state machine inputs, and other components in a human-readable format. Key features include:

- Creating type-safe wrappers for `.riv` files (e.g., static helper classes)
- Generating JSON representations of `.riv` files
- Diffing `.riv` files for version control purposes
- Generating complete code components

The tool uses [Mustache](https://mustache.github.io/) templating for flexible output generation.

:warning: Note that this tool is still experimental and untested. Feedback and contributions are appreciated.

## Releases

See the [release workflow](.github/workflows/release_workflow.yaml) for release details.

The latest release can be downloaded from the [Releases](https://github.com/rive-app/rive-code-generator-wip/releases) page.

## Build from Source

Run these commands from the repository root to match the CI and Docker builds.
The `--with_rive_scripting` flag enables Luau support and requires the complete
`rive-runtime/decoders/` directory, including its headers and sources.

```sh
git submodule update --init --recursive
(cd build && ./build.sh release --with_rive_scripting)
(cd build && ./build.sh debug --with_rive_scripting)
```

The binaries are `build/out/release/rive_code_generator` and
`build/out/debug/rive_code_generator`. See [CONTRIBUTING.MD](CONTRIBUTING.MD)
for prerequisites, instructions for existing checkouts and tests.

`./build-linux.sh` exports `build/out/release-linux/rive_code_generator` from
an Alpine build. This artifact is dynamically linked against musl and the C++
runtime. Run it in Alpine with `libstdc++` installed; use the native release
binary above on the Linux distribution that built it.

## Usage

Pass a Rive file or directory to `-i` and an output file path to `-o`.
This example generates Dart wrappers for the rating sample.

```sh
./build/out/release/rive_code_generator -i samples/rating.riv -o examples/generated/rating.dart -l dart
```

Repeat `-i` to combine files and directories. Each directory contributes its
immediate `.riv` files. The generator sorts all inputs together by the bytes of
their absolute, lexically normalized paths with `/` separators. This removes
`.` and collapses `..` for sorting without resolving symlinks or folding case.
The original path breaks ties. Repeated inputs are kept, and `riv_name` uses
the original filename stem.

On Linux and macOS the generator imports every input and renders the entire
template before writing a temporary file beside the destination. It replaces
the destination by renaming the completed file. An import, template or write
error leaves the previous output intact. Use a regular output file, as the
generator rejects symlinks and special files. An unreadable `-t` path is an error.

## Custom Templates

Use `-t` to select a Mustache template. The [`templates`](./templates)
directory contains examples for JSON, Dart and TypeScript.

### Reproducible JSON and CI checks

From the repository root, generate a JSON manifest for the samples.
In CI, repeat the command with `--check` to verify the saved file.

```sh
generator=./build/out/release/rive_code_generator
"$generator" -i samples/ --input-root . -t templates/json_template.mustache -o examples/generated/rive_all.json
"$generator" -i samples/ --input-root . -t templates/json_template.mustache -o examples/generated/rive_all.json --check
```

`--check` renders in memory and compares the exact bytes, including final
newlines. It returns 0 for a match and 1 for a missing, unreadable or stale
output. It never writes the output, creates its parent directory or uses
temporary files. Run the command without `--check` to regenerate the output.
An unreadable `-t` file, a malformed template or an import failure also fails
the command.

The bundled JSON template keeps `runtimeVersion` and `riveMeta`. Schema 1
adds the following top-level fields.

| Field | Value |
| --- | --- |
| `schemaVersion` | Integer `1` |
| `generatorVersion` | Version from `VERSION` at build time |
| `runtimeCommit` | Runtime Git revision at build time. Source archives use the pin in `build/premake5_code_generator.lua` |
| `scripting` | Boolean indicating a build with `--with_rive_scripting` |
| `language` | Normalized `--language` setting, `dart` by default |
| `templateSha256` | Lowercase SHA-256 of the template bytes, including comments and whitespace |
| `inputs` | Sorted array of objects with a relative `path`, a unique `key` in `riveMeta` and lowercase `sha256` of the imported file bytes |

`--input-root` defaults to the current working directory. It sets the base
for paths in the manifest. Relative CLI arguments still resolve from the
working directory. Use the same project root on each machine. Input paths
use `/` separators and lexical normalization, retaining symlink names and
allowing `..` for files outside the root. The manifest uses the same input
order as every other template. Changing the root only changes the paths.
The manifest contains no timestamps or absolute checkout paths. The CLI
rejects invalid UTF-8 paths before replacing the output.

Look up each input with `riveMeta[input.key]`. The key starts with the
camelCase file stem. In sorted input order, each collision takes the first
available suffix `U1`, `U2`, and so on. For example, `a-b.riv` and
`a_b.riv` get `aB` and `aBU1`. Repeated inputs also get separate keys.
Use `input.path` for the original filename.

For `-i directory`, every run scans the directory's immediate `.riv` files.
The rendered `inputs` list lets the byte comparison detect additions,
deletions and renames, even when the metadata would otherwise be identical.
An explicit list of `-i file.riv` arguments covers only the supplied files.
A change to that list can make the saved manifest stale, but the generator
cannot tell whether an omitted file was deleted or intentionally excluded.
Use a directory to track its membership.

`--check` also works with Dart, TypeScript and custom templates. It can
detect only what changes the rendered bytes. Include the manifest fields
below in a custom template to track changes to the corresponding inputs
or settings.

### Asset inventory and export

The [asset inventory schema](./templates/asset_inventory.schema.json) covers
the JSON `assets` map and all four font and image arrays. Each entry has the
original zero-based `index`, even when the template sorts or filters entries.
The map adds a suffix to duplicate names. The arrays retain original names.

| Field | Meaning |
| --- | --- |
| `storage` | `embedded` for nonempty bytes observed by the loader, `reference` for an empty callback, `unknown` if no callback was observed |
| `isEmbedded` | True exactly when `storage` is `embedded` |
| `size` | Number of embedded bytes, otherwise `null` |
| `format` | Format detected from embedded bytes, `unknown` for an unrecognized signature, `null` without bytes |
| `externalizable` | True for image, font, audio and blob. A blob requires an application adapter. Script, shader, manifest and unknown types return false |
| `exportedPath` | Present only for an exported asset, relative to the export directory with `/` separators |

Use a fresh export directory for each run. This example writes
`examples/generated/assets/textRuns/0-Inter-594377.ttf`. The external Inter
in `nested_text.riv` has no file to export.

```sh
./build/out/release/rive_code_generator -i samples/text_runs.riv -i samples/nested_text.riv \
  -t templates/json_template.mustache -o examples/generated/inventory.json \
  --export-assets examples/generated/assets
```

Paths follow `<input key>/<index>-<sanitized unique name>.<extension>`.
The generator replaces characters outside ASCII letters, digits, `-` and
`_` in the filename stem with `_` and limits the stem to 180 bytes.
`uniqueFilename` retains the runtime's original extension. For example,
an image named `volumePNG-7404031.png` with a WebP signature exports as
`6-volumePNG-7404031.webp` when its slot is 6.

Detected formats include `png`, `jpeg`, `webp`, `ttf`, `otf`, `wav`, `mp3`,
`ogg`, `flac`, `lua-bytecode` (`.luac`), `wasm` and `rstb`. Unknown bytes
use `.bin`. Scripts are for inspection only. For wrapped Luau, `.luac`
contains the original Rive header, any signature and the bytecode. A raw
Lua bytecode reader cannot load that file directly.
The pinned runtime handles its internal manifest
outside the asset table and loader, so it has no exportable slot.

Export keeps the input intact. To switch storage, export the Rive file
as Referenced in the editor and provide a loader in the application.
The CLI never fetches references or verifies the application's loader.

The CLI stages all writes before publishing assets using hard links and
renaming the rendered output last. Existing asset paths and symlinks at
the export root or an input key cause an error. On a write or publication
error the CLI rolls back new files and keeps the previous output. Use a
local filesystem with hard-link support and a trusted destination. Readers
can see assets before the final rename, and a crash can interrupt cleanup.
`--check` rejects `--export-assets`. For read-only CI comparisons, generate
and check a separate inventory without export paths.

### Typed assets and ViewModel fields

The JSON and TypeScript templates keep the existing `assets` map and add four
arrays per file. `fontAssets` and `imageAssets` include all fonts and images.
`externalFontAssets` and `externalImageAssets` contain only resources without
embedded bytes, including locally supplied resources with no CDN UUID.

Each entry preserves the original `name`, `type`, string `assetId`,
`uniqueFilename`, `isEmbedded`, `width` and `height`. Dimensions are zero for
fonts. Use the file and `assetId` to distinguish resources with the same name.
`index` records the zero-based slot in the original file before sorting and
filtering. For example, a text run's `fontAssetId` refers to this slot.

Generate declarations for a Vue project with `vue` and `colord` installed.

```sh
./build/out/release/rive_code_generator -i samples/file_assets.riv \
  -i samples/text_runs.riv -i samples/rewards.riv \
  -t templates/ts_template.mustache -o examples/generated/rive-meta.d.ts
```

Include the generated file in the TypeScript project. The global helpers use
the keys of `VueRiveFilesMeta` and the original ViewModel names. Each file
key defaults to the filename with its `.riv` extension.

```ts
type Assets = 'file_assets.riv';
const font: VueRiveExternalFont<Assets> = 'Inter';
const image: VueRiveExternalImage<Assets> = 'custom_image';
type EmbeddedOnly = VueRiveExternalFont<'text_runs.riv'>; // never
type ButtonText = VueRiveStringField<'rewards.riv', 'Button'>; // 'Item_Text' | 'State_1'
```

The external asset types select names from the corresponding arrays in
`VueRiveFilesMeta`. An empty array yields `never`. For ViewModel properties,
`assetFont` and `assetImage` use the file's `fontAssets` and `imageAssets`
entry types, respectively, with `null` for an unset reference. These types
describe file metadata. The template uses `unknown` for `assetBlob`,
`artboard`, `none` and unrecognized property types.

`VueRiveStringField<F, M>` selects only properties declared as strings in
Rive. It excludes both named and unnamed enums, even when their TypeScript
values are strings. For example, `VueRiveStringField<'db_generator.riv', 'Pet'>`
is just `'name'`. The existing `VueRive.ViewModel.string()` method still
accepts string-valued enums such as `pet_type`.

#### File names and namespaces

The generator assigns the JSON key, TypeScript file key and TypeScript
namespace independently in sorted input order. For each name already in
use, it appends the first available suffix `U1`, `U2`, and so on to the
corresponding stem. This also applies to repeated inputs and names that
already contain a suffix.

| Input path | JSON `inputs[].key` | `VueRiveFilesMeta` key | TypeScript namespace |
| --- | --- | --- | --- |
| `a-b.riv` | `aB` | `a-b.riv` | `ABRiveFile` |
| `a_b.riv` | `aBU1` | `a_b.riv` | `ABU1RiveFile` |
| `first/rating.riv` | `rating` | `rating.riv` | `RatingRiveFile` |
| `second/rating.riv` | `ratingU1` | `ratingU1.riv` | `RatingU1RiveFile` |

If any of these names collide, every file entry in the generated declarations
includes a `metaKey` literal. For the same set of inputs,
`VueRiveFilesMeta['a_b.riv']['metaKey']` is `'aBU1'`, the key of the matching
`riveMeta` entry. Use `inputs[].path` to recover the original path. With no
collisions, the declarations omit `metaKey` to preserve the existing output.

#### Type checks

With TypeScript and the two libraries available, check the example from the
repository root.

```sh
tsc --strict --noEmit --target es2022 --module esnext --moduleResolution bundler \
  examples/generated/rive-meta.d.ts test/typed_assets.ts
```

For the property type checks, include the pinned runtime fixtures.

```sh
fixtures=rive-runtime/tests/unit_tests/assets
./build/out/release/rive_code_generator -i samples/ \
  -i "$fixtures/data_bind_font_test.riv" -i "$fixtures/data_bind_blob_test.riv" \
  -i "$fixtures/data_binding_artboards_test.riv" -i "$fixtures/data_binding_images_test.riv" \
  -t templates/ts_template.mustache -o examples/generated/rive-meta.d.ts
tsc --strict --noEmit --target es2022 --module esnext --moduleResolution bundler \
  examples/generated/rive-meta.d.ts test/typed_assets.ts test/property_types.ts
```

To include the strict declaration checks and `test/file_collisions.ts` in
the full test run, set `TSC` to the compiler command or its absolute path.
The runner always checks the generated names and reversed input order.

```sh
(cd test && TSC=tsc ./test.sh)
```

### Text and font bindings in JSON

The [JSON template](./templates/json_template.mustache) adds `textBindings`,
`complete` and `diagnostics` to each `riveMeta` file entry. The
[text binding schema](./templates/text_bindings.schema.json) describes these
fields independently of the manifest's top-level `schemaVersion`. The
manifest stays at version 1. `--check` compares the bindings and diagnostics
along with all other rendered bytes. The existing named text lists and
Dart and TypeScript templates retain their previous output.

Each artboard is a root. A run appears once per occurrence, including unnamed
runs and hosts. Identify it by the root `artboardIndex`, the sequence of
`instancePath[].id` values and `runId`. Each host ID belongs to its parent,
and its `artboardIndex` identifies the child definition. All indexes are
zero-based and local to the original file revision. `text` retains whitespace
and UTF-8 before VM updates and conversion.

- `styleId` references the authored style. `fontAssetId` indexes the original
  Rive asset table before sorting. `assetId` is the numeric FileAsset ID
  (the legacy asset table stores this as a string). `fontName` preserves
  the original asset name. Match `fontAssetId` to `fontAssets[].index` and
  use that entry's `isEmbedded` flag. The array may be sorted.
- `axes` holds authored coordinates such as `{"tag":"wght","value":600}`.
  `weight` needs a decoded font. `textDirection` is null because direction
  depends on shaping the actual text.
- `sources` may contain multiple entries. `vm` records the absolute path IDs
  and original names, flow and converter. A nested host's `vmPath` selects
  its child VM context. A `toSource` bind only writes back to the VM.
  `keyed` includes the animation index and authored string values.
  `script` identifies a scripted converter on the binding. Uncertain
  origins are `unknown`. `static` indicates an authored literal with no
  incoming writer found in the analyzed graph.
- `complete` describes the static analysis of links. Applications can
  still supply new strings or fonts. Inspect each binding's `unresolved`
  codes and the file's `diagnostics`. A diagnostic can refer to a zero-based
  `bindingIndex` or to an artboard/object without a known run. Relative
  and global VM paths, runtime lists, dynamic style changes, script effects,
  import warnings, missing references, cycles and nesting beyond 64 hosts
  can leave the graph incomplete. Retain external text declarations in
  those cases.
- `UNSUPPORTED_TEXT_INPUT` marks a file incomplete when an editable input
  falls outside the text run analysis. `TEXT_VARIATION_MODIFIER` marks
  affected runs incomplete because a modifier can change font axes within
  the run. The exported axes describe the underlying style.

To run focused checks after building with scripting, use
`python3 test/text_bindings.py`. The checks use the Python standard library
and fixtures from the pinned runtime checkout.

### Asset policy and binding baseline

Run [rive_policy.py](./tools/rive_policy.py) with Python 3 on the full
[`templates/json_template.mustache`](./templates/json_template.mustache)
output before any application-specific filtering. Each file in `riveMeta`
must contain both `assets` and `textBindings`. Empty collections are valid.
Every declared input key must have a matching file in `riveMeta`. When
present, `fontAssets` and `imageAssets` must match the corresponding counts
in `assets`. Those arrays alone omit other asset types. A compact manifest
without the full inventory or binding sources fails with exit code 2.
The tool uses the standard library and leaves the manifest and Rive files
untouched. Run the generator's `--check` separately to verify freshness.

Record a snapshot from a known good manifest. Review the bindings before
using that snapshot as the approved baseline in CI.

```sh
manifest=examples/generated/rive_all.json
python3 tools/rive_policy.py --manifest "$manifest" --write-baseline bindings.json
python3 tools/rive_policy.py --manifest "$manifest" --baseline bindings.json \
  --policy examples/asset-policy.json --output examples/generated/diagnostics.json
```

The [example policy](./examples/asset-policy.json) requires external images,
fonts, audio and blobs. It allows scripts. Running [asset export](#asset-inventory-and-export)
leaves `storage` unchanged, so an exported copy still counts as embedded.
Expect failures for samples with embedded fonts or older manifests without
`storage`. Without a policy all asset types are allowed.
The [policy schema](./schemas/asset-policy.schema.json) accepts `default`
and overrides for `image`, `font`, `audio`, `blob`, `script`, `shader`,
`manifest` and `other`. Scripts default to `allow` even with a stricter
`default`. The tool checks each file's `assets` map or array once. Missing or
unrecognized types use `other`. Only `reference` and `embedded` are known
storage values. The tool treats all other values as `unknown`, including
legacy entries with only `isEmbedded`. Applications verify external files
and loader support separately.

| Mode | Result |
| --- | --- |
| `allow` | Accept any storage |
| `prefer-external` | Warn on `embedded` |
| `require-external` | Fail on `embedded` or `unknown` |
| `forbidden` | Fail for each asset of this type |

The [baseline](./schemas/binding-baseline.schema.json) contains sorted,
unique tuples of the `riveMeta` file key, model, field and string `assetId`.
Each run must provide `sources`, `complete`, `unresolved` and `assetId`.
Only complete text bindings with a known `assetId`, no unresolved codes and
a `vm` source with `flow: "toTarget"` and at least two names qualify.
Changing the only such source to `toSource` or `twoWay` makes the approved
tuple missing. The last two `path.names` give the model and field.
A change to the font slot alone has no effect.
Duplicate entries in a supplied baseline are invalid.

`--baseline` enables comparison unless `bindings.baseline` is `off`.
Missing tuples default to `onMissing: "error"`. Use `warn` or `off` to
relax that rule. Added tuples default to `onAdded: "allow"`. Use `warn`
to flag additions or `off` to silence them. The full report retains both
differences whenever comparison is enabled.

Set `diagnostics.groupBy` to an ordered list of `file`, `code` or both.
`examples` limits each summary group to 0–10 examples. A file diagnostic
and an unresolved code for the same binding index count once per file and
code. The stdout summary uses `text` or `json`. The default `both` prints
text and sends JSON to `--output` when supplied, otherwise it appends a
compact JSON line to stdout. In every format `--output` saves the full
`groups` with all `diagnostics`, `missingBindings`, `addedBindings`,
`errors` and `warnings`.

Exit code 0 means the checks passed, possibly with warnings. Code 1 means
the report contains errors. The report is still written, but
`--write-baseline` only publishes a snapshot on success. Invalid inputs,
configuration, stdout and file errors return 2. The CLI writes and flushes
the summary before staging files for atomic replacement. A broken pipe or
encoding error leaves both destinations untouched. Check the exit code
to confirm publication. Run `python3 test/asset_policy.py` without a C++
build to check the policy tool in isolation.

### Template Syntax

The tool uses [Mustache](https://mustache.github.io/) templating. Please refer to the [Mustache documentation](https://mustache.github.io/) for syntax details.

The JSON and TypeScript templates start with `{{! escape=json }}` on its own
line. This selects JSON string escaping for double-braced values, preserving
UTF-8 and escaping quotes, backslashes and control characters. Other templates
keep Mustache's default HTML escaping. Triple braces insert raw values in
either mode. Use `{{text_value_run_default}}` in JSON mode to escape text once.

An empty name stays empty in the original metadata. Its case-converted
identifier falls back to `X`, with a suffix where names must be unique.
Text run keys are checked for duplicates after conversion to camelCase.
For example, `ChipValue` and `chipValue` become `chipvalue` and `chipvalueU1`.

Top-level variables include `{{schema_version}}`, `{{generator_version}}`,
`{{runtime_major_version}}`, `{{runtime_minor_version}}`, `{{runtime_commit}}`,
`{{language}}`, `{{template_sha256}}` and `{{generated_file_name}}`
(`rive_generated`). Use the boolean section `{{#scripting}}…{{/scripting}}`
and its inverse `{{^scripting}}…{{/scripting}}` for the scripting flag.
The boolean section `{{#has_file_collisions}}…{{/has_file_collisions}}`
is active when any input needs a suffix for its JSON key, TypeScript file
key or namespace.

For each Rive file `{{#riv_files}}`, the following variables are available:

- `{{{riv_path}}}` gives the normalized relative path without HTML escaping.
- `{{{riv_path_json}}}` gives the JSON-escaped path without surrounding quotes.
- `{{riv_sha256}}` gives the SHA-256 of the imported bytes.
- `{{riv_meta_key}}` gives the unique key shared by `inputs` and `riveMeta`.
- `{{riv_ts_file_key}}` gives the unique TypeScript file key including `.riv`.
- `{{riv_ts_namespace}}` gives the unique TypeScript namespace including `RiveFile`.
- `{{riv_name}}` gives the original filename stem without `.riv`.
- `{{riv_pascal_case}}`: The Rive file name in PascalCase
- `{{riv_camel_case}}`: The Rive file name in camelCase
- `{{riv_snake_case}}`: The Rive file name in snake_case
- `{{riv_kebab_case}}`: The Rive file name in kebab-case
- `{{{text_bindings_json}}}` inserts the JSON array of text bindings verbatim.
- `{{{text_bindings_diagnostics_json}}}` inserts the JSON array of diagnostics.
- `{{#text_bindings_complete}}…{{/text_bindings_complete}}` selects files with a complete text binding analysis.

- `{{assets}}` lists all assets in the Rive file, including audio and other types.
- `{{font_assets}}` and `{{image_assets}}` list all assets of each type.
- `{{external_font_assets}}` and `{{external_image_assets}}` list only external assets of each type.
- `{{#typed_asset_groups}}` iterates the four typed lists, including empty ones.
  Each group provides `{{asset_group_name}}` (the camelCase array name),
  `{{#group_assets}}` (its entries) and `{{last}}` (the final group).
- Each asset list exposes the following fields per entry.

  - `{{asset_name}}` keeps the legacy name with a suffix for duplicates.
  - `{{asset_original_name}}` preserves the name stored in the file, including duplicates.
  - `{{asset_index}}` identifies the original zero-based slot in the file.
  - `{{{asset_name_sanitized}}}`, `{{{asset_original_name_sanitized}}}` and
    `{{{asset_unique_filename_sanitized}}}` escape the corresponding values for
    double-quoted JSON and TypeScript strings. Use triple braces to avoid HTML escaping.
  - `{{asset_camel_case}}`: Name of the asset in camelCase
  - `{{asset_pascal_case}}`: Name of the asset in PascalCase
  - `{{asset_snake_case}}`: Name of the asset in snake_case
  - `{{asset_kebab_case}}`: Name of the asset in kebab-case
  - `{{asset_type}}`: Type of the asset
  - `{{asset_id}}`: ID of the asset
  - `{{asset_width}}`: Width of the asset (for image assets)
  - `{{asset_height}}`: Height of the asset (for image assets)
  - `{{asset_is_embedded}}` is true when the runtime receives nonempty in-band bytes.
  - `{{asset_storage}}` and `{{asset_externalizable}}` expose storage and loader support.
  - `{{asset_size}}` and `{{asset_format}}` are available for embedded bytes.
  - `{{asset_exported_path}}` is set only when exporting that asset.
  - `{{asset_unique_filename}}`: Unique filename for the asset
  - `{{asset_cdn_uuid}}`: CDN UUID of the asset
  - `{{asset_cdn_base_url}}`: CDN base URL of the asset
  - `{{last}}` is true for the last entry in the current list.

- For each artboard `{{#artboards}}`:

  - `{{artboard_name}}`: The original artboard name
  - `{{artboard_pascal_case}}`: The artboard name in PascalCase
  - `{{artboard_camel_case}}`: The artboard name in camelCase
  - `{{artboard_snake_case}}`: The artboard name in snake_case
  - `{{artboard_kebab_case}}`: The artboard name in kebab-case
  - `{{artboard_width}}`: Width of the artboard
  - `{{artboard_height}}`: Height of the artboard
  - `{{artboard_origin_x}}`: X origin of the artboard
  - `{{artboard_origin_y}}`: Y origin of the artboard
  - `{{artboard_clip}}`: Whether the artboard clips its contents
  - `{{has_default_state_machine}}`: Whether the artboard has a default state machine
  - `{{default_state_machine_name}}` / `_camel_case` / `_pascal_case`: Default state machine name
  - `{{has_bound_view_model}}`: Whether the artboard is bound to a view model
  - `{{bound_view_model_name}}` / `_camel_case` / `_pascal_case`: Bound view model name
  - `{{animations}}`: List of animation names for the artboard
  - For each animation `{{#animations}}`:
    - `{{animation_name}}`: Name of the animation
    - `{{animation_camel_case}}`: Name of the animation in camelCase
    - `{{animation_pascal_case}}`: Name of the animation in PascalCase
    - `{{animation_snake_case}}`: Name of the animation in snake_case
    - `{{animation_kebab_case}}`: Name of the animation in kebab-case
    - `{{animation_fps}}`: Frames per second of the animation
    - `{{animation_duration_seconds}}`: Duration of the animation in seconds
    - `{{animation_loop}}`: Loop mode of the animation
    - `{{animation_speed}}`: Playback speed of the animation
  - `{{state_machines}}`: List of state machines for the artboard
  - For each state machine `{{#state_machines}}`:
    - `{{state_machine_name}}`: Name of the state machine
    - `{{state_machine_camel_case}}`: Name of the state machine in camelCase
    - `{{state_machine_pascal_case}}`: Name of the state machine in PascalCase
    - `{{state_machine_snake_case}}`: Name of the state machine in snake_case
    - `{{state_machine_kebab_case}}`: Name of the state machine in kebab-case
    - `{{inputs}}`: List of inputs for the state machine
    - For each input `{{#inputs}}`:
      - `{{input_name}}`: Name of the input
      - `{{input_camel_case}}` / `_pascal_case` / `_snake_case` / `_kebab_case`: Case-converted input name
      - `{{input_type}}`: Type of the input
      - `{{input_default_value}}`: Default value of the input
    - `{{states}}`: List of states for the state machine
    - For each state `{{#states}}`:
      - `{{state_name}}`: Name of the state
      - `{{state_camel_case}}` / `_pascal_case`: Case-converted state name
      - `{{state_type}}`: Type of the state
      - `{{transitions}}`: List of outgoing transitions, each with `{{transition_to}}` (target state)
  - `{{events}}`: List of events for the artboard
  - For each event `{{#events}}`:
    - `{{event_name}}`: Name of the event
    - `{{event_camel_case}}` / `_pascal_case` / `_snake_case` / `_kebab_case`: Case-converted event name
    - `{{event_type}}`: Type of the event (`{{is_general}}`, `{{is_open_url}}` flags)
    - `{{event_url}}`: URL for open-URL events
    - `{{event_target}}`: Target for open-URL events
    - `{{event_asset_id}}`: Associated asset ID, when present
  - `{{text_value_runs}}`: List of text value runs for the artboard
  - For each text value run `{{#text_value_runs}}`:
    - `{{text_value_run_name}}`: Name of the text value run
    - `{{text_value_run_camel_case}}`: Name of the text value run in camelCase
    - `{{text_value_run_pascal_case}}`: Name of the text value run in PascalCase
    - `{{text_value_run_snake_case}}`: Name of the text value run in snake_case
    - `{{text_value_run_kebab_case}}`: Name of the text value run in kebab-case
    - `{{text_value_run_default}}`: Default value of the text value run
    - `{{text_value_run_default_sanitized}}`: Default value with special characters encoded
    - `{{text_value_run_font_size}}`: Font size
    - `{{text_value_run_line_height}}`: Line height
    - `{{text_value_run_letter_spacing}}`: Letter spacing
    - `{{text_value_run_align}}`: Horizontal alignment
    - `{{text_value_run_vertical_align}}`: Vertical alignment
    - `{{text_value_run_sizing}}`: Sizing mode
    - `{{text_value_run_overflow}}`: Overflow behavior
    - `{{text_value_run_wrap}}`: Wrapping behavior
    - `{{text_value_run_font_asset_id}}`: Associated font asset ID
  - For each nested text value run `{{#nested_text_value_runs}}`:

    - `{{nested_text_value_run_name}}`: Name of the nested text value run
    - `{{nested_text_value_run_path}}`: Path of the nested text value run

  - `{{enums}}`: List of enums in the Rive file
  - For each enum `{{#enums}}`:

    - `{{enum_name}}`: Name of the enum
    - `{{enum_type_name}}`: TypeScript identifier unique among the file's enums and view models. In `db_generator.riv`, the view model keeps `Pet` and the enum becomes `PetU1`.
    - `{{enum_camel_case}}`: Name of the enum in camelCase
    - `{{enum_pascal_case}}`: Name of the enum in PascalCase
    - `{{enum_snake_case}}`: Name of the enum in snake_case
    - `{{enum_kebab_case}}`: Name of the enum in kebab-case
    - `{{enum_values}}`: List of enum values
    - For each enum value `{{#enum_values}}`:
      - `{{enum_value_key}}`: Key of the enum value
      - `{{enum_value_value}}`: Underlying integer value of the enum value
      - `{{enum_value_camel_case}}`: Key of the enum value in camelCase
      - `{{enum_value_pascal_case}}`: Key of the enum value in PascalCase
      - `{{enum_value_snake_case}}`: Key of the enum value in snake_case
      - `{{enum_value_kebab_case}}`: Key of the enum value in kebab-case

  - `{{view_models}}`: List of view models in the Rive file
  - For each view model `{{#view_models}}`:
    - `{{view_model_name}}`: Name of the view model
    - `{{view_model_camel_case}}`: Name of the view model in camelCase
    - `{{view_model_pascal_case}}`: Name of the view model in PascalCase
    - `{{view_model_snake_case}}`: Name of the view model in snake_case
    - `{{view_model_kebab_case}}`: Name of the view model in kebab-case
    - `{{instance_names}}`: List of named instances defined for the view model (sorted alphabetically)
    - For each instance `{{#instance_names}}`:
      - `{{instance_name}}`: Name of the instance
      - `{{instance_camel_case}}`: Name of the instance in camelCase
      - `{{instance_pascal_case}}`: Name of the instance in PascalCase
      - `{{last}}`: `true` for the final instance in the list (useful for separators)
    - `{{properties}}`: List of properties in the view model
    - For each property `{{#properties}}`:
      - `{{property_name}}`: Name of the property
      - `{{property_camel_case}}`: Name of the property in camelCase
      - `{{property_pascal_case}}`: Name of the property in PascalCase
      - `{{property_snake_case}}`: Name of the property in snake_case
      - `{{property_kebab_case}}`: Name of the property in kebab-case
      - `{{has_default_value}}`: Whether the property has a default value (read from the default instance)
      - `{{property_default_value}}`: Default value of the property, when available
      - `{{property_type}}`: Type information for the property
      - For property type `{{#property_type}}`:
        - `{{type_name}}`: Name of the type
        - `{{is_view_model}}`: Whether the property is a view model
        - `{{is_enum}}`: Whether the property is an enum
        - `{{enum_type_name}}`: TypeScript identifier of the referenced enum, when resolved
        - `{{is_string}}`: Whether the property is a string
        - `{{is_number}}`: Whether the property is a number
        - `{{is_integer}}`: Whether the property is an integer
        - `{{is_boolean}}`: Whether the property is a boolean
        - `{{is_color}}`: Whether the property is a color
        - `{{is_list}}`: Whether the property is a list
        - `{{is_trigger}}`: Whether the property is a trigger
        - `{{is_symbol_list_index}}`: Whether the property is a symbol list index
        - `{{is_asset_image}}`: Whether the property is an image asset reference
        - `{{is_asset_font}}`: Whether the property is a font asset reference
        - `{{is_untyped}}`: Whether the TypeScript template uses `unknown` for the property
        - `{{has_backing_name}}`: Whether a view model, enum or list item type is known. The TypeScript template uses `VueRive.List` with its default `VueRive.UnknownViewModel` when the list item type is unknown.
        - `{{backing_name}}`: Name of the backing type, or an empty string. For lists the generator reads the first item of the default instance.
        - `{{backing_camel_case}}`: Backing name in camelCase
        - `{{backing_pascal_case}}`: Backing name in PascalCase
        - `{{backing_snake_case}}`: Backing name in snake_case
        - `{{backing_kebab_case}}`: Backing name in kebab-case

Case conversion alone can produce duplicate identifiers. The generator
disambiguates camelCase artboard and asset keys within a file, text run
keys within an artboard and state keys within a state machine. For example,
two artboards named `MyArtboard` get keys `myartboard` and `myartboardU1`.
Custom templates that combine files should use the unique keys described
above. The plain `riv_camel_case` and `riv_pascal_case` values can repeat.

## Supported Languages

The tool ships with templates for **Dart**, **JSON**, **TypeScript** (VueRive declarations), and a **view model** output. More default exports will be added, and you can easily add your own by providing a custom template via the `-t` flag. The bundled templates live in the [`templates`](./templates) directory:

- [`dart_template.mustache`](./templates/dart_template.mustache) — type-safe Dart wrappers
- [`json_template.mustache`](./templates/json_template.mustache) — full JSON metadata dump
- [`ts_template.mustache`](./templates/ts_template.mustache) — TypeScript `VueRive` global declarations
- [`viewmodel_template.mustache`](./templates/viewmodel_template.mustache) — view model–focused output

## Contribute

Contributions are welcome! Please see our [Contributing Guidelines](CONTRIBUTING.MD) for more details.

## License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.
