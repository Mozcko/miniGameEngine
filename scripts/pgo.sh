#!/usr/bin/env bash
# Release build optimized with a profile of the engine's own benchmarks (#504, docs/BUILDING.md "Faster builds"):
#   1. builds mge_bench with counters  2. runs it  3. builds everything with what it has learned
# Usage: scripts/pgo.sh [extra cmake options, e.g. -DMGE_NATIVE=ON]
#   MGE_PGO_BUILD_DIR   build folder (default: build-pgo)
#   MGE_PGO_TRAIN       command that records the profile instead of the benchmarks, run in the build folder. For a
#                       profile of your game, e.g. MGE_PGO_TRAIN="env MGE_MAX_FRAMES=2000 ./sandbox"
#   MGE_PGO_TARGET      what to build for it (default: mge_bench; with MGE_PGO_TRAIN: everything)
set -euo pipefail
cd "$(dirname "$0")/.."
build="${MGE_PGO_BUILD_DIR:-build-pgo}"
mkdir -p "$build"
build="$(cd "$build" && pwd)"
profile="$build/pgo"

echo "== 1/3 Build with counters"
rm -rf "$profile"
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release -DMGE_LTO=ON -DMGE_PGO_DIR="$profile" -DMGE_PGO=GENERATE "$@"
target="${MGE_PGO_TARGET:-}"
if [ -z "$target" ] && [ -z "${MGE_PGO_TRAIN:-}" ]; then target=mge_bench; fi
cmake --build "$build" --parallel ${target:+--target "$target"}

echo "== 2/3 Record a profile"
if [ -n "${MGE_PGO_TRAIN:-}" ]; then
    (cd "$build" && bash -c "$MGE_PGO_TRAIN")
else
    # The full run, some minutes with the counters: with --quick GCC's result was no faster than plain Release
    "$build/bench/mge_bench" > "$build/pgo-training.log" 2>&1 || {
        tail -20 "$build/pgo-training.log"
        exit 1
    }
fi
if compgen -G "$profile/*.profraw" > /dev/null; then # Clang: one file per process, to be merged
    compiler="$(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "$build/CMakeCache.txt")"
    profdata="$("$compiler" -print-prog-name=llvm-profdata)"
    "$profdata" merge -output="$profile/merged.profdata" "$profile"/*.profraw
fi

echo "== 3/3 Build with the profile"
cmake -S . -B "$build" -DMGE_PGO=USE
cmake --build "$build" --parallel
echo "Done: $build"
