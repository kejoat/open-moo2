// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The comforts of the running program (#234): idle colonies and fleets, the quick save, the auto-save files and the
// question before the turn. Synthetic data.
#include "openmoo2/app/comforts.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "../ui/wait_battle.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/door.hpp"
#include "openmoo2/app/load_page.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/load_screen.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A colonies list row.
sim::ColoniesListRow row_of(std::uint16_t colony, std::int16_t item, bool autobuild = false) {
    sim::ColoniesListRow row;
    row.colony = colony;
    row.item = item;
    row.autobuild = autobuild;
    return row;
}

// A running program on the synthetic galaxy save.
struct Game {
    app::Options options;
    app::Session session;
    fs::path folder;
};

void setup(Game& g, const std::string& name) {
    const auto data = test::make_galaxy_data(name + "-data");
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    const fs::path file = data / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(file, *parsed).has_value());
    g.folder = data / "saves";
    fs::remove_all(g.folder);
    g.options.load = file.string();
    g.options.data_dir = data.string();
    g.options.auto_save_dir = g.folder.string();
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = save::SidecarMode::classic;  // an original save plays on in Classic (#203)
}

// Writes and reads a whole text file.
void write_text(const fs::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

std::string read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

TEST_CASE("app: the next idle colony goes round the colonies that build nothing", "[app][comforts]") {
    sim::ColoniesListView view;
    view.rows = {row_of(3, sim::kNoQueueItem), row_of(5, 12), row_of(8, sim::kNoQueueItem, true),
                 row_of(9, sim::kNoQueueItem)};
    CHECK(app::next_idle_colony(view, std::nullopt) == 3);
    CHECK(app::next_idle_colony(view, std::uint16_t{3}) == 9);  // 5 builds, 8 builds automatically
    CHECK(app::next_idle_colony(view, std::uint16_t{9}) == 3);
    view.rows = {row_of(5, 12)};
    CHECK_FALSE(app::next_idle_colony(view, std::nullopt).has_value());
}

TEST_CASE("app: the next idle fleet goes round the viewer's fleets at stars", "[app][comforts]") {
    sim::GalaxyView view;
    view.stars.resize(6);
    const auto add = [&](std::uint8_t owner, sim::FleetSpot spot, std::uint16_t star) {
        sim::FleetSight f{};
        f.owner = owner;
        f.spot = spot;
        f.star = star;
        view.fleets.push_back(f);
    };
    add(0, sim::FleetSpot::star_primary, 4);
    add(1, sim::FleetSpot::star_primary, 2);  // another empire's
    add(0, sim::FleetSpot::star_primary, 1);
    CHECK(app::next_idle_fleet(view, 0, std::nullopt) == std::size_t{2});
    CHECK(app::next_idle_fleet(view, 0, std::uint16_t{1}) == std::size_t{0});
    CHECK(app::next_idle_fleet(view, 0, std::uint16_t{4}) == std::size_t{2});
    CHECK_FALSE(app::next_idle_fleet(view, 5, std::nullopt).has_value());
}

TEST_CASE("app: ships at a star or bound for it need no order to go there", "[app][comforts]") {
    save::SaveFile save;
    save.ships.resize(5);
    const auto ship = [&](std::size_t slot, std::uint8_t mode, std::uint16_t word) {
        save.ships[slot].mode = mode;
        save.ships[slot].star_or_trip = word;
    };
    ship(0, 0, 7);     // in orbit
    ship(1, 1, 507);   // in transit
    ship(2, 2, 1007);  // ordered to leave
    ship(3, 0, 3);     // elsewhere
    ship(4, 1, 503);   // bound elsewhere
    CHECK(app::ships_bound_for(save, {0, 1, 2}, 7));
    CHECK_FALSE(app::ships_bound_for(save, {0, 3}, 7));
    CHECK_FALSE(app::ships_bound_for(save, {4}, 7));
    CHECK_FALSE(app::ships_bound_for(save, {9}, 7));  // no such ship
}

TEST_CASE("app: a quick save brings the game back as it was", "[app][comforts]") {
    Game g;
    setup(g, "openmoo2-quick-save");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    const fs::path path = app::quick_save_path(g.options, g.session);
    REQUIRE(path.parent_path() == g.folder);
    const auto written = g.session.save;
    REQUIRE(app::write_quick_save(g.session, path).empty());
    CHECK(g.session.save == written);  // saving changes nothing of the running game

    auto later = std::make_shared<save::SaveFile>(*g.session.save);
    later->header.stardate_x10 = static_cast<std::uint16_t>(later->header.stardate_x10 + 5);
    g.session.save = later;
    auto map = app::load_into_session(g.options, g.session, path);
    REQUIRE(map.has_value());
    CHECK((*map)->name() == "galaxy-map");
    CHECK(g.session.save->header.stardate_x10 == written->header.stardate_x10);
}

TEST_CASE("app: F5 saves in every window of a game and says where it cannot (#1133)", "[app][comforts][saves]") {
    // A window that closes at any key: it must not get the F5.
    class Window final : public ui::Screen {
    public:
        explicit Window(std::string name) : name_(std::move(name)) {}
        [[nodiscard]] std::string_view name() const noexcept override { return name_; }
        ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::pop(); }
        void draw(ui::Surface& /*surface*/) override {}

    private:
        std::string name_;
    };
    Game g;
    setup(g, "openmoo2-f5-windows");
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map.has_value());
    g.session.game_mode = save::SidecarMode::modern;
    g.session.comforts = ComfortFeatures{};
    g.session.language = Language::english;
    const ComfortSettings settings;
    ui::ScreenStack stack;
    stack.push(std::move(*map));
    app::Comforts comforts(g.options, g.session, stack, settings);
    const fs::path path = app::quick_save_path(g.options, g.session);
    // Presses F5 in the window; whether it was taken there.
    const auto f5 = [&](const std::string& window) {
        stack.push(std::make_unique<Window>(window));
        std::error_code ec;
        fs::remove(path, ec);
        ui::InputEvent e;
        e.key = ui::Key::function;
        e.number = 5;
        const bool taken = comforts.key(e);
        CHECK(stack.top()->name() == window);
        stack.request(ui::Transition::pop());
        return taken;
    };
    for (const std::string window : {"council", "notice-box", "battle-target", "next-player", "audience"}) {
        INFO(window);
        CHECK(f5(window));
        CHECK(fs::exists(path));
        CHECK(comforts.layer().shown_message() == "Game saved");
    }
    // In a turn that waits the save holds the turn, unless the player has switched that off.
    g.session.turn = std::make_shared<app::TurnRecord>();
    g.session.turn->waits = true;
    CHECK(f5("council"));
    const auto held = save::load_save_with_sidecar(path);
    REQUIRE(held.has_value());
    REQUIRE(held->sidecar.has_value());
    CHECK_FALSE(held->sidecar->turn.empty());
    g.session.comforts.save_in_battle = false;
    CHECK(f5("council"));
    CHECK_FALSE(fs::exists(path));
    CHECK(comforts.layer().shown_message() == "Saving inside a turn is switched off");
    g.session.turn.reset();
    // While an imported save asks for its rules: saved now, it would never ask again (#1216).
    auto window = std::make_shared<int>(0);
    g.session.rules_window = window;
    CHECK(f5("rules"));
    CHECK_FALSE(fs::exists(path));
    CHECK(comforts.layer().shown_message() == "Choose the rules of this game first");
    window.reset();
    CHECK(f5("council"));
    CHECK(fs::exists(path));
    fs::remove(path);
    // The game is over: the screens of its end say so. Before a game the key belongs to the screens.
    g.session.in_game = false;
    CHECK(f5("score"));
    CHECK(comforts.layer().shown_message() == "There is no game to save");
    // A game that another computer calculates is saved there (#2493).
    g.session.in_game = true;
    g.session.door = std::make_shared<app::Door>([](const app::Request&) { return std::nullopt; }, sim::PlayerId{0});
    CHECK(f5("council"));
    CHECK_FALSE(fs::exists(path));
    CHECK(comforts.layer().shown_message() == "This game is saved by the other computer, the one that runs it.");
    g.session.door.reset();
    g.session.in_game = false;
    CHECK_FALSE(f5("race-select"));
    CHECK_FALSE(f5("tactical"));  // --tactical: a battle that belongs to no game
    CHECK_FALSE(fs::exists(path));
}

