// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Raids and closed roads of a campaign in whole games (#2928): invaders and monsters that the story sends come, fight
// and leave as it says, and the game's own invaders, monsters and events do not notice them. The roads stay closed for
// exactly so many turns. Made-up names, no player data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using Order = sim::CampaignOrderKind;
using sim::CampaignOrder;

namespace {

constexpr int kEliminated = 0x24, kTreasury = 0x32;
constexpr int kOwner = 0x63, kMode = 0x64, kStar = 0x65, kHull = 0x10;
constexpr int kInvaderOwner = 8, kFirstMonster = 10, kFluxSlot = 9;
constexpr int kInvaders = 0, kMonsters = 5, kBattleship = 10, kSettler = 11;  // the designs of map_with_raids()

// All rule tables, those of the battles too.
const sim::TurnRules& all_rules() {
    static const sim::TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto rules = sim::TurnRules::from_rule_file(*file);
        REQUIRE(rules.has_value());
        return *rules;
    }();
    return r;
}

save::SaveFile new_save(std::uint32_t seed, std::uint8_t players, std::uint8_t difficulty, bool tactical) {
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = 0;
    s.tech_level = 1;
    s.difficulty = difficulty;
    s.tactical_combat = tactical;
    auto built = save::build_new_game_save(test::make_input(s, seed, test::plain_picks()), "raids");
    REQUIRE(built.has_value());
    return std::move(*built);
}
std::unique_ptr<sim::TurnState> state_of(const save::SaveFile& game) {
    auto state = save::to_turn_state(game, "raids");
    REQUIRE(state.has_value());
    return std::make_unique<sim::TurnState>(std::move(*state));
}
std::unique_ptr<sim::TurnState> new_game(std::uint32_t seed, std::uint8_t players = 3, std::uint8_t difficulty = 1,
                                         bool tactical = false) {
    return state_of(new_save(seed, players, difficulty, tactical));
}

int home_star(const sim::TurnState& s, int empire) {
    for (int c = 0; c < s.num_colonies; ++c) {
        if (s.colonies.i8(c, 0) == empire) {
            return s.planets.u8(s.colonies.i16(c, 2), 2);
        }
    }
    FAIL("empire " << empire << " has no colony");
}
// The first star without colonies and ships.
int empty_star(const sim::TurnState& s) {
    for (int k = 0; k < s.num_stars; ++k) {
        bool empty = s.stars.mask(k, 0x38) == 0;
        for (int i = 0; i < s.num_ships; ++i) {
            empty = empty && !(s.ships.u8(i, kMode) == 0 && s.ships.i16(i, kStar) == k);
        }
        if (empty) {
            return k;
        }
    }
    FAIL("no star is empty");
}

// Designs 0 to 4 the invaders' sizes, 5 to 9 the monsters, 10 a warship nothing beats soon, 11 an outpost ship. Two
// groups.
sim::Mission map_with_raids() {
    sim::Mission m;
    m.groups = 2;
    m.designs.resize(12);
    m.designs[kSettler].kind = sim::CampaignDesign::Kind::outpost_ship;
    for (int k = 0; k < 5; ++k) {
        m.designs[static_cast<std::size_t>(kInvaders + k)] = {.kind = sim::CampaignDesign::Kind::invader, .hull = k};
        m.designs[static_cast<std::size_t>(kMonsters + k)] = {.kind = sim::CampaignDesign::Kind::beast, .monster = k};
    }
    sim::CampaignDesign& strong = m.designs[kBattleship];
    strong.hull = 5;
    strong.drive = 6;
    strong.armour = 6;
    strong.shield = 5;
    strong.computer = 5;
    strong.weapons[0] = {.weapon = 11, .count = 90, .arc = 16};
    return m;
}

CampaignOrder raid(int star, int design, int group, bool hold, int count = 1) {
    return {.kind = Order::create_ships, .star = star, .index = group, .number = design, .amount = count, .hold = hold};
}
CampaignOrder closed(int turns) {
    return {.kind = Order::close_roads, .amount = turns};
}

