// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the logic behind the import screen (#292): finding copies, checking what the player adds, importing, errors.
// Synthetic folders and disc images, a made-up edition table; nothing needs the player's game data.
#include "openmoo2/app/import_flow.hpp"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

#include "first_start_fixture.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace fx = openmoo2::test::first_start;
namespace ui = openmoo2::ui;

namespace {

// Configuration of the start flow inside a scratch root.
app::FlowConfig config_for(const fs::path& root, const c::EditionTable& table, std::vector<c::Candidate> found = {}) {
    app::FlowConfig cfg;
    cfg.data_dir = root / "data";
    cfg.scratch_dir = root / "scratch";
    cfg.table = &table;
    cfg.finder = [found] { return found; };
    cfg.drives = [] { return std::vector<c::Candidate>{}; };
    fs::create_directories(cfg.scratch_dir);
    return cfg;
}

}  // namespace

TEST_CASE("import flow: finds an installed copy by itself and selects it", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-find");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "partial", "HGSTRNGS");
    fx::make_game(root / "good");
    app::ImportFlow flow(config_for(
        root, table, {{c::SourceKind::folder, root / "partial", "test"}, {c::SourceKind::gog, root / "good", "test"}}));
    flow.search();
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    CHECK_FALSE(s.searching);
    REQUIRE(s.entries.size() == 2);
    CHECK(s.phase == app::FlowPhase::choose);
    CHECK(s.selected == 1);  // the first one that can be imported
    CHECK(flow.can_import());
}

TEST_CASE("import flow: nothing found leaves an empty list and no import", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-none");
    const c::EditionTable table = fx::fake_table();
    app::ImportFlow flow(config_for(root, table));
    flow.search();
    flow.wait_idle();
    CHECK(flow.snapshot().entries.empty());
    CHECK_FALSE(flow.can_import());
    flow.start_import();
    CHECK(flow.snapshot().notice == app::FlowNotice::nothing_to_import);
    CHECK(flow.snapshot().phase == app::FlowPhase::choose);
}

TEST_CASE("import flow: adds a folder, a disc image, refuses doubles, removes", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-add");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "folder");
    fx::make_disc_image(root / "game.iso");
    fx::write_file(root / "other" / "readme.txt", "nothing");
    app::ImportFlow flow(config_for(root, table));
    flow.add_source(root / "folder");
    flow.add_source(root / "game.iso");
    flow.add_source(root / "folder");
    flow.add_source(root / "other");
    flow.add_source(root / "missing");
    flow.wait_idle();
    app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 4);
    CHECK(s.entries[0].importable());
    CHECK(s.entries[1].importable());
    CHECK(s.entries[1].source.kind == c::SourceKind::disc_image);
    CHECK_FALSE(s.entries[2].readable);  // a folder without game files
    CHECK_FALSE(s.entries[3].readable);
    CHECK(s.notice == app::FlowNotice::already_listed);
    CHECK_FALSE(fs::is_empty(root / "scratch"));  // the image's extracted files wait for the import (once is enough)

    flow.select(1);
    CHECK(flow.snapshot().selected == 1);
    flow.remove(0);
    s = flow.snapshot();
    REQUIRE(s.entries.size() == 3);
    CHECK(s.entries[0].source.kind == c::SourceKind::disc_image);
    CHECK(s.selected == 0);
    flow.select(99);  // out of range: ignored
    CHECK(flow.snapshot().selected == 0);
    flow.remove(0);  // the disc image: its scratch copy goes with it
    s = flow.snapshot();
    CHECK(s.entries.size() == 2);
    CHECK(fs::is_empty(root / "scratch"));
}

TEST_CASE("import flow: a copy that was repaired and added again gets its new verdict (#1306)", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-again");
    const c::EditionTable table = fx::fake_table();
    fx::write_file(root / "game" / "readme.txt", "nothing");
    fx::write_file(root / "other" / "readme.txt", "nothing");
    app::ImportFlow flow(config_for(root, table));
    flow.add_source(root / "game");
    flow.add_source(root / "other");
    flow.wait_idle();
    REQUIRE(flow.snapshot().entries.size() == 2);
    CHECK_FALSE(flow.snapshot().entries[0].readable);
    flow.select(1);
    fx::make_game(root / "game");
    flow.add_source(root / "game");
    flow.wait_idle();
    app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 2);
    CHECK(s.entries[0].importable());
    CHECK(s.selected == 0);  // the only one that is ready
    CHECK(s.notice == app::FlowNotice::none);
    CHECK(flow.can_import());
    // Nothing new: the entry stays, and the screen says so.
    flow.add_source(root / "game");
    flow.wait_idle();
    s = flow.snapshot();
    CHECK(s.entries.size() == 2);
    CHECK(s.notice == app::FlowNotice::already_listed);
    flow.tell(app::FlowNotice::dialog_failed);
    CHECK(flow.snapshot().notice == app::FlowNotice::dialog_failed);
}

