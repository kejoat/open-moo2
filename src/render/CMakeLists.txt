# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
# render: 8-bit indexed canvas, palette conversion, scaling rules (ADR 0004), the test picture and sprites drawn with the
# original's clipping rules (#61). No SDL (platform's job). Adapted from OpenA4's render module.
openmoo2_add_module(render
    SOURCES
        src/blend.cpp
        src/film.cpp
        src/framebuffer.cpp
        src/monitor_look.cpp
        src/paragraph.cpp
        src/scaling.cpp
        src/pattern_line.cpp
        src/picture_windows.cpp
        src/plain_font.cpp
        src/pointer_film.cpp
        src/smooth_sprite.cpp
        src/sprite.cpp
        src/text.cpp
        src/test_pattern.cpp
        src/true_colour.cpp
    DEPS openmoo2::core openmoo2::formats)
