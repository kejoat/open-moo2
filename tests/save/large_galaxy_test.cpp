// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Larger Remake galaxies (#163, docs/design/large-galaxies.md), step 1: the option `opt.galaxy.double_stars` with
// synthetic inputs (no game data): the generator's sizes and lane marks, the new game state with more star and planet
// slots, 20 turns on it, the Remake save round trip, and the refusals of the original's format.
#include <algorithm>
#include <array>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"
#include "synthetic_save.hpp"
#include "wide_game.hpp"

using namespace openmoo2;

namespace {

// Enough made-up star names and fonts for the largest galaxy.
sim::GalaxyInputs synthetic_inputs() {
    sim::GalaxyInputs in;
    for (int i = 0; i < 829; ++i) {
        in.star_names.push_back("Star" + std::to_string(i));
    }
    for (auto& f : in.fonts) {
        f.spacing = 1;
        for (std::size_t c = 0; c < 256; ++c) {
            f.advance[c] = static_cast<std::uint8_t>(3 + (c % 4));
        }
    }
    in.nebula_width = 120;
    in.nebula_height = 100;
    for (auto& m : in.nebula_masks) {
        m.assign(16 + 40 * 40, 0);
        m[0] = 40;
        m[2] = 40;
        for (std::size_t k = 16; k < m.size(); ++k) {
            m[k] = (k % 3 == 0) ? 9 : 0;
        }
    }
    return in;
}

// The program's rule tables, loaded once.
const content::GameRules& rules() {
    static const content::GameRules r = [] {
        auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return *loaded;
    }();
    return r;
}

// Settings for one generated galaxy.
sim::GalaxySettings galaxy_settings(std::uint8_t size, std::uint8_t players, std::uint32_t seed, bool doubled) {
    sim::GalaxySettings gs;
    gs.seed = seed;
    gs.size = size;
    gs.players = players;
    gs.options.stars_percent = doubled ? 200 : 100;
    return gs;
}

// Everything a new game's save needs, from made-up inputs.
save::NewGameStateInput make_input(std::uint8_t players, std::uint8_t size, std::uint32_t seed,
                                   const std::vector<std::string>& options = {"opt.galaxy.double_stars"},
                                   bool shape_as_high = false) {
    const auto inputs = synthetic_inputs();
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = size;
    s.tech_level = 1;
    std::vector<sim::PickBlock> picks(13);
    for (std::size_t r = 0; r < picks.size(); ++r) {
        picks[r][1] = static_cast<std::int8_t>(r % 3);
    }
    save::NewGameStateInput in;
    in.settings = s;
    in.seed = seed;
    in.start = sim::new_game_start(rules().new_game, s, 5, 0, seed, picks);
    sim::GalaxySettings gs = sim::make_galaxy_settings(s, in.start.traits, seed);
    gs.options = sim::galaxy_options_from(options);
    gs.shape_as_high = shape_as_high;
    const auto galaxy = sim::generate_galaxy(rules().galaxy, inputs, gs);
    if (!galaxy) {
        FAIL(galaxy.error());
    }
    in.galaxy = *galaxy;
    in.human_ruler = "Ruler";
    in.star_names = inputs.star_names;
    for (int r = 0; r < 13; ++r) {
        in.home_star_names.push_back("Home" + std::to_string(r));
        in.race_names.push_back("Race" + std::to_string(r));
        for (int k = 0; k < 8; ++k) {
            in.ruler_names.push_back("Ruler" + std::to_string(r) + "-" + std::to_string(k));
        }
    }
    for (int d = 0; d < 6; ++d) {
        in.hull_names.push_back("Hull" + std::to_string(d));
    }
    for (std::size_t k = 0; k < save::kMonsterKinds; ++k) {
        in.monster_names[k] = "Monster" + std::to_string(k);
    }
    in.leader_pool.resize(save::kPoolLeaders);
    for (auto& rec : in.leader_pool) {
        rec.fill(0);
        rec[0] = 'L';
        rec[0x39] = 0xFF;
        rec[0x3A] = 0xFF;
        rec[0x35] = 0xFF;
        rec[0x36] = 0xFF;
    }
    in.new_game = &rules().new_game;
    in.research = &rules().research;
    in.design = &rules().design;
    in.economy = &rules().economy;
    in.leaders = &rules().leaders;
    in.ai = &rules().ai;
    in.movement = &rules().movement;
    in.turn_small = &rules().turn_small;
    in.diplomacy = &rules().diplomacy;
    return in;
}

// The turn rules taken from the game rules.
sim::TurnRules turn_rules() {
    sim::TurnRules t;
    t.economy = rules().economy;
    t.research = rules().research;
    t.diplomacy = rules().diplomacy;
    t.espionage = rules().espionage;
    t.leaders = rules().leaders;
    t.events = rules().events;
    t.council = rules().council;
    t.movement = rules().movement;
    t.ai = rules().ai;
    t.small = rules().turn_small;
    return t;
}

// Copies of a warship of `empire` appear over a colony of `victim` at a star from `first_star` on. Empires of this
// galaxy live far from each other and would hardly meet in 100 turns.
void raid(sim::TurnState& s, int empire, int victim, int first_star = 72) {
    constexpr int kOwner = 0x63, kMode = 0x64, kStar = 0x65, kFree = 5, kCopies = 6;
    int star = -1;
    for (int c = 0; c < s.num_colonies; ++c) {
        if (s.colonies.i8(c, 0) == victim && s.planets.u8(s.colonies.i16(c, 2), 2) >= first_star) {
            star = s.planets.u8(s.colonies.i16(c, 2), 2);
        }
    }
    int model = -1;
    for (int i = 0; i < s.num_ships; ++i) {
        if (s.ships.i8(i, kOwner) == empire && s.ships.u8(i, 0x11) == 0 && s.ships.u8(i, kMode) < kFree) {
            model = i;
        }
    }
    int left = star >= 0 && model >= 0 ? kCopies : 0;
    for (int i = 0; i < sim::kShipSlotCount && left > 0; ++i) {
        if (i < s.num_ships && s.ships.u8(i, kMode) != kFree) {
            continue;
        }
        for (int k = 0; k < sim::kShipRecord; ++k) {
            s.ships.w8(i, k, s.ships.u8(model, k));
        }
        s.ships.w8(i, kMode, 0);
        s.ships.w16(i, kStar, star);
        s.ships.w16(i, 0x67, s.stars.u16(star, 0xF));
        s.ships.w16(i, 0x69, s.stars.u16(star, 0x11));
        s.ships.w16(i, 0x74, 0xFFFF);  // no officer
        s.ships.w16(i, 0x1C, 3);       // twenty of the first beam weapon, all round
        s.ships.w8(i, 0x1E, 20);
        s.ships.w8(i, 0x1F, 20);
        s.ships.w8(i, 0x20, 0x0F);
        s.num_ships = std::max(s.num_ships, i + 1);
        --left;
    }
}

// Every empire has met every other and is at war with it. Done before a turn, and again right before its battles (step
// 24 changes nothing by itself): the computer players may make peace in between.
void all_at_war(sim::TurnState& s) {
    constexpr int kContact = 0x584, kTreaty = 0x627, kWar = 5;
    for (int p = 0; p < s.num_players; ++p) {
        for (int q = 0; q < s.num_players; ++q) {
            if (p != q) {
                s.players.w8_of(p, kContact, q, 1);
                s.players.w8_of(p, kTreaty, q, kWar);
            }
        }
    }
}

// A game without random events and invaders: a monster at a meeting's star or a lost ship would come between.
void no_surprises(save::NewGameStateInput& in) {
    in.settings.random_events = false;
    in.settings.antarans = false;
}

// Two fleets that meet: the sides and the star.
struct Meeting {
    int strong = 0, weak = 0, star = 0;
};

// Armed ships of every empire meet an unarmed one of another empire (`step` further on) at a star of its own from
// `first_star` on, where nobody lives and no ship is. A computer player attacks a weaker fleet of an enemy there
// whatever the dice say (a colony only when its bombs suffice), so every meeting has to become a battle. Ships of
// earlier meetings are taken away (and raiders that are copies of them, so the raids come after this). Fails when there
// is no room for all.
std::vector<Meeting> meet(sim::TurnState& s, int step, int first_star) {
    constexpr int kOwner = 0x63, kDesigner = 0x5D, kKind = 0x11, kMode = 0x64, kStar = 0x65, kFree = 5, kArmed = 2;
    constexpr int kOfficer = 0x74, kStarX = 0xF, kStarY = 0x11, kClass = 0x16, kBlackHole = 6, kColonised = 0x38;
    constexpr int kWeapon = 0x1C, kWeapons = 8, kWeaponSize = 8;  // id, two counts, arc
    constexpr int kStrongBeam = 4;            // 30 points a shot (design.weapon), a shield takes 10 at most
    constexpr int kName = 0, kMark = 0x515A;  // the name "ZQ" tells the ships put there
    int model = -1;
    for (int i = 0; i < s.num_ships; ++i) {
        if (s.ships.u8(i, kMode) != kFree && s.ships.u16(i, kName) == kMark) {
            s.ships.w8(i, kMode, kFree);
        } else if (s.ships.u8(i, kMode) != kFree && s.ships.u8(i, kKind) == 0 && s.ships.i8(i, kOwner) >= 0 &&
                   s.ships.i8(i, kOwner) < s.num_players) {
            model = i;
        }
    }
    REQUIRE(model >= 0);
    const auto put = [&](int owner, int star, int beams) {
        int slot = 0;
        while (slot < s.num_ships && s.ships.u8(slot, kMode) != kFree) {
            ++slot;
        }
        REQUIRE(slot < sim::kShipSlotCount);
        for (int k = 0; k < sim::kShipRecord; ++k) {
            s.ships.w8(slot, k, s.ships.u8(model, k));
        }
        for (int k = 0; k < kWeapons * kWeaponSize; ++k) {
            s.ships.w8(slot, kWeapon + k, 0);
        }
        if (beams > 0) {  // all round, and stronger than every shield: else a later technology makes the fleet harmless
            s.ships.w16(slot, kWeapon, kStrongBeam);
            s.ships.w8(slot, kWeapon + 2, beams);
            s.ships.w8(slot, kWeapon + 3, beams);
            s.ships.w8(slot, kWeapon + 4, 0x0F);
        }
        s.ships.w8(slot, kOwner, owner);
        s.ships.w8(slot, kDesigner, owner);
        s.ships.w8(slot, kMode, 0);
        s.ships.w16(slot, kStar, star);
        s.ships.w16(slot, kStar + 2, s.stars.u16(star, kStarX));
        s.ships.w16(slot, kStar + 4, s.stars.u16(star, kStarY));
        s.ships.w16(slot, kOfficer, 0xFFFF);
        s.ships.w16(slot, kName, kMark);
        s.num_ships = std::max(s.num_ships, slot + 1);
    };
    const auto alone = [&s](int star) {
        for (int e = 0; e < s.num_players; ++e) {
            if (s.stars.mask_has(star, kColonised, e)) {
                return false;
            }
        }
        for (int c = 0; c < s.num_colonies; ++c) {
            if (s.colonies.i8(c, 0) != -1 && s.planets.u8(s.colonies.u16(c, 2), 2) == star) {
                return false;
            }
        }
        for (int i = 0; i < s.num_ships; ++i) {
            if (s.ships.u8(i, kMode) != kFree && s.ships.i16(i, kStar) == star) {
                return false;
            }
        }
        return s.stars.u8(star, kClass) != kBlackHole;
    };
    std::vector<Meeting> out;
    int star = first_star;
    for (int p = 0; p < s.num_players; ++p) {
        while (star < s.num_stars && !alone(star)) {
            ++star;
        }
        INFO("meeting " << p << " of " << s.num_players << ", stars " << s.num_stars);
        REQUIRE(star < s.num_stars);
        const Meeting m{.strong = p, .weak = (p + step) % s.num_players, .star = star};
        for (int k = 0; k < kArmed; ++k) {
            put(m.strong, star, 20);
        }
        put(m.weak, star, 0);
        out.push_back(m);
    }
    return out;
}

// Whether a battle of these two sides at their star is among the effects of the turn.
bool fought(const sim::TurnState& s, const Meeting& m) {
    constexpr int kBattle = 1;  // kind of an effect of source "battles": attacker, defender, star, colony, result
    return std::ranges::any_of(s.effects, [&m](const sim::TurnEffect& e) {
        return e.source == "battles" && e.v.at(0) == kBattle && e.v.at(1) == m.strong && e.v.at(2) == m.weak &&
               e.v.at(3) == m.star;
    });
}

}  // namespace

