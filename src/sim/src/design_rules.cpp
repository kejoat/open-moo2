// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loads the ship design tables (design_rules.hpp) from the rule file and checks that their ids stay inside them.
#include "openmoo2/sim/design_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {
namespace {

// The technology column of a design table: a number above the last technology. One below 0 is the next check's.
template <std::size_t R, std::size_t C>
Expected<bool, std::string> known_technologies(const RuleFile& f, std::string_view name, RuleMatrix<R, C>& m) {
    for (std::size_t r = 0; r < R; ++r) {
        if (m[r][0] >= kResearchApps) {
            OPENMOO2_TRY(rule_read::technology(f, name, r, 0, m[r][0]));
        }
    }
    return true;
}

}  // namespace

using namespace rule_read;
namespace defaults = battle_rule_defaults;

// Look up a rack by its persistent identifier, keeping older custom counts.
int DesignRules::shots_for_rack(int id) const noexcept {
    const auto at = std::ranges::find(kDesignRacks, id);
    return at == kDesignRacks.end() ? id : rack_shots[static_cast<std::size_t>(at - kDesignRacks.begin())];
}

int DesignRules::cost_for_rack(int id) const noexcept {
    const auto at = std::ranges::find(kDesignRacks, id);
    return at == kDesignRacks.end() ? 0 : rack_cost[static_cast<std::size_t>(at - kDesignRacks.begin())];
}

int DesignRules::space_for_rack(int id) const noexcept {
    const auto at = std::ranges::find(kDesignRacks, id);
    return at == kDesignRacks.end() ? 0 : rack_space[static_cast<std::size_t>(at - kDesignRacks.begin())];
}

