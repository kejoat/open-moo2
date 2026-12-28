// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The one place that names the units of money and research and writes a stardate (#873, #876, #885). They follow the
// language of the player's data (Assets::language: 0 English, 1 German, 2 French, 3 Spanish, 4 Italian), never the one
// of the program, so that a box of the original and our own texts about it cannot differ.
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace openmoo2::ui {

// Money: German "MC", every other language "BC".
[[nodiscard]] constexpr std::string_view money_unit(unsigned data_language) noexcept {
    return data_language == 1 ? "MC" : "BC";
}

// A text of ours, written with "BC", in the money of the player's data.
[[nodiscard]] inline std::string in_money(std::string text, std::string_view unit) {
    constexpr std::string_view kWritten = " BC";
    for (std::size_t at = text.find(kWritten); at != std::string::npos; at = text.find(kWritten, at + 1)) {
        text.replace(at + 1, kWritten.size() - 1, unit);
    }
    return text;
}

// Research points as the map's panel names them (the original's research box and races screen differ from it in some
// languages other than English and German, see research_unit_text and races_treaty_text).
[[nodiscard]] constexpr std::string_view research_unit(unsigned data_language) noexcept {
    constexpr std::array<std::string_view, 5> kUnits{"RP", "FP", "PR", "PI", "PR"};
    return kUnits[data_language < kUnits.size() ? data_language : 0];
}

// What the map writes between a stardate's whole part and its tenth: "3500,1" in German and French, else "3500.1".
[[nodiscard]] constexpr char stardate_separator(unsigned data_language) noexcept {
    return data_language == 1 || data_language == 2 ? ',' : '.';
}

// The whole date from the stardate x 10.
[[nodiscard]] inline std::string stardate_words(std::int64_t stardate_x10, unsigned data_language) {
    return std::format("{}{}{}", stardate_x10 / 10, stardate_separator(data_language), stardate_x10 % 10);
}

}  // namespace openmoo2::ui