TEST_CASE("large galaxy: the option is registered as a Remake rule change in no preset", "[galaxy][large]") {
    const sim::RuleOptionDef* def = sim::find_rule_option(sim::rule_option_registry(), "opt.galaxy.double_stars");
    REQUIRE(def != nullptr);
    CHECK(def->kind == sim::RuleOptionKind::opt);
    CHECK(sim::available_in(*def, sim::RuleMode::remake));
    CHECK_FALSE(sim::available_in(*def, sim::RuleMode::classic));
    CHECK(def->implemented);
    CHECK_FALSE(def->recommended);
    CHECK(sim::galaxy_options_from({"opt.galaxy.double_stars"}).stars_percent ==
          200);  // older settings and saves keep it
    CHECK(sim::galaxy_options_from({"opt.galaxy.half_more_stars"}).stars_percent == 150);
    CHECK(sim::galaxy_options_from({"opt.galaxy.triple_stars"}).stars_percent == 300);
    CHECK(sim::galaxy_options_from({}).stars_percent == 100);
}

TEST_CASE("large galaxy: without the option the dimensions are the size table's", "[galaxy][large]") {
    for (std::uint8_t size = 0; size < 4; ++size) {
        const auto d = sim::galaxy_dimensions(rules().galaxy, size, {});
        const auto& row = rules().galaxy.size[size];
        CHECK(d.stars == row[0]);
        CHECK(d.cols == row[1]);
        CHECK(d.rows == row[2]);
        CHECK(d.extent_x == row[3]);
        CHECK(d.extent_y == row[4]);
        CHECK(d.scale == row[5]);
        CHECK(d.whole_scale == row[5]);
        CHECK(d.map_width == 506);
        CHECK(d.map_height == 400);
        CHECK(d.star_slots == 72);
        CHECK(d.planet_slots == 360);
        CHECK(d.planet_limit == rules().galaxy.planet_limit);
    }
}

TEST_CASE("large galaxy: twice the stars on 1.4 times the extent, every size", "[galaxy][large]") {
    const auto inputs = synthetic_inputs();
    constexpr std::array<int, 4> kStars{40, 72, 108, 142};
    constexpr std::array<int, 4> kWholeScale{14, 21, 28, 42};
    for (std::uint8_t size = 0; size < 4; ++size) {
        INFO("size " << int{size});
        sim::GalaxyOptions on;
        on.stars_percent = 200;
        const auto d = sim::galaxy_dimensions(rules().galaxy, size, on);
        CHECK(d.stars == kStars[size]);
        CHECK(d.whole_scale == kWholeScale[size]);
        CHECK(d.scale == rules().galaxy.size[size][5]);
        CHECK(d.extent_x == rules().galaxy.size[size][3] * 14 / 10);
        CHECK(d.cols * d.rows >= d.stars);
        CHECK(d.star_slots == std::max(72, d.stars + 1));
        CHECK(d.planet_slots == 5 * d.star_slots);
        for (const std::uint32_t seed : {0x1234U, 0xBADF00DU}) {
            const auto g = sim::generate_galaxy(rules().galaxy, inputs, galaxy_settings(size, 6, seed, true));
            if (!g) {
                FAIL(g.error());
            }
            CHECK(g->stars.size() == static_cast<std::size_t>(kStars[size]));
            CHECK(g->dimensions == d);
            CHECK(g->width == d.extent_x);
            CHECK(g->height == d.extent_y);
            std::set<std::pair<int, int>> spots;
            for (const auto& st : g->stars) {
                CHECK(st.x >= 0);
                CHECK(st.x <= d.extent_x);
                CHECK(st.y >= 0);
                CHECK(st.y <= d.extent_y);
                spots.emplace(st.x, st.y);
            }
            CHECK(spots.size() == g->stars.size());
            CHECK(g->planets.size() <= static_cast<std::size_t>(d.planet_slots));
            int homes = 0;
            for (const int p : g->home_planets) {
                homes += p >= 0 ? 1 : 0;
            }
            CHECK(homes == 6);
            // the same seed without the option is the original's galaxy
            const auto plain = sim::generate_galaxy(rules().galaxy, inputs, galaxy_settings(size, 6, seed, false));
            REQUIRE(plain.has_value());
            CHECK(plain->stars.size() == static_cast<std::size_t>(rules().galaxy.size[size][0]));
        }
    }
}

TEST_CASE("large galaxy: the geometric lane test equals the generator's lane bits", "[galaxy][large]") {
    const auto inputs = synthetic_inputs();
    int compared = 0;
    int blocked = 0;
    for (const std::uint32_t seed : {11U, 0x33333333U, 0x88888888U}) {
        const auto g = sim::generate_galaxy(rules().galaxy, inputs, galaxy_settings(3, 8, seed, true));
        REQUIRE(g.has_value());
        const int n = static_cast<int>(g->stars.size());
        const auto x = [&](int i) { return static_cast<std::int64_t>(g->stars[static_cast<std::size_t>(i)].x); };
        const auto y = [&](int i) { return static_cast<std::int64_t>(g->stars[static_cast<std::size_t>(i)].y); };
        const auto hole = [&](int i) {
            return g->stars[static_cast<std::size_t>(i)].spectral == sim::StarClass::black_hole;
        };
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < sim::kOriginalStarSlots && j < n; ++j) {
                const auto& bits = g->stars[static_cast<std::size_t>(i)].blocked_lanes;
                const bool bit = ((bits[static_cast<std::size_t>(j >> 3)] >> (j & 7)) & 1) != 0;
                CHECK(bit == sim::lane_marked(n, i, j, rules().galaxy.lane_block_radius, x, y, hole));
                ++compared;
                blocked += bit ? 1 : 0;
            }
        }
    }
    CHECK(compared > 0);
    CHECK(blocked > 0);  // the seeds have black holes on some lanes
}

// The computer players' range table, travel times and count of rival stars against the lane rule itself: the record's
// bit for stars below 72, the generator's geometry from there on (#515).
TEST_CASE("large galaxy: the computer players know the blocked lanes to every star (#515)", "[galaxy][large][ai]") {
    constexpr int kRange = 0x324, kSpeed = 0x5A0, kColonised = 0x38, kLanes = 0x1F, kWormhole = 0x29, kEverywhere = 200;
    const auto built = save::build_new_game_save(make_input(8, 3, 0x2468ACE0), "lanes");
    REQUIRE(built.has_value());
    auto world = save::to_economy_state(*built, "lanes");
    REQUIRE(world.has_value());
    sim::EconomyState& s = *world;
    const int n = built->star_count;
    REQUIRE(n == 142);
    const int radius = rules().movement.black_hole_radius;
    const auto blocked = [&s, n, radius](int from, int to) {
        if (to < sim::kOriginalStarSlots) {
            return ((s.stars.u8(from, kLanes + to / 8) >> (to % 8)) & 1) != 0;
        }
        return sim::lane_marked(
            n, from, to, radius, [&s](int i) { return std::int64_t{s.stars.i16(i, 0xF)}; },
            [&s](int i) { return std::int64_t{s.stars.i16(i, 0x11)}; },
            [&s](int i) { return s.stars.u8(i, 0x16) == 6; });
    };
    // Every empire reaches the whole map, empire 1 has colonies everywhere, no wormhole shortens a way.
    for (int p = 0; p < s.num_players; ++p) {
        s.players.w16(p, kRange, kEverywhere);
        s.players.w8(p, kSpeed, 10);
    }
    for (int star = 0; star < n; ++star) {
        s.stars.w8(star, kColonised, 1 << 1);
        s.stars.w8(star, kWormhole, 0xFF);
    }
    // The range table: the first colony of each empire stands at another star in every round.
    REQUIRE(s.num_colonies >= s.num_players);
    s.num_colonies = s.num_players;
    int high_blocked = 0, wrong_ranges = 0;
    for (int first = 0; first < n; first += s.num_players) {
        for (int c = 0; c < s.num_players; ++c) {
            s.colonies.w8(c, 0, c);
            s.planets.w8(s.colonies.i16(c, 2), 2, (first + c) % n);
        }
        sim::Ai ai(s, rules().economy, rules().ai);
        ai.data_pass(n, radius);
        for (int c = 0; c < s.num_players; ++c) {
            for (int star = 0; star < n; ++star) {
                const bool lane = blocked((first + c) % n, star);
                const auto at = static_cast<std::size_t>(star);
                high_blocked += lane && star >= sim::kOriginalStarSlots ? 1 : 0;
                wrong_ranges += ((ai.data().range[at] >> c) & 1) == (lane ? 1 : 0) ? 1 : 0;
                wrong_ranges += ((ai.data().range_ext[at] >> c) & 1) == (lane ? 1 : 0) ? 1 : 0;
            }
        }
    }
    CHECK(high_blocked > 0);  // the galaxy has blocked lanes to stars from number 72 on
    CHECK(wrong_ranges == 0);
    // Travel times between all stars, and the stars of empire 1 around each star.
    sim::Ai ai(s, rules().economy, rules().ai);
    ai.set_num_stars(n);
    ai.data_pass(n, radius);
    std::ranges::fill(ai.data().range_ext, std::uint16_t{0xFF});
    ai.strengths() = ai.strength_pass();
    sim::MovementState shell;
    sim::AiFleetData data;
    sim::AiFleetEnv env;
    env.num_stars = n;
    sim::AiFleets fleets(ai, shell, rules().movement, rules().leaders, data, env);
    fleets.data_tables();
    int wrong_turns = 0, wrong_counts = 0;
    for (int a = 0; a < n; ++a) {
        int open = 0;
        for (int b = 0; b < n; ++b) {
            const bool none = data.turns[data.turns_at(a, b, 0)] == 0xFF;
            wrong_turns += none != blocked(a, b) ? 1 : 0;
            open += blocked(b, a) ? 0 : 1;
        }
        wrong_counts += fleets.rival_stars_near(0, 1, a) != open ? 1 : 0;
    }
    CHECK(wrong_turns == 0);
    CHECK(wrong_counts == 0);
    CHECK(s.stars.faults() == 0);
}

