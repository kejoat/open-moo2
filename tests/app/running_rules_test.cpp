// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rules of a running game are changed in the middle of it (#1094): when that is possible, the copy of the game
// before it, the recording, orders taken back, and that nothing is broken afterwards. The hidden test at the end is the
// proof with the player's own games: every open switch, on and off (docs/design/rule-options.md "Rules of a running
// game").
#include "openmoo2/app/running_rules.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "running_game.hpp"
#include "through_the_windows.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
using openmoo2::test::make_galaxy_data;
using openmoo2::test::through_the_windows;
using openmoo2::test::unique_root;
using Ids = std::vector<std::string>;

namespace {

constexpr int kShipMode = 0x64, kShipOfficer = 0x74, kShipOwner = 0x63, kModeQueued = 6;
constexpr int kTreasury = 0x32;

Ids recommended() {
    return sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
}

// `ids` with one switch the other way round.
Ids turned(Ids ids, std::string_view id) {
    if (std::erase(ids, id) == 0) {
        ids.emplace_back(id);
        std::ranges::sort(ids);
        // As a game keeps them: its lines with a minus behind the switches.
        std::ranges::stable_partition(ids, [](const std::string& line) { return !line.starts_with('-'); });
    }
    return ids;
}

std::vector<std::uint8_t> bytes_now(const app::Session& s) {
    auto out = save::serialize_save(*s.save, "game");
    REQUIRE(out.has_value());
    return std::move(*out);
}

// A few orders of the player: a tax rate and a building for each colony. The same number gives the same ones.
void give_orders(app::Session& s, std::uint32_t roll) {
    const auto empire = s.viewer;
    const auto give = [&](const auto& order) {
        return app::issue_command(s, {.player = static_cast<sim::PlayerId>(empire), .order = order}).ok();
    };
    (void)give(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (roll % 4))});
    for (std::uint16_t c = 0; c < s.save->header.colony_slot_high_water; ++c) {
        if (s.save->colonies[c].owner != empire) {
            continue;
        }
        for (std::uint32_t building = 0; building < 48; ++building) {
            sim::SetBuildQueue queue{.colony = c};
            queue.items.fill(-1);
            queue.items[0] = static_cast<std::int16_t>((building + roll) % 48 + 1);
            if (give(queue)) {
                break;
            }
        }
    }
}

// Now and then a refit of a ship in orbit, a bought item, ships that go to another star.
void give_large_orders(app::Session& s, std::uint32_t roll) {
    constexpr int kShipKind = 0x11, kShipStar = 0x65;
    constexpr std::uint8_t kDesigns = 5;
    const auto empire = s.viewer;
    const auto give = [&](const auto& order) {
        return app::issue_command(s, {.player = static_cast<sim::PlayerId>(empire), .order = order}).ok();
    };
    auto state = save::to_turn_state(*s.save, "game");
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
        if (roll % 3 == 1) {
            (void)give(sim::BuyProduction{.colony = c});
        }
        const int star = s.save->planets[s.save->colonies[c].planet].star;
        for (const std::uint16_t ship : waiting) {
            if (refitted || roll % 4 != 2 || state->ships.u16(ship, kShipStar) != star ||
                state->ships.u8(ship, kShipKind) != 0) {
                continue;
            }
            for (std::uint8_t design = 0; design < kDesigns && !refitted; ++design) {
                sim::SetBuildQueue queue{.colony = c};
                queue.items.fill(-1);
                queue.items[0] = static_cast<std::int16_t>(-(ship + 100));
                queue.refits.push_back({.ship = ship, .design_slot = design});
                refitted = give(queue);
            }
        }
    }
    if (roll % 2 == 0 && !waiting.empty()) {
        (void)give(sim::MoveShips{
            .ships = {waiting[roll % waiting.size()]},
            .star = static_cast<std::uint8_t>((roll * 7) % static_cast<std::uint32_t>(state->num_stars))});
    }
}

// One turn without anybody who answers; what went wrong, else nothing.
std::string next_turn(app::Session& s) {
    sim::TurnHooks nobody;
    nobody.council_vote = [](const auto&, const auto&) { return sim::kCouncilNobody; };
    if (std::string error = app::end_turn(s, nobody); !error.empty()) {
        return error;
    }
    if (const auto broken = save::broken_link(*s.save)) {
        return std::format("record {} of kind {} names {} of kind {}, there are {}", broken->record,
                           static_cast<int>(broken->kind), broken->number, static_cast<int>(broken->names),
                           broken->count);
    }
    return {};
}

// Loads a save into a program of its own; null = it is none that can be played.
std::unique_ptr<app::Session> loaded_if(const fs::path& file, const std::string& data,
                                        const std::shared_ptr<const content::GameRules>& tables) {
    auto s = std::make_unique<app::Session>();
    s->rules = tables;
    s->program_mode = save::SidecarMode::modern;
    s->comforts = ComfortFeatures{};
    s->first_of_april = false;
    app::Options options;
    options.load = content::to_utf8(file);
    options.data_dir = data;
    return app::open_galaxy_map(options, *s) ? std::move(s) : nullptr;
}
std::unique_ptr<app::Session> loaded(const fs::path& file, const std::string& data,
                                     const std::shared_ptr<const content::GameRules>& tables) {
    auto s = loaded_if(file, data, tables);
    INFO(file.string());
    REQUIRE(s != nullptr);
    return s;
}

std::shared_ptr<const content::GameRules> tables() {
    static const auto kTables = [] {
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        return std::make_shared<const content::GameRules>(std::move(*rules));
    }();
    return kTables;
}

