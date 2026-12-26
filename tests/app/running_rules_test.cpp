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
#include <optional>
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
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/running_rules.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
using openmoo2::test::make_galaxy_data;
using openmoo2::test::unique_root;
using Ids = std::vector<std::string>;

namespace {

constexpr int kShipMode = 0x64, kShipOfficer = 0x74, kShipOwner = 0x63, kModeQueued = 6;
constexpr int kTreasury = 0x32;
constexpr std::size_t kResearchField = 0x321;

Ids recommended() {
    return sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
}

// `ids` with one switch the other way round.
Ids turned(Ids ids, std::string_view id) {
    if (std::erase(ids, id) == 0) {
        ids.emplace_back(id);
        std::ranges::sort(ids);
    }
    return ids;
}

std::vector<std::uint8_t> bytes_now(const app::Session& s) {
    auto out = save::serialize_save(*s.save, "game");
    REQUIRE(out.has_value());
    return std::move(*out);
}

// The player has looked at everything the turn told and chosen a field: he is on the map with nothing open.
void through_the_windows(app::Session& s) {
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

// Loads a save into a program of its own.
std::unique_ptr<app::Session> loaded(const fs::path& file, const std::string& data,
                                     const std::shared_ptr<const content::GameRules>& tables) {
    auto s = std::make_unique<app::Session>();
    s->rules = tables;
    s->program_mode = save::SidecarMode::modern;
    s->comforts = ComfortFeatures{};
    s->first_of_april = false;
    app::Options options;
    options.load = content::to_utf8(file);
    options.data_dir = data;
    const auto map = app::open_galaxy_map(options, *s);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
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
    CHECK_FALSE(app::change_running_rules(s, turned(rules, "fix.ui.spy_points")).empty());
    // A file stands where the folder should be.
    s.save_dir = g.root.parent_path() / "no-folder";
    std::ofstream(s.save_dir) << "x";
    CHECK_FALSE(app::change_running_rules(s, turned(rules, "fix.ui.spy_points")).empty());
    CHECK(s.sidecar->options == rules);
    CHECK(s.save == before);
}

TEST_CASE("running rules: orders from before cannot be taken back, and nothing old is remembered (#1094)",
          "[app][rules][running]") {
    Game g = remake_game("rules-undo");
    app::Session& s = g.session;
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

// ---- games that are played on
// ------------------------------------------------------------------------------------------

namespace {

// What one game with changes in its middle has shown.
struct Proof {
    std::string fault{};
    int turns = 0;
    int flying = 0;      // at a change: ships under way
    int with_pilot = 0;  // of them those with an officer
    int queued_ships = 0;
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
void change(app::Session& s, const Ids& wanted, const std::string& data, const fs::path& dir, Proof& proof) {
    through_the_windows(s);
    look_at_game(s, proof);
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

// `first` and back again in the middle of the game, `turns` turns after each.
Proof prove(app::Session& s, const Ids& other, int turns, const std::string& data, const fs::path& dir) {
    Proof proof;
    const Ids own = s.sidecar->options;
    s.save_dir = dir;
    play(s, 2, proof);
    for (const Ids* rules : {&other, &own}) {
        if (proof.fault.empty() && !s.game_end) {
            change(s, *rules, data, dir, proof);
        }
        play(s, turns - 1, proof);
    }
    watch(s, proof);
    return proof;
}

// Every open switch the other way round than in the list.
Ids all_open_turned(const Ids& rules) {
    Ids out = rules;
    for (const sim::RuleOptionDef& d : sim::rule_option_registry()) {
        if (sim::running_mark(d.id) == sim::RunningMark::open) {
            out = turned(std::move(out), d.id);
        }
    }
    return out;
}

// A made-up game with five empires, saved as one of the original.
fs::path made_up_game(const fs::path& dir) {
    sim::NewGameSettings settings;
    settings.players = 5;
    settings.galaxy_size = 0;
    settings.tech_level = 2;
    settings.difficulty = 4;
    settings.tactical_combat = true;
    auto built = save::build_new_game_save(test::make_input(settings, 0x1094'0050, test::plain_picks()), "made up");
    REQUIRE(built.has_value());
    built->header.header_u32_0 = save::kFormatVersion;
    const fs::path file = dir / "MADEUP.GAM";
    fs::create_directories(dir);
    REQUIRE(save::write_original_save_file(file, *built).has_value());
    return file;
}

}  // namespace

TEST_CASE("running rules: all open ones change at once and back, saved, loaded and watched (#1094)",
          "[app][rules][running][replay]") {
    const std::string data = make_galaxy_data("rules-all-data").string();
    const fs::path dir = unique_root("rules-all") / "saves";
    const auto s = loaded(made_up_game(dir), data, tables());
    REQUIRE(app::store_import_rules(*s, recommended()));
    const Proof proof = prove(*s, all_open_turned(recommended()), 12, data, dir);
    CHECK(proof.fault.empty());
    INFO(proof.fault);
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
// that eight programs share the work (local measure; scripts are in the issue). Every switch gets a game of its own.
TEST_CASE("running rules: every open switch in the middle of the player's games (#1094)", "[.running-rules][data]") {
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
        const auto began = std::chrono::steady_clock::now();
        const auto& [name, rules] = cases[k];
        INFO(name);
        // A game that somebody still plays and that lasts long enough; the next one when it ends too soon.
        for (std::size_t tried = 0; tried < files.size(); ++tried) {
            const fs::path& from = files[(k * 11 + tried) % files.size()];
            const fs::path dir = work / std::format("case-{}", k);
            fs::remove_all(dir);
            fs::create_directories(dir);
            const fs::path game = dir / "GAME.GAM";
            fs::copy_file(from, game);
            const auto s = loaded(game, data, tables());
            if (s->turn || s->campaign || app::hotseat_game(*s) || !app::store_import_rules(*s, recommended())) {
                continue;
            }
            const Proof proof = prove(*s, rules, 25, data, dir);
            const bool enough = proof.turns >= 40 || !proof.fault.empty();
            if (!enough && tried + 1 < files.size()) {
                continue;
            }
            const auto took =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
            std::cout << std::format("{}|{}|{}|{} turns|{} flying|{} with officer|{} in work|{} ms\n",
                                     proof.fault.empty() ? "ok" : "FAULT", name, from.filename().string(), proof.turns,
                                     proof.flying, proof.with_pilot, proof.queued_ships, took)
                      << std::flush;
            INFO(from.filename().string() << ": " << proof.fault);
            CHECK(proof.fault.empty());
            fs::remove_all(dir);
            break;
        }
    }
}
