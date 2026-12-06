#!/usr/bin/env bash
set -euo pipefail

export VITASDK="${VITASDK:-/home/solyvie/workspace/personal-projects/vitaWorkspace/vitasdk}"
export PATH="$VITASDK/bin:$PATH"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build_vita"

cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR" \
    -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release

cmake --build "$BUILD_DIR" -j"$(nproc)"
ls -lh "$BUILD_DIR/VitaGS.vpk"
