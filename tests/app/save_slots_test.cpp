// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's save games (#236, docs/design/save-games.md): the save folder, the slots, saving and loading from
// inside a game. Synthetic data only; every folder is a temporary one.
#include "openmoo2/app/save_slots.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>

#if !defined(_WIN32)
#include <unistd.h>
#endif

#include "../held_file.hpp"
#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/score_screen.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace openmoo2::test::saves;
namespace fs = std::filesystem;

namespace {

// What the screens of a game's end draw (ui/score_screen.hpp), without a picture of the game.
void write_end_pictures(const fs::path& data) {
    constexpr std::size_t kRaceIcons = 171;
    std::vector<formats::Bytes> score(ui::kHallBackground + 1, test::square_picture(1, 3));
    score[ui::kScoreBackground] = score[ui::kHallBackground] = test::single_pixel_screen(10, 10, 1);
    test::write_galaxy_file(data / "SCORE.LBX", test::make_lbx(score));
    test::write_galaxy_file(data / "RACEICON.LBX",
                            test::make_lbx(std::vector<formats::Bytes>(kRaceIcons, test::square_picture(1, 3))));
}

// The session's game as save bytes.
save::Bytes state_of(const app::Session& s) {
    auto bytes = save::serialize_save(*s.save, "state");
    INFO((bytes ? std::string{} : bytes.error().message));
    REQUIRE(bytes.has_value());
    return *bytes;
}

}  // namespace

TEST_CASE("save folder: option, then setting, then the user's folder; a test run has none", "[app][saves]") {
    app::Options options;
    ComfortSettings settings;
    CHECK(app::save_folder(options, settings) == app::default_saves_dir());
    options.headless = true;
    CHECK(app::save_folder(options, settings).empty());
    options.headless = false;
    options.video_driver = "offscreen";  // no --headless, but nobody can see it (#556)
    CHECK(app::save_folder(options, settings).empty());
    settings.save_dir = "from-settings";
    CHECK(app::save_folder(options, settings) == fs::path("from-settings"));
    options.save_dir = "from-option";
    CHECK(app::save_folder(options, settings) == fs::path("from-option"));
}

TEST_CASE("saves: both modes save to a slot and load it again", "[app][saves]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        Game g = running_game(classic ? "openmoo2-slots-classic" : "openmoo2-slots-remake", mode);
        CHECK(app::list_saves(g.session).front().empty());  // a missing folder is an empty list
        const save::Bytes before = state_of(g.session);
        g.session.options.battle = {.fast = true, .missile_warning = false, .grid = true};
        const std::string err = app::save_to_slot(g.session, 3, "My game");
        INFO(err);
        REQUIRE(err.empty());
        CHECK(g.session.options.last_slot == 3);
        CHECK(state_of(g.session) == before);  // saving does not change the running game
        CHECK(fs::exists(g.root / (classic ? "SAVE3.GAM" : "SAVE3.omsave")));
        const auto lists = app::list_saves(g.session);
        REQUIRE(lists.size() == 1);
        const app::SaveSlot& slot = lists.front().slots[2];
        CHECK(slot.state == app::SlotState::ready);
        CHECK(slot.name == "My game");
        CHECK(slot.stardate_x10 == 35001);
        CHECK(slot.remake == !classic);
        CHECK(slot.time.has_value());
        CHECK(lists.front().slots[3].state == app::SlotState::empty);
        // Nothing but the save (and its sidecar) is left in the folder: the temporary file became the save.
        for (const auto& e : fs::directory_iterator(g.root)) {
            CHECK(e.path().filename().string().starts_with("SAVE3"));
        }
        auto loaded = app::load_game(g.options, g.session, slot.file);
        INFO((loaded ? std::string{} : loaded.error()));
        REQUIRE(loaded.has_value());
        CHECK(loaded->map != nullptr);
        CHECK(loaded->rules_window == nullptr);
        CHECK(g.session.game_mode == mode);
        CHECK(g.session.save->header.stardate_x10 == 35001);
        // The battle switches stand in the file, but the loaded game keeps the player's.
        const auto& raw = g.session.save->header.raw;
        const std::array<int, 5> bytes{raw[0xE2], raw[0xE3], raw[0xE4], raw[0xE5], raw[0xE6]};
        CHECK(bytes == std::array<int, 5>{1, 0, 0, 0, 1});
        CHECK(g.session.options.battle.fast);
    }
}

TEST_CASE("saves: Classic keeps the width of the last fleet panel in the file and takes it back (#1758)",
          "[app][saves][classic]") {
    Game g = running_game("openmoo2-slots-panel", save::SidecarMode::classic);
    const auto saved = [&g](std::int32_t width) {
        *g.session.panel_width = width;
        REQUIRE(app::save_to_slot(g.session, 3, "panel").empty());
        return app::list_saves(g.session).front().slots[2].file;
    };
    const auto file = saved(217);  // after a large one
    *g.session.panel_width = 200;  // a fresh start of the program
    REQUIRE(app::load_game(g.options, g.session, file).has_value());
    CHECK(*g.session.panel_width == 217);
    REQUIRE(app::load_game(g.options, g.session, saved(198)).has_value());
    CHECK(*g.session.panel_width == 198);
    CHECK_FALSE(app::load_game(g.options, g.session, g.root / "none.GAM").has_value());
    CHECK(*g.session.panel_width == 198);  // a file that cannot be loaded leaves it alone
}

TEST_CASE("saves: the name defaults to ruler, race and colonies and is cut to the field", "[app][saves]") {
    Game g = running_game("openmoo2-slots-name", save::SidecarMode::modern);
    auto changed = std::make_shared<save::SaveFile>(*g.session.save);
    changed->players[g.session.viewer].leader = "Ann";
    changed->players[g.session.viewer].race = "Testers";
    g.session.save = changed;
    const std::string name = app::default_save_name(g.session);
    CHECK(name.starts_with("Ann, Testers, 0 "));
    REQUIRE(app::save_to_slot(g.session, 1, "").empty());
    CHECK(app::list_saves(g.session).front().slots[0].name == name);
    REQUIRE(app::save_to_slot(g.session, 2, std::string(60, 'x')).empty());
    CHECK(app::list_saves(g.session).front().slots[1].name == std::string(36, 'x'));
    CHECK_FALSE(app::save_to_slot(g.session, 0, "a").empty());
    CHECK_FALSE(app::save_to_slot(g.session, app::kMostSaveSlots + 1, "a").empty());
}

TEST_CASE("saves: the folder of the original game is never written to, its saves load", "[app][saves]") {
    Game g = running_game("openmoo2-slots-original", save::SidecarMode::modern);
    // The folder of the data holds archives, as an installed game does.
    g.session.save_dir = g.data;
    CHECK_FALSE(app::save_folder_problem(g.data).empty());
    CHECK_FALSE(app::save_to_slot(g.session, 1, "a").empty());
    CHECK_FALSE(app::write_auto_save(g.session).empty());
    CHECK_FALSE(fs::exists(g.data / "SAVE1.omsave"));
    g.session.save_dir = g.root;
    REQUIRE(save::write_original_save_file(g.data / "save4.gam", synthetic_game(9, 35123)).has_value());
    const auto dirs = app::original_save_folders(g.data);
    REQUIRE(dirs.size() == 1);
    g.session.original_save_dirs = dirs;
    const auto lists = app::list_saves(g.session);
    REQUIRE(lists.size() == 2);
    CHECK(lists[1].kind == app::SaveListKind::original);
    CHECK(lists[1].slots[3].stardate_x10 == 35123);  // the file name in any letter case
    auto loaded = app::load_game(g.options, g.session, lists[1].slots[3].file);
    REQUIRE(loaded.has_value());
    CHECK(g.session.game_mode == save::SidecarMode::modern);  // imported into the Remake
    fs::remove(g.data / "save4.gam");
}

TEST_CASE("saves: a loaded game asks its open questions unless the reports of its turn are through", "[app][saves]") {
    for (const bool through : {false, true}) {
        Game g = running_game("openmoo2-slots-reports", save::SidecarMode::classic, 35100);
        auto changed = std::make_shared<save::SaveFile>(*g.session.save);
        // The empire has no research target: one of the questions the reports of a turn ask.
        changed->tail[save::kReportsDoneOffset - save::kTailOffset] = through ? 1 : 0;
        changed->players[g.session.viewer].research_target = 0;
        g.session.save = changed;
        REQUIRE(app::save_to_slot(g.session, 1, "a").empty());
        const auto loaded = app::load_game(g.options, g.session, app::list_saves(g.session).front().slots[0].file);
        REQUIRE(loaded.has_value());
        const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(loaded->map.get());
        REQUIRE(map != nullptr);
        CHECK(map->has_start_prompt() == !through);
    }
}

TEST_CASE("saves: a damaged file is named as such and leaves the running game alone", "[app][saves]") {
    Game g = running_game("openmoo2-slots-damaged", save::SidecarMode::modern);
    g.session.journal = {"35001 test"};
    g.session.pending_reports = {"still to show"};
    g.session.pending_summary = true;
    g.session.pending_invaders.emplace();
    g.session.council_winner = 2;
    fs::create_directories(g.root);
    std::ofstream(g.root / "SAVE2.GAM", std::ios::binary) << "not a save";
    std::ofstream(g.root / "SAVE4.omsave", std::ios::binary) << "OMOO2SAV broken";
    const auto lists = app::list_saves(g.session);
    const save::Bytes before = state_of(g.session);
    for (const std::size_t i : {std::size_t{1}, std::size_t{3}}) {
        const app::SaveSlot& slot = lists.front().slots[i];
        CHECK(slot.state == app::SlotState::damaged);
        CHECK_FALSE(slot.problem.empty());
        CHECK(slot.problem.find(g.root.string()) == std::string::npos);  // the message names the file, not the path
        const auto loaded = app::load_game(g.options, g.session, slot.file);
        REQUIRE_FALSE(loaded.has_value());
        CHECK(loaded.error() == app::damaged_save_text(g.session, slot.file));
        CHECK(loaded.error().find(slot.file.filename().string()) != std::string::npos);
    }
    const auto gone = app::load_game(g.options, g.session, g.root / "SAVE9.omsave");
    REQUIRE_FALSE(gone.has_value());
    CHECK(gone.error() == "There is no file SAVE9.omsave.");
    CHECK(state_of(g.session) == before);
    CHECK(g.session.journal == std::vector<std::string>{"35001 test"});
    CHECK(g.session.pending_reports == std::vector<std::string>{"still to show"});
    CHECK(g.session.pending_summary);
    CHECK(g.session.pending_invaders.has_value());
    CHECK(g.session.council_winner == 2);
    CHECK(g.session.game_mode == save::SidecarMode::modern);
}

TEST_CASE("saves: the player reads in his language what is wrong with a file, the log the technical reason (#1057)",
          "[app][saves]") {
    Game g = running_game("openmoo2-slots-plain", save::SidecarMode::modern);
    REQUIRE(app::save_to_slot(g.session, 1, "whole").empty());
    const std::string whole = bytes_of(g.root / "SAVE1.omsave");
    std::string changed = whole;
    changed[changed.size() / 2] ^= 1;
    std::ofstream(g.root / "SAVE2.omsave", std::ios::binary) << whole.substr(0, whole.size() / 2);
    std::ofstream(g.root / "SAVE3.omsave", std::ios::binary) << "";
    std::ofstream(g.root / "SAVE4.omsave", std::ios::binary) << changed;
    std::ofstream(g.root / "SAVE5.GAM", std::ios::binary) << "not a save";
    const auto lists = app::list_saves(g.session);
    for (std::size_t i = 1; i <= 4; ++i) {
        const app::SaveSlot& slot = lists.front().slots[i];
        INFO(slot.file.filename() << ": " << slot.problem);
        CHECK(slot.state == app::SlotState::damaged);
        CHECK(slot.trouble == app::SaveTrouble::damaged);
        CHECK_FALSE(slot.problem.empty());
        g.session.language = Language::english;
        CHECK(app::unreadable_save_text(g.session, slot) == "The file is damaged or incomplete. Use another save.");
        g.session.language = Language::german;
        CHECK(app::unreadable_save_text(g.session, slot) ==
              "Die Datei ist besch\xC3\xA4"
              "digt oder unvollst\xC3\xA4ndig. Nimm einen anderen Spielstand.");
    }
    // The other two reasons have words of their own, without anything of the technical one.
    app::SaveSlot slot = lists.front().slots[1];
    for (const auto trouble : {app::SaveTrouble::held, app::SaveTrouble::other_version}) {
        slot.trouble = trouble;
        for (const Language language : {Language::english, Language::german}) {
            g.session.language = language;
            const std::string text = app::unreadable_save_text(g.session, slot);
            CHECK(text.find(slot.problem) == std::string::npos);
            CHECK(text.find("offset") == std::string::npos);
            CHECK((text.find("SAVE2.omsave") != std::string::npos) == (trouble == app::SaveTrouble::held));
            CHECK(text.ends_with('.'));
        }
    }
}

