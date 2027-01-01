// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The command line of the program (app/options.hpp): every option, its values and the errors. No player data.
#include "openmoo2/app/options.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/test_pattern.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/text_edit.hpp"

using namespace openmoo2;
using namespace std::string_view_literals;

namespace {
// Parses a command line.
app::ParseResult parse(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    return app::parse_options(v);
}
}  // namespace

TEST_CASE("a loop rests after a picture when nothing else paces it (#1855)", "[app][options]") {
    CHECK(app::loop_rests(true, true, 0));    // no window
    CHECK(app::loop_rests(false, false, 0));  // no wait for the screen: a whole core would only draw
    CHECK_FALSE(app::loop_rests(false, true, 0));
    CHECK_FALSE(app::loop_rests(false, false, 100));  // a run of so many pictures goes as fast as it can
}

TEST_CASE("Modern is the default presentation, --classic selects Classic", "[app][options]") {
    CHECK(parse({}).options.presentation == app::Presentation::modern);
    CHECK(parse({"--classic"}).options.presentation == app::Presentation::classic);
}

TEST_CASE("the pointer option picks the mouse pointer, default original in Classic and system in Modern",
          "[app][options]") {
    CHECK(app::pointer_style(parse({"--classic"}).options) == app::PointerStyle::original);
    CHECK(app::pointer_style(parse({}).options) == app::PointerStyle::system);
    CHECK(app::pointer_style(parse({"--classic", "--pointer", "system"}).options) == app::PointerStyle::system);
    CHECK(app::pointer_style(parse({"--modern", "--pointer", "original"}).options) == app::PointerStyle::original);
    // The Remake's sets (#2426). Classic keeps the original's pointer, whatever was chosen.
    for (const auto& [word, style] :
         {std::pair<const char*, int>{"own_race", 2}, {"race_1", 3}, {"race_13", 15}, {"own_files", 16}}) {
        INFO(word);
        CHECK(app::pointer_style(parse({"--pointer", word}).options) == static_cast<app::PointerStyle>(style));
        CHECK(app::pointer_style(parse({"--classic", "--pointer", word}).options) == app::PointerStyle::original);
    }
    for (const char* const wrong : {"auto", "race_0", "race_14", "race", ""}) {
        INFO(wrong);
        CHECK(parse({"--pointer", wrong}).error.find("--pointer needs") != std::string::npos);
    }
    CHECK(parse({"--pointer", "hand"}).error.find("got 'hand'") != std::string::npos);
    CHECK(parse({"--pointer"}).error.find("needs a value") != std::string::npos);
}

TEST_CASE("options with values", "[app][options]") {
    const auto r = parse({"--headless", "--frames", "7", "--window", "800x600", "--log", "info,sim=trace"});
    REQUIRE(r.error.empty());
    CHECK(r.options.headless);
    CHECK(r.options.frames == 7);
    CHECK(r.options.window_size == render::Size{800, 600});
    CHECK(r.options.log_levels == "info,sim=trace");
}

TEST_CASE("save, data folder and screenshot options", "[app][options]") {
    const auto r = parse({"--load", "SAVE1.GAM", "--data", "d", "--snap", "out.png"});
    REQUIRE(r.error.empty());
    CHECK(r.options.load == "SAVE1.GAM");
    CHECK(r.options.data_dir == "d");
    CHECK(r.options.snap == "out.png");
    CHECK(parse({"--load"}).error.find("--load") != std::string::npos);
    CHECK(app::usage_text().find("--load") != std::string_view::npos);
}

TEST_CASE("platform keys become screen keys", "[app][input]") {
    CHECK(app::key_event(0x1B, 0).key == ui::Key::escape);
    CHECK(app::key_event(0x0D, 0).key == ui::Key::enter);
    const auto f3 = app::key_event(0x4000003C, 0);
    CHECK(f3.key == ui::Key::function);
    CHECK(f3.number == 3);
    const auto a = app::key_event('a', platform::kModShift | platform::kModCtrl);
    CHECK(a.key == ui::Key::character);
    CHECK(a.character == 'a');
    CHECK(a.shift);
    CHECK(a.ctrl);
    CHECK_FALSE(a.alt);
    CHECK(app::key_event(0x40000052, 0).key == ui::Key::up);
    CHECK(app::key_event(0x4000007F, 0).key == ui::Key::other);
    CHECK(app::key_event(0x7F, 0).key == ui::Key::del);
    CHECK(app::key_event('-', 0).character == '-');
}