// The travel table counts equal flights once and the stop search reads lined-up copies of it (#2120). Here every
// count is made again, one by one, and every filled stop is searched again in the table itself.
TEST_CASE("large galaxy: the computer players' travel tables hold each empire's own flight (#2120)",
          "[galaxy][large][ai]") {
    constexpr int kSpeed = 0x5A0, kX = 0xF, kY = 0x11, kColour = 0x16, kSpecial = 0x28, kWormhole = 0x29,
                  kColonised = 0x38, kZone = 0x39, kGateA = 0x3D, kGateB = 0x3E, kLanes = 0x1F;
    const auto built = save::build_new_game_save(make_input(8, 3, 0x2468ACE0), "flights");
    REQUIRE(built.has_value());
    auto world = save::to_economy_state(*built, "flights");
    REQUIRE(world.has_value());
    sim::EconomyState& s = *world;
    const int n = built->star_count;
    const int npl = s.num_players;
    const int radius = rules().movement.black_hole_radius;
    const std::array<int, 8> speeds{2, 3, 3, 5, 7, 2, 4, 6};
    for (int p = 0; p < npl; ++p) {
        s.players.w8(p, kSpeed, speeds[static_cast<std::size_t>(p)]);
    }
    // Nobody's zone, one empire's (for that one it is none) and two empires', in turn; gates of both kinds for some;
    // one wormhole; stars the stop search may not use.
    const auto mark = [n](sim::RecordTable& stars) {
        for (int star = 0; star < n; ++star) {
            stars.set_mask(star, kZone, star % 3 == 0 ? 0 : star % 3 == 1 ? 1 << 1 : (1 << 1) | (1 << 3));
            stars.set_mask(star, kGateA, star % 11 == 3 ? (1 << 0) | (1 << 2) : 0);
            stars.set_mask(star, kGateB, star % 7 == 5 ? (1 << 2) | (1 << 4) : 0);
            stars.w8(star, kWormhole, 0xFF);
        }
        stars.w8(7, kWormhole, 80);
        stars.w8(80, kWormhole, 7);
    };
    mark(s.stars);
    for (int star = 0; star < n; ++star) {
        s.stars.set_mask(star, kColonised, star % 5 == 0 ? 1 << 1 : 0);
    }
    s.stars.w8(9, kSpecial, 9);

    sim::Ai ai(s, rules().economy, rules().ai);
    ai.set_num_stars(n);
    ai.data_pass(n, radius);
    std::ranges::fill(ai.data().range_ext, std::uint16_t{0xFF});
    ai.strengths() = ai.strength_pass();
    sim::MovementState shell;
    sim::MovementNebula cloud;
    cloud.x = 250;
    cloud.y = 200;
    cloud.w = 120;
    cloud.h = 90;
    cloud.cells.assign(static_cast<std::size_t>(cloud.w) * static_cast<std::size_t>(cloud.h), 0xFF);
    shell.nebulae.push_back(cloud);
    sim::AiFleetData data;
    sim::AiFleetEnv env;
    env.num_stars = n;
    sim::AiFleets fleets(ai, shell, rules().movement, rules().leaders, data, env);

    const auto lane_blocked = [&s, n, radius](int from, int to) {
        if (to < sim::kOriginalStarSlots) {
            return ((s.stars.u8(from, kLanes + to / 8) >> (to % 8)) & 1) != 0;
        }
        return sim::lane_marked(
            n, from, to, radius, [&s](int i) { return std::int64_t{s.stars.i16(i, kX)}; },
            [&s](int i) { return std::int64_t{s.stars.i16(i, kY)}; },
            [&s](int i) { return s.stars.u8(i, kColour) == 6; });
    };
    // One flight by itself, on the fleet planner's own stars.
    const auto flight = [&](int p, int a, int b) {
        const auto& stars = shell.stars;
        if (a == b) {
            return 0;
        }
        if (stars.mask_has(a, kGateA, p) && stars.mask_has(b, kGateA, p)) {
            return 1;
        }
        if (stars.u8(a, kWormhole) == b) {
            return 1;
        }
        const bool both = stars.mask_has(a, kGateB, p) && stars.mask_has(b, kGateB, p);
        const int speed = s.players.u8(p, kSpeed) + (both ? 3 : 0);
        if ((!both && lane_blocked(a, b)) || speed == 0) {
            return 0xFF;
        }
        const sim::Movement movement(shell, rules().movement, rules().leaders);
        int x = stars.i16(a, kX);
        int y = stars.i16(a, kY);
        int turns = 0;
        while (x != stars.i16(b, kX) || y != stars.i16(b, kY)) {
            const sim::StepResult next = movement.step_position(p, x, y, b, speed, true);
            x = next.x;
            y = next.y;
            REQUIRE(++turns < 1000);
        }
        return turns & 0xFF;
    };
    // Every filled stop against a plain search over the travel table.
    const auto check_stops = [&] {
        const auto turns = [&data](int a, int b, int p) {
            return static_cast<int>(data.turns[data.turns_at(a, b, p)]);
        };
        const int none = std::min(data.stars, 254);
        int filled = 0, wrong = 0;
        for (int p = 0; p < npl; ++p) {
            const int speed = s.players.u8(p, kSpeed);
            for (int a = 0; a < n; ++a) {
                for (int b = 0; b < n; ++b) {
                    const std::size_t at = data.stop_at(a, b, p);
                    if (data.stop_cache[at + 1] == 0xFF) {
                        continue;
                    }
                    ++filled;
                    std::array<int, 4> want{0xFF, 0xFF, 0xFF, 0xFF};
                    const auto in_range = [&ai, p](int star) {
                        return ((ai.data().range[static_cast<std::size_t>(star)] >> p) & 1) != 0;
                    };
                    const auto wormhole = [&s](int star) { return s.stars.i8(star, kWormhole) != -1; };
                    const int pc = sim::Movement::parsecs_between(s.stars.i16(a, kX), s.stars.i16(a, kY),
                                                                  s.stars.i16(b, kX), s.stars.i16(b, kY));
                    const int straight = (speed + pc - 1) / speed;
                    if (!wormhole(a) && !wormhole(b) && turns(a, b, p) != 0xFF && turns(a, b, p) <= straight) {
                        want = {in_range(b) ? straight : 0xFF, in_range(b) ? b : none, straight, b};
                    } else {
                        for (int k = n - 1; want[0] > 1 && k >= 0; --k) {
                            const bool closed =
                                s.stars.u8(k, kColour) == 6 || s.stars.u8(k, kSpecial) == 9 ||
                                (!s.stars.mask_has(k, kColonised, p) && s.stars.mask(k, kColonised) != 0);
                            if (k != b && closed) {
                                continue;
                            }
                            const int u = turns(a, k, p) + turns(k, b, p);
                            const int hop = k == a ? b : k;
                            if (in_range(k) && u < want[0]) {
                                want[0] = u;
                                want[1] = hop;
                            }
                            if (u < want[2]) {
                                want[2] = u;
                                want[3] = hop;
                            }
                        }
                        want[1] = want[1] == 0xFF ? none : want[1];
                        want[3] = want[3] == 0xFF ? none : want[3];
                    }
                    for (std::size_t i = 0; i < want.size(); ++i) {
                        wrong += static_cast<int>(data.stop_cache[at + i]) != want[i] ? 1 : 0;
                    }
                }
            }
        }
        CHECK(filled > 100);
        CHECK(wrong == 0);
    };
    const auto check = [&] {
        std::ranges::fill(ai.data().range_ext, std::uint16_t{0xFF});
        fleets.data_tables();
        int wrong = 0;
        for (int p = 0; p < npl; ++p) {
            for (int a = 0; a < n; ++a) {
                for (int b = 0; b < n; ++b) {
                    wrong += static_cast<int>(data.turns[data.turns_at(a, b, p)]) != flight(p, a, b) ? 1 : 0;
                }
            }
        }
        CHECK(wrong == 0);
        check_stops();
    };
    check();
    // The same object again after a change of speeds and zones: nothing of the first tables may come back.
    s.players.w8(1, kSpeed, 6);
    s.players.w8(4, kSpeed, 2);
    for (int star = 0; star < n; star += 2) {
        s.stars.set_mask(star, kZone, star % 4 == 0 ? 1 << 2 : 0);
        shell.stars.set_mask(star, kZone, star % 4 == 0 ? 1 << 2 : 0);
    }
    check();
}

TEST_CASE("large galaxy: a new game runs 20 turns and survives the Remake save round trip", "[galaxy][large][save]") {
    const auto in = make_input(8, 3, 0x2468ACE0);
    auto built = save::build_new_game_save(in, "large");
    REQUIRE(built.has_value());
    const save::SaveLayout layout = save::SaveLayout::of(*built);
    CHECK(layout.star_slots == 143);
    CHECK(layout.planet_slots == 715);
    CHECK_FALSE(layout.original());
    CHECK(built->star_count == 142);
    CHECK(built->planet_count == in.galaxy.planets.size());
    // the original cannot hold it
    const auto refused = save::check_original_layout(*built, "large");
    REQUIRE(refused.has_value());
    CHECK(refused->code == save::SaveErrorCode::not_original_layout);
    // the map reads it (whole galaxy at scale 42)
    const auto block = save::read_galaxy_block(*built, "large");
    REQUIRE(block.has_value());
    CHECK(block->whole_galaxy_scale == 42);
    CHECK(block->galaxy_width == in.galaxy.width);
    const auto view = save::to_game_state(*built, "large");
    REQUIRE(view.has_value());
    CHECK(view->galaxy.stars.size() == 142);
    // 20 turns
    auto state = save::to_turn_state(*built, "large");
    REQUIRE(state.has_value());
    CHECK(state->stars.count() == 143);
    CHECK(state->planets.count() == 715);
    const sim::TurnRules tr = turn_rules();
    for (int turn = 0; turn < 20; ++turn) {
        const sim::TurnReport report = sim::run_turn(*state, tr);
        INFO("turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
    }
    CHECK(state->stardate == 35020);
    CHECK(state->stars.faults() == 0);
    CHECK(state->planets.faults() == 0);
    REQUIRE_FALSE(save::apply_turn_state(*built, *state, "large").has_value());
    CHECK(built->header.stardate_x10 == 35020);
    // Remake save: write, read, back to the game
    const auto remake = save::from_original_save(*built, std::nullopt, save::kOriginNewGame, "", "large");
    REQUIRE(remake.has_value());
    CHECK(remake->table("star")->slots() == 143);
    CHECK(remake->table("star")->count == 142);
    CHECK(remake->table("planet")->slots() == 715);
    const auto bytes = save::serialize_remake_save(*remake, "large");
    REQUIRE(bytes.has_value());
    const auto parsed = save::parse_remake_save(*bytes, "large");
    REQUIRE(parsed.has_value());
    CHECK(*parsed == *remake);
    const auto game = save::to_game_save(*parsed, "large");
    REQUIRE(game.has_value());
    CHECK(*save::serialize_save(*game, "again") == *save::serialize_save(*built, "large"));
    // export to the original's format is refused with the table that does not fit
    const auto exported = save::to_original_save(*parsed, "large");
    REQUIRE_FALSE(exported.has_value());
    CHECK(exported.error().code == save::RemakeErrorCode::does_not_fit);
    CHECK(exported.error().message.find("slots, the original holds") != std::string::npos);
    // and the game goes on after loading
    auto again = save::to_turn_state(*game, "again");
    REQUIRE(again.has_value());
    const sim::TurnReport report = sim::run_turn(*again, tr);
    INFO(report.error);
    CHECK(report.ok);
}

namespace {

// 100 stars; a colony ship of empire 0 waits at `star`, which that empire holds alone.
save::SaveFile game_with_colony_ship(std::size_t star) {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(5), "s.gam");
    REQUIRE(parsed.has_value());
    save::SaveFile g = std::move(*parsed);
    g.header.header_u32_0 = save::kFormatVersion;
    g.header.colony_slot_high_water = 10;
    g.header.description = "Synthetic, test";
    g.header.stardate_x10 = 35100;
    g.header.raw[0x2B] = g.header.raw[0x2C] = 0;
    g.header.raw[0x102] = 2;  // difficulty
    g.stars.resize(100, g.stars[0]);
    g.planets.resize(500, g.planets[0]);
    g.star_count = 100;
    for (save::Star& s : g.stars) {
        s.raw[0x37] = 0xFF;  // nobody holds it alone
        s.raw[0x35] = 0;     // nobody has declined
    }
    g.stars[star].raw[0x37] = 0;
    g.players[0].raw[0x24] = 0;
    std::fill(g.tail.begin() + (save::kReservedOffset - save::kTailOffset), g.tail.end(), std::uint8_t{0});
    g.tail[save::kReportsDoneOffset - save::kTailOffset] = 0;
    for (std::size_t k = 0; k < save::kColoniseDoneBytes; ++k) {
        g.tail[save::kColoniseDoneOffset - save::kTailOffset + k] = 0;
    }
    save::Ship& ship = g.ships[3];
    ship.owner = 0;
    ship.mode = 0;
    ship.star_or_trip = static_cast<std::uint16_t>(star);
    ship.raw[0x11] = 1;                   // a colony ship
    ship.raw[0x24] = ship.raw[0x25] = 0;  // without an order
    ship.raw[0x80] = 0;                   // not new in this turn
    // Written and read once, so that the records and their bytes say the same.
    const auto bytes = save::serialize_save(g, "big");
    REQUIRE(bytes.has_value());
    auto again = save::parse_save(*bytes, "big", save::SaveLayout::of(g));
    REQUIRE(again.has_value());
    return std::move(*again);
}

}  // namespace

