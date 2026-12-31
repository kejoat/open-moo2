// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the author of a campaign lets research do (#2502), with the rules of the game on new games from made-up names:
// technologies that are locked and freed again, a highest cost, no endless levels, technologies that are taken away, a
// race that cannot choose, what comes along, and whole games with locks that come and go.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/campaign/research.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/sim/tech_tree.hpp"

using namespace openmoo2;
using campaign::ResearchLimits;
using campaign::same_number;
using Order = sim::CampaignOrderKind;

namespace {

constexpr int kField = 0xC4, kTech = 0x117, kLevels = 0x1D1, kTarget = 0x321, kTargetApp = 0x322, kRandom = 0x8B4,
              kDone = 0x59D;
constexpr int kOffered = 1, kKnown = 3, kOpen = 2, kFinished = 3;

const sim::TurnRules& all_rules() {
    static const sim::TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto rules = sim::TurnRules::from_rule_file(*file);
        REQUIRE(rules.has_value());
        // On in the Remake by default, and campaigns exist only there: a lucky event can finish the research of an
        // empire that has chosen no field, and in the original that never ends (R140).
        rules->events.fix_no_research_field = true;
        rules->research.fix_chain_self_loop = true;
        return *rules;
    }();
    return r;
}
const sim::ResearchRules& research() {
    return all_rules().research;
}
const std::array<std::int32_t, 4>& apps_of(int field) {
    return research().field_apps[static_cast<std::size_t>(field)];
}
int field_of(int technology) {
    return research().app_field[static_cast<std::size_t>(technology)];
}
int next_of(int field) {
    return research().field_next[static_cast<std::size_t>(field)];
}

// A new map; the human is empire 0.
struct NewMap {
    std::unique_ptr<sim::TurnState> game;
    sim::Mission mission{};
    sim::MissionState state{};
    sim::MissionStep step{};

    explicit NewMap(std::uint32_t seed = 1207, std::uint8_t players = 3, std::uint8_t tech_level = 1) {
        sim::NewGameSettings s;
        s.players = players;
        s.tech_level = tech_level;
        auto built = save::build_new_game_save(test::make_input(s, seed, test::plain_picks()), "research");
        REQUIRE(built.has_value());
        auto read = save::to_turn_state(*built, "research");
        REQUIRE(read.has_value());
        game = std::make_unique<sim::TurnState>(std::move(*read));
        game->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
        game->colony_ship_name = "Settler";
        game->transport_name = "Troops";
    }
    [[nodiscard]] int tech(int t, int who = 0) const { return game->players.u8(who, kTech + t); }
    [[nodiscard]] int field(int f, int who = 0) const { return game->players.u8(who, kField + f); }
    std::string order(const sim::CampaignOrder& o) {
        return sim::carry_out_order(*game, mission, state, o, step, &all_rules());
    }
    void lock(int technology, bool locked, int who = -1) {
        const std::string why =
            order({.kind = Order::lock_technology, .who = who, .number = technology, .hold = locked});
        INFO(why);
        REQUIRE(why.empty());
    }
    void limit(const ResearchLimits& limits) {
        campaign::limit_research(*game, all_rules(), mission, state, limits, campaign::Level::normal, step);
    }
    // The technologies on offer to the human now.
    [[nodiscard]] std::vector<int> offers() const {
        sim::ResearchState rs;
        rs.players = game->players;
        rs.num_players = game->num_players;
        rs.options = game->options;
        const auto choices = sim::Research(rs, research()).human_choices(0);
        REQUIRE(choices.has_value());
        std::vector<int> out;
        for (const auto& c : *choices) {
            out.insert(out.end(), c.apps.begin(), c.apps.end());
        }
        return out;
    }
    [[nodiscard]] bool may_get(int technology, int who) const {
        sim::ResearchState rs;
        rs.players = game->players;
        rs.num_players = game->num_players;
        rs.options = game->options;
        return sim::Research(rs, research()).may_get(who, technology);
    }
    [[nodiscard]] bool needs_choice() const {
        sim::ResearchState rs;
        rs.players = game->players;
        rs.num_players = game->num_players;
        return sim::research_needs_choice(rs, 0);
    }
    void turn() {
        const sim::TurnReport report = sim::run_turn(*game, all_rules());
        INFO(report.error);
        REQUIRE(report.ok);
        game->effects.clear();
        game->notes.clear();
    }
};

bool has(const std::vector<int>& list, int n) {
    return std::ranges::find(list, n) != list.end();
}

// The first open field with at least `least` technologies on offer to the human.
int open_field(const NewMap& map, std::ptrdiff_t least) {
    for (int f = 1; f < sim::kUnreachableField; ++f) {
        const auto count = std::ranges::count_if(apps_of(f), [&](int t) { return t > 0 && map.tech(t) == kOffered; });
        if (map.field(f) == kOpen && count >= least) {
            return f;
        }
    }
    FAIL("no open field with " << least << " technologies");
}

// How the tree shows a technology to the human.
sim::TreeAppState shown(const NewMap& map, int technology) {
    sim::ResearchState rs;
    rs.players = map.game->players;
    rs.num_players = map.game->num_players;
    rs.options = map.game->options;
    for (const auto& branch : sim::tech_tree(research(), &rs, 0)) {
        for (const sim::TreeStep& step : branch) {
            for (const sim::TreeApp& app : step.apps) {
                if (app.app == technology) {
                    return app.state;
                }
            }
        }
    }
    FAIL("technology " << technology << " is not in the tree");
}