// A made-up game with five empires, saved as one of the original.
fs::path made_up_game(const fs::path& dir, std::size_t humans = 1) {
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.galaxy_size = 0;
    settings.tech_level = 2;
    settings.difficulty = 4;
    settings.tactical_combat = true;
    constexpr std::array<sim::HumanSetup, 2> kSeats{{{5, 0}, {2, 3}}};
    auto built = save::build_new_game_save(
        test::make_input(settings, 0x1094'0050, test::plain_picks(), std::span{kSeats}.first(humans)), "made up");
    REQUIRE(built.has_value());
    built->header.header_u32_0 = save::kFormatVersion;
    const fs::path file = dir / "MADEUP.GAM";
    fs::create_directories(dir);
    REQUIRE(save::write_original_save_file(file, *built).has_value());
    return file;
}

// A game of the Remake at its map, with the recommended rules and a save folder.
Game remake_game(const std::string& name) {
    Game g = running_game(name, save::SidecarMode::modern);
    g.session.comforts = ComfortFeatures{};
    REQUIRE(app::store_import_rules(g.session, recommended()));
    through_the_windows(g.session);
    return g;
}

}  // namespace

TEST_CASE("running rules: when they can be changed, and that a locked one never can (#1094)", "[app][rules][running]") {
    Game g = remake_game("rules-when");
    app::Session& s = g.session;
    INFO((app::rules_fixed_now(s, true) ? std::string{app::rules_fixed_now(s, true)->en} : ""));
    REQUIRE_FALSE(app::rules_fixed_now(s, true));
    CHECK(app::rules_fixed_now(s, false));  // another screen lies below the settings
    const auto before = s.save;
    const Ids rules = s.sidecar->options;
    const auto refused = [&](const Ids& wanted) {
        const std::string why = app::change_running_rules(s, wanted);
        CHECK(s.save == before);
        CHECK(s.sidecar->options == rules);
        CHECK(app::kept_files(s.save_dir).empty());
        return !why.empty();
    };
    CHECK(refused(turned(rules, "opt.galaxy.wide")));
    CHECK(refused(turned(rules, "fix.galaxy.nebula_mark")));
    CHECK(refused(turned(rules, "fix.invaders.tables_in_save")));
    CHECK(refused(turned(rules, "fix.no.such_switch")));
    CHECK_FALSE(refused(rules));  // nothing to change is no fault and makes no copy
    const Ids fine = turned(rules, "fix.ui.spy_points");
    // Something of the turn waits, a turn runs, or the game is one of a campaign.
    s.pending_reports.emplace_back("read me");
    CHECK(refused(fine));
    s.pending_reports.clear();
    s.turn = std::make_shared<app::TurnRecord>();
    CHECK(refused(fine));
    s.turn.reset();
    s.campaign = std::make_shared<const app::CampaignGame>();
    CHECK(refused(fine));
    s.campaign.reset();
    CHECK(app::change_running_rules(s, fine).empty());
    CHECK(s.sidecar->options == fine);
}

TEST_CASE("running rules: Classic keeps the rules its game was begun with (#1094)", "[app][rules][running][classic]") {
    Game g = running_game("rules-classic", save::SidecarMode::classic);
    const auto before = g.session.save;
    CHECK(app::rules_fixed_now(g.session, true));
    CHECK_FALSE(app::change_running_rules(g.session, {"fix.ui.spy_points"}).empty());
    CHECK(g.session.save == before);
    CHECK(app::active_rule_options(g.session).empty());
    CHECK_FALSE(fs::exists(g.root));  // no copy, no folder
    CHECK(app::ask_before_rules_change(g.session, {}, std::make_shared<bool>()).kind == ui::Transition::Kind::stay);
}

TEST_CASE("running rules: the game before the change is kept and stays, no other file is touched (#1094)",
          "[app][rules][running][saves]") {
    Game g = remake_game("rules-copy");
    app::Session& s = g.session;
    REQUIRE(app::write_auto_save(s).empty());
    fs::create_directories(g.root);
    std::ofstream(g.root / "KEPT1.omsave") << "a file of the player";
    const std::string slot = bytes_of(g.root / "SAVE10.omsave");
    const std::string own = bytes_of(g.root / "KEPT1.omsave");
    const Ids old_rules = s.sidecar->options;
    const auto old_game = bytes_now(s);
    CHECK(app::next_kept_file(s.save_dir).filename() == "KEPT2.omsave");
    const Ids changed = turned(turned(old_rules, "fix.ui.spy_points"), "fix.economy.job_memory");
    REQUIRE(app::change_running_rules(s, changed).empty());
    CHECK(s.sidecar->options == changed);
    CHECK(bytes_of(g.root / "SAVE10.omsave") == slot);
    CHECK(bytes_of(g.root / "KEPT1.omsave") == own);
    // The copy is the game of before, with its rules, and its name says what it is.
    const fs::path copy = g.root / "KEPT2.omsave";
    REQUIRE(fs::exists(copy));
    CHECK(app::read_save_slot(copy, 1).name == "Before the rules were changed");
    auto back = loaded(copy, g.options.data_dir, tables());
    CHECK(back->sidecar->options == old_rules);
    auto as_kept = save::load_save_with_sidecar(copy);
    REQUIRE(as_kept.has_value());
    CHECK(as_kept->save.players[0].treasury_bc == s.save->players[0].treasury_bc);
    CHECK(old_game.size() == bytes_now(s).size());
    // He plays on and saves over the state of before: the copy is the end of the way with the old rules and stays.
    for (int turn = 0; turn < 12; ++turn) {
        auto next = std::make_shared<save::SaveFile>(*s.save);
        next->header.stardate_x10 = static_cast<std::uint16_t>(next->header.stardate_x10 + 1);
        s.save = next;
        s.journal.push_back(std::format("{} tax-rate 0 {}", next->header.stardate_x10, turn));
        REQUIRE(app::write_auto_save(s).empty());
    }
    CHECK(fs::exists(copy));
    // The message log tells it.
    CHECK(std::ranges::any_of(s.log.events(), [](const TurnEvent& e) { return e.text.find("KEPT2") != e.text.npos; }));
}

TEST_CASE("running rules: without a copy nothing changes (#1094)", "[app][rules][running][saves]") {
    Game g = remake_game("rules-no-copy");
    app::Session& s = g.session;
    const Ids rules = s.sidecar->options;
    const auto before = s.save;
    s.save_dir.clear();
    const fs::path file = g.root.parent_path() / "no-folder", full = g.root.parent_path() / "full";
    std::ofstream(file) << "x";
    // The player reads the sentences of every other save, nothing of the system (#2239).
    const auto refused = [&](const std::string& english, const std::string& german) {
        for (const Language language : {Language::english, Language::german}) {
            s.language = language;
            const std::string told = app::change_running_rules(s, turned(rules, "fix.ui.spy_points"));
            INFO(told);
            CHECK(told.starts_with(language == Language::german ? "Das Spiel konnte nicht gespeichert werden"
                                                                : "The game could not be saved"));
            CHECK(told.find(language == Language::german ? german : english) != std::string::npos);
            for (const char* technical : {"cannot create", "cannot write", "no free number", "read back"}) {
                CHECK(told.find(technical) == std::string::npos);
            }
        }
        s.language = Language::english;
    };
    refused("there is no save folder", "keinen Ordner");
    s.save_dir = file;  // a file stands where the folder should be
    refused("the save folder cannot be reached", "nicht erreichbar");
    s.save_dir = full;
    {
        const DiskFullAfter disk(100);
        refused("Perhaps the disk is full, or KEPT1.omsave is", "Datenträger voll, oder KEPT1.omsave ist");
    }
    CHECK(fs::is_empty(full));
    for (int n = 1; n <= app::kMostNumbers; ++n) {
        std::ofstream(full / std::format("KEPT{}.omsave", n)) << "x";
    }
    refused("there are 99 kept games already", "Es gibt schon 99 aufgehobene Partien");
    CHECK(s.sidecar->options == rules);
    CHECK(s.save == before);
}

TEST_CASE("running rules: orders from before cannot be taken back, and nothing old is remembered (#1094)",
          "[app][rules][running]") {
    const fs::path dir = unique_root("rules-undo") / "saves";
    const auto game = loaded(made_up_game(dir), make_galaxy_data("rules-undo-data").string(), tables());
    app::Session& s = *game;
    s.save_dir = dir;
    REQUIRE(app::store_import_rules(s, recommended()));
    through_the_windows(s);
    s.undo.observe(s);
    REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = 20}}).ok());
    s.undo.observe(s);
    REQUIRE(s.undo.size() == 1);
    const std::uint64_t revision = s.revision;
    REQUIRE(app::change_running_rules(s, turned(s.sidecar->options, "fix.economy.job_memory")).empty());
    s.undo.observe(s);
    CHECK(s.undo.size() == 0);
    CHECK(s.undo.end() == app::UndoEnd::rules);
    CHECK_FALSE(app::undo_end_text(app::UndoEnd::rules, true).empty());
    CHECK(s.revision > revision);  // the map is drawn anew
    CHECK(s.remembered_jobs.of == nullptr);
    CHECK(save::journal_is_whole(s.journal));
    CHECK(s.journal.back().find(" rules ") != std::string::npos);
}

