cmake_minimum_required(VERSION 3.20)
project(HyperdimensionNeptunia
    VERSION 0.1.0
    LANGUAGES C CXX
    DESCRIPTION "Hyperdimension Neptunia (PS3, BLUS30701) static recompilation"
)

# ---------------------------------------------------------------------------
# Standards
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# clang-cl sets MSVC *and* reports its compiler id as Clang, so neither test
# alone tells the three supported command-line dialects apart.
set(NEP_CLANG_CL OFF)
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(NEP_CLANG_CL ON)
endif()

# ---------------------------------------------------------------------------
# Input directories
# ---------------------------------------------------------------------------
# PS3RECOMP_DIR  the patched ps3recomp SDK checkout
# RECOMP_DIR     tools/ppu_lifter.py output: ppu_recomp.h and the lifted sources
# SPU_DIR        tools/build_spu_workloads.py output: <image>/spu_recomp.c
set(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ps3recomp" CACHE PATH
    "ps3recomp SDK checkout")
set(RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/work/recompiled" CACHE PATH
    "Directory holding ppu_recomp.h and the lifted PPU sources")
set(SPU_DIR "${CMAKE_CURRENT_SOURCE_DIR}/work/spu_lifted" CACHE PATH
    "Directory holding the lifted SPU images (<SPU_DIR>/<image>/spu_recomp.c)")
get_filename_component(PS3RECOMP_DIR "${PS3RECOMP_DIR}" ABSOLUTE)
get_filename_component(RECOMP_DIR "${RECOMP_DIR}" ABSOLUTE)
get_filename_component(SPU_DIR "${SPU_DIR}" ABSOLUTE)

message(STATUS "ps3recomp SDK:   ${PS3RECOMP_DIR}")
message(STATUS "Lifted output:   ${RECOMP_DIR}")

if(NOT EXISTS "${PS3RECOMP_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "No ps3recomp SDK in ${PS3RECOMP_DIR}. Check out the revision named in "
        "sdk-pins.json there, or pass -DPS3RECOMP_DIR=<checkout>.")
endif()
if(NOT EXISTS "${RECOMP_DIR}/ppu_recomp.h")
    message(FATAL_ERROR
        "No ppu_recomp.h in ${RECOMP_DIR}. Run tools/ppu_lifter.py from the SDK "
        "and place its output there, or pass -DRECOMP_DIR=<directory>.")
endif()

file(GLOB RECOMP_SOURCES CONFIGURE_DEPENDS
    "${RECOMP_DIR}/*.c"
    "${RECOMP_DIR}/*.cpp"
)
# A curated NID table kept beside the lift is added by name below.
list(FILTER RECOMP_SOURCES EXCLUDE REGEX "/ppu_hle_nids\\.cpp$")
if(NOT RECOMP_SOURCES)
    message(FATAL_ERROR "${RECOMP_DIR} has a ppu_recomp.h but no lifted .c or .cpp beside it.")
endif()
list(LENGTH RECOMP_SOURCES RECOMP_SOURCE_COUNT)
message(STATUS "Lifted sources:  ${RECOMP_SOURCE_COUNT} file(s)")

# ---------------------------------------------------------------------------
# Renderer selection and the ps3recomp runtime library
# ---------------------------------------------------------------------------
# These cache entries precede add_subdirectory so that they, and not the SDK's
# own OFF default, decide the backend. BaiserRSXRenderer also needs
# -DPS3RECOMP_BAISER_DIR=<checkout>; -DPS3RECOMP_RSX_BAISER=OFF selects the
# SDK's D3D12 backend instead.
if(WIN32)
    option(PS3RECOMP_RSX_BAISER "Draw with BaiserRSXRenderer" ON)
endif()
set(BRR_DXC_DLL "" CACHE FILEPATH
    "Optional dxcompiler.dll to place beside the executable for brr_shader_compiler")

