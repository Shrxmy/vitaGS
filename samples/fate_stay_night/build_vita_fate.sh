#!/usr/bin/env bash
set -euo pipefail

export VITASDK=/home/solyvie/workspace/personal-projects/vitaWorkspace/vitasdk
export PATH="$VITASDK/bin:$PATH"

SRC_DIR="/mnt/d/Programming/Personal/vitaGS/samples/fate_stay_night"
BUILD_DIR="$HOME/.cache/vitags_fate_build"
OUT_VPK="/mnt/d/Programming/Personal/vitaGS/build_vita/FateStayNight_VitaGS.vpk"

cmake -S "$SRC_DIR" -B "$BUILD_DIR" \
    -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release

# Cap parallelism at 3 jobs so even the largest 64-fn unity batches stay safely under 7.6 GiB WSL2 RAM.
cmake --build "$BUILD_DIR" -j3

mkdir -p "$(dirname "$OUT_VPK")"
cp "$BUILD_DIR/FateStayNight_VitaGS.vpk" "$OUT_VPK"
ls -lh "$OUT_VPK"