TEST_CASE("app: F5 leaves the quick save alone while the player chooses what to load (#1133)",
          "[app][comforts][saves]") {
    Game g;
    setup(g, "openmoo2-f5-question");
    // The question's box and its two buttons, without a picture of the game.
    const auto spot = test::RleFrame(0).run(0, {3}).done();
    const auto button = test::make_picture(1, 1, {spot, spot});
    test::write_galaxy_file(fs::path(g.options.data_dir) / "CONFIRM.LBX",
                            test::make_lbx({test::square_picture(1, 3), button, button}));
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map.has_value());
    g.session.comforts = ComfortFeatures{};
    g.session.language = Language::english;
    const ComfortSettings settings;
    ui::ScreenStack stack;
    stack.push(std::move(*map));
    app::Comforts comforts(g.options, g.session, stack, settings);
    const auto press = [&](std::uint8_t number) {
        ui::InputEvent e;
        e.key = ui::Key::function;
        e.number = number;
        CHECK(comforts.key(e));
        return comforts.layer().shown_message();
    };
    const auto answer = [&stack](char letter) {
        ui::InputEvent e;
        e.key = ui::Key::character;
        e.character = letter;
        stack.handle(e);
    };
    const auto date = [&g] { return static_cast<int>(g.session.save->header.stardate_x10); };
    const auto play_on = [&g] {
        auto later = std::make_shared<save::SaveFile>(*g.session.save);
        ++later->header.stardate_x10;
        g.session.save = later;
    };
    const std::string refused = "Not while you choose what to load";
    const fs::path path = app::quick_save_path(g.options, g.session);
    const int saved = date();
    CHECK(press(5) == "Game saved");
    const std::string file = read_text(path);
    play_on();
    // While the question stands the file it names stays.
    (void)press(9);
    REQUIRE(stack.top()->name() == "confirm-box");
    CHECK(press(5) == refused);
    CHECK(read_text(path) == file);
    // NO: F5 saves again as ever.
    answer('n');
    CHECK(stack.top()->name() == "galaxy-map");
    CHECK(press(5) == "Game saved");
    CHECK(read_text(path) != file);
    write_text(path, file);
    // YES, and F5 before the next tick has loaded it.
    (void)press(9);
    answer('y');
    CHECK(press(5) == refused);
    comforts.tick();
    CHECK(date() == saved);
    // The Remake's page LOAD shows the quick save, too, also behind a box over it.
    {
        g.session.in_game = true;
        const std::string before = read_text(path);
        stack.push(std::make_unique<ui::LoadScreen>(nullptr, app::make_load_host(g.options, g.session, false, false),
                                                    Language::english));
        CHECK(press(5) == refused);
        stack.push(std::make_unique<ui::HelpBoxScreen>(nullptr, "a box", "over it"));
        CHECK(press(5) == refused);
        CHECK(read_text(path) == before);
        stack.request(ui::Transition::pop());
        stack.request(ui::Transition::pop());
        REQUIRE(stack.top()->name() == "galaxy-map");
    }
    // So does the load list of Classic's GAME menu; its other pages do not.
    for (const auto page : {ui::GameMenuPage::load, ui::GameMenuPage::main, ui::GameMenuPage::save}) {
        ui::GameMenuState start;
        start.page = page;
        stack.push(std::make_unique<ui::GameMenuScreen>(std::make_shared<ui::GameMenuArt>(), std::move(start),
                                                        ui::GameMenuActions{}));
        CHECK((press(5) == refused) == (page == ui::GameMenuPage::load));
        stack.request(ui::Transition::pop());
    }
}