add_subdirectory("${PS3RECOMP_DIR}" "${CMAKE_BINARY_DIR}/ps3recomp_sdk"
                 EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# HLE NID table
# ---------------------------------------------------------------------------
# Maps each firmware import NID onto its runtime handler. A curated table
# beside the lift wins; otherwise the SDK's every-module table is generated.
if(EXISTS "${RECOMP_DIR}/ppu_hle_nids.cpp")
    set(HLE_NID_TABLE "${RECOMP_DIR}/ppu_hle_nids.cpp")
    message(STATUS "HLE NID table:   ${HLE_NID_TABLE}")
else()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(HLE_NID_TABLE "${CMAKE_CURRENT_BINARY_DIR}/ppu_hle_nids.cpp")
    file(GLOB_RECURSE HLE_NID_SOURCES CONFIGURE_DEPENDS "${PS3RECOMP_DIR}/libs/*.c")
    # The list is itself a dependency, so a deleted module also regenerates.
    set(HLE_NID_SOURCE_LIST "${CMAKE_CURRENT_BINARY_DIR}/hle_nid_sources.txt")
    file(GENERATE OUTPUT "${HLE_NID_SOURCE_LIST}" CONTENT "${HLE_NID_SOURCES}\n")
    add_custom_command(
        OUTPUT "${HLE_NID_TABLE}"
        COMMAND "${Python3_EXECUTABLE}" "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                --out "${HLE_NID_TABLE}" --all
        DEPENDS "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                "${PS3RECOMP_DIR}/tools/nid_database.py"
                ${HLE_NID_SOURCES} "${HLE_NID_SOURCE_LIST}"
        COMMENT "Generating the HLE NID -> handler table"
        VERBATIM)
    message(STATUS "HLE NID table:   generated (every module)")
endif()

# ---------------------------------------------------------------------------
# Lifted SPU images (optional)
# ---------------------------------------------------------------------------
option(PORT_ENABLE_SPU "Compile and register the lifted SPU images" ON)
set(SPU_SOURCES "")
if(PORT_ENABLE_SPU)
    file(GLOB SPU_LIFTED CONFIGURE_DEPENDS "${SPU_DIR}/*/spu_recomp.c")
    if(SPU_LIFTED)
        list(LENGTH SPU_LIFTED SPU_IMAGE_COUNT)
        message(STATUS "Lifted SPU:      ${SPU_IMAGE_COUNT} image(s)")
        # spu_dispatch_mt.c is left out of the runtime library on purpose: the
        # game build compiles it with Clang so that its tail calls are guaranteed.
        list(APPEND SPU_SOURCES ${SPU_LIFTED}
             "${PS3RECOMP_DIR}/runtime/spu/spu_dispatch_mt.c")
        # Generated registration units; each is optional.
        foreach(gen IN ITEMS spu_workloads.c jobmods_register.c taskset_policy_bytes.c)
            if(EXISTS "${SPU_DIR}/${gen}")
                list(APPEND SPU_SOURCES "${SPU_DIR}/${gen}")
            else()
                message(STATUS "  (no ${gen} -- not registered)")
            endif()
        endforeach()
    else()
        message(STATUS "Lifted SPU:      none found in ${SPU_DIR}")
    endif()
endif()

# ---------------------------------------------------------------------------
# The game executable
# ---------------------------------------------------------------------------
# The PPU boot scaffold includes the generated ppu_recomp.h, so it is compiled
# here against this lift rather than taken from the runtime library.
set(PS3RECOMP_SCAFFOLD
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp"
)

# Title-specific HLE handlers. They call into the SDK libraries, whose headers
# are included as <module>/<header>. The path is set on these files alone so
# that the lifted sources keep their compile command.
set(NEP_HLE_SOURCES
    src/stubs.cpp
    src/hle_font.cpp
    src/hle_fs_stream.cpp
    src/hle_l10n.cpp
)
set_source_files_properties(${NEP_HLE_SOURCES} PROPERTIES
    INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs")

add_executable(${PROJECT_NAME}
    src/main.cpp
    ${NEP_HLE_SOURCES}
    src/port_extension.cpp
    ${PS3RECOMP_SCAFFOLD}
    ${HLE_NID_TABLE}
    ${RECOMP_SOURCES}
    ${SPU_SOURCES}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${RECOMP_DIR}"
    "${PS3RECOMP_DIR}/include"
    "${PS3RECOMP_DIR}/runtime/ppu"
    "${PS3RECOMP_DIR}/runtime/spu"
    "${PS3RECOMP_DIR}/runtime/memory"
    "${PS3RECOMP_DIR}/runtime/syscalls"
    "${PS3RECOMP_DIR}/runtime/platform"
    "${PS3RECOMP_DIR}/libs/video"
)

target_link_libraries(${PROJECT_NAME} PRIVATE ps3recomp_runtime)
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE dbghelp user32 gdi32 winmm)
endif()

# The runtime carries C++, so the C++ driver performs the final link.
set_target_properties(${PROJECT_NAME} PROPERTIES LINKER_LANGUAGE CXX)

# ---------------------------------------------------------------------------
# Compiler flags
# ---------------------------------------------------------------------------
# Three semantics matter to lifted code: signed overflow wraps (PPC arithmetic
# is spelt as signed C arithmetic), type punning is allowed, and a separate
# multiply and add are never fused. The -O1 applies only to a build type that
# sets no optimisation level of its own, which would otherwise mean -O0.
set(NEP_NO_OPT_LEVEL "$<NOT:$<CONFIG:Debug,Release,RelWithDebInfo,MinSizeRel>>")
if(NEP_CLANG_CL)
    # GNU spellings go through /clang:. A bare -ffp-contract=off is an unknown
    # argument here: clang-cl warns, ignores it and leaves contraction on. /W3
    # rather than -Wall, which clang-cl reads as -Weverything.
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W3
        /Zc:__cplusplus
        /clang:-fwrapv
        /clang:-fno-strict-aliasing
        /clang:-ffp-contract=off
        $<${NEP_NO_OPT_LEVEL}:/clang:-O1>
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
elseif(MSVC)
    # cl.exe: the SDK warns that this configuration is unsupported.
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W3 /wd4100 /wd4244 /wd4267
        /Zc:__cplusplus
        /experimental:c11atomics
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE
        -Wall -Wextra -Wno-unused-parameter
        -fwrapv
        -fno-strict-aliasing
        $<${NEP_NO_OPT_LEVEL}:-O1>
    )