TEST_CASE("large galaxy: a star that is done asks no more, also behind star 71 and after loading (#1007)",
          "[galaxy][large][save]") {
    for (const std::size_t star : {std::size_t{70}, std::size_t{71}, std::size_t{72}, std::size_t{99}}) {
        INFO("star " << star);
        save::SaveFile g = game_with_colony_ship(star);
        auto ts = save::to_turn_state(g, "big");
        REQUIRE(ts.has_value());
        REQUIRE(sim::next_colonise_question(*ts, 0).has_value());
        ts->colonise_done[star / 8] = static_cast<std::uint8_t>(1U << (star % 8));
        CHECK_FALSE(sim::next_colonise_question(*ts, 0).has_value());
        REQUIRE_FALSE(save::apply_turn_state(g, *ts, "big").has_value());
        const auto after = save::to_turn_state(g, "big");
        REQUIRE(after.has_value());
        CHECK(after->colonise_done == ts->colonise_done);
        CHECK_FALSE(sim::next_colonise_question(*after, 0).has_value());
        const auto file = save::from_original_save(g, std::nullopt, save::kOriginNewGame, "", "big.omsave");
        REQUIRE(file.has_value());
        const auto loaded = save::to_game_save(*file, "big.omsave");
        REQUIRE(loaded.has_value());
        const auto later = save::to_turn_state(*loaded, "big.omsave");
        REQUIRE(later.has_value());
        CHECK(later->colonise_done == ts->colonise_done);
    }
    // A galaxy of the original's size never writes into the reserved block.
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(5), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.colony_slot_high_water = 10;
    parsed->header.raw[0x102] = 2;  // difficulty
    auto ts = save::to_turn_state(*parsed, "small");
    REQUIRE(ts.has_value());
    const auto tail = parsed->tail;
    ts->colonise_done[12] = 0xFF;
    REQUIRE_FALSE(save::apply_turn_state(*parsed, *ts, "small").has_value());
    CHECK(parsed->tail == tail);
}

TEST_CASE("large galaxy: an original-size game keeps the original's layout and export", "[galaxy][large][save]") {
    save::SaveFile s;
    s.colonies.resize(save::kColonySlots);
    s.planets.resize(save::kPlanetSlots);
    s.stars.resize(save::kStarSlots);
    s.players.resize(save::kPlayerSlots);
    s.ships.resize(save::kShipSlots);
    s.star_gap.resize(save::kPlayerCountOffset - save::kStarGapOffset);
    s.tail.resize(save::kStandardSize - save::kTailOffset);
    const auto l = save::SaveLayout::of(s);
    CHECK(l.original());
    CHECK(l.star_offset() == save::kStarOffset);
    CHECK(l.tail_offset() == save::kTailOffset);
    CHECK(s.file_size() == save::kStandardSize);
    // two more star slots move everything after the star table by two records, the planets by ten more
    s.stars.resize(save::kStarSlots + 2);
    s.planets.resize(save::kPlanetSlots + 10);
    const auto big = save::SaveLayout::of(s);
    CHECK(big.star_count_offset() == save::kStarCountOffset + 10 * save::kPlanetSize);
    CHECK(big.at(save::kPlayerOffset) == save::kPlayerOffset + 10 * save::kPlanetSize + 2 * save::kStarSize);
    const auto bytes = save::serialize_save(s, "big");
    REQUIRE(bytes.has_value());
    CHECK(bytes->size() == s.file_size());
    const auto back = save::parse_save(*bytes, "big", big);
    REQUIRE(back.has_value());
    CHECK(back->stars.size() == save::kStarSlots + 2);
    CHECK(back->planets.size() == save::kPlanetSlots + 10);
    CHECK(*save::serialize_save(*back, "big") == *bytes);
    // fewer slots than the original's are refused
    s.stars.resize(save::kStarSlots - 1);
    CHECK_FALSE(save::serialize_save(s, "small").has_value());
}

TEST_CASE("wide galaxy: Remake rule changes in no preset, never in Classic, off = the same galaxy (#1430)",
          "[galaxy][large][wide]") {
    const auto registry = sim::rule_option_registry();
    using Shape = sim::GalaxyShape;
    const std::vector<std::tuple<std::string, std::string, Shape>> shapes{
        {"opt.galaxy.shape_16_9", "opt.galaxy.wide", Shape::wide_16_9},
        {"opt.galaxy.shape_21_9", "opt.galaxy.wide_21_9", Shape::wide_21_9},
        {"opt.galaxy.shape_32_9", "opt.galaxy.wide_32_9", Shape::wide_32_9}};
    for (const auto& [now, before, shape] : shapes) {
        INFO(now);
        for (const std::string& id : {now, before}) {
            const sim::RuleOptionDef* def = sim::find_rule_option(registry, id);
            REQUIRE(def != nullptr);
            CHECK(sim::available_in(*def, sim::RuleMode::remake));
            CHECK_FALSE(sim::available_in(*def, sim::RuleMode::classic));
            CHECK_FALSE(sim::validate_rule_options(registry, sim::RuleMode::classic, {id}).has_value());
            CHECK(sim::validate_rule_options(registry, sim::RuleMode::remake, {id}).has_value());
            CHECK(def->implemented);
            CHECK_FALSE(def->recommended);
            CHECK(sim::has_rule_line(*def) == (id == "opt.galaxy.shape_16_9"));  // one row for all shapes (#1698)
            CHECK(sim::galaxy_options_from({id}).shape == shape);
            CHECK(sim::galaxy_options_from({id}).shape_same_stars == (id == before));
        }
        CHECK_FALSE(sim::validate_rule_options(registry, sim::RuleMode::remake, {now, before}).has_value());
    }
    CHECK_FALSE(sim::galaxy_options_from({}).wide());
    CHECK(sim::find_rule_option(registry, "opt.galaxy.fit_window") == nullptr);
}

TEST_CASE("wide galaxy: the shapes of before, the same stars and area, every size", "[galaxy][large][wide]") {
    const auto inputs = synthetic_inputs();
    using Shape = sim::GalaxyShape;
    const Shape shape = GENERATE(Shape::wide_16_9, Shape::wide_21_9, Shape::wide_32_9);
    INFO("shape " << sim::shape_name(shape));
    for (std::uint8_t size = 0; size < 4; ++size) {
        for (const int percent : sim::kStarPercents) {
            INFO("size " << int{size} << " stars " << percent);
            sim::GalaxyOptions plain;
            plain.stars_percent = percent;
            sim::GalaxyOptions on = plain;
            on.shape = shape;
            on.shape_same_stars = true;
            const auto p = sim::galaxy_dimensions(rules().galaxy, size, plain);
            const auto d = sim::galaxy_dimensions(rules().galaxy, size, on);
            CHECK(d.stars == p.stars);
            CHECK(d.planet_limit == p.planet_limit);
            CHECK(d.scale == p.scale);
            CHECK(sim::wide_galaxy(d.extent_x, d.extent_y));
            CHECK_FALSE(sim::wide_galaxy(p.extent_x, p.extent_y));
            CHECK(d.even_x == p.extent_x);
            const double area = static_cast<double>(d.extent_x * d.extent_y) / (p.extent_x * p.extent_y);
            CHECK(area > 0.99);
            CHECK(area < 1.01);
            // the whole map fits into the original's window, and no original save can hold it
            CHECK(d.extent_x * 10 / d.whole_scale <= 506);
            CHECK(d.extent_y * 10 / d.whole_scale <= 400);
            CHECK(d.star_slots > sim::kOriginalStarSlots);
            for (const std::uint32_t seed : {0x1234U, 0xBADF00DU, 77U}) {
                auto gs = galaxy_settings(size, static_cast<std::uint8_t>(std::min(sim::most_empires(size, on), 8)),
                                          seed, false);
                gs.options = on;
                const auto g = sim::generate_galaxy(rules().galaxy, inputs, gs);
                if (!g) {
                    FAIL(g.error());
                }
                CHECK(g->stars.size() == static_cast<std::size_t>(d.stars));
                CHECK(g->width == d.extent_x);
                CHECK(g->height == d.extent_y);
                int right = 0;
                std::set<std::pair<int, int>> spots;
                for (const auto& st : g->stars) {
                    CHECK((st.x >= 0 && st.x <= d.extent_x && st.y >= 0 && st.y <= d.extent_y));
                    right += st.x > p.extent_x ? 1 : 0;
                    spots.emplace(st.x, st.y);
                }
                CHECK(spots.size() == g->stars.size());
                CHECK((percent < 100 || right > 0));  // the added width is used, by a few stars not in every galaxy
                CHECK(std::ranges::count(g->home_planets, -1) == 0);
            }
        }
    }
}

TEST_CASE("wide galaxy: the form of its window, with as many more stars as room, every size (#1430, #1683)",
          "[galaxy][large][wide]") {
    using Shape = sim::GalaxyShape;
    // The stars of the four sizes with the original's number, as the texts and the website say them.
    const std::map<Shape, std::array<int, 4>> stars{{Shape::wide_16_9, {29, 52, 78, 102}},
                                                    {Shape::wide_21_9, {39, 71, 106, 139}},
                                                    {Shape::wide_32_9, {61, 110, 165, 217}}};
    const std::map<Shape, double> wider{{Shape::wide_16_9, 1.44}, {Shape::wide_21_9, 1.96}, {Shape::wide_32_9, 3.0625}};
    int full = 0;
    for (const auto& [shape, count] : stars) {
        for (std::uint8_t size = 0; size < 4; ++size) {
            for (const int percent : sim::kStarPercents) {
                INFO(sim::shape_name(shape) << ", size " << int{size} << ", stars " << percent);
                sim::GalaxyOptions plain;
                plain.stars_percent = percent;
                sim::GalaxyOptions on = plain;
                on.shape = shape;
                const auto p = sim::galaxy_dimensions(rules().galaxy, size, plain);
                const auto d = sim::galaxy_dimensions(rules().galaxy, size, on);
                const auto high = sim::galaxy_dimensions(rules().galaxy, size, on, true);  // as made until 2026-12-27
                CHECK((percent != 100 || d.stars == count[size]));
                CHECK(high.stars == d.stars);
                CHECK(high.stars_wanted == d.stars_wanted);
                CHECK(high.planet_limit == d.planet_limit);
                CHECK(high.star_slots == d.star_slots);
                CHECK(high.edge == 0);
                CHECK(p.edge == 0);
                CHECK(p.stars_wanted == p.stars);
                CHECK(std::abs(d.stars_wanted - p.stars * wider.at(shape)) <= 0.5);
                CHECK(d.stars == std::min(d.stars_wanted, sim::kMostStars));
                // The room of a star is that of the original's shape, also when the galaxy cannot hold them all.
                const double room = static_cast<double>(high.extent_x) * high.extent_y / d.stars;
                const double before = static_cast<double>(p.extent_x) * p.extent_y / p.stars;
                CHECK(std::abs(room / before - 1.0) < (percent < 100 ? 0.04 : 0.02));  // whole stars
                const double form = static_cast<double>(high.extent_x) / high.extent_y;
                const double form_before = static_cast<double>(p.extent_x) / p.extent_y;
                CHECK(std::abs(form / form_before / wider.at(shape) - 1.0) < 0.01);
                CHECK((d.stars < d.stars_wanted || high.extent_y == p.extent_y));
                // Now the same room lies inside the edge, with the 25 pixels around it that the original's map has.
                const double around = 5.0 * d.scale - 2.0 * d.edge;
                CHECK(std::abs((d.extent_x + around) * (d.extent_y + around) / d.stars / before - 1.0) <
                      (percent < 100 ? 0.04 : 0.02));
                // The map fills the window it is made for, at a whole scale.
                const auto k = static_cast<std::size_t>(shape);
                const int scale = (d.extent_y * 10 + sim::kShapeLines - 1) / sim::kShapeLines;
                CHECK(d.extent_x == sim::kShapeColumns[k] * scale / 10);
                CHECK(d.extent_y == sim::kShapeLines * scale / 10);
                CHECK(d.edge * 10 >= 20 * scale);
                full += d.stars < d.stars_wanted ? 1 : 0;
                CHECK(d.scale == p.scale);
                CHECK(d.cols * d.rows >= d.stars);
                CHECK(sim::wide_galaxy(d.extent_x, d.extent_y));
                CHECK(d.extent_x * 10 / d.whole_scale <= 506);
                CHECK(d.extent_y * 10 / d.whole_scale <= 400);
                CHECK(d.star_slots > sim::kOriginalStarSlots);  // no save of the original can hold it
                CHECK(d.star_slots <= 255);
            }
        }
    }
    CHECK(full == 13);  // docs/design/large-galaxies.md names them
}

