// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the windows LOAD and SAVE of the Remake share (load_screen.cpp): the lines of a list of saves, where their parts
// stand, the row of buttons and the keys of these.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui::save_rows {

[[nodiscard]] render::Rect scroll_rect() noexcept;
// The key of word `which`: its first letter that no word before it has, so that LADEN and LÖSCHEN have two.
[[nodiscard]] char key_of(std::span<const Bilingual> words, std::size_t which, Language language) noexcept;
// The upper line of a save: its name, also while it is typed.
[[nodiscard]] render::Point name_at(std::size_t visible_row) noexcept;
// A save on a line; `dark` = it cannot be chosen now, `named` false = its name is being typed: then only its tag and
// its sign stand there. An empty slot has the words of the data, and its tag.
void draw_save(NativePainter& painter, const LoadArt& art, std::size_t visible_row, const LoadLine& line, bool dark,
               bool named = true);
// How the name of the chosen one is written.
[[nodiscard]] const TextLook& lit_name() noexcept;
// The stars of a game and its own colonies in a box; `chosen`: with a bright border.
void draw_small_map(NativePainter& painter, render::Rect box, const std::vector<LoadGame::Star>& stars, bool chosen);
// The dark field a name is typed in.
void draw_field(NativePainter& painter, render::Rect box);
// The line that is meant: lit as under the mark, with a bright edge.
void light_line(NativePainter& painter, const render::Rect& line);
// The bars between the lines and the one that closes the list.
void draw_rules(NativePainter& painter, const MetalArt& art, LoadPage page);
// Below the list: the path, of which the end is shown when it is too long, and the note.
void draw_note(NativePainter& painter, std::string_view path, std::string_view note, bool list_empty = false);

}  // namespace openmoo2::ui::save_rows
