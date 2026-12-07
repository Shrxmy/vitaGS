# VitaGS

**Direct Hardware-Accelerated PlayStation 2 Graphics Synthesizer (`sceGxm`) + ARMv7 NEON VU Runtime for PS Vita**

VitaGS replaces the 4-layer translation stack (`raylib → SDL2 → gl4es4vita → PVR_PSP2`) currently used in experimental PS2-on-Vita static recompilation builds with a **direct, zero-bloat PS2 GIF/GS → native PS Vita `sceGxm` + ARMv7 NEON** pipeline.

Paired with [RecompTrace](https://github.com/Shrxmy/recomp-trace) and [`ran-j/PS2Recomp`](https://github.com/ran-j/PS2Recomp), VitaGS is built to make natively recompiled PlayStation 2 games fast and light enough for the PS Vita's 444 MHz Cortex-A9 and 512 MB RAM.

## Architecture

- **`include/vitags/gif_parser.hpp` + `src/gif_parser.cpp`**: Zero-allocation PS2 `GIFTag` (`PACKED`, `REGLIST`, `IMAGE`, `A+D`) parser with a 4 MiB virtual PS2 GS VRAM buffer (`BITBLTBUF`, `TRXPOS`, `TRXREG`, `TRXDIR`, `TEX0_1`), UV/ST normalization, and state-sorted draw batching (`VitaGsDrawBatch`).
- **`include/vitags/vu_neon.hpp`**: 4-wide float PS2 VU0/VU1 SIMD math (`Vf128`, `VuMat4`) accelerated with native ARMv7 NEON intrinsics (`<arm_neon.h>`) on PS Vita.
- **`src/gxm_backend.cpp` + `shaders/compiled/`**: Direct PowerVR SGX543MP4+ `sceGxm` hardware renderer supporting both untextured and hardware-textured (`SceGxmTexture` + alpha blending + VRAM generation caching) PS2 GS draws — zero `raylib`, zero `SDL2`, zero `gl4es`, zero `PVR_PSP2`.
- **`include/vitags/texture_decode.hpp` + `src/texture_decode.cpp`**: Decodes PS2 `PSMCT32`, `PSMCT16`/`PSMCT16S`, `PSMT8` (with CSM1 CLUT swizzle), and `PSMT4` (with `CSA` offsets) textures directly from 4 MiB virtual GS VRAM into linear `sceGxm` textures.
- **`include/vitags/ps2recomp_adapter.hpp` + `docs/PS2RECOMP_VITA_INTEGRATION.md`**: Drop-in `VitaGSRasterBackend` implementing `ran-j/PS2Recomp`'s `GSRasterBackend` interface (`runtime/gs/gs_backend.h`) — verified with `arm-vita-eabi-g++ -Wall -Wextra -Werror` against upstream `ps2xRuntime`.
- **`src/vita_demo_main.cpp`**: Standalone **121 KiB** `VitaGS.vpk` (`VTGS00001`) rendering both a `GIFMode::Image`-uploaded textured PS2 `SPRITE` and a NEON-rotated RGB `TRIANGLE` at 60 FPS on Vita3K and real PS Vita hardware.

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
