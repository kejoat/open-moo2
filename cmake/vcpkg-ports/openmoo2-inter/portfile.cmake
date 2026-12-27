# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Inter, the free font for texts that are read and written for a long time (campaign editor, #1726, decision S101): the
# project's own font file, unchanged. The build only takes the shapes of its letters from it: src/ui/tools makes small
# pictures of them, which are compiled into the program. No font file is opened or shipped.
# The address names the commit of the release v4.1, so nobody can move it to another file.
# A new version: `version` in vcpkg.json, the commit and both hashes below, the SHA-256 in src/ui/CMakeLists.txt,
# THIRD_PARTY_NOTICES.md (docs/release.md).
set(VCPKG_BUILD_TYPE release)  # no library, so nothing for debug
set(INTER_COMMIT e3a3d4c57d5ecc01453a575621882a384c1995a3)

# SHA-256: 4989b125924991b90d05b2d16e0e388c48f7d5bb8b30539bbf9c755278d0ccaf
vcpkg_download_distfile(FONT_FILE
    URLS "https://raw.githubusercontent.com/rsms/inter/${INTER_COMMIT}/docs/font-files/InterVariable.ttf"
    FILENAME "inter-${VERSION}-InterVariable.ttf"
    SHA512 8bccd4ab36c74ef16927f6ca4a7acc385d1cb8133bbcd7ebb5fe4ef211e15fe23890ac50f2af7c47fceef511737a736fbc44c71688958896dfe37df1280d174b
)
vcpkg_download_distfile(LICENCE_FILE
    URLS "https://raw.githubusercontent.com/rsms/inter/${INTER_COMMIT}/LICENSE.txt"
    FILENAME "inter-${VERSION}-LICENSE.txt"
    SHA512 593d608d18186478ee378027cbf8ec480055862acdbd437626f3c36b65b61f08024ac90d2ce007d718e55a4134e61f6e9df46e18ccbd5fcd7499737ede288b2b
)
file(INSTALL "${FONT_FILE}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/openmoo2-inter" RENAME "InterVariable.ttf")
vcpkg_install_copyright(FILE_LIST "${LICENCE_FILE}")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
