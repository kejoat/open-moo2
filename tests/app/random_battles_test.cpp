// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Many battles played by hand with orders nobody would think of (#1518, #1609): every kind of order, frozen, captured,
// hidden, boarded and leaving ships, ship initiative on and off, AUTO at any moment, monsters, colonies, 13 empires and
// 99 ships a side. After every order: the battle has not stopped (else the program would fight it once more by itself),
// the turn order has its end mark and the current ship its place, and at random moments the moves go through the lines
// of a save and give the same battle again. A watcher looks at what a player would notice (ships, sides, places,
// marines, damage, the winner), and the same battles with and without the switches of #1518 and #1609 end alike where
// none of their cases comes up. No game data. The long run: openmoo2_tests "[.random-battles]".
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
namespace mf = sim::mf;

namespace {

using Order = sim::TacticalOrder;
using Kind = Order::Kind;
using Move = sim::TacticalMove;
using Random = std::mt19937;

constexpr int kStars = 6, kStar = 3, kHuman = 0x64, kFree = 0xFF, kNoShip = 5;
constexpr int kShuttle = 28;      // the weapon that boards
constexpr int kMaxRounds = 1000;  // as the program's

int pick(Random& random, int n) {
    return static_cast<int>(random() % static_cast<unsigned>(std::max(n, 1)));
}
bool chance(Random& random, int percent) {
    return pick(random, 100) < percent;
}

const sim::TurnRules& classic() {
    static const sim::TurnRules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto r = sim::TurnRules::from_rule_file(*file);
        REQUIRE(r.has_value());
        return *r;
    }();
    return rules;
}

// What the battles have had, so that the test cannot pass with nothing in it.
struct Seen {
    int battles = 0, ended = 0, orders = 0, saves = 0, reports = 0, most_reports = 0, captured = 0, frozen = 0,
        frozen_clicks = 0, hidden = 0, left = 0, chased = 0, monsters = 0, colonies = 0, wide = 0, initiative = 0,
        full = 0, taken_behind = 0, repaired = 0, alike = 0;
};

// One battle as the campaign hands it over, and the rules it is played with.
struct Fight {
    sim::TacticalState state;
    sim::CombatRules rules;
    sim::TacticalOptions options;
    sim::EffectPictures pictures{{{240, 8}, {240, 8}, {160, 10}, {240, 12}, {240, 20}}};
    std::vector<std::string> ids{};
    std::string what{};
};

// The switches of #1518 and #1609 that a battle by hand reads.
const std::vector<std::string>& new_switches() {
    static const std::vector<std::string> ids{"fix.combat.board_once",          "fix.combat.captured_ship_rests",
                                              "fix.combat.fighters_own_target", "fix.combat.last_ship_ends_turn",
                                              "fix.combat.lost_colony_retreat", "fix.combat.modes_hold_fire",
                                              "fix.combat.ships_on_the_map"};
    return ids;
}

// A ship of the campaign with random equipment.
// `calm`: without fighters that go after missiles.
void build_ship(sim::EconomyState& s, Random& random, int ship, int owner, int star, bool calm) {
    constexpr int kSpecials = 39, kDesigned = 0x1C;
    constexpr std::array<int, 14> kMods{0, 0, 0, 0, 0, 1, 2, 4, 4, 8, 0x20, 0x100, 0x200, 0x2000};
    for (int k = 0; k < s.ships.record_size(); ++k) {
        s.ships.w8(ship, k, 0);
    }
    s.ships.w8(ship, 0, 'A' + ship % 26);
    s.ships.w8(ship, 0x10, chance(random, 40) ? 0 : pick(random, 6));  // hull class
    s.ships.w8(ship, 0x12, pick(random, 6));                           // shield, drive, computer, armour
    s.ships.w8(ship, 0x13, 1 + pick(random, 6));
    s.ships.w8(ship, 0x15, pick(random, 6));
    s.ships.w8(ship, 0x16, 1 + pick(random, 6));
    for (int bit = 0; bit < kSpecials; ++bit) {
        if (chance(random, 9)) {
            s.ships.w8(ship, 0x17 + bit / 8, s.ships.u8(ship, 0x17 + bit / 8) | 1 << (bit % 8));
        }
    }
    for (int slot = 0, n = 1 + pick(random, 5); slot < n; ++slot) {
        const int at = kDesigned + 8 * slot;
        // The weapons an empire can build; boarding shuttles and fighters more often.
        constexpr int kInterceptors = 31;
        const int any = chance(random, 30) ? 28 + pick(random, 4) : 1 + pick(random, 0x27);
        const int weapon = calm && any == kInterceptors ? kInterceptors - 1 : any;
        const int units = 1 + pick(random, 4);
        s.ships.w16(ship, at, weapon);
        s.ships.w8(ship, at + 2, units);
        s.ships.w8(ship, at + 3, units);
        s.ships.w8(ship, at + 4, 0xF);
        s.ships.w16(ship, at + 5, kMods.at(static_cast<std::size_t>(pick(random, static_cast<int>(kMods.size())))));
        s.ships.w8(ship, at + 7, 1 + pick(random, 9));
    }
    s.ships.w8(ship, 0x5D, owner);
    s.ships.w8(ship, 0x60, 4 + pick(random, 24));
    s.ships.w8(ship, 0x63, owner);
    s.ships.w16(ship, 0x65, star);
    s.ships.w8(ship, 0x71, pick(random, 5));
    s.ships.w16(ship, 0x74, 0xFFFF);
    s.num_ships = std::max(s.num_ships, ship + 1);
}

