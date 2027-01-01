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

expect_check_error() {
    local diagnostic=$1
    shift
    local status=0
    generate --check "$@" 2>"$root/error" || status=$?
    if [[ $status != 1 ]] || ! grep -Fq "$diagnostic" "$root/error"; then
        echo "Expected --check to exit 1 with '$diagnostic' for $*, got $status" >&2
        cat "$root/error" >&2
        return 1
    fi
}

expect_stale() {
    expect_check_error 'out of date' -i "$inputs" "$@"
}

mkdir -p "$inputs/subdirectory.riv"
cp ../templates/json_template.mustache "$template"
cp ../samples/db_generator.riv "$inputs/a-b.riv"
cp ../samples/db_generator.riv "$inputs/z.riv"

expect_check_error 'missing' -i "$inputs"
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
echo "Manifest checks passed"