std::vector<int> raiders(const sim::TurnState& s) {
    std::vector<int> out;
    for (int i = 0; i < s.num_ships; ++i) {
        if (sim::ship_raids(s.ships, i)) {
            out.push_back(i);
        }
    }
    return out;
}

void must(const std::string& refusal) {
    INFO(refusal);
    REQUIRE(refusal.empty());
}

// A game with the map of the raids.
struct Played {
    sim::Mission m = map_with_raids();
    std::unique_ptr<sim::TurnState> game;
    sim::MissionState state = sim::start_mission(m, {});
    sim::TurnHooks hooks{};
    int battles_by_raid = 0;  // in which the invaders or a monster attacked

    explicit Played(std::unique_ptr<sim::TurnState> g) : game(std::move(g)) {}
    sim::TurnState& s() { return *game; }
    std::string order(const CampaignOrder& o) {
        return sim::apply_campaign_order(*game, m, state, o, nullptr, &all_rules());
    }
    void turn() {
        const sim::TurnReport report = sim::run_turn(*game, all_rules(), hooks);
        INFO(report.error);
        REQUIRE(report.ok);
        for (const sim::TurnEffect& e : game->effects) {
            battles_by_raid += e.source == "battles" && e.v.at(0) == 1 && e.v.at(1) >= kInvaderOwner ? 1 : 0;
        }
        game->effects.clear();
        game->notes.clear();
    }
    bool group_lost(int group) {
        sim::MissionCondition gone;
        gone.kind = sim::ConditionKind::group_lost;
        gone.index = group;
        return sim::holds(*game, m, state, gone);
    }
};

// What the game notes about its own invaders and monsters: the counters, and the events of the monsters.
std::vector<int> own_notes(const sim::TurnState& s) {
    std::vector<int> out;
    for (std::size_t k = 0; k < s.invaders.built.size(); ++k) {
        out.push_back(s.invaders.built[k]);
        out.push_back(s.invaders.deployed[k]);
        out.push_back(s.invaders.defense[k]);
    }
    for (int k = 19; k <= 23; ++k) {
        for (int b = 0; b < 9; ++b) {
            out.push_back(s.events.u8(k, b));
        }
    }
    return out;
}
// The game's own sends nobody while the test looks: no waves, no random event.
void quiet(sim::TurnState& s) {
    s.options.invader_attacks = 0;
    s.invaders.built = {3, 3, 3, 3, 3};
    s.invaders.deployed = {2, 2, 2, 2, 2};
}

}  // namespace

TEST_CASE("campaign raids: without hold a raid attacks once and leaves (#2928)", "[save][campaign][raids]") {
    for (const bool tactical : {false, true}) {
        for (int design = 0; design < 10; ++design) {
            INFO("design " << design << " tactical " << tactical);
            Played p(new_game(4711, 3, 2, tactical));
            quiet(p.s());
            const int star = home_star(p.s(), 1);
            const std::uint32_t draws = p.s().rng.seed();
            const std::vector<int> notes = own_notes(p.s());
            must(p.order(raid(star, design, 0, false, 2)));
            CHECK(p.s().rng.seed() == draws);
            REQUIRE(raiders(p.s()).size() == 2);
            for (const int ship : raiders(p.s())) {
                CHECK(p.s().ships.u8(ship, kOwner) == (design < 5 ? kInvaderOwner : kFirstMonster + design - 5));
                CHECK(p.s().ships.i16(ship, kStar) == star);
                CHECK(p.s().ships.u8(ship, kMode) == 0);
                CHECK(sim::ship_group(p.s().ships, ship) == 0);
            }
            CHECK_FALSE(p.group_lost(0));
            p.turn();
            CHECK(p.battles_by_raid == (design == kMonsters + 3 ? 0 : 1));  // one kind never attacks
            CHECK(raiders(p.s()).empty());
            CHECK(p.group_lost(0));
            // Nothing of it went into the game's own books.
            CHECK(own_notes(p.s()) == notes);
            const int fought = p.battles_by_raid;
            p.turn();
            CHECK(p.battles_by_raid == fought);
        }
    }
}

