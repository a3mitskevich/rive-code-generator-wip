#!/bin/bash
set -eu

generator=$1
root=$2/manifest
inputs="$root/inputs"
output="$root/generated/manifest.json"
template="$root/template.mustache"

generate() {
    "$generator" --input-root "$root" -t "$template" -o "$output" "$@" >/dev/null
}

expect_failure() {
    local diagnostic=$1
    shift
    local status=0
    generate "$@" 2>"$root/error" || status=$?
    if [[ $status != 1 ]] || ! grep -Fq "$diagnostic" "$root/error"; then
        echo "Expected generator to exit 1 with '$diagnostic' for $*, got $status" >&2
        cat "$root/error" >&2
        return 1
    fi
}

expect_stale() {
    expect_failure 'out of date' --check -i "$inputs" "$@"
}

mkdir -p "$inputs/subdirectory.riv"
cp ../templates/json_template.mustache "$template"
cp ../samples/db_generator.riv "$inputs/a-b.riv"
cp ../samples/db_generator.riv "$inputs/z.riv"

expect_failure 'missing' --check -i "$inputs"
[[ ! -e "$root/generated" ]]
generate -i "$inputs"
grep -Fq '"path": "inputs/a-b.riv"' "$output"
cp "$output" "$root/original"
ln "$output" "$root/linked"
generate --check -i "$inputs"
generate --check -i "$inputs/z.riv" -i "$inputs/./a-b.riv"
generate --check -i "$inputs/a-b.riv" -i "$inputs/z.riv"
expect_stale --language js

# A relative path starting with "../" must not move ahead of earlier inputs
# in the generator's normalized absolute path order.
cp "$inputs/z.riv" "$root/outside.riv"
printf '{{#riv_files}}{{{riv_path}}}{{^last}}|{{/last}}{{/riv_files}}' > "$root/paths.mustache"
"$generator" -i "$root/outside.riv" -i "$inputs" --input-root "$inputs" \
    -t "$root/paths.mustache" -o "$root/paths" >/dev/null
[[ $(cat "$root/paths") == 'a-b.riv|z.riv|../outside.riv' ]]

# A Mustache comment changes only the template digest.
printf '{{!comment}}' >> "$template"
expect_stale
cp ../templates/json_template.mustache "$template"

# Both spellings have the same camelCase metadata key.
mv "$inputs/a-b.riv" "$inputs/a_b.riv"
expect_stale
mv "$inputs/a_b.riv" "$inputs/a-b.riv"
cp "$inputs/z.riv" "$inputs/extra.riv"
expect_stale
rm "$inputs/extra.riv"
rm "$inputs/z.riv"
expect_stale
cp ../samples/db_generator.riv "$inputs/z.riv"
generate --check -i "$inputs"
cmp "$root/original" "$output"
[[ "$output" -ef "$root/linked" ]]

printf '\n' >> "$output"
cp "$output" "$root/edited"
expect_stale
cmp "$root/edited" "$output"
[[ "$output" -ef "$root/linked" ]]

# Repeated inputs and natural suffixes also compete for the same JSON keys.
cp ../samples/rewards.riv "$inputs/a_b.riv"
cp ../samples/rating.riv "$inputs/a_b_u1.riv"
generate -i "$inputs" -i "$inputs/a_b.riv"
generate --check -i "$inputs/z.riv" -i "$inputs/a_b_u1.riv" -i "$inputs/a_b.riv" \
    -i "$inputs/a_b.riv" -i "$inputs/a-b.riv"
grep -Fq '"path": "inputs/a-b.riv", "key": "aB"' "$output"
grep -Fq '"path": "inputs/a_b.riv", "key": "aBU1"' "$output"
grep -Fq '"path": "inputs/a_b.riv", "key": "aBU2"' "$output"
grep -Fq '"path": "inputs/a_b_u1.riv", "key": "aBU1U1"' "$output"
for key in aB aBU1 aBU2 aBU1U1 z; do
    [[ $(grep -c "^    \"$key\": {" "$output") == 1 ]]
done

# Every occurrence, including the repeated file, must point to its own JSON entry.
"$generator" -i "$inputs" -i "$inputs/a_b.riv" --input-root "$root" \
    -t ../templates/ts_template.mustache -o "$root/files.d.ts" >/dev/null
python3 - "$output" "$root/files.d.ts" <<'PY'
import json, re, sys
from pathlib import Path

manifest = json.loads(Path(sys.argv[1]).read_bytes())
types = Path(sys.argv[2]).read_text(encoding="utf-8")
keys = re.findall(r'^ +metaKey: "([^"]+)";', types, re.MULTILINE)
assert keys == [item["key"] for item in manifest["inputs"]] == list(manifest["riveMeta"])
PY

unicode="Тест-字体-🔤.riv"
cp ../samples/rating.riv "$inputs/$unicode"
generate -i "$inputs"
generate --check -i "$inputs"
grep -Fq "\"path\": \"inputs/$unicode\"" "$output"
cp "$output" "$root/valid"

# POSIX directory entries can contain invalid UTF-8 bytes.
bad="$inputs/"$'bad-\xff.riv'
cp ../samples/rating.riv "$bad"
expect_failure 'invalid UTF-8' -i "$inputs"
expect_failure 'invalid UTF-8' --check -i "$bad"
cmp "$root/valid" "$output"

# Minimal RIVE 7.6, backboard, artboard, state machine, unknown input type.
# Rive imports this successfully with a null slot in the input array.
printf 'RIVE\x07\x06\x00\x00\x17\x00\x01\x00\x35\x00\xff\xff\x03\x00' > "$root/unknown.riv"
expect_failure 'Cannot read input 0' -i "$root/unknown.riv"
expect_failure 'Cannot read input 0' --check -i "$root/unknown.riv"
cmp "$root/valid" "$output"
echo "Manifest checks passed"