TEST_CASE("app: a quick save has a name in the language of the game", "[app][comforts]") {
    Game g;
    setup(g, "openmoo2-quick-save-name");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    const fs::path path = app::quick_save_path(g.options, g.session);
    for (const auto& [language, name] :
         {std::pair{Language::english, "Quick save"}, std::pair{Language::german, "Schnellspeicherstand"}}) {
        g.session.language = language;
        REQUIRE(app::write_quick_save(g.session, path).empty());
        REQUIRE(app::load_into_session(g.options, g.session, path).has_value());
        CHECK(g.session.save->header.description == name);
    }
}

TEST_CASE("app: the question before a quick save is loaded writes the date as the map does (#873)", "[app][comforts]") {
    app::Session session;
    CHECK(app::quick_load_question(session, 35002, false) == "Load the quick save of 3500.2?");
    session.language = Language::german;
    CHECK(app::quick_load_question(session, 35002, false) == "Schnellspeicherstand von 3500,2 laden?");
    CHECK(app::quick_load_question(session, 35010, true) ==
          "Schnellspeicherstand von 3501,0 laden? Was seitdem geschah, geht verloren.");
}

TEST_CASE("app: an unusable quick save leaves the running game alone", "[app][comforts]") {
    Game g;
    setup(g, "openmoo2-quick-load-broken");
    REQUIRE(app::open_galaxy_map(g.options, g.session));
    const auto running = g.session.save;
    const auto name = g.session.save_name;
    fs::create_directories(g.folder);
    const fs::path path = app::quick_save_path(g.options, g.session);
    write_text(path, "not a save");
    CHECK_FALSE(app::load_into_session(g.options, g.session, path).has_value());
    CHECK(g.session.save == running);
    CHECK(g.session.save_name == name);
}

