// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the orders of this turn have changed at once, for the others as it was before (before_orders.hpp).
#include "openmoo2/save/before_orders.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

#include "codec.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kLastMapMode = 2;  // ship modes 0..2 are on the map: orbit, transit, move ordered
constexpr std::size_t kOfficer = 0x74;    // s16 of a ship record, -1 = none
constexpr int kOfficers = 67;

bool on_the_map(const SaveFile& save, std::size_t slot) {
    return slot < save.ships.size() && save.ships[slot].mode <= kLastMapMode;
}

// The bytes of `hex`; nothing when it is not a ship record.
std::optional<std::array<std::uint8_t, kShipSize>> record_of(std::string_view hex) {
    std::array<std::uint8_t, kShipSize> out{};
    if (hex.size() != 2 * out.size()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
        const char* at = hex.data() + 2 * i;
        if (const auto [end, bad] = std::from_chars(at, at + 2, out[i], 16); bad != std::errc{} || end != at + 2) {
            return std::nullopt;
        }
    }
    return out;
}

// Whether the ship can stand on the map of this game: it is an empire's, and its star or goal exists (one more for the
// place behind the last star).
bool fits(const SaveFile& save, const Ship& ship) {
    constexpr int kTripBase = 500, kOrderBase = 1000;
    if (ship.owner >= save.player_count || ship.mode > kLastMapMode) {
        return false;
    }
    const int base = ship.mode == 0 ? 0 : ship.mode == 1 ? kTripBase : kOrderBase;
    const int star = int{ship.star_or_trip} - base;
    return star >= 0 && star < int{save.star_count} + (ship.mode == 0 ? 0 : 1);
}

// What the window of a star tells of a colony.
ColonyBefore sight_of(const SaveFile& save, std::size_t slot) {
    const Colony& colony = save.colonies[slot];
    ColonyBefore out{.slot = static_cast<std::uint16_t>(slot), .population = colony.raw[kColonyPopulationOffset]};
    for (std::size_t n = 0; n < sim::kSpecialBuildingOrder.size(); ++n) {
        if (colony.raw[kColonyBuildingFlagsOffset + sim::kSpecialBuildingOrder[n]] != 0) {
            out.buildings = static_cast<std::uint8_t>(out.buildings | (1U << n));
        }
    }
    return out;
}

// The next number of a line and the blank behind it; nothing when there is none.
std::optional<unsigned> take_number(std::string_view& rest, unsigned most) {
    unsigned value = 0;
    const auto [end, bad] = std::from_chars(rest.data(), rest.data() + rest.size(), value);
    if (bad != std::errc{} || value > most) {
        return std::nullopt;
    }
    rest.remove_prefix(static_cast<std::size_t>(end - rest.data()));
    if (rest.starts_with(' ')) {
        rest.remove_prefix(1);
    }
    return value;
}

// One line behind its date and its word; false when it does not fit the game.
bool read_ship(SaveFile& save, std::string_view rest) {
    const auto slot = take_number(rest, 0xFFFF);
    const auto record = slot ? record_of(rest) : std::nullopt;
    if (!record || *slot >= save.ships.size() || on_the_map(save, *slot) || gone_ship(save, *slot) != nullptr) {
        return false;
    }
    Ship ship;
    detail::decode_record(*record, ship);
    if (!fits(save, ship)) {
        return false;
    }
    const int officer = static_cast<std::int16_t>(ship.raw[kOfficer] | (ship.raw[kOfficer + 1] << 8));
    if (officer < -1 || officer >= kOfficers) {
        ship.raw[kOfficer] = ship.raw[kOfficer + 1] = 0xFF;
    }
    save.before_orders.ships.push_back({.slot = static_cast<std::uint16_t>(*slot), .record = std::move(ship)});
    return true;
}
bool read_colony(SaveFile& save, std::string_view rest) {
    constexpr unsigned kMostPeople = 42;
    const auto slot = take_number(rest, 0xFFFF);
    const auto population = slot ? take_number(rest, kMostPeople) : std::nullopt;
    const auto buildings = population ? take_number(rest, 0x7F) : std::nullopt;
    if (!buildings || !rest.empty() || *slot >= save.colonies.size() || !save.colonies[*slot].used() ||
        colony_before(save, *slot) != nullptr) {
        return false;
    }
    save.before_orders.colonies.push_back({.slot = static_cast<std::uint16_t>(*slot),
                                           .population = static_cast<std::uint8_t>(*population),
                                           .buildings = static_cast<std::uint8_t>(*buildings)});
    return true;
}

}  // namespace

