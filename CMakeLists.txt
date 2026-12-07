cmake_minimum_required(VERSION 3.16)
project(VitaGS LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(vitags_core STATIC
    src/gif_parser.cpp
    src/gxm_backend.cpp
    src/texture_decode.cpp
)
target_include_directories(vitags_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(VITA)
    include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

    target_compile_options(vitags_core PRIVATE -O3 -mfpu=neon -Wall -Wextra -Werror)

    add_executable(VitaGS
        src/vita_demo_main.cpp
        samples/ps2_guest/recomp_out/out_cpp/entry_0x100000.cpp
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compiled/color_v_gxp.o"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compiled/color_f_gxp.o"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compiled/texture_v_gxp.o"
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/compiled/texture_f_gxp.o"
    )
    target_include_directories(VitaGS PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/samples/ps2_guest/vita_shim"
        "${CMAKE_CURRENT_SOURCE_DIR}/samples/ps2_guest/recomp_out/out_cpp"
    )
    target_compile_options(VitaGS PRIVATE -O3 -mfpu=neon -Wall -Wextra -Werror)
    target_link_libraries(VitaGS PRIVATE
        vitags_core
        SceGxm_stub
        SceDisplay_stub
        SceCtrl_stub
        SceSysmodule_stub
        m
    )

    vita_create_self(eboot.bin VitaGS)
    vita_create_vpk(VitaGS.vpk "VTGS00001" eboot.bin
        VERSION "01.00"
        NAME "VitaGS"
    )
else()
    if(MSVC)
        target_compile_options(vitags_core PRIVATE /W4 /WX)
    else()
        target_compile_options(vitags_core PRIVATE -Wall -Wextra -Werror)
    endif()

    enable_testing()
    add_executable(vitags_host_tests
        tests/test_vitags.cpp
        samples/ps2_guest/recomp_out/out_cpp/entry_0x100000.cpp
    )
    target_include_directories(vitags_host_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/samples/ps2_guest/vita_shim"
        "${CMAKE_CURRENT_SOURCE_DIR}/samples/ps2_guest/recomp_out/out_cpp"
    )
    target_link_libraries(vitags_host_tests PRIVATE vitags_core)
    if(MSVC)
        target_compile_options(vitags_host_tests PRIVATE /W4 /WX)
        # Auto-generated PS2Recomp epilogue emits `ctx->pc = ...` after `return;`.
        set_source_files_properties(
            samples/ps2_guest/recomp_out/out_cpp/entry_0x100000.cpp
            PROPERTIES COMPILE_OPTIONS "/wd4702"
        )
    else()
        target_compile_options(vitags_host_tests PRIVATE -Wall -Wextra -Werror)
    endif()
    add_test(NAME vitags_host_tests COMMAND vitags_host_tests)
endif()
