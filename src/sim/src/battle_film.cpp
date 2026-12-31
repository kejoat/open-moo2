// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/battle_film.hpp"

#include <algorithm>
#include <cstddef>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {

// The guardian's owner and star, the fixed prize technology and the field of the random ones.
constexpr int kGuardianStar = 0;
constexpr int kRewardTech = 0x2F;
constexpr int kRewardField = 0x4A;  // the random technologies belong to this field
constexpr int kRandomTechs = 3;

// ship record
constexpr int kShDesignOwner = 0x5D, kShOwner = 0x63, kShMode = 0x64, kShStar = 0x65, kShX = 0x67, kShY = 0x69,
              kShOfficer = 0x74;
// star record
constexpr int kStX = 0x0F, kStY = 0x11;
// leader record
constexpr int kLePlace = 0x35, kLeStatus = 0x39, kLeEmployer = 0x3A;
constexpr int kAssigned = 1, kGone = 6;

}  // namespace

// The design of the ship the fallen guardian leaves as the prize.
std::array<std::uint8_t, 0x63> prize_ship_design(const std::string& name, const DesignRules* design) {
    struct Weapon {
        std::uint8_t id = 0;
        std::uint8_t count = 0;
        std::uint8_t arc = 0;
        std::uint8_t mods = 0;
        std::uint8_t ammo = 0;
    };
    constexpr std::array<Weapon, 6> kWeapons{{{4, 4, 1, 2, 0},
                                              {0x0B, 2, 1, 2, 0},
                                              {4, 10, 1, 0, 0},
                                              {0x0D, 2, 0x0F, 0, 0},
                                              {4, 10, 1, 4, 0},
                                              {0x18, 15, 1, 0, 10}}};
    constexpr std::uint8_t kHull = 3, kDrive = 6;
    constexpr std::size_t kFullHullSpeed = 13;  // design.drive: column of the speed of hull class 0
    std::array<std::uint8_t, 0x63> d{};
    for (std::size_t i = 0; i < std::min<std::size_t>(name.size(), 0x0F); ++i) {
        d.at(i) = static_cast<std::uint8_t>(name[i]);
    }
    d[0x10] = kHull;
    // Three devices of the bit field.
    d[0x13] = kDrive;
    d[0x14] = 8;
    d[0x15] = 5;  // computer
    d[0x16] = 6;  // armour
    for (const std::size_t device : {std::size_t{7}, std::size_t{0x18}, std::size_t{0x21}}) {
        d.at(0x17 + device / 8) |= static_cast<std::uint8_t>(1U << (device % 8));
    }
    // The weapons, 8 bytes each.
    std::size_t at = 0x1C;
    for (const Weapon& w : kWeapons) {
        d.at(at) = w.id;
        d.at(at + 2) = w.count;
        d.at(at + 3) = w.count;
        d.at(at + 4) = w.arc;
        d.at(at + 5) = w.mods;
        d.at(at + 7) = w.ammo;
        at += 8;
    }
    d[0x5C] = 0x2C;
    d[0x5E] = 0xF4;  // cost field: 500
    d[0x5F] = 0x01;
    d[0x60] = design != nullptr ? static_cast<std::uint8_t>(design->drive[kDrive][kFullHullSpeed + kHull] + 2) : 0;
    return d;
}

// The prize after the guardian falls: its ship, its officer and technologies.
BattleFilm guardian_reward(EconomyState& s, int empire, const std::string& ship_name, int max_officers,
                           const ResearchRules& research, const DesignRules& design, const GuardianRewardCalls& calls) {
    BattleFilm out;
    out.empire = empire;
    // The lost battle leaves the guardian's record in the table (its mode says it is gone): the prize takes it.
    int ship = -1;
    for (int k = 0; k < s.num_ships && ship < 0; ++k) {
        if (layout_of(s.players).is(SpecialOwner::guardian, s.ships.u8(k, kShOwner))) {
            ship = k;
        }
    }
    if (ship >= 0) {
        const auto head = prize_ship_design(ship_name, &design);
        for (int k = 0; k < s.ships.record_size(); ++k) {
            const auto at = static_cast<std::size_t>(k);
            s.ships.w8(ship, k, at < head.size() ? head.at(at) : 0);
        }
        s.ships.w8(ship, kShDesignOwner, empire);
        s.ships.w8(ship, kShOwner, empire);
        s.ships.w8(ship, kShMode, 0);
        s.ships.w16(ship, kShStar, kGuardianStar);
        s.ships.w16(ship, kShX, s.stars.u16(kGuardianStar, kStX));
        s.ships.w16(ship, kShY, s.stars.u16(kGuardianStar, kStY));
        s.ships.w16(ship, kShOfficer, kGuardianOfficer);
    }
    // The officer joins when there is room, else leaves the game.
    // On a map of a campaign he may serve already, this empire or another one: then he stays where he is (#2488).
    constexpr int kLastServing = 3;
    const bool serves =
        s.leaders.u8(kGuardianOfficer, kLeStatus) <= kLastServing && s.leaders.i8(kGuardianOfficer, kLeEmployer) >= 0;
    const bool already = serves || s.players.mark(kGuardianAlong) != 0 || leader_reserved(s.players, kGuardianOfficer);
    out.officer = !already && ship >= 0 && calls.officers(empire) < max_officers;
    if (out.officer) {
        note_hired(s.players, empire, kGuardianOfficer);
        s.leaders.w8(kGuardianOfficer, kLeStatus, kAssigned);
        s.leaders.w16(kGuardianOfficer, kLePlace, ship);
        s.leaders.w8(kGuardianOfficer, kLeEmployer, empire);
        const std::vector<int> brought = calls.gifts(kGuardianOfficer, empire);
        if (calls.name_gifts) {  // the original gives them without a word
            out.techs = brought;
        }
    } else if (already) {
        if (ship >= 0) {
            s.ships.w16(ship, kShOfficer, 0xFFFF);
        }
    } else {
        s.leaders.w16(kGuardianOfficer, kLePlace, 0xFFFF);
        s.leaders.w8(kGuardianOfficer, kLeEmployer, 0xFF);
        s.leaders.w8(kGuardianOfficer, kLeStatus, kGone);
        if (ship >= 0) {  // without a ship the original writes in front of the table
            s.ships.w16(ship, kShOfficer, 0xFFFF);
        }
    }
    // The fixed technology and up to three random ones of the field.
    const auto gain = [&](int app) {
        calls.gain_tech(empire, app);
        out.techs.push_back(app);
    };
    if (calls.may_get_tech(empire, kRewardTech)) {
        gain(kRewardTech);
    }
    std::vector<int> pool;
    for (int app = 0; app < static_cast<int>(research.app_field.size()); ++app) {
        if (research.app_field.at(static_cast<std::size_t>(app)) == kRewardField && calls.may_get_tech(empire, app)) {
            pool.push_back(app);
        }
    }
    for (int k = std::min(kRandomTechs, static_cast<int>(pool.size())); k > 0; --k) {
        const auto at = static_cast<std::size_t>(s.rng.rnd0(static_cast<std::uint32_t>(pool.size())));
        gain(pool.at(at));
        pool.at(at) = pool.back();
        pool.pop_back();
    }
    OPENMOO2_LOG_INFO("sim", "guardian prize for empire {}: ship record {}, officer joins {}, {} technologies", empire,
                      ship, out.officer, out.techs.size());
    return out;
}

}  // namespace openmoo2::sim