// Every branch of the empire: finished fields and those that locks hold shut, then the open one, or none is left.
void check_branches(const NewMap& map, int who) {
    for (const int start : research().column_chain_start) {
        int f = start;
        const auto shut = [&](int field) {
            return std::ranges::none_of(apps_of(field), [&](int t) { return t > 0 && map.tech(t, who) == kOffered; });
        };
        while (f < sim::kFirstRepeatField && (map.field(f, who) == kFinished || shut(f))) {
            INFO("empire " << who << " field " << f << " state " << map.field(f, who));
            REQUIRE(map.field(f, who) != kOpen);  // nothing is offered in an open field: research would stop here
            f = next_of(f);
        }
        INFO("empire " << who << " field " << f << " state " << map.field(f, who));
        const bool levels =
            f < sim::kFirstRepeatField || !sim::technology_locked(map.game->players, who, apps_of(f)[0]);
        REQUIRE((map.field(f, who) == kOpen) == levels);
    }
}

}  // namespace

TEST_CASE("campaign research: a map whose author says nothing is the same byte for byte (#2502)",
          "[save][campaign][research]") {
    NewMap map, plain;
    map.limit({});
    campaign::set_knowledge(*map.game, all_rules(), map.mission, map.state, {}, map.step);
    CHECK_FALSE(map.step.game_changed);
    CHECK(map.game->players.marks().empty());
    ResearchLimits as_ever;
    as_ever.endless = true;
    as_ever.locked = std::vector<int>{};
    map.limit(as_ever);
    CHECK(map.game->players.marks().empty());
    for (int turn = 0; turn < 10; ++turn) {
        map.turn();
        plain.turn();
    }
    CHECK(map.game->players.bytes() == plain.game->players.bytes());
    CHECK(map.game->rng.seed() == plain.game->rng.seed());
}

TEST_CASE("campaign research: a locked technology is not on offer and comes from nobody, until it is free (#2502)",
          "[save][campaign][research]") {
    NewMap map;
    const int f = open_field(map, 2);
    const int locked = *std::ranges::find_if(apps_of(f), [&](int t) { return t > 0 && map.tech(t) == kOffered; });
    REQUIRE(has(map.offers(), locked));
    const auto before = map.game->players.bytes();
    const std::uint32_t draws = map.game->rng.seed();
    // The running project is given up, its points stay.
    map.game->players.w8(0, kTarget, f);
    map.game->players.w8(0, kTargetApp, locked);
    map.game->players.w32(0, 0x1EB, 33);
    map.lock(locked, true);
    CHECK(map.game->players.u8(0, kTarget) == 0);
    CHECK(map.game->players.u8(0, kTargetApp) == 0);
    CHECK(map.game->players.u32(0, 0x1EB) == 33);
    CHECK(map.game->rng.seed() == draws);
    CHECK_FALSE(has(map.offers(), locked));
    CHECK(map.field(f) == kOpen);  // the others of the field are still there
    for (int who = 0; who < 3; ++who) {
        CHECK(sim::technology_locked(map.game->players, who, locked));
        CHECK_FALSE(map.may_get(locked, who));
    }
    // For one empire only it is free again.
    map.lock(locked, false, 1);
    CHECK(map.may_get(locked, 1));
    CHECK_FALSE(map.may_get(locked, 0));
    map.lock(locked, false);
    CHECK(has(map.offers(), locked));
    CHECK(map.may_get(locked, 0));
    // Everything is as it was, but for the project and what tells a computer player to look again.
    auto after = map.game->players.bytes();
    map.game->players.w32(0, 0x1EB, 0);
    for (int who = 0; who < 3; ++who) {
        map.game->players.w8(who, 0x323, 0);
    }
    after = map.game->players.bytes();
    CHECK(after == before);
    // Who knows it keeps it, but gives it to nobody.
    REQUIRE(map.order({.kind = Order::give_technology, .who = 1, .number = locked}).empty());
    map.lock(locked, true);
    CHECK(map.tech(locked, 1) == kKnown);
    CHECK_FALSE(map.may_get(locked, 0));
}

TEST_CASE("campaign research: a field that locks hold shut is passed over and opens again (#2502)",
          "[save][campaign][research]") {
    NewMap map;
    const int f = open_field(map, 1), behind = next_of(f);
    REQUIRE(behind < sim::kFirstRepeatField);
    std::vector<int> held;
    for (const int t : apps_of(f)) {
        if (t > 0 && map.tech(t) != kKnown) {
            map.lock(t, true);
            held.push_back(t);
        }
    }
    CHECK(map.field(f) != kOpen);
    CHECK(map.field(f) != kFinished);  // nobody has finished it: parts get no cheaper by a lock
    CHECK(map.field(behind) == kOpen);
    check_branches(map, 0);
    // One of them is free: the field is open again, also with the next one on its way.
    map.lock(held.front(), false);
    CHECK(map.field(f) == kOpen);
    CHECK(map.field(behind) == kOpen);
    std::vector<int> here;
    for (const int t : map.offers()) {
        if (t > 0 && field_of(t) == f) {
            here.push_back(t);
        }
    }
    CHECK(here == std::vector<int>{held.front()});
    // It is known: the branch goes on where it was, and nothing that was open closes.
    REQUIRE(map.order({.kind = Order::give_technology, .who = 0, .number = held.front()}).empty());
    CHECK(map.field(f) != kOpen);
    CHECK(map.field(behind) == kOpen);
    check_branches(map, 0);
}