TEST_CASE("saves: a game whose companion file is held keeps its bug fixes (#1111)", "[app][saves]") {
    Game g = running_game("openmoo2-slots-held", save::SidecarMode::classic, 35000);
    fs::create_directories(g.root);
    save::Sidecar settings;
    settings.mode = save::SidecarMode::classic;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    settings.options = {"fix.popup.colony_ship_count"};
    const fs::path file = g.root / "SAVE3.GAM";
    REQUIRE(save::write_save_with_sidecar(file, *g.session.save, settings).empty());
    std::ofstream(g.root / "SAVE3.GAM.backup", std::ios::binary) << "of an older version";
    const std::string sidecar = bytes_of(save::sidecar_path(file));
    const save::Bytes before = state_of(g.session);
    {
        const test::HeldFile lock(save::sidecar_path(file));
        if (!lock.holds()) {
            SKIP("this user may read everything");
        }
        const app::SaveSlot slot = app::read_save_slot(file, 3);
        CHECK(slot.state == app::SlotState::damaged);
        CHECK(slot.trouble == app::SaveTrouble::held);
        for (const Language language : {Language::english, Language::german}) {
            g.session.language = language;
            const auto loaded = app::load_game(g.options, g.session, file);
            REQUIRE_FALSE(loaded.has_value());
            CHECK(loaded.error() == app::held_save_text(g.session, file));
            CHECK(loaded.error() == app::unreadable_save_text(g.session, slot));
        }
        CHECK(state_of(g.session) == before);
        // Nobody can say whose game it is: it is not written over, whoever writes, also not after a YES.
        for (const auto who : {app::SaveWriter::automatic, app::SaveWriter::player, app::SaveWriter::confirmed}) {
            CHECK_FALSE(app::Keeping(g.session, who, *g.session.save).make_way(file));
            CHECK(g.session.own_files->in_the_way.why == app::InTheWay::Why::held);
        }
        CHECK_FALSE(app::save_to_slot(g.session, 3, "x").empty());
        g.session.language = Language::english;
        CHECK(app::slot_not_saved_text(g.session, 3).find("SAVE3.GAM cannot be read now") != std::string::npos);
        CHECK(app::kept_question(g.session, 3).empty());
    }
    CHECK(bytes_of(g.root / "SAVE3.GAM.backup") == "of an older version");
    CHECK(bytes_of(save::sidecar_path(file)) == sidecar);
    CHECK(app::read_save_slot(file, 3).state == app::SlotState::ready);
    // The row of a list that was made meanwhile: a second click reads the file again, but only for that reason.
    app::SaveSlot row{.number = 3, .state = app::SlotState::damaged, .file = file, .trouble = app::SaveTrouble::held};
    CHECK(app::look_again(row).state == app::SlotState::ready);
    row.trouble = app::SaveTrouble::damaged;
    CHECK(app::look_again(row).state == app::SlotState::damaged);
    const auto whole = save::load_save_with_sidecar(file);
    REQUIRE((whole && whole->sidecar));
    CHECK(whole->sidecar->options.size() == 1);
}

TEST_CASE("saves: a save that is refused late leaves everything of the running game (#578)", "[app][saves]") {
    Game g = running_game("openmoo2-slots-late", save::SidecarMode::modern);
    app::Session& s = g.session;
    s.comforts.undo_orders = true;
    s.comforts.replays = true;
    REQUIRE(app::end_turn(s).empty());  // the recording for the replay begins
    s.log.add(TurnEvent{.kind = EventKind::event, .turn = 1, .text = "a message"});
    s.log.seen_fleets = {{1, 2}};
    s.notes[0].set({.star = 3, .text = "a note"});
    s.turn_box = app::TurnBox{.fleet = true, .number = 6};
    s.run.note_english = "a run";
    s.news_events = {TurnEvent{.text = "news"}};
    s.shown_star = 7;
    s.journal = {"35002 tax 0 10"};
    s.undo.observe(s);
    s.scouts = {{.empire = 0, .ship = 4, .name = 5}};
    s.build_waits = {{.empire = 0, .colony = 2, .items = {5}}};
    s.records = std::make_shared<const sim::EmpireRecords>();
    const auto records = s.records;
    s.last_destination = std::uint16_t{9};
    s.undo.observe(s);  // a ship sent out to explore can be taken back
    REQUIRE(s.undo.size() == 1);
    REQUIRE(s.replay.recording());
    const std::size_t recorded = s.replay.record()->entries.size();
    REQUIRE(recorded > 0);
    const save::Bytes before = state_of(s);
    // Everything else a load clears (Session::forget_game) and RunningGame has to put back by name (#1167).
    *s.report_tab = 2;
    s.idle_colony_shown = std::uint16_t{3};
    s.seats = std::make_shared<app::SeatMemory>();
    s.pending_landing = std::uint16_t{4};
    s.pending_reports = {"a report"};
    s.pending_news.emplace_back().text = "a story";
    s.pending_summary = true;
    s.pending_invaders.emplace();
    s.open_window.emplace().journal = 1;
    s.loaded_windows = {app::WaitingWindows{.empire = 2, .reports = {"for two"}}};
    s.council_winner = 1;
    s.game_end.emplace();
    s.end_scores.resize(2);
    s.sidecar.emplace().options = {"fix.popup.colony_ship_count"};
    s.origin = std::string{save::kOriginOriginal131};
    s.origin_sha256 = std::string(64, 'a');
    s.rules_notice = {"rules", "Regeln"};
    s.windows_held = true;
    s.map_camera.scale = 10;
    s.map_light = std::size_t{5};
    s.script_misses = 2;
    s.command_count.total = 7;
    s.new_ships_unread.command_points = 3;
    s.invader_prices.emplace().cut = true;
    const auto seats = s.seats;
    const std::string name = s.save_name;

    fs::create_directories(g.root);
    const fs::path file = g.root / "SAVE3.GAM";
    REQUIRE(save::write_original_save_file(file, synthetic_game(21, 35040)).has_value());
    std::optional<fs::path> away;
    SECTION("the file is not consistent: a map scale no galaxy has") {
        std::fstream out(file, std::ios::binary | std::ios::in | std::ios::out);
        out.seekp(static_cast<std::streamoff>(save::kWholeGalaxyScaleOffset));
        out.put('\x0B');
        out.put('\0');
    }
    SECTION("the map cannot be drawn") {
        s.assets.reset();  // the pictures are read anew
        s.files = std::make_unique<content::DataFiles>(g.data);
        away = g.data / "BUFFER0.LBX";
        test::rename_when_free(*away, g.data / "away");
    }
    REQUIRE(save::load_save_with_sidecar(file).has_value());  // it can be read
    const auto loaded = app::load_game(g.options, s, file);
    if (away) {
        test::rename_when_free(g.data / "away", *away);
    }
    REQUIRE_FALSE(loaded.has_value());
    INFO(loaded.error());
    CHECK(state_of(s) == before);
    CHECK(s.log.size() >= 1);
    CHECK((!s.log.empty() && s.log.events().back().text == "a message"));
    CHECK(s.log.seen_fleets.size() == 1);
    CHECK_FALSE(s.notes[0].empty());
    CHECK(s.scouts.size() == 1);
    CHECK(s.turn_box.has_value());
    CHECK(s.run.note_english == "a run");
    CHECK(s.news_events.size() == 1);
    CHECK(s.shown_star == 7);
    CHECK(s.save_name == name);
    CHECK(s.game_mode == save::SidecarMode::modern);
    CHECK(s.journal == std::vector<std::string>{"35002 tax 0 10"});
    CHECK(s.build_waits.size() == 1);
    CHECK(s.records == records);
    CHECK(s.last_destination == 9);
    CHECK(*s.report_tab == 2);
    CHECK(s.idle_colony_shown == 3);
    CHECK(s.seats == seats);
    CHECK(s.pending_landing == 4);
    CHECK(s.pending_reports == std::vector<std::string>{"a report"});
    CHECK((s.pending_news.size() == 1 && s.pending_news[0].text == "a story"));
    CHECK(s.pending_summary);
    CHECK(s.pending_invaders.has_value());
    CHECK((s.open_window && s.open_window->journal == 1));
    CHECK((s.loaded_windows.size() == 1 && s.loaded_windows[0].empire == 2));
    CHECK(s.council_winner == 1);
    CHECK(s.game_end.has_value());
    CHECK(s.end_scores.size() == 2);
    CHECK((s.sidecar && s.sidecar->options.size() == 1));
    CHECK(s.origin == save::kOriginOriginal131);
    CHECK(s.origin_sha256 == std::string(64, 'a'));
    CHECK(s.rules_notice[0] == "rules");
    CHECK(s.windows_held);
    CHECK(s.map_camera.scale == 10);
    CHECK(s.map_light == std::size_t{5});
    CHECK(s.script_misses == 2);
    CHECK(s.command_count.total == 7);
    CHECK(s.new_ships_unread.command_points == 3);
    CHECK((s.invader_prices && s.invader_prices->cut));
    CHECK(s.undo.size() == 1);
    CHECK((s.replay.recording() && s.replay.record()->entries.size() == recorded));
    CHECK(s.undo.take_back(s).has_value());
}

TEST_CASE("saves: another game that is kept has the companion file that belongs to it (#992)", "[app][saves]") {
    Game g = running_game("openmoo2-slots-backup-whole", save::SidecarMode::classic, 35000);
    const fs::path file = g.root / "SAVE10.GAM";
    fs::create_directories(g.root);
    save::Sidecar settings;
    settings.mode = save::SidecarMode::classic;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    settings.options = {"fix.popup.colony_ship_count"};
    REQUIRE(save::write_save_with_sidecar(file, synthetic_game(21, 35040), settings).empty());
    // The program ended in the middle of the next saving there: the sidecar is new, the right one waits beside it.
    fs::copy_file(save::sidecar_path(file), g.root / "SAVE10.GAM.openmoo2.old");
    settings.options.clear();
    REQUIRE(save::write_save_with_sidecar(g.root / "OTHER.GAM", synthetic_game(22, 35044), settings).empty());
    fs::copy_file(g.root / "OTHER.GAM.openmoo2", save::sidecar_path(file), fs::copy_options::overwrite_existing);

    REQUIRE(app::write_auto_save(g.session).empty());
    // The kept game as a player of Classic gets it back: both files under the names of a free slot.
    fs::copy_file(g.root / "KEPT1.GAM", g.root / "SAVE1.GAM");
    fs::copy_file(g.root / "KEPT1.GAM.openmoo2", g.root / "SAVE1.GAM.openmoo2");
    const auto back = save::load_save_with_sidecar(g.root / "SAVE1.GAM");
    REQUIRE(back.has_value());
    CHECK(back->match == save::SidecarMatch::ok);
    REQUIRE(back->sidecar.has_value());
    CHECK(back->sidecar->options.size() == 1);
}

TEST_CASE("saves: Classic writes the automatic save of a new game as the original does (#990)", "[app][saves]") {
    Game g = running_game("openmoo2-slots-first", save::SidecarMode::classic, 35000);
    const fs::path file = g.root / "SAVE10.GAM";
    fs::create_directories(g.root);
    REQUIRE(save::write_original_save_file(file, synthetic_game(21, 35040)).has_value());  // the game of before
    const auto running = g.session.save;
    REQUIRE(app::write_new_game_save(g.session, 0x1234ABCD).empty());
    const auto written = save::read_save_file(file);
    REQUIRE(written.has_value());
    CHECK(written->header.description.empty());
    CHECK(written->header.rng_seed == 0x1234ABCD);
    CHECK(written->header.stardate_x10 == 35000);
    CHECK(g.session.save == running);  // the running game goes on from its own state
    CHECK(fs::exists(g.root / "KEPT1.GAM"));
}

