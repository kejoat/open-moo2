// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Each number of each rule table alone at the lowest and the highest value its reader takes (#158, docs/design/mods.md
// section 13): a game with it begins or is refused, and its turns and battles end. A whole table at its limits hides
// such a fault: with every skill of the leaders at 0 no leader has a skill any more, and nothing is divided by it.
#include <algorithm>
#include <array>
#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "mod_games.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/score_view.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"

using namespace openmoo2;

namespace {

using Tables = std::shared_ptr<const content::GameRules>;

// One number of a table and the value it gets.
struct Change {
    std::string table{};
    std::size_t place = 0;
    std::int32_t value = 0;
};

// Every number at its lowest and highest value, at 0, and (`thorough`) at 1 and -1: what differs from the shipped one.
// Small ones may be the number of a kind, where each value is another case: they get 2 to 5 as well.
std::vector<Change> all_changes(bool thorough) {
    std::vector<Change> out;
    for (const auto& [name, limit] : test::shipped_limits()) {
        const RuleTable& table = test::shipped_rules().numbers->tables.at(name);
        std::set<std::int32_t> values{limit.lowest, limit.highest};
        for (const std::int32_t v : {0, 1, -1}) {
            if (v >= limit.lowest && v <= limit.highest && (v == 0 || thorough)) {
                values.insert(v);
            }
        }
        for (std::size_t place = 0; place < table.values.size(); ++place) {
            const std::int32_t now = table.values[place];
            for (const std::int32_t v : values) {
                if (v != now) {
                    out.push_back({.table = name, .place = place, .value = v});
                }
            }
            for (std::int32_t v = 2; thorough && now >= 0 && now <= 5 && v <= 5; ++v) {
                if (v != now && v < limit.highest) {
                    out.push_back({.table = name, .place = place, .value = v});
                }
            }
        }
    }
    return out;
}

std::string words(const Change& c) {
    const RuleTable& t = test::shipped_rules().numbers->tables.at(c.table);
    return c.table + " row " + std::to_string(c.place / t.cols) + " column " + std::to_string(c.place % t.cols) +
           " = " + std::to_string(c.value);
}

// The shipped tables with these changes in their order; null when their readers refuse them.
Tables with_changes(const std::vector<Change>& changes) {
    RuleFile numbers = *test::shipped_rules().numbers;
    for (const Change& c : changes) {
        numbers.tables.at(c.table).values[c.place] = c.value;
    }
    auto read = content::game_rules_of(std::move(numbers));
    return read ? std::make_shared<const content::GameRules>(std::move(*read)) : nullptr;
}
Tables shipped() {
    static const Tables tables = with_changes({});
    return tables;
}

// A game to go on with, the switches it has, and what becomes of it with the shipped numbers.
struct Case {
    save::SaveFile game{};
    std::vector<std::string> options{};
    int turns = 0;
    // Numbers that make things happen which are rare with the shipped ones, and the tables such a game is for (none:
    // all of them).
    std::vector<Change> hurry{};
    std::vector<std::string> only{};
    std::string after{};

