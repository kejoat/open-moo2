// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The things a mod may name (own_name.hpp).
#include "openmoo2/formats/own_name.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <system_error>

namespace openmoo2::formats {
namespace {

// The numbers are those a campaign can write (openmoo2-tool campaign numbers).
constexpr std::array<NameKind, 12> kKinds{{
    {.name = "technology", .highest = 211, .first = 83, .longest = 35},
    {.name = "building", .lowest = 1, .highest = 48, .first = 295, .longest = 32, .tech_table = "ai.building_tech"},
    {.name = "special", .lowest = 1, .highest = 38, .first = 344, .longest = 34, .tech_table = "design.special"},
    {.name = "armour", .lowest = 1, .highest = 6, .first = 384, .longest = 23, .tech_table = "design.armour"},
    {.name = "shield", .highest = 5, .first = 391, .longest = 25, .tech_table = "design.shield"},
    {.name = "weapon",
     .lowest = 1,
     .highest = 39,
     .first = 397,
     .longest = 28,
     .several = "weapons",
     .tech_table = "design.weapon"},
    {.name = "weapons", .lowest = 1, .highest = 39, .first = 496, .longest = 31, .one = "weapon"},
    {.name = "computer", .highest = 5, .first = 443, .longest = 27, .tech_table = "design.computer"},
    {.name = "drive", .highest = 6, .first = 449, .longest = 23, .tech_table = "design.drive"},
    {.name = "hull", .highest = 5, .first = 542, .longest = 15, .several = "hulls"},
    {.name = "hulls", .highest = 5, .first = 551, .longest = 17, .one = "hull"},
    {.name = "race", .highest = 12, .first = 645, .longest = 15, .race = true},
}};

}  // namespace

std::span<const NameKind> name_kinds() noexcept {
    return kKinds;
}

std::string NamedThing::written() const {
    return std::format("{}:{}", kind->name, number);
}

ReadThing read_named_thing(std::string_view key) noexcept {
    ReadThing out;
    const std::size_t colon = key.find(':');
    const auto kind = std::ranges::find(kKinds, key.substr(0, colon), &NameKind::name);
    if (colon == std::string_view::npos || kind == kKinds.end()) {
        return out;
    }
    out.thing.kind = &*kind;
    // Digits only, and no 0 in front: every thing has one key.
    const std::string_view digits = key.substr(colon + 1);
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), out.thing.number);
    out.inside = error == std::errc{} && end == digits.data() + digits.size() && digits.front() != '-' &&
                 (digits.size() == 1 || digits.front() != '0') && out.thing.number >= kind->lowest &&
                 out.thing.number <= kind->highest;
    return out;
}

std::optional<NamedThing> named_thing(std::string_view key) noexcept {
    const ReadThing read = read_named_thing(key);
    return read.inside ? std::optional{read.thing} : std::nullopt;
}

std::optional<NamedThing> several_of(const NamedThing& thing) noexcept {
    const auto kind = std::ranges::find(kKinds, thing.kind->several, &NameKind::name);
    return kind == kKinds.end() ? std::nullopt : std::optional{NamedThing{&*kind, thing.number}};
}

}  // namespace openmoo2::formats