namespace {

// Slot 10 of `root`, and a kept game there, each a save with its sidecar.
std::array<std::string, 2> slot_ten(const fs::path& root) {
    return {bytes_of(root / "SAVE10.GAM"), bytes_of(root / "SAVE10.GAM.openmoo2")};
}
std::array<std::string, 2> kept_game(const fs::path& root, int number) {
    const std::string name = "KEPT" + std::to_string(number) + ".GAM";
    return {bytes_of(root / name), bytes_of(root / (name + ".openmoo2"))};
}

// A game somebody has played, in slot 10 of `root`, with one bug fix.
void put_played_game(const fs::path& root) {
    fs::create_directories(root);
    save::Sidecar settings;
    settings.mode = save::SidecarMode::classic;
    settings.remake_version = "0.1.0";
    settings.rules_hash = std::string(64, 'a');
    settings.options = {"fix.popup.colony_ship_count"};
    REQUIRE(save::write_save_with_sidecar(root / "SAVE10.GAM", synthetic_game(21, 35040), settings).empty());
}

// The player makes a new game in Classic.
void new_game(app::Session& session, std::uint32_t seed) {
    session.save = std::make_shared<const save::SaveFile>(synthetic_game(seed, 35000));
}

}  // namespace

TEST_CASE("saves: several new games in a row leave the game that was played alone (#990)", "[app][saves]") {
    Game g = running_game("openmoo2-slots-row", save::SidecarMode::classic, 35000);
    put_played_game(g.root);
    const auto played = slot_ten(g.root);
    for (const std::uint32_t seed : {31U, 32U, 33U}) {
        INFO("new game " << seed);
        new_game(g.session, seed);
        REQUIRE(app::write_new_game_save(g.session, seed).empty());
        CHECK(save::read_save_file(g.root / "SAVE10.GAM")->header.rng_seed == seed);
        CHECK(kept_game(g.root, 1) == played);
        CHECK_FALSE(fs::exists(g.root / "KEPT2.GAM"));  // nobody has played the new games
    }
    // The third one is played: now it is the game to keep.
    save::SaveFile later = *g.session.save;
    later.header.stardate_x10 = 35004;
    g.session.save = std::make_shared<const save::SaveFile>(std::move(later));
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK_FALSE(fs::exists(g.root / "KEPT2.GAM"));
    const auto third = slot_ten(g.root);
    for (const std::uint32_t seed : {34U, 35U}) {
        new_game(g.session, seed);
        REQUIRE(app::write_new_game_save(g.session, seed).empty());
        CHECK(kept_game(g.root, 1) == played);  // each game has a place of its own
        CHECK(kept_game(g.root, 2) == third);
        CHECK_FALSE(fs::exists(g.root / "KEPT3.GAM"));
    }
    // Left in its first turn, a game has a name in slot 10: somebody may have given orders in it.
    REQUIRE(app::write_auto_save(g.session).empty());
    const auto left = slot_ten(g.root);
    new_game(g.session, 36);
    REQUIRE(app::write_new_game_save(g.session, 36).empty());
    CHECK(kept_game(g.root, 1) == played);
    CHECK(kept_game(g.root, 2) == third);
    CHECK(kept_game(g.root, 3) == left);
}

TEST_CASE("saves: a new game does not take the place of a game that cannot be kept (#990)", "[app][saves]") {
    Game g = running_game("openmoo2-slots-unkept", save::SidecarMode::classic, 35000);
    // Room for a part of the copy: nothing, a bit of its companion file, that alone, nearly all of the save.
    put_played_game(g.root);
    const auto played = slot_ten(g.root);
    for (const std::size_t room : {std::size_t{0}, std::size_t{10}, played[1].size(), played[1].size() + 200'000}) {
        INFO("room for " << room << " bytes");
        new_game(g.session, 41);
        {
            const DiskFullAfter disk(room);
            CHECK_FALSE(app::write_new_game_save(g.session, 41).empty());
        }
        CHECK(slot_ten(g.root) == played);
        CHECK(std::distance(fs::directory_iterator(g.root), fs::directory_iterator()) == 2);  // nothing half is left
    }
    // Free again. A companion file without a save, as an end in the middle leaves it, never comes to another one.
    std::ofstream(g.root / "KEPT1.GAM.openmoo2", std::ios::binary) << "of an end in the middle";
    REQUIRE(app::write_new_game_save(g.session, 41).empty());
    CHECK(kept_game(g.root, 2) == played);
}

TEST_CASE("saves: no automatic save goes over another game that cannot be kept (#1113)", "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    const bool classic = mode == save::SidecarMode::classic;
    Game g = running_game(classic ? "openmoo2-slots-nobackup-c" : "openmoo2-slots-nobackup", mode);
    const std::string suffix = classic ? ".GAM" : ".omsave";
    const fs::path quick = app::quick_save_path(g.options, g.session);
    REQUIRE(app::write_auto_save(g.session).empty());
    REQUIRE(app::write_quick_save(g.session, quick).empty());
    become_another_game(g.session);
    for (const std::string& name : {"SAVE10" + suffix, quick.filename().string()}) {
        INFO(name);
        const std::string before = bytes_of(g.root / name);
        const auto save_there = [&] {
            return name.starts_with("SAVE10") ? app::write_auto_save(g.session)
                                              : app::write_quick_save(g.session, quick);
        };
        {
            const DiskFullAfter disk(1000);
            CHECK_FALSE(save_there().empty());
        }
        CHECK(bytes_of(g.root / name) == before);
        g.session.language = Language::english;
        if (name.starts_with("SAVE10")) {
            const std::string text = app::auto_not_saved_text(g.session);
            INFO(text);
            CHECK(text.find("SAVE10" + suffix + " holds another game (") != std::string::npos);
            CHECK(text.find("stardate 3500.1), and a copy of it cannot be made now.") != std::string::npos);
        }
        CHECK(save_there().empty());
        CHECK(std::ranges::any_of(app::kept_files(g.root), [&](const fs::path& f) { return bytes_of(f) == before; }));
        CHECK(bytes_of(g.root / name) != before);
    }
}

TEST_CASE("saves: a folder that cannot be created is an error and the turn goes on", "[app][saves][turn]") {
    Game g = running_game("openmoo2-slots-nofolder", save::SidecarMode::modern, 35004);
    std::ofstream(g.root, std::ios::binary) << "a file where the folder should be";
    CHECK_FALSE(app::save_to_slot(g.session, 1, "a").empty());
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(g.session.save->header.stardate_x10 == 35005);
    REQUIRE_FALSE(g.session.pending_reports.empty());
    CHECK(g.session.pending_reports.back() == render::utf8_to_font_text(app::auto_not_saved_text(g.session)));
    CHECK(app::auto_not_saved_text(g.session).find("the save folder cannot be reached") != std::string::npos);
    g.session.language = Language::german;
    CHECK(app::auto_not_saved_text(g.session).find("nicht erreichbar") != std::string::npos);
    fs::remove(g.root);
}

TEST_CASE("saves: the auto-save goes to slot 10 of the save folder unless it is switched off", "[app][saves][turn]") {
    Game g = running_game("openmoo2-slots-auto", save::SidecarMode::modern, 35004);
    const auto due = g.session.save;
    g.session.options.auto_save = false;
    REQUIRE(app::end_turn(g.session).empty());
    CHECK_FALSE(fs::exists(g.root));
    g.session.save = due;
    g.session.options.auto_save = true;
    REQUIRE(app::end_turn(g.session).empty());
    const auto lists = app::list_saves(g.session);
    const app::SaveSlot& slot = lists.front().slots[9];
    CHECK(slot.state == app::SlotState::ready);
    CHECK(slot.stardate_x10 == 35004);
    CHECK(g.session.options.last_slot == 0);  // the auto-save is not the player's last slot
}

TEST_CASE("saves: the newer file stands in a slot that has both formats, other files get a list", "[app][saves]") {
    Game g = running_game("openmoo2-slots-both", save::SidecarMode::modern);
    REQUIRE(app::save_to_slot(g.session, 5, "remake").empty());
    save::SaveFile old = synthetic_game(9, 35200);
    old.header.description = "original";
    REQUIRE(save::write_original_save_file(g.root / "SAVE5.GAM", old).has_value());
    REQUIRE(save::write_original_save_file(g.root / "QUICKSAVE.GAM", old).has_value());
    const auto now = fs::last_write_time(g.root / "SAVE5.omsave");
    fs::last_write_time(g.root / "SAVE5.GAM", now - std::chrono::hours(1));
    auto lists = app::list_saves(g.session);
    REQUIRE(lists.size() == 3);
    CHECK(lists[0].slots[4].name == "remake");
    CHECK(lists[1].kind == app::SaveListKind::own_second);
    CHECK(lists[1].slots[4].name == "original");
    CHECK(lists[2].kind == app::SaveListKind::others);
    CHECK(lists[2].slots[0].name == "original");
    fs::last_write_time(g.root / "SAVE5.omsave", now - std::chrono::hours(2));
    lists = app::list_saves(g.session);
    CHECK(lists[0].slots[4].name == "original");
}

TEST_CASE("saves: nothing of the last game goes on after a load", "[app][saves][turn]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const std::string tag = mode == save::SidecarMode::classic ? "c" : "r";
        Game played = running_game("openmoo2-slots-reset-a" + tag, mode);
        // Game B, another galaxy, as a save of the same folder.
        fs::create_directories(played.root);
        const fs::path b = played.root / "SAVE6.GAM";
        REQUIRE(save::write_original_save_file(b, synthetic_game(21, 35040)).has_value());
        REQUIRE(app::end_turn(played.session).empty());
        // What a game may leave behind.
        app::Session& s = played.session;
        s.journal.emplace_back("35002 test");
        s.idle_colony_shown = 3;
        s.pending_landing = 4;
        s.pending_reports = {"a report"};
        s.pending_summary = true;
        s.pending_invaders.emplace();
        s.council_winner = 1;
        s.game_end.emplace();
        s.end_scores.resize(2);
        *s.report_tab = 2;
        s.sidecar.emplace();
        s.sidecar->options = {"fix.popup.colony_ship_count"};
        const std::uint64_t revision = s.revision;
        auto loaded = app::load_game(played.options, s, b);
        REQUIRE(loaded.has_value());
        CHECK(s.revision > revision);
        CHECK_FALSE(s.rules_choice_pending);  // asked by load_game, or logged as here (no pictures in this data)

        Game direct = running_game("openmoo2-slots-reset-b" + tag, mode);
        app::Session fresh;
        fresh.rules = direct.session.rules;
        fresh.game_mode = mode;
        fresh.program_mode = mode;
        app::Options options = direct.options;
        options.load = b.string();
        REQUIRE(app::open_galaxy_map(options, fresh).has_value());
        const auto same = [&] {
            CHECK(state_of(s) == state_of(fresh));
            CHECK(s.journal == fresh.journal);
            CHECK(s.idle_colony_shown == fresh.idle_colony_shown);
            CHECK(s.pending_landing == fresh.pending_landing);
            CHECK(s.pending_reports == fresh.pending_reports);
            CHECK(s.pending_summary == fresh.pending_summary);
            CHECK(s.pending_invaders.has_value() == fresh.pending_invaders.has_value());
            CHECK(s.council_winner == fresh.council_winner);
            CHECK(s.game_end.has_value() == fresh.game_end.has_value());
            CHECK(s.end_scores.size() == fresh.end_scores.size());
            CHECK(*s.report_tab == *fresh.report_tab);
            CHECK(s.game_mode == fresh.game_mode);
            CHECK(s.viewer == fresh.viewer);
            CHECK(s.origin == fresh.origin);
            CHECK(s.origin_sha256 == fresh.origin_sha256);
            const save::Sidecar a = app::make_sidecar(s);
            const save::Sidecar c = app::make_sidecar(fresh);
            CHECK(a.mode == c.mode);
            CHECK(a.options == c.options);
            CHECK(a.journal == c.journal);
            CHECK(a.overlays == c.overlays);
        };
        same();
        s.invader_prices.reset();  // kept on purpose, as in the original (Session::invader_prices)
        for (int turn = 0; turn < 3; ++turn) {
            REQUIRE(app::end_turn(s).empty());
            REQUIRE(app::end_turn(fresh).empty());
        }
        same();
    }
}