TEST_CASE("which characters of the keyboard a text field takes (#874)", "[app][input]") {
    using app::FieldText;
    // The letter a field gets, 0 when it takes none.
    const auto taken = [](std::uint32_t character, FieldText field) {
        const auto e = app::typed_event(character, field);
        return !e ? '\0' : e->key == ui::Key::space ? ' ' : e->character;
    };
    for (const FieldText field :
         {FieldText::original, FieldText::game, FieldText::german, FieldText::own, FieldText::own_german}) {
        CAPTURE(static_cast<int>(field));
        for (std::uint32_t c = 0x20; c <= 0x7D; ++c) {
            CAPTURE(c);
            // The German fonts draw their umlauts in the place of seven signs (#1459).
            const bool letter = (field == FieldText::german || field == FieldText::own_german) &&
                                std::string_view{"[]{}#$|"}.find(static_cast<char>(c)) != std::string_view::npos;
            const bool own = field == FieldText::own || field == FieldText::own_german;
            const bool gap = c == '|' && field == FieldText::game;  // not in every font of a name
            CHECK(taken(c, field) == (letter || gap || (c == '_' && !own) ? '\0' : static_cast<char>(c)));
        }
        for (const std::uint32_t c : {0x00U, 0x09U, 0x0DU, 0x1FU, 0x7FU, 0x20ACU, 0x1F600U}) {
            CAPTURE(c);
            CHECK(taken(c, field) == '\0');
        }
        // An accent of another language: the plain letter, but nothing in Classic, as in the original (#1591).
        CHECK(taken(0xE9, field) == (field == FieldText::original ? '\0' : 'e'));
        CHECK(taken('~', field) == (field == FieldText::original ? '~' : '\0'));  // a gap in the game's fonts
    }
    // A capital is the capital itself, not a small letter with Shift, so no field turns it round.
    CHECK_FALSE(app::typed_event('A', FieldText::game)->shift);
    // Umlauts: not in the English fonts, by their own characters in the German ones, as they are in our own windows.
    CHECK(taken(0xE4, FieldText::original) == '\0');
    CHECK(taken(0xE4, FieldText::game) == '\0');
    CHECK(taken(0xC4, FieldText::german) == ']');
    CHECK(taken(0xE4, FieldText::german) == '[');
    CHECK(taken(0xDF, FieldText::german) == '|');
    std::string note;
    for (const std::uint32_t c : {0xDCU, 0xF6U, 0xDFU, 0x5FU, 0x2AU}) {
        ui::TextEdit().key(note, *app::typed_event(c, FieldText::own), ui::own_text_rule(nullptr, 20), nullptr);
    }
    CHECK(note == "\xC3\x9C\xC3\xB6\xC3\x9F_*");
    // A field that closed in the meantime: the press is a key again.
    const auto key = app::as_key(*app::typed_event('T', FieldText::game));
    CHECK(key.character == 't');
    CHECK(key.shift);
}

TEST_CASE("the 640x480 screen in the canvas: same picture in Classic, centred with bars in Modern", "[app][scene]") {
    render::Framebuffer8 screen(render::kClassicSize, 7);
    render::Framebuffer8 classic(render::kClassicSize);
    app::place_screen(screen, classic, 3);
    CHECK(classic.at({0, 0}) == 7);
    CHECK(app::screen_origin(render::kClassicSize) == render::Point{0, 0});
    render::Framebuffer8 wide({961, 541});
    app::place_screen(screen, wide, 3);
    CHECK(app::screen_origin(wide.size()) == render::Point{160, 30});
    CHECK(wide.at({0, 0}) == 3);
    CHECK(wide.at({160, 30}) == 7);
    CHECK(wide.at({799, 509}) == 7);
    CHECK(wide.at({800, 510}) == 3);
}