TEST_CASE("running rules: many changes in one turn cost the oldest copy, never a newer one (#1094)",
          "[app][rules][running][saves]") {
    Game g = remake_game("rules-many");
    app::Session& s = g.session;
    constexpr int kChanges = 7;
    for (int n = 1; n <= kChanges; ++n) {
        REQUIRE(app::change_running_rules(s, turned(s.sidecar->options, "fix.ui.spy_points")).empty());
        // The files get other times also where the clock is coarse.
        const fs::path newest = app::kept_files(s.save_dir).front();
        const auto now = fs::file_time_type::clock::now();
        for (const fs::path& file : app::kept_files(s.save_dir)) {
            fs::last_write_time(file, file == newest ? now : fs::last_write_time(file) - std::chrono::seconds(10));
        }
    }
    // The states tell by their journals how many changes lay behind them: the last five are there.
    std::vector<std::size_t> behind;
    for (const fs::path& file : app::kept_files(s.save_dir)) {
        const auto kept = save::load_save_with_sidecar(file);
        REQUIRE(kept.has_value());
        REQUIRE(kept->sidecar.has_value());
        behind.push_back(kept->sidecar->journal.size());
    }
    std::ranges::sort(behind);
    REQUIRE(behind.size() == app::kStatesOfGame);
    const std::size_t last = s.journal.size() - 1;
    for (std::size_t k = 0; k < behind.size(); ++k) {
        CHECK(behind[k] == last - (behind.size() - 1 - k));
    }
}

TEST_CASE("running rules: sums that were stored under the old rules are worked out anew (#1094)",
          "[app][rules][running]") {
    const fs::path dir = unique_root("rules-sums") / "saves";
    const std::string data = make_galaxy_data("rules-sums-data").string();
    for (const std::string_view id :
         {"fix.economy.food_from_production", "fix.economy.job_memory", "fix.ui.spy_points"}) {
        INFO(id);
        const auto s = loaded(made_up_game(dir), data, tables());
        s->save_dir = dir;
        REQUIRE(app::store_import_rules(*s, recommended()));
        through_the_windows(*s);
        // The stored income of every empire is a wrong one: whoever calculates finds the right one.
        auto wrong = save::to_turn_state(*s->save, "game");
        REQUIRE(wrong.has_value());
        constexpr int kNetIncome = 0xB2, kWrong = 1234;
        for (int p = 0; p < wrong->num_players; ++p) {
            wrong->players.w16(p, kNetIncome, kWrong);
        }
        auto next = std::make_shared<save::SaveFile>(*s->save);
        REQUIRE_FALSE(save::apply_turn_state(*next, *wrong, "game").has_value());
        s->save = std::move(next);
        const Ids rules = turned(s->sidecar->options, id);
        REQUIRE(app::change_running_rules(*s, rules).empty());
        const auto after = save::to_turn_state(*s->save, "game");
        REQUIRE(after.has_value());
        const bool counts = id.starts_with("fix.economy.");
        const auto new_rules = app::rules_of_file(*s, rules, {}, true);
        for (int p = 0; p < after->num_players; ++p) {
            sim::recalculate_empire(*wrong, *new_rules, p);
            CHECK((after->players.i16(p, kNetIncome) == kWrong) == !counts);
            CHECK((after->players.i16(p, kNetIncome) == wrong->players.i16(p, kNetIncome)) == counts);
        }
    }
}

