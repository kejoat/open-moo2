# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# GameNetworkingSockets for the trial of #2457 (docs/design/network-library.md): the project's release, the same archive
# and hash as in vcpkg's own recipe, which knows only OpenSSL. Always static, without tools, tests and the way through
# routers (ICE), so that it asks no server for anything.
# SHA-256: 4091ddcb5285134d5d0e97385ae4792b828e5b103c8ae2c79652dc7d177366d9
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO ValveSoftware/GameNetworkingSockets
    REF "v${VERSION}"
    SHA512 b044010aad017804e1b16b5664431e56f59feb35284adaedfd35f518251e8d8abeb3a29d3d273dea57bde63af63b4b3dd54d2cb2712d28975373b54b640da611
    HEAD_REF master
)

# Its own switch, off: else it writes a log file with addresses when the environment names a level for it.
vcpkg_replace_string("${SOURCE_PATH}/src/steamnetworkingsockets/steamnetworkingsockets_internal.h"
    "#if !IsConsole()\n\t#define STEAMNETWORKINGSOCKETS_ENABLE_SYSTEMSPEW"
    "#if 0\n\t#define STEAMNETWORKINGSOCKETS_ENABLE_SYSTEMSPEW")

if("sodium" IN_LIST FEATURES)
    set(crypto libsodium)
    # Its own search looks for the project's binary packages; vcpkg's library is found by its own file.
    file(COPY_FILE "${CMAKE_CURRENT_LIST_DIR}/../../cmake/Findsodium.cmake" "${SOURCE_PATH}/cmake/Findsodium.cmake")
else()
    set(crypto OpenSSL)
endif()
string(COMPARE EQUAL "${VCPKG_CRT_LINKAGE}" "static" static_crt)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DUSE_CRYPTO=${crypto}
        -DUSE_CRYPTO25519=${crypto}
        -DENABLE_ICE=OFF
        -DBUILD_STATIC_LIB=ON
        -DBUILD_SHARED_LIB=OFF
        -DMSVC_CRT_STATIC=${static_crt}
        -DProtobuf_USE_STATIC_LIBS=ON  # without it nothing links on Windows: it looks for protobuf in a DLL
        -DBUILD_TESTS=OFF
        -DBUILD_EXAMPLES=OFF
        -DBUILD_TOOLS=OFF
    MAYBE_UNUSED_VARIABLES
        MSVC_CRT_STATIC
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME GameNetworkingSockets CONFIG_PATH lib/cmake/GameNetworkingSockets)
vcpkg_fixup_pkgconfig()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE" "${SOURCE_PATH}/src/external/sha1-wpa/README")