TEST_CASE("app: a headless run without a saves folder has no quick save file", "[app][comforts]") {
    app::Options options;
    options.headless = true;
    const app::Session session;
    CHECK(app::quick_save_path(options, session).empty());
    CHECK_FALSE(app::write_quick_save(session, "never-written.GAM").empty());  // no game
    CHECK_FALSE(fs::exists("never-written.GAM"));
}

TEST_CASE("app: the auto-save files rotate up to the chosen number", "[app][comforts]") {
    app::Session session;
    session.game_mode = save::SidecarMode::classic;
    const fs::path dir = test::unique_root("openmoo2-auto-save-slots");
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path first = dir / "AUTOSAVE.GAM";
    const auto write_turn = [&](const std::string& turn, int slots) {
        app::shift_auto_saves(session, dir, slots);
        write_text(first, turn);
        write_text(save::sidecar_path(first), "side " + turn);
    };
    write_turn("1", 1);
    write_turn("2", 1);
    CHECK_FALSE(fs::exists(dir / "AUTOSAVE2.GAM"));  // one file: as before the setting existed
    for (const char* turn : {"3", "4", "5"}) {
        write_turn(turn, 3);
    }
    CHECK(read_text(first) == "5");
    CHECK(read_text(dir / "AUTOSAVE2.GAM") == "4");
    CHECK(read_text(dir / "AUTOSAVE3.GAM") == "3");
    CHECK(read_text(save::sidecar_path(dir / "AUTOSAVE3.GAM")) == "side 3");
    CHECK_FALSE(fs::exists(dir / "AUTOSAVE4.GAM"));
    fs::remove_all(dir);
}

TEST_CASE("app: the turn is only questioned with the switch on", "[app][comforts]") {
    Game g;
    setup(g, "openmoo2-turn-question");
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map);
    auto* galaxy = dynamic_cast<ui::GalaxyMapScreen*>(map->get());
    REQUIRE(galaxy != nullptr);
    g.session.comforts.turn_warning = false;
    CHECK_FALSE(app::ask_before_turn(g.session, *galaxy).has_value());
    g.session.comforts.turn_warning = true;
    g.session.turn_confirmed = true;  // YES was pressed: never asked twice, and only this once
    CHECK_FALSE(app::ask_before_turn(g.session, *galaxy).has_value());
    CHECK_FALSE(g.session.turn_confirmed);
}