TEST_CASE("import flow: the drive button says so when there is no disc, and lists one that is there",
          "[app][first-start]") {
    const fs::path root = fx::scratch("flow-drive");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "disc");
    {
        app::ImportFlow flow(config_for(root, table));
        flow.add_drives();
        flow.wait_idle();
        CHECK(flow.snapshot().notice == app::FlowNotice::no_drive);
        CHECK(flow.snapshot().entries.empty());
    }
    app::FlowConfig cfg = config_for(root, table);
    cfg.drives = [root] { return std::vector<c::Candidate>{{c::SourceKind::folder, root / "disc", "drive"}}; };
    app::ImportFlow flow(cfg);
    flow.add_drives();
    flow.wait_idle();
    CHECK(flow.snapshot().entries.size() == 1);
    CHECK(flow.can_import());
}

// A drive needs seconds until its disc turns: the screen says meanwhile that it is at work (#1647).
TEST_CASE("import flow: while a drive starts the check can be stopped and nothing imported", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-slow-drive");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    fx::make_game(root / "disc");
    std::atomic<bool> asked{false}, turns{false};
    std::vector<c::Candidate> in_drive;
    app::FlowConfig cfg = config_for(root, table);
    cfg.drives = [&] {
        asked = true;
        while (!turns) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return in_drive;
    };
    app::ImportFlow flow(cfg);
    app::ImportScreen screen(flow, openmoo2::Language::english, {});
    const auto shows = [&screen](app::ImportButton id) {
        (void)screen.tick();
        return std::ranges::any_of(screen.buttons(), [id](const auto& b) { return b.id == id; });
    };
    flow.add_source(root / "game");
    flow.wait_idle();
    REQUIRE(flow.can_import());
    REQUIRE(shows(app::ImportButton::import_now));
    const auto look = [&] {
        asked = turns = false;
        flow.add_drives();
        CHECK(flow.snapshot().searching);  // at once
        while (!asked) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(flow.snapshot().searching);
        CHECK(shows(app::ImportButton::stop_check));
        CHECK_FALSE(shows(app::ImportButton::import_now));
    };
    // No disc, then one.
    look();
    turns = true;
    flow.wait_idle();
    CHECK_FALSE(flow.snapshot().searching);
    CHECK(flow.snapshot().notice == app::FlowNotice::no_drive);
    CHECK(shows(app::ImportButton::import_now));
    in_drive = {{c::SourceKind::folder, root / "disc", "drive"}};
    // Stopped, and an import ordered before the drive has answered: its disc stays out.
    look();
    flow.cancel();
    CHECK(shows(app::ImportButton::import_now));
    flow.start_import();
    turns = true;
    flow.wait_idle();
    CHECK(flow.snapshot().phase == app::FlowPhase::done);
    CHECK(flow.snapshot().entries.size() == 1);
}

TEST_CASE("import flow: a drive that fails ends the search", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-drive-fails");
    const c::EditionTable table = fx::fake_table();
    app::FlowConfig cfg = config_for(root, table);
    cfg.drives = []() -> std::vector<c::Candidate> { throw std::runtime_error("the drive is gone"); };
    app::ImportFlow flow(cfg);
    flow.add_drives();
    flow.wait_idle();
    CHECK_FALSE(flow.snapshot().searching);
}