// What the player sees: the free space between the frame and the outermost stars, in pixels of the whole map.
// A case for each shape and size (#2397): `Part` / 4 is the shape, `Part` % 4 the size.
TEMPLATE_TEST_CASE_SIG("wide galaxy: the outermost stars are as far from the frame on all four sides (#1683)",
                       "[galaxy][large][wide]", ((int Part), Part), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11) {
    const auto inputs = synthetic_inputs();
    constexpr std::array<sim::GalaxyShape, 3> kShapes{sim::GalaxyShape::wide_16_9, sim::GalaxyShape::wide_21_9,
                                                      sim::GalaxyShape::wide_32_9};
    const sim::GalaxyShape shape = kShapes[static_cast<std::size_t>(Part / 4)];
    const int columns = sim::kShapeColumns[static_cast<std::size_t>(shape)];
    const auto size = static_cast<std::uint8_t>(Part % 4);
    for (const int percent : sim::kStarPercents) {
        for (std::uint32_t i = 0; i < 4; ++i) {
            auto gs = galaxy_settings(size, 2, (i + 1U) * 2654435761U, false);
            gs.options.shape = shape;
            gs.options.stars_percent = percent;
            gs.players =
                static_cast<std::uint8_t>(std::min(sim::most_empires(size, gs.options), static_cast<int>(2 + 2 * i)));
            gs.options.fix_neighbour_promise = i % 2 == 1;  // it moves stars, too
            const auto g = sim::generate_galaxy(rules().galaxy, inputs, gs);
            INFO((g ? std::string{} : g.error()));
            REQUIRE(g.has_value());
            const int scale = std::max((g->width * 10 + columns - 1) / columns,
                                       (g->height * 10 + sim::kShapeLines - 1) / sim::kShapeLines);
            const auto [left, right] = std::ranges::minmax(g->stars, {}, &sim::GeneratedStar::x);
            const auto [top, bottom] = std::ranges::minmax(g->stars, {}, &sim::GeneratedStar::y);
            const std::array<double, 4> free{
                ((columns * scale / 10.0 - g->width) / 2 + left.x) * 10 / scale,
                ((columns * scale / 10.0 + g->width) / 2 - right.x) * 10 / scale,
                ((sim::kShapeLines * scale / 10.0 - g->height) / 2 + top.y) * 10 / scale,
                ((sim::kShapeLines * scale / 10.0 + g->height) / 2 - bottom.y) * 10 / scale};
            INFO(sim::shape_name(shape) << ", size " << int{size} << ", stars " << percent << ", seed " << gs.seed
                                        << ": left " << free[0] << ", right " << free[1] << ", top " << free[2]
                                        << ", bottom " << free[3]);
            const auto [least, most] = std::ranges::minmax(free);
            // Equal but for rounding. Of few stars one at the edge moves closer to a home now and then.
            CHECK(most - least < (percent < 100 ? 40.0 : 6.0));
            CHECK(least > 18.0);
            CHECK(most < (percent < 100 ? 70.0 : 42.0));
        }
    }
}

TEST_CASE("wide galaxy: neighbours stand as near as in the original's shape (#1430)", "[galaxy][large][wide]") {
    const auto inputs = synthetic_inputs();
    struct Mean {
        double nearest = 0;  // from a star to the next one
        double around = 0;   // stars within 6 parsecs of a home
        double rival = 0;    // from a home to the next one
        double least = 1;    // the part of the stars next to the home that has the fewest, against an equal share
    };
    const auto measure = [&](std::uint8_t size, sim::GalaxyShape shape) {
        constexpr int kSeeds = 24;
        Mean m;
        for (int i = 0; i < kSeeds; ++i) {
            auto gs = galaxy_settings(size, 8, (static_cast<std::uint32_t>(i) + 1U) * 2654435761U, false);
            gs.options.shape = shape;
            const auto g = sim::generate_galaxy(rules().galaxy, inputs, gs);
            INFO((g ? std::string{} : g.error()));
            REQUIRE(g.has_value());
            const auto way = [&g](std::size_t a, std::size_t b) {
                return std::hypot(g->stars[a].x - g->stars[b].x, g->stars[a].y - g->stars[b].y) / 30.0;
            };
            const std::size_t n = g->stars.size();
            std::vector<std::size_t> homes;
            for (const std::int32_t p : g->home_planets) {
                homes.push_back(g->planets[static_cast<std::size_t>(p)].star);
            }
            std::vector<int> share(homes.size(), 0);
            double sum = 0;
            for (std::size_t a = 0; a < n; ++a) {
                double best = 1e9;
                for (std::size_t b = 0; b < n; ++b) {
                    best = a == b ? best : std::min(best, way(a, b));
                }
                sum += best;
                const auto next = std::ranges::min_element(homes, {}, [&](std::size_t h) { return way(a, h); });
                ++share[static_cast<std::size_t>(next - homes.begin())];
            }
            m.nearest += sum / static_cast<double>(n) / kSeeds;
            for (const std::size_t h : homes) {
                double rival = 1e9;
                for (std::size_t s = 0; s < n; ++s) {
                    m.around += s != h && way(h, s) <= 6.0 ? 1.0 / (8 * kSeeds) : 0.0;
                }
                for (const std::size_t other : homes) {
                    rival = other == h ? rival : std::min(rival, way(h, other));
                }
                m.rival += rival / (8 * kSeeds);
            }
            m.least = std::min(m.least, std::ranges::min(share) * 8.0 / static_cast<double>(n));
        }
        return m;
    };
    for (std::uint8_t size = 0; size < 4; ++size) {
        const Mean before = measure(size, sim::GalaxyShape::original);
        for (const sim::GalaxyShape shape :
             {sim::GalaxyShape::wide_16_9, sim::GalaxyShape::wide_21_9, sim::GalaxyShape::wide_32_9}) {
            const Mean now = measure(size, shape);
            INFO("size " << int{size} << ", " << sim::shape_name(shape) << ": nearest " << now.nearest << " / "
                         << before.nearest << ", around a home " << now.around << " / " << before.around
                         << ", nearest rival " << now.rival << " / " << before.rival << ", least share " << now.least);
            CHECK(std::abs(now.nearest / before.nearest - 1.0) < 0.05);
            CHECK(now.around / before.around > 0.9);
            CHECK(now.around / before.around < 1.3);
            CHECK(now.rival > before.rival);  // the homes use the larger map
            CHECK(now.least > 0.1);           // and none of them is squeezed in
        }
    }
}

namespace {

// What stands in the galaxy, as one number.
std::uint64_t number_of(const sim::GeneratedGalaxy& g) {
    std::uint64_t h = 0xCBF29CE484222325ULL;
    const auto add = [&h](std::int64_t v) { h = (h ^ static_cast<std::uint64_t>(v)) * 0x100000001B3ULL; };
    add(g.width);
    add(g.height);
    for (const sim::GeneratedStar& s : g.stars) {
        for (const int v : {int{s.name_index}, int{s.x}, int{s.y}, int{s.size}, int{s.special}, int{s.wormhole},
                            static_cast<int>(s.spectral)}) {
            add(v);
        }
    }
    for (const sim::GeneratedPlanet& p : g.planets) {
        for (const int v : {int{p.star}, int{p.kind}, int{p.size}, int{p.climate}, int{p.minerals}, int{p.special}}) {
            add(v);
        }
    }
    add(static_cast<std::int64_t>(g.draws));
    return h;
}

}  // namespace

// A campaign names the seed and the options of its maps, and its goals name their stars. The numbers come from the
// program before #1430.
TEST_CASE("wide galaxy: a campaign or a game that names a shape of before gets the map of before (#1430)",
          "[galaxy][large][wide]") {
    const auto inputs = synthetic_inputs();
    const std::vector<std::pair<std::vector<std::string>, std::array<std::uint64_t, 4>>> maps{
        {{"opt.galaxy.wide"},
         {0x75E4FDF2EE33FAE8ULL, 0x8EA43F65A0367B1FULL, 0xA36F188F6678980BULL, 0x7E1E4C2A5B646D38ULL}},
        {{"opt.galaxy.wide_21_9"},
         {0xA106C689AE448564ULL, 0xE8E92624214DF023ULL, 0x55601BD988D0B72BULL, 0x1BBB35C4608BD90BULL}},
        {{"opt.galaxy.wide_32_9"},
         {0x4B44D115BA331105ULL, 0xFD562BF86CA0B6B2ULL, 0x5C26DB665DAFFAD6ULL, 0xE37221D321DC3B35ULL}},
        {{"opt.galaxy.double_stars", "opt.galaxy.wide"},
         {0x0E363FCE8A0247C7ULL, 0x613CED5B5FF6EB55ULL, 0x02E2A84E4DB92CDEULL, 0xDF3390CE495B74A9ULL}},
        {{"fix.galaxy.generator_quirks", "fix.galaxy.nebula_mark", "opt.galaxy.wide_32_9"},
         {0x4B44D115BA331105ULL, 0xFD562BF86CA0B6B2ULL, 0x5C26DB665DAFFAD6ULL, 0x82B2FD63193AE47EULL}},
        {{"opt.galaxy.triple_stars", "opt.galaxy.star_cluster", "opt.galaxy.wide_21_9"},
         {0xC7640AA83DDEDC15ULL, 0xD59392C072F9F102ULL, 0xFE05B1DB9DDEC1D8ULL, 0x9561260D810841A4ULL}},
    };
    for (const auto& [ids, numbers] : maps) {
        for (std::uint8_t size = 0; size < 4; ++size) {
            auto gs = galaxy_settings(size, 5, 1430U + size, false);
            gs.options = sim::galaxy_options_from(ids);
            gs.monsters_as_before = true;  // as a map with a fixed seed asks for it (#1760)
            const auto g = sim::generate_galaxy(rules().galaxy, inputs, gs);
            REQUIRE(g.has_value());
            INFO(ids.back() << ", size " << int{size} << ", " << g->stars.size() << " stars");
            CHECK(number_of(*g) == numbers[size]);
        }
    }
    // The first wide shapes with more stars: as high as the original's map until 2026-12-27 (#1683), and so still the
    // map of a campaign with a fixed seed. The numbers come from the program before.
    const std::vector<std::pair<std::vector<std::string>, std::array<std::uint64_t, 4>>> as_high{
        {{"opt.galaxy.shape_16_9"},
         {0x69237E288D01EC4DULL, 0x166E5EDB0A854D55ULL, 0xD830EDA6501F400CULL, 0x56BDBE94D868FB4EULL}},
        {{"opt.galaxy.shape_21_9"},
         {0x7FDC49C47B9FA6CAULL, 0xFFA4A494081953A3ULL, 0xD882291CD1BD0D46ULL, 0x76BB242C7657837EULL}},
        {{"opt.galaxy.shape_32_9"},
         {0x292171E63EB655B4ULL, 0xC65CB3A9E5AF383FULL, 0xD48B0813CB8BE4EEULL, 0x8780D5C32F7B326DULL}},
        {{"opt.galaxy.triple_stars", "opt.galaxy.shape_32_9"},
         {0xEA1EAF313944C532ULL, 0xB5B13CE4760613C1ULL, 0xF0E75FEF170CB206ULL, 0x895BC255AA7111B1ULL}},
        {{"fix.galaxy.neighbour_promise", "fix.galaxy.nebula_mark", "opt.galaxy.star_cluster", "opt.galaxy.shape_21_9"},
         {0x7FDC49C47B9FA6CAULL, 0xD99AE460C7F7CB0DULL, 0xDC92B06BC9ABE804ULL, 0x53FFF57C0DEF24E7ULL}},
    };
    for (const auto& [ids, numbers] : as_high) {
        for (std::uint8_t size = 0; size < 4; ++size) {
            auto gs = galaxy_settings(size, 5, 1430U + size, false);
            gs.options = sim::galaxy_options_from(ids);
            const auto now = sim::generate_galaxy(rules().galaxy, inputs, gs);
            gs.shape_as_high = true;
            const auto g = sim::generate_galaxy(rules().galaxy, inputs, gs);
            REQUIRE(g.has_value());
            REQUIRE(now.has_value());
            INFO(ids.back() << ", size " << int{size} << ", " << g->stars.size() << " stars");
            CHECK(number_of(*g) == numbers[size]);
            CHECK(number_of(*now) != numbers[size]);
        }
    }
    sim::NewGameSettings campaign;
    CHECK_FALSE(sim::make_galaxy_settings(campaign, {}, 1).shape_as_high);
    campaign.drawn_for = std::uint8_t{1};
    CHECK(sim::make_galaxy_settings(campaign, {}, 1).shape_as_high);
    // A save and a recording keep the name, and what it means with it.
    const auto registry = sim::rule_option_registry();
    CHECK(std::ranges::count(sim::read_saved_options(registry, {"opt.galaxy.wide_32_9"}), "opt.galaxy.wide_32_9") == 1);
}

