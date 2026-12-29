// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two pages the Remake adds to the information screen (#2416, docs/design/empire-record.md): "Your empire over
// time" with six curves, and "This game and your wars". Plain values; the texts are in the codes of the game's fonts.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "openmoo2/ui/wide_info.hpp"

namespace openmoo2::ui {

// A line of a box: what it is, and its value at the right edge.
struct OwnFact {
    std::string label{};
    std::string value{};
    friend bool operator==(const OwnFact&, const OwnFact&) = default;
};
// One opponent in the table of the wars.
struct OwnWar {
    std::string name{};
    std::optional<std::uint8_t> colour{};  // of an empire: its name has this colour and its sign
    std::int32_t won = 0, lost = 0, drawn = 0, destroyed = 0, ships_lost = 0;
    friend bool operator==(const OwnWar&, const OwnWar&) = default;
};
struct OwnPages {
    std::vector<sim::TurnNumbers> turns{};  // the last one is now; one alone = the curves have not begun
    std::vector<OwnFact> game{};
    std::vector<OwnFact> counts{};
    std::vector<OwnWar> wars{};
    std::int32_t since = 0;  // the turn from which was counted, as the pages number them
    bool book = true;        // the encyclopedia is there: the menu leaves out what it holds (#2415)
};

// The curves in the order of the page.
enum class OwnCurve : std::uint8_t { income, production, research, food, population, command };
inline constexpr std::size_t kOwnCurves = 6;
[[nodiscard]] std::int32_t curve_value(const sim::TurnNumbers& numbers, OwnCurve curve) noexcept;

// How the pages number a turn: the first one of a game is 1.
[[nodiscard]] constexpr std::int32_t shown_turn(std::int32_t turn) noexcept {
    return turn + 1;
}

// The values between the foot and the top of a plate: whole steps, 0 always among them.
struct CurveScale {
    std::int32_t lowest = 0;
    std::int32_t highest = 1;
    friend bool operator==(const CurveScale&, const CurveScale&) = default;
};
[[nodiscard]] CurveScale curve_scale(const std::vector<sim::TurnNumbers>& turns, OwnCurve curve) noexcept;

// Where the six plates stand: two columns, three where the window has room for them.
[[nodiscard]] render::Rect curve_plate(const InfoPlaces& places, std::size_t curve) noexcept;
// The part of a plate the curve is drawn in.
[[nodiscard]] render::Rect curve_field(const InfoPlaces& places, std::size_t curve) noexcept;
// The turn (its place in `turns`) at this column of the field a pointer is in; none beside the fields.
[[nodiscard]] std::optional<std::size_t> turn_at(const std::vector<sim::TurnNumbers>& turns, const InfoPlaces& places,
                                                 render::Point at) noexcept;
// The turn nearest to one `steps` turns after that of place `from`; `steps` below 0 = before it. It moves by one place
// at least, but not beyond the ends.
[[nodiscard]] std::size_t turn_beside(const std::vector<sim::TurnNumbers>& turns, std::size_t from,
                                      std::int32_t steps) noexcept;

}  // namespace openmoo2::ui
