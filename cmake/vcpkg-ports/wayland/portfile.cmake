# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# The title bar of the window on GNOME (#1578). GNOME draws none for a program on Wayland; SDL then asks the library
# libdecor of the player's system, which it loads when it runs. To compile that in, SDL's recipe (sdl3, feature
# wayland-libdecor) wants the package libdecor-0-dev on the build machine, which the image of our Linux builds lacks.
# SDL needs two things of it only: the header, and the file name of the library. Both come from here.
#
# Why the port is called wayland: sdl3 depends on it, so it is there before SDL is configured, and vcpkg's own port of
# this name is empty on Linux (it says "should be provided by your system"). SDL itself stays the one of vcpkg's
# baseline. Nothing of libdecor becomes part of the program but the declarations of the header.
# A new version: `version` in vcpkg.json, the hash below (docs/release.md).
set(VCPKG_BUILD_TYPE release)  # no library, so nothing for debug

# SHA-256: bb85696fea29eea7f7c78cdddacbc02e6234a0ac94f5d331e7f36eedb5f52cfa
vcpkg_download_distfile(HEADER
    URLS "https://gitlab.freedesktop.org/libdecor/libdecor/-/raw/${VERSION}/src/libdecor.h"
         "https://sources.debian.org/data/main/libd/libdecor-0/${VERSION}-1/src/libdecor.h"
    FILENAME "libdecor-${VERSION}.h"
    SHA512 838d324a1975f1a9d265c6d7567a9fc51710348167c78c8b45d8dca439d8fc1d0bd0aec9f3868962e84bec5b72b945016a13df36e9ce76b11a396681fac1c964
)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/libdecor-0" RENAME "libdecor.h")

# SDL reads the name it loads from the file that "libdecor-0.so" points to. An empty file is enough: nothing links it,
# and it lies apart from the libraries, so nothing finds it by accident.
set(names "${CURRENT_PACKAGES_DIR}/share/${PORT}/libdecor")
file(WRITE "${names}/libdecor-0.so.0" "")
file(CREATE_LINK "libdecor-0.so.0" "${names}/libdecor-0.so" SYMBOLIC)
file(WRITE "${CURRENT_PACKAGES_DIR}/share/pkgconfig/libdecor-0.pc"
"prefix=\${pcfiledir}/../..
Name: libdecor
Description: header of libdecor; the library is loaded from the player's system
Version: ${VERSION}
Cflags: -I\${prefix}/include/libdecor-0
Libs: -L\${prefix}/share/${PORT}/libdecor -ldecor-0
")

# The licence is the comment at the beginning of the header.
file(READ "${HEADER}" text)
string(REGEX MATCH "Copyright.*SOFTWARE\\." licence "${text}")
string(REPLACE "\n * " "\n" licence "${licence}")
string(REPLACE "\n *" "\n" licence "${licence}")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright" "libdecor ${VERSION} (header)\n\n${licence}\n")
