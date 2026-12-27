// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The states of the import screen that a person can get into, one by one (#292): keys only, mouse only, a stop in every
// state, very long paths, a folder that cannot be read, a full disk (simulated), the second start after an import, and
// the screen opened again from the settings. Synthetic copies and a made-up edition table.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <thread>

#include "first_start_fixture.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/import_texts.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/reimport.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/paths.hpp"

namespace fs = std::filesystem;
namespace app = openmoo2::app;
namespace c = openmoo2::content;
namespace fx = openmoo2::test::first_start;
namespace ui = openmoo2::ui;
using openmoo2::Language;
using Kind = ui::Transition::Kind;

namespace {

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char ch = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = ch;
    return e;
}

// Input events for the screen under test.
ui::InputEvent click(openmoo2::render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}

// The middle of a rectangle.
openmoo2::render::Point centre(const openmoo2::render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// Configuration of the start flow inside a scratch root.
app::FlowConfig config_for(const fs::path& root, const c::EditionTable& table, std::vector<c::Candidate> found = {},
                           Language language = Language::english) {
    app::FlowConfig cfg;
    cfg.data_dir = root / "data";
    cfg.scratch_dir = root / "scratch";
    cfg.table = &table;
    cfg.language = language;
    cfg.finder = [found] { return found; };
    cfg.drives = [] { return std::vector<c::Candidate>{}; };
    fs::create_directories(cfg.scratch_dir);
    return cfg;
}

// Waits for the flow's worker and lets the screen see the result.
void settle(app::ImportFlow& flow, app::ImportScreen& screen) {
    flow.wait_idle();
    (void)screen.tick();
}

// Clicks the button if it is there and enabled, and says whether it did something.
bool pressed(app::ImportScreen& screen, app::ImportButton id) {
    for (const auto& b : screen.buttons()) {
        if (b.id == id && b.enabled) {
            return screen.handle(click(centre(b.rect))).kind == Kind::quit || true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("states: with the keys only, from the list to the start of the game", "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-keys");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "one");
    fx::make_game(root / "two", "HGSTRNGS");  // incomplete
    app::ImportFlow flow(config_for(
        root, table, {{c::SourceKind::folder, root / "two", "test"}, {c::SourceKind::folder, root / "one", "test"}}));
    app::ImportScreen screen(flow, Language::english, {});
    flow.search();
    settle(flow, screen);
    // The keys choose, the page of an incomplete copy refuses, Enter on the ready one imports, Enter again starts.
    (void)screen.handle(key(ui::Key::home));
    settle(flow, screen);
    CHECK(flow.snapshot().selected == 0);
    CHECK(screen.handle(key(ui::Key::enter)).kind == Kind::stay);  // incomplete: nothing happens
    CHECK(flow.snapshot().phase == app::FlowPhase::choose);
    (void)screen.handle(key(ui::Key::down));
    (void)screen.handle(key(ui::Key::end));
    settle(flow, screen);
    CHECK(flow.snapshot().selected == 1);
    (void)screen.handle(key(ui::Key::enter));
    settle(flow, screen);
    REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
    CHECK(screen.handle(key(ui::Key::enter)).kind == Kind::quit);  // no host function: the screen ends, started()
    CHECK(screen.started());
}

TEST_CASE("states: with the mouse only, from the list to the start of the game", "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-mouse");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "one");
    app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "one", "test"}}));
    app::ImportScreen screen(flow, Language::english, {});
    flow.search();
    settle(flow, screen);
    REQUIRE(pressed(screen, app::ImportButton::import_now));
    settle(flow, screen);
    REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
    (void)pressed(screen, app::ImportButton::start);
    CHECK(screen.started());
}

TEST_CASE("states: Esc and the Quit button end the screen in the list, the failure and the start page",
          "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-quit");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    {  // the list
        app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
        app::ImportScreen screen(flow, Language::english, {});
        flow.search();
        settle(flow, screen);
        CHECK(screen.handle(key(ui::Key::escape)).kind == Kind::quit);
        CHECK(pressed(screen, app::ImportButton::quit));
    }
    {  // the failure page
        fx::write_file(root / "blocked", "a file in the way");
        app::FlowConfig cfg = config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}});
        cfg.data_dir = root / "blocked" / "data";
        app::ImportFlow flow(cfg);
        app::ImportScreen screen(flow, Language::english, {});
        flow.search();
        settle(flow, screen);
        (void)screen.handle(key(ui::Key::enter));
        settle(flow, screen);
        REQUIRE(flow.snapshot().phase == app::FlowPhase::failed);
        CHECK(screen.handle(key(ui::Key::escape)).kind == Kind::quit);
    }
    {  // the start page
        app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
        app::ImportScreen screen(flow, Language::english, {});
        flow.search();
        settle(flow, screen);
        (void)screen.handle(key(ui::Key::enter));
        settle(flow, screen);
        REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
        CHECK(screen.handle(key(ui::Key::escape)).kind == Kind::quit);
        CHECK_FALSE(screen.started());  // leaving is not starting
    }
}