// Fight `number`; `size` 0 = a few ships, 1 = 99 on each side.
std::unique_ptr<Fight> make(unsigned number, int size, Seen& seen, bool calm = false) {
    Random random(number * 2654435761U + 17U);
    auto fight = std::make_unique<Fight>();
    sim::EconomyState s;
    const bool wide = number % 5 == 4;
    if (wide) {
        s.players = sim::RecordTable(sim::wide::kPlayer, sim::wide::kSlots);
    }
    const sim::EmpireLayout& lay = wide ? sim::kLayout13 : sim::kLayout8;
    s.rng.set_seed(static_cast<std::uint32_t>(random()));
    s.num_players = lay.slots;
    s.difficulty = pick(random, 5);
    for (int i = 0; i < s.ships.count(); ++i) {
        s.ships.w8(i, 0x64, kNoShip);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
    for (int c = 0; c < s.colonies.count(); ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    const int me = wide ? 12 : 0, other = 1;
    for (const int p : {me, other}) {
        for (int tech = 0; tech < 0xD4; ++tech) {
            s.players.w8(p, 0x117 + tech, chance(random, 50) ? 3 : 0);
        }
        s.players.w8(p, 0x8B8, chance(random, 25) ? 1 : 0);  // can use captured ships at once
        s.players.w8(p, 0x8BC, chance(random, 20) ? 1 : 0);  // fast ships
        s.players.w8(p, 0x8B0, chance(random, 20) ? 1 : 0);  // repairs
    }
    // Against an empire, an empire's colony, a monster, the guardian or the invaders at home.
    const int foe = size == 1 ? pick(random, 2) : pick(random, 9);
    const bool colony = foe == 1 || foe == 2;
    int defender = other;
    int star = kStar;
    if (foe >= 5 && foe <= 7) {
        constexpr std::array<sim::SpecialOwner, 6> kBeasts{sim::SpecialOwner::monster_1, sim::SpecialOwner::monster_2,
                                                           sim::SpecialOwner::monster_3, sim::SpecialOwner::monster_4,
                                                           sim::SpecialOwner::monster_5, sim::SpecialOwner::guardian};
        defender = lay.code(kBeasts.at(static_cast<std::size_t>(pick(random, static_cast<int>(kBeasts.size())))));
        ++seen.monsters;
    } else if (foe == 8) {
        defender = lay.code(sim::SpecialOwner::invaders);
        star = kStars;
        ++seen.monsters;
    }
    sim::BattleFight f;
    f.attacker = me;
    f.defender = defender;
    f.star = star;
    f.refuge = {chance(random, 50), chance(random, 50)};
    f.ai_retreat = pick(random, 2);
    const int mine = size == 1 ? 99 : 1 + pick(random, 7);
    const int theirs = foe == 8                ? 0
                       : size == 1             ? 99
                       : lay.special(defender) ? 1 + pick(random, 2)
                                               : 1 + pick(random, 7);
    for (int i = 0; i < mine + theirs; ++i) {
        build_ship(s, random, i, i < mine ? me : defender, star, calm);
        (i < mine ? f.fa : f.fd).push_back(i);
    }
    if (colony) {
        constexpr std::array<int, 7> kDefences{40, 8, 41, 27, 26, 47, 42};
        f.colony = 0;
        s.colonies.w8(0, 0, defender);
        s.colonies.w16(0, 2, 7);
        s.colonies.w8(0, 10, 1 + pick(random, 12));
        for (const int building : kDefences) {
            s.colonies.w8(0, 0x136 + building, chance(random, 40) ? 1 : 0);
        }
        s.planets.w16(7, 0, 0);
        s.planets.w8(7, 2, star);
        s.planets.w8(7, 5, pick(random, 5));
        s.num_colonies = 1;
        ++seen.colonies;
    }
    // None of the repairs, all that are recommended, or any of them.
    const auto registry = sim::rule_option_registry();
    std::vector<std::string> ids = sim::preset_options(registry, sim::RuleMode::remake, sim::RulePreset::recommended);
    if (const int choice = pick(random, 3); choice == 0) {
        ids.clear();
    } else if (choice == 1) {
        std::erase_if(ids, [&](const std::string&) { return chance(random, 50); });
    }
    if (calm) {
        std::erase_if(
            ids, [](const std::string& id) { return std::ranges::find(new_switches(), id) != new_switches().end(); });
    }
    fight->ids = ids;
    fight->rules = classic().combat;
    sim::apply_rule_fixes(fight->rules, ids);
    fight->options = sim::tactical_options_from(ids);
    sim::TacticalCampaign tc;
    tc.combat = &fight->rules;
    tc.tactical = &classic().tactical;
    tc.design = &classic().design;
    tc.setup = &classic().tactical_setup;
    tc.num_stars = kStars;
    tc.num_players = lay.slots;
    tc.viewer = chance(random, 50) ? me : other;
    tc.home_ships = {pick(random, 4), pick(random, 3), pick(random, 3), pick(random, 2), 1};
    tc.pictures = fight->pictures;
    tc.options = fight->options;
    tc.settings.initiative = number % 2 == 1 ? 1 : 0;
    tc.settings.speed = pick(random, 2);
    tc.settings.impact_warning = pick(random, 2);
    const sim::TacticalSetup setup = sim::tactical_setup(s, f, tc, sim::TacticalCampaignEnv{});
    INFO("battle " << number << " of size " << size);
    REQUIRE(setup.unsupported.empty());
    fight->state = setup.state;
    // Played by hand: both sides, or one of them.
    const int people = pick(random, 3);
    sim::CombatState& c = fight->state.combat;
    c.players.w8(me, sim::pf::control, people != 1 ? kHuman : 1);
    c.players.w8(other, sim::pf::control, people != 0 ? kHuman : 1);
    if (lay.special(defender)) {
        c.players.w8(me, sim::pf::control, kHuman);
    }
    // As a battle leaves them after some rounds: closer together, frozen, held, hidden, damaged, without shields.
    for (int i = 1; i < c.count; ++i) {
        const bool ship = c.ships.u8(i, sf::drive) != 0;
        if (chance(random, 35)) {
            for (int side = 0; side < 4; ++side) {
                c.ships.w16(i, sf::shield_facing + 2 * side, 0);
            }
        }
        if (ship && chance(random, 25)) {
            c.ships.w16(i, sf::drive_hp, 1);  // hardly any speed; 0 would be a wreck
        }
        if (chance(random, 30)) {
            c.ships.w8(i, sf::marines, pick(random, 40));
        }
        if (chance(random, 8)) {
            c.ships.w8(i, sf::cloak_state, 1 + 3 * pick(random, 2));
        }
        if (const int by = 1 + pick(random, c.count - 1);
            ship && chance(random, 8) && c.ships.u8(by, sf::owner) != c.ships.u8(i, sf::owner)) {
            c.ships.w8(i, sf::stasis_by, by);
        }
    }
    if (size == 0 && chance(random, 60)) {  // side by side from the start, for boarding
        for (int i = 1; i < c.count; ++i) {
            if (c.ships.u8(i, sf::drive) != 0) {
                c.ships.w8(i, sf::grid_x, 25 + 4 * (i % 4));
                c.ships.w8(i, sf::grid_y, 20 + 4 * (i / 4));
            }
        }
    }
    fight->what = std::format(
        "battle {} of size {}: {} ships of side {} against {} of side {}, colony {}, star {}, "
        "initiative {}, {} options",
        number, size, mine, me, theirs, defender, colony, star, tc.settings.initiative, ids.size());
    ++seen.battles;
    seen.wide += wide ? 1 : 0;
    seen.initiative += tc.settings.initiative;
    seen.full += size;
    return fight;
}

// A battle that runs: its state, the rules on it, and what its last move told in boxes.
struct Table {
    const Fight& fight;
    sim::TacticalState state;
    std::unique_ptr<sim::TacticalBattle> battle;
    int reports = 0;
    int rounds = 0;
    int result = 0;
    bool chased = false;    // a stack has flown at another one
    bool shuttles = false;  // the last move has launched some

    explicit Table(const Fight& f) : fight(f), state(f.state) {
        battle = std::make_unique<sim::TacticalBattle>(state, fight.rules, classic().tactical, fight.pictures,
                                                       fight.options);
        // The colony itself is not part of this test: its hits are taken and forgotten.
        battle->on_colony_hits([](sim::TacticalState&, sim::BombRecord&) {});
    }
    void listen() {
        battle->on_event([this](const sim::TacticalEvent& event, const sim::TacticalState& now) {
            using What = sim::TacticalEvent::Kind;
            reports += event.kind == What::boarding || event.kind == What::raid || event.kind == What::control ? 1 : 0;
            shuttles = shuttles || (event.kind == What::launch && event.weapon == kShuttle);
            for (int m = 0; event.kind == What::launch && m < sim::kTacticalStacks; ++m) {
                chased = chased || (now.combat.stacks.i16(m, mf::weapon) > 0 &&
                                    now.combat.stacks.u8(m, mf::target_is_stack) != 0);
            }
        });
    }
    [[nodiscard]] bool over() const { return result != 0 || rounds >= kMaxRounds; }
};

// The missiles and fighters under way, for a message.
std::string stacks_of(const sim::TacticalState& s) {
    const sim::RecordTable& K = s.combat.stacks;
    std::string out;
    for (int m = 0; m < sim::kTacticalStacks; ++m) {
        if (K.i16(m, mf::weapon) > 0) {
            out += std::format(
                "; stack {}: weapon {} x{} mods {:#x} of ship {} at {},{} to {} {}, flight {}, speed {}, "
                "shots {}, state {}",
                m, K.i16(m, mf::weapon), K.i16(m, mf::count), K.u16(m, mf::mods), K.i16(m, mf::ship), K.i16(m, mf::x),
                K.i16(m, mf::y), K.u8(m, mf::target_is_stack) != 0 ? "stack" : "ship", K.i16(m, mf::target),
                K.i16(m, mf::flight), K.u8(m, mf::speed), K.u8(m, mf::shots), K.u8(m, mf::state));
        }
    }
    return out;
}

// Empty, or what is wrong with the battle.
std::string fault_of(const Table& t) {
    const sim::TacticalState& s = t.state;
    if (!t.battle->unsupported().empty()) {
        return "the battle has stopped: " + t.battle->unsupported() + stacks_of(s);
    }
    const auto end = std::ranges::find(s.turn_list, sim::kTurnListEnd);
    if (t.battle->waiting()) {
        const auto length = end - s.turn_list.begin();
        if (end == s.turn_list.end() || std::ranges::count(s.turn_list, sim::kTurnListEnd) != 1) {
            return "the turn order has lost its end mark";
        }
        // Behind the end mark stands a ship that was chosen while no place was free (original-bugs.md L15).
        if (s.turn_ptr < 0 || s.turn_ptr >= sim::kTacticalTurnList ||
            s.turn_list.at(static_cast<std::size_t>(s.turn_ptr)) != s.current) {
            return std::format("the current ship {} is not at its place {} of {} in the turn order", s.current,
                               s.turn_ptr, length);
        }
    }
    return {};
}

// What a player would notice: looked at after every move, against what it was before.
class Watcher {
public:
    explicit Watcher(const Table& t) : before_(t.state) {}
    // Empty, or what cannot be. `round_over`: the move has ended a round, in which ships are repaired.
    std::string look(const Table& t, bool round_over, Seen& seen) {
        std::string wrong = compare(t, round_over, seen);
        before_ = t.state;
        return wrong;
    }
    // The winner, when the battle did not end by its last round.
    static std::string winner(const Table& t) {
        constexpr int kLastRound = 50, kNobody = 666;
        const sim::TacticalState& s = t.state;
        if (t.result == 0 || s.round > kLastRound) {
            return {};
        }
        const sim::RecordTable& S = s.combat.ships;
        std::array<int, 2> left{};  // attacker, defender
        for (int i = 1; i < s.combat.count; ++i) {
            if (S.u8(i, sf::removed) == 0 && S.u8(i, sf::departed) == 0) {
                ++left.at(S.u8(i, sf::owner) == s.combat.attacker_player ? 0 : 1);
            }
        }
        left[1] += t.battle->colony_defences() != 0 ? 1 : 0;
        const int right = left[0] == 0 && left[1] == 0 ? kNobody : left[0] == 0 ? -1 : left[1] == 0 ? 1 : 0;
        return right == t.result
                   ? std::string{}
                   : std::format("result {} with {} attackers and {} defenders left", t.result, left[0], left[1]);
    }

private:
    static constexpr int kCampaignShip = 0x1E, kRepairSpecial = 3;

    [[nodiscard]] static int cells(int hull) { return hull == 0 ? 1 : hull < 3 ? 2 : 3; }
    [[nodiscard]] static bool inside(const sim::RecordTable& S, int i) {
        const int size = cells(S.u8(i, sf::hull_class));
        return S.u8(i, sf::grid_x) + size <= sim::kTacticalGridW && S.u8(i, sf::grid_y) + size <= sim::kTacticalGridH;
    }
    [[nodiscard]] std::string compare(const Table& t, bool round_over, Seen& seen) const {
        const sim::CombatState& was = before_.combat;
        const sim::CombatState& now = t.state.combat;
        const sim::EmpireLayout& lay = sim::layout_of(now.players);
        if (was.count != now.count) {
            return std::format("{} ships, before {}", now.count, was.count);
        }
        int marines_before = 0;
        int marines = 0;
        for (int i = 0; i < now.count; ++i) {
            const auto told = [&](std::string_view what, int a, int b) {
                return std::format("ship {}: {} {}, before {}", i, what, b, a);
            };
            const sim::RecordTable& A = was.ships;
            const sim::RecordTable& B = now.ships;
            if (A.i16(i, kCampaignShip) != B.i16(i, kCampaignShip)) {
                return told("is campaign ship", A.i16(i, kCampaignShip), B.i16(i, kCampaignShip));
            }
            if (A.u8(i, sf::original_owner) != B.u8(i, sf::original_owner)) {
                return told("was built by", A.u8(i, sf::original_owner), B.u8(i, sf::original_owner));
            }
            if (i == 0) {
                continue;  // the planet
            }
            if (const int owner = B.u8(i, sf::owner); owner != now.attacker_player && owner != now.defender_player) {
                return told("belongs to", A.u8(i, sf::owner), owner);
            }
            if (A.u8(i, sf::removed) != 0) {
                if (B.u8(i, sf::removed) == 0) {
                    return told("is back, removed", A.u8(i, sf::removed), 0);
                }
                continue;
            }
            marines_before += A.u8(i, sf::marines);
            if (B.u8(i, sf::removed) != 0) {
                continue;
            }
            marines += B.u8(i, sf::marines);
            // Only a ship that is taken gets marines; one can be taken twice in one move.
            if (B.u8(i, sf::owner) == A.u8(i, sf::owner) && B.u8(i, sf::marines) > A.u8(i, sf::marines) &&
                t.state.taken - before_.taken < 2) {
                return told("marines", A.u8(i, sf::marines), B.u8(i, sf::marines));
            }
            if (inside(A, i) && !inside(B, i)) {
                return std::format("ship {} has left the map to {},{}", i, B.u8(i, sf::grid_x), B.u8(i, sf::grid_y));
            }
            // Damage goes back only at the end of a round, and only by an engineer, the device or the race.
            const int hurt = B.i16(i, sf::structure_damage) - A.i16(i, sf::structure_damage);
            const int armour = B.i16(i, sf::armour) - A.i16(i, sf::armour);
            if (hurt < 0 || armour > 0) {
                const int owner = B.u8(i, sf::owner);
                const bool repairs = t.battle->combat().has_special(i, kRepairSpecial) != 0 ||
                                     (!lay.special(owner) && now.players.u8(owner, sim::pf::f8b0) != 0);
                if (!round_over || !repairs) {
                    return std::format("ship {}: damage {:+}, armour {:+} without a repair", i, hurt, armour);
                }
                ++seen.repaired;
            }
            if (B.i16(i, sf::structure_damage) < 0) {
                return told("damage", A.i16(i, sf::structure_damage), B.i16(i, sf::structure_damage));
            }
        }
        // Marines of shuttles are aboard no ship: what arrives can add some.
        bool shuttles = t.shuttles;
        for (int m = 0; m < sim::kTacticalStacks; ++m) {
            shuttles = shuttles || was.stacks.i16(m, mf::weapon) == kShuttle;
        }
        if (!shuttles && marines > marines_before) {
            return std::format("{} marines, before {}", marines, marines_before);
        }
        return {};
    }

    sim::TacticalState before_;
};

// The moves through the lines of a save and played again: empty, or what differs.
std::string saved_and_loaded(const Table& t, const std::shared_ptr<sim::TacticalMoves>& moves) {
    app::TurnRecord record;
    moves->open_boxes = t.reports;
    record.steps.push_back({.kind = app::TurnStep::Kind::battle, .moves = moves});
    const auto read = app::parse_turn_record(app::format_turn_record(record));
    if (!read) {
        return "the save is refused: " + read.error();
    }
    const sim::TacticalMoves& again = *read->steps.back().moves;
    if (again.open_boxes != t.reports) {
        return "the save has lost its boxes";
    }
    Table fresh(t.fight);
    const sim::PlayedMoves played = sim::play_moves(*fresh.battle, again, kMaxRounds, {}, [&fresh] { fresh.listen(); });
    if (!played.problem.empty()) {
        return "the save does not fit: " + played.problem;
    }
    if (std::string differs = sim::compare_tactical_states(fresh.state, t.state); !differs.empty()) {
        return "another battle after loading: " + differs;
    }
    if (app::battle_check(fresh.state) != app::battle_check(t.state)) {
        return "another checksum after loading";
    }
    if (fresh.reports != t.reports || fresh.battle->waiting() != t.battle->waiting() || played.result != t.result ||
        played.rounds != t.rounds) {
        return std::format("after loading {} reports, result {}, {} rounds, before {}, {}, {}", fresh.reports,
                           played.result, played.rounds, t.reports, t.result, t.rounds);
    }
    return {};
}

// A cell the current ship can fly to, or its own.
Order fly(const sim::TacticalState& s, Random& random) {
    std::vector<int> cells;
    for (int k = 0; k < sim::kTacticalGridW * sim::kTacticalGridH; ++k) {
        if (s.grid[static_cast<std::size_t>(k)] == sim::kGridLegal) {
            cells.push_back(k);
        }
    }
    if (cells.empty()) {
        return {Kind::done};
    }
    const int k = cells[static_cast<std::size_t>(pick(random, static_cast<int>(cells.size())))];
    return {Kind::move, k / sim::kTacticalGridH, k % sim::kTacticalGridH};
}

// Any order, most of them allowed.
Order any_order(const Table& t, Random& random, Seen& seen) {
    const sim::TacticalState& s = t.state;
    const sim::RecordTable& S = s.combat.ships;
    const sim::RecordTable& K = s.combat.stacks;
    const int ship = pick(random, s.combat.count);
    const auto near_enemy = [&] {
        int best = ship;
        int range = 1000;
        for (int i = 1; i < s.combat.count; ++i) {
            if (S.u8(i, sf::owner) != S.u8(s.current, sf::owner) && S.u8(i, sf::removed) == 0) {
                if (const int r = t.battle->range_to_ship(s.current, i);
                    r < range || (r == range && chance(random, 50))) {
                    best = i;
                    range = r;
                }
            }
        }
        return best;
    };
    const auto stack = [&] {
        std::vector<int> flying;
        for (int m = 0; m < sim::kTacticalStacks; ++m) {
            if (K.i16(m, mf::weapon) > 0 && K.i16(m, mf::owner) != S.u8(s.current, sf::owner)) {
                flying.push_back(m);
            }
        }
        return flying.empty() ? pick(random, 5)
                              : flying.at(static_cast<std::size_t>(pick(random, static_cast<int>(flying.size()))));
    };
    if (s.boarding != 0 && chance(random, 80)) {
        const int most = t.battle->boarders_max();
        return {chance(random, 40) ? Kind::raid : Kind::capture, chance(random, 85) ? near_enemy() : ship,
                chance(random, 70) ? most : pick(random, most + 2)};
    }
    switch (pick(random, 24)) {
        case 0:
        case 1:
            return fly(s, random);
        case 2:
        case 3:
        case 4:
        case 5:
            return {Kind::fire_ship, chance(random, 60) ? near_enemy() : ship};
        case 6:
        case 7:
        case 8:
            return {Kind::fire_stack, stack()};
        case 9:
            return {Kind::weapon_state, pick(random, 8)};
        case 10:
            return {Kind::turn, pick(random, sim::kTacticalGridW), pick(random, sim::kTacticalGridH)};
        case 11:
            return chance(random, 50)
                       ? Order{Kind::scroll, pick(random, 7) - 3, pick(random, 7) - 3}
                       : Order{Kind::look, pick(random, sim::kTacticalGridW), pick(random, sim::kTacticalGridH)};
        case 12:
        case 13: {  // an own ship, a frozen one first; captured ones as well
            int chosen = ship;
            for (int i = 1; i < s.combat.count && chance(random, 80); ++i) {
                if (S.u8(i, sf::stasis_by) != kFree && S.u8(i, sf::owner) == S.u8(s.current, sf::owner)) {
                    chosen = i;
                    ++seen.frozen_clicks;
                    break;
                }
            }
            return {Kind::select, chosen};
        }
        case 14:
            return {Kind::wait};
        case 15:
        case 16:
        case 17:
            return {Kind::board_mode};
        case 18:
            return chance(random, 40) ? Order{Kind::scan_mode} : Order{Kind::ignore_impact};
        case 19:
            return chance(random, 25)   ? Order{Kind::self_destruct}
                   : chance(random, 40) ? Order{Kind::retreat}
                                        : Order{Kind::release_stasis, ship};
        case 20:
            return chance(random, 20) ? Order{Kind::auto_play} : Order{Kind::done};
        case 21:
            return chance(random, 25) ? Order{Kind::end_turn} : Order{Kind::done};
        default:
            return {Kind::done};
    }
}

// Plays one battle: `orders` by hand, the rest with AUTO until `rounds` are over. `save`: percent of the orders after
// which the game is saved and loaded. Returns nothing, or what went wrong where.
std::string play(unsigned number, int size, int orders, int rounds, int save, Seen& seen) {
    const std::unique_ptr<Fight> fight = make(number, size, seen);
    Random random(number + 77U);
    Table t(*fight);
    t.listen();
    Watcher watcher(t);
    const auto moves = std::make_shared<sim::TacticalMoves>();
    const auto switched = [&](Move::Kind which) {
        const Move move{.kind = which, .value = pick(random, 2)};
        moves->add(move);
        sim::set_battle_switch(t.state, which, move.value != 0);
    };
    std::string last = "nothing yet";
    int given = 0;
    for (int step = 0; !t.over() && t.rounds < rounds; ++step) {
        if (step == 200000) {
            return fight->what + ": no end";
        }
        t.reports = 0;
        t.shuttles = false;
        const int rounds_before = t.rounds;
        if (!t.battle->waiting()) {
            moves->add({.kind = Move::Kind::step});
            last = "a step of the computer";
            if (t.battle->step() == sim::TacticalBattle::Step::round_over) {
                t.result = t.battle->round_result();
                ++t.rounds;
            }
            const int side = t.state.combat.ships.u8(t.state.current, sf::owner);
            if (!t.over() && given < orders && t.state.side_auto == 1 &&
                chance(random, 25)) {  // a click takes AUTO back
                moves->add({.kind = Move::Kind::stop_auto, .value = side});
                t.battle->stop_auto(side);
                last = "AUTO is switched off";
            }
        } else {
            if (chance(random, 3)) {
                switched(chance(random, 50) ? Move::Kind::missile_warning : Move::Kind::speed);
            }
            const Order order = given < orders ? any_order(t, random, seen) : Order{Kind::auto_play};
            ++given;
            moves->add({.kind = Move::Kind::order, .order = order});
            last = std::format("order {} of ship {}: {}", given, t.state.current, sim::format_tactical_order(order));
            (void)sim::give_order(*t.battle, order);
        }
        const auto told = [&](const std::string& what) {
            return std::format("{}\n{}, round {}, {} rounds over\n{}", fight->what, last, t.state.round, t.rounds,
                               what);
        };
        if (const std::string fault = fault_of(t); !fault.empty()) {
            return told(fault);
        }
        if (const std::string wrong = watcher.look(t, t.rounds != rounds_before, seen); !wrong.empty()) {
            return told(wrong);
        }
        if (const std::string wrong = Watcher::winner(t); !wrong.empty()) {
            return told(wrong);
        }
        const auto end = std::ranges::find(t.state.turn_list, sim::kTurnListEnd) - t.state.turn_list.begin();
        seen.taken_behind += t.battle->waiting() && t.state.turn_ptr > end ? 1 : 0;
        seen.reports += t.reports;
        seen.most_reports = std::max(seen.most_reports, t.reports);
        if (chance(random, given < orders ? save : 1)) {
            ++seen.saves;
            if (const std::string differs = saved_and_loaded(t, moves); !differs.empty()) {
                return told(differs);
            }
        }
    }
    seen.orders += given;
    seen.ended += t.over() ? 1 : 0;
    const sim::RecordTable& S = t.state.combat.ships;
    for (int i = 1; i < t.state.combat.count; ++i) {
        seen.captured += S.u8(i, sf::owner) != S.u8(i, sf::original_owner) ? 1 : 0;
        seen.frozen += S.u8(i, sf::stasis_by) != kFree ? 1 : 0;
        seen.hidden += S.u8(i, sf::cloak_state) == 4 ? 1 : 0;
        seen.left += S.u8(i, sf::retreating) == 2 ? 1 : 0;
    }
    for (int m = 0; m < sim::kTacticalStacks; ++m) {
        seen.chased += t.state.combat.stacks.u8(m, mf::target_is_stack) != 0 ? 1 : 0;
    }
    return {};
}

// Whether one of the new switches would change this order.
bool changed_by_switch(const Table& t, const Order& order) {
    constexpr int kBoarded = 2;  // in flag_48
    const sim::TacticalState& s = t.state;
    const sim::RecordTable& S = s.combat.ships;
    switch (order.kind) {
        case Kind::select:
            return order.a >= 0 && order.a < s.combat.count && S.u8(order.a, sf::departed) != 0;
        case Kind::raid:
        case Kind::capture:
            return (S.u8(s.current, sf::flag_48) & kBoarded) != 0;
        case Kind::fire_stack:
            return s.scan + s.boarding != 0;
        case Kind::end_turn:
            return s.initiative != 0 && !t.battle->others_to_act(S.u8(s.current, sf::owner));
        default:
            return false;
    }
}

// The same battle with the new switches off and on, with the same orders and none that a switch is about: both stay
// alike, byte for byte, to the end. Returns nothing, or what differs.
std::string alike(unsigned number, int orders, Seen& seen) {
    const std::unique_ptr<Fight> off = make(number, 0, seen, true);
    Fight on = *off;
    std::vector<std::string> ids = off->ids;
    ids.insert(ids.end(), new_switches().begin(), new_switches().end());
    std::ranges::sort(ids);
    sim::apply_rule_fixes(on.rules, ids);
    on.options = sim::tactical_options_from(ids);
    if (on.options == off->options) {
        return "the switches do nothing";
    }
    Random random(number + 99U);
    Table a(*off);
    Table b(on);
    a.listen();
    b.listen();
    int given = 0;
    for (int step = 0; !a.over() && step < 200000; ++step) {
        std::string last = "a step of the computer";
        if (!a.battle->waiting()) {
            for (Table* t : {&a, &b}) {
                if (t->battle->step() == sim::TacticalBattle::Step::round_over) {
                    t->result = t->battle->round_result();
                    ++t->rounds;
                }
            }
        } else {
            Order order = given < orders ? any_order(a, random, seen) : Order{Kind::auto_play};
            if (changed_by_switch(a, order)) {
                order = {Kind::done};
            }
            ++given;
            last = std::format("order {}: {}", given, sim::format_tactical_order(order));
            const sim::TacticalRefusal one = sim::give_order(*a.battle, order);
            const sim::TacticalRefusal two = sim::give_order(*b.battle, order);
            if (one != two) {
                return std::format("{}\n{}: answer {} without, {} with the switches", off->what, last,
                                   static_cast<int>(one), static_cast<int>(two));
            }
        }
        if (a.chased) {
            return {};  // the invaders at home had such fighters: another battle
        }
        const std::string differs = sim::compare_tactical_states(b.state, a.state);
        if (!differs.empty() || a.result != b.result || a.rounds != b.rounds || a.reports != b.reports) {
            return std::format("{}\n{}: with the switches {}, result {}, without {}", off->what, last, differs,
                               b.result, a.result);
        }
    }
    seen.alike += a.over() ? 1 : 0;
    return {};
}

void all_kinds_seen(const Seen& seen) {
    INFO(
        std::format("{} battles ({} to the end), {} orders, {} saves, {} reports (at most {} at once), captured {}, "
                    "frozen {}, clicks on frozen {}, hidden {}, left {}, monsters {}, colonies {}, 13 empires {}, "
                    "initiative {}, full {}, behind the end mark {}, repaired {}, alike with and without {}",
                    seen.battles, seen.ended, seen.orders, seen.saves, seen.reports, seen.most_reports, seen.captured,
                    seen.frozen, seen.frozen_clicks, seen.hidden, seen.left, seen.monsters, seen.colonies, seen.wide,
                    seen.initiative, seen.full, seen.taken_behind, seen.repaired, seen.alike));
    CHECK(seen.ended * 10 > seen.battles * 7);
    for (const int n : {seen.saves, seen.reports, seen.captured, seen.frozen, seen.frozen_clicks, seen.hidden,
                        seen.left, seen.monsters, seen.colonies, seen.wide, seen.initiative, seen.full,
                        seen.taken_behind, seen.repaired, seen.alike}) {
        CHECK(n > 0);
    }
}

// Orders by hand in a battle with a few ships; the same in both runs, so a battle can be looked at again.
int orders_in(unsigned number) {
    return 60 + static_cast<int>(number % 200);
}

}  // namespace

TEST_CASE("random battles by hand: none stops, loses its turn order or its save", "[app][tactical][battle-save]") {
    Seen seen;
    std::vector<unsigned> numbers{1012, 1078, 1108};  // these found the click on a frozen ship (#1620)
    for (unsigned number = 0; number < 40; ++number) {
        numbers.push_back(number);
    }
    for (const unsigned number : numbers) {
        const std::string wrong = play(number, 0, orders_in(number), kMaxRounds, 3, seen);
        INFO(wrong);
        CHECK(wrong.empty());
    }
    const std::string wrong = play(1, 1, 150, 1, 1, seen);  // 99 ships on each side, the first round
    INFO(wrong);
    CHECK(wrong.empty());
    Seen pairs;
    for (unsigned number = 0; number < 25; ++number) {
        const std::string differs = alike(number, orders_in(number), pairs);
        INFO(differs);
        CHECK(differs.empty());
    }
    seen.alike = pairs.alike;
    all_kinds_seen(seen);
}

// By hand, about 25 minutes: openmoo2_tests "[.random-battles]".
TEST_CASE("random battles by hand, the long run", "[.random-battles]") {
    Seen seen;
    int wrong_ones = 0;
    const auto battle = [&](unsigned number, int size, int orders) {
        const std::string wrong = play(number, size, orders, kMaxRounds, size == 0 ? 3 : 1, seen);
        INFO(wrong);
        CHECK(wrong.empty());
        wrong_ones += wrong.empty() ? 0 : 1;
        return wrong_ones < 20;
    };
    for (unsigned number = 1000; number < 7000 && battle(number, 0, orders_in(number)); ++number) {
    }
    for (unsigned number = 1000; number < 1060 && battle(number, 1, 3000); ++number) {
    }
    Seen pairs;
    for (unsigned number = 10000; number < 12000 && wrong_ones < 20; ++number) {
        const std::string differs = alike(number, orders_in(number), pairs);
        INFO(differs);
        CHECK(differs.empty());
        wrong_ones += differs.empty() ? 0 : 1;
    }
    seen.alike = pairs.alike;
    all_kinds_seen(seen);
    WARN(std::format(
        "{} battles, {} to the end, {} orders, {} saves, {} reports (at most {} at once), {} captured, {} alike",
        seen.battles, seen.ended, seen.orders, seen.saves, seen.reports, seen.most_reports, seen.captured, seen.alike));
}