TEST_CASE("running rules: at one computer the next player still hears of the fleets of this turn (#1094, #1170)",
          "[app][rules][running][hotseat]") {
    constexpr int kShipKind = 0x11, kShipStar = 0x65, kShipX = 0x67, kShipY = 0x69;
    const fs::path dir = unique_root("rules-seats") / "saves";
    const auto s = std::make_unique<app::Session>();
    s->rules = tables();
    s->files = std::make_unique<content::DataFiles>(make_galaxy_data("rules-seats-data"));
    REQUIRE(s->files->error().empty());
    app::open_assets(*s);
    s->program_mode = save::SidecarMode::modern;
    s->comforts = ComfortFeatures{};
    s->first_of_april = false;
    auto game = save::read_save_file(made_up_game(dir, 2));
    REQUIRE(game.has_value());
    s->save = std::make_shared<const save::SaveFile>(std::move(*game));
    s->save_name = "game";
    s->save_dir = dir;
    s->in_game = true;
    REQUIRE(app::hotseat_game(*s));
    REQUIRE(app::store_import_rules(*s, recommended()));
    const auto sit = [&](std::uint16_t empire) {
        const auto map = app::take_seat(*s, empire, "game");
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
    };
    for (const std::uint16_t empire : {std::uint16_t{0}, std::uint16_t{1}}) {
        sit(empire);
        through_the_windows(*s);
        (void)app::finish_seat(*s);
    }
    CHECK(app::rules_fixed_now(*s, true));  // somebody has ended the turn
    REQUIRE(next_turn(*s).empty());
    // A warship of a computer player has come to the home of the second human.
    auto state = save::to_turn_state(*s->save, "game");
    REQUIRE(state.has_value());
    int home = -1;
    for (std::uint16_t c = 0; c < s->save->header.colony_slot_high_water && home < 0; ++c) {
        home = s->save->colonies[c].owner == 1 ? s->save->planets[s->save->colonies[c].planet].star : -1;
    }
    REQUIRE(home >= 0);
    bool sent = false;
    for (int i = 0; i < state->num_ships && !sent; ++i) {
        if (state->ships.u8(i, kShipOwner) == 2 && state->ships.u8(i, kShipMode) == 0 &&
            state->ships.u8(i, kShipKind) == 0) {
            state->ships.w16(i, kShipStar, home);
            state->ships.w16(i, kShipX, s->save->stars[static_cast<std::size_t>(home)].x);
            state->ships.w16(i, kShipY, s->save->stars[static_cast<std::size_t>(home)].y);
            sent = true;
        }
    }
    REQUIRE(sent);
    auto next = std::make_shared<save::SaveFile>(*s->save);
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "game").has_value());
    s->save = std::move(next);
    // The first human sits down first and changes a rule; then the second one looks at his turn.
    sit(0);
    through_the_windows(*s);
    INFO((app::rules_fixed_now(*s, true) ? std::string{app::rules_fixed_now(*s, true)->en} : ""));
    CHECK(app::change_running_rules(*s, turned(s->sidecar->options, "fix.ui.spy_points")) == "");
    const auto fleets_told = [&] {
        return std::ranges::count_if(s->log.events(), [](const TurnEvent& e) { return e.kind == EventKind::fleet; });
    };
    sit(1);
    CHECK(fleets_told() == 1);
    CHECK(std::ranges::any_of(s->log.events(), [](const TurnEvent& e) { return e.text.starts_with("Rules changed"); }));
    // Another change after his look: nothing is told twice.
    through_the_windows(*s);
    CHECK(app::change_running_rules(*s, turned(s->sidecar->options, "fix.ui.spy_points")) == "");
    sit(0);
    sit(1);
    CHECK(fleets_told() == 1);
}

TEST_CASE("running rules: what a newer program has off stays in the save (#1094, #936)", "[app][rules][running]") {
    Game g = remake_game("rules-tomorrow");
    app::Session& s = g.session;
    s.sidecar->options.emplace_back("-fix.day.after_tomorrow");
    s.sidecar->newer_options = {"fix.ui.score_icons"};
    const Ids rules = recommended();
    REQUIRE(app::change_running_rules(s, turned(rules, "fix.ui.spy_points")).empty());
    CHECK(std::ranges::count(s.sidecar->options, "-fix.day.after_tomorrow") == 1);
    CHECK(s.sidecar->newer_options.empty());  // he has seen the list
}

TEST_CASE("running rules: what a newer program has on stays in the save, and the others can change (#1094, #936)",
          "[app][rules][running]") {
    Game g = remake_game("rules-tomorrow-on");
    app::Session& s = g.session;
    const std::string unknown = "fix.of.tomorrow";
    s.sidecar->options.insert(s.sidecar->options.begin(), unknown);
    const auto there = [&](const Ids& ids) { return std::ranges::count(ids, unknown); };
    const Ids rules = recommended();
    REQUIRE(app::change_running_rules(s, turned(rules, "fix.ui.spy_points")).empty());
    CHECK_FALSE(app::rule_option_on(s, "fix.ui.spy_points"));
    CHECK(there(s.sidecar->options) == 1);
    // The same change again is none, and the way back works, too; the copy before it has the unknown one.
    const auto made = s.save;
    REQUIRE(app::change_running_rules(s, turned(rules, "fix.ui.spy_points")).empty());
    CHECK(s.save == made);
    REQUIRE(app::change_running_rules(s, rules).empty());
    CHECK(there(s.sidecar->options) == 1);
    const auto kept = save::load_save_with_sidecar(app::kept_files(s.save_dir).front());
    REQUIRE(kept.has_value());
    REQUIRE(kept->sidecar.has_value());
    CHECK(there(kept->sidecar->options) == 1);
}

TEST_CASE("running rules: the window does not show what only a newer program knows (#1094, needs MOO2_LBX_DIR)",
          "[app][rules][running][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("set MOO2_LBX_DIR to the folder with the player's game files");
    }
    const fs::path dir = unique_root("rules-unknown") / "saves";
    const auto s = loaded(made_up_game(dir), data, tables());
    s->save_dir = dir;
    s->in_game = true;
    REQUIRE(app::store_import_rules(*s, recommended()));
    through_the_windows(*s);
    s->sidecar->options.emplace_back("fix.of.tomorrow");
    auto window = app::open_rules_of_settings(*s, ui::RulesPage::fixes, nullptr);
    REQUIRE(window.has_value());
    auto& rules = dynamic_cast<ui::RulesScreen&>(**window);
    REQUIRE(rules.use() == ui::RulesUse::running);
    CHECK(std::ranges::count(rules.state().enabled, "fix.of.tomorrow") == 0);
    // Everything recommended is on already: a click on that preset finds nothing that stays another way.
    rules.set_preset(sim::RulePreset::recommended);
    CHECK(rules.state().note.empty());
}

TEST_CASE("running rules: two changes in one turn of a very long game keep both copies (#1094)",
          "[app][rules][running][saves]") {
    Game g = remake_game("rules-long");
    app::Session& s = g.session;
    // More orders than a save holds: the oldest are missing in it, so they tell nothing about the way.
    const std::string order = "35001 " + std::string(200, 'x');
    s.journal.assign(save::kRemakeMaxTextSection / order.size() + 1, order);
    REQUIRE_FALSE(save::journal_is_whole(s.journal));
    const Ids first = s.sidecar->options;
    const Ids second = turned(first, "fix.ui.spy_points");
    REQUIRE(app::change_running_rules(s, second).empty());
    REQUIRE(app::kept_files(s.save_dir).size() == 1);
    REQUIRE(app::change_running_rules(s, turned(second, "fix.ui.score_icons")).empty());
    std::vector<Ids> kept;
    for (const fs::path& file : app::kept_files(s.save_dir)) {
        const auto save = save::load_save_with_sidecar(file);
        REQUIRE(save.has_value());
        REQUIRE(save->sidecar.has_value());
        kept.push_back(save->sidecar->options);
    }
    CHECK(kept.size() == 2);
    CHECK(std::ranges::count(kept, first) == 1);
    CHECK(std::ranges::count(kept, second) == 1);
}

