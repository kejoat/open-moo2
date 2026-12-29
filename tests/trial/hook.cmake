# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Adds the trial to a build of the game without a line in the game's own files (#2457):
#   -DCMAKE_PROJECT_OpenMOO2_INCLUDE=tests/trial/hook.cmake -DVCPKG_MANIFEST_DIR=tests/trial
# It is read right after project(): the modules of the game do not exist yet, so the trial links them by their names.
set(TRIAL_WITH_GAME ON)
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_BINARY_DIR}/trial")
