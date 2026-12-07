#!/usr/bin/env bash
set -euo pipefail

export VITASDK=/home/solyvie/workspace/personal-projects/vitaWorkspace/vitasdk
export PATH="$VITASDK/bin:$PATH"

SRC_DIR="/mnt/d/Programming/Personal/vitaGS/samples/cubes_demo"
# Build on persistent Linux ext4 cache in WSL2 so incremental rebuilds stay ~3 seconds!
BUILD_DIR="$HOME/.cache/vitags_cubes_build"
OUT_VPK="/mnt/d/Programming/Personal/vitaGS/build_vita/CubesDemo_VitaGS.vpk"

cmake -S "$SRC_DIR" -B "$BUILD_DIR" \
    -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release

cmake --build "$BUILD_DIR" -j"$(nproc)"

mkdir -p "$(dirname "$OUT_VPK")"
cp "$BUILD_DIR/CubesDemo_VitaGS.vpk" "$OUT_VPK"
ls -lh "$OUT_VPK"
