#!/bin/bash

#region Variables
# Check if the terminal supports colors
if [ -t 1 ]; then
    GREEN=$(tput setaf 2)
    RED=$(tput setaf 1)
    YELLOW=$(tput setaf 3)
    BLUE=$(tput setaf 4)
    BOLD=$(tput bold)
    RESET=$(tput sgr0)
    HYPERLINK_START=$'\e]8;;'
    HYPERLINK_END=$'\e]8;;\e\\'
else
    GREEN="" RED="" YELLOW="" BLUE="" BOLD="" RESET=""
    HYPERLINK_START="" HYPERLINK_END=""
fi

# Define the command as a reusable variable
RIVE_GENERATOR="../build/out/release/rive_code_generator"

# Add a new variable for the update flag
UPDATE_EXPECTED=false
#endregion

#region Functions
parse_args() {
    while [[ $# -gt 0 ]]; do
        case $1 in
            --update-expected)
                UPDATE_EXPECTED=true
                shift
                ;;
            *)
                shift
                ;;
        esac
    done
}

run_test() {
    local test_name="$1"
    local expected_file="expected/$2"
    local output_file="$output_dir/$2"
    local line_number="${BASH_LINENO[0]}"
    local output result file_path
    local test_result=0
    shift 2

    echo "${BOLD}Running test: ${test_name}${RESET}"

    if [[ "$1" == "--help" ]]; then
        "$RIVE_GENERATOR" "$@" > "$output_file" || test_result=1
    else
        "$RIVE_GENERATOR" "$@" -o "$output_file" || test_result=1
    fi
    if [[ $test_result -ne 0 || ! -s "$output_file" ]]; then
        echo "${RED}\"${test_name}\" failed to generate output${RESET}" >&2
        return 1
    fi

    # Keep the existing comparison insensitive to trailing newlines.
    output=$(cat "$output_file") || return 1
    if [[ "$UPDATE_EXPECTED" == true ]]; then
        printf '%s\n' "$output" > "$expected_file" || return 1
        echo "${YELLOW}Updated expected output for \"${test_name}\"${RESET}"
    else
        result=$(cat "$expected_file") || return 1

        if [[ "$output" == "$result" ]]; then
            echo "${GREEN}\"${test_name}\" test passed${RESET}"
        else
            echo "${RED}\"${test_name}\" test failed${RESET}"
            echo
            echo "${YELLOW}${BOLD}--- GOT ----${RESET}"
            echo "$output"
            echo "${YELLOW}${BOLD}--- END ---${RESET}"
            echo "${BLUE}${BOLD}--- EXPECTED ---${RESET}"
            echo "$result"
            echo "${BLUE}${BOLD}--- END ---${RESET}"
            echo
            file_path=$(realpath "${BASH_SOURCE[0]}")
            echo "${RED}Test name: \"${test_name}\"${RESET}"
            echo -e "${RED}Test failed: ${HYPERLINK_START}file://${file_path}#L${line_number}${HYPERLINK_END}${file_path}:${line_number}${HYPERLINK_END}${RESET}"

            test_result=1
        fi
    fi
    echo

    return $test_result
}

run_check() {
    local name="$1"
    shift
    if "$@" 2>"$output_dir/check.log"; then
        echo "${GREEN}\"${name}\" test passed${RESET}"
    else
        cat "$output_dir/check.log" >&2
        echo "${RED}\"${name}\" test failed${RESET}" >&2
        status=1
    fi
}

