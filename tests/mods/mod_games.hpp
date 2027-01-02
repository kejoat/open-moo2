// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Games for the tests of strangers' numbers (#158): made-up names, no game data. One that begins with changed numbers,
// and a late one in which nearly everything is there that a table speaks of: every technology and building, leaders
// with every skill, ships with every weapon and part, everybody at war with everybody and fleets above foreign
// colonies.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "mod_support.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::test {

// A session of the Remake whose next game has these switches and these tables. Of switches that exclude each other the
// first one counts.
inline app::Session mod_session(std::shared_ptr<const content::GameRules> tables,
                                const std::vector<std::string>& options) {
    app::Session session;
    session.rules = std::move(tables);
    session.game_mode = save::SidecarMode::modern;
    for (const std::string& id : options) {
        std::vector<std::string> more = session.new_game_rule_options;
        more.push_back(id);
        if (auto valid = sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, more)) {
            session.new_game_rule_options = std::move(*valid);
        }
    }
    return session;
}

// The new game with the rules of the session; nothing when its rules cannot make one (which a player is told).
inline std::optional<save::SaveFile> begin_game(app::Session& session, const sim::NewGameSettings& s,
                                                std::uint32_t seed, std::string* why = nullptr) {
    const auto no = [why](const std::string& text) {
        if (why != nullptr) {
            *why = text;
        }
        return std::nullopt;
    };
    const auto rules = app::new_game_rules(session);
    if (const std::string text = sim::player_count_error(rules->new_game, s.players); !text.empty()) {
        return no(text);
    }
    static const save::NewGameStateInput words = make_input(sim::NewGameSettings{}, 7, plain_picks());  // names, pools
    save::NewGameStateInput in = words;
    in.settings = s;
    const sim::HumanSetup human{.race = 5, .banner = 0};
    in.seed = seed;
    in.start = sim::new_game_start(rules->new_game, s, std::span{&human, 1}, seed, plain_picks());
    static const sim::GalaxyInputs inputs = synthetic_inputs();
    sim::GalaxySettings gs = sim::new_game_galaxy_settings(s, in.start, rules->leaders, seed);
    gs.options = rules->galaxy_options;
    const auto galaxy = sim::generate_galaxy(rules->galaxy, inputs, gs);
    if (!galaxy) {
        return no(galaxy.error());
    }
    in.galaxy = *galaxy;
    in.new_game = &rules->new_game;
    in.research = &rules->research;
    in.design = &rules->design;
    in.economy = &rules->economy;
    in.leaders = &rules->leaders;
    in.ai = &rules->ai;
    in.movement = &rules->movement;
    in.turn_small = &rules->small;
    in.diplomacy = &rules->diplomacy;
    auto game = save::build_new_game_save(in, "random mods");
    if (!game) {
        return no(game.error().message);
    }
    if (const auto read = save::to_game_state(*game, "random mods"); !read) {  // refused before it begins
        return no(read.error().message);
    }
    session.sidecar = save::Sidecar{};
    session.sidecar->options = session.new_game_rule_options;
    session.sidecar->rule_changes = session.new_game_mods.changes;
    return std::move(*game);
}

// Plays so many turns; false when a turn said that it cannot go on, and why. Whoever votes in a council abstains.
inline bool play_turns(save::SaveFile& game, const app::PlayRules& rules, int turns, std::string* why = nullptr) {
    sim::TurnHooks hooks;
    hooks.council_vote = [](const sim::CouncilState&, const sim::CouncilRules&) { return sim::kCouncilNobody; };
    for (int turn = 0; turn < turns; ++turn) {
        INFO("turn " << turn);
        auto state = save::to_turn_state(game, "random mods");
        INFO((state ? std::string{} : state.error().message));
        REQUIRE(state.has_value());
        const sim::TurnReport report = sim::run_turn(*state, rules, hooks);
        if (!report.ok) {
            INFO("no reason given");
            CHECK_FALSE(report.error.empty());
            if (why != nullptr) {
                *why = report.error;
            }
            return false;
        }
        const auto error = save::apply_turn_state(game, *state, "random mods");
        INFO((error ? error->message : std::string{}));
        REQUIRE_FALSE(error.has_value());
    }
    const auto read = save::to_game_state(game, "random mods");  // whoever has played can load it again
    INFO((read ? std::string{} : read.error().message));
    REQUIRE(read.has_value());
    return true;
}