// All design.* tables; the research columns are taken from the research tables.
Expected<DesignRules, std::string> DesignRules::from_rule_file(const RuleFile& f) {
    DesignRules r;
    OPENMOO2_TRY(battle_row(f, defaults::rack_shots, r.rack_shots));
    OPENMOO2_TRY(battle_row(f, defaults::rack_cost, r.rack_cost));
    OPENMOO2_TRY(battle_row(f, defaults::rack_space, r.rack_space));
    OPENMOO2_TRY(battle_row(f, defaults::arc_cost, r.arc_cost));
    OPENMOO2_TRY(battle_row(f, defaults::arc_space, r.arc_space));
    OPENMOO2_TRY(battle_row(f, defaults::speed_bonus, r.speed_bonus));
    if (f.find("movement.fast_ships_bonus") != nullptr) {
        OPENMOO2_TRY(scalar(f, "movement.fast_ships_bonus", r.fast_ships_parsecs, 0, 100));
    }
    constexpr std::int32_t lo = -100000;
    constexpr std::int32_t hi = 1'000'000;
    OPENMOO2_TRY(matrix(f, "design.hull", r.hull, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.weapon", r.weapon, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.special", r.special, lo, hi));
    OPENMOO2_TRY(matrix(f, "design.shield", r.shield, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.computer", r.computer, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.drive", r.drive, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.armour", r.armour, lo, hi));
    OPENMOO2_TRY(matrix(f, "design.weapon_mod", r.weapon_mod, lo, hi));
    OPENMOO2_TRY(matrix(f, "design.fuel", r.fuel, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.ai_weights", r.ai_weights, -1, hi));
    OPENMOO2_TRY(matrix(f, "design.ai_devices", r.ai_devices, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.weapon_flags", r.weapon_flags, 0, hi));
    OPENMOO2_TRY(matrix(f, "design.ai_wish", r.ai_wish, 0, hi));
    OPENMOO2_TRY(read_table(f, "design.ai_hull_min", 6, 1, 0, hi,
                            [&r](std::uint32_t row, std::uint32_t, std::int32_t v) { r.ai_hull_min[row] = v; }));
    OPENMOO2_TRY(read_table(f, "design.ai_refit_chance", 5, 1, 0, hi,
                            [&r](std::uint32_t row, std::uint32_t, std::int32_t v) { r.ai_refit_chance[row] = v; }));
    OPENMOO2_TRY(read_table(f, "design.unmapped_next", 1, 1, 0, hi,
                            [&r](std::uint32_t, std::uint32_t, std::int32_t v) { r.unmapped_next = v; }));
    // The limits narrower than 16 bits. A game that has its numbers already is limited by them first, so that each
    // number is limited and named once (#2078); a mod is told the 16 bits first, as before.
    const auto narrower = [&f, &r]() -> Expected<bool, std::string> {
        // Without tactical combat a ship costs one and a half times its hull, and that has to fit as well.
        constexpr std::int32_t kMostHullCost = 20000;
        for (std::size_t i = 0; i < r.hull.size(); ++i) {
            OPENMOO2_TRY(narrowed(f, "design.hull", i, 0, r.hull[i][0], 0, kMostHullCost,
                                  std::clamp(r.hull[i][0], 0, kMostHullCost)));
        }
        // Kept in a byte: marines (twice with their device) and the counts of the computer's designs (hull
        // columns 3..7), the combat speeds (read with a sign, 5 added) and the parsecs of a drive (2 added).
        constexpr std::int32_t kMostByte = 127, kMostSpeed = 120, kMostParsecs = 250;
        for (std::size_t i = 0; i < r.hull.size(); ++i) {
            for (std::size_t c = 3; c <= 7; ++c) {
                OPENMOO2_TRY(narrowed(f, "design.hull", i, c, r.hull[i][c], 0, kMostByte,
                                      std::clamp(r.hull[i][c], 0, kMostByte)));
            }
        }
        for (std::size_t i = 0; i < r.drive.size(); ++i) {
            for (std::size_t c = 13; c <= 24; ++c) {
                OPENMOO2_TRY(narrowed(f, "design.drive", i, c, r.drive[i][c], 0, kMostSpeed,
                                      std::clamp(r.drive[i][c], 0, kMostSpeed)));
            }
            OPENMOO2_TRY(narrowed(f, "design.drive", i, 25, r.drive[i][25], 0, kMostParsecs,
                                  std::clamp(r.drive[i][25], 0, kMostParsecs)));
        }
        // A number that names no technology, too: before the 16 bits, so that each is limited once.
        OPENMOO2_TRY(known_technologies(f, "design.weapon", r.weapon));
        OPENMOO2_TRY(known_technologies(f, "design.special", r.special));
        OPENMOO2_TRY(known_technologies(f, "design.shield", r.shield));
        OPENMOO2_TRY(known_technologies(f, "design.computer", r.computer));
        OPENMOO2_TRY(known_technologies(f, "design.drive", r.drive));
        OPENMOO2_TRY(known_technologies(f, "design.armour", r.armour));
        OPENMOO2_TRY(known_technologies(f, "design.fuel", r.fuel));
        return true;
    };
    if (reading_kept_numbers()) {
        OPENMOO2_TRY(narrower());
    }
    // The routines keep prices, sizes and hit points in 16 bits with a sign (#1984): a larger number turns negative.
    constexpr std::int32_t kLeast16 = -32768, kMost16 = 32767;
    OPENMOO2_TRY(narrowed_table(f, "design.hull", r.hull, 0, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.weapon", r.weapon, 0, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.special", r.special, kLeast16, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.shield", r.shield, 0, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.computer", r.computer, 0, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.drive", r.drive, 0, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.armour", r.armour, kLeast16, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.weapon_mod", r.weapon_mod, kLeast16, kMost16));
    OPENMOO2_TRY(narrowed_table(f, "design.fuel", r.fuel, 0, kMost16));
    if (!reading_kept_numbers()) {
        OPENMOO2_TRY(narrower());
    }
    // The computer's least numbers of missiles, and the field that stands for none: read as 16 bits, too.
    note_limit("design.ai_hull_min", 6, 1, 0, kMost16);
    for (std::size_t i = 0; i < r.ai_hull_min.size(); ++i) {
        OPENMOO2_TRY(narrowed(f, "design.ai_hull_min", i, 0, r.ai_hull_min[i], 0, kMost16, kMost16));
    }
    note_limit("design.unmapped_next", 1, 1, 0, kMost16);
    OPENMOO2_TRY(narrowed(f, "design.unmapped_next", 0, 0, r.unmapped_next, 0, kMost16, kMost16));
    OPENMOO2_TRY(technologies(f, "design.weapon", r.weapon));
    OPENMOO2_TRY(technologies(f, "design.special", r.special));
    OPENMOO2_TRY(technologies(f, "design.shield", r.shield));
    OPENMOO2_TRY(technologies(f, "design.computer", r.computer));
    OPENMOO2_TRY(technologies(f, "design.drive", r.drive));
    OPENMOO2_TRY(technologies(f, "design.armour", r.armour));
    OPENMOO2_TRY(technologies(f, "design.fuel", r.fuel));
    // Every id a table names must point into a table, or a lookup would leave it.
    for (int i = 0; i < kDesignAiWishes; ++i) {
        const auto& w = r.ai_wish[static_cast<std::size_t>(i)];
        const int limit = w[2] == 0 ? kDesignSpecials : kDesignWeapons;
        if (w[2] > 1) {
            return rule_outside(f, "design.ai_wish", static_cast<std::size_t>(i), 2, w[2], 0, 1);
        }
        if (w[1] >= limit) {
            return rule_outside(f, "design.ai_wish", static_cast<std::size_t>(i), 1, w[1], 0, limit - 1);
        }
    }
    for (int i = 0; i < kDesignAiDevices; ++i) {
        const auto& d = r.ai_devices[static_cast<std::size_t>(i)];
        const int limit = d[1] == 0 ? kDesignSpecials : kDesignWeapons;
        if (d[1] > 1) {
            return rule_outside(f, "design.ai_devices", static_cast<std::size_t>(i), 1, d[1], 0, 1);
        }
        if (d[0] >= limit) {
            return rule_outside(f, "design.ai_devices", static_cast<std::size_t>(i), 0, d[0], 0, limit - 1);
        }
    }
    OPENMOO2_TRY(row(f, "economy.government_ship_price", r.government_ship_price, 1, 24));  // as EconomyRules does
    const auto research = ResearchRules::from_rule_file(f);
    if (!research) {
        return Unexpected{research.error()};
    }
    r.field_next = research->field_next;
    r.field_tier = research->field_tier;
    r.field_cost = research->field_cost;
    r.app_field = research->app_field;
    r.app_kind = research->app_kind;
    r.field_apps = research->field_apps;
    OPENMOO2_LOG_TRACE("sim", "design rules read");
    return r;
}

}  // namespace openmoo2::sim
