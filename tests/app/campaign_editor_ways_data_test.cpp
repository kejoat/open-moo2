// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ways out of the campaign editor and of its test games (#1638): nobody loses work without a word, a test never
// ends in the main menu, and a real game is never taken for a test. Needs MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "editor_program.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/reimport.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/ui/message_box.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

TEST_CASE("campaign editor: a real game of the same campaign is no test (needs MOO2_LBX_DIR)",
          "[app][editor][review][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-editor-real");
    for (const auto saving : {campaign::Saving::any_time, campaign::Saving::never}) {
        Program p(dir, root, save::SidecarMode::modern, Language::english);
        auto screen = app::open_campaign_editor(p.options, p.session);
        REQUIRE(screen.has_value());
        p.stack.push(std::move(*screen));
        const campaign::PackageFiles files = p.editor().work().document().files();
        p.play();
        p.session.campaign.reset();  // left by GAME, NEW GAME: nobody went back to the editor
        auto package = campaign::open_package(files);
        REQUIRE(package.has_value());
        auto real = std::make_shared<campaign::Package>(**package);
        real->campaign.saving = saving;
        auto started = app::start_campaign(p.options, p.session, std::move(real), campaign::Level::normal);
        REQUIRE(started.has_value());
        p.stack.request(std::move(*started));
        (void)p.read_boxes();
        REQUIRE(p.stack.top()->name() == "galaxy-map");
        app::EditorTestBar bar(p.session, p.stack);
        CHECK_FALSE(bar.visible());
        CHECK_FALSE(bar.key(press_of(ui::Key::character, 'e', true)));
        CHECK_FALSE(app::reach_goal_of_test(p.session));
        CHECK(p.stack.top()->name() == "galaxy-map");
        CHECK(p.session.campaign);
    }
}

TEST_CASE("campaign editor: Escape before the first map leads back to the editor (needs MOO2_LBX_DIR)",
          "[app][editor][review][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-editor-windows");
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    auto first = app::open_campaign_editor(p.options, p.session);
    REQUIRE(first.has_value());
    campaign::PackageFiles files = dynamic_cast<ui::EditorScreen&>(**first).work().document().files();
    // Written by hand: the campaign begins with the windows of a new game.
    const fs::path folder = editor::work_folder(root) / "windows";
    for (auto& [name, text] : files.files) {
        const std::string_view player = "\"player\": { \"race\": 5";
        if (const auto at = text.find(player); at != std::string::npos) {
            text.insert(at + player.size(), ", \"screens\": \"new_game\"");
        }
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    auto screen = app::open_campaign_editor(p.options, p.session, folder);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    p.stack.push(std::move(*screen));
    for (int n = 0; n < 100 && p.editor().focus() != ui::editor_spot::kPlay; ++n) {
        p.press(ui::Key::tab);
    }
    p.press(ui::Key::enter);
    REQUIRE(p.stack.top()->name() != "galaxy-map");
    REQUIRE(p.stack.top()->name() != "campaign-editor");
    app::EditorTestBar bar(p.session, p.stack);
    ui::Surface surface;
    for (int n = 0; n < 5 * ui::ScreenStack::kTicksPerSecond && p.stack.top()->name() != "campaign-editor"; ++n) {
        if (n % ui::ScreenStack::kTicksPerSecond == 0 && p.stack.top()->name() != "main-menu") {
            p.press(ui::Key::escape);
        }
        p.stack.tick();  // the clock of the main loop, which also ends a fade
        bar.tick();
        p.stack.draw(surface);
    }
    CHECK(p.stack.top()->name() == "campaign-editor");
    CHECK(p.menus == 0);
}

namespace {

// The name on the disk after the program has gone; "" = there is no campaign.
std::string title_on_disk(const fs::path& root) {
    const std::vector<fs::path> made = app::campaigns_in(editor::work_folder(root));
    if (made.empty()) {
        return {};
    }
    const auto files = campaign::read_folder(made.front());
    REQUIRE(files.has_value());
    const std::string* text = files->find("text/en.json");
    REQUIRE(text != nullptr);
    return text->find("\"Unsaved work\"") != std::string::npos ? "Unsaved work" : "something else";
}

// An editor whose campaign has got its name a moment ago; `blocked`: a file stands where its folder has to be.
void leave_unsaved(Program& p, const fs::path& root, bool blocked, bool in_test) {
    fs::remove_all(root);
    fs::create_directories(root);
    if (blocked) {
        std::ofstream(root / "work") << "in the way";
    }
    p.options.headless = false;  // somebody sits there and can answer
    p.session.save_dir = p.session.auto_save_dir = root / "saves";
    auto screen = app::open_campaign_editor(p.options, p.session);
    REQUIRE(screen.has_value());
    p.stack.push(std::move(*screen));
    for (const char c : std::string_view{"Unsaved work"}) {
        c == ' ' ? p.press(ui::Key::space) : p.press(ui::Key::character, c);
    }
    REQUIRE(p.editor().work().plan().title == "Unsaved work");
    if (!in_test) {
        return;
    }
    for (int n = 0; n < 100 && p.editor().focus() != ui::editor_spot::kPlay; ++n) {
        p.press(ui::Key::tab);
    }
    for (int n = 0; n < 2 && p.stack.top()->name() != "galaxy-map";
         ++n) {  // again when it is told that nothing is saved
        p.press(ui::Key::enter);
    }
    (void)p.read_boxes();
    REQUIRE(p.stack.top()->name() == "galaxy-map");
    REQUIRE(app::editor_test_runs(p.session));
}

enum class Way : std::uint8_t { x_of_window, end_of_windows, end_by_error, escape, quit };
struct Row {
    std::string_view name;
    Way way;
    bool in_test;
    bool blocked;           // nothing can be written
    std::string_view disk;  // the name that is on the disk afterwards
    bool asked;             // the player is told and can stay
};

}  // namespace

