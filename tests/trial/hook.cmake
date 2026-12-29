# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Adds the trial to a build of the game without a line in the game's own files (#2457):
#   -DCMAKE_PROJECT_OpenMOO2_INCLUDE=tests/trial/hook.cmake -DVCPKG_MANIFEST_DIR=tests/trial
cmake_language(DEFER CALL add_subdirectory "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_BINARY_DIR}/trial")