TEST_CASE("campaign research: a technology that is freed late opens its finished field for itself alone (#2502)",
          "[save][campaign][research]") {
    NewMap map;
    const int f = open_field(map, 3);
    std::vector<int> offered;
    std::ranges::copy_if(apps_of(f), std::back_inserter(offered),
                         [&](int t) { return t > 0 && map.tech(t) == kOffered; });
    map.lock(offered[0], true);
    // The player has researched another one of the field, as a race that chooses does, and the next field is open.
    campaign::Bring bring;
    bring.technologies.emplace();
    const campaign::Bag bag{.technologies = {offered[1]}, .fields = {f}};
    (void)campaign::bring_along(*map.game, all_rules(), map.mission, map.state, bag, bring, campaign::Level::normal,
                                map.step);
    REQUIRE(map.field(f) == kFinished);
    REQUIRE(map.tech(offered[1]) == kKnown);
    const int behind = next_of(f);
    CHECK(map.field(behind) == kOpen);
    map.lock(offered[0], false);
    CHECK(map.field(f) == kOpen);
    const std::vector<int> now = map.offers();
    CHECK(has(now, offered[0]));
    CHECK_FALSE(has(now, offered[2]));  // what was passed over stays passed over
    CHECK(shown(map, offered[0]) == sim::TreeAppState::open);
    CHECK(shown(map, offered[1]) == sim::TreeAppState::known);
    CHECK(shown(map, offered[2]) == sim::TreeAppState::passed_over);  // and the tree says so, not "never"
    REQUIRE(map.order({.kind = Order::give_technology, .who = 0, .number = offered[0]}).empty());
    CHECK(map.field(f) == kFinished);
    CHECK(map.field(behind) == kOpen);
    check_branches(map, 0);
}