TEST_CASE("campaign raids: a held raid stays where nobody is until the story frees or takes it (#2928)",
          "[save][campaign][raids]") {
    for (int design = 0; design < 10; ++design) {
        INFO("design " << design);
        Played p(new_game(99));
        quiet(p.s());
        const int star = empty_star(p.s());
        must(p.order(raid(star, design, 0, true, 2)));
        must(p.order(raid(star, design, 1, true)));
        const std::vector<int> there = raiders(p.s());
        const std::vector<int> notes = own_notes(p.s());
        REQUIRE(there.size() == 3);
        for (int turn = 0; turn < 35; ++turn) {  // longer than the breeding kind needs for a new one
            p.turn();
            REQUIRE(raiders(p.s()) == there);
            for (const int ship : there) {
                REQUIRE(p.s().ships.u8(ship, kMode) == 0);
                REQUIRE(p.s().ships.i16(ship, kStar) == star);
            }
        }
        if (design != kMonsters + 3) {  // this kind has an own event only when it breeds: nothing was born either
            CHECK(own_notes(p.s()) == notes);
        }
        int monsters = 0;
        for (int i = 0; i < p.s().num_ships; ++i) {
            const int owner = p.s().ships.u8(i, kOwner);
            monsters += p.s().ships.u8(i, kMode) < 5 && owner >= kFirstMonster && owner == kFirstMonster + design - 5 &&
                                p.s().ships.u8(i, 0x14) != 0
                            ? 1
                            : 0;
        }
        CHECK(monsters == (design < 5 ? 0 : 3));
        must(p.order({.kind = Order::hold_group, .index = 0, .hold = false}));
        must(p.order({.kind = Order::remove_group, .index = 1}));
        CHECK(raiders(p.s()).size() == 2);  // the one group at once, the other one with the next turn
        CHECK(p.group_lost(1));
        p.turn();
        CHECK(raiders(p.s()).empty());
    }
}

TEST_CASE("campaign raids: a held raid attacks every turn, and a fleet can beat it (#2928)",
          "[save][campaign][raids]") {
    for (const bool tactical : {false, true}) {
        // Raiders attack before anybody else; only the last kind never does, so there the player is the one who
        // attacks.
        for (const int design : {kInvaders + 1, kMonsters + 1, kMonsters + 3}) {
            const bool attacks = design != kMonsters + 3;
            INFO("design " << design << " tactical " << tactical);
            Played p(new_game(321, 3, 1, tactical));
            quiet(p.s());
            const int star = home_star(p.s(), 2);
            must(p.order(raid(star, design, 0, true, 3)));
            const std::vector<int> notes = own_notes(p.s());
            for (int turn = 1; turn <= 3 && p.s().players.u8(2, kEliminated) == 0; ++turn) {
                p.turn();
                CHECK((p.battles_by_raid >= 1) == attacks);
            }
            CHECK(own_notes(p.s()) == notes);
            // Now ships come that nothing beats, at a star where nobody lives.
            Played q(new_game(321, 3, 1, tactical));
            quiet(q.s());
            const int far = empty_star(q.s());
            must(q.order(raid(far, design, 0, true, 2)));
            must(q.order(
                {.kind = Order::create_ships, .who = 0, .star = far, .index = 1, .number = kBattleship, .amount = 8}));
            q.hooks.battle_target = [design](sim::TurnState&, sim::EconomyState&, int, int) {
                return std::pair{design < 5 ? kInvaderOwner : kFirstMonster + design - 5, -1};
            };
            q.hooks.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};
            for (int turn = 0; turn < 5 && !q.group_lost(0); ++turn) {
                q.turn();
            }
            CHECK(q.group_lost(0));
            CHECK((q.battles_by_raid >= 1) == attacks);
            CHECK(raiders(q.s()).empty());
            CHECK(own_notes(q.s()) == notes);  // none of the game's own ships has fallen
        }
    }
}