TEST_CASE("saves: saving, loading and playing on gives the same game as playing without", "[app][saves][turn]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const std::string tag = mode == save::SidecarMode::classic ? "c" : "r";
        Game with = running_game("openmoo2-slots-same-a" + tag, mode);
        Game without = running_game("openmoo2-slots-same-b" + tag, mode);
        REQUIRE(app::end_turn(with.session).empty());
        REQUIRE(app::end_turn(without.session).empty());
        REQUIRE(app::save_to_slot(with.session, 2, "x").empty());
        const auto lists = app::list_saves(with.session);
        REQUIRE(app::load_game(with.options, with.session, lists.front().slots[1].file).has_value());
        for (int turn = 0; turn < 3; ++turn) {
            REQUIRE(app::end_turn(with.session).empty());
            REQUIRE(app::end_turn(without.session).empty());
        }
        // The name and the slot number of the save are no part of the game.
        auto a = std::make_shared<save::SaveFile>(*with.session.save);
        a->header.description = without.session.save->header.description;
        a->header.save_counter = without.session.save->header.save_counter;
        // Nor are the player's battle switches, which the file got when it was written.
        std::copy_n(without.session.save->header.raw.begin() + save::kBattleSwitchOffset, kBattleSwitchFields.size(),
                    a->header.raw.begin() + save::kBattleSwitchOffset);
        with.session.save = a;
        CHECK(state_of(with.session) == state_of(without.session));
        CHECK(with.session.journal == without.session.journal);
    }
}

TEST_CASE("leaving the program saves the running game in slot 10; Continue and Load then have something to load",
          "[app][saves]") {
    Game g = running_game("openmoo2-slots-leave", save::SidecarMode::modern);
    CHECK_FALSE(app::main_menu_saves(g.session).can_continue);
    CHECK(app::main_menu_saves(g.session).can_load);  // the page leads to other folders, too (#1800)
    CHECK(app::continue_game(g.options, g.session).kind == ui::Transition::Kind::stay);
    CHECK(app::leave_program(g.options, g.session).kind == ui::Transition::Kind::quit);
    CHECK(fs::exists(g.root / "SAVE10.omsave"));
    CHECK(g.session.options.last_slot == app::kAutoSaveSlot);
    CHECK(app::main_menu_saves(g.session).can_continue);
    CHECK(app::main_menu_saves(g.session).can_load);
    CHECK(app::continue_game(g.options, g.session).kind == ui::Transition::Kind::restart);
    SECTION("only another slot: Load, but no Continue") {
        test::rename_when_free(g.root / "SAVE10.omsave", g.root / "SAVE2.omsave");
        CHECK_FALSE(app::main_menu_saves(g.session).can_continue);
        CHECK(app::main_menu_saves(g.session).can_load);
    }
    SECTION("from the main menu nothing is saved") {
        fs::remove(g.root / "SAVE10.omsave");
        g.session.in_game = false;
        CHECK(app::leave_program(g.options, g.session).kind == ui::Transition::Kind::quit);
        CHECK_FALSE(fs::exists(g.root / "SAVE10.omsave"));
    }
    SECTION("a headless run without a folder leaves without a question") {
        g.options.headless = true;
        g.session.save_dir.clear();
        CHECK(app::leave_program(g.options, g.session).kind == ui::Transition::Kind::quit);
    }
}

TEST_CASE("saves: when the game cannot be saved the player reads whole sentences in his language (#1084)",
          "[app][saves]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        Game g = running_game(classic ? "openmoo2-not-saved-c" : "openmoo2-not-saved", mode);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        for (const char* name : {"SAVE10", "SAVE3", "CLOSED"}) {
            fs::create_directories(g.root / (name + suffix) / "in-the-way");
        }
        const std::string reason = app::write_auto_save(g.session);
        REQUIRE_FALSE(reason.empty());
        REQUIRE_FALSE(app::save_to_slot(g.session, 3, "x").empty());
        g.session.language = Language::english;
        CHECK(app::auto_not_saved_text(g.session) ==
              "The game could not be saved. Perhaps the disk is full, or SAVE10" + suffix +
                  " is write-protected or open in another program.");
        CHECK(app::slot_not_saved_text(g.session, 3).find(" SAVE3" + suffix + " ") != std::string::npos);
        g.session.language = Language::german;
        CHECK(app::auto_not_saved_text(g.session) ==
              "Das Spiel konnte nicht gespeichert werden. Vielleicht ist der Datentr\xC3\xA4ger voll, oder SAVE10" +
                  suffix +
                  " ist schreibgesch\xC3\xBCtzt oder in einem anderen Programm ge\xC3\xB6"
                  "ffnet.");
        // The two reasons that are known, in both languages.
        std::ofstream(g.root / "ORION2.EXE", std::ios::binary) << "x";
        for (const Language language : {Language::english, Language::german}) {
            g.session.language = language;
            g.session.save_dir = g.root;
            const std::string original = app::auto_not_saved_text(g.session);
            CHECK(original.find(language == Language::german ? "Originalspiel" : "original game") != std::string::npos);
            CHECK(original.find("--save-dir") == std::string::npos);
            g.session.save_dir.clear();
            CHECK(app::auto_not_saved_text(g.session).ends_with(language == Language::german ? "Spielst\xC3\xA4nde."
                                                                                             : "no save folder."));
        }
    }
}

TEST_CASE("saves: the box after a turn whose automatic save failed has plain words (#1084)", "[app][saves][turn]") {
    for (const Language language : {Language::english, Language::german}) {
        Game g = running_game("openmoo2-not-saved-turn", save::SidecarMode::modern, 35004);
        g.session.language = language;
        fs::create_directories(g.root / "SAVE10.omsave" / "in-the-way");
        fs::create_directories(g.root / "CLOSED.omsave" / "in-the-way");
        REQUIRE(app::end_turn(g.session).empty());
        const std::string words = render::utf8_to_font_text(app::auto_not_saved_text(g.session));
        CHECK(std::ranges::count(g.session.pending_reports, words) == 1);
        for (const std::string& report : g.session.pending_reports) {
            CHECK(report.find("cannot replace") == std::string::npos);
        }
    }
}

TEST_CASE("saves: a quick save that fails is told by its own name (#1084)", "[app][saves]") {
    Game g = running_game("openmoo2-not-saved-quick", save::SidecarMode::modern);
    const fs::path quick = app::quick_save_path(g.options, g.session);
    fs::create_directories(quick / "in-the-way");
    REQUIRE_FALSE(app::write_quick_save(g.session, quick).empty());
    g.session.language = Language::english;
    CHECK(app::file_not_saved_text(g.session, quick).find(" QUICKSAVE.omsave is write-protected") != std::string::npos);
}

TEST_CASE("saves: a slot that holds a save of the original is named as the reason (#1084)", "[app][saves]") {
    Game g = running_game("openmoo2-not-saved-original", save::SidecarMode::modern);
    fs::create_directories(g.root);
    REQUIRE(save::write_original_save_file(g.root / "SAVE3.omsave", synthetic_game(21, 35040)).has_value());
    REQUIRE_FALSE(app::save_to_slot(g.session, 3, "x").empty());
    g.session.language = Language::english;
    CHECK(app::slot_not_saved_text(g.session, 3).find("SAVE3.omsave: This is a save of the original game.") !=
          std::string::npos);
    g.session.language = Language::german;
    CHECK(app::slot_not_saved_text(g.session, 3).find("Spielstand des Originals") != std::string::npos);
    CHECK(app::slot_not_saved_text(g.session, 4).find("Spielstand des Originals") == std::string::npos);
}

TEST_CASE("saves: the start names a save folder that is not there (#1084)", "[app][saves]") {
    const fs::path root = test::unique_root("openmoo2-lost-folder");
    fs::create_directories(root);
    // There, not yet made (one step, two steps, with a stroke at its end, without a path), the usual one.
    for (const fs::path& fine :
         {root, root / "saves", root / "new" / "saves", root / "new" / "", fs::path{"saves"}, fs::path{}}) {
        INFO(content::to_utf8(fine));
        CHECK(app::lost_save_folder_text(fine, Language::english).empty());
    }
    CHECK_FALSE(fs::exists(root / "new"));  // only asked
    // A drive that is not connected; outside Windows a place nobody may write to.
    fs::path gone;
#if defined(_WIN32)
    for (char letter = 'Z'; letter > 'C' && gone.empty(); --letter) {
        std::error_code ec;
        if (const fs::path drive = std::string{letter} + ":\\"; !fs::exists(drive, ec)) {
            gone = drive / "games" / "saves";
        }
    }
#else
    if (::geteuid() != 0) {
        gone = "/no-such-stick/saves";
    }
#endif
    if (gone.empty()) {
        SKIP("every drive is there, or this user may write everywhere");
    }
    const std::string english = app::lost_save_folder_text(gone, Language::english);
    CHECK(english.starts_with("The save folder is not there: "));
    CHECK(english.find(content::to_utf8(gone)) != std::string::npos);
    CHECK(
        app::lost_save_folder_text(gone, Language::german).starts_with("Der Ordner f\xC3\xBCr Spielst\xC3\xA4nde ist"));
}

TEST_CASE("closing the window: a second place takes the game when slot 10 cannot be written (#603)", "[app][saves]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-closed-c" : "openmoo2-closed", mode);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        const fs::path slot = g.root / ("SAVE10" + suffix);
        const fs::path second = g.root / ("CLOSED" + suffix);
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        CHECK(fs::exists(slot));
        CHECK_FALSE(fs::exists(second));  // only when it is needed
        fs::remove_all(g.root);
        fs::create_directories(slot / "in-the-way");
        CHECK(app::write_auto_save(g.session).empty() == !classic);  // the Remake takes it at once, Classic at the end
        CHECK(app::close_program(g.options, g.session, true) == nullptr);  // no question: the game is safe
        const app::SaveSlot kept = app::read_save_slot(second, 1);
        CHECK(kept.state == app::SlotState::ready);
        CHECK(kept.stardate_x10 == 35001);
        // The lists show it, among the other files.
        const auto lists = app::list_saves(g.session);
        CHECK(std::ranges::any_of(lists, [&](const app::SaveList& l) {
            return l.kind == app::SaveListKind::others && l.slots[0].file == second;
        }));
        // Continue takes it in the Remake, until slot 10 is newer; the original knows slot 10 only.
        CHECK(app::main_menu_saves(g.session).can_continue == !classic);
        fs::remove_all(slot);
        REQUIRE(app::write_auto_save(g.session).empty());
        // Both times in the past: one from the future would say nothing about when (#1853).
        const auto now = fs::file_time_type::clock::now();
        fs::last_write_time(slot, now - std::chrono::hours(1));
        fs::last_write_time(second, now);
        const app::SaveSlot ten = app::read_save_slot(slot, app::kAutoSaveSlot);
        CHECK(app::continue_slot(g.session, ten).slot.file == (classic ? slot : second));
        fs::last_write_time(second, fs::last_write_time(slot) - std::chrono::hours(1));
        CHECK(app::continue_slot(g.session, ten).slot.file == slot);
        // What is no save in the second place is kept first (#556).
        fs::remove_all(slot);
        fs::create_directories(slot / "in-the-way");
        fs::remove(second);
        std::ofstream(second, std::ios::binary) << "something else";
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        CHECK(bytes_of(g.root / ("CLOSED" + suffix + ".backup")) == "something else");
        // Neither place: a run by a machine and the end of the Windows session never wait for an answer.
        fs::remove_all(second);
        fs::create_directories(second / "in-the-way");
        CHECK_FALSE(app::write_closing_save(g.session).empty());
        CHECK(app::close_program(g.options, g.session, false) == nullptr);
        g.options.headless = true;
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        g.session.in_game = false;
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
    }
}

