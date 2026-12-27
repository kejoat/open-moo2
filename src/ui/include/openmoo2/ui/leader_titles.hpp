// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words between a leader's name and his title, as the original chooses them by the language of the data
// (docs/re/leaders-screen.md "Names in the texts", #1565).
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace openmoo2::ui {

// `h` = the H strings, `leader` = the number of the leader's record, `language` = Assets::language().
[[nodiscard]] std::string leader_title_joiner(const std::function<std::string(std::size_t)>& h, int leader,
                                              std::string_view title, unsigned language);

}  // namespace openmoo2::ui