TEST_CASE("campaign raids: the monster that takes money asks only when it came by itself (#2928)",
          "[save][campaign][raids]") {
    for (const bool own : {false, true}) {
        INFO("the game's own " << own);
        Played p(new_game(17));
        quiet(p.s());
        const int star = home_star(p.s(), 0);
        must(p.order(raid(star, kMonsters + 2, 0, true)));
        p.s().players.w32(0, kTreasury, 2000);
        if (own) {  // the same ship without the mark of the story
            p.s().ships.set_mark(raiders(p.s()).front(), 0);
            p.hooks.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};  // it would fly on
        }
        int asked = 0;
        p.hooks.monster_demand = [&asked](sim::TurnState&, sim::EconomyState&, int, int) {
            ++asked;
            return -1;
        };
        p.turn();
        CHECK(asked == (own ? 1 : 0));
    }
}

TEST_CASE("campaign raids: the player sees a raid at a star he has explored, however far away (#2928)",
          "[save][campaign][raids]") {
    for (const int design : {kInvaders, kMonsters + 3}) {
        for (const bool explored : {false, true}) {
            for (const bool own : {false, true}) {  // the same ship without the mark of the story
                INFO("design " << design << " explored " << explored << " the game's own " << own);
                save::SaveFile game = new_save(2024, 3, 1, false);
                Played p(state_of(game));
                const int home = home_star(p.s(), 0);
                int far = -1, most = 0;
                for (int k = 0; k < p.s().num_stars; ++k) {  // the star farthest from home
                    const int dx = p.s().stars.i16(k, 0x0F) - p.s().stars.i16(home, 0x0F),
                              dy = p.s().stars.i16(k, 0x11) - p.s().stars.i16(home, 0x11);
                    if (dx * dx + dy * dy > most) {
                        most = dx * dx + dy * dy;
                        far = k;
                    }
                }
                must(p.order(raid(far, design, 0, true)));
                if (explored) {
                    must(p.order({.kind = Order::reveal_star, .who = 0, .star = far}));
                }
                if (own) {
                    p.s().ships.set_mark(raiders(p.s()).front(), 0);
                }
                REQUIRE_FALSE(save::apply_turn_state(game, p.s(), "raids").has_value());
                const auto map = save::to_game_state(game, "raids");
                REQUIRE(map.has_value());
                const auto fleets = sim::galaxy_view(*map, 0, {}).fleets;
                CHECK(std::ranges::any_of(fleets, [](const sim::FleetSight& f) { return f.owner >= kInvaderOwner; }) ==
                      (explored && !own));
            }
        }
    }
}

TEST_CASE("campaign raids: a monster's kind can come by itself again while a raid of it is there (#2928)",
          "[save][campaign][raids]") {
    sim::TurnRules rules = all_rules();
    rules.events.come_again = true;  // a kind that is over is free again 20 turns later, when none of it is about
    Played p(new_game(31));
    quiet(p.s());
    constexpr int kSlot = 20, kOver = 3;
    must(p.order(raid(empty_star(p.s()), kMonsters + 1, 0, true)));
    p.s().events.w8(kSlot, 1, kOver);
    int turns = 0;
    for (; turns < 30 && p.s().events.u8(kSlot, 1) != 0; ++turns) {
        REQUIRE(sim::run_turn(p.s(), rules).ok);
    }
    CHECK(turns >= 19);
    CHECK(turns <= 21);
    CHECK(raiders(p.s()).size() == 1);
}

