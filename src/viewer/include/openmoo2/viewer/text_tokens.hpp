// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How the viewer shows the codes inside game strings (docs/tools/viewer.md, "Texts").
#include <string>
#include <string_view>

namespace openmoo2::viewer {

// A string with its codes as tokens: {80} placeholder (0x80-0x95, replaced by the game before printing), <0A> control
// byte below 0x20, [A0] byte above the placeholders. Everything else stays as it is.
[[nodiscard]] std::string render_tokens(std::string_view text);

}  // namespace openmoo2::viewer
