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
run_test "All JSON" all.json -i ../samples/ -t ../templates/json_template.mustache || status=1

# Generate correct Dart output for a single .riv file
run_test "Rating Dart" rating.dart -i ../samples/rating.riv -t ../templates/dart_template.mustache || status=1
#endregion

# Exit with an error if any test failed
exit "$status"