TEST_CASE("invalid command lines name the argument and the value", "[app][options]") {
    CHECK(parse({"--frames", "x"}).error.find("'x'") != std::string::npos);
    CHECK(parse({"--frames"}).error.find("--frames") != std::string::npos);
    CHECK(parse({"--window", "10x"}).error.find("'10x'") != std::string::npos);
    CHECK(parse({"--nope"}).error.find("--nope") != std::string::npos);
}

TEST_CASE("scaling rules of the two presentations", "[app][scaling]") {
    // Classic: exactly 640x480 at the largest whole factor, centred.
    const auto classic = render::compute_presentation({1920, 1080}, app::scaling_for(app::Presentation::classic));
    CHECK(classic.logical == render::Size{640, 480});
    CHECK(classic.scale == 2);
    CHECK(classic.dest == render::Rect{320, 60, 1280, 960});
    CHECK_FALSE(classic.smooth);
    // Modern: the canvas follows the window at zoom floor(h / 540).
    const auto modern = render::compute_presentation({1920, 1080}, app::scaling_for(app::Presentation::modern));
    CHECK(modern.scale == 2);
    CHECK(modern.logical == render::Size{960, 540});
    // A window smaller than 640x480 never shrinks the canvas.
    CHECK(render::compute_presentation({400, 300}, app::scaling_for(app::Presentation::modern)).logical ==
          render::Size{640, 480});
}

TEST_CASE("scene: exact picture in Classic, centred picture with filled bars in Modern", "[app][scene]") {
    render::Framebuffer8 classic(render::kClassicSize);
    app::draw_scene(classic);
    CHECK(classic.at({0, 0}) == render::kPatternBorder);

    render::Framebuffer8 wide({960, 540});
    app::draw_scene(wide);
    CHECK(wide.at({0, 0}) == render::kPatternFiller);
    CHECK(wide.at({160, 30}) == render::kPatternBorder);  // top-left of the centred 640x480 picture
    CHECK(wide.at({959, 539}) == render::kPatternFiller);
    // The picture inside equals the Classic picture pixel for pixel.
    for (int y = 0; y < 480; y += 37) {
        for (int x = 0; x < 640; x += 29) {
            REQUIRE(wide.at({160 + x, 30 + y}) == classic.at({x, y}));
        }
    }
}

TEST_CASE("the option --help says what --data may be and that the console is quiet by default", "[app][options]") {
    const std::string_view usage = app::usage_text();
    CHECK(usage.find("installed game folder") != std::string_view::npos);
    CHECK(usage.find("warnings and errors only") != std::string_view::npos);
}

TEST_CASE("edition notes: 1.31 data is quiet, other editions and languages give notes", "[app][edition]") {
    content::Detection d;
    d.match = content::Match::exact;
    d.edition_id = "installed-1.31-en";
    d.language_hint = "en";
    CHECK(app::edition_notes(d).empty());

    d.edition_id = "installed-1.2-en";
    d.pre_131 = true;
    const auto old = app::edition_notes(d);
    REQUIRE(old.size() == 1);
    CHECK(old[0].find("installed-1.2-en") != std::string::npos);

    d.pre_131 = false;
    d.edition_id = "digital-1.40b-en";
    CHECK(app::edition_notes(d).size() == 1);

    d.edition_id = "digital-1.31-de";
    d.language_hint = "de";
    const auto de = app::edition_notes(d);
    REQUIRE(de.size() == 1);
    CHECK(de[0].find("'de'") != std::string::npos);

    d.match = content::Match::unknown;
    d.edition_id.clear();
    const auto unknown = app::edition_notes(d);
    REQUIRE(unknown.size() == 1);
    CHECK(unknown[0].find("does not match a known edition") != std::string::npos);
}

TEST_CASE("edition fingerprint follows the LBX files only", "[app][edition]") {
    const std::filesystem::path dir = test::unique_root("openmoo2-fingerprint-test");
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        std::ofstream(dir / "A.LBX", std::ios::binary) << "1234";
    }
    const std::string first = app::edition_fingerprint(dir);
    {
        std::ofstream(dir / "notes.txt") << "x";
    }
    CHECK(app::edition_fingerprint(dir) == first);
    {
        std::ofstream(dir / "A.LBX", std::ios::binary) << "12345";
    }
    CHECK(app::edition_fingerprint(dir) != first);
    std::filesystem::remove_all(dir);
}