endif()

# Lifted PPU units: warnings off (generated code), and /bigobj because one file
# can pass the section limit of the default COFF object format.
if(MSVC)
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/w;/bigobj")
else()
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-w;-ffp-contract=off")
endif()

# Lifted SPU units: small and decode-hot, so always fully optimised.
# SPU_USE_DISPATCH_MT routes indirect branches through spu_dispatch_mt.c.
if(SPU_SOURCES)
    if(MSVC)
        set(SPU_OPT_FLAG "/O2")
    else()
        set(SPU_OPT_FLAG "-O2")
    endif()
    set_source_files_properties(${SPU_SOURCES} PROPERTIES
        INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu"
        COMPILE_DEFINITIONS SPU_USE_DISPATCH_MT
        COMPILE_OPTIONS "${SPU_OPT_FLAG}")
endif()

# ---------------------------------------------------------------------------
# Shader compiler helper (BaiserRSXRenderer)
# ---------------------------------------------------------------------------
# The renderer looks for brr_shader_compiler and dxcompiler.dll beside the
# running executable and nowhere else.
if(PS3RECOMP_RSX_BAISER AND TARGET brr_shader_compiler)
    add_dependencies(${PROJECT_NAME} brr_shader_compiler)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:brr_shader_compiler>" "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
        COMMENT "Copying brr_shader_compiler beside ${PROJECT_NAME}"
        VERBATIM)
    if(BRR_DXC_DLL AND EXISTS "${BRR_DXC_DLL}")
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${BRR_DXC_DLL}" "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
            COMMENT "Copying the DirectX Shader Compiler beside ${PROJECT_NAME}"
            VERBATIM)
    elseif(BRR_DXC_DLL)
        message(WARNING "BRR_DXC_DLL does not exist and is not copied: ${BRR_DXC_DLL}")
    else()
        message(STATUS "BRR_DXC_DLL:     not set; dxcompiler.dll must be placed beside the executable")
    endif()
endif()

# ---------------------------------------------------------------------------
# Build extensions (optional; see cmake/PortExtensions.cmake)
# ---------------------------------------------------------------------------
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PortExtensions.cmake")
port_apply_extensions(${PROJECT_NAME})