TEST_CASE("the end of a game changes no save, also when the window is closed there (#1130)", "[app][saves][endgame]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-closed-end-c" : "openmoo2-closed-end", mode);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        const fs::path slot = g.root / ("SAVE10" + suffix);
        const auto end_the_game = [&g] {  // the made-up game has no human: every turn ends it
            const std::string err = app::end_turn(g.session);
            INFO(err);
            REQUIRE(err.empty());
            REQUIRE(g.session.game_end.has_value());
        };
        // An end that cannot be shown: the player is on the map again and goes on, so his game is saved.
        end_the_game();
        REQUIRE_FALSE(app::open_end_of_game(g.session, {}).has_value());
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        CHECK(app::read_save_slot(slot, app::kAutoSaveSlot).stardate_x10 == 35002);
        const std::string before = bytes_of(slot);
        // Its screens are open: slot 10 stays, whichever way the player leaves, and Continue offers that game.
        write_end_pictures(g.data);
        REQUIRE(g.session.files->look_again("SCORE.LBX"));
        REQUIRE(g.session.files->look_again("RACEICON.LBX"));
        end_the_game();
        const auto shown = app::open_end_of_game(g.session, {});
        INFO((shown ? std::string{} : shown.error()));
        REQUIRE(shown.has_value());
        CHECK((*shown)->name() == "score");
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        CHECK(app::leave_program(g.options, g.session).kind == ui::Transition::Kind::quit);
        CHECK(bytes_of(slot) == before);
        CHECK(app::main_menu_saves(g.session).can_continue);
        const app::SaveSlot ten = app::read_save_slot(slot, app::kAutoSaveSlot);
        CHECK(app::continue_slot(g.session, ten).slot.stardate_x10 == 35002);
        // Nor does it go to the second place when slot 10 is blocked.
        fs::remove_all(slot);
        fs::create_directories(slot / "in-the-way");
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        CHECK_FALSE(fs::exists(g.root / ("CLOSED" + suffix)));
        // The next game is saved again, once something was played in it: a mere look writes nothing (#1122).
        fs::remove_all(slot);
        REQUIRE(app::load_game(g.options, g.session, content::from_utf8(g.options.load)).has_value());
        become_another_game(g.session);
        CHECK(app::close_program(g.options, g.session, true) == nullptr);
        CHECK(app::read_save_slot(slot, app::kAutoSaveSlot).stardate_x10 == 35001);
    }
}

TEST_CASE("continue: an older game is never opened without a word (#1114)", "[app][saves]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-continue-c" : "openmoo2-continue", mode);
        const std::string suffix = classic ? ".GAM" : ".omsave";
        const fs::path slot = g.root / ("SAVE10" + suffix);
        const fs::path second = g.root / ("CLOSED" + suffix);
        fs::create_directories(slot / "in-the-way");
        REQUIRE(app::write_closing_save(g.session).empty());
        fs::remove_all(slot);
        REQUIRE(app::write_auto_save(g.session).empty());
        const auto older = [](const fs::path& a, const fs::path& b) {
            fs::last_write_time(a, fs::last_write_time(b) - std::chrono::hours(2));
        };
        const auto found = [&] { return app::continue_slot(g.session, app::read_save_slot(slot, app::kAutoSaveSlot)); };
        older(second, slot);
        const std::string whole = bytes_of(slot);
        // Another program holds slot 10 for a moment.
        {
            const test::HeldFile held(slot);
            if (!held.holds()) {
                SKIP("this user may read everything");
            }
            const app::ContinueGame now = found();
            CHECK(now.slot.file == slot);
            CHECK(now.slot.trouble == app::SaveTrouble::held);
            CHECK_FALSE(now.instead_of);
            CHECK(app::main_menu_saves(g.session).can_continue == !classic);  // the click says why; Classic's is dark
            CHECK(app::continue_game(g.options, g.session).kind == ui::Transition::Kind::stay);  // no data, no box
        }
        CHECK(found().slot.state == app::SlotState::ready);
        // The second place is the newer one and held.
        older(slot, second);
        {
            const test::HeldFile held(second);
            CHECK(found().slot.file == (classic ? slot : second));
            CHECK((found().slot.trouble == app::SaveTrouble::held) == !classic);
            CHECK_FALSE(found().instead_of);
        }
        // The newer one is damaged: the player is asked about the older one, whichever it is.
        for (const bool ten_damaged : {true, false}) {
            const fs::path& bad = ten_damaged ? slot : second;
            const fs::path& good = ten_damaged ? second : slot;
            std::ofstream(good, std::ios::binary) << whole;
            std::ofstream(bad, std::ios::binary) << whole.substr(0, whole.size() / 2);
            older(good, bad);
            const app::ContinueGame now = found();
            if (classic) {
                CHECK(now.slot.file == slot);
                CHECK_FALSE(now.instead_of);
                continue;
            }
            CHECK(now.slot.file == good);
            CHECK(now.slot.state == app::SlotState::ready);
            REQUIRE(now.instead_of);
            CHECK(now.instead_of->file == bad);
            CHECK(app::main_menu_saves(g.session).can_continue);
            g.session.language = Language::english;
            const std::string bad_name = ten_damaged ? "SAVE10.omsave" : "CLOSED.omsave";
            const std::string good_name = ten_damaged ? "CLOSED.omsave" : "SAVE10.omsave";
            CHECK(app::older_game_question(g.session, now) ==
                  bad_name + " is damaged or incomplete. There is an older save: " + good_name +
                      ", stardate 3500.1. Load it?");
            g.session.language = Language::german;
            const std::string german = app::older_game_question(g.session, now);
            CHECK(german.starts_with(bad_name + " ist besch"));
            CHECK(german.find(good_name + ", Sternzeit 3500") != std::string::npos);
            CHECK(german.ends_with("Soll er geladen werden?"));
        }
        // Both damaged: nothing to continue.
        std::ofstream(slot, std::ios::binary) << "x";
        std::ofstream(second, std::ios::binary) << "x";
        CHECK_FALSE(app::main_menu_saves(g.session).can_continue);
    }
}

TEST_CASE("the end of a game whose pictures are missing says so, and TURN shows it when they are back (#1146)",
          "[app][endgame]") {
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "classic" : "remake"));
        Game g = running_game(classic ? "openmoo2-silent-end-c" : "openmoo2-silent-end", mode);
        const std::string err = app::end_turn(g.session);  // the made-up game has no human: every turn ends it
        INFO(err);
        REQUIRE(err.empty());
        REQUIRE(g.session.game_end.has_value());
        const std::size_t scores = g.session.end_scores.size();
        const auto ended = g.session.save;
        g.session.language = Language::english;
        REQUIRE_FALSE(app::open_end_of_game(g.session, {}).has_value());
        CHECK(g.session.data_notice.starts_with("The game is over"));
        CHECK(g.session.data_notice.find("SCORE.LBX") != std::string::npos);
        CHECK(g.session.data_notice.find("unchanged") == std::string::npos);
        // The map again: TURN ends no further turn, it says the same as long as the file is away.
        auto screen = app::build_galaxy_map(g.session, "game");
        REQUIRE(screen);
        auto* map = dynamic_cast<ui::GalaxyMapScreen*>(screen->get());
        REQUIRE(map != nullptr);
        g.session.data_notice.clear();
        g.session.language = Language::german;
        CHECK(map->press_turn().kind == ui::Transition::Kind::stay);
        CHECK(g.session.data_notice.starts_with("Das Spiel ist zu Ende"));
        CHECK(g.session.data_notice.find("SCORE.LBX") != std::string::npos);
        CHECK(g.session.save == ended);
        REQUIRE(g.session.game_end.has_value());
        CHECK(g.session.end_scores.size() == scores);
        // A second file is missing: the notice names that one.
        write_end_pictures(g.data);
        test::rename_when_free(g.data / "RACEICON.LBX", g.data / "RACEICON.away");
        CHECK(map->press_turn().kind == ui::Transition::Kind::stay);
        CHECK(g.session.data_notice.find("RACEICON.LBX") != std::string::npos);
        // All are back: the end comes, of the same turn.
        test::rename_when_free(g.data / "RACEICON.away", g.data / "RACEICON.LBX");
        const ui::Transition shown = map->press_turn();
        CHECK(shown.kind == ui::Transition::Kind::replace);
        REQUIRE(shown.next);
        CHECK(shown.next->name() == "score");
        CHECK(g.session.data_notice.empty());
        CHECK(g.session.save == ended);
        CHECK_FALSE(g.session.game_end.has_value());
    }
}

// Runs the whole program on the game's start save with an input script; `save_dir` as given on the command line.
int run_script(const Game& g, const std::string& text, bool classic, const std::string& save_dir,
               const std::string& auto_save_dir = {}) {
    const fs::path script = g.data / "script.txt";
    std::ofstream(script, std::ios::binary) << text;
    app::Options o;
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.presentation = classic ? app::Presentation::classic : app::Presentation::modern;
    o.data_dir = g.options.data_dir;
    o.load = g.options.load;
    o.rules_dir = (fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules").string();
    o.input_script = script.string();
    o.save_dir = save_dir;
    o.auto_save_dir = auto_save_dir;
    return app::run(o);
}

TEST_CASE("a script closes the window as the player does: the game goes to slot 10 (#576)", "[app][saves]") {
    const bool classic = GENERATE(false, true);
    const Game g = running_game(classic ? "openmoo2-script-close-c" : "openmoo2-script-close",
                                classic ? save::SidecarMode::classic : save::SidecarMode::modern);
    const fs::path file = classic ? "SAVE10.GAM" : "SAVE10.omsave";
    SECTION("saved in the folder of the run, and it loads") {
        // At once: the made-up save has the mark that ends the turn by itself at the first tick.
        CHECK(run_script(g, "at 0 close\nat 9 key escape\n", classic, g.root.string()) == 0);
        if (!classic) {  // a mere look writes nothing in the Remake (#1122); after the turn the game is saved
            CHECK_FALSE(fs::exists(g.root / file));
            CHECK(run_script(g, "at 5 close\nat 9 key escape\n", classic, g.root.string()) == 0);
        }
        const app::SaveSlot slot = app::read_save_slot(g.root / file, app::kAutoSaveSlot);
        CHECK(slot.state == app::SlotState::ready);
        CHECK(slot.name == "(Auto Save)");
        CHECK(slot.stardate_x10 == (classic ? 35001U : 35002U));
    }
    SECTION("--auto-save-dir takes slot 10") {
        const fs::path other = g.root.parent_path() / "auto";
        fs::remove_all(other);
        CHECK(run_script(g, "at 5 close\n", classic, g.root.string(), other.string()) == 0);
        CHECK(fs::exists(other / file));
        CHECK_FALSE(fs::exists(g.root / file));
    }
    SECTION("without the command nothing is saved") {
        CHECK(run_script(g, "at 5 move 1 1\n", classic, g.root.string()) == 0);
        CHECK_FALSE(fs::exists(g.root));
    }
    SECTION("a game that is over is not saved while its end is shown (#1130)") {
        write_end_pictures(g.data);
        CHECK(run_script(g, "at 20 close\n", classic, g.root.string()) == 0);  // the first tick ended turn and game
        CHECK_FALSE(fs::exists(g.root / file));
    }
    SECTION("refused without a folder") {
        CHECK(run_script(g, "at 5 close\n", classic, "") == 1);
        CHECK(run_script(g, "at 5 close\n", classic, "", g.root.string()) == 1);
        CHECK_FALSE(fs::exists(g.root));
    }
}

// Only asks: no program runs with these folders.
TEST_CASE("the command close never saves into the player's own folder (#576)", "[app][saves]") {
    app::Options o;
    CHECK(app::script_close_problem(o).find("--save-dir") != std::string::npos);
    const fs::path players = app::default_saves_dir();
    REQUIRE_FALSE(players.empty());
    const fs::path own = test::unique_root("openmoo2-close-own");
    const auto refused = [&](const fs::path& save, const fs::path& auto_save = {}) {
        o.save_dir = content::to_utf8(save);
        o.auto_save_dir = content::to_utf8(auto_save);
        return !app::script_close_problem(o).empty();
    };
    CHECK_FALSE(refused(own));
    CHECK_FALSE(refused(own, own / "auto"));
    CHECK_FALSE(refused("some-folder"));
    CHECK(refused(players));
    CHECK(refused(players.parent_path()));
    CHECK(refused(players / "deeper" / "still"));
    CHECK(refused(players / ".." / "other"));
    CHECK(refused(own, players));
}

TEST_CASE("saves: the list reads the kind of game from the header, network games are marked", "[app][saves]") {
    Game g = running_game("slots-mode", save::SidecarMode::classic);
    fs::create_directories(g.root);
    for (const std::uint8_t mode : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{3}}) {
        CAPTURE(static_cast<int>(mode));
        save::SaveFile s = synthetic_game(7, 35001);
        s.header.raw[save::kGameModeOffset] = mode;
        REQUIRE(save::write_original_save_file(g.root / "SAVE3.GAM", s).has_value());
        const app::SaveSlot slot = app::list_saves(g.session).front().slots[2];
        CHECK(slot.game_mode == mode);
        CHECK(slot.state == (mode > 1 ? app::SlotState::network : app::SlotState::ready));
    }
}