    [[nodiscard]] bool is_for(const std::string& table) const {
        return only.empty() || std::ranges::any_of(only, [&](const std::string& p) { return table.starts_with(p); });
    }
};

app::PlayRules rules_with(const Tables& tables, const std::vector<std::string>& options) {
    app::Session session = test::mod_session(tables, {});
    session.sidecar = save::Sidecar{};
    session.sidecar->options = options;
    return *app::play_rules(session);
}

struct Tally {
    int refused = 0, played = 0, stopped = 0;
    std::map<std::string, int> felt{};  // per table: how many of its changes made a game go another way
    std::map<std::string, int> why{};   // what a turn that could not go on said
};
std::string summary(const Tally& t) {
    std::string out = std::to_string(t.played) + " played, " + std::to_string(t.refused) + " refused, " +
                      std::to_string(t.stopped) + " stopped";
    for (const auto& [text, count] : t.why) {
        out += "\nwhy " + std::to_string(count) + " x " + text;
    }
    return out;
}

// What becomes of a game in so many turns: the bytes of its save and the final score of every empire.
std::string outcome(save::SaveFile game, const app::PlayRules& rules, int turns, Tally& tally) {
    ++tally.played;
    if (std::string why; !test::play_turns(game, rules, turns, &why)) {
        ++tally.stopped;
        ++tally.why[why];
        return "stopped";
    }
    const auto bytes = save::serialize_save(game, "game");
    REQUIRE(bytes.has_value());
    std::string out(bytes->begin(), bytes->end());
    const auto state = save::to_turn_state(game, "game");
    REQUIRE(state.has_value());
    std::array<std::uint8_t, 64> costs{};
    for (std::size_t k = 0; k < costs.size(); ++k) {
        costs[k] = static_cast<std::uint8_t>(k % 5);
    }
    for (int e = 0; e < state->num_players; ++e) {
        const sim::FinalScore score = sim::make_score_view(*state, rules.endgame, costs, e, true).parts;
        out +=
            " " + std::to_string(score.total) + " " + std::to_string(score.percent) + " " + std::to_string(score.score);
    }
    return out;
}

std::vector<std::string> every_switch() {
    std::vector<std::string> out;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        out.emplace_back(d.id);
    }
    return out;
}

// Finishes a case: what the shipped numbers make of it.
Case made(Case c) {
    const Tables tables = with_changes(c.hurry);
    REQUIRE(tables != nullptr);
    Tally tally;
    c.after = outcome(c.game, rules_with(tables, c.options), c.turns, tally);
    INFO(summary(tally));
    REQUIRE(tally.stopped == 0);
    return c;
}

// The late games (test::fill_with_everything): without a switch, with every one, at the invaders' star, one in peace,
// and one with an event in each turn (the last). In none of them the council meets.
const std::vector<Case>& late_games() {
    static const std::vector<Case> cases = [] {
        std::vector<Case> out;
        for (int kind = 0; kind < 3; ++kind) {
            app::Session session =
                test::mod_session(shipped(), kind == 0 ? std::vector<std::string>{} : every_switch());
            save::SaveFile game = test::full_game(session, kind);
            out.push_back(made({.game = std::move(game), .options = session.new_game_rule_options, .turns = 3}));
        }
        app::Session plain = test::mod_session(shipped(), {});
        out.push_back(made({.game = test::full_game(plain, 3),
                            .turns = 3,
                            .hurry = {{.table = "council.interval", .value = 1}},
                            .only = {"council.", "diplomacy.", "endgame."}}));
        Case busy{.turns = 12,
                  .only = {"council.", "diplomacy.", "endgame.", "espionage.", "events.", "leaders.", "turn."}};
        busy.hurry = {{.table = "events.trigger_roll", .value = 1}, {.table = "events.warmup", .value = 0},
                      {.table = "events.tries", .value = 100},      {.table = "events.timer_roll", .value = 1},
                      {.table = "events.timer_base", .value = 1},   {.table = "council.interval", .value = 1}};
        for (std::size_t k = 0; k < 5; ++k) {
            busy.hurry.push_back({.table = "events.chance_scale", .place = 2 * k, .value = 1000});
            busy.hurry.push_back({.table = "events.star_kind_turn", .place = k, .value = 0});
        }
        // With the repairs: without them the original's own endless loops can stop such a game.
        app::Session session = test::mod_session(shipped(), every_switch());
        busy.options = session.new_game_rule_options;
        busy.game = test::full_game(session, 3);
        out.push_back(made(std::move(busy)));
        return out;
    }();
    return cases;
}

// Goes on with the late games under the changed number.
void play_on(const Change& change, const std::vector<Case>& cases, Tally& tally) {
    bool felt = false;
    for (std::size_t k = 0; k < cases.size(); ++k) {
        INFO("game " << k);
        const Case& c = cases[k];
        if (!c.is_for(change.table)) {
            continue;
        }
        std::vector<Change> changes = c.hurry;
        changes.push_back(change);
        const Tables tables = with_changes(changes);
        if (!tables) {
            ++tally.refused;
            continue;
        }
        felt = outcome(c.game, rules_with(tables, c.options), c.turns, tally) != c.after || felt;
    }
    tally.felt[change.table] += felt ? 1 : 0;
}