TEST_CASE("the seed option sets the galaxy seed of a new game and rejects other values", "[app][options]") {
    CHECK_FALSE(parse({}).options.seed.has_value());
    CHECK(parse({"--seed", "324478056"}).options.seed == 324478056U);
    CHECK(parse({"--seed", "4294967295"}).options.seed == 4294967295U);
    CHECK(parse({"--seed", "4294967296"}).error.find("'4294967296'") != std::string::npos);
    CHECK(parse({"--seed", "-1"}).error.find("--seed") != std::string::npos);
    CHECK(parse({"--seed", "abc"}).error.find("'abc'") != std::string::npos);
}

TEST_CASE("the save-to and auto-save-dir options need a value and --load (#176, #178)", "[app][options]") {
    CHECK(parse({"--load", "a.GAM", "--save-to", ""}).error == "--save-to needs a file name");
    CHECK(parse({"--load", "a.GAM", "--auto-save-dir", ""}).error == "--auto-save-dir needs a folder name");
    CHECK(parse({"--load", "a.GAM", "--auto-save-dir", "saves"}).options.auto_save_dir == "saves");
    CHECK(parse({"--save-dir", ""}).error == "--save-dir needs a folder name");
    CHECK(parse({"--save-dir", "my saves"}).options.save_dir == "my saves");
    CHECK(parse({"--auto-save-dir", "saves"}).error.empty());  // also for a new game started from the menu
    CHECK(parse({"--save-to", "x.GAM"}).error.empty());
}

TEST_CASE("settings options: --settings FILE and --settings-screen", "[app][options][settings]") {
    CHECK(parse({"--settings", "s.ini"}).options.settings_file == "s.ini");
    CHECK(parse({"--settings"}).error.find("needs a value") != std::string::npos);
    CHECK(parse({"--settings-screen"}).options.settings_screen);
    CHECK(parse({"--classic", "--settings-screen"}).error.find("Remake") != std::string::npos);
    CHECK(parse({"--settings-page", "interface"}).options.settings_page == "interface");
    CHECK(parse({"--settings-page", "mods"}).error.find("got 'mods'") != std::string::npos);
    CHECK(parse({"--classic", "--settings-page", "sound"}).error.find("Remake") != std::string::npos);
}

TEST_CASE("the tactical option takes a battle set-up file and is refused without one", "[app][options]") {
    const auto ok = parse({"--tactical", "battle.txt"});
    CHECK(ok.error.empty());
    CHECK(ok.options.tactical == "battle.txt");
    CHECK(parse({}).options.tactical.empty());
    CHECK_FALSE(parse({"--tactical"}).error.empty());
}

TEST_CASE("options: the old monitor look and its test pictures (#307)", "[app][monitor]") {
    const auto parse = [](std::initializer_list<std::string_view> args) {
        return app::parse_options(std::span<const std::string_view>{args.begin(), args.size()});
    };
    const app::ParseResult ok = parse({"--headless", "--monitor-look", "strong", "--window-shot", "3", "a.png"});
    CHECK(ok.error.empty());
    CHECK(ok.options.monitor_look == MonitorPreset::strong);
    CHECK(ok.options.window_shot.size() == 1);
    CHECK(parse({"--classic", "--monitor-look", "light"}).error.empty());
    CHECK_FALSE(parse({"--monitor-look", "crt"}).error.empty());
    CHECK_FALSE(parse({"--window-shot", "1", "a.png"}).error.empty());
}

TEST_CASE("options: a run in real time and its monitor are test features (#2408)", "[app][options]") {
    const app::ParseResult ok = parse({"--headless", "--real-time", "--refresh", "60"});
    CHECK(ok.error.empty());
    CHECK(ok.options.real_time);
    CHECK(ok.options.refresh == 60);
    CHECK_FALSE(parse({"--real-time"}).error.empty());
    CHECK_FALSE(parse({"--headless", "--refresh", "60"}).error.empty());
    CHECK_FALSE(parse({"--headless", "--real-time", "--refresh", "5"}).error.empty());
    CHECK_FALSE(parse({"--headless", "--real-time", "--snap-at", "3", "a.png"}).error.empty());
}

