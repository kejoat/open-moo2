# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# cli: the fan and modding tool openmoo2-tool (issue #31): a small command framework (<area> <action>, --help with
# examples, --json, documented exit codes, no prompts). Headless, no SDL. Commands come with their work packages
# (LBX commands: #29, src/lbx_commands.cpp; import commands: #30, src/import_commands.cpp).
openmoo2_add_module(cli SOURCES src/tool.cpp src/lbx_commands.cpp src/import_commands.cpp
                    src/gfx_commands.cpp src/video_commands.cpp src/text_commands.cpp src/png.cpp src/save_commands.cpp
                    src/picture_commands.cpp src/mod_commands.cpp src/campaign_commands.cpp src/campaign_numbers.cpp
                    DEPS openmoo2::core openmoo2::formats openmoo2::content openmoo2::save openmoo2::mods openmoo2::render
                         openmoo2::campaign openmoo2::editor)

add_executable(openmoo2-tool src/main.cpp)
openmoo2_windows_program(openmoo2-tool "OpenMOO2 command line tool")
target_link_libraries(openmoo2-tool PRIVATE openmoo2::cli)
openmoo2_configure_target(openmoo2-tool)