// Every way out of the editor and of a test, as a table. A real crash (a signal, the power) costs what the last second
// has changed; the campaign on the disk stays whole (tests/editor/storage_test.cpp).
TEST_CASE("campaign editor: no way out loses work without a word (needs MOO2_LBX_DIR)", "[app][editor][review][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-editor-ways");
    constexpr std::string_view kKept = "Unsaved work";
    const std::vector<Row> rows{
        {"X in the editor", Way::x_of_window, false, false, kKept, false},
        {"X in the editor, the disk refuses", Way::x_of_window, false, true, "", true},
        {"X in a test", Way::x_of_window, true, false, kKept, false},
        {"X in a test, the disk refuses", Way::x_of_window, true, true, "", true},
        {"the end of Windows in the editor", Way::end_of_windows, false, false, kKept, false},
        {"the end of Windows in a test", Way::end_of_windows, true, false, kKept, false},
        {"the end of Windows, the disk refuses", Way::end_of_windows, false, true, "", false},  // nobody can answer
        {"an error in the editor", Way::end_by_error, false, false, kKept, false},
        {"an error in a test", Way::end_by_error, true, false, kKept, false},
        {"Escape in the editor", Way::escape, false, false, kKept, false},
        {"Escape in the editor, the disk refuses", Way::escape, false, true, "", true},
        {"QUIT in a test", Way::quit, true, false, kKept, false},
        {"QUIT in a test, the disk refuses", Way::quit, true, true, "", false},  // back in the editor with everything
    };
    for (const Row& row : rows) {
        INFO(row.name);
        auto p = std::make_unique<Program>(dir, root, save::SidecarMode::modern, Language::english);
        leave_unsaved(*p, root, row.blocked, row.in_test);
        if (row.way == Way::x_of_window || row.way == Way::end_of_windows) {
            const auto question = app::close_program(p->options, p->session, row.way == Way::x_of_window);
            CHECK((question != nullptr) == row.asked);
        } else if (row.way == Way::escape) {
            p->press(ui::Key::escape);
            CHECK((p->stack.top()->name() != "campaign-list") == row.asked);
            if (row.asked) {
                // A long sentence comes as a box over the editor; the same key closes it, and the next one leaves.
                for (int n = 0; n < 3 && p->stack.top()->name() != "campaign-editor"; ++n) {
                    p->press(ui::Key::escape);
                }
                REQUIRE(p->stack.top()->name() == "campaign-editor");
                CHECK(p->editor().work().plan().title == kKept);
                p->press(ui::Key::escape);
                CHECK(p->stack.top()->name() == "campaign-list");
            }
        } else if (row.way == Way::quit) {
            p->stack.request(app::leave_running_campaign(p->session));
            REQUIRE(p->stack.top()->name() == "campaign-editor");
            CHECK(p->editor().work().plan().title == kKept);
        } else {
            p.reset();  // the main loop is left, everything goes away
        }
        CHECK(title_on_disk(root) == row.disk);
    }
    // The disk was full while the test began, and has room later: then it is saved during the test. Whoever goes on to
    // another game gives the desk up only after that.
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    leave_unsaved(p, root, true, true);
    app::EditorTestBar bar(p.session, p.stack);
    p.session.campaign.reset();
    bar.tick();
    CHECK(p.session.editor_test);
    fs::remove(root / "work");
    for (int n = 0; n < 6 * ui::ScreenStack::kTicksPerSecond; ++n) {
        bar.tick();
    }
    CHECK(title_on_disk(root) == kKept);
    CHECK_FALSE(p.session.editor_test);
}