TEST_CASE("wide galaxy: turns, the Remake save and its shape, no original save", "[galaxy][large][wide][save]") {
    const auto in = make_input(6, 0, 0x13572468, {"opt.galaxy.wide"});
    auto built = save::build_new_game_save(in, "wide");
    REQUIRE(built.has_value());
    CHECK(built->star_count == 20);
    CHECK_FALSE(save::SaveLayout::of(*built).original());
    REQUIRE(save::check_original_layout(*built, "wide").has_value());
    const auto block = save::read_galaxy_block(*built, "wide");
    REQUIRE(block.has_value());
    CHECK(block->galaxy_width == 607);
    CHECK(block->galaxy_height == 333);
    CHECK(block->whole_galaxy_scale == 12);
    CHECK(save::small_map_shift(*block).x == 0);
    CHECK(save::small_map_shift(*block).y == (480 - 333) / 2);
    auto normal = *block;
    normal.galaxy_width = 506;
    normal.galaxy_height = 400;
    CHECK(save::small_map_shift(normal).y == 0);
    auto state = save::to_turn_state(*built, "wide");
    REQUIRE(state.has_value());
    const sim::TurnRules tr = turn_rules();
    for (int turn = 0; turn < 20; ++turn) {
        const sim::TurnReport report = sim::run_turn(*state, tr);
        INFO("turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
    }
    CHECK(state->stars.faults() == 0);
    REQUIRE_FALSE(save::apply_turn_state(*built, *state, "wide").has_value());
    const auto remake = save::from_original_save(*built, std::nullopt, save::kOriginNewGame, "", "wide");
    REQUIRE(remake.has_value());
    const auto bytes = save::serialize_remake_save(*remake, "wide");
    REQUIRE(bytes.has_value());
    const auto parsed = save::parse_remake_save(*bytes, "wide");
    REQUIRE(parsed.has_value());
    const auto game = save::to_game_save(*parsed, "wide");
    REQUIRE(game.has_value());
    CHECK(*save::serialize_save(*game, "again") == *save::serialize_save(*built, "wide"));
    const auto view = save::to_game_state(*game, "wide");
    REQUIRE(view.has_value());
    CHECK(view->galaxy.width == 607);
    CHECK(view->galaxy.height == 333);
    CHECK_FALSE(save::to_original_save(*parsed, "wide").has_value());
}

TEST_CASE("fewer stars: a size with one star, as a mod may have it, keeps its star (#1693)", "[galaxy][large][mods]") {
    sim::GalaxyRules own = rules().galaxy;
    own.size[0][0] = own.size[0][1] = own.size[0][2] = 1;
    for (const int percent : sim::kStarPercents) {
        for (const auto shape :
             {sim::GalaxyShape::original, sim::GalaxyShape::wide_16_9, sim::GalaxyShape::wide_32_9}) {
            sim::GalaxyOptions on;
            on.stars_percent = percent;
            on.shape = shape;
            const auto d = sim::galaxy_dimensions(own, 0, on);
            CHECK(d.stars >= 1);
            CHECK(d.cols >= 1);
            CHECK(d.rows >= 1);
        }
    }
}

TEST_CASE("more stars: every step of every size fits, keeps the distances and has homes for all (#435)",
          "[galaxy][large]") {
    const auto inputs = synthetic_inputs();
    constexpr std::array<std::array<int, 4>, sim::kStarPercents.size()> kStars{{{10, 18, 27, 35},
                                                                                {15, 27, 40, 53},
                                                                                {20, 36, 54, 71},
                                                                                {25, 45, 67, 88},
                                                                                {30, 54, 81, 106},
                                                                                {35, 63, 94, 124},
                                                                                {40, 72, 108, 142},
                                                                                {60, 108, 162, 213}}};
    constexpr std::array<int, sim::kStarPercents.size()> kSides{10, 10, 10, 11, 12, 13, 14, 18};
    for (std::size_t step = 0; step < sim::kStarPercents.size(); ++step) {
        const int percent = sim::kStarPercents.at(step);
        for (std::uint8_t size = 0; size < 4; ++size) {
            INFO("size " << int{size} << " stars " << percent);
            const auto& row = rules().galaxy.size[size];
            sim::GalaxyOptions on;
            on.stars_percent = percent;
            const auto d = sim::galaxy_dimensions(rules().galaxy, size, on);
            CHECK(d.stars == kStars[step][size]);
            CHECK(d.stars <= sim::kMostStars);
            CHECK(d.extent_x == row[3] * kSides[step] / 10);
            CHECK(d.extent_y == row[4] * kSides[step] / 10);
            CHECK(d.whole_scale == (row[5] * kSides[step] + 9) / 10);
            CHECK(d.planet_limit == rules().galaxy.planet_limit * std::max(percent, 100) / 100);
            CHECK(d.extent_x * 10 / d.whole_scale <= 506);
            CHECK(d.cols * d.rows >= d.stars);
            const double room = static_cast<double>(d.extent_x) * d.extent_y / d.stars;
            const double before = static_cast<double>(row[3]) * row[4] / row[0];
            if (percent >= 100) {
                CHECK(room / before > 0.95);
                CHECK(room / before < 1.09);
            } else {  // fewer stars stand on the map of the original (#1693)
                CHECK(std::pair{d.extent_x, d.extent_y} == std::pair{int{row[3]}, int{row[4]}});
                CHECK(std::pair{d.map_width, d.map_height} == std::pair{506, 400});
                CHECK(d.star_slots == 72);  // a save of the original can hold it
            }
            auto gs = galaxy_settings(size, static_cast<std::uint8_t>(std::min(sim::most_empires(size, on), 8)),
                                      0x51F15EU + size, false);
            gs.options = on;
            const auto g = sim::generate_galaxy(rules().galaxy, inputs, gs);
            if (!g) {
                FAIL(g.error());
            }
            CHECK(g->stars.size() == static_cast<std::size_t>(d.stars));
            CHECK(std::ranges::count(g->home_planets, -1) == 0);
        }
    }
}

TEST_CASE("more stars: the largest wide galaxy runs 20 turns and survives the save round trip (#435)",
          "[galaxy][large][save]") {
    const auto in = make_input(8, 3, 0x2468ACE0, {"opt.galaxy.triple_stars", "opt.galaxy.wide"});
    auto built = save::build_new_game_save(in, "largest");
    REQUIRE(built.has_value());
    CHECK(built->star_count == 213);
    const save::SaveLayout layout = save::SaveLayout::of(*built);
    CHECK(layout.star_slots == 214);
    CHECK(layout.planet_slots == 1070);
    const auto block = save::read_galaxy_block(*built, "largest");
    REQUIRE(block.has_value());
    CHECK(block->galaxy_width == 3278);
    CHECK(block->galaxy_height == 1800);
    CHECK(block->whole_galaxy_scale == 65);
    auto state = save::to_turn_state(*built, "largest");
    REQUIRE(state.has_value());
    const sim::TurnRules tr = turn_rules();
    for (int turn = 0; turn < 20; ++turn) {
        const sim::TurnReport report = sim::run_turn(*state, tr);
        INFO("turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
    }
    CHECK(state->stars.faults() == 0);
    CHECK(state->planets.faults() == 0);
    REQUIRE_FALSE(save::apply_turn_state(*built, *state, "largest").has_value());
    const auto remake = save::from_original_save(*built, std::nullopt, save::kOriginNewGame, "", "largest");
    REQUIRE(remake.has_value());
    const auto bytes = save::serialize_remake_save(*remake, "largest");
    REQUIRE(bytes.has_value());
    const auto parsed = save::parse_remake_save(*bytes, "largest");
    REQUIRE(parsed.has_value());
    const auto game = save::to_game_save(*parsed, "largest");
    REQUIRE(game.has_value());
    CHECK(*save::serialize_save(*game, "again") == *save::serialize_save(*built, "largest"));
    auto again = save::to_turn_state(*game, "again");
    REQUIRE(again.has_value());
    CHECK(sim::run_turn(*again, tr).ok);
}

// Computer empires at war with each other for 100 turns: the battles and blockades of the turn reach the stars above
// the original's 72 (#475, #476). How many battles a game has by itself is chance (1 to 27 over 24 seeds), so every
// tenth turn each empire meets an enemy at such a star: these battles have to come.
TEST_CASE("more stars: 100 turns of war in the largest wide galaxy fight at the high stars too (#475)",
          "[galaxy][large][save]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto all_rules = sim::TurnRules::from_rule_file(*file);  // the fights need the design and combat rules too
    REQUIRE(all_rules.has_value());
    const sim::TurnRules& tr = *all_rules;
    constexpr int kControl = 0x28, kBlocked = 0x2A, kOriginalStars = 72;
    // Every tenth turn the raiders appear before the computer players look at the map, and no fleet gets orders.
    std::vector<Meeting> meetings;
    sim::TurnHooks raids;
    raids.replace[sim::kStepTurnProgressSlices] = [&meetings](sim::TurnState& s) {
        meetings = meet(s, 3, kOriginalStars);
        for (int p = 0; p < 8; ++p) {
            raid(s, p, (p + 1) % 8);
        }
    };
    raids.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};
    raids.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};  // they are far from home
    raids.replace[sim::kStepFrameStackPop] = all_at_war;                 // right before the battles
    const sim::TurnHooks none;
    int high_battles = 0, high_blockades = 0;
    auto in = make_input(8, 3, 0x2468ACE0U, {"opt.galaxy.triple_stars", "opt.galaxy.wide"});
    no_surprises(in);
    auto built = save::build_new_game_save(in, "war");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "war");
    REQUIRE(state.has_value());
    state->players.w8(0, kControl, 0);  // no human
    for (int turn = 0; turn < 100; ++turn) {
        all_at_war(*state);
        meetings.clear();
        const sim::TurnReport report = sim::run_turn(*state, tr, turn % 10 == 5 ? raids : none);
        INFO("turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
        for (const Meeting& m : meetings) {
            INFO("empires " << m.strong << " and " << m.weak << " at star " << m.star);
            CHECK(fought(*state, m));
            ++high_battles;
        }
        state->effects.clear();
        for (int star = kOriginalStars; star < state->num_stars; ++star) {
            high_blockades += state->stars.u8(star, kBlocked) != 0 ? 1 : 0;
        }
    }
    CHECK(state->stars.faults() == 0);
    CHECK(state->planets.faults() == 0);
    CAPTURE(high_blockades);
    CHECK(high_battles == 80);  // ten times eight, each of them checked
    CHECK(high_blockades > 10);
}