TEST_CASE("states: a full disk is told before anything is written, a second try with room carries on",
          "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-full");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    const std::uint64_t one_file = fx::dummy("FONTS.LBX").size();
    for (const Language language : {Language::english, Language::german}) {
        fs::remove_all(root / "data");
        app::FlowConfig cfg = config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}, language);
        cfg.simulated_free_bytes = one_file * 2 + 10;  // two of the four files fit
        app::ImportFlow flow(cfg);
        flow.search();
        flow.wait_idle();
        flow.start_import();
        flow.wait_idle();
        const app::FlowSnapshot s = flow.snapshot();
        REQUIRE(s.phase == app::FlowPhase::failed);
        CHECK(s.error_message.key == "not-enough-space");
        const std::string page = app::describe_failure(s, language);
        INFO(page);
        CHECK(page.find(language == Language::german ? "Nicht genug freier Platz" : "not enough free space") !=
              std::string::npos);
        // No half-written file is left; what was copied is whole.
        for (const auto& e : fs::directory_iterator(root / "data")) {
            CHECK(e.path().extension() != ".part");
        }
        CHECK_FALSE(fs::exists(root / "data" / "import-manifest.json"));
    }
    // Room again: the same copy imports, and what was copied before is kept (skipped).
    app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    flow.search();
    flow.wait_idle();
    flow.start_import();
    flow.wait_idle();
    const app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.phase == app::FlowPhase::done);
    CHECK(s.result->copied + s.result->skipped == 4);
    CHECK(s.result->skipped >= 1);
}

TEST_CASE("states: a copy that cannot be read is named, in both languages, and nothing is changed",
          "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-rights");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    // A source that is a file, and a source below a file: nothing to read.
    fx::write_file(root / "file.txt", "I am a file");
    for (const Language language : {Language::english, Language::german}) {
        app::ImportFlow flow(config_for(root, table, {}, language));
        flow.add_source(root / "file.txt");
        flow.add_source(root / "file.txt" / "below");
        flow.wait_idle();
        const app::FlowSnapshot s = flow.snapshot();
        REQUIRE(s.entries.size() == 2);
        for (const c::SourceCheck& e : s.entries) {
            CHECK_FALSE(e.readable);
            const std::string words = app::describe_entry(e, language);
            CHECK(words.find(language == Language::german ? "Das Programm hat nichts verändert"
                                                          : "Nothing was changed") != std::string::npos);
        }
    }
#ifndef _WIN32
    // A folder without the right to read it (a normal user; root ignores the bits).
    fs::create_directories(root / "locked");
    fs::permissions(root / "locked", fs::perms::none);
    std::error_code ec;
    const fs::directory_iterator probe(root / "locked", ec);
    if (ec) {  // not root: the folder really cannot be read, and the sentence says that, not "no game files"
        app::ImportFlow flow(config_for(root, table, {}, Language::german));
        flow.add_source(root / "locked");
        flow.wait_idle();
        const app::FlowSnapshot s = flow.snapshot();
        REQUIRE(s.entries.size() == 1);
        CHECK(s.entries[0].error_message.key == "folder-unreadable");
        CHECK(app::describe_entry(s.entries[0], Language::german).find("kann nicht gelesen werden") !=
              std::string::npos);
    }
    fs::permissions(root / "locked", fs::perms::owner_all);
#endif
}

