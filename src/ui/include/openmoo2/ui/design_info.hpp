// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The design data paragraph of the REFIT popups (docs/re/build-screen.md "REFIT"): what a ship or a design slot holds,
// one line per fact with the values in a second column: the cost, the shield, computer, armour and drive types, the
// weapons (one per line) and the special systems. Built from the 99 design bytes; every name comes
// from the player's data.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// Entries of the technology name list (as in ui/ship_design_screen.hpp).
inline constexpr std::size_t kInfoNameSpecial = 344;
inline constexpr std::size_t kInfoNameArmour = 384;
inline constexpr std::size_t kInfoNameShield = 391;
inline constexpr std::size_t kInfoNameWeapon = 397;
inline constexpr std::size_t kInfoNameComputer = 443;
inline constexpr std::size_t kInfoNameDrive = 449;
inline constexpr std::size_t kInfoNameMod = 481;  // + modification bit: the short name
inline constexpr std::size_t kInfoNameWeaponPlural = 496;

// A first line (and the blank line after it) above the data: a ship's name and crew.
struct DesignInfoHeader {
    std::string text{};
};

// One line of the paragraph: pieces at x offsets from the paragraph's left edge.
struct DesignInfoLine {
    std::vector<std::pair<std::int32_t, std::string>> pieces{};
};

// The lines for a design record. `header` may be null.
[[nodiscard]] std::vector<DesignInfoLine> design_info_lines(const render::FontSet& fonts, const BuildScreenTexts& texts,
                                                            const std::array<std::uint8_t, 99>& design,
                                                            const DesignInfoHeader* header);

// `colours`: the colour slots of the text (the popups' light blue by default).
inline constexpr std::array<std::uint8_t, 8> kDesignInfoColours{0xF5, 0xFD, 0xFC, 0, 0, 0, 0, 0};
// Draws those lines at `at`.
void draw_design_info(Surface& surface, const render::FontSet& fonts, const BuildScreenTexts& texts,
                      const std::array<std::uint8_t, 99>& design, render::Point at, const DesignInfoHeader* header,
                      const std::array<std::uint8_t, 8>& colours = kDesignInfoColours);

}  // namespace openmoo2::ui
