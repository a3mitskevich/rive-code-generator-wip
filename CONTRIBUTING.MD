# Contributing to Rive Code Generator

## Cloning

```sh
git clone --recurse-submodules https://github.com/rive-app/rive-code-generator-wip
cd rive-code-generator-wip
```

or

```sh
git clone https://github.com/rive-app/rive-code-generator-wip
cd rive-code-generator-wip
git submodule update --init --recursive
```

If your checkout still points to the old runtime fork, check for local changes
in `rive-runtime/` first. Once the submodule is clean, run
`git submodule sync --recursive` followed by `git submodule update --init --recursive`
to use the URL and revision pinned by this branch.

## Build Instructions

### Prerequisites

- Bash, Git, Make and Clang with C++17 support
- The Rive C++ runtime submodule with the full `rive-runtime/decoders/` directory.
  If you use sparse checkout, include `decoders/premake5.lua`, `decoders/include/`
  and `decoders/src/` in the runtime checkout.

The first build downloads dependencies and builds Premake5 from source.

### Building

Run each command from the repository root. CI and Docker explicitly enable
Luau scripting with `--with_rive_scripting`. Omitting the flag skips scripting
and the decoder libraries.

```sh
(cd build && ./build.sh debug --with_rive_scripting)
(cd build && ./build.sh release --with_rive_scripting)
```

The binaries are `build/out/debug/rive_code_generator` and
`build/out/release/rive_code_generator`. When changing flags or build systems,
use `clean` to recreate the selected output directory.

```sh
(cd build && ./build.sh debug clean --with_rive_scripting)
(cd build && ./build.sh release clean --with_rive_scripting)
```

To reuse the Premake arguments from an existing debug build, run

```sh
(cd build && ./build.sh rebuild out/debug)
```

### Alternative Build Systems

```sh
(cd build && ./build.sh ninja --with_rive_scripting)  # use Ninja instead of Make
(cd build && ./build.sh xcode --with_rive_scripting)  # generate and build an Xcode workspace
```

### IDE Integration (compile_commands.json)

Generate `compile_commands.json` for clangd or IDE code completion.

```sh
(cd build && ./build.sh compdb --with_rive_scripting)
```

This copies `compile_commands.json` to the project root for automatic IDE pickup.

### Running

```sh
(cd build && ./build.sh run --with_rive_scripting)  # build and run --help
(cd build && ./build.sh dev --with_rive_scripting)  # build and run with dev sample args
(cd examples && bash example.sh)                    # write JSON and Dart to examples/generated/
```

## Testing

Build the release binary first. The test runner uses `build/out/release/rive_code_generator`.

```sh
(cd test && ./test.sh)
```

Add additional tests to `test/test.sh`. For intentional output changes,
regenerate the expected files and review the diff before rerunning the tests.

```sh
(cd test && ./test.sh --update-expected)
git diff -- test/expected/
```
