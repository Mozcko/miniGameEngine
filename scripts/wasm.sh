#!/usr/bin/env bash
# Builds the headless part of the engine for WebAssembly, runs its tests in Node.js and reports sizes (#386).
# Needs Emscripten: https://emscripten.org/docs/getting_started/downloads.html
# Usage: scripts/wasm.sh [preset...]     (default: wasm wasm-threads)
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

if [[ -z "${EMSDK:-}" ]]; then
    if [[ ! -f ~/emsdk/emsdk_env.sh ]]; then
        echo "Emscripten not found: run 'source <emsdk>/emsdk_env.sh' first" >&2
        exit 1
    fi
    # shellcheck source=/dev/null
    EMSDK_QUIET=1 source ~/emsdk/emsdk_env.sh
fi

presets=("$@")
[[ $# -gt 0 ]] || presets=(wasm wasm-threads)

for preset in "${presets[@]}"; do
    cmake --preset "$preset" -G Ninja -DMGE_WERROR=ON
    cmake --build --preset "$preset"
    ctest --preset "$preset" -j "$(nproc)"
done

{
    echo "### WebAssembly sizes"
    echo
    echo "| Program | Build | .wasm | gzip | .js |"
    echo "|---------|-------|------:|-----:|----:|"
    for preset in "${presets[@]}"; do
        for wasm in "build-$preset"/*.wasm; do
            name="$(basename "$wasm" .wasm)"
            echo "| \`$name\` | \`$preset\` | $(($(wc -c < "$wasm") / 1024)) KiB |" \
                "$(($(gzip -c "$wasm" | wc -c) / 1024)) KiB | $(($(wc -c < "${wasm%.wasm}.js") / 1024)) KiB |"
        done
    done
} | tee -a "${GITHUB_STEP_SUMMARY:-/dev/null}"
