# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# The target `sodium` that GameNetworkingSockets asks for, made of vcpkg's libsodium. The recipe puts this file into the
# library's sources (its own search looks for the project's binary packages) and beside the installed configuration.
find_package(unofficial-sodium CONFIG REQUIRED)
if(NOT TARGET sodium)
    add_library(sodium INTERFACE IMPORTED GLOBAL)
    target_link_libraries(sodium INTERFACE unofficial-sodium::sodium)
endif()
set(sodium_FOUND TRUE)
