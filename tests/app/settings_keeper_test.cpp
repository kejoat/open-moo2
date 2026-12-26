// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Cancel on a page of the settings (#902): every setting of every page is changed and taken back, on made-up monitors
// and with a real configuration file, which must be the same byte for byte; Accept and the end of the program keep.
#include "openmoo2/app/settings_keeper.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "../held_file.hpp"
#include "../platform/made_up_monitors.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/app/settings_store.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

std::string bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The program around the pages, without a window: file, values, session, monitors.
struct Running {
    fs::path root;
    fs::path file;
    app::SettingsFile settings;
    ComfortSettings stored;
    ComfortSettings comfort;
    app::Session session;
    app::Options options;
    test::MadeUpDevice device;
    platform::DisplayControl control;
    app::DisplayStart told{};
    bool waits = true;  // what the window was told about vsync
    int acted = 0;
    app::SettingsKeeper keeper;
    app::SettingsHost host;
    app::DisplayRows display;

    static platform::StartPlan start(test::MadeUpDevice& device) {
        const platform::StartPlan plan = platform::plan_start(device.all, {.fullscreen = false});
        device.place(plan.window, false);
        return plan;
    }
    explicit Running(std::string_view name, const std::string& text)
        : root(test::unique_root(std::format("openmoo2-keeper-{}", name))),
          file(root / "openmoo2.ini"),
          settings(file),
          control(device, start(device), {}, {640, 480}),
          keeper({.file = settings,
                  .stored = stored,
                  .comfort = comfort,
                  .session = session,
                  .options = options,
                  .act = [this] { ++acted; },
                  .act_on_program = [this] { waits = options.vsync; },
                  .window = [this]() -> app::SettingsKeeper::Undo {
                      return [this, before = control.memory()] { control.restore(before); };
                  }}),
          display(control, false,
                  [this](app::DisplayChoice choice) { keeper.take_window(app::display_change(control, choice)); }) {
        fs::remove_all(root);
        fs::create_directories(root);
        std::ofstream(file, std::ios::binary) << text;
        const app::LoadedConfig loaded = settings.load();
        stored = comfort = loaded.config.comfort;
        session.language = stored.language;
        session.last_rules_remake = stored.last_rules_remake;
        app::apply_program_settings(options, loaded.config.program, false);
        waits = options.vsync;
        host.vsync = {.get = [this] { return options.vsync; },
                      .set =
                          [this](bool on) {
                              options.vsync = on;
                              keeper.take_program([on](ProgramSettings& p) { p.vsync = on; });
                          }};
        host.original_pointer = {.get = [this] { return app::pointer_style(options) == app::PointerStyle::original; },
                                 .set =
                                     [this](bool original) {
                                         options.pointer =
                                             original ? app::PointerStyle::original : app::PointerStyle::system;
                                         keeper.take_program([original](ProgramSettings& p) {
                                             p.pointer = original ? PointerChoice::original : PointerChoice::automatic;
                                         });
                                     }};
    }
    Running(const Running&) = delete;
    Running& operator=(const Running&) = delete;
    Running(Running&&) = delete;
    Running& operator=(Running&&) = delete;
    ~Running() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    // A page as the program opens it, without pictures.
    std::unique_ptr<ui::SettingsScreen> open(ui::SettingsPage page) {
        ComfortSettings shown = stored;
        shown.language = session.language;
        display.refresh();
        auto screen = std::make_unique<ui::SettingsScreen>(
            nullptr, shown, [this](const ComfortSettings& v, bool accepted) { keeper.take(v, accepted); },
            ui::SettingsList{.title = ui::settings_page_info(page).title,
                             .rows = ui::page_rows(page, app::all_setting_rows(session, host, &display))});
        screen->set_refresh([this](ComfortSettings&, std::vector<ui::SettingRow>& rows) { display.refresh(rows); });
        screen->set_cancel(keeper.remember());
        screen->set_released([this](const std::vector<std::string>& keys) { keeper.release(keys); });
        return screen;
    }
};

ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.key = k;
    return e;
}

