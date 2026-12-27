// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's printf-style text formatting for the string tables (docs/re/colonies-list.md "Texts"): the formats
// come from the player's own data at run time (ESTRINGS.LBX) and use %s, %d, %+d and %03d (width 3, zero padded).
// Nothing else appears in them (checked over the English table); an unknown conversion is kept as written.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace openmoo2 {

using FormatArg = std::variant<std::int32_t, std::string_view>;

// `%%` gives one percent sign. Every %s takes the next text and every %d the next number of `args`: some languages and
// editions have another word order than English (#1589), and that is all their sentences differ in. A place without a
// value of its kind prints nothing.
[[nodiscard]] std::string format_game_text(std::string_view format, std::span<const FormatArg> args);

// How many places for a text ('s') or a number ('d') a format has: some sentences of a language name one thing more.
[[nodiscard]] std::size_t game_format_places(std::string_view format, char conversion);

}  // namespace openmoo2
