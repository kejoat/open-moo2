// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Two recorded games in which a leader came back into service without an employer (#1386), played on with made-up wars,
// money and orders: with the repair nobody does, without it the game can still be saved and loaded. Needs
// MOO2_LBX_DIR and OPENMOO2_LEADER_GAMES, the folder with the two games.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
using openmoo2::test::unique_root;

namespace {

constexpr int kLeaderStatus = 0x39, kLeaderEmployer = 0x3A, kLeaders = 67, kFree = 0xFF;

// Everybody knows everybody and is at war, with about 4,000 BC for ships; the battles are fought on the battle screen.
void all_at_war(save::SaveFile& game) {
    constexpr std::size_t kContact = 0x584, kTreaty = 0x627, kGone = 0x24, kTreasury = 0x32;
    constexpr std::uint8_t kWar = 4, kMoneyHigh = 0x10;
    game.header.raw[save::kTacticalOffOffset] = 0;
    for (std::size_t p = 0; p < game.player_count; ++p) {
        auto& raw = game.players[p].raw;
        for (std::size_t other = 0; other < game.player_count; ++other) {
            if (other != p && raw[kGone] == 0 && game.players[other].raw[kGone] == 0) {
                raw[kContact + other] = 1;
                raw[kTreaty + other] = kWar;
            }
        }
        raw[kTreasury] = raw[kTreasury + 2] = raw[kTreasury + 3] = 0;
        raw[kTreasury + 1] = kMoneyHigh;
    }
}

// The player has looked at everything the turn told and chosen a field.
void through_the_windows(app::Session& s) {
    constexpr std::size_t kResearchField = 0x321;
    s.pending_reports.clear();
    s.pending_news.clear();
    s.pending_effects.clear();
    s.pending_invaders.reset();
    s.pending_summary = false;
    s.open_window.reset();
    s.loaded_windows.clear();
    s.data_notice.clear();
    const auto empire = s.viewer;
    if (s.save->players[empire].raw[kResearchField] == 0) {
        auto research = save::to_research_state(*s.save, "game");
        REQUIRE(research.has_value());
        const auto rules = app::play_rules(s);
        const auto choices = sim::Research(*research, rules->research).human_choices(empire);
        REQUIRE(choices.has_value());
        if (!choices->empty()) {
            (void)app::issue_command(
                s, {.player = static_cast<sim::PlayerId>(empire),
                    .order = sim::ChooseResearch{.field = static_cast<std::uint8_t>(choices->front().field),
                                                 .app = static_cast<std::uint16_t>(choices->front().apps.front())}});
        }
    }
    auto state = save::to_turn_state(*s.save, "game");
    REQUIRE(state.has_value());
    state->reports_done = static_cast<sim::EmpireMask>(state->reports_done | (1U << empire));
    auto next = std::make_shared<save::SaveFile>(*s.save);
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "game").has_value());
    s.save = std::move(next);
}

// A few orders: a tax rate and a building for each colony; with `large` now and then a refit, a purchase, a journey.
void give_orders(app::Session& s, std::uint32_t roll, std::optional<std::uint32_t> large) {
    constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;
    const auto empire = s.viewer;
    const auto give = [&](const auto& order) {
        return app::issue_command(s, {.player = static_cast<sim::PlayerId>(empire), .order = order}).ok();
    };
    (void)give(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (roll % 4))});
    for (std::uint16_t c = 0; c < s.save->header.colony_slot_high_water; ++c) {
        for (std::uint32_t building = 0; s.save->colonies[c].owner == empire && building < 48; ++building) {
            sim::SetBuildQueue queue{.colony = c};
            queue.items.fill(-1);
            queue.items[0] = static_cast<std::int16_t>((building + roll) % 48 + 1);
            if (give(queue)) {
                break;
            }
        }
    }
    if (!large) {
        return;
    }
    const auto state = save::to_turn_state(*s.save, "game");
    REQUIRE(state.has_value());
    std::vector<std::uint16_t> waiting;
    for (int i = 0; i < state->num_ships; ++i) {
        if (state->ships.u8(i, kShipOwner) == empire && state->ships.u8(i, kShipMode) == 0) {
            waiting.push_back(static_cast<std::uint16_t>(i));
        }
    }
    bool refitted = false;
    for (std::uint16_t c = 0; c < s.save->header.colony_slot_high_water; ++c) {
        if (s.save->colonies[c].owner != empire) {
            continue;
        }
        if (*large % 3 == 1) {
            (void)give(sim::BuyProduction{.colony = c});
        }
        const int star = s.save->planets[s.save->colonies[c].planet].star;
        for (const std::uint16_t ship : waiting) {
            if (*large % 4 != 2 || state->ships.u16(ship, kShipStar) != star || state->ships.u8(ship, kShipKind) != 0) {
                continue;
            }
            for (std::uint8_t design = 0; design < 5 && !refitted; ++design) {
                sim::SetBuildQueue queue{.colony = c};
                queue.items.fill(-1);
                queue.items[0] = static_cast<std::int16_t>(-(ship + 100));
                queue.refits.push_back({.ship = ship, .design_slot = design});
                refitted = give(queue);
            }
        }
    }
    if (*large % 2 == 0 && !waiting.empty()) {
        (void)give(sim::MoveShips{
            .ships = {waiting[*large % waiting.size()]},
            .star = static_cast<std::uint8_t>((*large * 7) % static_cast<std::uint32_t>(state->num_stars))});
    }
}

