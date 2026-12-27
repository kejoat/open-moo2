// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sentences whose translation names other things than the English one, while the original gives them the values of the
// English one (docs/re/original-bugs.md 2.8, #1613). With fix.ui.values_in_sentences each place gets what it names;
// without it the sentence is the original's, and a number it reads from outside of its values is 0.
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace openmoo2::app {

struct Session;

// An E string by its number.
using SentenceText = std::function<std::string(std::size_t)>;

// The question before settlers go to a full planet when none of them has found room: `left` of them would die, after
// `turns` (0 = the planet is at the same star).
[[nodiscard]] std::string full_planet_question(const Session& session, const SentenceText& text, std::int32_t left,
                                               std::int32_t turns);
// What the invaders of a demand say to an empire without the money; Italian leaves the empire out.
[[nodiscard]] std::string no_money_answer(const Session& session, const SentenceText& text, std::int32_t demand,
                                          std::string_view leader, std::string_view star);
// Whether the options of a new game call the smallest galaxy as the Italian original does: with the word for medium.
[[nodiscard]] bool smallest_galaxy_reads_medium(const Session& session);

}  // namespace openmoo2::app
