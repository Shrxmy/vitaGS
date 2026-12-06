# Acknowledgments & Attribution

VitaGS builds upon decades of open-source PlayStation 2 and PlayStation Vita hardware research:

- **[VitaSDK](https://vitasdk.org/)** — Open-source PS Vita toolchain, `sceGxm` headers, and packaging tools (`vita-mksfoex`, `vita-pack-vpk`).
- **[`xerpi/libvita2d`](https://github.com/xerpi/libvita2d)** — Sergi Granell's MIT-licensed precompiled `sceGxm` vertex/fragment shaders (`color_v_gxp.o`, `color_f_gxp.o`) used by VitaGS so builds require zero proprietary shader compilers.
- **[`ran-j/PS2Recomp`](https://github.com/ran-j/PS2Recomp)** — PlayStation 2 Emotion Engine static recompiler whose generated C++ code VitaGS is designed to accelerate on PS Vita.
- **[The PCSX2 Team](https://github.com/PCSX2/pcsx2)** — Authoritative PlayStation 2 GS/GIF/VU hardware documentation and reference behavior.
- **[RecompTrace](https://github.com/Shrxmy/recomp-trace)** — Companion hybrid trace-guided static recompilation bridge used to recover functions, jump tables, and hot/cold profiles for PS2 titles.