TEST_CASE("saves: quick saves and the auto-saves of every turn have lists of their own, newest first", "[app][saves]") {
    Game g = running_game("openmoo2-slots-more", save::SidecarMode::modern);
    REQUIRE(app::write_quick_save(g.session, app::quick_save_path(g.options, g.session)).empty());
    auto lists = app::list_saves(g.session);
    REQUIRE(lists.size() == 2);
    CHECK(lists[1].kind == app::SaveListKind::others);
    CHECK(lists[1].slots[0].file.filename() == "QUICKSAVE.omsave");
    for (int n = 1; n <= 10; ++n) {
        fs::copy_file(lists[1].slots[0].file, g.root / ("AUTOSAVE" + std::to_string(n) + ".omsave"));
    }
    lists = app::list_saves(g.session);
    REQUIRE(lists.size() == 3);
    CHECK(lists[2].slots[0].state == app::SlotState::ready);
    CHECK(lists[2].slots[1].state == app::SlotState::empty);
    // --auto-save-dir keeps them elsewhere: still listed.
    const fs::path other = g.root.parent_path() / "openmoo2-slots-more-auto";
    fs::remove_all(other);
    g.session.auto_save_dir = other;
    REQUIRE(app::write_auto_save(g.session).empty());
    lists = app::list_saves(g.session);
    REQUIRE(lists.size() == 3);
    CHECK(lists[2].slots[1].state == app::SlotState::ready);
    fs::remove_all(other);
}

namespace {

// The files of a folder that hold what stood in the way of a save, with their contents.
std::map<std::string, std::string> backups_in(const fs::path& dir) {
    std::map<std::string, std::string> out;
    for (const auto& e : fs::directory_iterator(dir)) {
        const std::string name = e.path().filename().string();
        if (name.starts_with(app::kKeptName) || name.find(app::kBackupSuffix) != std::string::npos) {
            std::ifstream in(e.path(), std::ios::binary);
            out[e.path().filename().string()] = {std::istreambuf_iterator<char>(in), {}};
        }
    }
    return out;
}

}  // namespace

TEST_CASE("saves: another game's file is kept once before a slot is written over (#556)", "[app][saves]") {
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        Game g = running_game(classic ? "openmoo2-keep-classic" : "openmoo2-keep-remake", mode);
        const fs::path slot = g.root / (classic ? "SAVE10.GAM" : "SAVE10.omsave");
        const std::string kept_name = classic ? "KEPT1.GAM" : "KEPT1.omsave";
        REQUIRE(app::write_auto_save(g.session).empty());
        const std::string first = bytes_of(slot);
        const std::string first_sidecar = bytes_of(save::sidecar_path(slot));

        // The same game goes on: nothing is kept.
        auto later = std::make_shared<save::SaveFile>(*g.session.save);
        later->header.stardate_x10 += 10;
        later->players[0].treasury_bc += 5;
        g.session.save = later;
        REQUIRE(app::write_auto_save(g.session).empty());
        CHECK(backups_in(g.root).empty());
        const std::string second = bytes_of(slot);
        const std::string second_sidecar = bytes_of(save::sidecar_path(slot));
        REQUIRE(second != first);

        // Another game: the file is kept, with its sidecar in Classic; the Remake has a page for it, Classic has not.
        become_another_game(g.session);
        REQUIRE(app::write_auto_save(g.session).empty());
        auto kept = backups_in(g.root);
        CHECK(kept.size() == (classic ? 2U : 1U));
        CHECK(kept[kept_name] == second);
        if (classic) {
            CHECK(kept["KEPT1.GAM.openmoo2"] == second_sidecar);
        }
        CHECK(bytes_of(slot) != second);
        const auto lists = app::list_saves(g.session);
        REQUIRE(lists.size() == (classic ? 1U : 2U));
        CHECK(std::ranges::count(lists.front().slots, app::SlotState::ready, &app::SaveSlot::state) == 1);
        if (!classic) {
            CHECK(lists.back().kind == app::SaveListKind::kept);
            CHECK(lists.back().slots[0].file == g.root / kept_name);
            CHECK(lists.back().slots[0].kept);
            CHECK(lists.back().slots[1].state == app::SlotState::empty);
        }

        // That game saving again does not touch it; under the name of the slot it is the old save again.
        REQUIRE(app::save_to_slot(g.session, 10, "again").empty());
        CHECK(backups_in(g.root)[kept_name] == second);
        test::rename_when_free(g.root / kept_name, slot);
        if (classic) {
            test::rename_when_free(g.root / "KEPT1.GAM.openmoo2", save::sidecar_path(slot));
        }
        const auto back = save::load_save_with_sidecar(slot);
        REQUIRE(back.has_value());
        CHECK(back->save.header.stardate_x10 == later->header.stardate_x10);
        CHECK(back->warnings.empty());
    }
}

TEST_CASE("saves: a file that is no save is kept too, and never over an older backup", "[app][saves]") {
    Game g = running_game("openmoo2-keep-damaged", save::SidecarMode::classic);
    fs::create_directories(g.root);
    std::ofstream(g.root / "SAVE2.GAM", std::ios::binary) << "no save";
    std::ofstream(g.root / "SAVE2.GAM.openmoo2.backup", std::ios::binary) << "of an earlier file";
    REQUIRE(app::save_to_slot(g.session, 2, "mine").empty());
    CHECK(backups_in(g.root).size() == 2);
    CHECK(backups_in(g.root).at("SAVE2.GAM.openmoo2.backup") == "of an earlier file");
    CHECK(backups_in(g.root).at("SAVE2.GAM.backup-2") == "no save");
    // The same content is kept once, another one beside it.
    fs::remove_all(save::sidecar_path(g.root / "SAVE2.GAM"));
    std::ofstream(g.root / "SAVE2.GAM", std::ios::binary) << "no save";
    REQUIRE(app::save_to_slot(g.session, 2, "mine").empty());
    CHECK(backups_in(g.root).size() == 2);
    fs::remove_all(save::sidecar_path(g.root / "SAVE2.GAM"));
    std::ofstream(g.root / "SAVE2.GAM", std::ios::binary) << "no save either";
    REQUIRE(app::save_to_slot(g.session, 2, "mine").empty());
    CHECK(backups_in(g.root).at("SAVE2.GAM.backup-3") == "no save either");
}

