// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Greedy word wrapping for the viewer's status line, help overlay and font sample text. The width of a piece of text
// is measured by the caller (characters for the mini font, glyph advances for the game fonts).
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::viewer {

using MeasureFn = std::function<std::size_t(std::string_view)>;

// Splits `text` at spaces into lines no wider than `max_width` (runs of spaces become one space). A word wider than a
// line is cut. Empty text gives no lines. `measure` must grow with the text length.
[[nodiscard]] std::vector<std::string> wrap_words(std::string_view text, std::size_t max_width,
                                                  const MeasureFn& measure);
// The same, measured in characters.
[[nodiscard]] std::vector<std::string> wrap_chars(std::string_view text, std::size_t max_chars);

}  // namespace openmoo2::viewer