TEST_CASE("campaign research: only up to a cost, and nothing is asked when nothing is left (#2502)",
          "[save][campaign][research]") {
    for (const std::int64_t limit : {std::int64_t{0}, std::int64_t{249}, std::int64_t{250}, std::int64_t{100'000}}) {
        CAPTURE(limit);
        NewMap map;
        ResearchLimits limits;
        limits.max_cost = same_number(limit);
        map.limit(limits);
        CHECK(map.step.journal.size() == 1);  // one line, however many it locks
        for (int t = 1; t < sim::kResearchApps; ++t) {
            const auto cost = campaign::technology_cost(research(), t);
            INFO("technology " << t << " costs " << cost.value_or(-1));
            CHECK(sim::technology_locked(map.game->players, 0, t) ==
                  (cost && *cost > limit && !sim::start_technology(t)));
        }
        check_branches(map, 0);
        for (const int t : map.offers()) {
            CHECK((t == 0 || campaign::technology_cost(research(), t).value_or(0) <= limit));
        }
    }
    // Everything up to the limit is known: no window asks, and the turns go on; the computer's people do something
    // else.
    NewMap map;
    ResearchLimits limits;
    limits.max_cost = same_number(80);
    map.limit(limits);
    for (int who = 0; who < 3; ++who) {
        for (int t = 1; t < sim::kResearchApps; ++t) {
            if (campaign::technology_cost(research(), t).value_or(1000) <= 80 && map.may_get(t, who)) {
                REQUIRE(map.order({.kind = Order::give_technology, .who = who, .number = t}).empty());
            }
        }
    }
    CHECK(map.offers().empty());
    CHECK_FALSE(map.needs_choice());
    for (int turn = 0; turn < 15; ++turn) {
        map.turn();
    }
    for (int who = 1; who < 3; ++who) {
        CHECK(map.game->players.u8(who, kTarget) == 0);
        CHECK(map.game->players.u8(who, kDone) == 1);
        check_branches(map, who);
    }
    // Something is free again: the computer players take it.
    const int f = 11;
    const int freed = apps_of(f)[0];
    map.lock(freed, false);
    CHECK(map.needs_choice());
    CHECK(has(map.offers(), freed));
    map.turn();
    CHECK(map.game->players.u8(1, kTargetApp) == freed);
}

TEST_CASE("campaign research: without endless levels a branch ends with its last field (#2502)",
          "[save][campaign][research]") {
    for (const bool endless : {true, false}) {
        CAPTURE(endless);
        NewMap map;
        ResearchLimits limits;
        limits.endless = endless;
        map.limit(limits);
        for (int who = 0; who < 3; ++who) {
            for (int t = 1; t < sim::kResearchApps; ++t) {
                if (map.may_get(t, who)) {
                    REQUIRE(map.order({.kind = Order::give_technology, .who = who, .number = t}).empty());
                }
            }
        }
        for (int f = sim::kFirstRepeatField; f < sim::kResearchFields; ++f) {
            CHECK((map.field(f) == kOpen) == endless);
        }
        CHECK(map.needs_choice() == endless);
        for (int turn = 0; turn < 5; ++turn) {
            map.turn();
        }
        CHECK((map.game->players.u8(1, kTarget) >= sim::kFirstRepeatField) == endless);
        CHECK(map.game->players.u8(1, kDone) == 1);  // in both cases everything is known
        // Levels that came along do not come here either.
        campaign::Bring bring;
        bring.technologies.emplace();
        const campaign::Bag bag{.levels = {{sim::kFirstRepeatField, 4}}};
        const campaign::Bag along = campaign::bring_along(*map.game, all_rules(), map.mission, map.state, bag, bring,
                                                          campaign::Level::normal, map.step);
        CHECK(along.levels.empty() != endless);
        CHECK(map.game->players.u8(0, kLevels + sim::kFirstRepeatField) == (endless ? 4 : 0));
    }
}

TEST_CASE("campaign research: an empire does not know a technology any more, and can research it again (#2502)",
          "[save][campaign][research]") {
    NewMap map;
    // One that every average start gives, out of a finished field.
    int taken = 0;
    for (int t = 1; t < sim::kFirstRepeatField && taken == 0; ++t) {
        taken = map.tech(t) == kKnown && field_of(t) > 0 && map.field(field_of(t)) == kFinished ? t : 0;
    }
    REQUIRE(taken > 0);
    const std::uint32_t draws = map.game->rng.seed();
    REQUIRE(map.order({.kind = Order::take_technology, .who = 0, .number = taken}).empty());
    CHECK(map.game->rng.seed() == draws);
    CHECK(map.tech(taken) == kOffered);
    CHECK(map.tech(taken, 1) == kKnown);
    CHECK(map.field(field_of(taken)) == kOpen);
    CHECK(has(map.offers(), taken));
    CHECK(map.may_get(taken, 0));
    check_branches(map, 0);
    REQUIRE(map.order({.kind = Order::give_technology, .who = 0, .number = taken}).empty());
    CHECK(map.field(field_of(taken)) == kFinished);
    check_branches(map, 0);
    // Taken and locked: gone for good, until somebody frees it.
    REQUIRE(map.order({.kind = Order::take_technology, .who = 0, .number = taken}).empty());
    map.lock(taken, true);
    CHECK_FALSE(has(map.offers(), taken));
    map.lock(taken, false);
    CHECK(has(map.offers(), taken));
    map.turn();
    // What nobody can lose is refused, and nothing changes.
    for (const int t : {0x20, 0x91, 0xA6, 0x2A, 0x5C, 0, -1, sim::kResearchApps}) {
        CAPTURE(t);
        const auto before = map.game->players.bytes();
        CHECK_FALSE(map.order({.kind = Order::take_technology, .who = 0, .number = t}).empty());
        CHECK(map.game->players.bytes() == before);
    }
    CHECK_FALSE(map.order({.kind = Order::take_technology, .who = -1, .number = taken}).empty());
    for (int t = 1; t < sim::kResearchApps; ++t) {  // the three are those the rules give without a field
        CHECK(sim::start_technology(t) == (field_of(t) == 0));
    }
}

TEST_CASE("campaign research: what an empire knows and lacks, as the author wrote it (#2502)",
          "[save][campaign][research]") {
    NewMap map;
    const int f = open_field(map, 1);
    const int given = *std::ranges::find_if(apps_of(f), [&](int t) { return t > 0 && map.tech(t) == kOffered; });
    int lacking = 1;
    while (map.tech(lacking, 1) != kKnown || field_of(lacking) <= 0) {
        ++lacking;
    }
    campaign::Map written;
    written.empires.push_back({.id = "you", .human = true, .knows = {given}});
    written.empires.push_back({.id = "rival", .lacks = {lacking}});
    ResearchLimits limits;
    limits.locked = std::vector<int>{given};  // nobody but the player ever gets it
    map.limit(limits);
    campaign::set_knowledge(*map.game, all_rules(), map.mission, map.state, written, map.step);
    CHECK(map.tech(given) == kKnown);
    CHECK_FALSE(map.may_get(given, 1));
    CHECK(map.tech(lacking) == kKnown);
    CHECK(map.tech(lacking, 1) == kOffered);
    CHECK(map.step.refused == 0);
    map.turn();
}

TEST_CASE("campaign research: a technology taken away does not stand beside the one that was drawn (#2696)",
          "[save][campaign][research]") {
    for (const bool draws : {true, false}) {
        CAPTURE(draws);
        NewMap map;
        auto& players = map.game->players;
        REQUIRE(map.field(4) == kOpen);
        players.w8(0, kRandom, draws ? 1 : 0);
        players.w8(0, kTech + 13, kKnown);
        players.w8(0, kTech + 56, 0);
        players.w8(0, kTech + 66, kOffered);
        REQUIRE(sim::carry_out_order(*map.game, map.mission, map.state,
                                     {.kind = Order::take_technology, .who = 0, .number = 13}, map.step, &all_rules())
                    .empty());
        CHECK(map.tech(66) == kOffered);
        CHECK(map.tech(13) == (draws ? 0 : kOffered));  // who chooses has both
        // The repair of a load has nothing to put right in this field.
        (void)sim::tidy_campaign_offers(players, 0, all_rules().research);
        CHECK(map.tech(66) == kOffered);
        CHECK(map.tech(13) == (draws ? 0 : kOffered));
    }
}

TEST_CASE("campaign research: freeing an earlier draw keeps just the replacement", "[save][campaign][research]") {
    constexpr int kPoints = 0x1EB;
    for (const int price : {0, 1, 2}) {
        auto rules = std::make_unique<sim::TurnRules>(all_rules());
        rules->research.repeat_each_tech = price != 0;
        rules->research.half_further = price == 2;
        for (const bool running : {false, true}) {
            CAPTURE(price, running);
            NewMap map;
            auto& players = map.game->players;
            map.game->options.tactical_combat_off = 0;
            REQUIRE(map.field(4) == kOpen);
            players.w8(0, kRandom, 1);
            players.w8(0, kTech + 13, kOffered);
            players.w8(0, kTech + 56, 0);
            players.w8(0, kTech + 66, 0);
            const auto lock = [&](int t, bool hold) {
                REQUIRE(sim::carry_out_order(*map.game, map.mission, map.state,
                                             {.kind = Order::lock_technology, .who = 0, .number = t, .hold = hold},
                                             map.step, rules.get())
                            .empty());
            };
            const auto choose = [&](int t) {
                return sim::apply_command(*map.game, *rules,
                                          {.player = 0, .order = sim::ChooseResearch{4, static_cast<std::uint16_t>(t)}})
                    .ok();
            };
            lock(13, true);
            const int replacement = map.tech(56) == kOffered ? 56 : 66;
            const int other = replacement == 56 ? 66 : 56;
            REQUIRE(map.tech(replacement) == kOffered);
            if (running) {
                REQUIRE(choose(replacement));
                players.w32(0, kPoints, 37);
            }
            lock(13, false);
            CHECK(map.tech(13) == 0);
            lock(13, true);
            lock(other, true);
            lock(13, false);
            lock(other, false);
            CHECK(map.tech(13) == 0);
            CHECK(map.tech(other) == 0);
            CHECK(map.tech(replacement) == kOffered);
            if (running) {
                CHECK(players.u8(0, kTargetApp) == replacement);
                CHECK(players.u32(0, kPoints) == 37);
            }
            sim::ResearchState rs;
            rs.players = players;
            rs.num_players = map.game->num_players;
            rs.options = map.game->options;
            const auto box = sim::research_box_view(rs, 0, rules->research);
            REQUIRE(box.has_value());
            const auto slot = std::ranges::find(box->slots, 4, &sim::ResearchSlot::field);
            REQUIRE(slot != box->slots.end());
            REQUIRE(slot->lines.size() == 1);
            CHECK(slot->lines.front().app == replacement);
            CHECK_FALSE(choose(13));
            CHECK_FALSE(choose(other));
            CHECK(choose(replacement));
            lock(other, true);
            lock(replacement, true);
            CHECK(map.tech(13) == kOffered);
        }
    }
}

TEST_CASE("campaign research: a race that cannot choose always has something on offer (#2502)",
          "[save][campaign][research]") {
    NewMap map;
    map.game->players.w8(0, kRandom, 1);
    const int f = open_field(map, 2);
    // As its start leaves it: one technology of the field is on offer, the others are hidden.
    std::vector<int> all;
    std::ranges::copy_if(apps_of(f), std::back_inserter(all), [&](int t) { return t > 0 && map.tech(t) == kOffered; });
    for (std::size_t i = 1; i < all.size(); ++i) {
        map.game->players.w8(0, kTech + all[i], 0);
    }
    const std::uint32_t draws = map.game->rng.seed();
    for (std::size_t left = all.size(); left > 1; --left) {
        const auto offered = std::ranges::find_if(all, [&](int t) { return map.tech(t) == kOffered; });
        REQUIRE(offered != all.end());
        map.lock(*offered, true);
        CHECK(map.field(f) == kOpen);  // another one comes out by lot
        CHECK(std::ranges::count_if(all, [&](int t) { return map.tech(t) == kOffered; }) == 1);
    }
    map.lock(*std::ranges::find_if(all, [&](int t) { return map.tech(t) == kOffered; }), true);
    CHECK(map.field(f) != kOpen);
    check_branches(map, 0);
    CHECK(map.game->rng.seed() == draws);
    map.lock(all[1], false);  // hidden before: what the author frees is on offer
    CHECK(has(map.offers(), all[1]));
}

namespace {
// A field with three technologies that the human finished with `taken` while `late` was locked: it is open again for
// `late`, and `passed` was passed over.
struct PassedOver {
    int field = 0, late = 0, taken = 0, passed = 0;
};
PassedOver pass_over(NewMap& map) {
    const int f = open_field(map, 3);
    std::vector<int> offered;
    std::ranges::copy_if(apps_of(f), std::back_inserter(offered),
                         [&](int t) { return t > 0 && map.tech(t) == kOffered; });
    const PassedOver out{.field = f, .late = offered[0], .taken = offered[1], .passed = offered[2]};
    map.lock(out.late, true);
    campaign::Bring bring;
    bring.technologies.emplace();
    const campaign::Bag bag{.technologies = {out.taken}, .fields = {f}};
    (void)campaign::bring_along(*map.game, all_rules(), map.mission, map.state, bag, bring, campaign::Level::normal,
                                map.step);
    map.lock(out.late, false);
    REQUIRE(map.field(f) == kOpen);
    REQUIRE_FALSE(has(map.offers(), out.passed));
    return out;
}
}  // namespace

TEST_CASE("campaign research: allow brings back what was passed over, too, in a field that opened again (#2518)",
          "[save][campaign][research]") {
    for (const bool finished : {false, true}) {  // whether the field is finished once more before the story comes to it
        CAPTURE(finished);
        NewMap map;
        const auto [f, late, taken, passed] = pass_over(map);
        if (finished) {
            REQUIRE(map.order({.kind = Order::give_technology, .who = 0, .number = late}).empty());
            REQUIRE(map.field(f) == kFinished);
        }
        map.lock(passed, true);
        CHECK(shown(map, passed) == sim::TreeAppState::locked);
        CHECK_FALSE(has(map.offers(), passed));
        map.lock(passed, false);
        CHECK(map.field(f) == kOpen);
        CHECK(has(map.offers(), passed));
        CHECK(has(map.offers(), late) == !finished);
        CHECK(shown(map, passed) == sim::TreeAppState::open);
        check_branches(map, 0);
    }
    // What was locked by an older version of the game: it wrote into the save that the technology was not on offer, and
    // nothing of it having been passed over. The notes go through the lines of a save here.
    {
        NewMap map;
        const auto [f, late, taken, passed] = pass_over(map);
        map.lock(passed, true);
        const int note = sim::research_mark(0, sim::kTechnologyWords + passed / 32);
        map.game->players.set_mark(note, map.game->players.mark(note) & ~(std::uint32_t{1} << (passed % 32)));
        const auto back = campaign::parse_marks(campaign::mark_lines({.players = map.game->players.marks()}), 0);
        REQUIRE(back.has_value());
        map.game->players.set_marks(back->players);
        REQUIRE(sim::technology_locked(map.game->players, 0, passed));
        map.lock(passed, false);
        CHECK(has(map.offers(), passed));
        CHECK(has(map.offers(), late));
        CHECK(map.tech(taken) == kKnown);
        check_branches(map, 0);
    }
    // What the race or the game never has stays out, whatever the story says.
    NewMap map;
    for (int t = 1; t < sim::kResearchApps; ++t) {
        if (map.tech(t) == 0 && !sim::start_technology(t)) {
            CAPTURE(t);
            sim::ResearchState rs;
            rs.players = map.game->players;
            rs.num_players = map.game->num_players;
            rs.options = map.game->options;
            const bool never = sim::never_offered(rs, research(), 0, t) || sim::government_technology(t);
            map.lock(t, true);
            map.lock(t, false);
            CHECK((map.tech(t) == 0 || !never));
        }
    }
}

TEST_CASE("campaign research: a rival does not wait for a start field that locks hold shut (#2502)",
          "[save][campaign][research]") {
    // The six fields a computer player finishes before all others. On a pre-warp map none of them is known yet.
    // Static, because the Windows compiler makes two tables of a local constexpr one inside a lambda: find() looks
    // in the one and end() belongs to the other, so nothing is ever "not found" (#2592).
    static constexpr std::array<int, 6> kFirst{0x16, 0x17, 0x1C, 0x1D, 0x37, 0x39};
    constexpr int kRival = 1;
    int tried = 0;
    for (const int locked : kFirst) {
        for (const bool random : {false, true}) {
            CAPTURE(locked, random);
            NewMap map(1207, 3, 0);
            if (map.field(locked, kRival) == kFinished) {
                continue;
            }
            ++tried;
            map.game->players.w8(kRival, kRandom, random ? 1 : 0);
            for (const int t : apps_of(locked)) {
                if (t > 0 && !sim::start_technology(t) && map.tech(t, kRival) != kKnown) {
                    map.lock(t, true);
                }
            }
            REQUIRE(map.field(locked, kRival) != kFinished);
            for (const int f : kFirst) {  // the others come one by one
                for (const int t : apps_of(f)) {
                    if (f != locked && t > 0 && map.tech(t, kRival) != kKnown) {
                        REQUIRE(map.order({.kind = Order::give_technology, .who = kRival, .number = t}).empty());
                    }
                }
            }
            sim::ResearchState rs;
            rs.players = map.game->players;
            rs.num_players = map.game->num_players;
            rs.options = map.game->options;
            const auto pick = sim::Research(rs, research()).ai_choose_target_app(kRival);
            REQUIRE(pick.has_value());
            CHECK(*pick > 0);
            CHECK(map.tech(std::max(*pick, 0), kRival) == kOffered);
            check_branches(map, kRival);
        }
    }
    CHECK(tried > 0);
    // Played, with the lock of the review: once the others of the six are finished, the rivals turn to an ordinary
    // field and finish it.
    NewMap game(1207, 3, 0);
    game.lock(58, true);
    for (const int who : {1, 2}) {
        for (const int f : kFirst) {
            for (const int t : apps_of(f)) {
                if (t > 0 && t != 58 && game.tech(t, who) != kKnown) {
                    REQUIRE(game.order({.kind = Order::give_technology, .who = who, .number = t}).empty());
                }
            }
        }
    }
    const auto ordinary = [&](int who) {
        int n = 0;
        for (int f = 1; f < sim::kFirstRepeatField; ++f) {
            n += game.field(f, who) == kFinished && std::ranges::find(kFirst, f) == kFirst.end() ? 1 : 0;
        }
        return n;
    };
    const std::array<int, 2> before{ordinary(1), ordinary(2)};
    std::array<int, 2> without_target{};  // turns in a row
    for (int turn = 1; turn <= 200 && (ordinary(1) == before[0] || ordinary(2) == before[1]); ++turn) {
        game.turn();
        for (const int who : {1, 2}) {
            const int target = game.game->players.u8(who, kTarget);
            INFO("turn " << turn << " empire " << who << " researches field " << target << " with "
                         << game.game->players.i16(who, 0xAC) << " points a turn, "
                         << static_cast<std::int32_t>(game.game->players.u32(who, 0x1EB)) << " collected");
            // It never stands still. One turn without a target is possible: what it researched came by trade or by
            // luck.
            int& idle = without_target[static_cast<std::size_t>(who - 1)];
            idle = target == 0 ? idle + 1 : 0;
            REQUIRE((turn < 5 || idle < 2));
            check_branches(game, who);
        }
    }
    INFO("fields before " << before[0] << " and " << before[1]);
    CHECK(ordinary(1) > before[0]);
    CHECK(ordinary(2) > before[1]);
}

TEST_CASE("campaign research: a captured ship teaches nothing that is locked (#2502)", "[save][campaign][research]") {
    constexpr int kDrive = 0x13, kBuilder = 0x5D, kOwner = 0x63;
    const auto& drives = all_rules().design.drive;
    int learned = 0;
    for (const bool locked : {false, true}) {
        for (std::uint32_t seed = 1; seed <= 12; ++seed) {
            NewMap map;
            int ship = -1;
            for (int s = 0; s < map.game->num_ships && ship < 0; ++s) {
                ship = map.game->ships.u8(s, kOwner) == 0 && map.game->ships.u8(s, 0x64) == 0 ? s : -1;
            }
            REQUIRE(ship >= 0);
            int row = -1;  // a drive the human does not know
            for (int k = 0; k < static_cast<int>(drives.size()) && row < 0; ++k) {
                const int t = drives[static_cast<std::size_t>(k)][0];
                row = t > 0 && map.tech(t) != kKnown ? k : -1;
            }
            REQUIRE(row >= 0);
            const int technology = drives[static_cast<std::size_t>(row)][0];
            if (locked) {
                map.lock(technology, true);
            }
            map.game->ships.w8(ship, kDrive, row);
            map.game->ships.w8(ship, kBuilder, 1);
            map.game->rng.set_seed(seed);
            const auto done = sim::apply_command(
                *map.game, all_rules(),
                {.player = 0, .order = sim::ScrapShips{.ships = {static_cast<std::uint16_t>(ship)}}});
            INFO(done.message);
            REQUIRE(done.ok());
            CAPTURE(locked, seed, technology);
            if (locked) {
                CHECK(map.tech(technology) != kKnown);
                CHECK(std::ranges::none_of(done.technologies, [&](const auto& t) { return t.app == technology; }));
            }
            learned += !locked && map.tech(technology) == kKnown ? 1 : 0;
        }
    }
    CHECK(learned > 0);  // without the lock he does
}

TEST_CASE("campaign research: what was finished behind a shut field is finished on the next map, too (#2502)",
          "[save][campaign][research][bag]") {
    constexpr int kGetsAll = 0x8B5;
    campaign::Bring bring;
    bring.technologies.emplace();
    for (const bool gets_all : {false, true}) {
        for (const bool again : {false, true}) {  // whether the next map locks it, too
            CAPTURE(gets_all, again);
            // The map before: a field is shut, the next two are finished with one technology of each.
            NewMap one;
            one.game->players.w8(0, kGetsAll, gets_all ? 1 : 0);
            const int shut = open_field(one, 1), second = next_of(shut), third = next_of(second),
                      fourth = next_of(third);
            REQUIRE(fourth < sim::kFirstRepeatField);
            ResearchLimits limits;
            limits.locked.emplace();
            std::ranges::copy_if(apps_of(shut), std::back_inserter(*limits.locked),
                                 [&](int t) { return t > 0 && one.tech(t) != kKnown; });
            one.limit(limits);
            REQUIRE(one.field(shut) != kOpen);
            for (const int f : {second, third}) {
                REQUIRE(one.field(f) == kOpen);
                for (const int t : apps_of(f)) {
                    if (t > 0 && one.tech(t) == kOffered &&
                        (gets_all || one.tech(apps_of(f)[0]) != kKnown || t == apps_of(f)[0])) {
                        REQUIRE(one.order({.kind = Order::give_technology, .who = 0, .number = t}).empty());
                    }
                }
                if (one.field(f) != kFinished) {
                    REQUIRE(one.order({.kind = Order::bring_field, .who = 0, .number = f}).empty());
                }
            }
            const campaign::Bag bag = campaign::bag_after({}, {}, *one.game, 0);
            REQUIRE(has(bag.fields, second));
            REQUIRE(has(bag.fields, third));
            REQUIRE_FALSE(has(bag.fields, shut));

            NewMap two;
            two.game->players.w8(0, kGetsAll, gets_all ? 1 : 0);
            if (again) {
                two.limit(limits);
            }
            const campaign::Bag along = campaign::bring_along(*two.game, all_rules(), two.mission, two.state, bag,
                                                              bring, campaign::Level::normal, two.step);
            CHECK(has(along.fields, second));
            CHECK(has(along.fields, third));
            CHECK(two.field(second) == kFinished);
            CHECK(two.field(third) == kFinished);
            CHECK((two.field(shut) == kOpen) == !again);
            CHECK((two.field(fourth) == kOpen) == again);
            check_branches(two, 0);
            if (!again) {  // researched after all, the branch goes on behind the finished ones
                for (const int t : apps_of(shut)) {
                    if (t > 0 && two.tech(t) == kOffered) {
                        REQUIRE(two.order({.kind = Order::give_technology, .who = 0, .number = t}).empty());
                    }
                }
                CHECK(two.field(shut) == kFinished);
                CHECK(two.field(fourth) == kOpen);
                check_branches(two, 0);
            }
            // With the progress begun anew it is as in every new game.
            NewMap three;
            campaign::Bring anew = bring;
            anew.technologies->progress = false;
            (void)campaign::bring_along(*three.game, all_rules(), three.mission, three.state, bag, anew,
                                        campaign::Level::normal, three.step);
            CHECK(three.field(shut) == kOpen);
            CHECK(three.field(second) != kFinished);
            CHECK(three.game->players.marks().empty());
        }
    }
}

TEST_CASE("campaign research: what is locked does not come along, and research passes it (#2502)",
          "[save][campaign][research][bag]") {
    // On the map before, the first six fields of every branch were finished, with one technology of each.
    campaign::Bag bag;
    for (const int start : research().column_chain_start) {
        int f = start;
        for (int n = 0; n < 6; ++n, f = next_of(f)) {
            bag.fields.push_back(f);
            bag.technologies.push_back(apps_of(f)[0]);
        }
    }
    std::ranges::sort(bag.fields);
    std::ranges::sort(bag.technologies);
    campaign::Bring bring;
    bring.technologies.emplace();
    NewMap map;
    const int f = open_field(map, 1);
    REQUIRE(std::ranges::binary_search(bag.fields, f));
    ResearchLimits limits;
    limits.locked.emplace();
    for (const int t : apps_of(f)) {  // the whole field, and one technology of the next
        if (t > 0) {
            limits.locked->push_back(t);
        }
    }
    const int behind = next_of(f), one = apps_of(behind)[0];
    limits.locked->push_back(one);
    map.limit(limits);
    const campaign::Bag along = campaign::bring_along(*map.game, all_rules(), map.mission, map.state, bag, bring,
                                                      campaign::Level::normal, map.step);
    for (const int t : *limits.locked) {
        CHECK_FALSE(has(along.technologies, t));
        CHECK(map.tech(t) != kKnown);
    }
    CHECK_FALSE(has(along.fields, f));
    CHECK(map.field(f) != kFinished);
    // What he had of the next field is locked here: he may choose anew there, and is not robbed of the field.
    CHECK_FALSE(has(along.fields, behind));
    CHECK(map.field(behind) == kOpen);
    check_branches(map, 0);
    // Nothing of it is lost: a later map without the locks takes everything.
    const campaign::Bag after = campaign::bag_after(bag, along, *map.game, 0);
    CHECK(std::ranges::includes(after.technologies, bag.technologies));
    CHECK(std::ranges::includes(after.fields, bag.fields));
}

TEST_CASE("campaign research: the locks are saved and come back, made-up lines are refused (#2502)",
          "[save][campaign][research]") {
    NewMap map;
    ResearchLimits limits;
    limits.max_cost = same_number(400);
    limits.locked = std::vector<int>{40, 211};
    map.limit(limits);
    sim::lock_treaty(map.game->players, 0, 1, 35100);
    const campaign::MapMarks marks{.players = map.game->players.marks()};
    const std::vector<std::string> lines = campaign::mark_lines(marks);
    const auto back = campaign::parse_marks(lines, 0);
    REQUIRE(back.has_value());
    CHECK(back->players == marks.players);
    CHECK(campaign::parse_mission(lines).has_value());
    CHECK(std::ranges::count_if(lines, [](const std::string& l) { return l.starts_with("treaty "); }) == 2);
    for (const std::string bad :
         {"research", "research 0 0", "research 16 0 1", "research -1 0 1", "research 0 15 1", "research 0 -1 1",
          "research 0 0 0", "research 0 0 4294967296", "research 0 14 2", "research 0 0 1 1", "treaty 16 0 35100"}) {
        INFO(bad);
        CHECK_FALSE(campaign::parse_marks(std::vector<std::string>{bad}, 0).has_value());
    }
}

TEST_CASE("campaign research: whole games with locks that come and go (#2502)", "[save][campaign][research][held]") {
    // What is locked never reaches anybody, research never stands still in a field, and the same game comes out twice.
    int turns = 0;
    for (std::uint32_t n = 0; n < 8; ++n) {
        std::array<std::uint32_t, 2> ends{};
        for (std::uint32_t& end : ends) {
            NewMap map(300 + n * 7919U, 5);
            std::uint32_t lot = 17 + n;
            const auto draw = [&](std::uint32_t below) {
                lot = lot * 1664525U + 1013904223U;
                return static_cast<int>((lot >> 8) % below);
            };
            if (n % 2 == 0) {
                ResearchLimits limits;
                limits.max_cost = same_number(900);
                map.limit(limits);
            }
            for (int turn = 1; turn <= 40; ++turn, ++turns) {
                CAPTURE(n, turn);
                for (int k = 0; k < 6; ++k) {
                    const int t = 1 + draw(sim::kResearchApps - 1);
                    if (!sim::start_technology(t)) {
                        const bool locked = draw(3) != 0;  // apart: compilers order the arguments of a call differently
                        const int who = draw(2) == 0 ? -1 : draw(5);
                        map.lock(t, locked, who);
                    }
                }
                std::vector<std::pair<int, int>> closed;  // empire, technology: locked and not known
                for (int who = 0; who < 5; ++who) {
                    for (int t = 1; t < sim::kResearchApps; ++t) {
                        if (sim::technology_locked(map.game->players, who, t) && map.tech(t, who) != kKnown) {
                            closed.emplace_back(who, t);
                        }
                    }
                }
                map.turn();
                for (const auto& [who, t] : closed) {
                    INFO("empire " << who << " technology " << t);
                    REQUIRE(map.tech(t, who) != kKnown);
                }
                for (int who = 0; who < 5; ++who) {
                    check_branches(map, who);
                }
            }
            end = map.game->rng.seed();
        }
        CHECK(ends[0] == ends[1]);
    }
    CHECK(turns == 640);
}
