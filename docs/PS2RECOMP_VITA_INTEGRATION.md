# Integrating VitaGS into `ran-j/PS2Recomp` (`ps2xRuntime`)

`ran-j/PS2Recomp` already defines a clean abstract `GSRasterBackend` interface in `ps2xRuntime/include/runtime/gs/gs_backend.h`. By default, `ps2xRuntime` instantiates `GSCpuBackend` (a 178 KB CPU software rasterizer) and blits the result through `raylib → SDL2 → gl4es4vita → PVR_PSP2` on PS Vita.

**`include/vitags/ps2recomp_adapter.hpp`** implements `GSRasterBackend` directly on top of **`VitaGS`** (`sceGxm` + `PSMCT32`/`PSMCT16`/`PSMT8`/`PSMT4` CLUT decoder), removing all 4 middleware layers.

---

## 3-Step Drop-In Setup

1. Add `VitaGS` as a CMake subdirectory in `ps2xRuntime/CMakeLists.txt` when `PLATFORM_VITA` is enabled:
   ```cmake
   add_subdirectory("${VITAGS_DIR}" vitags_build)
   target_link_libraries(ps2_runtime PRIVATE vitags_core SceGxm_stub SceDisplay_stub)
   ```
2. Include the adapter where `GSFrontend` creates its backend:
   ```cpp
   #if defined(PLATFORM_VITA)
   #include "vitags/ps2recomp_adapter.hpp"
   auto backend = std::make_unique<vitags::VitaGSRasterBackend>();
   #else
   auto backend = std::make_unique<GSCpuBackend>();
   #endif
   ```
3. Pair with [RecompTrace](https://github.com/Shrxmy/recomp-trace) to generate `ps2recomp.toml` + `recomp_trace_functions.csv` (eliminating manual Ghidra work) and compile hot functions with `-O2 -mfpu=neon` and cold functions with `-Os` to stay under the Vita's 512 MB RAM ceiling.