TEST_CASE("main loop: a round without anything new draws nothing, but a picture that is asked for", "[app][loop]") {
    const app::RoundLook rest{.beside = true, .same_screen = true, .same_place = true};
    CHECK(app::picture_stays(rest));
    for (const auto change :
         {+[](app::RoundLook& r) { r.beside = false; }, +[](app::RoundLook& r) { r.new_tick = true; },
          +[](app::RoundLook& r) { r.new_input = true; }, +[](app::RoundLook& r) { r.same_screen = false; },
          +[](app::RoundLook& r) { r.same_place = false; },
          +[](app::RoundLook& r) { r.wanted_as_file = true; }}) {  // --snap with a window
        app::RoundLook r = rest;
        change(r);
        CHECK_FALSE(app::picture_stays(r));
        r.shows_nothing = true;  // the picture before stays, with and without a window
        CHECK(app::picture_stays(r));
    }
}

TEST_CASE("options: the slow turn and the picture of its sign are test features (#2121)", "[app][options]") {
    const app::ParseResult ok = parse({"--headless", "--test-slow-turn", "600", "--busy-shot", "a.png"});
    CHECK(ok.error.empty());
    CHECK(ok.options.test_slow_turn == 600);
    CHECK(ok.options.busy_shot == "a.png");
    CHECK_FALSE(parse({"--test-slow-turn", "600"}).error.empty());
    CHECK_FALSE(parse({"--busy-shot", "a.png"}).error.empty());
    CHECK_FALSE(parse({"--headless", "--test-slow-turn", "-1"}).error.empty());
    CHECK_FALSE(parse({"--headless", "--test-slow-turn", "60001"}).error.empty());
}

TEST_CASE("options: a new game with 9 to 13 empires is a test feature of the Remake (#585)", "[app][options]") {
    CHECK(parse({"--headless", "--empires", "13"}).options.empires == 13);
    CHECK(parse({"--headless", "--empires", "9"}).error.empty());
    CHECK(parse({"--headless"}).options.empires == 0);
    for (const std::string_view bad : {"8", "14", "-1", "many"}) {
        CHECK(parse({"--headless", "--empires", bad}).error.starts_with("--empires needs a whole number 9..13"));
    }
    CHECK_FALSE(parse({"--empires", "13"}).error.empty());
    CHECK(parse({"--headless", "--classic", "--empires", "13"}).error.find("Classic") != std::string::npos);
}

TEST_CASE("options: both directions of what the configuration file also sets (#318)", "[app][options][config]") {
    const app::ParseResult none = parse({});
    CHECK_FALSE((none.options.mode_given || none.options.fullscreen_given || none.options.vsync_given));
    const app::ParseResult off = parse({"--modern", "--windowed", "--no-vsync"});
    CHECK((off.options.mode_given && off.options.fullscreen_given && off.options.vsync_given));
    CHECK_FALSE((off.options.fullscreen || off.options.vsync));
    const app::ParseResult on = parse({"--classic", "--fullscreen", "--vsync"});
    CHECK((on.options.fullscreen && on.options.vsync));
    CHECK(on.options.presentation == app::Presentation::classic);
    CHECK(parse({"--print-config"}).options.print_config);
}

TEST_CASE("options: one decision tells a test run from a person at the screen (#556)", "[app][options]") {
    const auto machine = [](auto set) {
        app::Options o;
        set(o);
        return app::run_by_machine(o);
    };
    CHECK_FALSE(machine([](app::Options&) {}));
    CHECK_FALSE(machine([](app::Options& o) { o.load = "SAVE1.GAM"; }));
    CHECK_FALSE(machine([](app::Options& o) { o.mute = true; }));
    for (const char* seen : {"", "windows", "x11", "wayland,x11", "cocoa"}) {
        CHECK_FALSE(machine([&](app::Options& o) { o.video_driver = seen; }));
    }
    for (const char* unseen : {"dummy", "offscreen", "Offscreen", "x11,dummy"}) {
        CHECK(machine([&](app::Options& o) { o.video_driver = unseen; }));
    }
    CHECK(machine([](app::Options& o) { o.headless = true; }));
    CHECK(machine([](app::Options& o) { o.frames = 5; }));
    CHECK(machine([](app::Options& o) { o.input_script = "script.txt"; }));
    CHECK(machine([](app::Options& o) { o.snap = "a.png"; }));
    CHECK(machine([](app::Options& o) { o.snap_at.emplace_back(1, "a.png"); }));
    CHECK(machine([](app::Options& o) { o.window_shot.emplace_back(1, "a.png"); }));
}

