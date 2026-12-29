# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# The target `sodium` that GameNetworkingSockets asks for, made of vcpkg's libsodium. Used while the library is built
# (the recipe puts this file into its sources) and by whoever links it.
find_package(unofficial-sodium CONFIG REQUIRED)
if(NOT TARGET sodium)
    add_library(sodium INTERFACE IMPORTED GLOBAL)
    target_link_libraries(sodium INTERFACE unofficial-sodium::sodium)
endif()
set(sodium_FOUND TRUE)
