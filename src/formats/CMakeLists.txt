# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# formats: file formats of the original and generic value types of the data (no game rules). For now the
# 256-colour palette, the LBX container reader (#29), pictures/palettes/fonts of the LBX entries (#49) and the disc image readers (ISO 9660, BIN/CUE, IMG; #32), text/record tables and sound entries (#54), PNG (#61, moved from the viewer), Smacker 2 video (#57), zip archives and MDS/MDF images (#63); the other readers come with their work packages.
openmoo2_add_module(formats SOURCES src/palette.cpp src/lbx.cpp src/disc.cpp src/iso9660.cpp src/gfx_error.cpp src/picture.cpp
                      src/inflate.cpp
                      src/palette_entry.cpp src/font.cpp src/text.cpp src/sound.cpp src/own_sound.cpp src/own_name.cpp src/sound_decoder.cpp src/flac_sound.cpp src/ogg_sound.cpp src/png.cpp src/zip.cpp src/smk.cpp
                      src/picture_file.cpp src/wuffs_library.cpp src/own_picture.cpp src/picture_place.cpp
                      DEPS openmoo2::core)

# Wuffs reads the player's own pictures that are no PNG (#1177). It comes as one source file (cmake/vcpkg-ports), compiled
# here in wuffs_library.cpp and used in picture_file.cpp alone; SYSTEM: its warnings are not ours.
find_path(WUFFS_INCLUDE_DIR "wuffs/wuffs-v0.4.c" REQUIRED)
target_include_directories(openmoo2_formats SYSTEM PRIVATE "${WUFFS_INCLUDE_DIR}")
if(NOT MSVC)
    # The library hands memset() a null pointer with the length 0 for an empty row (a packed BMP does it). Harmless, but
    # GCC and Clang may conclude from it that a pointer is not null and drop checks: the first option forbids that in every
    # build, so the memory check need not refuse it in this one file.
    set(wuffs_options -fno-delete-null-pointer-checks)
    if(OPENMOO2_SANITIZE MATCHES "undefined")
        list(APPEND wuffs_options -fno-sanitize=nonnull-attribute)
    endif()
    set_property(SOURCE src/wuffs_library.cpp APPEND PROPERTY COMPILE_OPTIONS ${wuffs_options})
endif()

# libFLAC reads own music and sounds that are FLAC (#2091). Its sources (cmake/vcpkg-ports/openmoo2-flac) become a library
# here and not in the package manager, so that the memory check and the fuzzer see them; used in flac_sound.cpp alone.
# The plain code on every processor: what the fuzzer tests on Linux is what runs on Windows. No Ogg, no files.
find_path(FLAC_SOURCE_DIR "openmoo2-flac/stream_decoder.c" REQUIRED)
set(flac_dir "${FLAC_SOURCE_DIR}/openmoo2-flac")
set(OPENMOO2_FLAC_SOURCES src/flac_no_files.c)
foreach(name IN ITEMS bitmath bitreader cpu crc fixed format lpc md5 memory stream_decoder)
    list(APPEND OPENMOO2_FLAC_SOURCES "${flac_dir}/${name}.c")
endforeach()
file(STRINGS "${PROJECT_SOURCE_DIR}/cmake/vcpkg-ports/openmoo2-flac/vcpkg.json" flac_version REGEX "version-semver")
string(REGEX MATCH "[0-9]+\\.[0-9.]+" flac_version "${flac_version}")
set(OPENMOO2_FLAC_DEFINITIONS "PACKAGE_VERSION=\"${flac_version}\"" FLAC__NO_DLL FLAC__NO_ASM FLAC__HAS_OGG=0 FLAC__HAS_X86INTRIN=0
    FLAC__HAS_NEONINTRIN=0 FLAC__HAS_A64NEONINTRIN=0 ENABLE_64_BIT_WORDS=1 CPU_IS_BIG_ENDIAN=0 HAVE_STDINT_H HAVE_INTTYPES_H HAVE_LROUND=1)
if(MSVC)
    set(OPENMOO2_FLAC_OPTIONS /w /utf-8)
    list(APPEND OPENMOO2_FLAC_DEFINITIONS _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
else()
    # A damaged file makes its sums run over, which the library allows for: with -fwrapv that has one meaning everywhere.
    set(OPENMOO2_FLAC_OPTIONS -w -fwrapv)
    list(APPEND OPENMOO2_FLAC_DEFINITIONS _GNU_SOURCE HAVE_FSEEKO HAVE_BSWAP32 HAVE_BSWAP16)
endif()
add_library(openmoo2_flac STATIC ${OPENMOO2_FLAC_SOURCES})
target_include_directories(openmoo2_flac SYSTEM PUBLIC "${flac_dir}")
target_compile_definitions(openmoo2_flac PUBLIC FLAC__NO_DLL PRIVATE ${OPENMOO2_FLAC_DEFINITIONS})
target_compile_options(openmoo2_flac PRIVATE ${OPENMOO2_FLAC_OPTIONS})
if(OPENMOO2_SANITIZE)
    if(MSVC)
        target_compile_options(openmoo2_flac PRIVATE /fsanitize=address)
    else()
        target_compile_options(openmoo2_flac PRIVATE -fsanitize=${OPENMOO2_SANITIZE} -fno-omit-frame-pointer
                                                     -fno-sanitize-recover=all)
    endif()
endif()
target_link_libraries(openmoo2_formats PRIVATE openmoo2_flac)
if(UNIX)
    target_link_libraries(openmoo2_flac PRIVATE m)
endif()

# libvorbis reads those that are OGG, the same way: the sources of the reader (cmake/vcpkg-ports/openmoo2-vorbis) and our
# door in front of it, vorbis_reader.c, used in ogg_sound.cpp alone. DEBUG_MALLOC is the library's own name for "ask
# somebody else for memory": the door counts it.
find_path(VORBIS_SOURCE_DIR "openmoo2-vorbis/lib/synthesis.c" REQUIRED)
set(vorbis_dir "${VORBIS_SOURCE_DIR}/openmoo2-vorbis")
set(OPENMOO2_VORBIS_SOURCES src/vorbis_reader.c)
foreach(name IN ITEMS bitwise block codebook floor0 floor1 info lsp mapping0 mdct registry res0 sharedbook synthesis window)
    list(APPEND OPENMOO2_VORBIS_SOURCES "${vorbis_dir}/lib/${name}.c")
endforeach()
add_library(openmoo2_vorbis STATIC ${OPENMOO2_VORBIS_SOURCES})
target_include_directories(openmoo2_vorbis SYSTEM PRIVATE "${vorbis_dir}" "${vorbis_dir}/lib")
target_compile_definitions(openmoo2_vorbis PRIVATE DEBUG_MALLOC)
if(MSVC)
    target_compile_options(openmoo2_vorbis PRIVATE /w /utf-8)
    target_compile_definitions(openmoo2_vorbis PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(openmoo2_vorbis PRIVATE -w -fwrapv)
    target_compile_definitions(openmoo2_vorbis PRIVATE HAVE_ALLOCA_H)
endif()
if(OPENMOO2_SANITIZE)
    if(MSVC)
        target_compile_options(openmoo2_vorbis PRIVATE /fsanitize=address)
    else()
        target_compile_options(openmoo2_vorbis PRIVATE -fsanitize=${OPENMOO2_SANITIZE} -fno-omit-frame-pointer
                                                       -fno-sanitize-recover=all)
    endif()
endif()
target_link_libraries(openmoo2_formats PRIVATE openmoo2_vorbis)
if(UNIX)
    target_link_libraries(openmoo2_vorbis PRIVATE m)
endif()
