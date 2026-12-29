# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Project-wide compiler settings (warnings as errors, sanitizers, debug-mode bounds checks) and the module function
# that enforces the layer order of ADR 0005. Adapted from OpenA4 (cmake/OpenA4Options.cmake).

option(OPENMOO2_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
set(OPENMOO2_SANITIZE "" CACHE STRING "Sanitizers to enable: empty, 'address', 'address,undefined', 'thread'")

# The code uses no C++20 modules: skip CMake's per-source dependency scan (a second preprocessor run per file that
# compiler caches cannot cache).
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# With a compiler cache (CMAKE_CXX_COMPILER_LAUNCHER) or OPENMOO2_EMBED_DEBUG_INFO=1: embed debug info in the objects
# (/Z7) instead of a shared PDB (/Zi), which sccache/ccache cannot handle. Read when a target is created (CMP0141).
if(MSVC AND ("$ENV{OPENMOO2_EMBED_DEBUG_INFO}" OR CMAKE_CXX_COMPILER_LAUNCHER))
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()

# The sanitizer build with clang links with lld where clang finds it: its big test program then needs much less memory
# than with the default linker, which matters on a runner with 16 GB (#2339). Reports keep function, file and line.
if(OPENMOO2_SANITIZE AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(CheckLinkerFlag)
    check_linker_flag(CXX -fuse-ld=lld OPENMOO2_HAS_LLD)
    if(OPENMOO2_HAS_LLD)
        add_link_options(-fuse-ld=lld)
    else()
        message(WARNING "lld not found: ${CMAKE_CXX_COMPILER} links with its default linker, which needs far more memory")
    endif()
endif()

# Applied to every OpenMOO2 target via openmoo2_configure_target().
function(openmoo2_configure_target target)
    if(MSVC)
        # /bigobj: large files have more sections than a normal object file can hold (C1128), e.g. app.cpp in Debug.
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc /bigobj)
        if(OPENMOO2_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
            -Wnon-virtual-dtor -Woverloaded-virtual -Wnull-dereference -Wimplicit-fallthrough)
        if(OPENMOO2_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
            # GCC's -Wnull-dereference, -Warray-bounds and -Wmaybe-uninitialized (std::optional) give false positives
            # inside libstdc++ once the optimiser
            # inlines it (release builds); keep them as warnings there. Debug builds still treat them as errors.
            if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
                target_compile_options(${target} PRIVATE
                    $<$<NOT:$<CONFIG:Debug>>:-Wno-error=null-dereference>
                    $<$<NOT:$<CONFIG:Debug>>:-Wno-error=array-bounds>
                    $<$<NOT:$<CONFIG:Debug>>:-Wno-error=maybe-uninitialized>)
            endif()
        endif()
    endif()

    # What is shipped carries no folder of the machine that built it (#292): source paths (log lines, assertions) start
    # at the repository root, and the program names its symbol file without its folder.
    file(TO_NATIVE_PATH "${PROJECT_SOURCE_DIR}/" source_root)
    if(MSVC)
        # With a minus sign: sccache takes an unknown word with a slash for a second source file and caches nothing (#1815).
        target_compile_options(${target} PRIVATE "$<$<NOT:$<CONFIG:Debug>>:-d1trimfile:${source_root}>")
        target_link_options(${target} PRIVATE "$<$<NOT:$<CONFIG:Debug>>:LINKER:/PDBALTPATH:%_PDB%>")
    else()
        target_compile_options(${target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:-ffile-prefix-map=${source_root}=>)
    endif()

    # Bounds-checked standard containers in debug builds.
    if(NOT MSVC)
        target_compile_definitions(${target} PRIVATE $<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>)
    endif()

    if(OPENMOO2_SANITIZE)
        if(MSVC)
            # MSVC supports AddressSanitizer only. Its container annotations must match all linked libraries;
            # vcpkg builds the dependencies without ASan, so the annotations are switched off everywhere.
            target_compile_options(${target} PRIVATE /fsanitize=address)
            target_compile_definitions(${target} PRIVATE
                _DISABLE_STRING_ANNOTATION _DISABLE_VECTOR_ANNOTATION _DISABLE_OPTIONAL_ANNOTATION)
        else()
            target_compile_options(${target} PRIVATE -fsanitize=${OPENMOO2_SANITIZE} -fno-omit-frame-pointer
                                                     -fno-sanitize-recover=all)
            target_link_options(${target} PRIVATE -fsanitize=${OPENMOO2_SANITIZE})
        endif()
    endif()
endfunction()

# Layer order of ADR 0005: a module may link only modules of a strictly lower layer. `platform` is the only module
# that links SDL3 (checked by scripts/ci/check_layers.py). `ui` draws into render's canvas, so it sits one step above
# render, beside platform (neither uses the other; #61, docs/design/ui-screens.md). Keep this table in sync with that
# script.
set(OPENMOO2_LAYER_core 0)
set(OPENMOO2_LAYER_formats 1)
set(OPENMOO2_LAYER_sim 2)
set(OPENMOO2_LAYER_package 2)
set(OPENMOO2_LAYER_content 3)
set(OPENMOO2_LAYER_save 3)
set(OPENMOO2_LAYER_campaign 3)
set(OPENMOO2_LAYER_mods 3)
set(OPENMOO2_LAYER_scripting 2)
set(OPENMOO2_LAYER_editor 4)
set(OPENMOO2_LAYER_render 4)
set(OPENMOO2_LAYER_ui 5)
set(OPENMOO2_LAYER_audio 4)
set(OPENMOO2_LAYER_platform 5)
set(OPENMOO2_LAYER_net 5)
set(OPENMOO2_LAYER_app 6)
set(OPENMOO2_LAYER_cli 6)
set(OPENMOO2_LAYER_viewer 6)

# Declares a module library openmoo2_<name> (alias openmoo2::<name>) with include/ as public include dir and registers
# it for the test executable. Without SOURCES it is an INTERFACE library (an empty layer).
#   openmoo2_add_module(core SOURCES src/a.cpp ... [DEPS openmoo2::other ...])
function(openmoo2_add_module name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEPS" ${ARGN})
    if(NOT DEFINED OPENMOO2_LAYER_${name})
        message(FATAL_ERROR "openmoo2_add_module: unknown module '${name}'; add it to the layer table in "
                            "cmake/OpenMOO2Options.cmake and scripts/ci/check_layers.py (ADR 0005)")
    endif()
    foreach(dep IN LISTS ARG_DEPS)
        if(dep MATCHES "^openmoo2::(.+)$")
            set(dep_name "${CMAKE_MATCH_1}")
            if(NOT DEFINED OPENMOO2_LAYER_${dep_name})
                message(FATAL_ERROR "module '${name}' links unknown module '${dep}'")
            endif()
            if(NOT OPENMOO2_LAYER_${dep_name} LESS OPENMOO2_LAYER_${name})
                message(FATAL_ERROR "layer violation: module '${name}' (layer ${OPENMOO2_LAYER_${name}}) links "
                                    "'${dep}' (layer ${OPENMOO2_LAYER_${dep_name}}); lower layers never link "
                                    "higher or equal ones (ADR 0005)")
            endif()
        endif()
    endforeach()

    if(ARG_SOURCES)
        add_library(openmoo2_${name} STATIC ${ARG_SOURCES})
        target_include_directories(openmoo2_${name} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
        if(ARG_DEPS)
            target_link_libraries(openmoo2_${name} PUBLIC ${ARG_DEPS})
        endif()
        openmoo2_configure_target(openmoo2_${name})
    else()
        add_library(openmoo2_${name} INTERFACE)
        target_include_directories(openmoo2_${name} INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
        if(ARG_DEPS)
            target_link_libraries(openmoo2_${name} INTERFACE ${ARG_DEPS})
        endif()
    endif()
    add_library(openmoo2::${name} ALIAS openmoo2_${name})
    set_property(GLOBAL APPEND PROPERTY OPENMOO2_MODULE_TARGETS openmoo2_${name})
endfunction()