// The busy game with other draws, so that other events happen to others: one of forty for each change.
void play_other_draws(const Change& change, std::uint32_t k, Tally& tally) {
    constexpr std::uint32_t kDraws = 40;
    static std::map<std::uint32_t, Case> games;
    if (!late_games().back().is_for(change.table)) {
        return;
    }
    const std::uint32_t seed = k % kDraws;
    if (!games.contains(seed)) {
        Case c = late_games().back();
        c.game.header.rng_seed = 90'000 + seed;
        games[seed] = made(std::move(c));
    }
    INFO("other draws " << seed);
    play_on(change, {games.at(seed)}, tally);
}

// A battle at the invaders' star with the ships of the third late game, by AUTO: with the first bytes of its end state.
std::string home_battle(const app::PlayRules& rules) {
    const save::SaveFile& game = late_games().at(2).game;
    const auto state = save::to_turn_state(game, "game");
    REQUIRE(state.has_value());
    sim::EconomyState tables;
    tables.players = state->players;
    tables.ships = state->ships;
    tables.leaders = state->leaders;
    tables.stars = state->stars;
    tables.planets = state->planets;
    tables.colonies = state->colonies;
    tables.num_players = state->num_players;
    tables.num_ships = state->num_ships;
    tables.num_colonies = state->num_colonies;
    tables.difficulty = state->difficulty;
    tables.rng.set_seed(4711);
    const int star = state->num_stars;
    sim::BattleFight fight;
    fight.attacker = 0;
    fight.defender = sim::kLayout8.code(sim::SpecialOwner::invaders);
    fight.star = star;
    fight.colony = -1;
    fight.fa = {0, 1, 2, 3, 4, 5};
    for (const int ship : fight.fa) {
        tables.ships.w16(ship, 0x65, star);
    }
    sim::TacticalCampaign campaign;
    campaign.combat = &rules.combat;
    campaign.tactical = &rules.tactical;
    campaign.design = &rules.design;
    campaign.setup = &rules.tactical_setup;
    campaign.num_stars = star;
    campaign.num_players = state->num_players;
    campaign.home_ships = {2, 2, 1, 1, 1};
    campaign.options = rules.battle;
    sim::TacticalSetup setup = sim::tactical_setup(tables, fight, campaign, sim::TacticalCampaignEnv{});
    std::string out = setup.unsupported + " " + std::to_string(setup.result);
    if (setup.screen && setup.result == 0 && setup.unsupported.empty()) {
        sim::TacticalBattle battle(setup.state, rules.combat, rules.tactical, {}, rules.battle);
        out += " " + std::to_string(battle.play(1000).result) + " " + std::string{battle.unsupported()};
    }
    const auto bytes = setup.state.combat.ships.bytes();
    out.append(bytes.begin(), bytes.end());
    return out + " " + std::to_string(setup.state.combat.rng.seed());
}

// Begins a game with these tables and plays two turns; every second one has every switch.
std::string begun(const Tables& tables, std::uint32_t seed, Tally& tally) {
    static const std::vector<std::string> all = test::mod_session(shipped(), every_switch()).new_game_rule_options;
    app::Session session = test::mod_session(tables, {});
    if (seed % 2 == 1) {
        session.new_game_rule_options = all;
    }
    sim::NewGameSettings s;
    s.players = static_cast<std::uint8_t>(2 + seed % 7);
    s.galaxy_size = static_cast<std::uint8_t>(seed % 4);
    s.galaxy_age = static_cast<std::uint8_t>(seed % 3);
    s.tech_level = static_cast<std::uint8_t>(seed / 4 % 3);
    s.difficulty = static_cast<std::uint8_t>(seed % 5);
    s.tactical_combat = seed % 4 < 2;
    auto game = test::begin_game(session, s, seed);
    if (!game) {
        ++tally.refused;
        return "refused";
    }
    return outcome(std::move(*game), *app::play_rules(session), 2, tally);
}
// The same with one changed number, next to the shipped ones.
void begin(const Change& change, std::uint32_t k, Tally& tally) {
    constexpr std::uint32_t kGames = 24;
    static std::map<std::uint32_t, std::string> as_shipped;
    const std::uint32_t seed = k * 7 % kGames;
    if (!as_shipped.contains(seed)) {
        Tally none;
        as_shipped[seed] = begun(shipped(), seed, none);
    }
    INFO("new game " << seed);
    tally.felt[change.table] += begun(with_changes({change}), seed, tally) != as_shipped[seed] ? 1 : 0;
}

}  // namespace

