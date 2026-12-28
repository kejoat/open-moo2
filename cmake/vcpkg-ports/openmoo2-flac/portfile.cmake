# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# libFLAC (own music and sounds as FLAC, #2091, docs/design/own-sounds.md): the reader of the project's own release and
# nothing else, unchanged. Only its sources are put in place here: src/formats compiles them with our own switches, so
# the memory check and the fuzzer see them. Left out: the writer, the code that changes the notes in a file (both have
# open security notices of 2026), Ogg, the variants for single processors and all programs, which have another licence.
# The same archive (same hash) lies at both addresses.
# A new version: `version-semver` in vcpkg.json, the hash below, THIRD_PARTY_NOTICES.md (docs/release.md).
set(VCPKG_BUILD_TYPE release)  # no library, so nothing for debug

# SHA-256: f2c1c76592a82ffff8413ba3c4a1299b6c7ab06c734dee03fd88630485c2b920
vcpkg_download_distfile(ARCHIVE
    URLS "https://github.com/xiph/flac/releases/download/${VERSION}/flac-${VERSION}.tar.xz"
         "https://downloads.xiph.org/releases/flac/flac-${VERSION}.tar.xz"
    FILENAME "flac-${VERSION}.tar.xz"
    SHA512 34c9193b804e990b0828a5759e4d7ef1d1859174262d3b305d03e65285edb35c7f429e8071d9dd2c6da0c16e842b40b439bf215704636ae15dd5886151f0d17a
)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}")

set(library "${SOURCE_PATH}/src/libFLAC")
set(target "${CURRENT_PACKAGES_DIR}/include/openmoo2-flac")
foreach(name IN ITEMS bitmath bitreader cpu crc fixed format lpc md5 memory stream_decoder)
    file(INSTALL "${library}/${name}.c" DESTINATION "${target}")
endforeach()
# The second one belongs to the writer, but lpc.c includes it.
file(INSTALL "${library}/deduplication/bitreader_read_rice_signed_block.c"
             "${library}/deduplication/lpc_compute_autocorrelation_intrin.c" DESTINATION "${target}/deduplication")
foreach(name IN ITEMS bitmath bitreader cpu crc fixed float format lpc macros md5 memory)
    file(INSTALL "${library}/include/private/${name}.h" DESTINATION "${target}/private")
endforeach()
file(INSTALL "${library}/include/protected/stream_decoder.h" DESTINATION "${target}/protected")
foreach(name IN ITEMS alloc compat endswap win_utf8_io)
    file(INSTALL "${SOURCE_PATH}/include/share/${name}.h" DESTINATION "${target}/share")
endforeach()
foreach(name IN ITEMS assert export format ordinals stream_decoder)
    file(INSTALL "${SOURCE_PATH}/include/FLAC/${name}.h" DESTINATION "${target}/FLAC")
endforeach()

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/COPYING.Xiph")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
