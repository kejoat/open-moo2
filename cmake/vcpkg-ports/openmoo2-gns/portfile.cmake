# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# GameNetworkingSockets for network play (#2483, S189, docs/design/network-library.md): the project's release, the same
# archive and hash as in vcpkg's own recipe, which knows only OpenSSL. Always static, without tools, tests and the way
# through routers (ICE), so it asks no server for anything. Its code is not changed, only how it finds libsodium and that
# it takes no settings from outside.
# A new version: `version` in vcpkg.json, both hashes here, THIRD_PARTY_NOTICES.md; what to read first: docs/release.md.
# Tag v1.6.1 = commit d534c19aa760df3fb75fd20db13ba1932b8a5463
# SHA-256: 4091ddcb5285134d5d0e97385ae4792b828e5b103c8ae2c79652dc7d177366d9
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO ValveSoftware/GameNetworkingSockets
    REF "v${VERSION}"
    SHA512 b044010aad017804e1b16b5664431e56f59feb35284adaedfd35f518251e8d8abeb3a29d3d273dea57bde63af63b4b3dd54d2cb2712d28975373b54b640da611
)

file(COPY_FILE "${CMAKE_CURRENT_LIST_DIR}/Findsodium.cmake" "${SOURCE_PATH}/cmake/Findsodium.cmake")
# Whoever links the installed library finds libsodium with the same file.
vcpkg_replace_string("${SOURCE_PATH}/cmake/GameNetworkingSocketsConfig.cmake.in"
    "    find_dependency(sodium)"
    "    list(PREPEND CMAKE_MODULE_PATH \"\${CMAKE_CURRENT_LIST_DIR}\")\n    find_dependency(sodium)\n    list(POP_FRONT CMAKE_MODULE_PATH)")
# Its own switch, off: else it writes a log file with addresses when the environment names a level for it.
vcpkg_replace_string("${SOURCE_PATH}/src/steamnetworkingsockets/steamnetworkingsockets_internal.h"
    "#if !IsConsole()\n\t#define STEAMNETWORKINGSOCKETS_ENABLE_SYSTEMSPEW"
    "#if 0\n\t#define STEAMNETWORKINGSOCKETS_ENABLE_SYSTEMSPEW")
# When the text is gone in a new version, the line above only warns: then the build stops here.
file(READ "${SOURCE_PATH}/src/steamnetworkingsockets/steamnetworkingsockets_internal.h" switches)
string(FIND "${switches}" "#if 0\n\t#define STEAMNETWORKINGSOCKETS_ENABLE_SYSTEMSPEW" off)
if(off EQUAL -1)
    message(FATAL_ERROR "GameNetworkingSockets ${VERSION}: the switch for its log file has changed, look for ENABLE_SYSTEMSPEW")
endif()
string(COMPARE EQUAL "${VCPKG_CRT_LINKAGE}" "static" static_crt)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DUSE_CRYPTO=libsodium
        -DUSE_CRYPTO25519=libsodium
        -DENABLE_ICE=OFF
        -DBUILD_STATIC_LIB=ON
        -DBUILD_SHARED_LIB=OFF
        -DMSVC_CRT_STATIC=${static_crt}
        -DProtobuf_USE_STATIC_LIBS=ON  # else it looks for protobuf in a DLL on Windows, and nothing links
        -DBUILD_TESTS=OFF
        -DBUILD_EXAMPLES=OFF
        -DBUILD_TOOLS=OFF
    MAYBE_UNUSED_VARIABLES
        MSVC_CRT_STATIC
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME GameNetworkingSockets CONFIG_PATH lib/cmake/GameNetworkingSockets)
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/Findsodium.cmake" DESTINATION "${CURRENT_PACKAGES_DIR}/share/GameNetworkingSockets")
vcpkg_fixup_pkgconfig()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
# With libsodium it compiles a SHA-1 of the project wpa_supplicant, which has a notice of its own.
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE" "${SOURCE_PATH}/src/external/sha1-wpa/README")
