// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The things of the game that a mod may give a name of its own (#2490, Remake only, docs/design/mods.md): their kinds,
// which numbers each has and where the player's data hold their names. Numbers only, no name of the game.
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace openmoo2::formats {

struct NameKind {
    std::string_view name{};        // "technology", the word that campaigns use for it as well
    int lowest = 0, highest = 0;    // the numbers it has
    std::size_t first = 0;          // the place of number 0 in the name list of the data (TECHNAME)
    std::size_t longest = 0;        // letters of the longest name of this kind, over the five languages of the data
    bool race = false;              // `first` is a place in the E strings
    std::string_view several{};     // the kind with the word for more than one of them
    std::string_view one{};         // the way back
    std::string_view tech_table{};  // the rule table that says which technology brings it, in its first column
};
[[nodiscard]] std::span<const NameKind> name_kinds() noexcept;

// "building:7"
struct NamedThing {
    const NameKind* kind = nullptr;
    int number = 0;
    [[nodiscard]] std::size_t place() const noexcept { return kind->first + static_cast<std::size_t>(number); }
    [[nodiscard]] std::string written() const;
};
// Null `kind` = there is no such kind; `inside` = false: the number is none of this kind, or not written plainly.
struct ReadThing {
    NamedThing thing{};
    bool inside = false;
};
[[nodiscard]] ReadThing read_named_thing(std::string_view key) noexcept;
// Only one that is there.
[[nodiscard]] std::optional<NamedThing> named_thing(std::string_view key) noexcept;
// The word for more than one of it, "weapons:3" of "weapon:3"; nothing for a kind that has none.
[[nodiscard]] std::optional<NamedThing> several_of(const NamedThing& thing) noexcept;

}  // namespace openmoo2::formats
