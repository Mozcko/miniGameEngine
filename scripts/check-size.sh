#!/usr/bin/env bash
# Compares executable sizes against the budgets defined in cmake/size-budget.txt
# Usage: scripts/check-size.sh [--strict] <build-dir>
#
# By default the budgets are soft: the script reports every binary and warns about the ones over
# budget, but exits 0 so growth never blocks a change. Pass --strict (or set MGE_SIZE_STRICT=1) to
# exit 1 when a binary exceeds its budget, e.g. before a release.
set -euo pipefail

strict="${MGE_SIZE_STRICT:-0}"
if [[ "${1:-}" == "--strict" ]]; then
    strict=1
    shift
fi

if [[ $# -lt 1 ]]; then
    echo "Usage: $0 [--strict] <build-dir>" >&2
    exit 1
fi

build_dir="$1"

if [[ ! -d "$build_dir" ]]; then
    echo "Error: directory '$build_dir' does not exist" >&2
    exit 1
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
budget_file="$repo_root/cmake/size-budget.txt"

if [[ ! -f "$budget_file" ]]; then
    echo "Error: budget file '$budget_file' does not exist" >&2
    exit 1
fi

# Read budgets: <target> <max-bytes>
declare -A budgets
while IFS= read -r line || [[ -n "$line" ]]; do
    # Trim leading and trailing whitespace
    line="$(echo "$line" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"
    # Ignore empty lines and comments
    if [[ -z "$line" || "$line" =~ ^# ]]; then
        continue
    fi
    target="$(echo "$line" | awk '{print $1}')"
    max_bytes="$(echo "$line" | awk '{print $2}')"
    if [[ -n "$target" && -n "$max_bytes" ]]; then
        budgets["$target"]="$max_bytes"
    fi
done < "$budget_file"

targets=(headless_smoke platformer2d sandbox procgen_gallery audio_gallery sdf_glide guide_game c_hello)
over_budget=0
found_count=0
warnings=()

table=""
table+="| Binary | Size (bytes) | Budget (bytes) | Delta | Status |\n"
table+="| :--- | :---: | :---: | :---: | :---: |\n"

for target in "${targets[@]}"; do
    bin_path="$build_dir/$target"
    if [[ ! -f "$bin_path" ]]; then
        continue
    fi
    found_count=$((found_count + 1))
    size=$(wc -c < "$bin_path" | tr -d '[:space:]')
    budget="${budgets[$target]:-}"
    if [[ -z "$budget" ]]; then
        table+="| \`$target\` | $size | N/A | N/A | ⚠️ No budget |\n"
    else
        delta=$((size - budget))
        if (( delta > 0 )); then
            over_budget=1
            pct=$((delta * 100 / budget))
            warnings+=("$target is $size bytes, $delta bytes (~$pct %) over its budget of $budget")
            table+="| \`$target\` | $size | $budget | +$delta | ⚠️ Over budget |\n"
        else
            table+="| \`$target\` | $size | $budget | $delta | ✅ OK |\n"
        fi
    fi
done

if (( found_count == 0 )); then
    echo "Error: no binaries found in '$build_dir'" >&2
    exit 1
fi

printf "%b" "$table"

if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    printf "### Binary Size Budget Check\n\n%b\n" "$table" >> "$GITHUB_STEP_SUMMARY"
fi

if (( over_budget )); then
    for w in "${warnings[@]}"; do
        if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
            echo "::warning title=Binary size budget::$w"
        else
            echo "Warning: $w" >&2
        fi
    done
    if [[ "$strict" == "1" ]]; then
        echo -e "\nError: one or more binaries exceed the budget defined in cmake/size-budget.txt (strict mode)" >&2
        exit 1
    fi
    note="Budgets are soft: this does not fail the build. Refresh cmake/size-budget.txt when the growth is expected."
    echo -e "\n$note"
    if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
        printf "\n> %s\n" "$note" >> "$GITHUB_STEP_SUMMARY"
    fi
fi

exit 0
