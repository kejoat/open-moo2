// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which colours each picture of the game's archives is shown with (docs/re/formats/lbx-palettes.md "Composition
// rule"): a palette of the font archive, and over it the palette parts of the pictures drawn on the same screen.
// Numbers only, no game data. Found by reading the screens and by watching what they draw (#2945).
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace openmoo2::formats {

// No font palette: the picture is made for the colours of `under` and of its own part alone, and every screen takes the
// nearest ones it has (the message boxes, the planets of a star system).
inline constexpr std::uint8_t kNoBasePalette = 0xFF;

// Each of these pictures in turn lays its palette part over the base.
struct PaletteUnder {
    std::string_view archive{};
    std::uint16_t first = 0;
    std::uint16_t last = 0;
    friend bool operator==(const PaletteUnder&, const PaletteUnder&) = default;
};

// Numbers of the palette, both ends included.
struct NumberRange {
    std::uint8_t first = 0;
    std::uint8_t last = 0;
    friend bool operator==(const NumberRange&, const NumberRange&) = default;
};

// One way in which a picture is shown. `under` are groups in drawing order, one picture of each at a time. The
// picture's own part comes last, unless a group of the same archive holds the picture itself: then it lies at that
// place, and the later groups over it.
struct ShownWith {
    std::uint8_t base = 0;  // number of the font palette (entry + 1 of the font archive), or kNoBasePalette
    std::span<const PaletteUnder> under{};
    // Numbers that get other colours while the screen is shown (planets, shots, sides of a battle, a pulse), or that it
    // replaces by others: none of them for a picture that does not use it already.
    std::span<const NumberRange> taken{};
};

// All the ways the program shows picture `entry` of `archive` ("BUFFER0.LBX", any letter case), the usual one first.
// Empty = it never shows one of this number.
[[nodiscard]] std::vector<ShownWith> shown_with(std::string_view archive, std::size_t entry);

// A row of the table, for its test. `archive` may hold '?' for any one digit or letter of a family ("BLDG?.LBX").
struct PicturePlace {
    std::string_view archive{};
    std::uint16_t first = 0;
    std::uint16_t last = 0;
    ShownWith shown{};
};
[[nodiscard]] std::span<const PicturePlace> picture_places() noexcept;

}  // namespace openmoo2::formats
