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
    app::PictureRow picture{[] { return render::Size{3840, 2160}; }};  // (#454)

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
                  .act =
                      [this] {
                          ++acted;
                          app::apply_settings(session, comfort);  // as the program does
                      },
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
        host.picture = &picture;
        host.sound_devices = [] { return std::vector<std::string>{"Speakers", "Headphones"}; };
        host.sound_channels = [] { return 8; };
        host.vsync = {.get = [this] { return options.vsync; },
                      .set =
                          [this](bool on) {
                              options.vsync = on;
                              keeper.take_program([on](ProgramSettings& p) { p.vsync = on; });
                          }};
        host.pointer = {.get = [this] { return static_cast<int>(app::pointer_style(options)); },
                        .set =
                            [this](int number) {
                                const auto style = static_cast<app::PointerStyle>(number);
                                options.pointer = style;
                                keeper.take_program([style](ProgramSettings& p) {
                                    p.pointer = style == app::PointerStyle::system ? PointerChoice::automatic
                                                                                   : app::choice_of(style);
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
        screen->set_refresh([this](ComfortSettings& v, std::vector<ui::SettingRow>& rows) {
            display.refresh(rows);
            picture.refresh(rows, v);
        });
        screen->set_lock(
            [self = screen.get()](const ui::SettingRow& row) { return app::picture_size_lock(self->values(), row); });
        screen->set_cancel(keeper.remember());
        screen->set_released([this](const std::vector<std::string>& keys) { keeper.release(keys); },
                             settings.typed_defaults());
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
                if (row.key == "picture_size") {  // dimmed with every other use of a wide window
                    page->change([](ComfortSettings& v) { v.widescreen = Widescreen::crisp; });
                }
                const int before = run.acted;
                page->handle(key(ui::Key::left));
                page->handle(key(ui::Key::right));
                page->handle(key(ui::Key::space));
                if (row.key == "open:keys") {
                    page->change([](ComfortSettings& v) { v.keys.keys[0] = {}; });
                } else if (row.key == "data_language") {  // dimmed: no data folder is open
                    page->change([](ComfortSettings& v) { v.data_language = DataLanguage::french; });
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
    change("picture_size");
    CHECK(run.comfort.picture_size == 3);  // at once, the file waits
    CHECK(run.device.full);
    CHECK(bytes(run.file) == kPlayersFile);
    CHECK(page->handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
    const std::string text = bytes(run.file);
    for (const char* line :
         {"# my own words\r\n", "start_as = fullscreen\r\n", "monitor = Right\r\n", "vsync = true\r\n",
          "skip_intro = true\r\n", "picture_size = 3\r\n", "my_line = 5\r\n", "window_size = 700x500\r\n"}) {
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

TEST_CASE("settings cancel: the picture size with Accept, Default and Cancel (#454)", "[app][settings][picture-size]") {
    const std::string text = "[graphics]\r\nwidescreen = crisp\r\npicture_size = 2\r\n";
    Running run("picture", text);
    REQUIRE(run.stored.picture_size == 2);
    const auto click = [](ui::SettingsScreen& page, ui::PageButton button) {
        const render::Rect r = page.layout().button(button);
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = {r.x + r.w / 2, r.y + r.h / 2};
            page.handle(e);
        }
    };
    const auto step = [](ui::SettingsScreen& page) {  // a click on the line itself
        const auto at = std::ranges::find(page.rows(), "picture_size", &ui::SettingRow::key) - page.rows().begin();
        page.handle(key(ui::Key::home));
        for (std::size_t v = 0; v < page.layout().visible(); ++v) {
            const ui::SettingsLine* line = page.line_at(v);
            if (line != nullptr && !line->heading && line->row == static_cast<std::size_t>(at)) {
                const render::Rect r = page.layout().line(v);
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::mouse_down;
                e.pos = {r.x + 40, r.y + r.h / 2};
                page.handle(e);
                e.type = ui::InputEvent::Type::mouse_up;
                page.handle(e);
                return;
            }
        }
        FAIL("the line is not on the page");
    };
    {  // Cancel: seen at once, gone again, also after Default
        const auto page = run.open(ui::SettingsPage::graphics);
        step(*page);
        CHECK(run.comfort.picture_size == 0);  // 2x is the smallest: round to automatic
        step(*page);
        CHECK(run.comfort.picture_size == 3);
        click(*page, ui::PageButton::standard);
        CHECK(run.comfort.picture_size == 0);
        CHECK(bytes(run.file) == text);
        click(*page, ui::PageButton::cancel);
        CHECK(run.comfort.picture_size == 2);
        CHECK(run.stored.picture_size == 2);
        CHECK(bytes(run.file) == text);
    }
    {  // Default and Accept
        const auto page = run.open(ui::SettingsPage::graphics);
        click(*page, ui::PageButton::standard);
        click(*page, ui::PageButton::accept);
        CHECK(run.comfort.picture_size == 0);
        CHECK(bytes(run.file).find("picture_size = auto\r\n") != std::string::npos);
    }
    {  // a step and Accept
        Running other("picture-step", "[graphics]\r\nwidescreen = crisp\r\n");
        const auto page = other.open(ui::SettingsPage::graphics);
        step(*page);
        click(*page, ui::PageButton::accept);
        CHECK(other.comfort.picture_size == 3);
        CHECK(bytes(other.file).find("picture_size = 3\r\n") != std::string::npos);
    }
}

TEST_CASE("settings pages: Default puts the # back, also before a default typed by hand (#1060)", "[app][settings]") {
    const auto line = [](std::string_view was, std::string_view now) {
        std::string text = format_config({}, app::rule_names());
        const std::size_t at = text.find(was);
        REQUIRE(at != std::string::npos);
        return text.replace(at, was.size(), now);
    };
    // One changed setting and one default without its '#', both on the page Sound.
    std::string text = line("\n#music_volume = auto\n", "\nmusic_volume = auto\n");
    text.replace(text.find("\n#effects_volume = auto\n"), 24, "\neffects_volume = 40\n");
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

    // It alone is something to restore on its page, and on no other one.
    const std::string typed = line("\n#music_volume = auto\n", "\nmusic_volume = auto\n");
    Running alone("default-alone", typed);
    const auto enabled = [](const ui::SettingsScreen& on) {
        const render::Rect r = on.layout().button(ui::PageButton::standard);
        return on.click_sound({r.x + r.w / 2, r.y + r.h / 2}) == ui::ClickSound::button;
    };
    CHECK_FALSE(enabled(*alone.open(ui::SettingsPage::gameplay)));
    page = alone.open(ui::SettingsPage::sound);
    CHECK(enabled(*page));
    press_default(*page);
    CHECK_FALSE(enabled(*page));
    page->handle(key(ui::Key::escape));
    CHECK(bytes(alone.file) == typed);
    page = alone.open(ui::SettingsPage::sound);
    CHECK(enabled(*page));
    press_default(*page);
    page->handle(key(ui::Key::enter));
    CHECK(bytes(alone.file) == format_config({}, app::rule_names()));
    CHECK_FALSE(enabled(*alone.open(ui::SettingsPage::sound)));
}

TEST_CASE("settings cancel: a program that ends with a page open keeps the changes (#787)", "[app][settings]") {
    Running run("end", kPlayersFile);
    const auto page = run.open(ui::SettingsPage::sound);
    page->handle(key(ui::Key::down));
    page->handle(key(ui::Key::down));  // the music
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
    page->handle(key(ui::Key::down));  // the music
    page->handle(key(ui::Key::right));
    run.stored.game.last_slot = 4;  // a save before an import of another copy
    run.stored.tutorial_offered = true;
    run.stored.last_rules_classic = std::vector<std::string>{"fix.a.b"};
    run.stored.save_dir = "elsewhere";
    CHECK(run.settings.save(run.stored).empty());
    CHECK(bytes(run.file).find("music_volume = 50\r\n") != std::string::npos);
    page->handle(key(ui::Key::escape));
    CHECK(bytes(run.file).find("music_volume = 45\r\n") != std::string::npos);
    CHECK(bytes(run.file).find("game_last_slot = 4") != std::string::npos);
    CHECK(run.stored.game.last_slot == 4);
    CHECK(run.stored.tutorial_offered);
    CHECK(run.stored.last_rules_classic == std::vector<std::string>{"fix.a.b"});
    CHECK(run.stored.save_dir == "elsewhere");
    CHECK(run.stored.music_volume == 45);
}

// Remembered while no page was open: Cancel must not bring back what counted when the program started (#940).
TEST_CASE("settings cancel: what the program remembered before the page opened stays, too (#940)", "[app][settings]") {
    Running run("remembered", kPlayersFile);
    app::apply_settings(run.session, run.comfort);
    GameOptions options = run.session.options;
    options.last_slot = 7;            // a save
    options.battle.grid = true;       // a switch of a battle
    options.new_game.difficulty = 3;  // the page before a new game
    run.session.options = options;
    app::note_options(run.stored, run.comfort, options);
    const std::vector<std::string> rules{"opt.combat.ship_initiative"};
    app::note_rules(run.session, run.stored, run.comfort, false, rules);
    app::note_rules(run.session, run.stored, run.comfort, true, {"fix.a.b"});
    OwnRuleSets own;
    own.places[1] = std::vector<std::string>{"none"};
    run.stored.own_rules = run.comfort.own_rules = run.session.own_rules = own;  // Session::remember_own_rules
    CHECK(run.settings.save(run.stored).empty());
    const std::string before = bytes(run.file);
    CHECK(before.find("game_last_slot = 7") != std::string::npos);

    for (const bool changed : {false, true}) {
        CAPTURE(changed);
        const auto page = run.open(ui::SettingsPage::sound);
        if (changed) {
            page->handle(key(ui::Key::down));
            page->handle(key(ui::Key::down));  // the music
            page->handle(key(ui::Key::right));
        }
        page->handle(key(ui::Key::escape));
        CHECK(run.session.options == options);
        CHECK(run.session.last_rules_remake == rules);
        CHECK(run.session.last_rules_classic == std::vector<std::string>{"fix.a.b"});
        CHECK(run.session.own_rules == own);
        CHECK(run.session.moved_settings == kMovedSettings);
        CHECK(bytes(run.file) == before);
        // The next thing remembered is written from the session: nothing old comes into the file.
        app::note_options(run.stored, run.comfort, run.session.options);
        CHECK(run.settings.save(run.stored).empty());
        CHECK(bytes(run.file) == before);
    }
}

// What the Rules window over the page hands back waits for the page's Accept, as every row does.
TEST_CASE("settings cancel: the player's own sets of rules count with the page's Accept only (#1687)",
          "[app][settings]") {
    OwnRuleSets own;
    own.places[0] = std::vector<std::string>{"none"};
    for (const bool accept : {false, true}) {
        CAPTURE(accept);
        Running run("own-sets", kPlayersFile);
        const std::string before = bytes(run.file);
        const auto page = run.open(ui::SettingsPage::gameplay);
        page->change([&own](ComfortSettings& v) { v.own_rules = own; });
        CHECK(run.session.own_rules == own);
        CHECK(bytes(run.file) == before);
        page->handle(key(accept ? ui::Key::enter : ui::Key::escape));
        CHECK(run.session.own_rules == (accept ? own : OwnRuleSets{}));
        CHECK((bytes(run.file).find("own_rules_1 = none") != std::string::npos) == accept);
    }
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
        page->handle(key(ui::Key::down));  // the music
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

// --monitor-look stands over the file until the player changes the look on the page, also when it ends as it was there.
TEST_CASE("settings: Off switches the look of --monitor-look off, Cancel brings it back (#1555)", "[app][settings]") {
    Running run("monitor-look", "[graphics]\r\nmonitor_look = off\r\n");
    run.options.monitor_look = MonitorPreset::strong;
    const auto choose = [](ui::SettingsScreen& page, MonitorPreset preset) {
        page.change([preset](ComfortSettings& v) { v.monitor.preset = preset; });
    };
    {  // another setting changes nothing of it (#1299)
        const auto page = run.open(ui::SettingsPage::graphics);
        page->change([](ComfortSettings& v) { v.skip_intro = !v.skip_intro; });
        CHECK(run.options.monitor_look == MonitorPreset::strong);
        page->handle(key(ui::Key::enter));
        CHECK(run.options.monitor_look == MonitorPreset::strong);
    }
    {
        const auto page = run.open(ui::SettingsPage::graphics);
        choose(*page, MonitorPreset::light);
        CHECK_FALSE(run.options.monitor_look);
        choose(*page, MonitorPreset::off);
        CHECK_FALSE(run.options.monitor_look);
        page->handle(key(ui::Key::escape));
        CHECK(run.options.monitor_look == MonitorPreset::strong);
    }
    {
        const auto page = run.open(ui::SettingsPage::graphics);
        choose(*page, MonitorPreset::light);
        choose(*page, MonitorPreset::off);
        page->handle(key(ui::Key::enter));
        CHECK_FALSE(run.options.monitor_look);
        CHECK(run.comfort.monitor.values() == MonitorValues{});
    }
}

TEST_CASE("battle pace: a play in Classic leaves the pace between in the file (#2427)", "[app][settings][classic]") {
    ComfortSettings stored;
    stored.game.battle.half_fast = true;
    ComfortSettings comfort = effective_comfort_settings(stored, true);
    REQUIRE_FALSE(comfort.game.battle.half_fast);
    GameOptions options = comfort.game;  // those of the session
    for (const int slot : {3, 4}) {      // a save remembers its slot, twice
        options.last_slot = slot;
        app::note_options(stored, comfort, options);
        CHECK(stored.game.last_slot == slot);
        CHECK(stored.game.battle == BattleSwitches{.half_fast = true});
        CHECK(comfort.game == options);
    }
    options.battle.fast = true;  // switched on in Classic: that counts in both modes
    app::note_options(stored, comfort, options);
    CHECK(stored.game.battle == BattleSwitches{.fast = true});

    // In the Remake the switch goes away when it is switched off.
    stored.game.battle = {.half_fast = true};
    comfort = effective_comfort_settings(stored, false);
    options = comfort.game;
    options.battle.half_fast = false;
    app::note_options(stored, comfort, options);
    CHECK(stored.game.battle == BattleSwitches{});
}

TEST_CASE("settings keeper: a shape of the window chosen on the page, by hand and with Cancel (#2934)",
          "[app][settings][shape]") {
    Running run("shape", "widescreen = fill\n");
    const auto click = [](ui::SettingsScreen& page, std::string_view key) {
        for (std::size_t v = 0; v < page.layout().visible(); ++v) {
            const ui::SettingsLine* line = page.line_at(v);
            if (line != nullptr && !line->heading && page.rows()[line->row].key == key) {
                const render::Rect r = page.layout().line(v);
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::mouse_down;
                e.pos = {r.x + 40, r.y + r.h / 2};
                e.button = ui::MouseButton::left;
                page.handle(e);
                e.type = ui::InputEvent::Type::mouse_up;
                page.handle(e);
                return;
            }
        }
        FAIL_CHECK("no line for " << key);
    };
    run.control.choose_window_size({1000, 750});
    // Cancel gives back the window, too.
    auto page = run.open(ui::SettingsPage::graphics);
    click(*page, "widescreen");
    CHECK(run.stored.widescreen == Widescreen::shape_16_9);
    CHECK(run.control.window_size() == render::Size{1600, 900});
    ui::InputEvent escape;
    escape.key = ui::Key::escape;
    page->handle(escape);
    CHECK(run.stored.widescreen == Widescreen::fill);
    CHECK(run.control.window_size() == render::Size{1000, 750});
    // Kept, and then the player drags the window: "fill", at once in the file.
    page = run.open(ui::SettingsPage::graphics);
    click(*page, "widescreen");
    ui::InputEvent enter;
    enter.key = ui::Key::enter;
    page->handle(enter);
    CHECK(bytes(run.file).find("\nwidescreen = 16:9") != std::string::npos);
    run.keeper.let_go_of_shape();
    CHECK(run.stored.widescreen == Widescreen::fill);
    CHECK(run.comfort.widescreen == Widescreen::fill);
    CHECK(app::load_config(run.file).config.comfort.widescreen == Widescreen::fill);
    CHECK(run.control.window_size() == render::Size{1600, 900});  // the window is the player's
}

// The page holds back what the player has changed on it, lines of the program among them, until Accept.
TEST_CASE("settings keeper: a window dragged while a page is open writes nothing the page holds back (#2934)",
          "[app][settings][shape]") {
    const std::string text = "widescreen = 16:9\npointer = system\nvsync = true\nmusic_volume = 40\n";
    Running run("shape-page", text);
    const auto change = [&run](ui::SettingsScreen& page) {
        run.host.pointer.set(static_cast<int>(app::PointerStyle::original));
        run.host.vsync.set(false);
        page.change([](ComfortSettings& v) { v.skip_intro = !v.skip_intro; });
        run.keeper.let_go_of_shape();
        CHECK(run.stored.widescreen == Widescreen::fill);
    };
    SECTION("Cancel takes everything back, also in the file") {
        const auto page = run.open(ui::SettingsPage::controls);
        change(*page);
        CHECK(bytes(run.file) == text);
        page->handle(key(ui::Key::escape));
        run.keeper.finish();
        CHECK(bytes(run.file) == text);
        CHECK(run.stored.widescreen == Widescreen::shape_16_9);
    }
    SECTION("the end of the program with the page open keeps everything") {
        const auto page = run.open(ui::SettingsPage::controls);
        change(*page);
        run.keeper.finish();
        const auto now = app::load_config(run.file).config;
        CHECK(now.comfort.widescreen == Widescreen::fill);
        CHECK(now.program.pointer == PointerChoice::original);
        CHECK_FALSE(now.program.vsync);
    }
    SECTION("with a page open on which nothing is changed it stands in the file at once") {
        const auto page = run.open(ui::SettingsPage::controls);
        run.keeper.let_go_of_shape();
        CHECK(app::load_config(run.file).config.comfort.widescreen == Widescreen::fill);
    }
}
