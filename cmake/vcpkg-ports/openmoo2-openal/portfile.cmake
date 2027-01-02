# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# OpenAL Soft (#1878, docs/design/spatial-sound.md): the project's own release, built small and always as a shared library,
# also where everything else is static: the licence (LGPL) wants a file the player can exchange. The program does not link it,
# src/platform/src/spatial_library.cpp loads it by its full path when it is needed.
# Left out: every way to a sound card and the file writer (it only gives us samples into memory), EAX, the tools, the
# examples, the sample settings and all files with head data except the set that is built in.
# newer-compilers.patch: two repairs that MSVC 14.5x and libc++ need, from the project itself (after 1.25.2) and from vcpkg.
# rooms-with-headphones.patch: two repairs of the project itself, made after 1.25.2 (4d4251a #1350, fc54133 #1359), which the echo of
# rooms needs with headphones. It goes with the next version, as the first one.
# no-settings-from-outside.patch, our own change: the library reads no setting files (alsoft.ini, alsoft.conf), no names of
# the environment (ALSOFT_...) and no .mhr files from folders. Else a file made for another game, or one of a stranger in
# the current folder, would change the sound of ours, on one PC only. OpenAL Soft has no switch for that.
# A new version: `version-semver` in vcpkg.json, the hash below, the patch, THIRD_PARTY_NOTICES.md (docs/release.md).
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_BUILD_TYPE release)  # a C interface: the debug builds of the program use the same file
# macOS (#2925): alc/alconfig.cpp calls CoreFoundation, and the library's own CMake links it only with the way to the
# sound card (CoreAudio), which is left out here.
if(VCPKG_TARGET_IS_OSX)
    string(APPEND VCPKG_LINKER_FLAGS " -framework CoreFoundation")
endif()

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO kcat/openal-soft
    REF ${VERSION}
    # SHA-256: fb27e5839aa11f0e5b9d33756965291fad5d6909ab928ea1f796f4a1a6877894
    SHA512 d3790aedce0bdb0b348b35f917dec0626de2486f5967c9160cf2d50d5c2a00ff264ff73133ac6a0aa9207e8e5042e5d4fcc663c1e733df8e733647e843c39b25
    HEAD_REF master
    PATCHES
        newer-compilers.patch
        no-settings-from-outside.patch
        rooms-with-headphones.patch
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DLIBTYPE=SHARED
        -DALSOFT_ENABLE_MODULES=OFF
        -DALSOFT_UPDATE_BUILD_VERSION=OFF
        -DALSOFT_DLOPEN=OFF
        -DALSOFT_EAX=OFF
        -DALSOFT_EMBED_HRTF_DATA=ON
        -DALSOFT_UTILS=OFF
        -DALSOFT_EXAMPLES=OFF
        -DALSOFT_TESTS=OFF
        -DALSOFT_INSTALL_CONFIG=OFF
        -DALSOFT_INSTALL_HRTF_DATA=OFF
        -DALSOFT_INSTALL_AMBDEC_PRESETS=OFF
        -DALSOFT_RTKIT=OFF
        -DALSOFT_BACKEND_PIPEWIRE=OFF
        -DALSOFT_BACKEND_PULSEAUDIO=OFF
        -DALSOFT_BACKEND_ALSA=OFF
        -DALSOFT_BACKEND_OSS=OFF
        -DALSOFT_BACKEND_SOLARIS=OFF
        -DALSOFT_BACKEND_SNDIO=OFF
        -DALSOFT_BACKEND_WASAPI=OFF
        -DALSOFT_BACKEND_DSOUND=OFF
        -DALSOFT_BACKEND_WINMM=OFF
        -DALSOFT_BACKEND_JACK=OFF
        -DALSOFT_BACKEND_COREAUDIO=OFF
        -DALSOFT_BACKEND_OBOE=OFF
        -DALSOFT_BACKEND_OPENSL=OFF
        -DALSOFT_BACKEND_PORTAUDIO=OFF
        -DALSOFT_BACKEND_SDL3=OFF
        -DALSOFT_BACKEND_SDL2=OFF
        -DALSOFT_BACKEND_WAVE=OFF
    MAYBE_UNUSED_VARIABLES
        ALSOFT_RTKIT
        ALSOFT_BACKEND_ALSA
        ALSOFT_BACKEND_OSS
        ALSOFT_BACKEND_SOLARIS
        ALSOFT_BACKEND_SNDIO
        ALSOFT_BACKEND_WASAPI
        ALSOFT_BACKEND_DSOUND
        ALSOFT_BACKEND_WINMM
)
vcpkg_cmake_install()
vcpkg_copy_pdbs()

# Nobody links it: only the file and its headers stay.
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/lib/cmake" "${CURRENT_PACKAGES_DIR}/lib/pkgconfig")

vcpkg_install_copyright(
    COMMENT "OpenAL Soft is used under the GNU Lesser General Public License, version 2.1. Parts of it are under the BSD 3-Clause and the MIT licence. The built-in head data come from the KEMAR measurements by Bill Gardner and Keith Martin, Copyright 1994 MIT Media Laboratory. OpenMOO2 has changed it, the patches lie beside the recipe in cmake/vcpkg-ports/openmoo2-openal."
    FILE_LIST
        "${CMAKE_CURRENT_LIST_DIR}/lgpl-2.1.txt"
        "${SOURCE_PATH}/COPYING"
        "${SOURCE_PATH}/BSD-3Clause"
        "${SOURCE_PATH}/LICENSE-pffft"
        "${SOURCE_PATH}/fmt-11.2.0/LICENSE"
        "${SOURCE_PATH}/gsl/LICENSE"
        "${SOURCE_PATH}/core/bs2b.h"
)
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