// The leaders in service whom nobody employs.
std::vector<int> unemployed(const save::SaveFile& game) {
    const auto state = save::to_turn_state(game, "game");
    REQUIRE(state.has_value());
    std::vector<int> out;
    for (int l = 0; l < kLeaders; ++l) {
        if (state->leaders.u8(l, kLeaderStatus) <= 4 && state->leaders.i8(l, kLeaderEmployer) < 0) {
            out.push_back(l);
        }
    }
    return out;
}

// Loads a save into a program of its own.
std::unique_ptr<app::Session> loaded(const fs::path& file, const std::string& data, save::SidecarMode mode) {
    static const auto kTables = [] {
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        return std::make_shared<const content::GameRules>(std::move(*rules));
    }();
    auto s = std::make_unique<app::Session>();
    s->rules = kTables;
    s->program_mode = mode;
    s->game_mode = mode;
    if (mode == save::SidecarMode::modern) {
        s->comforts = ComfortFeatures{};
    }
    s->first_of_april = false;
    app::Options options;
    options.load = content::to_utf8(file);
    options.data_dir = data;
    const auto map = app::open_galaxy_map(options, *s);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    return s;
}

enum class Way : std::uint8_t { repaired, without, classic };

// Plays one of the recorded games up to 52 turns, or until somebody serves nobody; then saves, loads and plays on.
void play(const fs::path& game, const std::string& data, const fs::path& dir, Way way, bool war) {
    const bool classic = way == Way::classic;
    const auto mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto file = save::read_save_file(game);
    REQUIRE(file.has_value());
    if (war) {
        all_at_war(*file);
    }
    REQUIRE(save::write_original_save_file(dir / "GAME.GAM", *file).has_value());
    const auto s = loaded(dir / "GAME.GAM", data, mode);
    if (!classic) {
        auto rules =
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
        // With these the games would take another course and not come to the fault any more: the first draws fewer
        // random numbers (#1425), with the others the computer empires plan otherwise (#1725, #2215: two empires of the
        // first game have a spy defence of more than 400).
        for (const std::string_view id :
             {"fix.leaders.no_offers_to_fallen", "fix.ai.better_shield", "fix.ai.design_rival", "fix.ai.heavy_mount",
              "fix.ai.settlers_when_behind", "fix.ai.shortage_as_wealth", "fix.ai.spy_groups", "fix.ai.spy_targets",
              "fix.ai.strong_ships"}) {
            INFO(id);
            REQUIRE(std::erase(rules, id) == 1);
        }
        if (way == Way::without) {
            REQUIRE(std::erase(rules, "fix.leaders.gone_stays_gone") == 1);
        }
        REQUIRE(app::store_import_rules(*s, rules));
    }
    std::vector<int> seen;
    const auto one = [&](std::uint32_t roll, std::optional<std::uint32_t> large) {
        if (s->game_end || !seen.empty()) {
            return;
        }
        through_the_windows(*s);
        give_orders(*s, roll, large);
        sim::TurnHooks nobody;
        nobody.council_vote = [](const auto&, const auto&) { return sim::kCouncilNobody; };
        const std::string error = app::end_turn(*s, nobody);
        INFO("turn to " << s->save->header.stardate_x10 << ": " << error);
        REQUIRE(error.empty());
        REQUIRE_FALSE(save::broken_link(*s->save).has_value());
        seen = unemployed(*s->save);
    };
    one(0, 0);
    one(5, 1);
    for (int half = 0; half < 2; ++half) {
        one(3, std::nullopt);
        for (std::uint32_t turn = 0; turn < 24; ++turn) {
            one(turn * 5, turn);
        }
    }
    CAPTURE(seen, s->save->header.stardate_x10);
    CHECK((way != Way::repaired || seen.empty()));
    CHECK((way != Way::without || !seen.empty()));
    // The Remake puts such a leader back among the free ones, Classic goes on with him as the original.
    const fs::path out = dir / (classic ? "AFTER.GAM" : "AFTER.omsave");
    REQUIRE(app::write_game_save(*s, *s->save, out).empty());
    const auto again = loaded(out, data, mode);
    CHECK(unemployed(*again->save) == (classic ? seen : std::vector<int>{}));
    const auto state = save::to_turn_state(*again->save, "game");
    REQUIRE(state.has_value());
    for (const int l : seen) {
        CHECK((classic || state->leaders.u8(l, kLeaderStatus) == kFree));
    }
    if (!s->game_end) {
        through_the_windows(*again);
        CHECK(app::end_turn(*again, {}).empty());
    }
    if (!classic) {
        // The recording is still that of the whole game and can be watched to its end.
        REQUIRE(s->replay.record() != nullptr);
        REQUIRE(again->replay.record() != nullptr);
        CHECK(again->replay.record()->entries.size() > s->replay.record()->entries.size());
        const auto player = app::ReplayPlayer::open(*again);
        REQUIRE(player.has_value());
        CHECK((*player)->go_to((*player)->turns() - 1));
        CHECK((*player)->problem() == "");
    }
}

}  // namespace

TEST_CASE("leaders in service: two recorded games go on, and every save of them loads (#1386)",
          "[app][leaders][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string games = content::environment_variable("OPENMOO2_LEADER_GAMES");
    if (data.empty() || games.empty()) {
        SKIP("set MOO2_LBX_DIR and OPENMOO2_LEADER_GAMES to the player's data and the folder of the two games");
    }
    const fs::path dir = unique_root("leader-service");
    for (const std::string_view name : {"lost-ship.GAM", "kept-by-a-ship.GAM"}) {
        for (const Way way : {Way::repaired, Way::without, Way::classic}) {
            INFO(name << ", way " << static_cast<int>(way));
            play(content::from_utf8(games) / name, data, dir, way, name == "lost-ship.GAM");
        }
    }
    fs::remove_all(dir);
}
