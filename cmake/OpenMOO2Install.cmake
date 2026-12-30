# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Install layout of a release (ADR 0010, issue #292), the input of the Windows setup and the Linux AppImage
# (packaging/, docs/building.md "Release packages"): `cmake --install <build> --prefix <stage>` gives
#
#   bin/openmoo2[.exe], bin/openmoo2-tool[.exe]   the game and the tool for fans (import, lbx, save ...)
#   bin/*.dll                                      Windows: the MSVC runtime, app-local
#   bin/OpenAL32.dll or lib/libopenal.so.1         OpenAL Soft (#1878), a file the player can exchange
#   data/rules/                                    the rule tables (the program looks for data/rules above its folder)
#   data/campaigns/                                the campaigns that come with the program (the tutorial)
#   share/doc/OpenMOO2/                            LICENSE, COMMERCIAL.md, THIRD_PARTY_NOTICES.md, README.txt
#   share/doc/OpenMOO2/licenses/<port>.txt         the licence of every vcpkg library in the build
#   share/applications/openmoo2.desktop            Linux: desktop entry with the Classic action
#   share/icons/hicolor/<n>x<n>/apps/openmoo2.png  Linux: the app icon
#
# No game data: the player imports an own copy on the first start (docs/installation.md). No openmoo2.ini and no logs
# either: the program writes them itself, and an update must never replace the player's (docs/configuration.md).
include(GNUInstallDirs)

install(TARGETS openmoo2 openmoo2-tool RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# Its name and place are those that platform::spatial_library_file looks for.
if(WIN32)
    install(FILES "${OPENMOO2_SPATIAL_FILE}" DESTINATION ${CMAKE_INSTALL_BINDIR} RENAME "${OPENMOO2_SPATIAL_NAME}")
elseif(NOT APPLE)
    install(FILES "${OPENMOO2_SPATIAL_FILE}" DESTINATION lib RENAME "${OPENMOO2_SPATIAL_NAME}")
endif()
install(DIRECTORY data/rules DESTINATION data)
install(DIRECTORY data/campaigns DESTINATION data)
# The readme of a package is its own short text: the repository's README links into folders a package does not have.
install(FILES LICENSE COMMERCIAL.md THIRD_PARTY_NOTICES.md packaging/README.txt DESTINATION ${CMAKE_INSTALL_DOCDIR})

if(UNIX AND NOT APPLE)
    install(FILES packaging/linux/openmoo2.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    foreach(size IN ITEMS 16 24 32 48 64 128 256 512)
        install(FILES packaging/icon/openmoo2-${size}.png RENAME openmoo2.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps)
    endforeach()
endif()

# Licence texts of the libraries linked into the programs, exactly as vcpkg recorded them for this build. Catch2,
# vcpkg's own helper ports and xcb-util-m4 are build tools, not part of the programs (the same list: packaging/contents.py).
if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
    file(GLOB openmoo2_port_licences "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/*/copyright")
    foreach(licence IN LISTS openmoo2_port_licences)
        get_filename_component(port_dir "${licence}" DIRECTORY)
        get_filename_component(port "${port_dir}" NAME)
        if(port MATCHES "^(catch2|xcb-util-m4|vcpkg-.*)$")
            continue()
        endif()
        install(FILES "${licence}" DESTINATION "${CMAKE_INSTALL_DOCDIR}/licenses" RENAME "${port}.txt")
    endforeach()
else()
    message(WARNING "not a vcpkg build: the release layout will lack the third-party licence texts")
endif()

# Windows: the Visual C++ runtime DLLs next to the programs (app-local, no separate redistributable to install).
if(MSVC AND NOT OPENMOO2_SANITIZE)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)  # the Universal CRT is part of Windows 10 and 11
    include(InstallRequiredSystemLibraries)
endif()
