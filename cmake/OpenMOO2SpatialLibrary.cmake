# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# OpenAL Soft (#1878, docs/design/spatial-sound.md) is never linked: the program loads its file when it is needed, so a
# player can exchange it (LGPL). Here: where vcpkg put the file and its headers, and the copy beside a program of the build.
set(openmoo2_libraries "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
if(WIN32)
    set(OPENMOO2_SPATIAL_NAME "OpenAL32.dll")
    set(OPENMOO2_SPATIAL_FILE "${openmoo2_libraries}/bin/OpenAL32.dll")
elseif(APPLE)
    set(OPENMOO2_SPATIAL_NAME "libopenal.1.dylib")
    set(OPENMOO2_SPATIAL_FILE "${openmoo2_libraries}/lib/libopenal.1.dylib")
else()
    set(OPENMOO2_SPATIAL_NAME "libopenal.so.1")
    set(OPENMOO2_SPATIAL_FILE "${openmoo2_libraries}/lib/libopenal.so.1")
endif()
set(OPENMOO2_SPATIAL_HEADERS "${openmoo2_libraries}/include")
if(NOT EXISTS "${OPENMOO2_SPATIAL_FILE}" OR NOT EXISTS "${OPENMOO2_SPATIAL_HEADERS}/AL/alext.h")
    message(FATAL_ERROR "OpenAL Soft is missing: ${OPENMOO2_SPATIAL_FILE} (vcpkg port openmoo2-openal)")
endif()
file(REAL_PATH "${OPENMOO2_SPATIAL_FILE}" OPENMOO2_SPATIAL_FILE)  # the file behind the links

# Beside the programs of this folder of the build.
function(openmoo2_spatial_library_here)
    configure_file("${OPENMOO2_SPATIAL_FILE}" "${CMAKE_CURRENT_BINARY_DIR}/${OPENMOO2_SPATIAL_NAME}" COPYONLY)
endfunction()
