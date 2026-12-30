// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The names of a game in other signs (names.hpp).
#include "openmoo2/save/names.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"

namespace openmoo2::save {
namespace {

// A field of a record: where it begins and how many bytes it has.
struct Field {
    std::size_t at;
    std::size_t size;
};
constexpr Field kTitle{0x04, 37}, kStarName{0x00, 15}, kRuler{0x01, 20}, kRace{0x15, 15}, kShipName{0x00, 16},
    kDesignName{0x00, 16}, kLeaderName{0x00, 15}, kLeaderTitle{0x0F, 20};
constexpr std::size_t kDesigns = 6;  // of an empire, the sixth is the largest warship's
constexpr std::size_t kDesignSize = std::tuple_size_v<sim::DesignRecordBytes>;

// Changes the name in the bytes of a field, which ends at a zero or at the end of the field.
void change_field(std::span<std::uint8_t> field, const NameChange& change) {
    const auto end = std::ranges::find(field, std::uint8_t{0});
    const std::string before(field.begin(), end);
    if (before.empty()) {
        return;
    }
    const std::string after = change(before);
    if (after.size() != before.size()) {
        OPENMOO2_LOG_ERROR("save", "a name of {} bytes would get {}: it stays", before.size(), after.size());
        return;
    }
    std::ranges::transform(after, field.begin(), [](char c) { return static_cast<std::uint8_t>(c); });
}

// The same for a name that a record holds as a text, too: both have to say the same (save.cpp, encode).
void change_text(std::span<std::uint8_t> record, Field where, std::string& text, const NameChange& change) {
    const std::string after = change(text);
    if (after.size() != text.size()) {
        return;
    }
    text = after;
    change_field(record.subspan(where.at, where.size), change);
}

void change_ship(Ship& ship, const NameChange& change) {
    change_text(ship.raw, kShipName, ship.name, change);
}

}  // namespace

void change_names(SaveFile& save, const NameChange& change) {
    change_text(save.header.raw, kTitle, save.header.description, change);
    for (Star& star : save.stars) {
        change_text({star.raw.data(), star.raw.size()}, kStarName, star.name, change);
    }
    for (Player& player : save.players) {
        const std::span<std::uint8_t> raw{player.raw.data(), player.raw.size()};
        change_text(raw, kRuler, player.leader, change);
        change_text(raw, kRace, player.race, change);
        for (std::size_t n = 0; n < kDesigns; ++n) {
            change_field(raw.subspan(kPlayerDesignNamesOffset + n * kDesignSize, kDesignName.size), change);
        }
    }
    for (Ship& ship : save.ships) {
        if (ship.used()) {  // a free slot is written anew before anybody reads it
            change_ship(ship, change);
        }
    }
    for (GoneShip& gone : save.before_orders.ships) {
        change_ship(gone.record, change);
    }
    for (std::size_t n = 0; n < kLeaderCount; ++n) {
        const std::size_t at = kLeaderOffset - kStarGapOffset + n * kLeaderRecordSize;
        if (at + kLeaderRecordSize > save.star_gap.size()) {
            break;
        }
        const std::span<std::uint8_t> record = std::span{save.star_gap}.subspan(at, kLeaderRecordSize);
        change_field(record.subspan(kLeaderName.at, kLeaderName.size), change);
        change_field(record.subspan(kLeaderTitle.at, kLeaderTitle.size), change);
    }
}

void change_design_name(sim::DesignRecordBytes& record, const NameChange& change) {
    change_field(std::span{record}.first(kDesignName.size), change);
}

std::vector<std::string> leader_names(const SaveFile& save) {
    std::vector<std::string> out;
    for (std::size_t n = 0; n < kLeaderCount; ++n) {
        const std::size_t at = kLeaderOffset - kStarGapOffset + n * kLeaderRecordSize;
        if (at + kLeaderRecordSize > save.star_gap.size()) {
            break;
        }
        const auto field = std::span{save.star_gap}.subspan(at + kLeaderName.at, kLeaderName.size);
        out.emplace_back(field.begin(), std::ranges::find(field, std::uint8_t{0}));
    }
    return out;
}

}  // namespace openmoo2::save