TEST_CASE("running rules: what came later is new until he has looked, also after loading (S150, needs MOO2_LBX_DIR)",
          "[app][rules][running][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("set MOO2_LBX_DIR to the folder with the player's game files");
    }
    // A game of before: one of today's repairs is neither on nor named as left out.
    const std::string later = "fix.colony.refit_taken_back";
    const fs::path dir = unique_root("rules-new") / "saves";
    const auto first = loaded(made_up_game(dir), data, tables());
    first->save_dir = dir;
    first->in_game = true;
    REQUIRE(app::store_import_rules(*first, turned(recommended(), later)));
    first->sidecar->newer_options = {later};
    through_the_windows(*first);
    const fs::path file = dir / "NEW.omsave";
    REQUIRE(app::write_game_save(*first, *first->save, file).empty());
    const auto window_of = [](app::Session& s) {
        auto window = app::open_rules_of_settings(s, ui::RulesPage::fixes, nullptr);
        REQUIRE(window.has_value());
        return std::move(*window);
    };
    const auto notes = [](const ui::Screen& window) {
        return dynamic_cast<const ui::RulesScreen&>(window).side_notes().size();
    };
    // Loaded and not looked at: still new, also in the next save.
    const auto second = loaded(file, data, tables());
    CHECK(second->sidecar->newer_options == Ids{later});
    // Not possible now: he only reads, and it stays new.
    second->pending_reports.emplace_back("read me");
    CHECK(window_of(*second) != nullptr);
    CHECK(second->sidecar->newer_options == Ids{later});
    second->pending_reports.clear();
    through_the_windows(*second);
    // The window shows it once; closed with Cancel it is known, and nothing was switched on.
    const auto window = window_of(*second);
    CHECK(notes(*window) == 1);
    CHECK(notes(*window_of(*second)) == 0);
    CHECK_FALSE(app::rule_option_on(*second, later));
    REQUIRE(app::write_game_save(*second, *second->save, file).empty());
    const auto third = loaded(file, data, tables());
    CHECK(third->sidecar->newer_options.empty());
    CHECK(notes(*window_of(*third)) == 0);
    CHECK_FALSE(app::rule_option_on(*third, later));
}

// ---- games that are played on
// ------------------------------------------------------------------------------------------

namespace {

// What one game with changes in its middle has shown.
struct Proof {
    std::string fault{};
    int turns = 0;
    int flying = 0;        // at a change: ships under way
    int with_pilot = 0;    // of them those with an officer
    int queued_ships = 0;  // being built or refitted
    // The game after the turns with the switch the other way, to compare with one in which nothing was changed.
    std::vector<std::uint8_t> halfway{};
};

// Counts what was in the middle of something at a change.
void look_at_game(const app::Session& s, Proof& proof) {
    auto state = save::to_turn_state(*s.save, "game");
    REQUIRE(state.has_value());
    for (int i = 0; i < state->num_ships; ++i) {
        const int mode = state->ships.u8(i, kShipMode);
        if ((mode == 1 || mode == 2) && state->ships.u8(i, kShipOwner) < state->num_players) {
            ++proof.flying;
            proof.with_pilot += state->ships.i16(i, kShipOfficer) >= 0 ? 1 : 0;
        }
        proof.queued_ships += mode == kModeQueued ? 1 : 0;
    }
}

// The rules become `wanted`; then the game is saved, loaded by another program, and both play the next turn alike.
// `really` = false: the same without a change.
void change(app::Session& s, const Ids& wanted, const std::string& data, const fs::path& dir, Proof& proof,
            bool really) {
    through_the_windows(s);
    look_at_game(s, proof);
    if (!really) {
        give_orders(s, 3);
        proof.fault = next_turn(s);
        ++proof.turns;
        return;
    }
    if (std::string why = app::change_running_rules(s, wanted); !why.empty()) {
        proof.fault = "not changed: " + why;
        return;
    }
    const fs::path file = dir / "AFTER.omsave";
    if (std::string why = app::write_game_save(s, *s.save, file); !why.empty()) {
        proof.fault = "not saved: " + why;
        return;
    }
    const auto other = loaded(file, data, tables());
    through_the_windows(*other);
    if (other->sidecar->options != s.sidecar->options) {
        proof.fault = "the loaded game has other rules";
        return;
    }
    if (bytes_now(*other) != bytes_now(s)) {
        proof.fault = "the loaded game is another one";
        return;
    }
    give_orders(s, 3);
    give_orders(*other, 3);
    const std::string first = next_turn(s);
    const std::string second = next_turn(*other);
    ++proof.turns;
    if (!first.empty() || !second.empty()) {
        proof.fault = std::format("the turn after the change: '{}', loaded: '{}'", first, second);
    } else if (bytes_now(*other) != bytes_now(s)) {
        proof.fault = "the turn after the change is another one in the loaded game";
    }
}

void play(app::Session& s, int turns, Proof& proof) {
    for (int turn = 0; turn < turns && proof.fault.empty() && !s.game_end; ++turn) {
        through_the_windows(s);
        give_orders(s, static_cast<std::uint32_t>(turn * 5));
        give_large_orders(s, static_cast<std::uint32_t>(turn));
        if (std::string error = next_turn(s); !error.empty()) {
            proof.fault = std::format("turn {} (stardate {}): {}", proof.turns, s.save->header.stardate_x10, error);
        }
        ++proof.turns;
    }
}

// The recording is played from its beginning over both changes to its end.
void watch(const app::Session& s, Proof& proof) {
    if (!proof.fault.empty()) {
        return;
    }
    auto player = app::ReplayPlayer::open(s);
    if (!player) {
        proof.fault = "recording: " + player.error();
        return;
    }
    if (!(*player)->go_to((*player)->turns() - 1) || !(*player)->problem().empty()) {
        proof.fault = "recording: " + (*player)->problem();
        return;
    }
    while ((*player)->step()) {
    }
    if (!(*player)->problem().empty()) {
        proof.fault = "recording: " + (*player)->problem();
    } else if ((*player)->session().sidecar->options != s.sidecar->options) {
        proof.fault = "recording: it ends with other rules";
    } else if (bytes_now((*player)->session()) != bytes_now(s)) {
        proof.fault = "recording: it ends with another game";
    } else if (!(*player)->go_to(0) || !(*player)->go_to((*player)->turns() / 2) || !(*player)->problem().empty()) {
        proof.fault = "recording: jumping back over the change: " + (*player)->problem();
    }
}

// What is played: with the changes, or the same game without them, up to the second one or to its end.
enum class Way : std::uint8_t { changed, plain_half, plain };

// `other` and back again in the middle of the game, `turns` turns after each.
Proof prove(app::Session& s, const Ids& other, int turns, const std::string& data, const fs::path& dir,
            Way way = Way::changed) {
    Proof proof;
    const Ids own = s.sidecar->options;
    s.save_dir = dir;
    play(s, 2, proof);
    for (const Ids* rules : {&other, &own}) {
        if (proof.fault.empty() && !s.game_end) {
            change(s, *rules, data, dir, proof, way == Way::changed);
        }
        play(s, turns - 1, proof);
        if (rules == &other) {
            proof.halfway = bytes_now(s);
            if (way == Way::plain_half) {
                return proof;
            }
        }
    }
    if (way == Way::changed) {
        watch(s, proof);
    }
    return proof;
}

// Everybody knows everybody and is at war, with money for ships: battles all the time.
void all_at_war(save::SaveFile& game) {
    constexpr std::size_t kContact = 0x584, kTreaty = 0x627, kGone = 0x24;
    constexpr std::uint8_t kWar = 4, kMoneyHigh = 0x10;  // about 4,000 BC
    const std::size_t empires = std::min<std::size_t>(game.player_count, 8);
    for (std::size_t p = 0; p < empires; ++p) {
        auto& raw = game.players[p].raw;
        for (std::size_t other = 0; other < empires; ++other) {
            if (other != p && raw[kGone] == 0 && game.players[other].raw[kGone] == 0) {
                raw[kContact + other] = 1;
                raw[kTreaty + other] = kWar;
            }
        }
        raw[static_cast<std::size_t>(kTreasury)] = 0;
        raw[static_cast<std::size_t>(kTreasury) + 1] = kMoneyHigh;
        raw[static_cast<std::size_t>(kTreasury) + 2] = 0;
        raw[static_cast<std::size_t>(kTreasury) + 3] = 0;
    }
}

// Every open switch the other way round than in the list.
Ids all_open_turned(const Ids& rules) {
    Ids out = rules;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        const bool fits =
            std::ranges::none_of(out, [&](const std::string& on) { return sim::exclude_each_other(on, d.id); });
        if (sim::running_mark(d.id) == sim::RunningMark::open && fits) {  // one way of a rule with several
            out = turned(std::move(out), d.id);
        }
    }
    return out;
}

}  // namespace

