// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ships that an order of this turn has used up (gone_ships.hpp).
#include "openmoo2/save/gone_ships.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <string_view>
#include <variant>

#include "openmoo2/core/log.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kInOrbit = 0, kInTransit = 1;
constexpr std::uint8_t kLastMapMode = 2;  // ship modes 0..2 are on the map
constexpr std::uint16_t kNoGoal = 0xFFFF;
constexpr int kModeByte = 0x64, kPlaceWord = 0x65;  // of a ship record

// The ships an order may use up; null = it is another order.
const std::vector<std::uint16_t>* used_up_by(const sim::Command& command) {
    if (const auto* scrap = std::get_if<sim::ScrapShips>(&command.order)) {
        return &scrap->ships;
    }
    const auto* unload = std::get_if<sim::UnloadTransports>(&command.order);
    return unload != nullptr ? &unload->ships : nullptr;
}

bool free_slot(const SaveFile& save, std::size_t slot) {
    return slot < save.ships.size() && save.ships[slot].mode == kShipFreeMode;
}

// Where a freed ship stood, as far as its record still says it.
GoneShip place_of(const SaveFile& save, std::uint16_t slot) {
    const Ship& ship = save.ships[slot];
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    for (std::size_t s = 0; s < stars; ++s) {
        if (save.stars[s].x == ship.x && save.stars[s].y == ship.y) {
            return {.slot = slot, .mode = kInOrbit, .star_or_trip = static_cast<std::uint16_t>(s)};
        }
    }
    return {.slot = slot, .mode = kInTransit, .star_or_trip = kNoGoal};
}

}  // namespace

void note_gone_ships(SaveFile& next, const SaveFile& before, const sim::Command& command) {
    const auto* ships = used_up_by(command);
    if (ships == nullptr) {
        return;
    }
    for (const std::uint16_t slot : *ships) {
        // Transports that found no room in the barracks are still there.
        if (slot >= before.ships.size() || before.ships[slot].mode > kLastMapMode || !free_slot(next, slot)) {
            continue;
        }
        const Ship& was = before.ships[slot];
        std::erase_if(next.gone_ships, [slot](const GoneShip& g) { return g.slot == slot; });
        next.gone_ships.push_back({.slot = slot, .mode = was.mode, .star_or_trip = was.star_or_trip});
    }
    OPENMOO2_LOG_DEBUG("save", "{} ships of this turn are gone for their owners alone", next.gone_ships.size());
}

void restore_gone_ships(SaveFile& save, const std::vector<std::string>& journal) {
    save.gone_ships.clear();
    // The orders of this turn are the last lines, each begins with its date; a long one goes on in lines with a plus
    // (journal_lines).
    const std::string today = std::format("{} ", full_stardate(save));
    auto line = journal.end();
    while (line != journal.begin() && std::prev(line)->starts_with(today)) {
        --line;
    }
    const auto note = [&save](const std::string& text) {
        const auto command = sim::parse_command(text);
        const auto* ships = command ? used_up_by(*command) : nullptr;
        if (ships == nullptr) {
            return;
        }
        for (const std::uint16_t slot : *ships) {
            if (free_slot(save, slot) && gone_ship(save, slot) == nullptr &&
                save.ships[slot].owner == command->player) {
                save.gone_ships.push_back(place_of(save, slot));
            }
        }
    };
    std::string order;
    for (; line != journal.end(); ++line) {
        const std::string_view text = std::string_view{*line}.substr(today.size());
        if (text.starts_with("+ ")) {
            order += text.substr(1);
            continue;
        }
        if (!order.empty()) {
            note(order);
        }
        order = text;
    }
    if (!order.empty()) {
        note(order);
    }
}

const GoneShip* gone_ship(const SaveFile& save, std::size_t slot) {
    const auto found = std::ranges::find_if(save.gone_ships, [slot](const GoneShip& g) { return g.slot == slot; });
    return found != save.gone_ships.end() && free_slot(save, slot) ? &*found : nullptr;
}

bool counts_on_map(const SaveFile& save, std::size_t slot) {
    return slot < save.ships.size() && (save.ships[slot].mode <= kLastMapMode || gone_ship(save, slot) != nullptr);
}

Ship shown_ship(const SaveFile& save, std::size_t slot) {
    Ship ship = save.ships.at(slot);
    if (const GoneShip* gone = gone_ship(save, slot)) {
        ship.mode = gone->mode;
        ship.star_or_trip = gone->star_or_trip;
    }
    return ship;
}

void show_gone_ships(const SaveFile& save, sim::RecordTable& ships, int viewer) {
    for (const GoneShip& g : save.gone_ships) {
        if (gone_ship(save, g.slot) != nullptr && g.slot < ships.count() && save.ships[g.slot].owner != viewer) {
            ships.w8(g.slot, kModeByte, g.mode);
            ships.w16(g.slot, kPlaceWord, g.star_or_trip);
        }
    }
}

}  // namespace openmoo2::save
