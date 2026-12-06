cmake_minimum_required(VERSION 3.16)
project(VitaGS LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(vitags_core STATIC
    src/gif_parser.cpp
    src/gxm_backend.cpp
)
target_include_directories(vitags_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(VITA)
    include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

    target_compile_options(vitags_core PRIVATE -O3 -mfpu=neon -Wall -Wextra -Werror)

    # Compile CG shaders -> .gxp -> embeddable .o objects
    set(SHADER_V_GXP "${CMAKE_CURRENT_BINARY_DIR}/gs_v.gxp")
    set(SHADER_F_GXP "${CMAKE_CURRENT_BINARY_DIR}/gs_f.gxp")
    set(SHADER_V_OBJ "${CMAKE_CURRENT_BINARY_DIR}/gs_v.o")
    set(SHADER_F_OBJ "${CMAKE_CURRENT_BINARY_DIR}/gs_f.o")

    add_custom_command(
        OUTPUT "${SHADER_V_GXP}" "${SHADER_V_OBJ}"
        COMMAND vita-psp2cgc -profile sce_vp_psp2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/gs_v.cg" -o "${SHADER_V_GXP}"
        COMMAND arm-vita-eabi-objcopy -I binary -O elf32-littlearm -B arm
                --rename-section .data=.rodata,alloc,load,readonly,data,contents
                "${SHADER_V_GXP}" "${SHADER_V_OBJ}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/gs_v.cg"
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        COMMENT "Compiling VitaGS vertex shader (gs_v.cg -> gs_v.gxp)"
    )
    add_custom_command(
        OUTPUT "${SHADER_F_GXP}" "${SHADER_F_OBJ}"
        COMMAND vita-psp2cgc -profile sce_fp_psp2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/gs_f.cg" -o "${SHADER_F_GXP}"
        COMMAND arm-vita-eabi-objcopy -I binary -O elf32-littlearm -B arm
                --rename-section .data=.rodata,alloc,load,readonly,data,contents
                "${SHADER_F_GXP}" "${SHADER_F_OBJ}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/gs_f.cg"
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        COMMENT "Compiling VitaGS fragment shader (gs_f.cg -> gs_f.gxp)"
    )

    add_executable(VitaGS
        src/vita_demo_main.cpp
        "${SHADER_V_OBJ}"
        "${SHADER_F_OBJ}"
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
    add_executable(vitags_host_tests tests/test_vitags.cpp)
    target_link_libraries(vitags_host_tests PRIVATE vitags_core)
    if(MSVC)
        target_compile_options(vitags_host_tests PRIVATE /W4 /WX)
    else()
        target_compile_options(vitags_host_tests PRIVATE -Wall -Wextra -Werror)
    endif()
    add_test(NAME vitags_host_tests COMMAND vitags_host_tests)
endif()
