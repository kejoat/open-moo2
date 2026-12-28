# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# libvorbis and what it needs of libogg (own music and sounds as OGG, #2123, docs/design/own-sounds.md): the reader of the
# makers and nothing else. Only the sources are put in place here: src/formats compiles them with our own switches, so
# the memory check and the fuzzer see them. The last release of libvorbis is of 2020 and lacks repairs, so this is one
# fixed state of the project's own repository (decision S174); `version-date` is its day.
# Left out: vorbisfile, which jumps inside files (it has open security notices of 2026), the writer, and of libogg
# everything but its reader of bits: src/formats walks over the pages of a file itself.
# Four small repairs of our own, each with a test in tests/formats/ogg_sound_test.cpp. The project knows of all four
# (its reports 124, 148, 143 and 141, proposals 144, 148, 143 and 141), but has none of them yet:
#   book-dimensions.patch  a number of the header is checked before it is made smaller
#   floor-bits.patch       a strength may not have more bits than the number it goes into
#   long-codes.patch       the longest codes are read the same way on every system
#   far-positions.patch    positions near the end of 64 bits count as unknown
# A new state: REF, SHA512 and `version-date`, the patches anew (docs/release.md), THIRD_PARTY_NOTICES.md.
set(VCPKG_BUILD_TYPE release)  # no library, so nothing for debug

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO xiph/vorbis
    REF 1b75110b5a2754ba1931d82dd83cb822b266a21d
    # SHA-256: bd0f08c8a63debdce27dd71de7d953f9c92e410d1cfe263220bcb49fff2ab749
    SHA512 12cb662bcb06e735ba1ca93e946d14ca43bb600dfa4b2a6ae5dec27fe0f21aa7cb2f6c733e920b6fbe4c227fcece7ca4a8d522a228effafe4ad23be85bcb50cf
    HEAD_REF main
    PATCHES
        book-dimensions.patch
        floor-bits.patch
        long-codes.patch
        far-positions.patch
)
# libogg 1.3.6, the same archive (same hash) at both addresses.
# SHA-256: 5c8253428e181840cd20d41f3ca16557a9cc04bad4a3d04cce84808677fa1061
vcpkg_download_distfile(OGG_ARCHIVE
    URLS "https://github.com/xiph/ogg/releases/download/v1.3.6/libogg-1.3.6.tar.xz"
         "https://downloads.xiph.org/releases/ogg/libogg-1.3.6.tar.xz"
    FILENAME "libogg-1.3.6.tar.xz"
    SHA512 2168548e57e23fadca4aa66351214b23d699bc3aa47f5d065f8b583a3fe85c99333014a6aa38e4021b0e3750115b88258a6c00cac1e1496cdee5f12cdc633814
)
vcpkg_extract_source_archive(OGG_PATH ARCHIVE "${OGG_ARCHIVE}")

set(target "${CURRENT_PACKAGES_DIR}/include/openmoo2-vorbis")
foreach(name IN ITEMS block codebook floor0 floor1 info lsp mapping0 mdct registry res0 sharedbook synthesis window)
    file(INSTALL "${SOURCE_PATH}/lib/${name}.c" DESTINATION "${target}/lib")
endforeach()
foreach(name IN ITEMS backends bitrate codebook codec_internal envelope highlevel lookup lpc lsp masking mdct misc os psy
                      registry scales smallft window)
    file(INSTALL "${SOURCE_PATH}/lib/${name}.h" DESTINATION "${target}/lib")
endforeach()
file(INSTALL "${SOURCE_PATH}/include/vorbis/codec.h" DESTINATION "${target}/vorbis")
file(INSTALL "${OGG_PATH}/src/bitwise.c" DESTINATION "${target}/lib")
file(INSTALL "${OGG_PATH}/include/ogg/ogg.h" "${OGG_PATH}/include/ogg/os_types.h"
             "${CMAKE_CURRENT_LIST_DIR}/config_types.h" DESTINATION "${target}/ogg")

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/COPYING" "${OGG_PATH}/COPYING"
                        COMMENT "OpenMOO2 has changed libvorbis; the patches lie beside the recipe in cmake/vcpkg-ports/openmoo2-vorbis.")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