TEST_CASE("options: a test run never takes the player's data folder (#556)", "[app][options]") {
    if (!content::environment_variable("OPENMOO2_DATA_DIR").empty()) {
        SKIP("OPENMOO2_DATA_DIR names a folder for this run");
    }
    app::Options o;
    o.headless = true;
    CHECK_THROWS_AS(app::data_folder(o), content::ImportError);
    // Asked for the import screen it stops instead of importing into the player's folder.
    o.import_screen = true;
    CHECK(app::run_first_start(o, Language::english) == app::FirstStart::failed);
    o.data_dir = "named";
    CHECK(app::data_folder(o) == std::filesystem::path("named"));
}

TEST_CASE("options: campaigns belong to the Remake (#620)", "[app][options][campaign]") {
    const auto ok = parse({"--campaign", "folder", "--campaign-level", "hard", "--campaign-dir", "all"});
    CHECK(ok.error.empty());
    CHECK(ok.options.campaign == "folder");
    CHECK(ok.options.campaign_level == "hard");
    CHECK(ok.options.campaign_dir == "all");
    CHECK(parse({"--campaign", "folder", "--campaign-choices", "race=2"}).options.campaign_choices == "race=2");
    CHECK(parse({"--campaign-choices", "race=2"}).error == "--campaign-choices needs --campaign");
    CHECK_FALSE(parse({"--campaign", "folder", "--campaign-choices", ""}).error.empty());
    CHECK(parse({"--campaigns"}).options.campaigns);
    CHECK_FALSE(parse({"--campaign"}).error.empty());
    CHECK_FALSE(parse({"--campaign-level", "brave"}).error.empty());
    CHECK_FALSE(parse({"--campaign", "folder", "--load", "SAVE1.GAM"}).error.empty());
    CHECK_FALSE(parse({"--campaigns", "--campaign", "folder"}).error.empty());
    CHECK_FALSE(parse({"--campaigns", "--load", "SAVE1.GAM"}).error.empty());
    CHECK(parse({"--classic", "--campaigns"}).error.find("Classic") != std::string::npos);
    CHECK(parse({"--campaign", "folder", "--classic"}).error.find("Classic") != std::string::npos);
}

TEST_CASE("an option for a screen over the map says that it needs a save (#1341)", "[app][options]") {
    for (const std::vector<std::string_view>& given : std::vector<std::vector<std::string_view>>{{"--colony", "5"},
                                                                                                 {"--colonies"},
                                                                                                 {"--research"},
                                                                                                 {"--planets"},
                                                                                                 {"--leaders"},
                                                                                                 {"--fleets"},
                                                                                                 {"--info", "1"},
                                                                                                 {"--report", "2"},
                                                                                                 {"--audience", "2"},
                                                                                                 {"--diplomacy"},
                                                                                                 {"--ship-design"}}) {
        INFO(given.front());
        CHECK(app::parse_options(given).error == std::string{given.front()} + " needs --load");
        std::vector<std::string_view> loaded = given;
        loaded.insert(loaded.end(), {"--load", "a.GAM"});
        CHECK(app::parse_options(loaded).error.empty());
    }
    CHECK(parse({"--campaign-level", "hard"}).error == "--campaign-level needs --campaign");
    CHECK(parse({"--campaign-level", "hard", "--campaign", "x"}).error.empty());
    CHECK(parse({"--tactical", "b.txt", "--load", "a.GAM"}).error.find("does not go with --load") != std::string::npos);
}

TEST_CASE("the report and the audience take every empire of a game of thirteen (#1343)", "[app][options]") {
    CHECK(parse({"--load", "a.GAM", "--report", "12"}).options.report == 12);
    CHECK(parse({"--load", "a.GAM", "--audience", "12"}).options.audience == 12);
    CHECK(parse({"--load", "a.GAM", "--report", "13"}).error.find("0..12, got '13'") != std::string::npos);
    CHECK(parse({"--load", "a.GAM", "--audience", "13"}).error.find("0..12, got '13'") != std::string::npos);
}