// What the readers must not take, each alone: a number something is divided by.
TEST_CASE("mods: a number that something is divided by is never 0", "[mods][rules]") {
    const auto refused = [](const std::string& table, std::size_t place) {
        const std::vector<Change> to_0{{.table = table, .place = place, .value = 0}};
        return test::shipped_limits().at(table).lowest > 0 || with_changes(to_0) == nullptr;
    };
    for (std::size_t skill = 0; skill < sim::kLeaderSkillCount; ++skill) {
        INFO(skill);
        CHECK(refused("leaders.skill", skill * 6 + 3));
    }
    for (const char* one :
         {"council.vote_divisor", "council.need_div", "events.pirate_div", "events.cash_div", "events.damage_div",
          "events.slot_period", "turn.invader_period", "turn.invader_lucky_divisor", "leaders.range_divisor",
          "leaders.hero_divisor", "newgame.freighter_step", "newgame.colony_pop_divisor", "newgame.banners"}) {
        INFO(one);
        CHECK(refused(one, 0));
    }
}

// The number of a government in the picks that the hard levels change (found by the hidden test below: the turn could
// not go on).
TEST_CASE("mods: a race gets only a government that there is", "[mods][rules]") {
    const std::vector<std::int32_t>& picks = test::shipped_rules().numbers->tables.at("newgame.race_custom").values;
    // The first pair of a group is behind its count; the first group that changes pick 0 there.
    std::size_t place = 0;
    while (picks[place] < 1 || picks[place + 1] != 0) {
        place += 17;
        REQUIRE(place < picks.size());
    }
    for (const auto& [value, fine] : {std::pair{0, true}, {7, true}, {8, false}, {-1, false}, {127, false}}) {
        INFO(value);
        CHECK((with_changes({{.table = "newgame.race_custom", .place = place + 2, .value = value}}) != nullptr) ==
              fine);
    }
}