// Numbers of a mod nobody would write, but which each table allows.
inline RuleFile random_numbers(std::mt19937& rng) {
    RuleFile changed = *shipped_rules().numbers;
    const std::size_t count = 1 + rng() % (rng() % 3 == 0 ? 50 : 4);
    for (std::size_t n = 0; n < count; ++n) {
        const auto& [name, limit] =
            *std::next(shipped_limits().begin(), static_cast<std::ptrdiff_t>(rng() % shipped_limits().size()));
        auto& values = changed.tables.at(name).values;
        std::int32_t& v = values[rng() % values.size()];
        const std::int64_t low = limit.lowest, high = limit.highest;
        switch (rng() % 6) {
            case 0:
                v = limit.lowest;
                break;
            case 1:
                v = limit.highest;
                break;
            case 2:
                v = static_cast<std::int32_t>(std::clamp<std::int64_t>(0, low, high));
                break;
            case 3:
                v = static_cast<std::int32_t>(
                    std::clamp<std::int64_t>(std::int64_t{v} * static_cast<std::int64_t>(rng() % 9) / 2, low, high));
                break;
            default:
                v = static_cast<std::int32_t>(
                    low + static_cast<std::int64_t>(rng() % static_cast<std::uint64_t>(high - low + 1)));
                break;
        }
    }
    return changed;
}