TEST_CASE("running rules: all open ones change at once and back, saved, loaded and watched (#1094)",
          "[app][rules][running][replay]") {
    const std::string data = make_galaxy_data("rules-all-data").string();
    const fs::path dir = unique_root("rules-all") / "saves";
    const auto s = loaded(made_up_game(dir), data, tables());
    REQUIRE(app::store_import_rules(*s, recommended()));
    const Proof proof = prove(*s, all_open_turned(recommended()), 12, data, dir);
    INFO(proof.fault);
    CHECK(proof.fault.empty());
    CHECK(proof.turns == 26);
    CHECK(app::kept_files(dir).size() == 2);  // one copy for each change
}

TEST_CASE("running rules: no turn is paid twice or not at all (#1094)", "[app][rules][running]") {
    // fix.turn.economy_step_first moves the income to another place in the turn. Nobody spends anything here, so the
    // treasury changes in every turn by the income as it stood before that turn or as it stands after it.
    constexpr std::string_view kMoved = "fix.turn.economy_step_first";
    constexpr int kNetIncome = 0xB2;
    const std::string data = make_galaxy_data("rules-money-data").string();
    const fs::path dir = unique_root("rules-money") / "saves";
    const auto s = loaded(made_up_game(dir), data, tables());
    s->save_dir = dir;
    REQUIRE(app::store_import_rules(*s, recommended()));
    const auto money = [&] {
        const auto state = save::to_turn_state(*s->save, "game");
        REQUIRE(state.has_value());
        return std::pair{static_cast<std::int32_t>(state->players.u32(s->viewer, kTreasury)),
                         static_cast<std::int32_t>(state->players.i16(s->viewer, kNetIncome))};
    };
    int seen = 0;
    for (int turn = 0; turn < 24; ++turn) {
        through_the_windows(*s);
        if (turn % 4 == 3) {
            REQUIRE(app::change_running_rules(*s, turned(s->sidecar->options, kMoved)).empty());
        }
        const auto [before, due] = money();
        REQUIRE(next_turn(*s).empty());
        const auto [after, next_due] = money();
        INFO("turn " << turn << ": " << before << " -> " << after << ", income " << due << " -> " << next_due);
        CHECK((after - before == due || after - before == next_due));
        seen += due != 0 ? 1 : 0;
    }
    CHECK(seen > 12);
}