TEST_CASE(
    "campaign raids: a raider that is boarded in a battle is the player's, and nothing is told or counted (#2928)",
    "[save][campaign][raids]") {
    constexpr int kBuilder = 0x5D;
    int captured = 0;
    for (std::uint32_t seed = 321; seed < 333; ++seed) {
        INFO("seed " << seed);
        Played p(new_game(seed, 3, 1, true));
        sim::TurnState& s = p.s();
        quiet(s);
        const int star = empty_star(s);
        must(p.order(raid(star, seed % 2 == 0 ? kInvaders + 1 : kMonsters + 1, 0, true, 2)));
        must(p.order(
            {.kind = Order::create_ships, .who = 0, .star = star, .index = 1, .number = kBattleship, .amount = 8}));
        p.hooks.battle_target = [seed](sim::TurnState&, sim::EconomyState&, int, int) {
            return std::pair{seed % 2 == 0 ? kInvaderOwner : kFirstMonster + 1, -1};
        };
        p.hooks.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};
        s.players.w32(0, kTreasury, 30000);
        // Asked right behind the battle: whoever is boarded may still be scrapped or lost later in the turn.
        p.hooks.battle_fought = [&captured](const sim::TurnState& now, const sim::BattleFight&, int) {
            for (int i = 0; i < now.num_ships; ++i) {
                if (now.ships.u8(i, kMode) < 5 && now.ships.u8(i, kBuilder) >= kInvaderOwner &&
                    now.ships.u8(i, kOwner) == 0) {
                    ++captured;
                    CHECK(now.ships.mark(i) == 0);
                }
            }
        };
        const std::vector<int> notes = own_notes(s);
        for (int turn = 0; turn < 5 && !p.group_lost(0); ++turn) {
            p.turn();
        }
        CHECK(p.group_lost(0));
        CHECK(own_notes(s) == notes);
    }
    WARN("12 battles by hand with AUTO: " << captured << " raiders boarded and kept");
    CHECK(captured > 0);
}

TEST_CASE("campaign raids: a raider that changes hands has no mark any more (#2928)", "[save][campaign][raids]") {
    Played p(new_game(5));
    must(p.order(raid(empty_star(p.s()), kInvaders, 0, true, 2)));
    const std::vector<int> two = raiders(p.s());
    REQUIRE(two.size() == 2);
    for (const int ship : two) {
        p.s().ships.w8(ship, kOwner, 1);  // what the end of a battle does with a captured one
    }
    sim::tidy_ship_marks(p.s());
    CHECK(raiders(p.s()).empty());
    CHECK(p.group_lost(0));
    CHECK(p.s().ships.u8(two.front(), kMode) == 0);
}

TEST_CASE("campaign raids: the orders check first and change nothing when refused (#2928)", "[save][campaign][raids]") {
    const save::SaveFile start = new_save(8, 3, 1, false);
    Played p(state_of(start));
    const auto refused = [&](const CampaignOrder& o) {
        CHECK_FALSE(p.order(o).empty());
        save::SaveFile after = start;
        REQUIRE_FALSE(save::apply_turn_state(after, p.s(), "raids").has_value());
        const auto now = save::serialize_save(after, "raids"), before = save::serialize_save(start, "raids");
        REQUIRE(now.has_value());
        REQUIRE(before.has_value());
        CHECK(*now == *before);
        CHECK(after.campaign_marks == start.campaign_marks);
    };
    const int star = empty_star(p.s());
    refused(raid(-1, 0, 0, false));
    refused(raid(p.s().num_stars, 0, 0, false));
    refused(raid(star, 0, 7, false));
    refused(raid(star, 0, -1, true));
    refused(raid(star, 0, 0, false, 21));
    refused(raid(star, 0, 0, false, 0));
    refused(raid(star, kBattleship, 0, false));  // no ship of a raid
    CampaignOrder for_empire = raid(star, 0, 0, false);
    for_empire.who = 1;
    refused(for_empire);
    refused(closed(0));
    refused(closed(101));
    p.m.designs[0].hull = 5;
    refused(raid(star, 0, 0, false));
    must(p.order(raid(star, 1, -1, false)));  // without a name it only comes and goes
    CHECK(raiders(p.s()).size() == 1);
}

TEST_CASE("campaign raids: the roads are closed for exactly so many turns (#2928)", "[save][campaign][raids]") {
    for (const int turns : {1, 2, 7, 40}) {
        for (const int running : {0, 2}) {  // the game's own event runs already, near its end
            INFO("turns " << turns << " running " << running);
            Played p(new_game(1234));
            p.s().events.w8(kFluxSlot, 1, running);
            p.s().events.w8(kFluxSlot, 2, running != 0 ? 20 : 0);
            const std::uint32_t draws = p.s().rng.seed();
            must(p.order(closed(turns)));
            CHECK(p.s().rng.seed() == draws);
            for (int turn = 0; turn < turns; ++turn) {
                INFO("turn " << turn);
                const int state = p.s().events.u8(kFluxSlot, 1);
                REQUIRE((state == 2 || state == 4 || state == 6));  // what every rule asks that looks at the event
                REQUIRE(sim::closed_turns(p.s().players) == static_cast<std::uint32_t>(turns - turn));
                p.turn();
            }
            CHECK(sim::closed_turns(p.s().players) == 0);
            CHECK(p.s().events.u8(kFluxSlot, 1) == 5);  // over, and the news say so
            p.turn();
            CHECK(p.s().events.u8(kFluxSlot, 1) != 2);
        }
    }
}

