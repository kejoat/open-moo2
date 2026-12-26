# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Wuffs (readers of picture files, #1177): the project's own release file, one C file, unchanged. Only the file is put in
# place here: src/formats compiles the parts we need with our own switches, so the memory check and the fuzzer see it.
# Who compiles it: MSVC must not optimise it, because with /O2 it drops a check for the end of the data (docs/design/
# own-pictures.md, "A check that the compiler dropped"); src/formats/src/wuffs_library.cpp sees to that in every build.
# The same file (same hash) lies in google/wuffs, folder release/c.
# A new version: `version-semver` in vcpkg.json, both hashes below, THIRD_PARTY_NOTICES.md (docs/release.md).
set(VCPKG_BUILD_TYPE release)  # no library, so nothing for debug

# SHA-256: 5b2475dcc2488cace29dc9e62d94b509c2176b8a5e0529387c8c4d369784ad6b
vcpkg_download_distfile(SOURCE_FILE
    URLS "https://raw.githubusercontent.com/google/wuffs-mirror-release-c/v${VERSION}/release/c/wuffs-v0.4.c"
         "https://raw.githubusercontent.com/google/wuffs/v${VERSION}/release/c/wuffs-v0.4.c"
    FILENAME "wuffs-${VERSION}.c"
    SHA512 e3b448f6e20e570c82707ed1d7b47a3d7c16ac08e841b062ca7c04c7a4a28d20ec1b2ffa179ea2759227a62d1c2bd2a3774fb97f3e267e5cfca1104329c8bdba
)
vcpkg_download_distfile(LICENCE_FILE
    URLS "https://raw.githubusercontent.com/google/wuffs-mirror-release-c/v${VERSION}/LICENSE"
         "https://raw.githubusercontent.com/google/wuffs/v${VERSION}/LICENSE"
    FILENAME "wuffs-${VERSION}-LICENSE"
    SHA512 df4e0e8424019a8f94f80fc39997636e2bfa0960c70b5256ce401a149c5eb8803983f3d7429f1910387a9b081b16539f4bba3bf33950db00a73272cdb6f08ffa
)
file(INSTALL "${SOURCE_FILE}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/wuffs" RENAME "wuffs-v0.4.c")
vcpkg_install_copyright(FILE_LIST "${LICENCE_FILE}")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