TEST_CASE("wide game: 13 empires at war, straight through and with saving and loading in between (#573)",
          "[galaxy][save][wide]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto tr = sim::TurnRules::from_rule_file(*file);
    REQUIRE(tr.has_value());
    constexpr int kControl = 0x28, kEmpires = 13;  // not an empire's
    auto in = make_input(8, 3, 0x2468ACE0U, {"opt.galaxy.triple_stars", "opt.galaxy.wide"});
    no_surprises(in);
    auto built = save::build_new_game_save(in, "wide");
    REQUIRE(built.has_value());
    save::SaveFile game = test::many_empires(*built);
    REQUIRE(game.player_count == kEmpires);
    for (std::size_t e = 0; e < kEmpires; ++e) {  // the added empires, too: their capital is a colony of their own
        INFO("empire " << e);
        constexpr std::size_t kCapital = 0x29;
        const auto& raw = game.players[e].raw;
        const auto planet =
            static_cast<std::size_t>(raw[kCapital]) + 256U * static_cast<std::size_t>(raw[kCapital + 1]);
        REQUIRE(planet < game.planets.size());
        REQUIRE(game.planets[planet].colony < game.colonies.size());
        CHECK(game.colonies[game.planets[planet].colony].owner == e);
    }
    game.players[0].raw[kControl] = 0;  // no human
    auto through = save::to_turn_state(game, "through");
    auto left = save::to_turn_state(game, "left");
    REQUIRE(through.has_value());
    REQUIRE(left.has_value());
    // Every tenth turn raiders appear at colonies, and every empire meets an enemy: with 13 empires and a step of 5
    // each of the empires 8 to 12 is once the stronger and once the weaker side.
    std::vector<Meeting> meetings;
    sim::TurnHooks raids;
    raids.replace[sim::kStepTurnProgressSlices] = [&meetings](sim::TurnState& s) {
        meetings = meet(s, 5, 0);
        for (int p = 0; p < s.num_players; ++p) {
            raid(s, p, (p + 5) % s.num_players, 0);
        }
    };
    raids.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};
    raids.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};
    raids.replace[sim::kStepFrameStackPop] = all_at_war;  // right before the battles
    const sim::TurnHooks none;
    int high_battles = 0;  // with one of the empires 8 to 12
    for (int turn = 0; turn < 60; ++turn) {
        INFO("turn " << turn);
        for (sim::TurnState* s : {&*through, &*left}) {
            all_at_war(*s);
            meetings.clear();
            const sim::TurnReport report = sim::run_turn(*s, *tr, turn % 10 == 5 ? raids : none);
            INFO(report.error);
            REQUIRE(report.ok);
            for (const Meeting& m : meetings) {
                INFO("empires " << m.strong << " and " << m.weak << " at star " << m.star);
                CHECK(fought(*s, m));
                high_battles += s == &*through && (m.strong > 7 || m.weak > 7) ? 1 : 0;
            }
        }
        through->effects.clear();
        left->effects.clear();
        if (turn % 7 == 6) {  // into the file and back
            const auto error = save::apply_turn_state(game, *left, "left");
            INFO((error ? error->message : std::string{}));
            REQUIRE_FALSE(error);
            const auto remake = save::from_original_save(game, std::nullopt, save::kOriginNewGame, "", "left");
            REQUIRE(remake.has_value());
            const auto bytes = save::serialize_remake_save(*remake, "left");
            REQUIRE(bytes.has_value());
            const auto read = save::parse_remake_save(*bytes, "left");
            REQUIRE(read.has_value());
            auto back = save::to_game_save(*read, "left");
            REQUIRE(back.has_value());
            game = std::move(*back);
            const auto prices = left->invaders.prices;  // stay in the program's memory
            left = save::to_turn_state(game, "left");
            REQUIRE(left.has_value());
            left->invaders.prices = prices;
        }
        REQUIRE((left->players.bytes() == through->players.bytes()));
        REQUIRE((left->colonies.bytes() == through->colonies.bytes()));
        REQUIRE((left->stars.bytes() == through->stars.bytes()));
        REQUIRE((left->ships.bytes() == through->ships.bytes()));
        REQUIRE((left->leaders.bytes() == through->leaders.bytes()));
        REQUIRE(left->rng.seed() == through->rng.seed());
    }
    // No access outside these tables. (The player table counts reads of "nobody", as in a game with 8 empires.)
    CHECK(through->stars.faults() == 0);
    CHECK(through->colonies.faults() == 0);
    CHECK(high_battles == 60);  // six times the ten pairs with such an empire, each of them checked
}

TEST_CASE("wide game: the same game in the original's records and in those for 13 empires (#573)",
          "[galaxy][save][wide]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto tr = sim::TurnRules::from_rule_file(*file);
    REQUIRE(tr.has_value());
    const auto in = make_input(8, 3, 0x01234567U, {"opt.galaxy.triple_stars", "opt.galaxy.wide"});
    auto built = save::build_new_game_save(in, "both");
    REQUIRE(built.has_value());
    built->players[0].raw[0x28] = 0;  // no human
    auto widened = save::widen_save(*built, "both");
    REQUIRE(widened.has_value());
    auto narrow = save::to_turn_state(*built, "narrow");
    auto wide = save::to_turn_state(*widened, "wide");
    REQUIRE(narrow.has_value());
    REQUIRE(wide.has_value());
    sim::TurnHooks raids;
    raids.replace[sim::kStepTurnProgressSlices] = [](sim::TurnState& s) {
        for (int p = 0; p < s.num_players; ++p) {
            raid(s, p, (p + 1) % s.num_players, 0);
        }
    };
    const sim::TurnHooks none;
    for (int turn = 0; turn < 40; ++turn) {
        INFO("turn " << turn);
        REQUIRE(sim::run_turn(*narrow, *tr, turn % 10 == 5 ? raids : none).ok);
        REQUIRE(sim::run_turn(*wide, *tr, turn % 10 == 5 ? raids : none).ok);
        // Back in the original's records it is the same game, byte for byte.
        REQUIRE_FALSE(save::apply_turn_state(*widened, *wide, "wide"));
        const auto back = save::narrow_save(*widened, "back");
        REQUIRE(back.has_value());
        const auto got = save::to_turn_state(*back, "back");
        REQUIRE(got.has_value());
        REQUIRE((got->players.bytes() == narrow->players.bytes()));
        REQUIRE((got->colonies.bytes() == narrow->colonies.bytes()));
        REQUIRE((got->stars.bytes() == narrow->stars.bytes()));
        REQUIRE((got->planets.bytes() == narrow->planets.bytes()));
        REQUIRE((got->ships.bytes() == narrow->ships.bytes()));
        REQUIRE((got->leaders.bytes() == narrow->leaders.bytes()));
        REQUIRE((got->events.bytes() == narrow->events.bytes()));
        REQUIRE(got->rng.seed() == narrow->rng.seed());
        CHECK(wide->players.faults() == narrow->players.faults());
        CHECK(wide->stars.faults() == narrow->stars.faults());
        CHECK(wide->colonies.faults() == narrow->colonies.faults());
    }
}

TEST_CASE("more stars: every size, step and shape can be opened, played and loaded again (#496)",
          "[galaxy][large][wide][save]") {
    const sim::TurnRules tr = turn_rules();
    const std::vector<std::string> steps{"",
                                         "opt.galaxy.half_stars",
                                         "opt.galaxy.three_quarter_stars",
                                         "opt.galaxy.quarter_more_stars",
                                         "opt.galaxy.half_more_stars",
                                         "opt.galaxy.three_quarters_more_stars",
                                         "opt.galaxy.double_stars",
                                         "opt.galaxy.triple_stars"};
    for (std::uint8_t size = 0; size < 4; ++size) {
        for (const std::string& step : steps) {
            for (const char* shape :
                 {"", "opt.galaxy.wide", "opt.galaxy.shape_16_9", "opt.galaxy.shape_21_9", "opt.galaxy.shape_32_9"}) {
                std::vector<std::string> options;
                if (!step.empty()) {
                    options.push_back(step);
                }
                if (*shape != '\0') {
                    options.emplace_back(shape);
                }
                INFO("size " << int{size} << ", step '" << step << "', shape '" << shape << "'");
                auto built = save::build_new_game_save(make_input(3, size, 1150, options), "size");
                REQUIRE(built.has_value());
                REQUIRE(save::read_galaxy_block(*built, "size").has_value());
                auto state = save::to_turn_state(*built, "size");
                REQUIRE(state.has_value());
                CHECK(sim::run_turn(*state, tr).ok);
                REQUIRE_FALSE(save::apply_turn_state(*built, *state, "size").has_value());
                const auto remake = save::from_original_save(*built, std::nullopt, save::kOriginNewGame, "", "size");
                REQUIRE(remake.has_value());
                const auto bytes = save::serialize_remake_save(*remake, "size");
                REQUIRE(bytes.has_value());
                const auto parsed = save::parse_remake_save(*bytes, "size");
                REQUIRE(parsed.has_value());
                const auto game = save::to_game_save(*parsed, "size");
                REQUIRE(game.has_value());
                CHECK(save::read_galaxy_block(*game, "size").has_value());
            }
        }
    }
}

