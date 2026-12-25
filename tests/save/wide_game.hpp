// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A game with 13 empires for the tests (#573): a save with fewer empires in wide records, and the empires it has not
// yet as copies of those it has, each with a copy of one of their colonies at a star nobody lives at and two ships.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <set>
#include <string>

#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::test {

// A planet that can hold a colony, at a star without one that nobody of this helper took yet, else (`shared`) at any
// star; -1 = none is left.
inline int free_planet(const sim::EconomyState& s, int stars, int planets, std::set<int>& taken, bool shared = false) {
    const auto lived_at = [&](int star) {
        for (int c = 0; c < s.num_colonies; ++c) {
            if (s.colonies.i8(c, 0) != -1 && s.planets.u8(s.colonies.u16(c, 2), 2) == star) {
                return true;
            }
        }
        return false;
    };
    for (int p = 0; p < planets; ++p) {
        const int star = s.planets.u8(p, 2);
        constexpr int kPlanet = 3;  // +4: asteroids and gas giants hold no people
        if (star < stars && s.planets.u16(p, 0) == 0xFFFF && s.planets.u8(p, 4) == kPlanet &&
            (shared || (!taken.contains(star) && !lived_at(star)))) {
            taken.insert(star);
            return p;
        }
    }
    return -1;
}

// The save with `empires` empires, those it has at their numbers.
inline save::SaveFile many_empires(const save::SaveFile& from, int empires = 13) {
    auto wide = save::widen_save(from, "wide");
    REQUIRE(wide.has_value());
    auto state = save::to_economy_state(*wide, "wide");
    REQUIRE(state.has_value());
    sim::EconomyState& s = *state;
    const int old = s.num_players;
    const sim::EmpireLayout& lay = sim::kLayout13;
    std::set<int> taken;
    REQUIRE(old > 1);
    for (int e = old; e < empires; ++e) {
        const int like = 1 + (e - old) % (old - 1);  // a computer player
        s.num_players = e + 1;
        for (int b = 0; b < s.players.record_size(); ++b) {
            s.players.w8(e, b, s.players.u8(like, b));
        }
        for (const sim::wide::Array& a : sim::wide::kPlayerArrays) {  // it has met nobody
            for (int other = 0; other < sim::wide::kSlots; ++other) {
                for (int b = 0; b < a.size; ++b) {
                    const int at = other < sim::wide::kOld
                                       ? a.offset + other * a.size
                                       : sim::wide::entry_offset(sim::wide::kPlayer, a.offset, a.size, other);
                    s.players.w8(e, at + b, 0);
                }
            }
        }
        for (const int mask : sim::wide::kPlayerMasks) {
            s.players.set_mask(e, mask, 0);
        }
        // A copy of the first colony with people.
        int home = -1;
        for (int c = 0; c < s.num_colonies && home < 0; ++c) {
            home = s.colonies.i8(c, 0) == like && s.colonies.u8(c, 6) == 0 ? c : -1;
        }
        int planet = free_planet(s, wide->star_count, wide->planet_count, taken);
        planet = planet >= 0 ? planet : free_planet(s, wide->star_count, wide->planet_count, taken, true);
        int slot = 0;
        while (slot < s.num_colonies && s.colonies.i8(slot, 0) != -1) {
            ++slot;
        }
        REQUIRE(home >= 0);
        REQUIRE(planet >= 0);
        REQUIRE(slot < s.colonies.count());
        s.num_colonies = std::max(s.num_colonies, slot + 1);
        for (int b = 0; b < s.colonies.record_size(); ++b) {
            s.colonies.w8(slot, b, s.colonies.u8(home, b));
        }
        s.colonies.w8(slot, 0, e);
        s.colonies.w16(slot, 2, planet);
        s.planets.w16(planet, 0, slot);
        s.players.w16(e, 0x29, planet);  // its capital, not that of the empire it was copied from (#1090)
        for (int k = 0; k < s.colonies.u8(slot, 0x0A); ++k) {
            const std::uint32_t word = s.colonies.u32(slot, 0x0C + 4 * k);
            const bool own = sim::EmpireLayout::kind_of(word) == like;
            s.colonies.w32(slot, 0x0C + 4 * k,
                           (word & ~(lay.home | (own ? 0xFU : 0U))) | lay.home_bits(e) |
                               (own ? static_cast<std::uint32_t>(e) : 0U));
        }
        for (const int array : {0xB4, 0xC8}) {  // the growth of its own people
            s.colonies.w16_of(slot, array, e, s.colonies.u16_of(slot, array, like));
            s.colonies.w16_of(slot, array, like, 0);
        }
        for (int k = 0; k < s.stars.count(); ++k) {  // in a game with fewer empires the places of the others are 0
            s.stars.w8_of(k, 0x67, e, 0xFF);
        }
        const int star = s.planets.u8(planet, 2);
        s.stars.add_to_mask(star, 0x33, 1 << e);  // explored
        sim::recalc_star_marks(s.stars, s.planets, s.colonies, s.players, star);
        // Two ships like those of the other empire, in orbit there.
        for (int i = 0, copied = 0; i < s.num_ships && copied < 2; ++i) {
            if (s.ships.u8(i, 0x63) != like || s.ships.u8(i, 0x64) != 0 || s.num_ships >= s.ships.count()) {
                continue;
            }
            const int ship = s.num_ships++;
            for (int b = 0; b < s.ships.record_size(); ++b) {
                s.ships.w8(ship, b, s.ships.u8(i, b));
            }
            s.ships.w8(ship, 0x5D, e);
            s.ships.w8(ship, 0x63, e);
            s.ships.w16(ship, 0x65, star);
            s.ships.w16(ship, 0x67, s.stars.u16(star, 0x0F));
            s.ships.w16(ship, 0x69, s.stars.u16(star, 0x11));
            ++copied;
        }
    }
    const auto error = save::apply_economy_state(*wide, s, "wide");
    INFO((error ? error->message : std::string{}));
    REQUIRE_FALSE(error);
    CHECK(s.faults() == 0);
    return std::move(*wide);
}

}  // namespace openmoo2::test