// The proof with real games: OPENMOO2_RUNNING_RULES_PART "3/8" plays the third of eight parts of the open switches, so
// that eight programs share the work. Every switch plays at least three games, and more until one was seen in which it
// did something; what is only shown never does. Every second game has its battles on the battle screen (AUTO).
TEST_CASE("running rules: every open switch in the middle of the player's games (#1094)", "[.running-rules]") {
    constexpr std::size_t kFewest = 3, kMost = 30;
    constexpr int kEnoughTurns = 40;
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (data.empty() || saves.empty()) {
        SKIP("set MOO2_LBX_DIR and MOO2_SAVE_DIR to the player's data and saves");
    }
    std::size_t part = 1;
    std::size_t parts = 1;
    if (const std::string wanted = content::environment_variable("OPENMOO2_RUNNING_RULES_PART"); !wanted.empty()) {
        const std::size_t slash = wanted.find('/');
        REQUIRE(slash != std::string::npos);
        (void)std::from_chars(wanted.data(), wanted.data() + slash, part);
        (void)std::from_chars(wanted.data() + slash + 1, wanted.data() + wanted.size(), parts);
        REQUIRE((part >= 1 && part <= parts));
    }
    std::vector<fs::path> files;
    for (const fs::directory_entry& entry : fs::directory_iterator(content::from_utf8(saves))) {
        if (entry.path().extension() == ".GAM") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());
    std::size_t step = 29;  // from one game to the next, so that all come once
    while (std::gcd(step, files.size()) != 1) {
        ++step;
    }
    // What is changed: each open switch by itself, then all at once, then everything off.
    std::vector<std::pair<std::string, Ids>> cases;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        if (sim::running_mark(d.id) == sim::RunningMark::open) {
            cases.emplace_back(d.id, turned(recommended(), d.id));
        }
    }
    cases.emplace_back("all open ones turned", all_open_turned(recommended()));
    cases.emplace_back("none", sim::with_open_ones(sim::rule_option_registry(), recommended(), {}));
    const fs::path work = unique_root(std::format("running-rules-{}", part));
    for (std::size_t k = part - 1; k < cases.size(); k += parts) {
        const auto& [name, rules] = cases[k];
        INFO(name);
        std::size_t games = 0;
        std::size_t mattered = 0;  // games in which the switch did something
        Proof sum;
        std::string fault;
        for (std::size_t tried = 0; tried < files.size() && games < kMost && fault.empty(); ++tried) {
            if (games >= kFewest && mattered > 0) {
                break;
            }
            const fs::path& from = files[(k * 11 + tried * step) % files.size()];
            const fs::path dir = work / std::format("case-{}", k);
            const auto played = [&, tactical = tried % 2 == 0](Way way) -> std::optional<Proof> {
                fs::remove_all(dir);
                fs::create_directories(dir);
                const fs::path game = dir / "GAME.GAM";
                auto file = save::read_save_file(from);
                REQUIRE(file.has_value());
                if (tactical) {
                    file->header.raw[save::kTacticalOffOffset] = 0;
                    all_at_war(*file);
                }
                REQUIRE(save::write_original_save_file(game, *file).has_value());
                const auto s = loaded_if(game, data, tables());
                if (s == nullptr || s->turn || app::hotseat_game(*s) || !app::store_import_rules(*s, recommended())) {
                    return std::nullopt;
                }
                return prove(*s, rules, 25, data, dir, way);
            };
            // The same game twice: with the change, and without.
            std::array<std::optional<Proof>, 2> seen{played(Way::changed), std::nullopt};
            if (seen[0] && !seen[0]->fault.empty()) {
                if (const auto plain = played(Way::plain); plain && plain->fault == seen[0]->fault) {
                    std::cout << std::format("also without a change|{}|{}|{}\n", name, from.filename().string(),
                                             plain->fault)
                              << std::flush;
                    continue;  // the change has nothing to do with it
                }
            } else if (seen[0] && seen[0]->turns >= kEnoughTurns) {
                seen[1] = played(Way::plain_half);
            }
            fs::remove_all(dir);
            if (!seen[0] || (seen[0]->turns < kEnoughTurns && seen[0]->fault.empty())) {
                continue;  // the game ends too soon
            }
            ++games;
            mattered += seen[1] && seen[1]->halfway != seen[0]->halfway ? 1U : 0U;
            sum.turns += seen[0]->turns;
            sum.flying += seen[0]->flying;
            sum.with_pilot += seen[0]->with_pilot;
            sum.queued_ships += seen[0]->queued_ships;
            if (!seen[0]->fault.empty()) {
                fault = std::format("{}{}: {}", from.filename().string(), tried % 2 == 0 ? " (battle screen)" : "",
                                    seen[0]->fault);
            }
        }
        std::cout << std::format(
                         "{}|{}|{} games|{} turns|did something in {}|{} flying|{} with officer|{} in work|{}\n",
                         fault.empty() ? "ok" : "FAULT", name, games, sum.turns, mattered, sum.flying, sum.with_pilot,
                         sum.queued_ships, fault)
                  << std::flush;
        CHECK(games >= kFewest);
        INFO(fault);
        CHECK(fault.empty());
    }
}

TEST_CASE("running rules: after turn 30,535 the map, the list of saves and the log count on (#1464)",
          "[app][saves][date]") {
    constexpr std::uint32_t kDate = 65536;  // turn 30,537: the header's 16 bits have run over
    const auto run_over = [](app::Session& s) {
        auto late = std::make_shared<save::SaveFile>(*s.save);
        late->header.stardate_x10 = 0;
        late->header.raw[save::kStardateHighOffset] = 1;
        s.save = late;
    };
    Game g = remake_game("date-beyond");
    app::Session& s = g.session;
    run_over(s);
    auto view = app::session_galaxy_view(s);
    REQUIRE(view);
    CHECK(view->stardate_x10 == kDate);
    REQUIRE(app::save_to_slot(s, 3, "late").empty());
    const app::SaveSlot slot = app::list_saves(s).front().slots[2];
    CHECK(slot.stardate_x10 == kDate);
    auto back = loaded(slot.file, g.options.data_dir, tables());
    view = app::session_galaxy_view(*back);
    REQUIRE(view);
    CHECK(view->stardate_x10 == kDate);
    // A new line of the message log and of the journal.
    REQUIRE(app::change_running_rules(s, turned(s.sidecar->options, "fix.ui.spy_points")).empty());
    REQUIRE_FALSE(s.log.events().empty());
    CHECK(s.log.events().back().turn == static_cast<std::int32_t>(kDate) - 35000);
    CHECK(s.journal.back().starts_with("65536 "));
    // Classic as the original, seen in it: 6553.6 on the map and in the list of saves (#1639).
    Game classic = running_game("date-beyond-classic", save::SidecarMode::classic);
    run_over(classic.session);
    view = app::session_galaxy_view(classic.session);
    REQUIRE(view);
    CHECK(view->stardate_x10 == kDate);
    REQUIRE(app::save_to_slot(classic.session, 3, "late").empty());
    CHECK(app::list_saves(classic.session).front().slots[2].stardate_x10 == kDate);
}

