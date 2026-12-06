# VitaGS

**Direct Hardware-Accelerated PlayStation 2 Graphics Synthesizer (`sceGxm`) + ARMv7 NEON VU Runtime for PS Vita**

VitaGS replaces the 4-layer translation stack (`raylib → SDL2 → gl4es4vita → PVR_PSP2`) currently used in experimental PS2-on-Vita static recompilation builds with a **direct, zero-bloat PS2 GIF/GS → native PS Vita `sceGxm` + ARMv7 NEON** pipeline.

Paired with [RecompTrace](https://github.com/Shrxmy/recomp-trace) and [`ran-j/PS2Recomp`](https://github.com/ran-j/PS2Recomp), VitaGS is built to make natively recompiled PlayStation 2 games fast and light enough for the PS Vita's 444 MHz Cortex-A9 and 512 MB RAM.

## Architecture

- **`include/vitags/gif_parser.hpp` + `src/gif_parser.cpp`**: Zero-allocation PS2 `GIFTag` (PACKED, REGLIST, `A+D`, `PRIM`, `RGBAQ`, `XYZ2`, `SPRITE`, `TRIANGLE`, `TRIANGLE_STRIP`, `TRIANGLE_FAN`) parser emitting tight 28-byte `sceGxm` vertices.
- **`include/vitags/vu_neon.hpp`**: 4-wide float PS2 VU0/VU1 SIMD math (`Vf128`, `VuMat4`) accelerated with native ARMv7 NEON intrinsics (`<arm_neon.h>`) on PS Vita.
- **`src/gxm_backend.cpp` + `shaders/gs_v.cg`, `gs_f.cg`**: Direct PowerVR SGX543MP4+ `sceGxm` hardware renderer (no `raylib`, no `SDL2`, no `gl4es`, no `PVR_PSP2`).
- **`src/vita_demo_main.cpp`**: Standalone `VitaGS.vpk` (`VTGS00001`) rendering live PS2 GIF packets animated with NEON VU math at 60fps on Vita3K and real PS Vita hardware.

## Building

### Host PC Unit Tests (Windows MSVC / Linux / macOS)
```bash
cmake -S . -B build_host
cmake --build build_host --config Release
ctest --test-dir build_host -C Release --output-on-failure
```

### PS Vita `.vpk` Build (VitaSDK via WSL2 or Docker)
```bash
cmake -S . -B build_vita -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake"
cmake --build build_vita -j
# Output: build_vita/VitaGS.vpk (install via VitaShell or open in Vita3K)
```

## Credits

See [ACKNOWLEDGMENTS.md](ACKNOWLEDGMENTS.md) for full attribution to VitaSDK, `ran-j/PS2Recomp`, PCSX2, and RecompTrace.

## License

MIT
