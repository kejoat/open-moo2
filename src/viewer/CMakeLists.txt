# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# viewer: the asset viewer for the imported game data (issue #55). Library openmoo2::viewer (browsing model, entry views,
# screen compositions, PNG) plus the executable openmoo2-viewer. A separate binary, not a mode of `openmoo2`: the game
# stays free of browsing code and the viewer needs none of the game's simulation (both sit on layer 6 and may use
# formats, content, render and platform; ADR 0005). Texts and sounds plug in through EntryViewProvider (issue #54).
openmoo2_add_module(viewer
    SOURCES
        src/animation.cpp
        src/catalog.cpp
        src/compose.cpp
        src/game_text.cpp
        src/keys.cpp
        src/mini_font.cpp
        src/model.cpp
        src/run.cpp
        src/sound_view.cpp
        src/text_view.cpp
        src/views.cpp
        src/wrap.cpp
    DEPS openmoo2::core openmoo2::audio openmoo2::formats openmoo2::content openmoo2::render openmoo2::platform)

add_executable(openmoo2-viewer main.cpp)
target_link_libraries(openmoo2-viewer PRIVATE openmoo2::viewer)
openmoo2_configure_target(openmoo2-viewer)
