// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The look ahead of an empire (sim/outlook.hpp, #2847) against what a turn really does: whatever a colony finishes, the
// empire is never worse off than was seen ahead. In games made here, and in the kept saves (needs MOO2_SAVE_DIR).
#include "openmoo2/sim/outlook.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <map>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kKind = 0x28, kHuman = 100, kEliminated = 0x24;
constexpr int kIncome = 0xB2, kFood = 0xB0, kTributePaid = 0xC0, kOfficers = 0xC2, kTributeGot = 0xE78;
constexpr int kColonyOwner = 0, kColonyOutpost = 6, kProgress = 0x125;

const sim::TurnRules& all_rules() {
    static const sim::TurnRules r = [] {
        const auto file =
            content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto rules = sim::TurnRules::from_rule_file(*file);
        REQUIRE(rules.has_value());
        return *rules;
    }();
    return r;
}

// What other empires and the leaders add to the income: no order for a building list changes that.
std::int64_t from_others(const sim::TurnState& ts, int me) {
    std::int64_t out =
        ts.players.i16(me, kTributeGot) - ts.players.i16(me, kTributePaid) - ts.players.i16(me, kOfficers);
    for (int r = 0; r < ts.num_players; ++r) {
        out += ts.players.u8_of(me, 0x62F, r) != 0 ? ts.players.i16_of(me, 0x5A4, r) : 0;
        out += ts.players.u8_of(me, 0x637, r) != 0 ? std::min<int>(ts.players.i16_of(me, 0x5C6, r), 0) : 0;
    }
    return out;
}
std::vector<std::uint16_t> colonies_of(const sim::TurnState& ts, int me) {
    std::vector<std::uint16_t> out;
    for (int c = 0; c < ts.num_colonies; ++c) {
        if (ts.colonies.i8(c, kColonyOwner) == me && ts.colonies.u8(c, kColonyOutpost) == 0) {
            out.push_back(static_cast<std::uint16_t>(c));
        }
    }
    return out;
}

struct Tally {
    int turns = 0, ordered = 0, skipped = 0;
    std::map<int, int> items{};
    std::vector<std::string> worse{};
};

// Each colony of `me` gets one item that is finished in this turn, the `round`-th of those it can build; then the turn.
void one_turn(const sim::TurnState& start, int me, std::size_t round, const std::string& name, Tally& tally) {
    sim::TurnState game = start;
    const auto player = static_cast<sim::PlayerId>(me);
    std::string given;
    for (const std::uint16_t c : colonies_of(game, me)) {
        const auto view = sim::build_screen_view(game, all_rules(), player, c);
        if (!view) {
            continue;
        }
        std::vector<std::int16_t> items = view->building_ids;
        for (const sim::BuildListEntry& e : view->ships) {
            if (!e.dim && e.code != sim::kQueueGap && e.code != sim::kQueueRepeat) {
                items.push_back(e.code);
            }
        }
        if (items.empty()) {
            continue;
        }
        sim::SetBuildQueue queue{.colony = c};
        queue.items[0] = items[round % items.size()];
        if (!sim::apply_command(game, all_rules(), {.player = player, .order = queue}).ok()) {
            continue;
        }
        game.colonies.w16(c, kProgress, 30'000);  // more than anything costs
        given += std::format(" {}:{}", c, queue.items[0]);
        ++tally.items[queue.items[0]];
        ++tally.ordered;
    }
    sim::TurnState copy = game;
    const sim::EmpireAhead ahead = sim::empire_ahead(copy, all_rules(), player);
    const std::int64_t others = from_others(game, me);
    const auto before = colonies_of(game, me);
    if (!sim::run_turn(game, all_rules()).ok || colonies_of(game, me) != before) {
        ++tally.skipped;  // a colony was won or lost: no building list does that
        return;
    }
    ++tally.turns;
    const std::int64_t income = game.players.i16(me, kIncome) - from_others(game, me) + others;
    const std::int64_t food = game.players.i16(me, kFood);
    if (income < ahead.income || food < ahead.food) {
        tally.worse.push_back(std::format("{} empire {} round {}: income {} seen {}, food {} seen {}, items{}", name,
                                          me, round, income, ahead.income, food, ahead.food, given));
    }
}

std::string words(const Tally& t) {
    std::string out = std::format("{} turns, {} items of {} kinds, {} left out, {} worse\n", t.turns, t.ordered,
                                  t.items.size(), t.skipped, t.worse.size());
    for (const std::string& line : t.worse) {
        out += line + "\n";
    }
    return out;
}

}  // namespace

TEST_CASE("look ahead: no turn of a made game is worse than what was seen", "[save][orders][outlook]") {
    Tally tally;
    for (const std::uint8_t level : {std::uint8_t{1}, std::uint8_t{2}}) {
        sim::NewGameSettings s;
        s.players = 3;
        s.tech_level = level;
        auto built = save::build_new_game_save(test::make_input(s, 1207U + level, test::plain_picks()), "ahead");
        REQUIRE(built.has_value());
        auto game = save::to_turn_state(*built, "ahead");
        REQUIRE(game.has_value());
        for (int turn = 0; turn < 40; ++turn) {
            if (turn % 5 == 0) {
                for (std::size_t round = 0; round < 12; ++round) {
                    one_turn(*game, 0, round + static_cast<std::size_t>(turn),
                             std::format("level {} turn {}", level, turn), tally);
                }
            }
            REQUIRE(sim::run_turn(*game, all_rules()).ok);
        }
    }
    INFO(words(tally));
    CHECK(tally.turns > 100);
    CHECK(tally.items.contains(sim::kQueueFreighters));
    CHECK(tally.items.contains(sim::kQueueSpy));
    CHECK(tally.worse.empty());
}

TEST_CASE("look ahead: no turn of the kept saves is worse than what was seen (needs MOO2_SAVE_DIR)",
          "[save][orders][outlook][data]") {
    const std::string dir = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(content::from_utf8(dir))) {
        if (entry.path().extension() == ".GAM") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());
    Tally tally;
    for (std::size_t n = 0; n < files.size(); ++n) {
        const auto read = save::read_save_file(files[n]);
        REQUIRE(read.has_value());
        const auto game = save::to_turn_state(*read, "kept");
        if (!game) {
            continue;
        }
        for (int me = 0; me < game->num_players; ++me) {
            if (game->players.u8(me, kKind) == kHuman && game->players.u8(me, kEliminated) == 0) {
                one_turn(*game, me, n, files[n].filename().string(), tally);
                one_turn(*game, me, n + 17, files[n].filename().string(), tally);
            }
        }
    }
    INFO(words(tally));
    CHECK(tally.turns > 50);
    CHECK(tally.worse.empty());
}