TEST_CASE("campaign raids: who was told to leave stays when the roads close, who is under way flies on (#2928)",
          "[save][campaign][raids]") {
    constexpr int kFliesAnyway = 0x8BC, kOrdered = 2, kUnderWay = 1;
    Played p(new_game(77));
    sim::TurnState& s = p.s();
    const int home = home_star(s, 0);
    const auto ship = [&](int owner, int star, int design = kBattleship) {  // a new one; its slot
        std::vector<char> was(static_cast<std::size_t>(s.num_ships));
        for (int i = 0; i < s.num_ships; ++i) {
            was[static_cast<std::size_t>(i)] = s.ships.u8(i, kMode) < 5 ? 1 : 0;
        }
        must(p.order({.kind = Order::create_ships, .who = owner, .star = star, .number = design, .amount = 1}));
        for (int i = 0; i < s.num_ships; ++i) {
            if (s.ships.u8(i, kMode) == 0 &&
                (static_cast<std::size_t>(i) >= was.size() || was[static_cast<std::size_t>(i)] == 0)) {
                return i;
            }
        }
        FAIL("no ship came");
    };
    const auto flies_to = [&](int slot) {  // the first star its empire may send it to
        for (int star = 0; star < s.num_stars; ++star) {
            const sim::MoveShips move{.ships = {static_cast<std::uint16_t>(slot)},
                                      .star = static_cast<std::uint8_t>(star)};
            if (star != home && sim::apply_command(s, all_rules(), {.player = 0, .order = move}).ok()) {
                return star;
            }
        }
        FAIL("the ship can go nowhere");
    };
    const int flying = ship(0, home);
    (void)flies_to(flying);
    // Under way, half a turn from its star.
    s.ships.w8(flying, kMode, kUnderWay);
    s.ships.w16(flying, kStar, s.ships.u16(flying, kStar) - 500);
    s.ships.w16(flying, 0x67, s.ships.u16(flying, 0x67) + 7);
    const int ordered = ship(0, home), invading = ship(0, home), other = ship(1, home_star(s, 1));
    const int goal = flies_to(ordered);
    const int settler = ship(0, home, kSettler);
    s.ships.w16(settler, 0x1C, 5);  // it was to settle there
    s.ships.w16(settler, 0x24, 1);
    const int weapon = s.ships.u16(ordered, 0x1C), number = s.ships.u16(ordered, 0x1E);
    REQUIRE(weapon != 0);
    for (const int slot : {invading, other, settler}) {
        s.ships.w8(slot, kMode, kOrdered);
        s.ships.w16(slot, kStar, 1000 + (slot == invading ? s.num_stars : goal));
        s.ships.w8(slot, 0x6D, 3);
    }
    s.players.w8(1, kFliesAnyway, 1);
    s.players.w32(0, kTreasury, 30000);  // or the ships are scrapped for want of money
    must(p.order(closed(4)));
    CHECK(s.ships.u8(ordered, kMode) == 0);
    CHECK(s.ships.i16(ordered, kStar) == home);
    CHECK(s.ships.u16(ordered, 0x1C) == weapon);  // in a warship these bytes are its first weapon
    CHECK(s.ships.u16(ordered, 0x1E) == number);
    CHECK(s.ships.u8(settler, kMode) == 0);
    CHECK(s.ships.u16(settler, 0x1C) == 0xFFFF);
    CHECK(s.ships.u16(settler, 0x24) == 0);
    CHECK(s.ships.u8(flying, kMode) == kUnderWay);
    CHECK(s.ships.u8(invading, kMode) == kOrdered);  // to the home of the invaders, as in every such event
    CHECK(s.ships.u8(other, kMode) == kOrdered);     // its race does not mind
    const sim::MoveShips again{.ships = {static_cast<std::uint16_t>(ordered)}, .star = static_cast<std::uint8_t>(goal)};
    CHECK_FALSE(sim::apply_command(s, all_rules(), {.player = 0, .order = again}).ok());
    p.turn();
    CHECK(s.ships.u8(ordered, kMode) == 0);
    CHECK(s.ships.i16(ordered, kStar) == home);
}