// Puts everything into a game that is some turns old. `kind` turns the ships' parts and the places of the fleets: 0 and
// 1 above foreign colonies, 2 half of them at the extra star.
inline void fill_with_everything(sim::TurnState& ts, int kind) {
    constexpr int kTech = 0x117, kTechs = 204, kTreasury = 0x32, kTreaty = 0x627, kTrade = 0x62F, kResearch = 0x637,
                  kContact = 0x584, kBuildings = 0x136, kCapital = 0x29, kPlanet = 2, kStarLeader = 0x42;
    const int empires = ts.num_players;
    std::vector<int> home;
    for (int e = 0; e < empires; ++e) {
        for (int t = 1; t < kTechs; ++t) {
            ts.players.w8(e, kTech + t, 3);
        }
        ts.players.w32(e, kTreasury, 200'000);
        for (int other = 0; other < empires; ++other) {
            if (other != e) {
                ts.players.w8(e, kContact + other, 1);
                ts.players.w8(e, kTreaty + other, kind == 3 ? (e + other) % 3 : 4);
                ts.players.w8(e, kTrade + other, kind == 3 ? 1 : 0);
                ts.players.w8(e, kResearch + other, kind == 3 ? 1 : 0);
            }
        }
        home.push_back(ts.planets.u8(ts.colonies.i16(ts.players.i16(e, kCapital), kPlanet), 2));
    }
    for (int c = 0; c < ts.num_colonies; ++c) {
        for (int b = 1; b <= 48 && ts.colonies.i8(c, 0) >= 0; ++b) {
            ts.colonies.w8(c, kBuildings + b, (b + kind) % 7 == 0 ? 0 : 1);
        }
    }
    // Androids and natives in each job, and people of another empire, here and there without the building that keeps
    // the peace among them (#2943).
    constexpr int kPeople = 0x0A, kWords = 0x0C, kPeaceBuilding = 1;
    const sim::EmpireLayout& layout = sim::layout_of(ts.players);
    for (int c = 0; c < ts.num_colonies; ++c) {
        const int owner = ts.colonies.i8(c, 0);
        if (owner < 0 || ts.colonies.u8(c, kPeople) < 5) {
            continue;
        }
        if (c % 2 == 0) {
            ts.colonies.w8(c, kBuildings + kPeaceBuilding, 0);
        }
        for (int k = 0; k < 4; ++k) {
            const int who = k == 0 ? (owner + 1) % empires : (k + c) % 4 == 0 ? layout.native() : layout.android();
            const std::uint32_t word = ts.colonies.u32(c, kWords + 4 * k) & ~0x18FU;
            ts.colonies.w32(c, kWords + 4 * k,
                            word | static_cast<std::uint32_t>(who) | (static_cast<std::uint32_t>(k % 3) << 7));
        }
    }
    // Kind 3: peace, treaties of every sort, and all stars taken. The council does not meet for all that.
    for (int s = 0; s < ts.num_stars && kind == 3; ++s) {
        constexpr int kMark = 0x14;
        if (ts.stars.u8(s, kMark) == 0xFF) {
            ts.stars.w8(s, kMark, s % empires);
        }
    }
    // Ships: every hull, part, weapon and device in turn.
    constexpr int kHull = 0x10, kKind = 0x11, kShield = 0x12, kDrive = 0x13, kSpeed = 0x14, kComputer = 0x15,
                  kArmour = 0x16, kSpecials = 0x17, kWeapons = 0x1C, kCost = 0x5E, kBase = 0x60, kOwner = 0x63,
                  kMode = 0x64, kStar = 0x65, kX = 0x67, kY = 0x69, kLevel = 0x71, kOfficer = 0x74;
    constexpr int kFleet = 6;
    int ship = 0;
    for (int e = 0; e < empires; ++e) {
        for (int k = 0; k < kFleet; ++k, ++ship) {
            for (int b = 0; b < sim::kShipRecord; ++b) {
                ts.ships.w8(ship, b, 0);
            }
            const int n = ship * 7 + kind * 5;
            const int star = kind == 2 && e % 2 == 0
                                 ? ts.num_stars
                                 : home[static_cast<std::size_t>((e + (kind == 3 ? 0 : 1 + k % 2)) % empires)];
            ts.ships.w8(ship, 0, 'S');
            ts.ships.w8(ship, kHull, (ship + kind) % 6);
            ts.ships.w8(ship, kKind, 0);
            ts.ships.w8(ship, kShield, n % 6);
            ts.ships.w8(ship, kDrive, 1 + n % 6);
            ts.ships.w8(ship, kSpeed, 1 + n % 6);
            ts.ships.w8(ship, kComputer, n % 6);
            ts.ships.w8(ship, kArmour, 1 + n % 6);
            for (int s = 0; s < 6; ++s) {
                const int bit = 1 + (n + s * 11) % 38;
                ts.ships.w8(ship, kSpecials + bit / 8, ts.ships.u8(ship, kSpecials + bit / 8) | (1 << (bit % 8)));
            }
            for (int w = 0; w < 8; ++w) {
                const int at = kWeapons + 8 * w;
                ts.ships.w16(ship, at, 1 + (n * 3 + w) % 45);
                ts.ships.w8(ship, at + 2, 4);
                ts.ships.w8(ship, at + 3, 4);
                ts.ships.w8(ship, at + 4, std::int64_t{1} << (w % 5));
                ts.ships.w16(ship, at + 5, std::int64_t{1} << ((n + w) % 14));
                ts.ships.w8(ship, at + 7, 5);
            }
            ts.ships.w16(ship, kCost, 500);
            ts.ships.w8(ship, kBase, 12);
            ts.ships.w8(ship, kOwner, e);
            ts.ships.w8(ship, kMode, 0);
            ts.ships.w16(ship, kStar, star);
            if (star < ts.num_stars) {
                ts.ships.w16(ship, kX, ts.stars.i16(star, 0xF));
                ts.ships.w16(ship, kY, ts.stars.i16(star, 0x11));
            }
            ts.ships.w8(ship, kLevel, n % 5);
            ts.ships.w16(ship, kOfficer, 0xFFFF);
        }
    }
    ts.num_ships = std::max(ts.num_ships, ship);
    // Leaders: in each empire some with every skill, on the ships and at home.
    constexpr int kExperience = 0x24, kLeaderKind = 0x23, kCommon = 0x26, kSpecial = 0x2A, kPlace = 0x35, kTimer = 0x37,
                  kStatus = 0x39, kEmployer = 0x3A;
    for (int lid = 0; lid < 4 * empires; ++lid) {
        const int e = lid % empires;
        const bool officer = lid < 2 * empires;
        const int place = officer ? kFleet * e + lid / empires : home[static_cast<std::size_t>(e)];
        ts.leaders.w16(lid, kExperience, 100 * (1 + lid % 11));
        ts.leaders.w8(lid, kLeaderKind, officer ? 0 : 1);
        // One skill of each pair, then of the other; the turn of 32 skills one by one goes with the number.
        ts.leaders.w32(lid, kCommon, lid % 3 == 0 ? 0x000FFFFFU : (0x55555U << (lid % 2)) & 0xFFFFFU);
        ts.leaders.w32(lid, kSpecial, lid % 3 == 0 ? 0x0003FFFFU : (0x15555U << (lid % 2)) & 0x3FFFFU);
        ts.leaders.w16(lid, kPlace, place);
        ts.leaders.w8(lid, kTimer, 0);
        ts.leaders.w8(lid, kStatus, 1);
        ts.leaders.w8(lid, kEmployer, e);
        if (officer) {
            ts.ships.w16(place, kOfficer, lid);
        } else {
            ts.stars.w8_of(place, kStarLeader, e, lid);
        }
    }
    ts.stardate = 35298;  // the invaders buy and events happen within the next turns
}

// A game like that, with the shipped numbers. The save is the start of the turn in which it all happens.
inline save::SaveFile full_game(app::Session& session, int kind) {
    sim::NewGameSettings s;
    s.players = kind == 1 ? 8 : 6;
    s.galaxy_size = 1;
    s.tech_level = 2;
    s.difficulty = static_cast<std::uint8_t>(1 + kind);
    s.tactical_combat = kind != 1;
    std::string why;
    auto game = begin_game(session, s, 4711U + static_cast<std::uint32_t>(kind), &why);
    INFO(why);
    REQUIRE(game.has_value());
    REQUIRE(play_turns(*game, *app::play_rules(session), 8));
    auto state = save::to_turn_state(*game, "full game");
    REQUIRE(state.has_value());
    fill_with_everything(*state, kind);
    const auto error = save::apply_turn_state(*game, *state, "full game");
    INFO((error ? error->message : std::string{}));
    REQUIRE_FALSE(error.has_value());
    return std::move(*game);
}

}  // namespace openmoo2::test