// The tip about the key for all ships (#1053): once, after the third ship that waited alone, when the player pauses.
TEST_CASE("app: the tip of a battle comes once and is not closed by the key that brought it (#1053)",
          "[app][comforts][tactical]") {
    // A battle over the map, with everything the tip needs.
    struct Fight {
        Game g;
        ComfortSettings settings;
        ui::ScreenStack stack;
        std::unique_ptr<app::Comforts> comforts;
        ui::TacticalScreen* battle = nullptr;
        int told = 0;

        explicit Fight(const std::string& name) {
            setup(g, name);
            const auto spot = test::RleFrame(0).run(0, {3}).done();
            const auto button = test::make_picture(1, 1, {spot, spot});
            const auto part = test::square_picture(1, 3);
            test::write_galaxy_file(fs::path(g.options.data_dir) / "TEXTBOX.LBX",
                                    test::make_lbx({part, part, part, button}));
            auto map = app::open_galaxy_map(g.options, g.session);
            REQUIRE(map.has_value());
            g.session.language = Language::english;
            settings.comforts.battle_wait_all = true;
            stack.push(std::move(*map));
            test::WaitBattle played;
            battle = played.screen.get();
            stack.push(std::move(played.screen));
            comforts = std::make_unique<app::Comforts>(g.options, g.session, stack, settings);
            comforts->on_tip_told([this] {
                ++told;
                settings.tip_wait_all_told = true;
            });
        }
        // The clock of the program.
        void pause(int ticks) {
            for (int n = 0; n < ticks; ++n) {
                comforts->look(false, false);
                stack.tick();
                comforts->tick();
            }
        }
        [[nodiscard]] bool tip_open() { return stack.top()->name() == "notice-box"; }
        // WAIT for so many ships, one after the other as fast as they come up.
        void wait_ships(int ships) {
            ui::InputEvent wait;
            wait.key = ui::Key::character;
            wait.character = 'w';
            for (int n = 0; n < 5000 && battle->single_waits() < ships && !battle->ended(); ++n) {
                if (battle->waiting()) {
                    REQUIRE_FALSE(tip_open());  // the next key would close it unread
                    if (!comforts->key(wait)) {
                        stack.handle(wait);
                    }
                }
                pause(1);
            }
            REQUIRE(battle->single_waits() == ships);
        }
        void until_waiting() {
            for (int n = 0; n < 5000 && !battle->waiting(); ++n) {
                pause(1);
            }
            REQUIRE(battle->waiting());
        }
    };
    constexpr int kLong = 200;
    {
        Fight f("openmoo2-tip");
        f.wait_ships(2);
        f.until_waiting();
        f.pause(kLong);
        CHECK_FALSE(f.tip_open());
        f.wait_ships(5);  // fast, past the third: no window that flashes up and is gone
        f.until_waiting();
        CHECK(f.told == 0);
        f.pause(kLong);
        CHECK(f.tip_open());
        CHECK(f.told == 1);
        ui::InputEvent close;
        close.key = ui::Key::escape;
        f.stack.handle(close);
        f.pause(kLong);
        CHECK_FALSE(f.tip_open());  // never again
        CHECK(f.told == 1);
    }
    // What keeps it away.
    const auto stays_away = [&](const std::string& what, const auto& change) {
        INFO(what);
        Fight f("openmoo2-tip-" + what);
        f.wait_ships(3);
        f.until_waiting();
        change(f);
        f.pause(kLong);
        CHECK_FALSE(f.tip_open());
        CHECK(f.told == 0);
    };
    stays_away("switch", [](Fight& f) { f.settings.comforts.tips = false; });
    stays_away("feature", [](Fight& f) { f.settings.comforts.battle_wait_all = false; });
    stays_away("classic", [](Fight& f) { f.settings = effective_comfort_settings(f.settings, true); });
    stays_away("told", [](Fight& f) { f.settings.tip_wait_all_told = true; });
    stays_away("no-key", [](Fight& f) {
        for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
            if (kKeyActions[i].id == "battle_wait_all") {
                f.settings.keys.keys[i] = {KeyChord{}, KeyChord{}};
            }
        }
    });
    stays_away("options", [](Fight& f) {
        ui::InputEvent options;
        options.key = ui::Key::character;
        options.character = 'o';
        f.stack.handle(options);
    });
    // Under the guide of a campaign, and under another window.
    for (const bool guided : {true, false}) {
        INFO("guided " << guided);
        Fight f(guided ? "openmoo2-tip-guided" : "openmoo2-tip-window");
        f.wait_ships(3);
        f.until_waiting();
        if (!guided) {
            f.stack.push(std::make_unique<ui::KeyHelpScreen>(nullptr, nullptr, ComfortFeatures{}, Language::english));
        }
        for (int n = 0; n < kLong; ++n) {
            f.comforts->look(false, guided);
            f.stack.tick();
            f.comforts->tick();
        }
        CHECK_FALSE(f.tip_open());
        CHECK(f.told == 0);
    }
}