TEST_CASE("keys while somebody types: the field's, but for the list of keys and the quick save (#1459)",
          "[app][input][text-edit]") {
    using app::TypingKey;
    ComfortSettings comfort;
    const auto on = [&comfort](std::string_view screen, std::uint32_t code, std::uint8_t mods = 0) {
        return app::key_while_typing(screen, app::key_event(code, mods), comfort);
    };
    const auto whose = [&on](std::uint32_t code, std::uint8_t mods = 0) { return on("note-edit", code, mods); };
    const auto f = [](int number) { return platform::keys::f1 + static_cast<std::uint32_t>(number - 1); };
    // Puts an action on other keys.
    const auto bind = [&comfort](std::string_view action, KeyChord first) {
        for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
            if (kKeyActions[i].id == action) {
                comfort.keys.keys[i] = {first, KeyChord{}};
                return;
            }
        }
        FAIL("no action " << action);
    };
    for (const std::uint32_t code : {std::uint32_t{'j'}, platform::keys::del, platform::keys::left, platform::keys::tab,
                                     platform::keys::escape, platform::keys::enter, platform::keys::page_down}) {
        CAPTURE(code);
        CHECK(whose(code) == TypingKey::field);
        CHECK(whose(code, platform::kModCtrl) == TypingKey::field);
    }
    CHECK(whose(f(1)) == TypingKey::program);
    CHECK(whose(f(5)) == TypingKey::program);  // saves at once; the text stays in its field
    CHECK(whose(f(9)) == TypingKey::nobody);   // loading would lose it
    CHECK(whose(f(2)) == TypingKey::nobody);
    CHECK(whose(f(4), platform::kModAlt) == TypingKey::nobody);
    // The campaign editor plays with F5 and goes to what is missing with F8, also from a text field (#2446).
    CHECK(whose(f(8)) == TypingKey::nobody);
    CHECK(on(ui::kEditorName, f(5)) == TypingKey::program);
    CHECK(on(ui::kEditorName, f(8)) == TypingKey::program);
    CHECK(on(ui::kEditorName, f(5), platform::kModCtrl) == TypingKey::nobody);
    CHECK(on(ui::kEditorName, f(9)) == TypingKey::nobody);
    // The player's own keys.
    bind("help", key_f(2));
    CHECK(whose(f(2)) == TypingKey::program);
    CHECK(whose(f(1)) == TypingKey::nobody);
    bind("quick_save", kTabKey);
    CHECK(whose(platform::keys::tab) == TypingKey::field);
    CHECK(whose(f(5)) == TypingKey::nobody);
    // The editor's keys stay its own when the quick save has moved; the list of keys opens where the player has put it.
    CHECK(on(ui::kEditorName, f(5)) == TypingKey::program);
    CHECK(on(ui::kEditorName, f(2)) == TypingKey::program);
    CHECK(on(ui::kEditorName, f(1)) == TypingKey::nobody);
}

TEST_CASE("options: mods belong to the Remake (#158)", "[app][options][mods]") {
    const auto ok = parse({"--mod", "a.ommod", "--mod", "folder", "--mods-dir", "all"});
    CHECK(ok.error.empty());
    CHECK(ok.options.mods == std::vector<std::string>{"a.ommod", "folder"});
    CHECK(ok.options.mods_dir == "all");
    CHECK(parse({"--no-mods"}).options.no_mods);
    CHECK_FALSE(parse({"--mod"}).error.empty());
    CHECK_FALSE(parse({"--mods-dir"}).error.empty());
    CHECK_FALSE(parse({"--no-mods", "--mod", "a.ommod"}).error.empty());
    // Classic refuses both; --no-mods is what it does anyway.
    CHECK_FALSE(parse({"--classic", "--mod", "a.ommod"}).error.empty());
    CHECK_FALSE(parse({"--classic", "--mods-dir", "all"}).error.empty());
    CHECK(parse({"--classic", "--no-mods"}).error.empty());
}

