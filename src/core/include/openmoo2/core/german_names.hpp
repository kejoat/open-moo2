// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// More natural German names for three of the thirteen peoples (#1051). The names of the German data are known by a hash
// only, so every other name (another language, a changed copy of the data, a typed name) stays as it is. Only for the
// screen: saves, recordings and rules keep the names of the data. Works on the bytes of the game's texts and on UTF-8.
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/core/data_language.hpp"

namespace openmoo2 {

inline constexpr int kAnyRace = -1;

// Whether the data of a language have names that are changed: only the German ones so far.
[[nodiscard]] constexpr bool has_natural_names(DataLanguage data) noexcept {
    return data == DataLanguage::german;
}

// The German name for a name of the data, in the plural as the data have it. With `race` (0 to 12) only when it is the
// name of this race: a player may have typed another people's name for a race of their own.
[[nodiscard]] std::string natural_name(std::string_view data_name, int race = kAnyRace);

// The dative of a name on the screen ("von den ..."); every name without a form of its own stays as it is.
[[nodiscard]] std::string dative_name(std::string_view shown_name);

// A whole text: the names in it as whole words, in the case and number the words before them ask for, also as the first
// part of a word with a hyphen. One of `keep` (given names: rulers, ships, ...) stays as it is (given_bytes()).
[[nodiscard]] std::string natural_text(std::string_view text, std::span<const std::string> keep = {});

// A finished sentence into which natural_name() was put: only the dative.
[[nodiscard]] std::string inflected_text(std::string_view text);

}  // namespace openmoo2