TEST_CASE("saves: a damaged file is written over and kept, a save of the original never in the Remake (#574)",
          "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    const bool classic = mode == save::SidecarMode::classic;
    Game g = running_game(classic ? "openmoo2-damaged-c" : "openmoo2-damaged", mode);
    const std::string suffix = classic ? ".GAM" : ".omsave";
    REQUIRE(app::write_auto_save(g.session).empty());
    const std::string good = bytes_of(g.root / ("SAVE10" + suffix));
    const auto original = save::serialize_original_save(synthetic_game(9, 35123));
    REQUIRE(original.has_value());
    const std::string old{original->begin(), original->end()};
    fs::remove_all(g.root);
    fs::create_directories(g.root);
    const auto put = [&](const std::string& name, const std::string& content) {
        std::ofstream(g.root / (name + suffix), std::ios::binary) << content;
    };
    // Writes over the file on every way the program has; what stood there is kept, and the new save loads.
    const auto written_over = [&](const std::string& content) {
        const auto check = [&](const std::string& name, const std::string& error) {
            INFO(name << ": " << error);
            CHECK(error.empty());
            CHECK(app::read_save_slot(g.root / (name + suffix), 1).state == app::SlotState::ready);
            CHECK(bytes_of(g.root / (name + suffix + ".backup")) == content);
        };
        for (const char* name : {"SAVE1", "SAVE10", "QUICKSAVE", "AUTOSAVE", "TARGET"}) {
            put(name, content);
        }
        check("SAVE1", app::save_to_slot(g.session, 1, "mine"));
        check("SAVE10", app::write_auto_save(g.session));
        check("QUICKSAVE", app::write_quick_save(g.session, g.root / ("QUICKSAVE" + suffix)));
        app::shift_auto_saves(g.session, g.root, 1);
        check("AUTOSAVE", app::write_game_save(g.session, *g.session.save, g.root / ("AUTOSAVE" + suffix)));
        const fs::path target = g.root / ("TARGET" + suffix);  // --save-to: no other function looks at it before
        const std::string error = app::write_game_save(g.session, *g.session.save, target);
        if (classic || save::is_remake_save(save::Bytes(content.begin(), content.end()))) {
            CHECK(error.empty());  // as before: a save written there by name replaces a save without a backup
        } else {
            check("TARGET", error);
        }
    };
    SECTION("zeros") {
        written_over(std::string(210'000, '\0'));
    }
    SECTION("rubbish") {
        written_over("no save at all, only words that are longer than the head of a save of the original game");
    }
    SECTION("a few bytes") {
        written_over("\xE0");
    }
    SECTION("the first eight bytes wrong") {
        written_over(std::string(8, '\xFF') + good.substr(8));  // in Classic only version and name
    }
    SECTION("cut") {
        written_over(good.substr(0, good.size() / 3));
    }
    SECTION("empty") {
        written_over("");
    }
    SECTION("a save of the original") {
        for (const char* name : {"SAVE1", "SAVE10", "QUICKSAVE"}) {
            put(name, old);
        }
        const std::vector<std::string> errors = {app::save_to_slot(g.session, 1, "mine"),
                                                 app::write_auto_save(g.session),
                                                 app::write_quick_save(g.session, g.root / ("QUICKSAVE" + suffix))};
        // The original's own format: Classic writes over it and keeps it. In the Remake the automatic save goes to the
        // second place, the two others are refused.
        CHECK(errors[0].empty() == classic);
        CHECK(errors[1].empty());
        CHECK(errors[2].empty() == classic);
        CHECK(fs::exists(g.root / "CLOSED.omsave") == !classic);
        if (!classic) {
            for (const char* name : {"SAVE1", "SAVE10", "QUICKSAVE"}) {
                CHECK(bytes_of(g.root / (name + suffix)) == old);
            }
        } else {
            const auto kept = app::kept_files(g.root);
            REQUIRE(kept.size() == 1);  // three times the same state of one game
            CHECK(bytes_of(kept.front()) == old);
        }
    }
}

TEST_CASE("saves: quick saves and the auto-saves of every turn keep another game too", "[app][saves]") {
    Game g = running_game("openmoo2-keep-more", save::SidecarMode::modern);
    const fs::path quick = app::quick_save_path(g.options, g.session);
    REQUIRE(app::write_quick_save(g.session, quick).empty());
    const std::string first = bytes_of(quick);
    for (const char* name : {"AUTOSAVE.omsave", "AUTOSAVE2.omsave"}) {
        std::ofstream(g.root / name, std::ios::binary) << first;
    }
    become_another_game(g.session);
    REQUIRE(app::write_quick_save(g.session, quick).empty());
    CHECK(backups_in(g.root).at("KEPT1.omsave") == first);
    // Two files: the older one falls out and is kept. One file: AUTOSAVE itself is about to be written over. The state
    // is the same each time and has one place.
    for (const int slots : {2, 1}) {
        fs::remove(g.root / "KEPT1.omsave");
        std::ofstream(g.root / "AUTOSAVE.omsave", std::ios::binary) << first;
        CHECK(app::shift_auto_saves(g.session, g.root, slots));
        CHECK(backups_in(g.root).at("KEPT1.omsave") == first);
        CHECK(app::shift_auto_saves(g.session, g.root, slots));
        CHECK(backups_in(g.root).size() == 1);
    }
}

namespace {

// The game of the session `turn` tenths of a stardate later.
save::SaveFile game_of_turn(const Game& g, int turn) {
    save::SaveFile out = *g.session.save;
    out.header.stardate_x10 = static_cast<std::uint16_t>(35100 + turn);
    return out;
}

// Which turns the saves of every turn hold: "3 2 1" = AUTOSAVE has turn 3; "-" = no file, "?" = no whole game. A last
// one behind "+" is AUTOSAVE0.
std::string turns_kept(const Game& g, int slots) {
    const std::string suffix = g.session.game_mode == save::SidecarMode::classic ? ".GAM" : ".omsave";
    const auto turn_in = [&](const std::string& name) -> std::string {
        if (!fs::exists(g.root / (name + suffix))) {
            return "-";
        }
        const auto read = save::load_save_with_sidecar(g.root / (name + suffix));
        // In Classic a whole game has its own sidecar.
        const bool whole = read && (suffix != ".GAM" || read->match == save::SidecarMatch::ok);
        return whole ? std::to_string(read->save.header.stardate_x10 - 35100) : "?";
    };
    std::string out;
    for (int slot = 1; slot <= slots; ++slot) {
        out += (slot == 1 ? "" : " ") + turn_in(slot == 1 ? "AUTOSAVE" : "AUTOSAVE" + std::to_string(slot));
    }
    const std::string fresh = turn_in("AUTOSAVE0");
    return fresh == "-" ? out : out + " + " + fresh;
}

}  // namespace

TEST_CASE("saves: a save of every turn that cannot be written costs no older one (#1110)", "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    const bool classic = mode == save::SidecarMode::classic;
    Game g = running_game(classic ? "openmoo2-turns-c" : "openmoo2-turns", mode);
    const std::string suffix = classic ? ".GAM" : ".omsave";
    for (int turn = 1; turn <= 6; ++turn) {
        REQUIRE(app::write_turn_save(g.session, g.root, 5, game_of_turn(g, turn)).empty());
    }
    CHECK(turns_kept(g, 6) == "6 5 4 3 2 -");
    // A disk without room, for several turns; then with it again.
    for (const std::uint64_t room : {0U, 1000U, 100'000U}) {
        const DiskFullAfter full(room);
        CHECK_FALSE(app::write_turn_save(g.session, g.root, 5, game_of_turn(g, 7)).empty());
        CHECK(turns_kept(g, 6) == "6 5 4 3 2 -");
    }
    REQUIRE(app::write_turn_save(g.session, g.root, 5, game_of_turn(g, 8)).empty());
    CHECK(turns_kept(g, 6) == "8 6 5 4 3 -");

    // A place that cannot be taken: the newest game waits, no other one goes.
    fs::remove_all(g.root / ("AUTOSAVE5" + suffix));
    fs::remove_all(g.root / ("AUTOSAVE5" + suffix + ".openmoo2"));
    fs::create_directories(g.root / ("AUTOSAVE5" + suffix) / "x");
    for (const int turn : {9, 10}) {
        REQUIRE(app::write_turn_save(g.session, g.root, 5, game_of_turn(g, turn)).empty());
        CHECK(turns_kept(g, 4) == "8 6 5 4 + " + std::to_string(turn));
    }
    fs::remove_all(g.root / ("AUTOSAVE5" + suffix));
    REQUIRE(app::write_turn_save(g.session, g.root, 5, game_of_turn(g, 11)).empty());
    CHECK(turns_kept(g, 6) == "11 10 8 6 5 -");

    // Another program holds one of them.
    for (const char* name : {"AUTOSAVE", "AUTOSAVE3", "AUTOSAVE5"}) {
        INFO("held: " << name);
        {
            const test::HeldFile lock(g.root / (name + suffix));
            if (!lock.holds()) {
                break;
            }
            (void)app::write_turn_save(g.session, g.root, 5, game_of_turn(g, 12));
        }
        // Outside Windows the held file has moved on under another name; the other program lets go of it there.
        for (const fs::directory_entry& entry : fs::directory_iterator(g.root)) {
            fs::permissions(entry.path(), fs::perms::owner_all, fs::perm_options::add);
        }
        // Every game but the oldest is still there, each one whole.
        const std::string after = " " + turns_kept(g, 5) + " ";
        INFO("kept: " << after);
        CHECK(after.find('?') == std::string::npos);
        for (const char* turn : {" 11 ", " 10 ", " 8 ", " 6 "}) {
            CHECK(after.find(turn) != std::string::npos);
        }
        // Back to the state of before.
        for (int slot = 0; slot <= 5; ++slot) {
            const std::string file = (slot == 1 ? "AUTOSAVE" : "AUTOSAVE" + std::to_string(slot)) + suffix;
            fs::remove(g.root / file);
            fs::remove(g.root / (file + ".openmoo2"));
        }
        for (const int turn : {5, 6, 8, 10, 11}) {
            REQUIRE(app::write_turn_save(g.session, g.root, 5, game_of_turn(g, turn)).empty());
        }
        REQUIRE(turns_kept(g, 5) == "11 10 8 6 5");
    }
}

TEST_CASE("saves: when the program ends while the saves of every turn move on, no turn is lost (#1110)",
          "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    const bool classic = mode == save::SidecarMode::classic;
    Game g = running_game(classic ? "openmoo2-turns-end-c" : "openmoo2-turns-end", mode);
    // What lies there: the turns in AUTOSAVE0, AUTOSAVE, AUTOSAVE2, AUTOSAVE3 (0 = no file), and what the next turn
    // makes of it with three files.
    struct State {
        std::array<int, 4> before;
        const char* after;
    };
    constexpr std::array<State, 5> kStates{{
        {{4, 3, 2, 1}, "5 4 3"},  // written, nothing moved
        {{4, 3, 0, 2}, "5 4 3"},  // one has moved
        {{4, 0, 3, 2}, "5 4 3"},  // all but the new one
        {{0, 4, 3, 2}, "5 4 3"},  // everything
        {{0, 0, 3, 2}, "5 3 2"},  // an older program: moved, not written
    }};
    for (const State& state : kStates) {
        fs::remove_all(g.root);
        fs::create_directories(g.root);
        for (std::size_t slot = 0; slot < state.before.size(); ++slot) {
            if (state.before[slot] != 0) {
                const std::string name = slot == 1 ? "AUTOSAVE" : "AUTOSAVE" + std::to_string(slot);
                REQUIRE(app::write_game_save(g.session, game_of_turn(g, state.before[slot]),
                                             g.root / (name + (classic ? ".GAM" : ".omsave")))
                            .empty());
            }
        }
        INFO("before: " << turns_kept(g, 3));
        REQUIRE(app::write_turn_save(g.session, g.root, 3, game_of_turn(g, 5)).empty());
        CHECK(turns_kept(g, 3) == state.after);
    }
}

TEST_CASE("saves: the player hears once that the save of every turn fails, until it works again (#1110)",
          "[app][saves][turn]") {
    Game g = running_game("openmoo2-turns-told", save::SidecarMode::modern, 35001);
    g.session.turn_save_dir = g.root;
    g.session.language = Language::english;
    const auto told = [&] {
        const std::string words = render::utf8_to_font_text(app::turn_not_saved_text(g.session));
        return std::ranges::count(g.session.pending_reports, words);
    };
    const fs::path blocked = g.root / "AUTOSAVE0.omsave.tmp";
    fs::create_directories(blocked / "x");
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(told() == 1);
    CHECK(app::turn_not_saved_text(g.session).find("AUTOSAVE.omsave") != std::string::npos);
    CHECK(app::turn_not_saved_text(g.session).find("cannot write") == std::string::npos);
    // Each turn has its own reports: none says it again.
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(told() == 0);
    fs::remove_all(blocked);
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(told() == 0);
    CHECK(fs::exists(g.root / "AUTOSAVE.omsave"));
    fs::create_directories(blocked / "x");
    REQUIRE(app::end_turn(g.session).empty());
    CHECK(told() == 1);
}

namespace {

// The path of a slot in the format of the session's mode.
fs::path slot_path(const Game& g, const std::string& name) {
    return g.root / (name + (g.session.game_mode == save::SidecarMode::classic ? ".GAM" : ".omsave"));
}

std::uint32_t full_checks(const app::Session& s) {
    return s.own_files->full_checks;
}

// Writes bytes over a file, as another program does.
void overwrite(const fs::path& file, const std::string& content) {
    std::ofstream(file, std::ios::binary | std::ios::trunc) << content;
}

}  // namespace

TEST_CASE("saves: the program's own file is not taken apart again (#580)", "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    const bool classic = mode == save::SidecarMode::classic;
    Game g = running_game(classic ? "openmoo2-own-c" : "openmoo2-own", mode);
    // Every way of writing, again and again, the game going on in between.
    for (int round = 0; round < 3; ++round) {
        auto later = std::make_shared<save::SaveFile>(*g.session.save);
        later->header.stardate_x10 += 1;
        g.session.save = later;
        REQUIRE(app::write_auto_save(g.session).empty());
        REQUIRE(app::save_to_slot(g.session, 1, "mine").empty());
        REQUIRE(app::write_quick_save(g.session, slot_path(g, "QUICKSAVE")).empty());
        REQUIRE(app::write_game_save(g.session, *g.session.save, slot_path(g, "TARGET")).empty());
        for (const int slots : {1, 1}) {
            app::shift_auto_saves(g.session, g.root, slots);
            REQUIRE(app::write_game_save(g.session, *g.session.save, slot_path(g, "AUTOSAVE")).empty());
        }
    }
    for (int turn = 0; turn < 6; ++turn) {  // three files: the memory moves with the renamed ones
        app::shift_auto_saves(g.session, g.root, 3);
        REQUIRE(app::write_game_save(g.session, *g.session.save, slot_path(g, "AUTOSAVE")).empty());
    }
    CHECK(full_checks(g.session) == 0);
    CHECK(backups_in(g.root).empty());

    // A loaded file is known too; another game loaded or started forgets everything.
    REQUIRE(app::load_into_session(g.options, g.session, slot_path(g, "SAVE1")).has_value());
    REQUIRE(app::save_to_slot(g.session, 1, "again").empty());
    CHECK(full_checks(g.session) == 0);
    REQUIRE(app::save_to_slot(g.session, 10, "again").empty());  // known before the load, not since
    CHECK(full_checks(g.session) == 1);
    CHECK(backups_in(g.root).empty());

    // A load that is refused leaves what is known.
    overwrite(slot_path(g, "SAVE2"), "no save");
    REQUIRE_FALSE(app::load_into_session(g.options, g.session, slot_path(g, "SAVE2")).has_value());
    REQUIRE(app::save_to_slot(g.session, 10, "again").empty());
    CHECK(full_checks(g.session) == 1);

    g.session.forget_game();
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(full_checks(g.session) == 1);  // the count starts anew with the memory
}

// #580: what another program puts into a slot is kept, whatever its size and time say.
TEST_CASE("saves: a file another program put in between is kept (#580)", "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    const bool classic = mode == save::SidecarMode::classic;
    Game g = running_game(classic ? "openmoo2-between-c" : "openmoo2-between", mode);
    Game b = running_game(classic ? "openmoo2-between-b-c" : "openmoo2-between-b", mode);
    become_another_game(b.session);
    const fs::path slot = slot_path(g, "SAVE10");
    REQUIRE(app::write_auto_save(g.session).empty());
    const auto own_size = fs::file_size(slot);
    const auto own_time = fs::last_write_time(slot);
    REQUIRE(app::write_auto_save(b.session).empty());
    const std::string theirs = bytes_of(slot_path(b, "SAVE10"));
    const std::string their_sidecar = classic ? bytes_of(save::sidecar_path(slot_path(b, "SAVE10"))) : "";

    // Program A saves, program B writes the same slot with its own game, A saves again.
    SECTION("written by the other program") {
        b.session.save_dir = g.root;
        REQUIRE(app::write_auto_save(b.session).empty());
    }
    SECTION("a file of the same size copied over it") {
        REQUIRE(theirs.size() == own_size);
        overwrite(slot, theirs);
        if (classic) {
            overwrite(save::sidecar_path(slot), their_sidecar);
        }
    }
    SECTION("same size and the same file time") {
        REQUIRE(theirs.size() == own_size);
        overwrite(slot, theirs);
        if (classic) {
            overwrite(save::sidecar_path(slot), their_sidecar);
        }
        fs::last_write_time(slot, own_time);
        REQUIRE((fs::last_write_time(slot) == own_time));  // (( )): macOS cannot print a file's time
    }
    const std::string put = bytes_of(slot);
    REQUIRE(app::write_auto_save(g.session).empty());
    const auto kept = backups_in(g.root);  // program B has kept the game of A before, too
    CHECK(std::ranges::any_of(kept, [&put](const auto& file) { return file.second == put; }));
    CHECK(bytes_of(slot) != put);
}

TEST_CASE("saves: a changed or missing sidecar beside the own save gets the whole check (#580)", "[app][saves]") {
    Game g = running_game("openmoo2-sidecar-check", save::SidecarMode::classic);
    REQUIRE(app::write_auto_save(g.session).empty());
    const fs::path sidecar = save::sidecar_path(g.root / "SAVE10.GAM");
    overwrite(sidecar, bytes_of(sidecar) + " ");
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(full_checks(g.session) == 1);
    fs::remove(sidecar);
    REQUIRE(app::write_auto_save(g.session).empty());
    CHECK(full_checks(g.session) == 2);
    CHECK(backups_in(g.root).empty());  // the save is this game's: no backup, as before
}

// The limit of the look before the write: what arrives after it is written over. It was so before #580 too.
TEST_CASE("saves: a file replaced between the check and the write is lost (#580)", "[app][saves]") {
    Game g = running_game("openmoo2-race", save::SidecarMode::modern);
    REQUIRE(app::write_auto_save(g.session).empty());
    const fs::path slot = g.root / "SAVE10.omsave";
    CHECK(app::Keeping(g.session, app::SaveWriter::automatic, *g.session.save).make_way(slot));
    overwrite(slot, std::string(1000, 'x'));  // not the program's: any other file
    REQUIRE(app::write_game_save(g.session, *g.session.save, slot).empty());
    // write_game_save looks at a file that is no save at all once more (#574): that one is still kept.
    CHECK(backups_in(g.root).at("SAVE10.omsave.backup") == std::string(1000, 'x'));
    Game b = running_game("openmoo2-race-b", save::SidecarMode::modern);
    become_another_game(b.session);
    REQUIRE(app::write_auto_save(b.session).empty());
    fs::remove(g.root / "SAVE10.omsave.backup");
    CHECK(app::Keeping(g.session, app::SaveWriter::automatic, *g.session.save).make_way(slot));
    overwrite(slot, bytes_of(b.root / "SAVE10.omsave"));
    REQUIRE(app::write_game_save(g.session, *g.session.save, slot).empty());
    CHECK(backups_in(g.root).empty());
}

// Of its files the session keeps the size and the checksum. A Remake save ends with that checksum itself, so another
// content before the old checksum must not pass, nor another checksum behind the old content (#1954).
TEST_CASE("saves: one other byte anywhere in the own file is noticed (#580, #1954)", "[app][saves]") {
    const auto mode = GENERATE(save::SidecarMode::modern, save::SidecarMode::classic);
    Game g = running_game("openmoo2-one-byte", mode);
    REQUIRE(app::write_auto_save(g.session).empty());
    const fs::path slot = slot_path(g, "SAVE10");
    REQUIRE(app::still_holds(g.session, slot));
    const std::string own = bytes_of(slot);
    for (const std::size_t at : {std::size_t{0}, own.size() / 2, own.size() - 41, own.size() - 40, own.size() - 33,
                                 own.size() - 32, own.size() - 1}) {
        INFO("byte " << at << " of " << own.size());
        std::string other = own;
        other[at] = static_cast<char>(other[at] ^ 1);
        overwrite(slot, other);
        CHECK_FALSE(app::still_holds(g.session, slot));
    }
    overwrite(slot, own + "x");
    CHECK_FALSE(app::still_holds(g.session, slot));
    overwrite(slot, own);
    CHECK(app::still_holds(g.session, slot));
}

namespace {
// Whether the disk takes "a" and "A" for two files (#2237): Linux, not Windows.
bool two_letter_cases(const fs::path& dir) {
    fs::create_directories(dir);
    std::ofstream(dir / "probe") << "x";
    const bool two = !fs::exists(dir / "PROBE");
    fs::remove(dir / "probe");
    return two;
}
// A save of the original, or of the Remake, written so many hours ago.
void put_aged(const fs::path& file, std::uint16_t stardate, int hours) {
    const auto game = synthetic_game(7, stardate);
    if (file.extension() == ".gam" || file.extension() == ".GAM") {
        REQUIRE(save::write_original_save_file(file, game).has_value());
    } else {
        save::Sidecar settings;
        settings.mode = save::SidecarMode::modern;
        REQUIRE(save::write_remake_game(file, game, settings, save::kOriginNewGame, {}).empty());
    }
    fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(hours));
}
// In which list a file stands; -1 = in none.
int list_of(const std::vector<app::SaveList>& lists, const fs::path& file) {
    for (std::size_t l = 0; l < lists.size(); ++l) {
        if (std::ranges::any_of(lists[l].slots, [&](const app::SaveSlot& s) { return s.file == file; })) {
            return static_cast<int>(l);
        }
    }
    return -1;
}
}  // namespace

TEST_CASE("saves: a slot that is there in two letter cases holds the newer game, and the other has a line (#2237)",
          "[app][saves][letter-case]") {
    if (!two_letter_cases(test::unique_root("openmoo2-letter-case"))) {
        SKIP("this disk takes both names for one");
    }
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        for (const char* suffix : {".gam", ".omsave"}) {
            const std::string capital = std::string{suffix} == ".gam" ? ".GAM" : ".omsave";
            Game g = running_game(classic ? "openmoo2-twins-c" : "openmoo2-twins", mode);
            fs::create_directories(g.root);
            const fs::path small_ten = g.root / (std::string{"save10"} + suffix), ten = g.root / ("SAVE10" + capital);
            const fs::path small_one = g.root / (std::string{"save1"} + suffix), one = g.root / ("SAVE1" + capital);
            // Hours ago: the small one newer, the large one newer, both at one time.
            for (const auto& [small_age, age] : {std::pair{2, 9}, std::pair{9, 2}, std::pair{5, 5}}) {
                INFO((classic ? "Classic " : "Remake ") << suffix << ' ' << small_age << " and " << age);
                put_aged(small_ten, 35100, small_age);
                put_aged(ten, 35200, age);
                fs::copy_file(small_ten, small_one, fs::copy_options::overwrite_existing);
                fs::copy_file(ten, one, fs::copy_options::overwrite_existing);
                fs::last_write_time(small_one, fs::last_write_time(small_ten));
                fs::last_write_time(one, small_age == age ? fs::last_write_time(small_one) : fs::last_write_time(ten));
                if (small_age == age) {
                    fs::last_write_time(ten, fs::last_write_time(small_ten));
                }
                const bool small_newer = small_age < age;
                const auto lists = app::list_saves(g.session);
                CHECK(lists.front().slots[9].file == (small_newer ? small_ten : ten));
                CHECK(lists.front().slots[0].file == (small_newer ? small_one : one));
                CHECK(lists.front().slots[9].stardate_x10 == (small_newer ? 35100U : 35200U));
                for (const fs::path& other : {small_newer ? ten : small_ten, small_newer ? one : small_one}) {
                    INFO(other);
                    const int at = list_of(lists, other);
                    REQUIRE(at > 0);
                    CHECK(lists[static_cast<std::size_t>(at)].kind == app::SaveListKind::others);
                }
                CHECK(app::own_slots(g.session).slots[9].file == (small_newer ? small_ten : ten));
                const app::ContinueStep step = app::first_step(g.session);
                CHECK(step.opens.file == (small_newer ? small_ten : ten));
            }
            // Saving writes the program's own name, and the save in small letters stays as it is.
            const std::string before = bytes_of(small_one);
            REQUIRE(app::save_to_slot(g.session, 1, "new").empty());
            CHECK(bytes_of(small_one) == before);
            const auto lists = app::list_saves(g.session);
            CHECK(lists.front().slots[0].name == "new");
            CHECK(list_of(lists, small_one) > 0);
        }
    }
}

TEST_CASE("saves: the second place and the original's folder in two letter cases (#2237)",
          "[app][saves][letter-case]") {
    if (!two_letter_cases(test::unique_root("openmoo2-letter-case"))) {
        SKIP("this disk takes both names for one");
    }
    Game g = running_game("openmoo2-twins-closed", save::SidecarMode::modern);
    fs::create_directories(g.root);
    for (const bool small_newer : {true, false}) {
        INFO("the small one is the newer one: " << small_newer);
        put_aged(g.root / "closed.omsave", 35100, small_newer ? 2 : 9);
        put_aged(g.root / "CLOSED.omsave", 35200, small_newer ? 9 : 2);
        CHECK(app::continue_slot(g.session, {}).slot.stardate_x10 == (small_newer ? 35100U : 35200U));
    }
    // Loading only: whatever the folder of the original game holds has a line.
    const fs::path original = g.root.parent_path() / "original";
    fs::create_directories(original);
    put_aged(original / "save4.gam", 35300, 9);
    put_aged(original / "SAVE4.GAM", 35400, 2);
    g.session.original_save_dirs = {original};
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        g.session.program_mode = mode;
        const auto lists = app::list_saves(g.session);
        const int newer = list_of(lists, original / "SAVE4.GAM"), older = list_of(lists, original / "save4.gam");
        REQUIRE(newer > 0);
        CHECK(lists[static_cast<std::size_t>(newer)].slots[3].stardate_x10 == 35400);
        CHECK(older == newer + 1);
        CHECK(lists.back().kind == app::SaveListKind::original);
    }
}