check_input_order() {
    local file
    local -a forward=() reverse=()
    for file in ../samples/*.riv; do
        # Mix absolute and relative paths so sorting the raw arguments fails.
        if [[ "$file" == ../samples/db_generator.riv ]]; then
            file="$PWD/../samples/./db_generator.riv"
        fi
        forward+=(-i "$file")
        reverse=(-i "$file" "${reverse[@]}")
    done
    local -a generate=("$RIVE_GENERATOR" --input-root .. -t ../templates/json_template.mustache)
    "${generate[@]}" -i ../samples/ -o "$output_dir/repeat" >/dev/null &&
        "${generate[@]}" "${forward[@]}" -o "$output_dir/forward" >/dev/null &&
        "${generate[@]}" "${reverse[@]}" -o "$output_dir/reverse" >/dev/null &&
        cmp "$output_dir/all.json" "$output_dir/repeat" &&
        cmp "$output_dir/all.json" "$output_dir/forward" &&
        cmp "$output_dir/all.json" "$output_dir/reverse"
}

check_failure() (
    local directory="$output_dir/target"
    local diagnostic="$1" result=0
    shift
    "$RIVE_GENERATOR" "$@" -o "$directory/result" >/dev/null 2>"$output_dir/error" || result=$?
    shopt -s dotglob nullglob
    local -a files=("$directory"/*)
    if [[ $result != 1 || ${#files[@]} != 1 ]] ||
        ! grep -Fq "$diagnostic" "$output_dir/error" ||
        ! cmp "$output_dir/original" "$directory/result"; then
        cat "$output_dir/error" >&2
        printf 'Exit status %s. Output directory contains %s\n' "$result" "${files[*]}" >&2
        return 1
    fi
)

check_write_failure() (
    # Force a short write to the temporary file, even when running as root.
    ulimit -f 1 && check_failure "$output_dir/target/result" -i ../samples/rating.riv
)

check_replacement() {
    # A second link would change too if the CLI truncated its output in place.
    ln "$output_dir/target/result" "$output_dir/previous" &&
        "$RIVE_GENERATOR" -i ../samples/rating.riv -t ../templates/dart_template.mustache \
            -o "$output_dir/target/result" >/dev/null &&
        cmp "$output_dir/original" "$output_dir/previous" &&
        cmp "$output_dir/rating.dart" "$output_dir/target/result"
}

check_escaping() {
    local input="$output_dir/"$'Тест&"\\\t.riv'
    cp ../samples/rating.riv "$input" &&
        "$RIVE_GENERATOR" -i "$input" -t ../templates/ts_template.mustache \
            -o "$output_dir/escaped.d.ts" >/dev/null &&
        grep -Fq '"Тест&\"\\\t.riv": {' "$output_dir/escaped.d.ts"
}

check_typescript() {
    local out="$output_dir/metadata.d.ts"
    local fixtures=../rive-runtime/tests/unit_tests/assets
    # rewards has unnamed states and db_generator names both an enum and a
    # model Pet. The pinned runtime fixture adds populated and empty lists.
    "$RIVE_GENERATOR" -i ../samples/ \
        -i "$fixtures/recursive_lists.riv" \
        -i "$fixtures/data_bind_font_test.riv" \
        -i "$fixtures/data_bind_blob_test.riv" \
        -i "$fixtures/data_binding_artboards_test.riv" \
        -i "$fixtures/data_binding_images_test.riv" \
        -t ../templates/ts_template.mustache -o "$out" >/dev/null &&
        grep -Fq '"X": { name: ""; type: "other";' "$out" &&
        grep -Fq '"XU1": { name: ""; type: "other";' "$out" &&
        grep -Fq 'export type PetU1 = "Cat" | "Dog" | "Snake";' "$out" &&
        grep -Fq '"pet_type": DbGeneratorRiveFile.PetU1;' "$out" &&
        grep -Fq '"Pet": never | "name";' "$out" &&
        grep -Fq '"fontProperty": VueRiveFilesMeta["data_bind_font_test.riv"]["fontAssets"][number] | null;' "$out" &&
        grep -Fq '"main_im": VueRiveFilesMeta["data_binding_images_test.riv"]["imageAssets"][number] | null;' "$out" &&
        grep -Fq '"xml": unknown;' "$out" &&
        grep -Fq '"ab": unknown;' "$out" &&
        ! grep -Eq '": *;' "$out" &&
        grep -Fq '"Pet": DbGeneratorRiveFile.PetU1;' "$out" &&
        grep -Fq '"my_pet": VueRive.ViewModel<DbGeneratorRiveFile.Pet>;' "$out" &&
        grep -Fq '"children": VueRive.List;' "$out" &&
        grep -Fq '"roots": VueRive.List<RecursiveListsRiveFile.Node>;' "$out" &&
        ! grep -Fq 'metaKey:' "$out" &&
        ! grep -Fq 'RecursiveListsRiveFile.X' "$out"
}

check_file_collisions() {
    local root="$output_dir/collisions"
    local fixtures=../rive-runtime/tests/unit_tests/assets
    local out="$root/files.d.ts"
    local -a generate=("$RIVE_GENERATOR" --input-root "$root" -o "$out"
                       -t ../templates/ts_template.mustache)

    # Distinct spellings with the same namespace, duplicate filenames,
    # and a real filename that already contains the generated suffix.
    mkdir -p "$root/first" "$root/second" "$root/third" &&
        cp ../samples/db_generator.riv "$root/first/a-b.riv" &&
        cp ../samples/db_generator.riv "$root/second/a_b.riv" &&
        cp ../samples/rating.riv "$root/first/rating.riv" &&
        cp ../samples/rewards.riv "$root/second/rating.riv" &&
        cp ../samples/file_assets.riv "$root/third/ratingU1.riv" &&
        cp "$fixtures/recursive_lists.riv" "$root/third/a_b.riv" &&
        cp ../samples/file_assets.riv "$root/first/props.riv" &&
        cp "$fixtures/data_bind_font_test.riv" "$root/second/props.riv" &&
        cp "$fixtures/data_binding_images_test.riv" "$root/third/props.riv" &&
        "${generate[@]}" -i "$root/first" -i "$root/second" -i "$root/third" >/dev/null &&
        "${generate[@]}" --check -i "$root/third" -i "$root/second" -i "$root/first" >/dev/null &&
        grep -Fq 'export namespace ABU1RiveFile {' "$out" &&
        grep -Fq '"pet_type": ABU1RiveFile.PetU1;' "$out" &&
        grep -Fq '"my_pet": VueRive.ViewModel<ABU1RiveFile.Pet>;' "$out" &&
        grep -Fq '"Pet": ABU1RiveFile.PetU1;' "$out" &&
        grep -Fq '"roots": VueRive.List<ABU2RiveFile.Node>;' "$out" &&
        grep -Fq '"ratingU1.riv": {' "$out" &&
        grep -Fq 'metaKey: "aBU1";' "$out" &&
        grep -Fq '"Button": VueRive.ViewModel<RatingU1RiveFile.Button>;' "$out" &&
        grep -Fq '"fontProperty": VueRiveFilesMeta["propsU1.riv"]["fontAssets"][number] | null;' "$out" &&
        grep -Fq '"main_im": VueRiveFilesMeta["propsU2.riv"]["imageAssets"][number] | null;' "$out"
}

check_strict_types() {
    local -a compile=("$TSC" --strict --noEmit --target es2022 --module esnext
                      --moduleResolution bundler)
    "${compile[@]}" "$output_dir/metadata.d.ts" typed_assets.ts property_types.ts &&
        "${compile[@]}" "$output_dir/collisions/files.d.ts" file_collisions.ts
}
#endregion

parse_args "$@"
mkdir -p output || exit 1
output_dir=$(mktemp -d output/run.XXXXXXXX) || exit 1
trap 'rm -rf "$output_dir"' EXIT
status=0

#region Tests
# --help generates output to stdout
run_test "Help" help.txt --help || status=1

# Generate correct JSON output for all .riv files
run_test "All JSON" all.json -i ../samples/ --input-root .. -t ../templates/json_template.mustache || status=1

# Generate correct Dart output for a single .riv file
run_test "Rating Dart" rating.dart -i ../samples/rating.riv -t ../templates/dart_template.mustache || status=1

run_check "Deterministic inputs" check_input_order
run_check "TypeScript names and lists" check_typescript
run_check "TypeScript string escaping" check_escaping
run_check "TypeScript file collisions" check_file_collisions
if [[ -n "${TSC:-}" ]]; then
    run_check "Strict TypeScript declarations" check_strict_types
fi

mkdir "$output_dir/target" || exit 1
printf 'Keep this file intact.\n' > "$output_dir/original" || exit 1
cp "$output_dir/original" "$output_dir/target/result" || exit 1
printf 'broken' > "$output_dir/broken.riv" || exit 1
printf '{{#riv_files}}' > "$output_dir/invalid.mustache" || exit 1
# A valid template that fails during rendering when Mustache parses a partial.
cp ../samples/rating.riv "$output_dir/{{unclosed.riv" || exit 1
printf 'prefix{{#riv_files}}{{>riv_name}}{{/riv_files}}' > "$output_dir/partial.mustache" || exit 1

run_check "Failed import" check_failure "failed to process" \
    -i ../samples/rating.riv -i "$output_dir/broken.riv"
run_check "Missing template" check_failure "Unable to open template" \
    -i ../samples/rating.riv -t "$output_dir/missing"
run_check "Invalid template" check_failure "Invalid template" \
    -i ../samples/rating.riv -t "$output_dir/invalid.mustache"
run_check "Failed render" check_failure "Template rendering failed" \
    -i "$output_dir/{{unclosed.riv" -t "$output_dir/partial.mustache"
run_check "Failed write" check_write_failure
run_check "Atomic replacement" check_replacement

echo "Running SHA-256 known-answer tests"
if "${CXX:-clang++}" -std=c++17 -I../include sha256.cpp ../src/sha256.cpp -o "$output_dir/sha256" &&
    "$output_dir/sha256"; then
    echo "SHA-256 tests passed"
else
    status=1
fi

echo "Running manifest checks"
bash manifest.sh "$RIVE_GENERATOR" "$output_dir" || status=1

echo "Running text binding checks"
python3 text_bindings.py "$RIVE_GENERATOR" || status=1

echo "Running asset export checks"
python3 asset_export.py "$RIVE_GENERATOR" || status=1

run_check "Asset policy and binding baseline" python3 asset_policy.py
#endregion

# Exit with an error if any test failed
exit "$status"