TEST_CASE("campaign raids: a raid beside a monster that guards the star is not told as the game's own (#2928)",
          "[save][campaign][raids]") {
    constexpr int kDrive = 0x13, kRoams = 0x14;
    for (const bool tactical : {false, true}) {
        for (const int design : {kMonsters + 1, kMonsters + 3}) {
            INFO("design " << design << " tactical " << tactical);
            Played p(new_game(4, 3, 1, tactical));
            sim::TurnState& s = p.s();
            quiet(s);
            const int star = empty_star(s);
            must(p.order(raid(star, design, -1, false)));  // becomes the guard: of the map, it cannot fly
            const int guard = raiders(s).front();
            s.ships.set_mark(guard, 0);
            s.ships.w8(guard, kDrive, 0);
            s.ships.w8(guard, kRoams, 0);
            must(p.order(raid(star, design, 0, true)));
            CHECK(raiders(s).front() > guard);  // so it stands in front of its side
            must(p.order(
                {.kind = Order::create_ships, .who = 0, .star = star, .index = 1, .number = kBattleship, .amount = 9}));
            p.hooks.battle_target = [design](sim::TurnState&, sim::EconomyState&, int, int) {
                return std::pair{kFirstMonster + design - kMonsters, -1};
            };
            p.hooks.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};
            const std::vector<int> notes = own_notes(s);
            for (int turn = 0; turn < 5 && !p.group_lost(0); ++turn) {
                p.turn();
            }
            CHECK(p.group_lost(0));
            CHECK(own_notes(s) == notes);
        }
    }
}