TEST_CASE("app: Shift + N begins with the first fleet again after another game is loaded (#1452)",
          "[app][comforts][saves]") {
    Game g;
    setup(g, "openmoo2-jump-other-game");
    g.session.game_mode = save::SidecarMode::modern;
    g.session.program_mode = save::SidecarMode::modern;
    ComfortSettings settings;
    settings.comforts = ComfortFeatures{};
    std::vector<std::uint16_t> opened;  // the stars whose fleets the key opened
    ui::ScreenStack stack;
    app::Comforts comforts(g.options, g.session, stack, settings);
    // The map as the program opens it, with three fleets of the player, and one tick of the clock.
    const auto show = [&](std::unique_ptr<ui::Screen> screen) {
        auto* map = dynamic_cast<ui::GalaxyMapScreen*>(screen.get());
        REQUIRE(map != nullptr);
        sim::GalaxyView view = map->view();
        REQUIRE(view.stars.size() > 5);
        view.fleets.clear();
        for (const std::uint16_t star : {std::uint16_t{1}, std::uint16_t{3}, std::uint16_t{5}}) {
            sim::FleetSight f{};
            f.owner = static_cast<std::uint8_t>(g.session.viewer);
            f.spot = sim::FleetSpot::star_primary;
            f.star = star;
            view.fleets.push_back(f);
        }
        map->set_view(std::move(view));
        map->set_fleet_handler([&opened](ui::GalaxyMapScreen& self, std::size_t icon, render::Point /*anchor*/) {
            opened.push_back(self.view().fleets[icon].star);
            return ui::Transition::stay();
        });
        stack.reset(std::move(screen));
        comforts.tick();
    };
    const auto shift_n = [&comforts] {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = 'n';
        e.shift = true;
        CHECK(comforts.key(e));
    };
    const auto load = [&] {
        auto map = app::load_into_session(g.options, g.session, content::from_utf8(g.options.load));
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        return std::move(*map);
    };
    show(load());
    shift_n();
    shift_n();
    CHECK(opened == std::vector<std::uint16_t>{1, 3});
    // An order is no other game: the key goes on.
    g.session.save = std::make_shared<const save::SaveFile>(*g.session.save);
    comforts.tick();
    shift_n();
    CHECK(opened == std::vector<std::uint16_t>{1, 3, 5});
    shift_n();
    show(load());
    shift_n();
    CHECK(opened == std::vector<std::uint16_t>{1, 3, 5, 1, 1});
}

// The panel itself decides about the wheel: beside its box the map is zoomed.
TEST_CASE("app: the switch for lists leaves the wheel to an open fleet panel (#1584)", "[app][comforts]") {
    int zoomed = 0;
    ComfortSettings settings;
    settings.comforts.wheel_lists = false;
    ui::FleetPanelHooks hooks;
    hooks.wheel_lists = &settings.comforts.wheel_lists;
    hooks.navigate = [&](const ui::InputEvent& e) {
        zoomed += e.type == ui::InputEvent::Type::mouse_wheel ? 1 : 0;  // the screen looks again with a move
        return true;
    };
    sim::FleetPanelView view;
    view.ships.resize(1);
    ui::ScreenStack stack;
    stack.push(
        std::make_unique<ui::FleetPanel>(view, std::make_shared<ui::FleetPanelArt>(), render::Point{100, 100}, hooks));
    app::Session session;
    const app::Options options;
    app::Comforts comforts(options, session, stack, settings);
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = 1;
    const auto& box = dynamic_cast<ui::FleetPanel&>(*stack.top()).layout().box;
    wheel.pos = {box.x > 10 ? 5 : 635, 5};
    REQUIRE_FALSE(box.contains(wheel.pos));
    if (!comforts.mouse(wheel)) {
        stack.handle(wheel);
    }
    CHECK(zoomed == 1);
}