TEST_CASE("import flow: imports the selected copy and only reads the original", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-import");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    flow.search();
    flow.wait_idle();
    REQUIRE(flow.can_import());
    flow.start_import();
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.phase == app::FlowPhase::done);
    REQUIRE(s.result.has_value());
    CHECK(s.result->copied == 4);
    CHECK(s.result->detection.edition_id == "fake-a");
    CHECK(c::data_state(root / "data") == c::DataState::usable);
    for (const char* n : fx::kNames) {
        CHECK(fs::exists(root / "data" / n));
        CHECK(c::hash_file(root / "game" / n) == openmoo2::sha256_hex(fx::dummy(n)));  // the original is unchanged
    }
    // A second import into the same folder copies nothing new.
    app::ImportFlow again(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    again.search();
    again.wait_idle();
    again.start_import();
    again.wait_idle();
    REQUIRE(again.snapshot().result.has_value());
    CHECK(again.snapshot().result->copied == 0);
    CHECK(again.snapshot().result->skipped == 4);
}

TEST_CASE("import flow: imports from a disc image", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-iso");
    const c::EditionTable table = fx::fake_table();
    fx::make_disc_image(root / "game.iso");
    app::ImportFlow flow(config_for(root, table));
    flow.add_source(root / "game.iso");
    flow.wait_idle();
    REQUIRE(flow.can_import());
    flow.start_import();
    flow.wait_idle();
    CHECK(flow.snapshot().phase == app::FlowPhase::done);
    CHECK(fs::exists(root / "data" / "FONTS.LBX"));
    CHECK(fs::is_empty(root / "scratch"));
}

TEST_CASE("import flow: an error names the file and the reason, and the list comes back", "[app][first-start]") {
    const fs::path root = fx::scratch("flow-fail");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    // The data folder is a file: the import cannot create it.
    fx::write_file(root / "data", "I am a file");
    app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    flow.search();
    flow.wait_idle();
    flow.start_import();
    flow.wait_idle();
    app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.phase == app::FlowPhase::failed);
    CHECK_FALSE(s.error_code.empty());
    CHECK(s.error.find("data") != std::string::npos);
    const std::string words = app::describe_failure(s, openmoo2::Language::english);
    CHECK(words.find(s.error) != std::string::npos);
    CHECK(words.find("not changed") != std::string::npos);
    flow.back_to_list();
    s = flow.snapshot();
    CHECK(s.phase == app::FlowPhase::choose);
    CHECK(s.entries.size() == 1);
    CHECK(fs::exists(root / "game" / "FONTS.LBX"));
}

// The import is held at its first file until the stop was asked for: an import that ran to its end is no stopped one
// (#1189). Stopped by the program, and by Escape on the page of the running import.
TEST_CASE("import flow: a stopped import returns to the list, leaves no game and can be started again",
          "[app][first-start]") {
    for (const bool by_key : {false, true}) {
        CAPTURE(by_key);
        const fs::path root = fx::scratch("flow-stop");
        const c::EditionTable table = fx::fake_table();
        fx::make_game(root / "game");
        std::atomic<bool> hold{false};
        std::atomic<bool> held{false};
        app::FlowConfig cfg = config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}});
        cfg.on_file_hook = [&](std::string_view) {
            while (hold) {
                held = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        app::ImportFlow flow(cfg);
        app::ImportScreen screen(flow, openmoo2::Language::english, {});
        flow.search();
        flow.wait_idle();
        hold = true;
        flow.start_import();
        for (int ms = 0; ms < 30000 && !held; ++ms) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        (void)screen.tick();
        if (by_key) {
            ui::InputEvent escape;
            escape.type = ui::InputEvent::Type::key_down;
            escape.key = ui::Key::escape;
            CHECK(screen.handle(escape).kind == ui::Transition::Kind::stay);
        } else {
            flow.cancel();
        }
        hold = false;
        flow.wait_idle();
        REQUIRE(held);  // else the import never came to a file
        const app::FlowSnapshot s = flow.snapshot();
        CHECK(s.phase == app::FlowPhase::choose);
        CHECK(s.notice == app::FlowNotice::cancelled);
        CHECK_FALSE(s.result.has_value());
        CHECK(s.entries.size() == 1);  // the copy is still in the list
        CHECK_FALSE(fs::exists(root / "data" / "import-manifest.json"));
        CHECK(fs::exists(root / "game" / "FONTS.LBX"));  // the player's copy is only read

        flow.start_import();
        flow.wait_idle();
        CHECK(flow.snapshot().phase == app::FlowPhase::done);
        CHECK(fs::exists(root / "data" / "import-manifest.json"));
    }
}