TEST_CASE("campaign raids: raids and closed roads live in the save, the same start gives the same game (#2928)",
          "[save][campaign][raids]") {
    const auto play = [&](bool through_save) {
        save::SaveFile game = new_save(4242, 3, 2, false);
        Played p(state_of(game));
        must(p.order(raid(empty_star(p.s()), kMonsters + 4, 0, true, 2)));
        must(p.order(raid(home_star(p.s(), 1), kInvaders + 1, 1, true)));
        must(p.order(closed(6)));
        for (int turn = 0; turn < 12; ++turn) {
            p.turn();
            if (through_save) {
                REQUIRE_FALSE(save::apply_turn_state(game, p.s(), "raids").has_value());
                CHECK(game.campaign_marks.ships == p.s().ships.marks());
                const auto prices = p.s().invaders.prices;
                const int winner = p.s().council.winner;
                p.game = state_of(game);
                p.s().invaders.prices = prices;
                p.s().council.winner = winner;
            }
        }
        REQUIRE_FALSE(save::apply_turn_state(game, p.s(), "raids").has_value());
        const auto bytes = save::serialize_save(game, "raids");
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    const auto once = play(false);
    CHECK(once == play(false));
    CHECK(once == play(true));
}

namespace {

// 25 of the 100 galaxies: every fourth one, from `part` on, so that the parts run side by side.
void many_galaxies(int part) {
    int battles = 0, beaten = 0, stood = 0, waves = 0, fallen = 0, closed_turns = 0;
    for (std::uint32_t n = static_cast<std::uint32_t>(part); n < 100; n += 4) {
        INFO("galaxy " << n);
        Played p(new_game(3000U + n * 7919U, 4, static_cast<std::uint8_t>(n % 5), n % 2 == 0));
        sim::TurnState& s = p.s();
        p.hooks.council_vote = [](const sim::CouncilState&, const sim::CouncilRules&) { return sim::CouncilPlan{}; };
        s.invaders.built = {2, 1, 0, 0, 0};  // the game's own invaders can come from the first turn on
        s.invaders.pressure = 100;
        // Where nobody is, at a computer player's home and at the human's.
        const int rival = 1 + static_cast<int>(n % 3);
        const int design = static_cast<int>(n / 2 % 10);
        const std::array<int, 2> stars{empty_star(s), n % 8 < 4 ? home_star(s, rival) : home_star(s, 0)};
        must(p.order(raid(stars[0], design, 0, true, 2)));
        must(p.order(raid(stars[1], static_cast<int>(n % 2) * kMonsters, 1, true)));
        bool gone = false;
        for (int turn = 1; turn <= 50; ++turn) {
            INFO("turn " << turn);
            if (turn % 20 == 10) {
                must(p.order(closed(5)));
            }
            if (turn == 30) {  // one that comes, attacks and goes
                must(p.order(raid(stars[1], kInvaders + 1, -1, false, 2)));
            }
            p.turn();
            closed_turns += sim::closed_turns(s.players) != 0 ? 1 : 0;
            std::array<int, 9> flying{};
            for (int i = 0; i < s.num_ships; ++i) {
                const int mode = s.ships.u8(i, kMode), owner = s.ships.u8(i, kOwner);
                if (sim::ship_raids(s.ships, i)) {
                    const int group = sim::ship_group(s.ships, i);
                    INFO("ship " << i << " of group " << group << " mode " << mode);
                    REQUIRE(group >= 0);  // the one without a name is gone with its turn
                    REQUIRE(owner >= kInvaderOwner);
                    REQUIRE(mode == 0);
                    REQUIRE(s.ships.i16(i, kStar) == stars.at(static_cast<std::size_t>(group)));
                } else if (owner == kInvaderOwner && mode <= 2) {
                    ++flying.at(static_cast<std::size_t>(s.ships.u8(i, kHull)));
                }
            }
            // The game's own counters hold its own ships and no others.
            for (std::size_t k = 0; k < flying.size(); ++k) {
                INFO("size " << k);
                REQUIRE(s.invaders.deployed[k] == flying[k]);
                REQUIRE(s.invaders.built[k] >= s.invaders.deployed[k]);
            }
            gone = gone || p.group_lost(1);
        }
        waves += s.invaders.last_attack != 0 ? 1 : 0;
        battles += p.battles_by_raid;
        beaten += gone ? 1 : 0;
        stood += p.group_lost(0) ? 0 : 1;
        for (int e = 0; e < 4; ++e) {
            fallen += s.players.u8(e, kEliminated) != 0 ? 1 : 0;
        }
    }
    WARN("part " << part << ", 25 galaxies, 50 turns: " << battles << " attacks by raids, monsters or invaders, "
                 << beaten << " raids at a home beaten, " << stood << " raids in empty space still there, " << waves
                 << " games with a wave of the game's own, " << fallen << " of 100 empires gone, " << closed_turns
                 << " turns with closed roads");
    CHECK(battles > 25);
    CHECK(stood > 0);
    CHECK(waves > 0);
    // Ordered in the turns 10, 30 and 50; each time the turn in which the roads open is not counted any more.
    CHECK(closed_turns == 25 * (4 + 4 + 1));
}

}  // namespace

TEST_CASE("campaign raids: 100 galaxies, 50 turns, all levels: raids stay in their place, part 1 of 4 (#2928)",
          "[save][campaign][raids][held]") {
    many_galaxies(0);
}
TEST_CASE("campaign raids: 100 galaxies, 50 turns, all levels: raids stay in their place, part 2 of 4 (#2928)",
          "[save][campaign][raids][held]") {
    many_galaxies(1);
}
TEST_CASE("campaign raids: 100 galaxies, 50 turns, all levels: raids stay in their place, part 3 of 4 (#2928)",
          "[save][campaign][raids][held]") {
    many_galaxies(2);
}
TEST_CASE("campaign raids: 100 galaxies, 50 turns, all levels: raids stay in their place, part 4 of 4 (#2928)",
          "[save][campaign][raids][held]") {
    many_galaxies(3);
}
