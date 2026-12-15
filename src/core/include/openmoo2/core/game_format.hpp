// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's printf-style text formatting for the string tables (docs/re/colonies-list.md "Texts"): the formats
// come from the player's own data at run time (ESTRINGS.LBX) and use %s, %d, %+d and %03d (width 3, zero padded).
// Nothing else appears in them (checked over the English table); an unknown conversion is kept as written.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace openmoo2 {

using FormatArg = std::variant<std::int32_t, std::string_view>;

// `%%` gives one percent sign. A missing argument or one of the wrong kind prints nothing for its conversion.
[[nodiscard]] std::string format_game_text(std::string_view format, std::span<const FormatArg> args);

}  // namespace openmoo2
