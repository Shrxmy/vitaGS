cmake_minimum_required(VERSION 3.21)
project(CubesDemo_VitaGS LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DEFINED ENV{VITASDK})
    message(FATAL_ERROR "VITASDK is not set. Run via samples/cubes_demo/build_vita_cubes.sh inside WSL2.")
endif()
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

# Paths to VitaGS root and upstream ran-j/PS2Recomp runtime sources
get_filename_component(VITAGS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(PS2RECOMP_ROOT "${VITAGS_ROOT}/../staticRecompiler/third_party/PS2Recomp" CACHE PATH "Path to ran-j/PS2Recomp")
set(SSE2NEON_DIR "${VITAGS_ROOT}/third_party/sse2neon" CACHE PATH "Path to sse2neon.h")
set(CUBES_RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recomp_out/out_cpp")

if(NOT EXISTS "${PS2RECOMP_ROOT}/ps2xRuntime/src/main.cpp")
    message(FATAL_ERROR "PS2Recomp not found at ${PS2RECOMP_ROOT}")
endif()
if(NOT EXISTS "${SSE2NEON_DIR}/sse2neon.h")
    message(FATAL_ERROR "sse2neon.h not found at ${SSE2NEON_DIR}")
endif()

# 1) VitaGS core (`sceGxm` + NEON + GIF + texture decode + precompiled xerpi/libvita2d shaders)
add_library(vitags_core STATIC
    "${VITAGS_ROOT}/src/gif_parser.cpp"
    "${VITAGS_ROOT}/src/texture_decode.cpp"
    "${VITAGS_ROOT}/src/gxm_backend.cpp"
)
target_include_directories(vitags_core PUBLIC "${VITAGS_ROOT}/include")
target_compile_options(vitags_core PRIVATE -O3 -mfpu=neon -mfloat-abi=hard -Wall -Wextra)
target_link_libraries(vitags_core PUBLIC SceGxm_stub SceDisplay_stub SceSysmem_stub)

set(VITAGS_SHADER_OBJS
    "${VITAGS_ROOT}/shaders/compiled/color_v_gxp.o"
    "${VITAGS_ROOT}/shaders/compiled/color_f_gxp.o"
    "${VITAGS_ROOT}/shaders/compiled/texture_v_gxp.o"
    "${VITAGS_ROOT}/shaders/compiled/texture_f_gxp.o"
)

# 2) Upstream ps2xIOP (pure C++20, zero external dependencies!)
add_subdirectory("${PS2RECOMP_ROOT}/ps2xIOP" "${CMAKE_CURRENT_BINARY_DIR}/ps2xIOP")

# 3) Upstream ps2xRuntime core — compiled with VitaGS's zero-bloat raylib.h shim
#    (ZERO raylib, ZERO SDL2, ZERO OpenSLES, ZERO gl4es4vita, ZERO PVR_PSP2, ZERO ffmpeg!)
set(PS2RT_DIR "${PS2RECOMP_ROOT}/ps2xRuntime")
file(GLOB_RECURSE PS2RT_KERNEL_SRCS CONFIGURE_DEPENDS "${PS2RT_DIR}/src/lib/Kernel/*.cpp")

add_library(ps2_runtime_vitags STATIC
    "${PS2RT_DIR}/src/lib/game_overrides.cpp"
    "${PS2RT_DIR}/src/lib/gs/ps2_gif_arbiter.cpp"
    "${PS2RT_DIR}/src/lib/ps2_audio.cpp"
    "${PS2RT_DIR}/src/lib/ps2_audio_vag.cpp"
    "${PS2RT_DIR}/src/lib/ps2_audio_stream.cpp"
    "${PS2RT_DIR}/src/lib/gs/ps2_gs_memory.cpp"
    "${PS2RT_DIR}/src/lib/gs/gs_frontend.cpp"
    "${PS2RT_DIR}/src/lib/gs/gs_cpu_backend.cpp"
    "${PS2RT_DIR}/src/lib/ps2_iop_host.cpp"
    "${PS2RT_DIR}/src/lib/ps2_memory.cpp"
    "${PS2RT_DIR}/src/lib/ps2_ipu.cpp"
    "${PS2RT_DIR}/src/lib/ps2_pad.cpp"
    "${PS2RT_DIR}/src/lib/ps2_rom_device.cpp"
    "${PS2RT_DIR}/src/lib/ps2_vfs.cpp"
    "${PS2RT_DIR}/src/lib/ps2_runtime.cpp"
    "${PS2RT_DIR}/src/lib/ps2_vif1_interpreter.cpp"
    "${PS2RT_DIR}/src/lib/vu/ps2_vu1_core.cpp"
    "${PS2RT_DIR}/src/lib/vu/ps2_vu1_upper.cpp"
    "${PS2RT_DIR}/src/lib/vu/ps2_vu1_lower.cpp"
    "${PS2RT_DIR}/src/lib/games_database.cpp"
    ${PS2RT_KERNEL_SRCS}
)
target_include_directories(ps2_runtime_vitags PUBLIC
    "${VITAGS_ROOT}/include/vitags/host_shim"
    "${SSE2NEON_DIR}"
    "${CUBES_RECOMP_DIR}"
    "${PS2RT_DIR}/include"
    "${PS2RT_DIR}/src/lib/Kernel"
)
target_compile_definitions(ps2_runtime_vitags PUBLIC
    PLATFORM_VITA=1
    USE_SSE2NEON=1
    PS2X_HAS_FFMPEG=0
    PS2X_ENABLE_IOP_RPC_TRACE=0
    PS2_RUNTIME_LOGS=1
)
target_compile_options(ps2_runtime_vitags PUBLIC
    -O2 -mfpu=neon -mfloat-abi=hard -pthread -Wno-psabi
    -Wno-unused-parameter -Wno-unused-variable -Wno-sign-compare -Wno-missing-field-initializers
)
target_compile_options(ps2_runtime_vitags PRIVATE
    -include "${VITAGS_ROOT}/include/vitags/host_shim/arm32_neon_compat.h"
)
target_link_libraries(ps2_runtime_vitags PUBLIC ps2_iop vitags_core)

# 4) Statically recompiled cubes_demo.elf (386 MIPS->C++ functions + register_functions.cpp)
file(GLOB CUBES_RECOMP_SRCS CONFIGURE_DEPENDS "${CUBES_RECOMP_DIR}/*.cpp")

add_executable(CubesDemo_VitaGS
    "${CMAKE_CURRENT_SOURCE_DIR}/main_vita.cpp"
    ${CUBES_RECOMP_SRCS}
)
set_target_properties(CubesDemo_VitaGS PROPERTIES
    UNITY_BUILD ON
    UNITY_BUILD_BATCH_SIZE 32
)
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/main_vita.cpp"
    "${CUBES_RECOMP_DIR}/register_functions.cpp"
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON
)
set_source_files_properties(
    "${CUBES_RECOMP_DIR}/register_functions.cpp"
    PROPERTIES COMPILE_OPTIONS "-O0"
)
# VitaSDK's libstdc++ uses weak references for ALL pthread_* symbols (including
# `pthread_cancel` in `__gthread_active_p()` and `pthread_cond_broadcast` in
# `__cxa_guard_release`). Whole-archiving `libpthread.a` (~20 KiB) guarantees
# every weak pthread ref resolves instead of throwing `__concurrence_*_error`!
target_link_libraries(CubesDemo_VitaGS PRIVATE
    ps2_runtime_vitags
    ${VITAGS_SHADER_OBJS}
    SceGxm_stub
    SceDisplay_stub
    SceCtrl_stub
    SceSysmem_stub
    SceLibKernel_stub
    SceIofilemgr_stub
    SceProcessmgr_stub
    SceRtc_stub
    -Wl,--whole-archive
    pthread
    -Wl,--no-whole-archive
    m
)

# 5) Package into a self-contained .vpk with cubes_demo.elf embedded at app0:/cubes_demo.elf
vita_create_self(CubesDemo_VitaGS.self CubesDemo_VitaGS)
vita_create_vpk(CubesDemo_VitaGS.vpk "VTGS00002" CubesDemo_VitaGS.self
    VERSION "01.00"
    NAME "PS2 Cubes (VitaGS)"
    FILE "${CMAKE_CURRENT_SOURCE_DIR}/cubes_demo.elf" "cubes_demo.elf"
)