// Fewer stars or another size of the map: the game opens again, also with more stars and a wide shape (#1619).
TEST_CASE("mods: another size of the galaxy makes a game that can be opened again", "[mods][rules][save]") {
    constexpr std::size_t kColumns = 6, kStars = 0, kWidth = 3, kHeight = 4, kScale = 5;
    const auto size = [](std::size_t row, std::size_t column, std::int32_t value) {
        return Change{.table = "galaxy.size", .place = row * kColumns + column, .value = value};
    };
    struct Game {
        Change change{};
        std::uint8_t size = 0;
        std::vector<std::string> options{};
    };
    const std::vector<Game> games{{size(2, kStars, 40), 2, {"opt.galaxy.half_more_stars"}},
                                  {size(3, kScale, 25), 3, {}},
                                  {size(3, kStars, 40), 3, {"opt.galaxy.shape_21_9"}},
                                  {size(3, kStars, 45), 3, {"opt.galaxy.half_more_stars", "opt.galaxy.shape_32_9"}},
                                  {size(1, kWidth, 900), 1, {}},
                                  {size(3, kStars, 60), 3, {"opt.galaxy.triple_stars", "opt.galaxy.shape_16_9"}},
                                  {size(3, kStars, 55), 3, {"opt.galaxy.triple_stars", "opt.galaxy.shape_16_9"}}};
    int higher = 0;
    for (const Game& g : games) {
        INFO("place " << g.change.place << " value " << g.change.value);
        const Tables tables = with_changes({g.change});
        REQUIRE(tables != nullptr);
        app::Session session = test::mod_session(tables, g.options);
        std::string why;
        const auto game = test::begin_game(session, {.galaxy_size = g.size, .players = 5}, 158, &why);
        INFO(why);
        REQUIRE(game.has_value());
        CHECK(save::to_game_state(*game, "size").has_value());
        // Saved and opened again. A galaxy above the earlier limits says so in a section of its own (#1683).
        const auto block = save::read_galaxy_block(*game, "size");
        REQUIRE(block.has_value());
        INFO(block->galaxy_width << " x " << block->galaxy_height << " at " << block->whole_galaxy_scale);
        auto kept = save::from_original_save(*game, std::nullopt, save::kOriginNewGame, "", "size");
        REQUIRE(kept.has_value());
        CHECK(kept->map_size.has_value() == (block->galaxy_height > 2160));
        higher += kept->map_size.has_value() ? 1 : 0;
        const auto bytes = save::serialize_remake_save(*kept, "size");
        REQUIRE(bytes.has_value());
        const auto read = save::parse_remake_save(*bytes, "size");
        REQUIRE(read.has_value());
        CHECK(*read == *kept);
        const auto again = save::to_game_save(*read, "size");
        REQUIRE(again.has_value());
        CHECK(*save::serialize_save(*again, "size") == *save::serialize_save(*game, "size"));
        if (!kept->map_size) {
            continue;
        }
        // A program that does not know the section calls it one of a newer program, and a wrong number is refused.
        auto other = *bytes;
        const std::string tag = "SIZE";
        const auto at = std::search(other.begin(), other.end(), tag.begin(), tag.end());
        REQUIRE(at != other.end());
        *(at + 3) = 'X';
        const auto unknown = save::parse_remake_save(other, "size", save::RemakeReadOptions{.check_integrity = false});
        REQUIRE_FALSE(unknown.has_value());
        CHECK(unknown.error().code == save::RemakeErrorCode::unknown_section);
        ++kept->map_size->height;
        const auto wrong = save::to_game_save(*kept, "size");
        REQUIRE_FALSE(wrong.has_value());
        CHECK(wrong.error().message.find("section SIZE says") != std::string::npos);
    }
    CHECK(higher == 2);
    // What no save could hold is told to the author at once.
    CHECK(with_changes({size(3, kWidth, 1519)}) == nullptr);
    CHECK(with_changes({size(3, kHeight, 1201)}) == nullptr);
    CHECK(with_changes({size(3, kScale, 31)}) == nullptr);
    CHECK(with_changes({size(0, kScale, 9)}) == nullptr);
    // Fewer stars on the largest map, three times as many and the widest shape: too wide, so no game begins. (Stars so
    // far apart are only in reach of each other with a longer join.)
    app::Session wide = test::mod_session(
        with_changes({size(3, kStars, 45), Change{.table = "galaxy.lane_join_parsecs", .place = 0, .value = 20}}),
        {"opt.galaxy.triple_stars", "opt.galaxy.shape_32_9"});
    std::string why;
    CHECK_FALSE(test::begin_game(wide, {.galaxy_size = 3, .players = 5}, 158, &why).has_value());
    INFO(why);
    CHECK(why.find("galaxy.size") != std::string::npos);
}