void note_before_orders(SaveFile& next, const SaveFile& before, const sim::Command& command) {
    if (std::holds_alternative<sim::ColoniseShip>(command.order) ||
        std::holds_alternative<sim::SettleStar>(command.order) ||
        std::holds_alternative<sim::FoundByShip>(command.order)) {
        return;
    }
    for (std::size_t slot = 0; slot < before.ships.size() && slot < next.ships.size(); ++slot) {
        if (before.ships[slot].owner != command.player || !on_the_map(before, slot) || on_the_map(next, slot)) {
            continue;
        }
        std::erase_if(next.before_orders.ships, [slot](const GoneShip& g) { return g.slot == slot; });
        next.before_orders.ships.push_back({.slot = static_cast<std::uint16_t>(slot), .record = before.ships[slot]});
        OPENMOO2_LOG_DEBUG("save", "ship {} of empire {} is gone for its owner alone until the turn runs", slot,
                           command.player);
    }
    for (std::size_t slot = 0; slot < before.colonies.size() && slot < next.colonies.size(); ++slot) {
        if (before.colonies[slot].owner != command.player || next.colonies[slot].owner != command.player ||
            colony_before(next, slot) != nullptr) {
            continue;  // what the turn began with is noted already
        }
        const ColonyBefore was = sight_of(before, slot), now = sight_of(next, slot);
        if (was.population != now.population || was.buildings != now.buildings) {
            next.before_orders.colonies.push_back(was);
        }
    }
}

std::vector<std::string> before_orders_lines(const SaveFile& save) {
    std::vector<std::string> out;
    const std::uint32_t today = full_stardate(save);
    for (const GoneShip& g : save.before_orders.ships) {
        if (gone_ship(save, g.slot) == nullptr) {
            continue;
        }
        std::string line = std::format("{} ship {} ", today, g.slot);
        for (const std::uint8_t byte : detail::encode_record(g.record)) {
            line += std::format("{:02x}", byte);
        }
        out.push_back(std::move(line));
    }
    for (const ColonyBefore& c : save.before_orders.colonies) {
        out.push_back(std::format("{} colony {} {} {}", today, c.slot, c.population, c.buildings));
    }
    return out;
}

void read_before_orders(SaveFile& save, const std::vector<std::string>& lines) {
    save.before_orders = {};
    const std::string today = std::format("{} ", full_stardate(save));
    for (const std::string& line : lines) {
        if (!line.starts_with(today)) {
            continue;  // of an earlier turn
        }
        const std::string_view rest = std::string_view{line}.substr(today.size());
        constexpr std::string_view kShip = "ship ", kColony = "colony ";
        const bool fitted = rest.starts_with(kShip)     ? read_ship(save, rest.substr(kShip.size()))
                            : rest.starts_with(kColony) ? read_colony(save, rest.substr(kColony.size()))
                                                        : false;
        if (!fitted) {
            OPENMOO2_LOG_WARN("save", "a line about the orders of this turn does not fit the game and is left out: {}",
                              log::untrusted(rest.substr(0, 40)));
        }
    }
}

const GoneShip* gone_ship(const SaveFile& save, std::size_t slot) {
    if (save.before_orders.ships.empty() || slot >= save.ships.size() || on_the_map(save, slot)) {
        return nullptr;
    }
    const auto found =
        std::ranges::find_if(save.before_orders.ships, [slot](const GoneShip& g) { return g.slot == slot; });
    return found != save.before_orders.ships.end() ? &*found : nullptr;
}

bool counts_on_map(const SaveFile& save, std::size_t slot) {
    return on_the_map(save, slot) || gone_ship(save, slot) != nullptr;
}

const Ship& shown_ship(const SaveFile& save, std::size_t slot) {
    const GoneShip* gone = gone_ship(save, slot);
    return gone != nullptr ? gone->record : save.ships.at(slot);
}

void show_gone_ships(const SaveFile& save, sim::RecordTable& ships, int viewer) {
    for (const GoneShip& g : save.before_orders.ships) {
        if (gone_ship(save, g.slot) == nullptr || g.slot >= ships.count() || g.record.owner == viewer) {
            continue;
        }
        const Bytes record = detail::encode_record(g.record);
        for (std::size_t i = 0; i < record.size(); ++i) {
            ships.w8(g.slot, static_cast<int>(i), record[i]);
        }
    }
}

const ColonyBefore* colony_before(const SaveFile& save, std::size_t slot) {
    const auto& notes = save.before_orders.colonies;
    const auto found = std::ranges::find_if(notes, [slot](const ColonyBefore& c) { return c.slot == slot; });
    return found != notes.end() ? &*found : nullptr;
}

SaveFile as_seen_by(SaveFile save, int viewer) {
    std::vector<GoneShip> ships;
    for (const GoneShip& g : save.before_orders.ships) {
        if (gone_ship(save, g.slot) != nullptr && g.record.owner != viewer) {
            ships.push_back(g);
        }
    }
    for (GoneShip& g : ships) {
        save.ships[g.slot] = std::move(g.record);
    }
    for (const ColonyBefore& c : save.before_orders.colonies) {
        if (c.slot >= save.colonies.size() || save.colonies[c.slot].owner == viewer) {
            continue;
        }
        for (std::size_t n = 0; n < sim::kSpecialBuildingOrder.size(); ++n) {
            if (((c.buildings >> n) & 1U) != 0) {
                save.colonies[c.slot].raw[kColonyBuildingFlagsOffset + sim::kSpecialBuildingOrder[n]] = 1;
            }
        }
    }
    save.before_orders = {};
    return save;
}

}  // namespace openmoo2::save