// Not part of a normal run (hidden tag): time of a turn late in the largest galaxy with eight computer empires.
// OPENMOO2_TURN_PERF_SAVE names the file of the game; when it is missing 80 turns are played and written there, so that
// builds before and after a change measure the same turn.
TEST_CASE("more stars: time of a turn in the largest galaxy", "[.turn-perf]") {
    using Clock = std::chrono::steady_clock;
    constexpr int kControl = 0x28, kRange = 0x324, kFarRange = 100, kTurns = 80, kRepeats = 40;
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto loaded = sim::TurnRules::from_rule_file(*file);
    REQUIRE(loaded.has_value());
    const sim::TurnRules& tr = *loaded;
    const std::filesystem::path path = content::environment_variable("OPENMOO2_TURN_PERF_SAVE");
    if (path.empty()) {
        SKIP("OPENMOO2_TURN_PERF_SAVE is not set");
    }
    if (!std::filesystem::exists(path)) {
        auto built = save::build_new_game_save(
            make_input(8, 3, 0x2468ACE0, {"opt.galaxy.triple_stars", "opt.galaxy.wide"}), "perf");
        REQUIRE(built.has_value());
        auto state = save::to_turn_state(*built, "perf");
        REQUIRE(state.has_value());
        state->players.w8(0, kControl, 0);  // no human
        for (int turn = 0; turn < kTurns; ++turn) {
            REQUIRE(sim::run_turn(*state, tr).ok);
        }
        REQUIRE_FALSE(save::apply_turn_state(*built, *state, "perf").has_value());
        const auto remake = save::from_original_save(*built, std::nullopt, save::kOriginNewGame, "", "perf");
        REQUIRE(remake.has_value());
        const auto bytes = save::serialize_remake_save(*remake, "perf");
        REQUIRE(bytes.has_value());
        std::ofstream(path, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    }
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<std::uint8_t> bytes(raw.size());
    std::ranges::transform(raw, bytes.begin(), [](char c) { return static_cast<std::uint8_t>(c); });
    const auto parsed = save::parse_remake_save(bytes, "perf");
    REQUIRE(parsed.has_value());
    const auto game = save::to_game_save(*parsed, "perf");
    REQUIRE(game.has_value());
    auto start = save::to_turn_state(*game, "perf");
    REQUIRE(start.has_value());
    const auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    // the state as played, then with ranges over the whole map (every pair of stars gets its travel time)
    for (const bool far : {false, true}) {
        for (int p = 0; far && p < start->num_players; ++p) {
            start->players.w16(p, kRange, kFarRange);
        }
        std::vector<double> turns, passes;
        for (int k = 0; k < kRepeats; ++k) {
            auto state = *start;
            Clock::time_point pass_begin{}, pass_end{};
            sim::TurnHooks hooks;
            hooks.before_step = [&](sim::TurnState&, int step) {
                if (step == sim::kStepAiComputeData) {
                    pass_begin = Clock::now();
                } else if (pass_begin != Clock::time_point{} && pass_end == Clock::time_point{}) {
                    pass_end = Clock::now();
                }
            };
            const auto begin = Clock::now();
            REQUIRE(sim::run_turn(state, tr, hooks).ok);
            turns.push_back(ms(Clock::now() - begin));
            passes.push_back(ms(pass_end - pass_begin));
        }
        const auto report = [&](const char* what, std::vector<double>& v) {
            std::ranges::sort(v);
            const auto at = [&v](std::size_t percent) { return v[(v.size() - 1) * percent / 100]; };
            std::cout << (far ? "far ranges" : "as played ") << ' ' << what << " ms: least " << at(0) << ", quarter "
                      << at(25) << ", median " << at(50) << ", three quarters " << at(75) << ", most " << at(100)
                      << "\n";
        };
        report("turn     ", turns);
        report("data pass", passes);
    }
}

// The widest map there is, and with the most stars: every table and limit has to take it (#1083, #1430).
TEST_CASE("galaxy shapes: the widest galaxy, 32:9 with three times the stars, is played, saved and loaded",
          "[galaxy][large][wide][save]") {
    // As made now, and as made until 2026-12-27, wider still (#1683): such a game goes on.
    const bool as_high = GENERATE(false, true);
    INFO("as high as the original's: " << as_high);
    const auto in = make_input(8, 3, 0x13572468, {"opt.galaxy.triple_stars", "opt.galaxy.shape_32_9"}, as_high);
    auto built = save::build_new_game_save(in, "widest");
    REQUIRE(built.has_value());
    const auto block = save::read_galaxy_block(*built, "widest");
    INFO((block ? std::string{} : block.error().message));
    REQUIRE(block.has_value());
    CHECK(built->star_count == sim::kMostStars);
    CHECK(built->star_count == 254);
    CHECK(block->galaxy_width == (as_high ? 5220 : 4584));
    CHECK(block->galaxy_height == (as_high ? 1347 : 1600));
    CHECK(block->whole_galaxy_scale == (as_high ? 104 : 91));
    auto state = save::to_turn_state(*built, "widest");
    REQUIRE(state.has_value());
    const sim::TurnRules tr = turn_rules();
    for (int turn = 0; turn < 20; ++turn) {
        const sim::TurnReport report = sim::run_turn(*state, tr);
        INFO("turn " << turn << ": " << report.error);
        REQUIRE(report.ok);
    }
    CHECK(state->stars.faults() == 0);
    REQUIRE_FALSE(save::apply_turn_state(*built, *state, "widest").has_value());
    const auto remake = save::from_original_save(*built, std::nullopt, save::kOriginNewGame, "", "widest");
    REQUIRE(remake.has_value());
    const auto bytes = save::serialize_remake_save(*remake, "widest");
    REQUIRE(bytes.has_value());
    const auto parsed = save::parse_remake_save(*bytes, "widest");
    REQUIRE(parsed.has_value());
    const auto again = save::to_game_save(*parsed, "widest");
    REQUIRE(again.has_value());
    CHECK(save::read_galaxy_block(*again, "widest").has_value());
}

// Not part of a normal run (hidden tag): 100 turns of computer empires in the huge galaxy of every shape (#1430).
TEST_CASE("wide galaxy: time of 100 turns in every shape", "[.wide-turns]") {
    using Clock = std::chrono::steady_clock;
    constexpr int kControl = 0x28, kTurns = 100;
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto tr = sim::TurnRules::from_rule_file(*file);
    REQUIRE(tr.has_value());
    std::cout << "| Empires | Shape | Stars | 100 turns, s | Turns 1 to 20, ms | Turns 81 to 100, ms | Longest, ms | "
                 "Colonies | Ships |\n";
    for (const std::uint8_t empires : {std::uint8_t{5}, std::uint8_t{8}}) {
        for (const std::vector<std::string>& ids : {std::vector<std::string>{},
                                                    {"opt.galaxy.shape_16_9"},
                                                    {"opt.galaxy.shape_21_9"},
                                                    {"opt.galaxy.shape_32_9"},
                                                    {"opt.galaxy.triple_stars"}}) {
            auto built = save::build_new_game_save(make_input(empires, 3, 0x2468ACE0, ids), "time");
            REQUIRE(built.has_value());
            auto state = save::to_turn_state(*built, "time");
            REQUIRE(state.has_value());
            state->players.w8(0, kControl, 0);  // no human
            std::vector<double> ms;
            for (int turn = 0; turn < kTurns; ++turn) {
                const auto begin = Clock::now();
                REQUIRE(sim::run_turn(*state, *tr).ok);
                ms.push_back(std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
                state->effects.clear();
            }
            CHECK(state->stars.faults() == 0);
            CHECK(state->planets.faults() == 0);
            const auto mean = [&ms](int from, int to) {
                double sum = 0;
                for (int k = from; k < to; ++k) {
                    sum += ms[static_cast<std::size_t>(k)];
                }
                return sum / (to - from);
            };
            int colonies = 0, ships = 0;
            for (int c = 0; c < state->num_colonies; ++c) {
                colonies += state->colonies.i8(c, 0) >= 0 ? 1 : 0;
            }
            for (int s = 0; s < state->num_ships; ++s) {
                ships += state->ships.u8(s, 0x64) < 5 ? 1 : 0;  // not a free record
            }
            std::cout << "| " << int{empires} << " | " << (ids.empty() ? "original" : ids.front()) << " | "
                      << state->num_stars << " | " << mean(0, kTurns) * kTurns / 1000 << " | " << mean(0, 20) << " | "
                      << mean(80, 100) << " | " << std::ranges::max(ms) << " | " << colonies << " | " << ships
                      << " |\n";
        }
    }
}

namespace {

// The table with free records at its end, as the turn leaves free ones: `none` lists the bytes that say so.
sim::RecordTable longer(const sim::RecordTable& from, int count, const std::vector<std::pair<int, int>>& none) {
    sim::RecordTable out(from.record_size(), count);
    std::ranges::copy(from.bytes(), out.bytes().begin());
    for (int i = from.count(); i < count; ++i) {
        for (const auto& [offset, value] : none) {
            out.w8(i, offset, value);
        }
    }
    return out;
}

// Whether the first records of two tables are the same.
bool same_start(const sim::RecordTable& shorter, const sim::RecordTable& longer) {
    return std::equal(shorter.bytes().begin(), shorter.bytes().end(), longer.bytes().begin());
}

}  // namespace

// Step 1 of the larger limits (#1382, docs/design/large-galaxies.md): the simulation asks the tables for their size.
// The free ship records are handed out in the original's order here; the order of a longer table is tested in
// turn_small_test.cpp.
TEST_CASE("larger limits: a game plays the same with longer tables of colonies and ships (#1382)",
          "[galaxy][large][limits]") {
    constexpr int kColonies = 600, kShips = 1200, kTurns = 60;
    constexpr int kColonyOwner = 0, kColonyReserve = 1, kColonyPlanet = 2, kShipOwner = 0x63, kShipMode = 0x64;
    const std::vector<std::pair<int, int>> no_colony{
        {kColonyOwner, 0xFF}, {kColonyReserve, 0xFF}, {kColonyPlanet, 0xFF}, {kColonyPlanet + 1, 0xFF}};
    const std::vector<std::pair<int, int>> no_ship{{kShipOwner, 0xFF}, {kShipMode, 5}};
    const sim::TurnRules tr = turn_rules();
    for (const std::uint8_t empires : {std::uint8_t{8}, std::uint8_t{13}}) {
        INFO("empires " << int{empires});
        auto built = save::build_new_game_save(make_input(empires, 3, 0x2468ACE0, {"opt.galaxy.triple_stars"}), "more");
        REQUIRE(built.has_value());
        auto plain = save::to_turn_state(*built, "more");
        REQUIRE(plain.has_value());
        plain->players.w8(0, 0x28, 0);  // no human
        sim::TurnState more = *plain;
        more.colonies = longer(plain->colonies, kColonies, no_colony);
        more.ships = longer(plain->ships, kShips, no_ship);
        sim::TurnHooks old_order;
        old_order.replace[sim::kStepShipSlotsReserve] = [&tr](sim::TurnState& ts) {
            sim::hand_out_ship_slots(ts, tr.small, ts.current_player, false);
        };
        for (int turn = 0; turn < kTurns; ++turn) {
            INFO("turn " << turn);
            REQUIRE(sim::run_turn(*plain, tr).ok);
            REQUIRE(sim::run_turn(more, tr, old_order).ok);
            REQUIRE(more.colonies.count() == kColonies);
            REQUIRE(more.ships.count() == kShips);
            REQUIRE(same_start(plain->colonies, more.colonies));
            REQUIRE(same_start(plain->ships, more.ships));
            REQUIRE((plain->players.bytes() == more.players.bytes()));
            REQUIRE((plain->planets.bytes() == more.planets.bytes()));
            REQUIRE((plain->stars.bytes() == more.stars.bytes()));
            REQUIRE(plain->rng.seed() == more.rng.seed());
        }
        CHECK(more.ships.faults() == 0);
        CHECK(more.colonies.faults() == 0);
        // Every free record is somebody's to use, also those behind the original's end.
        const sim::EmpireLayout& lay = sim::layout_of(more.players);
        int shared = 0;
        for (int i = plain->ships.count(); i < kShips; ++i) {
            shared += lay.empire(more.ships.i8(i, kShipOwner)) ? 1 : 0;
        }
        CHECK(shared == kShips - plain->ships.count());
        // The ships move behind the original's 500 records: the turn finds them there.
        const int count = more.num_ships;
        for (int i = 0; i < count; ++i) {
            for (int k = 0; k < more.ships.record_size(); ++k) {
                more.ships.w8(plain->ships.count() + i, k, more.ships.u8(i, k));
            }
            more.ships.w8(i, kShipMode, 5);
        }
        more.num_ships = plain->ships.count() + count;
        // Officers know their ship by its number.
        for (int l = 0; l < more.leaders.count(); ++l) {
            if (more.leaders.u8(l, 0x23) == 0 && more.leaders.i16(l, 0x35) >= 0) {
                more.leaders.w16(l, 0x35, more.leaders.i16(l, 0x35) + plain->ships.count());
            }
        }
        const auto flying = [&](int from) {
            int n = 0;
            for (int i = from; i < more.num_ships; ++i) {
                n += lay.empire(more.ships.i8(i, kShipOwner)) && more.ships.u8(i, kShipMode) < 3 ? 1 : 0;
            }
            return n;
        };
        const int before = flying(plain->ships.count());
        REQUIRE(before > 0);
        for (int turn = 0; turn < 10; ++turn) {
            INFO("turn " << turn << " with the ships behind record 500");
            REQUIRE(sim::run_turn(more, tr).ok);
        }
        CHECK(flying(plain->ships.count()) > 0);
        CHECK(more.ships.faults() == 0);
    }
}
