// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The orders of the ship design screen (#246, docs/design/commands.md): a design for one of the empire's five slots,
// and the design a refitted ship got on the screen. The rules are those of design_order.cpp.
#include <algorithm>
#include <charconv>
#include <format>
#include <system_error>
#include <utility>

#include "command_design.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "ship_design_internal.hpp"

namespace openmoo2::sim::cmd {
namespace {

constexpr int kEliminatedByte = 0x24;
constexpr int kDesignSlots = 0x326;  // the design records in the player record

// The design routines' view of a turn state; the player table is lent, not copied.
DesignState design_state(const TurnState& ts) {
    DesignState ds;
    ds.num_ships = ts.num_ships;
    ds.num_players = ts.num_players;
    ds.stardate = static_cast<int>(ts.stardate);
    ds.tactical_off = ts.options.tactical_combat_off;
    return ds;
}

// The ship's own design in the scratch slot of the player, as the original prepares the screen for a refit.
void ship_to_scratch(RecordTable& players, const RecordTable& ships, int player, int ship) {
    for (int k = 0; k < kDesignRecord; ++k) {
        players.w8(player, kDesignSlots + kDesignRecord * kDesignScratchSlot + k, ships.u8(ship, k));
    }
}

}  // namespace

CommandResult store_design_order(TurnState& ts, const TurnRules& rules, PlayerId player, const StoreDesign& o) {
    const auto no = [](CommandRefusal why, std::string text) {
        OPENMOO2_LOG_DEBUG("sim", "design order refused ({}): {}", to_string(why), text);
        return CommandResult{.refusal = why, .message = std::move(text), .bc = 0, .production = 0};
    };
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminatedByte) != 0) {
        return no(CommandRefusal::unknown_player,
                  std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    if (ts.options.tactical_combat_off != 0) {
        return no(CommandRefusal::bad_design, "the game designs the ships itself (Tactical Combat is off)");
    }
    if (o.slot >= kDesignScreenSlots) {
        return no(CommandRefusal::bad_design,
                  std::format("design slot {} does not exist (0..{})", o.slot, kDesignScreenSlots - 1));
    }
    DesignState ds = design_state(ts);
    ds.players = ts.players;
    if (const auto why = check_design(rules.design, ds, player, o.slot, o.design)) {
        return no(CommandRefusal::bad_design, std::format("design slot {}: {}", o.slot, *why));
    }
    store_design(rules.design, ds, player, o.slot, o.design);
    std::swap(ts.players, ds.players);
    OPENMOO2_LOG_DEBUG("sim", "empire {}: design slot {} holds a new design of hull class {}", player, o.slot,
                       o.design.hull);
    return {.refusal = CommandRefusal::none,
            .message = std::format("design slot {}: hull class {} stored", o.slot, o.design.hull),
            .bc = 0,
            .production = 0};
}

// A refit keeps the ship's hull class.
std::optional<std::string> check_refit_design(const RecordTable& players, const RecordTable& ships, const TurnState& ts,
                                              const DesignRules& rules, int player, int ship, const DesignSpec& spec) {
    DesignState ds = design_state(ts);
    ds.players = players;
    ship_to_scratch(ds.players, ships, player, ship);
    constexpr int kHull = 0x10;
    return check_design(rules, std::move(ds), player, kDesignScratchSlot, spec, ships.u8(ship, kHull));
}

// See the header.
std::optional<std::string> check_kept_design(const RecordTable& players, const TurnState& ts, const DesignRules& rules,
                                             int player, const DesignRecordBytes& design) {
    using namespace dsg;
    DesignState ds = design_state(ts);
    ds.players = players;
    ds.current = player;
    ds.speed_flag = 1;
    ShipDesign sd(rules, ds);
    RecordTable d(kDesignRecord, 1);
    for (int k = 0; k < kDesignRecord; ++k) {
        d.w8(0, k, design[static_cast<std::size_t>(k)]);
    }
    const auto known = [&](int tech) { return tech <= 0 || players.u8(player, kPlTechState + tech) == 3; };
    // `best`: what BUILD fits, also when the technique behind it is not known (the first of a kind).
    const auto part = [&](int type, int best, const auto& table) {
        return type == 0 || type == best ||
               (type < static_cast<int>(table.size()) && known(table[static_cast<std::size_t>(type)][0]));
    };
    constexpr int kKindByte = 0x11;
    const int hull = d.u8(0, kDHull);
    const auto name_end = design.begin() + kDHull;
    if (design[0] == 0 || std::find(design.begin(), name_end, std::uint8_t{0}) == name_end) {
        return "the kept design has no name";
    }
    if (hull > kDesignLargestHull || d.u8(0, kKindByte) != 0 || d.u8(0, kDPicture) > kDesignLargestPicture) {
        return std::format("the kept design is no warship of a hull class 0..{}", kDesignLargestHull);
    }
    const int drive = d.u8(0, kDDrive);
    if (!part(d.u8(0, kDShield), sd.look_shield(player), rules.shield) ||
        !part(d.u8(0, kDComputer), sd.look_computer(player), rules.computer) ||
        !part(drive, sd.look_drive(player), rules.drive) ||
        !part(d.u8(0, kDArmour), sd.look_armour(player), rules.armour)) {
        return "the kept design has a shield, computer, drive or armour that is not known";
    }
    const auto drive_parsecs = rules.drive[static_cast<std::size_t>(drive)][25];
    // A fast empire's kept design may still carry the two parsecs written by older versions.
    const auto old_bonus = players.u8(player, kPlOfficerFtl) != 0
                               ? std::min(drive_parsecs + kClassicFastShipsParsecs, 254)
                               : drive_parsecs;
    const auto kept_parsecs = std::max<std::int64_t>({sd.ftl_speed(player, drive), drive_parsecs, old_bonus});
    if (d.u8(0, kDFtl) > kept_parsecs) {
        return std::format("the kept design flies {} parsecs, more than drive {} allows", d.u8(0, kDFtl), drive);
    }
    for (int j = 0; j < kSlots; ++j) {
        const int o = kDWeapons + 8 * j;
        const int id = d.i16(0, o);
        if (id == 0) {
            continue;
        }
        if (id < 0 || id > kWeaponOncePerDesign || !known(rules.weapon[static_cast<std::size_t>(id)][0]) ||
            d.u8(0, o + 2) > kDesignWeaponCountMax || d.u8(0, o + 3) != d.u8(0, o + 2)) {
            return std::format("the kept design: weapon {} in slot {} is not known, or {} of them are too many", id,
                               j + 1, d.u8(0, o + 2));
        }
    }
    constexpr int kSpecialBits = 40;
    for (int id = 0; id < kSpecialBits; ++id) {
        if ((d.u8(0, kDSpecials + id / 8) >> (id % 8) & 1) != 0 &&
            (id == 0 || id >= kDesignSpecials - 1 || !known(rules.special[static_cast<std::size_t>(id)][0]))) {
            return std::format("the kept design has the special system {}, which is not known", id);
        }
    }
    RecordTable t(kDesignTemplate, 1);
    (void)sd.cost_of_design(player, d, &t);  // for the space
    // The routine counts the fighters 29 and 30 with the space of 31 (docs/re/ship-design.md section 10).
    constexpr int kFirstFighter = 29, kCountedFighter = 31;
    std::int64_t used = g32(t, kTSpaceUsed);
    for (int j = 0; j < kSlots; ++j) {
        const int o = kDWeapons + 8 * j;
        const int id = d.i16(0, o);
        if (id >= kFirstFighter && id < kCountedFighter) {
            const auto space = [&](int weapon) {
                return sd.weapon_space(player, weapon, d.u8(0, o + 2), d.u8(0, o + 4), d.u8(0, o + 7), 0);
            };
            used -= std::max<std::int64_t>(0, space(id) - space(kCountedFighter));
        }
    }
    if (used > g32(t, kTHullSpace)) {
        return std::format("the kept design needs {} space, the hull has {}", used, g32(t, kTHullSpace));
    }
    // Its price is the one the slot held. With several people at one computer the slots get the prices of whoever sat
    // there at the end of the round (refresh_player_designs), so it says nothing about the owner's price of today.
    if (d.u16(0, kDCost) == 0) {
        return "the kept design costs 0";
    }
    return std::nullopt;
}

void put_design(RecordTable& players, int player, int slot, const DesignRecordBytes& design) {
    for (std::size_t k = 0; k < design.size(); ++k) {
        players.w8(player, kDesignSlots + kDesignRecord * slot + static_cast<int>(k), design[k]);
    }
}

DesignLoan::DesignLoan(RecordTable& players, int player, int slot, const DesignRecordBytes* design)
    : player_(player), slot_(slot) {
    if (design == nullptr) {
        return;
    }
    players_ = &players;
    for (std::size_t k = 0; k < own_.size(); ++k) {
        own_[k] =
            static_cast<std::uint8_t>(players.u8(player, kDesignSlots + kDesignRecord * slot + static_cast<int>(k)));
    }
    put_design(players, player, slot, *design);
}

DesignLoan::~DesignLoan() {
    if (players_ != nullptr) {
        put_design(*players_, player_, slot_, own_);
    }
}

std::string record_to_text(const DesignRecordBytes& design) {
    std::string out;
    out.reserve(2 * design.size());
    for (const std::uint8_t b : design) {
        out += std::format("{:02X}", b);
    }
    return out;
}

std::optional<DesignRecordBytes> record_from_text(std::string_view text) {
    DesignRecordBytes out{};
    if (text.size() != 2 * out.size()) {
        return std::nullopt;
    }
    for (std::size_t k = 0; k < out.size(); ++k) {
        const std::string_view digits = text.substr(2 * k, 2);
        const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), out[k], 16);
        if (ec != std::errc{} || end != digits.data() + digits.size()) {
            return std::nullopt;
        }
    }
    return out;
}

void store_refit_design(RecordTable& players, const RecordTable& ships, const TurnState& ts, const DesignRules& rules,
                        int player, int ship, const DesignSpec& spec) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: refit design of ship {} stored", player, ship);
    ship_to_scratch(players, ships, player, ship);
    DesignState ds = design_state(ts);
    std::swap(ds.players, players);
    store_design(rules, ds, player, kDesignScratchSlot, spec);
    std::swap(ds.players, players);
}

}  // namespace openmoo2::sim::cmd