TEST_CASE("saves: Classic keeps a copy when it writes over another file than the one the slot shows (#2237)",
          "[app][saves][letter-case][classic]") {
    if (!two_letter_cases(test::unique_root("openmoo2-letter-case"))) {
        SKIP("this disk takes both names for one");
    }
    for (const int number : {1, 10}) {
        Game g = running_game("openmoo2-twins-copy", save::SidecarMode::classic);
        fs::create_directories(g.root);
        const fs::path small = g.root / std::format("save{}.gam", number),
                       large = g.root / std::format("SAVE{}.GAM", number);
        put_aged(large, 35001, 9);  // an older state of the running game
        put_aged(small, 35001, 2);
        const std::string before = bytes_of(large), shown = bytes_of(small);
        const auto save = [&] {
            return number == 10 ? app::write_auto_save(g.session) : app::save_to_slot(g.session, number, "new");
        };
        REQUIRE(save().empty());
        const fs::path copy = large.parent_path() / (large.filename().string() + ".backup");
        CHECK(bytes_of(copy) == before);
        CHECK(bytes_of(small) == shown);
        // Now the slot shows the program's own file: it is written over as in the original.
        REQUIRE(save().empty());
        CHECK_FALSE(fs::exists(copy.string() + "-2"));
    }
}

// The other kind of disk: a slot in small letters is the program's own file, written over as in the original.
TEST_CASE("saves: Classic makes no copy where the disk takes both letter cases for one file (#2237)",
          "[app][saves][letter-case][classic]") {
    if (two_letter_cases(test::unique_root("openmoo2-letter-case"))) {
        SKIP("this disk takes the names for two files");
    }
    for (const int number : {1, 10}) {
        Game g = running_game("openmoo2-one-name", save::SidecarMode::classic);
        fs::create_directories(g.root);
        const fs::path small = g.root / std::format("save{}.gam", number);
        put_aged(small, 35001, 2);  // an older state of the running game
        const std::string before = bytes_of(small);
        const std::string err =
            number == 10 ? app::write_auto_save(g.session) : app::save_to_slot(g.session, number, "new");
        REQUIRE(err.empty());
        CHECK(bytes_of(small) != before);
        CHECK_FALSE(fs::exists(g.root / std::format("SAVE{}.GAM.backup", number)));
    }
}
