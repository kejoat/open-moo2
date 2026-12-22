// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typing into a line of the Remake's own windows (find, notes): the keys the screens get, no system text input.
#include <cstddef>
#include <string>
#include <string_view>

#include "openmoo2/ui/input.hpp"

namespace openmoo2::ui {

// Adds or removes a character of `text` (UTF-8, at most `max` bytes). Backspace removes a whole character; Shift makes
// capital letters; the German keys of the umlauts and the sharp s come as Key::other with their Latin-1 code. True when
// the key was typing (also when the line is full).
bool type_into(std::string& text, const InputEvent& event, std::size_t max);

// Lower case without accents, for searching: an umlaut becomes its base letter, or with `two_letters` the letter and
// "e"; the sharp s becomes "ss".
[[nodiscard]] std::string fold_for_search(std::string_view utf8, bool two_letters);
// Whether `needle` is part of `text`, upper and lower case and umlauts not counting ("ü" is found by "u" and by "ue").
[[nodiscard]] bool text_matches(std::string_view text, std::string_view needle);
// Whether `text` begins with `needle` in the same sense.
[[nodiscard]] bool text_starts_with(std::string_view text, std::string_view needle);

}  // namespace openmoo2::ui
