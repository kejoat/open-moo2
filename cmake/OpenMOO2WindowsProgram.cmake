# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# Windows: what a shipped program carries besides its code (#292): the icon, the version in the file properties and a
# manifest that makes arguments, environment variables and paths UTF-8. Elsewhere nothing.
function(openmoo2_windows_program target description)
    if(NOT MSVC)
        return()
    endif()
    set(OPENMOO2_FILE_DESCRIPTION "${description}")
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc")
    configure_file("${PROJECT_SOURCE_DIR}/packaging/windows/openmoo2.rc.in" "${rc}" @ONLY)
    target_sources(${target} PRIVATE "${rc}" "${PROJECT_SOURCE_DIR}/packaging/windows/utf8.manifest")
endfunction()