TEST_CASE("options: --mute, a headless run and OPENMOO2_MUTE each keep the game silent (#1914)", "[app][options]") {
    app::Options options;
    CHECK_FALSE(app::stays_silent(options, false));
    CHECK(app::stays_silent(options, true));
    options.mute = true;
    CHECK(app::stays_silent(options, false));
    options.mute = false;
    options.headless = true;
    CHECK(app::stays_silent(options, false));
}

TEST_CASE("options: a network game is for headless tests on this computer only (#2482)", "[app][options][net]") {
    const app::ParseResult host = parse({"--headless", "--load", "a.omsave", "--host", "24000", "--net-seats", "1,4"});
    CHECK(host.error.empty());
    CHECK(host.options.net_port == 24000);
    CHECK(host.options.net_seats == std::vector<std::uint16_t>{1, 4});
    const app::ParseResult guest = parse({"--headless", "--join", "127.0.0.1:24000"});
    CHECK(guest.error.empty());
    CHECK(guest.options.net_place == "127.0.0.1:24000");
    const auto refused = [](std::initializer_list<std::string_view> args) { return !parse(args).error.empty(); };
    // Never with a window, never in Classic.
    CHECK(refused({"--load", "a.omsave", "--host", "24000", "--net-seats", "1"}));
    CHECK(refused({"--join", "127.0.0.1:24000"}));
    CHECK(refused({"--headless", "--classic", "--join", "127.0.0.1:24000"}));
    CHECK(refused({"--headless", "--classic", "--load", "a.omsave", "--host", "24000", "--net-seats", "1"}));
    // No other computer, no name, no port of the system.
    for (const std::string_view place :
         {"192.168.1.20:24000", "localhost:24000", "127.0.0.1", "127.0.0.1:", "127.0.0.1:80", "127.0.0.1:70000",
          "127.0.0.1:24000x", "127.0.0.10:24000", "[::1]:24000", "0.0.0.0:24000"}) {
        CAPTURE(place);
        CHECK(refused({"--headless", "--join", place}));
    }
    // A code never stands on the command line, which goes into the log; only the file that holds it does (#2595).
    CHECK(parse({"--headless", "--join", "127.0.0.1:24000", "--code", "@codes.txt"}).options.net_code == "@codes.txt");
    for (const std::string_view code : {"KRTMABCD", "krtm-abcd", "@", ""}) {
        const app::ParseResult open = parse({"--headless", "--join", "127.0.0.1:24000", "--code", code});
        CHECK_FALSE(open.error.empty());
        CHECK((code.size() < 2 || open.error.find(code) == std::string::npos));
    }
    CHECK(refused({"--headless", "--code", "@codes.txt"}));
    CHECK(refused({"--headless", "--join", "127.0.0.1:24000", "--codes", "codes.txt"}));
    // NETWORK in the multi-player set-up opens games (#2766).
    const app::ParseResult network = parse({"--headless", "--network", "24000"});
    CHECK(network.error.empty());
    CHECK(network.options.network_port == 24000);
    CHECK(refused({"--network", "24000"}));
    CHECK(refused({"--headless", "--network", "80"}));
    CHECK(refused({"--headless", "--classic", "--network", "24000"}));
    CHECK(refused({"--headless", "--network", "24000", "--join", "127.0.0.1:24000"}));
    CHECK(refused({"--headless", "--load", "a.omsave", "--host", "80", "--net-seats", "1"}));
    CHECK(refused({"--headless", "--load", "a.omsave", "--host", "70000", "--net-seats", "1"}));
    // What belongs together.
    CHECK(refused({"--headless", "--host", "24000", "--net-seats", "1"}));
    CHECK(refused({"--headless", "--load", "a.omsave", "--host", "24000"}));
    CHECK(refused({"--headless", "--load", "a.omsave", "--host", "24000", "--net-seats", "13"}));
    CHECK(refused({"--headless", "--load", "a.omsave", "--host", "24000", "--net-seats", "one"}));
    CHECK(refused({"--headless", "--load", "a.omsave", "--net-seats", "1"}));
    CHECK(refused({"--headless", "--load", "a.omsave", "--join", "127.0.0.1:24000"}));
    CHECK(refused(
        {"--headless", "--load", "a.omsave", "--host", "24000", "--net-seats", "1", "--join", "127.0.0.1:24001"}));
}