// A file the player has worked on: comments, a line nobody knows, settings that are not the defaults.
const std::string kPlayersFile =
    "# my own words\r\n[graphics]\r\nstart_as = window\r\nmonitor = Left\r\nwindow_size = 700x500\r\n"
    "resolution = 1280x720\r\nvsync = false\r\npointer = system\r\nmonitor_look = own\r\nmonitor_glow = 70\r\n"
    "my_line = 5\r\n\r\n[sound]\r\nmusic_volume = 45\r\n[gameplay]\r\nlast_rules_remake = \r\n"
    "[interface]\r\nlanguage = auto\r\noverlay_arrivals = true\r\n";

}  // namespace

TEST_CASE("settings cancel: every setting of every page comes back, the file stays byte for byte (#902)",
          "[app][settings]") {
    for (const std::string& text : {std::string{}, kPlayersFile, format_config({})}) {
        Running run("cancel", text);
        const ComfortSettings stored = run.stored;
        const ComfortSettings comfort = run.comfort;
        const app::Options options = run.options;
        const platform::DisplayMemory window = run.control.memory();
        std::size_t tried = 0;
        for (const ui::SettingsPageInfo& info : ui::kSettingsPages) {
            for (std::size_t i = 0; i < run.open(info.page)->rows().size(); ++i) {
                const auto page = run.open(info.page);
                const ui::SettingRow row = page->rows()[i];
                INFO(info.name << ": " << row.key);
                for (std::size_t down = 0; down <= i; ++down) {
                    page->handle(key(ui::Key::down));
                }
                const int before = run.acted;
                page->handle(key(ui::Key::left));
                page->handle(key(ui::Key::right));
                page->handle(key(ui::Key::space));
                if (row.key == "open:keys") {
                    page->change([](ComfortSettings& v) { v.keys.keys[0] = {}; });
                } else if (row.key == "last_rules_remake") {
                    page->change([](ComfortSettings& v) { v.last_rules_remake = std::vector<std::string>{"fix.a.b"}; });
                } else if (row.kind == ui::SettingKind::action) {
                    continue;
                }
                CHECK(run.acted > before);
                CHECK(bytes(run.file) == text);  // nothing is written before the player accepts
                CHECK(page->handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
                CHECK(bytes(run.file) == text);
                CHECK(run.stored == stored);
                CHECK(run.comfort == comfort);
                CHECK(run.session.language == stored.language);
                CHECK(run.session.language_chosen == app::Session{}.language_chosen);
                CHECK(run.session.last_rules_remake == stored.last_rules_remake);
                CHECK(run.options.vsync == options.vsync);
                CHECK(run.waits == options.vsync);
                CHECK(run.options.pointer == options.pointer);
                CHECK(run.control.memory() == window);
                CHECK_FALSE(run.device.full);
                ++tried;
            }
            // All rows of a page and Default, then Cancel.
            const auto page = run.open(info.page);
            for (std::size_t i = 0; i < page->rows().size(); ++i) {
                page->handle(key(ui::Key::down));
                page->handle(key(ui::Key::space));
            }
            ui::InputEvent standard = key(ui::Key::character);
            standard.character = page->values().language == Language::german ? 's' : 'd';
            page->handle(standard);
            page->handle(key(ui::Key::escape));
            CHECK(bytes(run.file) == text);
            CHECK(run.stored == stored);
            CHECK(run.control.memory() == window);
        }
        CHECK(tried >= 100);
        // Nothing of it comes back at the end of the program.
        run.keeper.finish();
        CHECK(bytes(run.file) == text);
    }
}

TEST_CASE("settings cancel: Accept writes everything at once, also the lines of the window (#902)", "[app][settings]") {
    Running run("accept", kPlayersFile);
    const auto page = run.open(ui::SettingsPage::graphics);
    const auto change = [&](std::string_view row_key) {
        for (const ui::SettingRow& row : page->rows()) {
            page->handle(key(ui::Key::up));
            (void)row;
        }
        const auto at = std::ranges::find(page->rows(), row_key, &ui::SettingRow::key) - page->rows().begin();
        for (std::ptrdiff_t i = 0; i < at; ++i) {
            page->handle(key(ui::Key::down));
        }
        REQUIRE(page->rows()[*page->focus()].key == row_key);
        page->handle(key(ui::Key::space));
    };
    page->handle(key(ui::Key::down));
    change("monitor");
    change("vsync");
    change("skip_intro");
    change("start_as");
    CHECK(run.device.full);
    CHECK(bytes(run.file) == kPlayersFile);
    CHECK(page->handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
    const std::string text = bytes(run.file);
    for (const char* line :
         {"# my own words\r\n", "start_as = fullscreen\r\n", "monitor = Right\r\n", "vsync = true\r\n",
          "skip_intro = true\r\n", "my_line = 5\r\n", "window_size = 700x500\r\n"}) {
        INFO(line);
        CHECK(text.find(line) != std::string::npos);
    }
    // The next page starts from there, and cancelling it changes nothing of it.
    const auto next = run.open(ui::SettingsPage::sound);
    next->handle(key(ui::Key::down));
    next->handle(key(ui::Key::left));
    next->handle(key(ui::Key::escape));
    CHECK(bytes(run.file) == text);
    CHECK(run.device.full);
}

TEST_CASE("settings pages: Default puts the # back, also before a default typed by hand (#1060)", "[app][settings]") {
    const auto line = [](std::string_view was, std::string_view now) {
        std::string text = format_config({}, app::rule_names());
        const std::size_t at = text.find(was);
        REQUIRE(at != std::string::npos);
        return text.replace(at, was.size(), now);
    };
    // One changed setting and one default without its '#', both on the page Sound.
    std::string text = line("\n#music_volume = 100\n", "\nmusic_volume = 100\n");
    text.replace(text.find("\n#effects_volume = 100\n"), 23, "\neffects_volume = 40\n");
    Running run("default", text);
    const auto press_default = [](ui::SettingsScreen& page) {
        ui::InputEvent standard = key(ui::Key::character);
        standard.character = 'd';
        page.handle(standard);
    };
    auto page = run.open(ui::SettingsPage::sound);
    press_default(*page);
    page->handle(key(ui::Key::escape));  // Cancel: nothing of it
    CHECK(bytes(run.file) == text);
    page = run.open(ui::SettingsPage::sound);
    page->handle(key(ui::Key::enter));  // Accept without a change
    CHECK(bytes(run.file) == text);
    page = run.open(ui::SettingsPage::sound);
    press_default(*page);
    CHECK(bytes(run.file) == text);
    page->handle(key(ui::Key::enter));
    CHECK(bytes(run.file) == format_config({}, app::rule_names()));
}

TEST_CASE("settings cancel: a program that ends with a page open keeps the changes (#787)", "[app][settings]") {
    Running run("end", kPlayersFile);
    const auto page = run.open(ui::SettingsPage::sound);
    page->handle(key(ui::Key::down));
    page->handle(key(ui::Key::right));
    CHECK(bytes(run.file) == kPlayersFile);
    run.keeper.finish();
    CHECK(bytes(run.file).find("music_volume = 50\r\n") != std::string::npos);
    run.keeper.finish();
}

TEST_CASE("settings cancel: what the program itself wrote meanwhile stays, in the file too (#902)", "[app][settings]") {
    Running run("written", kPlayersFile);
    const auto page = run.open(ui::SettingsPage::sound);
    page->handle(key(ui::Key::down));
    page->handle(key(ui::Key::right));
    run.stored.game.last_slot = 4;  // a save before an import of another copy
    run.stored.tutorial_step = 3;
    run.stored.tutorial_offered = true;
    run.stored.last_rules_classic = std::vector<std::string>{"fix.a.b"};
    run.stored.save_dir = "elsewhere";
    run.comfort.tutorial_step = 3;
    CHECK(run.settings.save(run.stored).empty());
    CHECK(bytes(run.file).find("music_volume = 50\r\n") != std::string::npos);
    page->handle(key(ui::Key::escape));
    CHECK(bytes(run.file).find("music_volume = 45\r\n") != std::string::npos);
    CHECK(bytes(run.file).find("game_last_slot = 4") != std::string::npos);
    CHECK(run.stored.game.last_slot == 4);
    CHECK(run.stored.tutorial_step == 3);
    CHECK(run.comfort.tutorial_step == 3);
    CHECK(run.stored.tutorial_offered);
    CHECK(run.stored.last_rules_classic == std::vector<std::string>{"fix.a.b"});
    CHECK(run.stored.save_dir == "elsewhere");
    CHECK(run.stored.music_volume == 45);
}

TEST_CASE("settings held: what was accepted is written at the end, also the lines of the program (#1113)",
          "[app][settings]") {
    Running run("held", kPlayersFile);
    {
        const test::HeldFile held(run.file);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        const auto page = run.open(ui::SettingsPage::sound);
        page->handle(key(ui::Key::down));
        page->handle(key(ui::Key::right));
        page->handle(key(ui::Key::enter));
        CHECK(run.stored.music_volume == 50);
        run.host.vsync.set(true);
        ComfortSettings accepted = run.stored;
        run.keeper.take(accepted, true);
        // Another page, cancelled: what was accepted before still waits.
        const auto next = run.open(ui::SettingsPage::graphics);
        next->handle(key(ui::Key::down));
        next->handle(key(ui::Key::space));
        next->handle(key(ui::Key::escape));
    }
    CHECK(bytes(run.file) == kPlayersFile);
    run.keeper.finish();
    const std::string text = bytes(run.file);
    CHECK(text.find("music_volume = 50\r\n") != std::string::npos);
    CHECK(text.find("vsync = true\r\n") != std::string::npos);
    CHECK(text.find("start_as = window\r\n") != std::string::npos);
    CHECK(text.find("# my own words\r\n") != std::string::npos);
    run.keeper.finish();
    CHECK(bytes(run.file) == text);
}

TEST_CASE("settings cancel: the window comes back from another monitor and full screen (#902)", "[platform][display]") {
    test::MadeUpDevice device;
    const platform::StartPlan plan = platform::plan_start(device.all, {.fullscreen = false});
    device.place(plan.window, false);
    platform::DisplayControl control(device, plan, {}, {640, 480});
    const platform::DisplayMemory before = control.memory();
    const render::Rect place = device.now.window;
    control.choose_window_size({1280, 720});
    control.choose_monitor(2);
    control.set_full_screen(true);
    control.choose_resolution({1280, 720});
    control.restore(before);
    CHECK(control.memory() == before);
    CHECK_FALSE(device.full);
    CHECK(device.now.window == place);
    // From a window back to full screen on the first monitor.
    control.set_full_screen(true);
    const platform::DisplayMemory full = control.memory();
    control.set_full_screen(false);
    control.choose_monitor(2);
    control.restore(full);
    CHECK(control.memory() == full);
    CHECK(device.full);
    CHECK(device.now.window == device.all[0].bounds);
    // Full screen moves back between monitors, too.
    control.choose_monitor(2);
    control.restore(full);
    CHECK(device.now.window == device.all[0].bounds);
    // The monitor is gone: only how the picture is shown comes back.
    control.restore(before);
    control.set_full_screen(true);
    device.all.erase(device.all.begin());
    control.monitors_changed(1);
    control.restore(before);
    CHECK_FALSE(control.full_screen());
}