TEST_CASE("app: over the box of a star or a fleet a letter of the map closes the box and does its work (#1804)",
          "[app][comforts][classic]") {
    // A box that closes with Escape and counts what else it gets.
    class Box final : public ui::Screen {
    public:
        Box(std::string name, int& got) : name_(std::move(name)), got_(got) {}
        [[nodiscard]] std::string_view name() const noexcept override { return name_; }
        ui::Transition handle(const ui::InputEvent& event) override {
            const bool leaves = event.key == ui::Key::escape;
            got_ += leaves ? 0 : 1;
            return leaves ? ui::Transition::pop() : ui::Transition::stay();
        }
        void draw(ui::Surface& /*surface*/) override {}

    private:
        std::string name_;
        int& got_;
    };
    Game g;
    setup(g, "openmoo2-letters-over-boxes");
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map.has_value());
    g.session.game_mode = save::SidecarMode::modern;
    int turns = 0;
    dynamic_cast<ui::GalaxyMapScreen&>(**map).set_turn_handler([&turns] {
        ++turns;
        return ui::Transition::stay();
    });
    ui::ScreenStack stack;
    stack.push(std::move(*map));
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        g.session.program_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        ComfortSettings settings;
        settings.comforts = classic ? ComfortFeatures::none() : ComfortFeatures{};
        app::Comforts comforts(g.options, g.session, stack, settings);
        for (const std::string name : {"star-system-popup", "fleet-panel"}) {
            INFO(name);
            int got = 0;
            turns = 0;
            stack.push(std::make_unique<Box>(name, got));
            // The key of the panels of mods does nothing over a box: it stays, in a game without mods, too (#2846).
            int panels = 0;
            comforts.on_mod_panels([&panels] { return ++panels > 0; });
            ui::InputEvent x;
            x.key = ui::Key::character;
            x.character = 'x';
            x.shift = true;
            const auto asked = ui::apply_key_bindings(name, x, KeyBindings{});
            REQUIRE(asked.has_value());
            CHECK_FALSE(comforts.key(*asked));
            CHECK(panels == 0);
            CHECK(stack.size() == 2);
            ui::InputEvent t;
            t.key = ui::Key::character;
            t.character = 't';
            const auto meant = ui::apply_key_bindings(name, t, KeyBindings{});
            REQUIRE(meant.has_value());
            CHECK(comforts.key(*meant) == !classic);  // Classic: the box passes it on itself, as before
            CHECK(turns == (classic ? 0 : 1));
            CHECK(stack.size() == (classic ? 2U : 1U));
            CHECK(got == 0);
            if (classic) {
                stack.request(ui::Transition::pop());
            }
        }
    }
}

TEST_CASE("app: the design screen of a game that designs the ships itself says so when it opens (#2460)",
          "[app][comforts][ship_design][classic]") {
    class Box final : public ui::Screen {
    public:
        [[nodiscard]] std::string_view name() const noexcept override { return "help-box"; }
        ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::pop(); }
        void draw(ui::Surface& /*surface*/) override {}
    };
    Game g;
    setup(g, "openmoo2-design-told");
    auto map = app::open_galaxy_map(g.options, g.session);
    REQUIRE(map.has_value());
    g.session.language = Language::english;
    const auto rules = app::play_rules(g.session);  // outlives the screens
    REQUIRE(rules);
    const auto design = [&rules](bool builds) {
        sim::DesignState state;
        state.players = sim::RecordTable(sim::kDesignPlayerRecord, 8);
        state.ships = sim::RecordTable(sim::kDesignShipRecord, 1);
        ui::ShipDesignScreen::Store store;
        if (builds) {
            store = [](const sim::DesignEditor&) { return ui::Transition::pop(); };
        }
        return std::make_unique<ui::ShipDesignScreen>(
            sim::DesignEditor(rules->design, rules->combat, std::move(state), 0, 0),
            std::make_shared<ui::ShipDesignArt>(), ui::ShipDesignScreen::Open{}, std::move(store));
    };
    ui::ScreenStack stack;
    stack.push(std::move(*map));
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        g.session.program_mode = classic ? save::SidecarMode::classic : save::SidecarMode::modern;
        ComfortSettings settings;
        settings.comforts = classic ? ComfortFeatures::none() : ComfortFeatures{};
        app::Comforts comforts(g.options, g.session, stack, settings);
        const auto after = [&](int ticks) {
            for (int n = 0; n < ticks; ++n) {
                comforts.tick();
            }
            return comforts.layer().shown_message();
        };
        constexpr int kLong = 2000;  // no message stays so long
        CHECK(after(1).empty());
        stack.push(design(true));
        CHECK(after(1).empty());  // there the player builds
        stack.request(ui::Transition::pop());
        (void)after(1);
        for (int visit = 0; visit < 2; ++visit) {
            CAPTURE(visit);
            stack.push(design(false));
            CHECK(after(1) == (classic ? "" : "The game designs the ships itself"));
            CHECK(after(kLong).empty());
            stack.push(std::make_unique<Box>());  // a box over it does not bring the words again
            (void)after(1);
            stack.request(ui::Transition::pop());
            CHECK(after(1).empty());
            stack.request(ui::Transition::pop());
            CHECK(after(1).empty());
        }
    }
}