// A test whose campaign could not be saved, and then a normal game loaded from the menu of the test: the editor waits
// behind it. The game must be on the disk when the program ends, and nothing goes without a word.
TEST_CASE(
    "campaign editor: a real game behind which the editor waits is saved whichever way the program ends (needs "
    "MOO2_LBX_DIR)",
    "[app][editor][review][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-editor-behind");
    const auto real_game = [&](bool saves_blocked) {
        auto p = std::make_unique<Program>(dir, root, save::SidecarMode::modern, Language::english);
        leave_unsaved(*p, root, true, true);
        p->session.campaign.reset();  // from here on it is a game like any other
        p->session.journal.emplace_back("35001 something");
        if (saves_blocked) {
            std::ofstream(root / "saves") << "in the way";
        }
        return p;
    };
    const auto saved = [&] { return fs::exists(root / "saves" / "SAVE10.omsave"); };
    const auto boxes_until_the_end = [](Program& p) {
        int boxes = 0;
        while (!p.stack.finished() && p.stack.top()->name() == "confirm-box" && boxes < 9) {
            ++boxes;
            p.press(ui::Key::character, 'y');
        }
        return boxes;
    };
    {
        INFO("the X of the window");
        auto p = real_game(false);
        REQUIRE_FALSE(saved());
        auto question = app::close_program(p->options, p->session, true);
        REQUIRE(question != nullptr);  // about the editor
        p->stack.push(std::move(question));
        CHECK(boxes_until_the_end(*p) == 1);
        CHECK(p->stack.finished());
        CHECK(saved());
    }
    {
        INFO("the X of the window, and the game cannot be saved either");
        auto p = real_game(true);
        auto question = app::close_program(p->options, p->session, true);
        REQUIRE(question != nullptr);
        p->stack.push(std::move(question));
        CHECK(boxes_until_the_end(*p) == 2);
        CHECK(p->stack.finished());
    }
    {
        INFO("the end of Windows: nobody can answer");
        auto p = real_game(false);
        CHECK(app::close_program(p->options, p->session, false) == nullptr);
        CHECK(saved());
    }
    for (const std::string way : {"the X of the window", "QUIT in the menu", "another copy of the game"}) {
        INFO("ENTER alone loses nothing (#2341): " << way);
        auto p = real_game(false);
        platform::Window window({.title = "test", .hidden = true});
        if (way.starts_with("the X")) {
            p->stack.push(app::close_program(p->options, p->session, true));
        } else if (way.starts_with("QUIT")) {
            p->stack.request(app::leave_program(p->options, p->session));
        } else {
            p->stack.request(app::ask_reimport(p->session, p->options, window, [] {}));
            p->press(ui::Key::character, 'y');
        }
        const auto* box = dynamic_cast<const ui::ConfirmBoxScreen*>(p->stack.top());
        REQUIRE(box != nullptr);
        CHECK(box->text().find("in the editor is not saved") != std::string::npos);
        p->press(ui::Key::enter);
        CHECK_FALSE(p->stack.finished());
        CHECK(p->stack.top() != box);
        CHECK(p->stack.top()->name() != "import");
    }
    for (const bool saves_blocked : {false, true}) {
        INFO("QUIT in the menu of the game, saves blocked: " << saves_blocked);
        auto p = real_game(saves_blocked);
        p->stack.request(app::leave_program(p->options, p->session));
        CHECK(boxes_until_the_end(*p) == (saves_blocked ? 2 : 1));
        CHECK(p->stack.finished());
        CHECK(saved() == !saves_blocked);
    }
    {
        INFO("another copy of the game: the program begins anew");
        auto p = real_game(false);
        platform::Window window({.title = "test", .hidden = true});
        p->stack.request(app::ask_reimport(p->session, p->options, window, [] {}));
        CHECK(boxes_until_the_end(*p) == 2);
        CHECK(p->stack.top()->name() == "import");
        CHECK(saved());
    }
}

TEST_CASE(
    "campaign editor: the bar of a test forgets a held button when the window loses the focus (#1507, needs "
    "MOO2_LBX_DIR)",
    "[app][editor][lost-press][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-editor-bar-focus");
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    auto screen = app::open_campaign_editor(p.options, p.session);
    REQUIRE(screen.has_value());
    p.stack.push(std::move(*screen));
    p.play();
    (void)p.read_boxes();
    app::EditorTestBar bar(p.session, p.stack);
    REQUIRE(bar.visible());
    const render::Rect goals = app::EditorTestBar::button(3, p.stack.picture_size());
    const auto event = [](ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = ui::MouseButton::left;
        return e;
    };
    using Type = ui::InputEvent::Type;
    CHECK(bar.mouse(event(Type::mouse_down, {goals.x + 5, goals.y + 5})));
    CHECK(bar.mouse(event(Type::mouse_move, {300, 300})));  // the held button has the mouse
    bar.press_lost();
    CHECK_FALSE(bar.mouse(event(Type::mouse_move, {300, 300})));
    CHECK_FALSE(bar.mouse(event(Type::mouse_up, {300, 300})));  // the map gets it
    CHECK(p.stack.top()->name() == "galaxy-map");
}
