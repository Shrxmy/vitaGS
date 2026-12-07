# Acknowledgments & Attribution

VitaGS builds upon decades of open-source PlayStation 2 and PlayStation Vita hardware research:

- **[VitaSDK](https://vitasdk.org/)** — Open-source PS Vita toolchain, `sceGxm` headers, and packaging tools (`vita-mksfoex`, `vita-pack-vpk`).
- **[`xerpi/libvita2d`](https://github.com/xerpi/libvita2d)** — Sergi Granell's MIT-licensed precompiled `sceGxm` vertex/fragment shaders (`color_v_gxp.o`, `color_f_gxp.o`) used by VitaGS so builds require zero proprietary shader compilers.
- **[`ran-j/PS2Recomp`](https://github.com/ran-j/PS2Recomp)** — PlayStation 2 Emotion Engine static recompiler and `ps2xRuntime`/`ps2xIOP` whose generated C++ code VitaGS accelerates on PS Vita.
- **[`DLTcollab/sse2neon`](https://github.com/DLTcollab/sse2neon)** — MIT-licensed SSE-to-ARM NEON translation header used to compile `ps2xRuntime` and generated MIPS->C++ code cleanly on PS Vita's ARMv7 Cortex-A9.
- **[`glampert/ps2-homebrew`](https://github.com/glampert/ps2-homebrew)** — Guilherme Lampert's open-source PlayStation 2 homebrew demos (`cubes_demo.elf`) used as a real third-party end-to-end PS2 static recompilation test target on PS Vita.
- **[The PCSX2 Team](https://github.com/PCSX2/pcsx2)** — Authoritative PlayStation 2 GS/GIF/VU hardware documentation and reference behavior.
- **[RecompTrace](https://github.com/Shrxmy/recomp-trace)** — Companion hybrid trace-guided static recompilation bridge used to recover functions, jump tables, and hot/cold profiles for PS2 titles.
