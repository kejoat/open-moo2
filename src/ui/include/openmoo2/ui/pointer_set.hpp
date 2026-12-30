// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pointers of our own in place of the original's pictures (#2426, #2440, Remake only, docs/design/mouse-pointers.md):
// a set has a shape for each kind the game shows, and the 13 built-in sets have one people's look each.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/pointer_film.hpp"

namespace openmoo2::ui {

// The shapes; from move_first on the eight ways a ship would face, in the order of a battle's numbers (0 = to the
// right, then against the clock).
enum class PointerShape : std::uint8_t { normal, attack, scan, boarding, denied, waiting, move_first };
inline constexpr std::size_t kPointerWays = 8;
inline constexpr std::size_t kPointerShapes = static_cast<std::size_t>(PointerShape::move_first) + kPointerWays;
// The names of the shapes, also of a player's own files: "normal" ... "move-e", "move-ne" ...
[[nodiscard]] std::string_view pointer_shape_name(std::size_t shape) noexcept;

// What a shape shows. `idle` null = the set has none for it. `click`: once, when the button goes down on it; `over`: as
// long as it is over a ship. Both may be null.
struct PointerLooks {
    render::PointerFilmPtr idle{};
    render::PointerFilmPtr click{};
    render::PointerFilmPtr over{};
};
struct PointerSet {
    std::array<PointerLooks, kPointerShapes> shapes{};
};
using PointerSetPtr = std::shared_ptr<const PointerSet>;

// The shape for one of the original's pointer numbers (docs/re/mouse-pointer.md "What the numbers mean"); none for the
// questions, the empty pictures and 0. `battle`: a battle's numbers, which mean something else.
struct PointerUse {
    std::size_t shape = 0;
    bool over_ship = false;
    friend bool operator==(const PointerUse&, const PointerUse&) = default;
};
[[nodiscard]] std::optional<PointerUse> pointer_use(int number, bool battle) noexcept;

// How many built-in sets there are, and the one of a race number (0 .. 12, in the order of the race selection); null
// for any other number. Read when first asked for and kept. Only for the game's thread.
inline constexpr std::size_t kPointerSets = 13;
[[nodiscard]] PointerSetPtr built_in_pointers(std::size_t race);

// One of the texts of pointer_sets/ as a shape; std::nullopt when it is wrong (a test reads them all).
[[nodiscard]] std::optional<PointerLooks> read_pointer_shape(std::string_view text);

// One of the original's pictures as such a film, for the kinds a set does not have; null for a number without a picture
// and for an empty one: there the original shows no pointer.
[[nodiscard]] render::PointerFilmPtr original_pointer_film(const formats::PaletteEntry& images,
                                                           const formats::Palette& palette, int number,
                                                           std::int32_t hot);

}  // namespace openmoo2::ui
