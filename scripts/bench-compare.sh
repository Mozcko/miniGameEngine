#!/usr/bin/env bash
# Compares benchmark results against a JSON baseline
# Usage: scripts/bench-compare.sh <current.json> [baseline.json]
set -euo pipefail

if [[ $# -lt 1 ]]; then
    echo "Usage: $0 <current.json> [baseline.json]" >&2
    exit 0
fi

current_file="$1"
baseline_file="${2:-}"

if [[ ! -f "$current_file" ]]; then
    echo "Warning: '$current_file' not found" >&2
    exit 0
fi

# Two tables: time per item, and whole frames with their phases (rows with medianMs)
definitions='
  def list(x): if (x | type) == "array" then x else x.benchmarks end;
  def rounded: . * 100 | round / 100;
  def duration:
    if . >= 1000000 then "\(. / 1000000 | rounded) ms"
    elif . >= 1000 then "\(. / 1000 | rounded) µs"
    else "\(rounded) ns" end;
  def items: map(select(.medianMs == null));
  def frames: map(select(.medianMs != null));
  def table(header; rows):
    if (rows | length) == 0 then [] else header + rows + [""] end;
'

# If no baseline file was provided or it does not exist
if [[ -z "$baseline_file" || ! -f "$baseline_file" ]]; then
    table=$(jq -r "$definitions"'
      list(.) |
      table(["| Benchmark | Current | Iterations | Unit |", "| :--- | :---: | :---: | :---: |"];
            items | map("| `\(.name)` | \(.medianNs | duration) | \(.iterations) | \(.unit) |")) +
      table(["| Frame | Median | p95 | Allocations |", "| :--- | :---: | :---: | :---: |"];
            frames | map("| `\(.name)` | \(.medianNs | duration) | \(.p95Ms * 1000000 | duration) | \(.allocationsPerFrame // "–") |"))
      | join("\n")
    ' "$current_file")

    echo "$table"
    if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
        printf "### Benchmark Results (No baseline)\n\n%s\n" "$table" >> "$GITHUB_STEP_SUMMARY"
    fi
    exit 0
fi

# Baseline file exists: compare each benchmark by name. A frame row also counts as slower only from 0.02 ms on
# (less is noise), and as worse if it allocates more: that number is the same in every run
table=$(jq -r -s "$definitions"'
  (list(.[0]) | map({key: .name, value: .}) | from_entries) as $base |

  def compared:
    $base[.name] as $b |
    (.allocationsPerFrame // 0) as $allocations |
    . + if $b == null then
      {baseline: "N/A", delta: "N/A", status: "ℹ️ New", allocations: (.allocationsPerFrame // "–")}
    elif $b.medianNs == 0 then
      {baseline: "0 ns", delta: "N/A", status: "ℹ️ Base 0", allocations: (.allocationsPerFrame // "–")}
    else
      ((.medianNs - $b.medianNs) / $b.medianNs * 100) as $delta |
      (if $delta > 0 then "+" else "" end + "\($delta | rounded)%") as $deltaText |
      ($b.allocationsPerFrame // $allocations) as $before |
      {
        baseline: ($b.medianNs | duration),
        delta: $deltaText,
        allocations: (if .allocationsPerFrame == null then "–"
                      elif $before == $allocations then "\($allocations)"
                      else "\($before) → \($allocations)" end),
        status: (if $delta > 15 and (.medianMs == null or .medianNs - $b.medianNs > 20000) then "⚠️ \($deltaText)"
                 elif $allocations > $before + 1 then "⚠️ allocates more"
                 elif $delta < -10 then "🚀 \($deltaText)"
                 else "✅ OK" end)
      }
    end;

  list(.[1]) | map(compared) |
  table(["| Benchmark | Baseline | Current | Delta | Status |", "| :--- | :---: | :---: | :---: | :---: |"];
        items | map("| `\(.name)` | \(.baseline) | \(.medianNs | duration) | \(.delta) | \(.status) |")) +
  table(["| Frame | Baseline | Current | Delta | Allocations | Status |",
         "| :--- | :---: | :---: | :---: | :---: | :---: |"];
        frames | map("| `\(.name)` | \(.baseline) | \(.medianNs | duration) | \(.delta) | \(.allocations) | \(.status) |"))
  | join("\n")
' "$baseline_file" "$current_file")

echo "$table"

if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    printf "### Benchmark Comparison\n\n%s\n" "$table" >> "$GITHUB_STEP_SUMMARY"
fi

exit 0