namespace {

constexpr int kDesignsAt = 0x326, kDesignBytes = 99, kPriceAt = 0x5E, kPictureAt = 0x5C;
constexpr int kBefore = 31, kBehind = 66;  // a weapon's own field and the one behind it (research_repeat_test.cpp)
constexpr int kNoPrice = 9999;

// The player record of empire `p`: a human or a computer empire that has a weapon, and in the field behind it one of
// its technologies, so the field counts with the rule of one technology at a time and does not without it. Every
// design slot holds ten of that weapon and a price no rules give.
void arm(sim::TurnState& t, const content::GameRules& tables, int p, bool human, bool further) {
    const int weapon_tech = tables.research.field_apps[kBefore][0];
    int weapon = 0;
    for (int k = 1; k < 46 && weapon == 0; ++k) {
        weapon = tables.design.weapon[static_cast<std::size_t>(k)][0] == weapon_tech ? k : 0;
    }
    REQUIRE(weapon > 0);
    t.players.w8(p, 0x24, 0);
    t.players.w8(p, 0x28, human ? 100 : 1);
    t.players.w8(p, 0x8B5, 0);  // no free research
    t.players.w8(p, 0xC4 + kBefore, 3);
    t.players.w8(p, 0x117 + weapon_tech, 3);
    t.players.w8(p, 0xC4 + kBehind, further ? 2 : 0);
    t.players.w8(p, 0x117 + tables.research.field_apps[kBehind][0], further ? 3 : 1);
    for (int slot = 0; slot < 6; ++slot) {
        const int at = kDesignsAt + kDesignBytes * slot;
        for (int b = 0; b < kDesignBytes; ++b) {
            t.players.w8(p, at + b, 0);
        }
        t.players.w8(p, at, 'A' + slot);
        t.players.w8(p, at + 0x10, std::min(slot, 5));  // hull
        t.players.w8(p, at + 0x1C, weapon);
        t.players.w8(p, at + 0x1C + 2, 10);
        t.players.w8(p, at + 0x1C + 4, 0x0F);
        t.players.w8(p, at + kPictureAt, 3);
        t.players.w16(p, at + kPriceAt, kNoPrice);
    }
}

// The price of each slot under these rules, worked out as the design screen does: with the empire's own technologies.
std::vector<int> prices_due(const app::Session& s, const Ids& rules, int p) {
    auto t = save::to_turn_state(*s.save, "game");
    REQUIRE(t.has_value());
    const auto turn = app::rules_of_file(s, rules, {}, true);
    sim::DesignState ds;
    ds.players = t->players;
    ds.num_players = t->num_players;
    ds.current = p;
    ds.tactical_off = t->options.tactical_combat_off;
    sim::ShipDesign design(turn->design, ds);
    std::vector<int> out;
    for (int slot = 0; slot < 6; ++slot) {
        const std::int64_t cost = ds.tactical_off == 1 ? design.strategic_design_cost(p, slot)
                                                       : design.cost_of_design(p, design.slot_copy(p, slot));
        out.push_back(static_cast<int>(cost));
    }
    return out;
}

// Empire `p`'s slots as they are stored: the prices, and everything else.
struct Slots {
    std::vector<int> prices{};
    std::vector<int> rest{};
};
Slots stored(const app::Session& s, int p) {
    const auto t = save::to_turn_state(*s.save, "game");
    REQUIRE(t.has_value());
    Slots out;
    for (int slot = 0; slot < 6; ++slot) {
        const int at = kDesignsAt + kDesignBytes * slot;
        out.prices.push_back(t->players.u16(p, at + kPriceAt));
        for (int b = 0; b < kDesignBytes; ++b) {
            if (b != kPriceAt && b != kPriceAt + 1) {
                out.rest.push_back(t->players.u8(p, at + b));
            }
        }
    }
    return out;
}

// A game of two people and computer empires with stored designs.
Game armed_game(const std::string& name, const content::GameRules& tables, bool simple_battles, const Ids& rules) {
    Game g = running_game(name, save::SidecarMode::modern);
    g.session.comforts = ComfortFeatures{};
    REQUIRE(app::store_import_rules(g.session, rules));
    through_the_windows(g.session);
    auto t = save::to_turn_state(*g.session.save, "game");
    REQUIRE(t.has_value());
    REQUIRE(t->num_players >= 3);
    t->options.tactical_combat_off = simple_battles ? 1 : 0;
    t->current_player = 0;
    arm(*t, tables, 0, true, true);
    arm(*t, tables, 1, true, false);
    arm(*t, tables, 2, false, true);
    // A ship in a queue, bought in this turn: its price stands in its own record.
    t->num_ships = std::max(t->num_ships, 1);
    t->ships.w8(0, 0x63, 0);
    t->ships.w16(0, 0x5E, 777);
    t->colonies.w16(0, 0x115, -100 & 0xFFFF);
    t->colonies.w16(0, 0x12C, 40);
    auto next = std::make_shared<save::SaveFile>(*g.session.save);
    REQUIRE_FALSE(save::apply_turn_state(*next, *t, "game").has_value());
    g.session.save = std::move(next);
    return g;
}

}  // namespace

TEST_CASE("running rules: the designs of every person get the price of the new rules, and nothing else (#1982)",
          "[app][rules][running]") {
    const auto tables = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(tables.has_value());
    for (const bool simple : {false, true}) {
        for (const char* option : {"opt.research.repeat_each_tech", "opt.research.repeat_each_tech_half"}) {
            CAPTURE(simple, option);
            Game g = armed_game("rules-prices", *tables, simple, recommended());
            app::Session& s = g.session;
            const Slots computer = stored(s, 2);
            const Slots first = stored(s, 0);
            const Slots second = stored(s, 1);
            const auto seed = save::to_turn_state(*s.save, "game")->rng.seed();
            std::vector<int> before;
            const auto ship_of = [&s] {
                const auto t = save::to_turn_state(*s.save, "game");
                REQUIRE(t.has_value());
                return std::array<int, 3>{t->ships.u16(0, 0x5E), t->colonies.u16(0, 0x115), t->colonies.u16(0, 0x12C)};
            };
            REQUIRE(ship_of() == std::array<int, 3>{777, 0xFF9C, 40});
            // Off to on and back again.
            Ids rules = s.sidecar->options;
            for (const bool on : {true, false}) {
                CAPTURE(on);
                rules = turned(rules, option);
                REQUIRE(app::change_running_rules(s, rules).empty());
                for (const int p : {0, 1}) {
                    CHECK(stored(s, p).prices == prices_due(s, rules, p));
                }
                CHECK(stored(s, 0).rest == first.rest);
                CHECK(stored(s, 1).rest == second.rest);
                CHECK(stored(s, 2).prices == computer.prices);  // until the next technology
                CHECK(stored(s, 2).rest == computer.rest);
                CHECK(ship_of() == std::array<int, 3>{777, 0xFF9C, 40});
                CHECK(save::to_turn_state(*s.save, "game")->rng.seed() == seed);
                if (!simple) {
                    CHECK(stored(s, 0).prices != before);  // the rule makes the weapon cheaper for this empire
                }
                before = stored(s, 0).prices;
            }
        }
    }
}

TEST_CASE("running rules: own prices for the designs repair what was priced with another's technologies (#1982)",
          "[app][rules][running]") {
    const auto tables = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(tables.has_value());
    const Ids without{"opt.research.repeat_each_tech"};
    Game g = armed_game("rules-own-prices", *tables, false, without);
    app::Session& s = g.session;
    const Ids with = turned(s.sidecar->options, "fix.design.own_prices");
    REQUIRE(app::change_running_rules(s, with).empty());
    CHECK(stored(s, 0).prices == prices_due(s, with, 0));
    CHECK(stored(s, 1).prices == prices_due(s, with, 1));
    CHECK(stored(s, 0).prices != stored(s, 1).prices);
    // Switching it off leaves the right prices: they are the original's again from the next technology on.
    const Slots first = stored(s, 1);
    REQUIRE(app::change_running_rules(s, turned(with, "fix.design.own_prices")).empty());
    CHECK(stored(s, 1).prices == first.prices);
}

TEST_CASE("running rules: new design prices at once repair what is stored old (#2089)", "[app][rules][running]") {
    const auto tables = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(tables.has_value());
    const Ids before{"opt.research.repeat_each_tech"};
    Game g = armed_game("rules-research-prices", *tables, false, before);
    app::Session& s = g.session;
    const Ids with = turned(s.sidecar->options, "fix.design.research_prices");
    // The stored price of the second human is not what the design costs now.
    REQUIRE(stored(s, 1).prices != prices_due(s, with, 1));
    REQUIRE(app::change_running_rules(s, with).empty());
    CHECK(stored(s, 1).prices == prices_due(s, with, 1));
}