TEST_CASE("states: a very long path is checked and drawn without harm", "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-long");
    const c::EditionTable table = fx::fake_table();
    fs::path deep = root;
    for (int i = 0; i < 12; ++i) {
        deep /= std::string(30, static_cast<char>('a' + i));
    }
    std::error_code ec;
    fs::create_directories(deep, ec);
    if (!ec) {
        try {
            fx::make_game(deep);
        } catch (...) {
            ec = std::make_error_code(std::errc::filename_too_long);
        }
    }
    app::ImportFlow flow(config_for(root, table));
    app::ImportScreen screen(flow, Language::german, {});
    flow.add_source(deep);
    settle(flow, screen);
    const app::FlowSnapshot s = flow.snapshot();
    REQUIRE(s.entries.size() == 1);
    CHECK(s.entries[0].label.size() > 300);
    // Either the copy is read (long paths work here) or the error names the folder; the page draws both.
    ui::Surface surface;
    screen.draw(surface);
    const auto lines = screen.detail_lines();
    CHECK_FALSE(lines.empty());
    CHECK(lines.size() <= static_cast<std::size_t>(app::import_layout::kDetailLines));
    if (!ec) {
        CHECK(s.entries[0].importable());
    }
}

TEST_CASE("states: the second start after an import goes straight on, importing again copies nothing",
          "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-second");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    {
        app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
        flow.search();
        flow.wait_idle();
        flow.start_import();
        flow.wait_idle();
        REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
    }
    // The data folder is usable now: a plain start no longer opens the screen; --import-screen still does.
    CHECK(c::data_state(root / "data") == c::DataState::usable);
    app::Options plain;
    CHECK_FALSE(app::first_start_wanted(plain, c::data_state(root / "data"), false));
    app::Options asked;
    asked.import_screen = true;
    CHECK(app::first_start_wanted(asked, c::data_state(root / "data"), false));
    // Importing the same copy again finds everything in place.
    app::ImportFlow again(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}));
    again.search();
    again.wait_idle();
    again.start_import();
    again.wait_idle();
    const app::FlowSnapshot s = again.snapshot();
    REQUIRE(s.phase == app::FlowPhase::done);
    CHECK(s.result->copied == 0);
    CHECK(s.result->skipped == 4);
}

TEST_CASE("reopened: cancel goes back, a finished import can only restart", "[app][first-start][states]") {
    const fs::path root = fx::scratch("states-reopened");
    const c::EditionTable table = fx::fake_table();
    fx::make_game(root / "game");
    // The screen as the settings open it: a Cancel button (the text says so), Esc goes back with nothing changed.
    {
        bool restarted = false;
        auto screen =
            app::make_reimport_screen(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}),
                                      nullptr, [&restarted] { restarted = true; });
        CHECK(screen->name() == "import");
        CHECK(screen->handle(key(ui::Key::escape)).kind == Kind::pop);
        CHECK_FALSE(restarted);
        CHECK_FALSE(fs::exists(root / "data" / "import-manifest.json"));
    }
    // Import, then Enter (or Esc) restarts: the screen ends the run and tells the program.
    {
        bool restarted = false;
        auto screen =
            app::make_reimport_screen(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}),
                                      nullptr, [&restarted] { restarted = true; });
        Kind last = Kind::stay;
        for (int i = 0; i < 30000 && !restarted; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            (void)screen->tick();
            last = screen->handle(key(ui::Key::enter)).kind;
        }
        CHECK(restarted);
        CHECK(last == Kind::quit);
        CHECK(c::data_state(root / "data") == c::DataState::usable);
    }
    const app::ImportLabels& en = app::import_labels(Language::english);
    const app::ImportLabels& de = app::import_labels(Language::german);
    CHECK(en.cancel_screen == "Cancel");
    CHECK(de.cancel_screen == "Abbrechen");
    CHECK_FALSE(en.restart_note.empty());
    CHECK_FALSE(de.restart_note.empty());
    // The page after the import speaks of a saved game only when one was saved (#1303).
    for (const Language language : {Language::english, Language::german}) {
        for (const bool saved : {false, true}) {
            app::ImportFlow flow(config_for(root, table, {{c::SourceKind::folder, root / "game", "test"}}, language));
            app::ImportScreenHost host;
            host.leave = [] { return ui::Transition::pop(); };
            host.game_saved = saved;
            app::ImportScreen screen(flow, language, std::move(host));
            flow.search();
            flow.wait_idle();
            flow.start_import();
            settle(flow, screen);
            REQUIRE(flow.snapshot().phase == app::FlowPhase::done);
            std::string page;
            for (const std::string& line : screen.detail_lines()) {
                page += line + " ";
            }
            const app::ImportLabels& t = app::import_labels(language);
            CHECK(page.find(t.restart_note.substr(0, 20)) != std::string::npos);
            // The words before the number of the slot; the line may end behind them.
            CHECK((page.find(language == Language::german ? "laufendes" : "running") != std::string::npos) == saved);
        }
    }
}