// Numbers that would leave their 16 or 32 bits, or draw from a range that is none (#1468).
TEST_CASE("mods: damage has a range, and no product of the council or the score leaves 32 bits", "[mods][rules]") {
    constexpr std::size_t kColumns = 5, kWeapon = 4, kLeast = kWeapon * kColumns + 3, kMost = kLeast + 1;
    const std::vector<std::int32_t>& weapons = test::shipped_rules().numbers->tables.at("combat.weapons").values;
    const auto takes = [](std::size_t place, std::int32_t value) {
        return with_changes({{.table = "combat.weapons", .place = place, .value = value}}) != nullptr;
    };
    CHECK(takes(kLeast, weapons[kMost]));
    CHECK_FALSE(takes(kLeast, weapons[kMost] + 1));
    CHECK_FALSE(takes(kLeast, -1));
    CHECK(takes(kMost, 30000));
    CHECK_FALSE(takes(kMost, 30001));
    constexpr std::int64_t kWord = 32768, kLargest = 2147483647;
    for (const char* factor : {"council.word_weight", "council.scale_mul", "council.need_mul", "endgame.pick_unit"}) {
        INFO(factor);
        const sim::RuleLimit& limit = test::shipped_limits().at(factor);
        CHECK(std::max<std::int64_t>(limit.highest, -std::int64_t{limit.lowest}) * kWord < kLargest - 100'000);
    }
}

// What stood in the code as well, so that a mod made the program disagree with itself (#1520): the experience of the
// leaders' levels and the discount of a famous one, and what a building 11 that is given up pays.
TEST_CASE("mods: the economy and the leaders go by the same numbers", "[mods][rules]") {
    const Tables tables = with_changes({{.table = "leaders.hero_value_a", .value = 700},
                                        {.table = "leaders.hero_value_b", .value = 1100},
                                        {.table = "leaders.hero_divisor", .value = 7},
                                        {.table = "leaders.level_start", .place = 1, .value = 20},
                                        {.table = "leaders.level_start", .place = 2, .value = 40},
                                        {.table = "economy.building_cost", .place = 11, .value = 30},
                                        {.table = "leaders.cost_scale", .value = 25}});
    REQUIRE(tables != nullptr);
    CHECK(tables->economy.base_refund() == 15);
    CHECK(shipped()->economy.base_refund() == 100);
    auto state = save::to_turn_state(late_games().front().game, "game");
    REQUIRE(state.has_value());
    // The game's leaders have no hire value of their own, and a price of nothing would agree with every factor.
    for (int leader = 0; leader < 4 * state->num_players; ++leader) {
        state->leaders.w16(leader, 0x32, 100);
    }
    sim::EconomyState economy;
    sim::LeaderState leaders;
    economy.players = leaders.players = state->players;
    economy.leaders = leaders.leaders = state->leaders;
    economy.ships = leaders.ships = state->ships;
    economy.stars = leaders.stars = state->stars;
    economy.num_players = leaders.num_players = state->num_players;
    int differ = 0;
    for (const Tables& t : {shipped(), tables}) {
        const sim::Economy one(economy, t->economy);
        const sim::Leaders other(leaders, t->leaders);
        for (int player = 0; player < state->num_players; ++player) {
            CHECK(one.famous_bonus(player) == other.famous_bonus(player));
            differ +=
                one.famous_bonus(player) != sim::Economy(economy, shipped()->economy).famous_bonus(player) ? 1 : 0;
            for (int leader = 0; leader < 4 * state->num_players; ++leader) {
                INFO("leader " << leader);
                CHECK(one.officer_level(leader) == other.officer_level(leader));
                CHECK(one.officer_cost(player, leader) == other.officer_cost(player, leader));
            }
        }
    }
    CHECK(differ > 0);
}

// Numbers the hidden tests below found: a battle whose estimate of missiles shot down was divided by 0, and one that
// never ended because missiles had become torpedoes.
TEST_CASE("mods: a battle goes on when no shot at a missile counts", "[mods][turn]") {
    const std::vector<Case> one{late_games().front()};
    Tally tally;
    for (const Change& change : {Change{.table = "combat.crew", .place = 1, .value = 30000},
                                 Change{.table = "combat.range_damage", .place = 2, .value = -200}}) {
        INFO(words(change));
        play_on(change, one, tally);
    }
    for (std::size_t weapon = 14; weapon < 32; ++weapon) {
        const Change change{.table = "combat.weapons", .place = weapon * 5, .value = 2};
        INFO(words(change));
        play_on(change, one, tally);
    }
    CHECK(tally.played == 20);
}

TEST_CASE("weapon mods: battle turns end with each new number alone and with numbers combined",
          "[mods][.weapon-mod-stress]") {
    std::vector<Change> bounds;
    for (const auto& entry : battle_rule_defaults::rows) {
        const auto limit = test::shipped_limits().at(std::string{entry.name});
        for (std::size_t c = 0; c < entry.values.size(); ++c) {
            if (entry.name == battle_rule_defaults::fighter_shots.name && c == 0) {
                continue;  // boarding shuttles have exactly one attempt
            }
            for (const auto value : {limit.lowest, limit.highest}) {
                if (value != entry.values[c]) {
                    bounds.push_back({.table = std::string{entry.name}, .place = c, .value = value});
                }
            }
        }
    }
    // The second late game uses calculated combat; the first has tactical combat with real fleet attacks.
    const auto run = [](const std::vector<Change>& changes) {
        const Tables tables = with_changes(changes);
        REQUIRE(tables);
        Tally tally;
        for (std::size_t i = 0; i < 2; ++i) {
            const Case& c = late_games()[i];
            INFO("late game " << i);
            (void)outcome(c.game, rules_with(tables, c.options), 1, tally);
        }
        INFO(summary(tally));
        CHECK(tally.played == 2);
        CHECK(tally.stopped == 0);
    };
    for (const auto& change : bounds) {
        INFO(words(change));
        run({change});
    }
    std::mt19937 rng(Catch::getSeed());
    for (int i = 0; i < 32; ++i) {
        CAPTURE(i);
        std::vector<Change> changes;
        std::string description;
        for (int j = 0; j < 20; ++j) {
            Change change = bounds[static_cast<std::size_t>(rng()) % bounds.size()];
            const auto limit = test::shipped_limits().at(change.table);
            change.value = std::uniform_int_distribution<std::int32_t>(limit.lowest, limit.highest)(rng);
            description += words(change) + "\n";
            changes.push_back(std::move(change));
        }
        INFO(description);
        run(changes);
    }
}

TEST_CASE("weapon mods: a saved ship's rack choice loads the modded shots into battle", "[mods][weapon-mods]") {
    const Tables tables = with_changes({{.table = "design.rack_shots", .place = 1, .value = 17},
                                        {.table = "design.rack_space", .place = 1, .value = 60}});
    REQUIRE(tables);
    const auto state = save::to_turn_state(late_games().front().game, "rack test");
    REQUIRE(state);
    sim::EconomyState fleets;
    fleets.players = state->players;
    fleets.ships = state->ships;
    fleets.leaders = state->leaders;
    fleets.num_players = state->num_players;
    fleets.num_ships = state->num_ships;
    constexpr int kFirstWeapon = 0x1C;
    fleets.ships.w16(0, kFirstWeapon, 14);
    fleets.ships.w16(0, kFirstWeapon + 5, 0);
    fleets.ships.w8(0, kFirstWeapon + 7, 5);
    sim::TacticalCampaign campaign;
    campaign.combat = &tables->combat;
    campaign.tactical = &tables->tactical;
    campaign.design = &tables->design;
    campaign.setup = &tables->tactical_setup;
    campaign.num_players = state->num_players;
    const sim::RecordTable armed = sim::campaign_ship_record(fleets, 0, campaign);
    const int ammo = sim::sf::weapon(0, sim::sf::w_ammo);
    CHECK(armed.i16(0, ammo) == 17);
    CHECK(armed.i16(0, sim::sf::weapon_unit_hp) == 6);
    campaign.design = &test::shipped_rules().design;
    CHECK(sim::campaign_ship_record(fleets, 0, campaign).i16(0, ammo) == 5);
    CHECK(fleets.ships.u8(0, kFirstWeapon + 7) == 5);
}

// A third of the tables and one number of each, others with each --rng-seed. The hidden test below takes all.
TEST_CASE("mods: some numbers alone at their limits", "[mods][turn]") {
    std::map<std::string, std::vector<Change>> by_table;
    for (Change& c : all_changes(false)) {
        by_table[c.table].push_back(std::move(c));
    }
    Tally tally;
    std::vector<Case> one{late_games().at(Catch::getSeed() % 3)};
    one.front().turns = 1;
    std::uint32_t n = Catch::getSeed();
    for (const auto& [table, changes] : by_table) {
        if (++n % 3 == 0) {
            const Change& change = changes[n / 3 % changes.size()];
            INFO(words(change));
            play_on(change, one, tally);
        }
    }
    INFO(summary(tally));
    CHECK(tally.played > 60);
}

// --rng-seed N: the changes N * 100 to N * 100 + 99, each in the late games and in a new one.
TEST_CASE("mods: every number alone at its limits", "[.each-number]") {
    const std::vector<Change> changes = all_changes(true);
    Tally tally;
    const std::size_t first = std::size_t{Catch::getSeed()} * 100;
    for (std::size_t k = first; k < std::min(changes.size(), first + 100); ++k) {
        INFO(words(changes[k]));
        if (!with_changes({changes[k]})) {
            ++tally.refused;
            continue;
        }
        play_on(changes[k], late_games(), tally);
        play_other_draws(changes[k], static_cast<std::uint32_t>(k), tally);
        begin(changes[k], static_cast<std::uint32_t>(k), tally);
        if (changes[k].table.starts_with("combat.") || changes[k].table.starts_with("design.")) {
            static const std::string shipped_one = home_battle(rules_with(shipped(), late_games().at(2).options));
            const std::string now = home_battle(rules_with(with_changes({changes[k]}), late_games().at(2).options));
            tally.felt[changes[k].table] += now != shipped_one ? 1 : 0;
        }
    }
    std::string felt;
    for (const auto& [table, count] : tally.felt) {
        felt += "\nfelt " + table + " " + std::to_string(count);
    }
    WARN(changes.size() << " changes, " << summary(tally) << felt);
}

// The same in games somebody has played, for what the made-up ones do not have (spies, landings, long wars): the saves
// SAVE_*.GAM of the original in MOO2_SAVE_DIR, three of them for each change, two turns.
TEST_CASE("mods: every number alone at its limits in the player's own games", "[.each-number-saves]") {
    const std::string dir = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    static std::map<std::size_t, std::string> as_shipped;
    std::vector<save::SaveFile> games;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() == ".GAM") {
            if (auto read = save::load_save_with_sidecar(entry.path())) {
                games.push_back(std::move(read->save));
            }
        }
    }
    REQUIRE(games.size() > 3);
    const std::vector<Change> changes = all_changes(true);
    const std::vector<std::string> all = test::mod_session(shipped(), every_switch()).new_game_rule_options;
    Tally tally;
    const std::size_t first = std::size_t{Catch::getSeed()} * 100;
    for (std::size_t k = first; k < std::min(changes.size(), first + 100); ++k) {
        INFO(words(changes[k]));
        const Tables tables = with_changes({changes[k]});
        if (!tables) {
            ++tally.refused;
            continue;
        }
        bool felt = false;
        for (const std::size_t which : {k, k * 7 + 3, k * 13 + 5}) {
            const std::size_t g = which % games.size();
            INFO("save " << g);
            const std::vector<std::string> options = g % 2 == 0 ? all : std::vector<std::string>{};
            if (!as_shipped.contains(g)) {
                Tally none;
                as_shipped[g] = outcome(games[g], rules_with(shipped(), options), 2, none);
            }
            felt = outcome(games[g], rules_with(tables, options), 2, tally) != as_shipped[g] || felt;
        }
        tally.felt[changes[k].table] += felt ? 1 : 0;
    }
    std::string felt;
    for (const auto& [table, count] : tally.felt) {
        felt += "\nfelt " + table + " " + std::to_string(count);
    }
    WARN(changes.size() << " changes, " << summary(tally) << felt);
}

// Numbers that harm only together: one to fifty at random in the late games. --rng-seed N: 100 mods from N * 100 on,
// each in one of them and in a new game.
TEST_CASE("mods: many numbers at once in a late game", "[.random-late]") {
    Tally tally;
    for (std::uint32_t k = 0; k < 100; ++k) {
        const std::uint32_t seed = Catch::getSeed() * 100 + k;
        std::mt19937 rng(seed);
        const RuleFile numbers = test::random_numbers(rng);
        std::string text = "mod " + std::to_string(seed) + ":";
        for (const std::string& line : rule_change_lines(*test::shipped_rules().numbers, numbers)) {
            text += " [" + line + "]";
        }
        INFO(text);
        auto read = content::game_rules_of(numbers);
        if (!read) {
            ++tally.refused;
            continue;
        }
        const Tables tables = std::make_shared<const content::GameRules>(std::move(*read));
        const Case& c = late_games().at(k % 5);
        (void)outcome(c.game, rules_with(tables, c.options), c.turns, tally);
        (void)begun(tables, seed, tally);
    }
    WARN(summary(tally));
}
