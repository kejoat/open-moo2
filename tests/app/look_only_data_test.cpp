// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which screens and keys count as playing (#1684, docs/design/kept-games.md "Leaving after a mere look writes
// nothing"): a table of what a player opens, turns over and closes again, then every key and a grid of clicks on every
// main screen. Data-gated, owner's PC only: MOO2_LBX_DIR and OPENMOO2_HOTSEAT_BATTLE_SAVE (seat_table.hpp). The last
// test is about a named data folder without a file nobody can play without (#1685).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/design_fill.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/info_codex.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "seat_table.hpp"

using namespace openmoo2;
using namespace seat_test;

namespace {

using Type = ui::InputEvent::Type;
constexpr int kTicks = 45;
constexpr std::size_t kInfoByte =
    save::kPlayerInfoScreenOffset;  // of a player: the graphs in its lower half, the page above them

ui::InputEvent key_event(ui::Key k, char c = '\0', bool shift = false, std::uint8_t number = 0) {
    ui::InputEvent e;
    e.type = Type::key_down;
    e.key = k;
    e.character = c;
    e.shift = shift;
    e.number = number;
    return e;
}

// The program with a save that was just loaded, and the way of its keys: the comforts first, then the screens.
struct Player {
    std::unique_ptr<Table> t;
    ComfortSettings settings{};
    app::GameMenuHost menu{};
    std::unique_ptr<app::Comforts> comforts{};

    explicit Player(std::unique_ptr<Table> table) : t(std::move(table)) {
        settings.comforts = t->session.comforts;
        t->session.game_menu = [this]() -> ui::Transition {
            auto opened = app::open_game_menu(t->options, t->session, menu);
            return opened ? ui::Transition::push(std::move(*opened)) : ui::Transition::stay();
        };
        comforts = std::make_unique<app::Comforts>(t->options, t->session, t->stack, settings);
        run();
        if (t->shown() == "next-player") {
            t->sit(0);
        }
        for (int n = 0; n < 20 && t->shown() != "galaxy-map"; ++n) {
            press(ui::Key::escape);
        }
        REQUIRE(t->shown() == "galaxy-map");
    }
    void run() {
        for (int n = 0; n < kTicks && !t->stack.finished(); ++n) {
            t->stack.tick();
        }
    }
    void give(const ui::InputEvent& e) {
        if (t->stack.finished()) {
            return;
        }
        if (e.type != Type::key_down || !comforts->key(e)) {
            t->stack.handle(e);
        }
        t->session.undo.observe(t->session);
    }
    void press(ui::Key k, char c = '\0', bool shift = false, std::uint8_t number = 0) {
        give(key_event(k, c, shift, number));
        run();
    }
    void letter(char c, bool shift = false) { press(ui::Key::character, c, shift); }
    void click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.pos = at;
        e.button = button;
        for (const Type type : {Type::mouse_move, Type::mouse_down, Type::mouse_up}) {
            e.type = type;
            give(e);
        }
        run();
    }
    void open(Expected<std::unique_ptr<ui::Screen>, std::string> screen) {
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen);
        t->stack.push(std::move(*screen));
        run();
    }
    void to_map() {
        for (int n = 0; n < 12 && !t->stack.finished() && t->shown() != "galaxy-map"; ++n) {
            press(ui::Key::escape);
        }
    }
    [[nodiscard]] app::Session& session() { return t->session; }
    [[nodiscard]] std::uint16_t own_colony() const {
        const auto& all = t->session.save->colonies;
        const auto at =
            std::ranges::find_if(all, [this](const save::Colony& c) { return c.owner == t->session.viewer; });
        REQUIRE(at != all.end());
        return static_cast<std::uint16_t>(at - all.begin());
    }
    // The own star of that colony, or a fleet of the player, on the map.
    void click_star() {
        const auto planet = static_cast<std::size_t>(t->session.save->colonies[own_colony()].planet);
        const auto star = static_cast<std::size_t>(t->session.save->planets.at(planet).star);
        const auto& map = dynamic_cast<const ui::GalaxyMapScreen&>(*t->stack.top());
        click(map.viewport().to_screen(map.view().stars.at(star).x, map.view().stars.at(star).y));
    }
    void click_fleet() {
        const auto& map = dynamic_cast<const ui::GalaxyMapScreen&>(*t->stack.top());
        for (std::size_t n = 0; n < map.view().fleets.size(); ++n) {
            const auto at = map.icon_position(n);
            if (at && map.view().fleets[n].owner == t->session.viewer) {
                click({at->x + 3, at->y + 3});
                return;
            }
        }
    }
};

// A game for `humans` people, saved in the slot 3 and to be loaded from there.
fs::path saved_game(const Given& given, int humans) {
    const auto start = given.open(given.made([humans](save::SaveFile& g) {
        if (humans == 1) {
            constexpr std::size_t kControl = 0x28;
            for (std::size_t p = 1; p < g.players.size(); ++p) {
                g.players[p].raw[kControl] = g.players[p].raw[kControl] == 100 ? 1 : g.players[p].raw[kControl];
            }
            save::set_game_mode(g, save::GameMode::single);
        }
        save::set_news_shown(g, 0);
    }));
    REQUIRE(app::save_to_slot(start->session, 3, "old").empty());
    return start->session.save_dir / "SAVE3.omsave";
}

// One line of the table: what the player does with a game that was just loaded.
struct Row {
    const char* what;
    bool plays;  // whether leaving has to write the game then
    std::function<void(Player&)> act;
};

std::vector<Row> table() {
    const auto letters = [](std::string keys) {
        return [keys = std::move(keys)](Player& p) {
            for (const char c : keys) {
                p.letter(c);
            }
        };
    };
    const auto star = [](Player& p) { p.click_star(); };
    return {
        {"nothing", false, [](Player&) {}},
        {"colonies list", false, letters("c")},
        {"planets list", false, letters("p")},
        {"fleets", false, letters("f")},
        {"leaders", false, letters("l")},
        {"leaders, both pages, twice", false,
         [](Player& p) {
             for (int n = 0; n < 2; ++n) {
                 p.letter('l');
                 p.click({100, 20});
                 p.click({400, 20});
                 p.to_map();
             }
         }},
        {"races", false, letters("r")},
        {"race report", false, [](Player& p) { p.open(app::open_report_screen(p.session(), 1)); }},
        {"information", false, letters("i")},
        {"information, every page", false,
         [](Player& p) {
             for (int page = 0; page < 5; ++page) {
                 p.open(app::open_info_screen(p.session(), page));
                 for (const ui::Key k : {ui::Key::down, ui::Key::page_down, ui::Key::right, ui::Key::tab}) {
                     p.press(k);
                 }
                 p.to_map();
             }
         }},
        {"research box", false, letters("s")},
        {"tax box", false, [](Player& p) { p.click({576, 80}); }},
        {"command points box", false, [](Player& p) { p.click({576, 150}); }},
        {"food box", false, [](Player& p) { p.click({576, 225}); }},
        {"freighters box", false, [](Player& p) { p.click({576, 300}); }},
        {"message log", false, letters("m")},
        {"notes, none written", false, letters("b")},
        {"search", false, letters("j")},
        {"encyclopedia", false, letters("h")},
        {"replay", false, letters("v")},
        {"game menu", false, letters("g")},
        {"ship design", false, letters("d")},
        {"list of the keys", false, [](Player& p) { p.press(ui::Key::function, '\0', false, 1); }},
        {"next colony without an order", false, [](Player& p) { p.press(ui::Key::tab); }},
        {"next fleet without an order", false, [](Player& p) { p.press(ui::Key::tab, '\0', true); }},
        {"zoom and scroll", false,
         [](Player& p) {
             p.letter('+');
             p.press(ui::Key::right);
             p.letter('-');
         }},
        {"star box", false, star},
        {"fleet panel", false, [](Player& p) { p.click_fleet(); }},
        {"a star that opens its colony at once", false,
         [](Player& p) {
             p.session().options.auto_select_colony = true;
             p.click_star();
         }},
        {"colony", false, [](Player& p) { p.open(app::open_colony_screen(p.session(), p.own_colony())); }},
        {"colonies one after the other", false,
         [](Player& p) {
             p.open(app::open_colony_screen(p.session(), p.own_colony()));
             ui::InputEvent next = key_event(ui::Key::character, '.');
             next.sign = '>';
             p.give(next);
             p.run();
         }},
        {"build screen", false, [](Player& p) { p.open(app::open_build_screen(p.session(), p.own_colony())); }},
        {"everything after the other", false,
         [&](Player& p) {
             for (const char c : std::string{"cpflrisdmjhg"}) {
                 p.letter(c);
                 p.to_map();
             }
         }},
        // From here on he plays.
        {"a graph of the history", true,
         [](Player& p) {
             p.open(app::open_info_screen(p.session(), static_cast<int>(ui::InfoPage::history)));
             const auto before = p.session().save;
             const auto* const info = dynamic_cast<const ui::InfoScreen*>(p.t->stack.top());
             REQUIRE(info != nullptr);
             const render::Point corner = ui::graph_button_at(info->state().places, 0);  // CODEX moves it (#2480)
             p.click({corner.x + 7, corner.y + 5});
             REQUIRE(p.session().save != before);
         }},
        {"another tax rate", true,
         [](Player& p) {
             const std::uint8_t now = p.session().save->players[0].raw[0x31];
             for (const std::uint8_t percent : {std::uint8_t{10}, std::uint8_t{20}}) {
                 if (percent != now) {
                     REQUIRE(
                         app::issue_command(p.session(), {.player = 0, .order = sim::SetTaxRate{.percent = percent}})
                             .ok());
                 }
             }
         }},
        {"a look, then another tax rate", true,
         [](Player& p) {
             p.letter('i');
             p.to_map();
             for (const std::uint8_t percent : {std::uint8_t{10}, std::uint8_t{20}}) {
                 REQUIRE(
                     app::issue_command(p.session(), {.player = 0, .order = sim::SetTaxRate{.percent = percent}}).ok());
             }
         }},
        {"a note on the map, then a look", true,
         [](Player& p) {
             p.session().notes[0].set({.star = 3, .text = "a note"});
             p.letter('l');
             p.to_map();
             p.letter('i');
         }},
        {"a look, then a note on the map", true,
         [](Player& p) {
             p.letter('l');
             p.to_map();
             p.session().notes[0].set({.star = 3, .text = "a note"});
         }},
    };
}

}  // namespace

TEST_CASE("a look at a save: the table of what counts as playing (#1684, needs MOO2_LBX_DIR)",
          "[app][saves][kept][look][data]") {
    const Given given;
    for (const int humans : {1, 2}) {
        const fs::path three = saved_game(given, humans);
        const fs::path ten = three.parent_path() / "SAVE10.omsave";
        for (const Row& row : table()) {
            INFO(humans << " people: " << row.what);
            Player p(given.just_loaded(three));
            REQUIRE(app::nothing_played(p.session()));  // the way to the map is a look already
            row.act(p);
            CHECK(app::nothing_played(p.session()) == !row.plays);  // while it is open
            p.to_map();
            REQUIRE(p.t->shown() == "galaxy-map");
            CHECK(app::nothing_played(p.session()) == !row.plays);
            // Both ways out.
            fs::remove(ten);
            CHECK(app::close_program(p.t->options, p.session(), true) == nullptr);
            CHECK(fs::exists(ten) == row.plays);
            fs::remove(ten);
            CHECK(app::leave_program(p.t->options, p.session()).kind == ui::Transition::Kind::quit);
            CHECK(fs::exists(ten) == row.plays);
            fs::remove(ten);
        }
    }
}

// The name of the home star is asked after every load on the first turn.
TEST_CASE(
    "a look at a save: the home star's name on the first turn counts when it is another one (#1684, needs "
    "MOO2_LBX_DIR)",
    "[app][saves][kept][look][data]") {
    const Given given;
    const auto start = given.open(given.made([](save::SaveFile& g) {
        g.header.stardate_x10 = 35000;
        save::set_game_mode(g, save::GameMode::single);
    }));
    REQUIRE(app::save_to_slot(start->session, 3, "old").empty());
    for (const bool other : {false, true}) {
        INFO((other ? "another name" : "the same name"));
        const auto t = given.just_loaded(start->session.save_dir / "SAVE3.omsave");
        const auto pass = [&t] {
            for (int n = 0; n < kTicks; ++n) {
                t->stack.tick();
            }
        };
        pass();
        for (int n = 0; n < 5 && t->shown() == "hand-over"; ++n) {
            t->click({320, 300});
        }
        REQUIRE(t->shown() == "home-star-prompt");
        if (other) {
            t->stack.handle(key_event(ui::Key::character, 'x'));
        }
        t->stack.handle(key_event(ui::Key::enter));
        pass();
        REQUIRE(t->shown() == "galaxy-map");
        CHECK(app::nothing_played(t->session) == !other);
    }
}

// Orders that change nothing in the game are the player's all the same.
TEST_CASE("a look at a save: an order that changes nothing counts (#1684, needs MOO2_LBX_DIR)",
          "[app][saves][kept][look][data]") {
    const Given given;
    const fs::path three = saved_game(given, 1);
    constexpr std::size_t kTaxRate = 0x31;
    const auto same = [](const app::Session& s) {
        const save::SaveFile& g = *s.save;
        const auto at = std::ranges::find_if(g.colonies, [&](const save::Colony& c) { return c.owner == s.viewer; });
        REQUIRE(at != g.colonies.end());
        sim::SetBuildQueue queue{.colony = static_cast<std::uint16_t>(at - g.colonies.begin())};
        std::ranges::copy(std::span{at->queue}.first(queue.items.size()), queue.items.begin());
        const auto star = g.planets.at(at->planet).star;
        return std::vector<decltype(sim::Command::order)>{sim::SetTaxRate{.percent = g.players[s.viewer].raw[kTaxRate]},
                                                          queue,
                                                          sim::NameStar{.star = star, .name = g.stars[star].name}};
    };
    std::size_t kinds = 1;
    int unchanged = 0;
    for (std::size_t n = 0; n < kinds; ++n) {
        // Given and saved once, so that the second time there is nothing left that it could change.
        for (const bool again : {false, true}) {
            const auto t = given.just_loaded(three);
            const auto orders = same(t->session);
            kinds = orders.size();
            const sim::Command command{.player = t->session.viewer, .order = orders[n]};
            INFO(sim::to_text(command) << (again ? ", again" : ""));
            REQUIRE(app::nothing_played(t->session));
            const auto before = save::serialize_save(*t->session.save, "before");
            if (!app::issue_command(t->session, command).ok()) {
                break;  // not possible in this game
            }
            const auto after = save::serialize_save(*t->session.save, "after");
            REQUIRE((before && after));
            unchanged += *before == *after ? 1 : 0;
            CHECK_FALSE(app::nothing_played(t->session));
            REQUIRE(app::save_to_slot(t->session, 3, "old").empty());
        }
    }
    CHECK(unchanged > 0);  // else this says nothing about them
}

// BUILD on a design the program has filled makes it the player's. Nothing in the game changes; the journal alone tells.
TEST_CASE("a look at a save: BUILD on an unchanged filled design counts and is kept (#1684, needs MOO2_LBX_DIR)",
          "[app][saves][kept][look][data]") {
    const Given given;
    const auto start = given.open(given.made([](save::SaveFile& g) {
        g.header.raw.at(save::kTacticalOffOffset) = 0;
        save::set_game_mode(g, save::GameMode::single);
        save::set_news_shown(g, 0);
    }));
    start->session.viewer = 0;
    start->session.origin = save::kOriginNewGame;  // begun in this program, so its designs are the program's
    REQUIRE(app::fill_free_designs(start->session).filled > 0);
    REQUIRE(app::save_to_slot(start->session, 3, "old").empty());
    const fs::path three = start->session.save_dir / "SAVE3.omsave";
    const auto free_slots = [](const app::Session& s) {
        const sim::DesignSlots slots = app::free_design_slots(s);
        return std::ranges::count(slots, true);
    };
    const auto t = given.just_loaded(three);
    const auto free = free_slots(t->session);
    REQUIRE(free > 0);
    int slot = 0;
    while (!app::free_design_slots(t->session)[static_cast<std::size_t>(slot)]) {
        ++slot;
    }
    REQUIRE(app::nothing_played(t->session));
    auto screen = app::open_ship_design_screen(t->session, slot);
    REQUIRE(screen);
    const auto before = save::serialize_save(*t->session.save, "before");
    REQUIRE((*screen)->handle(key_event(ui::Key::character, 'b')).kind == ui::Transition::Kind::pop);
    const auto after = save::serialize_save(*t->session.save, "after");
    REQUIRE((before && after));
    CHECK(*before == *after);
    CHECK_FALSE(app::nothing_played(t->session));
    CHECK(free_slots(t->session) == free - 1);
    // Left and loaded again it is still his.
    const fs::path ten = t->session.save_dir / "SAVE10.omsave";
    fs::remove(ten);
    CHECK(app::leave_program(t->options, t->session).kind == ui::Transition::Kind::quit);
    REQUIRE(fs::exists(ten));
    CHECK(free_slots(given.just_loaded(ten)->session) == free - 1);
}

// What nobody put into the table: every key and a grid of clicks on every main screen. Who gave no order, wrote no note
// and set no list has not played.
TEST_CASE("a look at a save: no key and no click counts as playing without an order (#1684, needs MOO2_LBX_DIR)",
          "[app][saves][kept][look][data]") {
    const Given given;
    const fs::path three = saved_game(given, 1);
    const std::vector<std::pair<std::string, std::function<void(Player&)>>> screens{
        {"map", [](Player&) {}},
        {"star box", [](Player& p) { p.click_star(); }},
        {"fleet panel", [](Player& p) { p.click_fleet(); }},
        {"colonies", [](Player& p) { p.letter('c'); }},
        {"planets", [](Player& p) { p.letter('p'); }},
        {"fleets", [](Player& p) { p.letter('f'); }},
        {"leaders", [](Player& p) { p.letter('l'); }},
        {"races", [](Player& p) { p.letter('r'); }},
        {"information", [](Player& p) { p.letter('i'); }},
        {"research", [](Player& p) { p.letter('s'); }},
        {"design", [](Player& p) { p.letter('d'); }},
        {"log", [](Player& p) { p.letter('m'); }},
        {"colony", [](Player& p) { p.open(app::open_colony_screen(p.session(), p.own_colony())); }},
        {"build", [](Player& p) { p.open(app::open_build_screen(p.session(), p.own_colony())); }}};
    std::vector<std::pair<std::string, std::vector<ui::InputEvent>>> probes;
    for (const char c : std::string{"abcdefghijklmnopqrstuvwxyz0123456789+-,./*"}) {
        for (const bool shift : {false, true}) {
            probes.push_back(
                {std::format("{}{}", shift ? "shift+" : "", c), {key_event(ui::Key::character, c, shift)}});
        }
    }
    for (const ui::Key k :
         {ui::Key::enter, ui::Key::space, ui::Key::tab, ui::Key::left, ui::Key::right, ui::Key::up, ui::Key::down,
          ui::Key::page_up, ui::Key::page_down, ui::Key::home, ui::Key::end, ui::Key::del, ui::Key::backspace}) {
        probes.push_back({std::format("key {}", static_cast<int>(k)), {key_event(k)}});
    }
    for (int y = 12; y < 480; y += 36) {
        for (int x = 16; x < 640; x += 48) {
            for (const auto button : {ui::MouseButton::left, ui::MouseButton::right}) {
                std::vector<ui::InputEvent> events;
                for (const Type type : {Type::mouse_move, Type::mouse_down, Type::mouse_up}) {
                    ui::InputEvent e;
                    e.type = type;
                    e.pos = {x, y};
                    e.button = button;
                    events.push_back(e);
                }
                probes.push_back(
                    {std::format("{} click {},{}", button == ui::MouseButton::left ? "left" : "right", x, y), events});
            }
        }
    }
    int looked = 0;
    int played = 0;
    std::string faults;
    for (const auto& [name, open] : screens) {
        std::unique_ptr<Player> p;
        std::string ordered;
        for (const auto& [what, events] : probes) {
            if (!p) {
                p = std::make_unique<Player>(given.just_loaded(three));
                open(*p);
            }
            const app::Session& s = p->session();
            const std::size_t journal = s.journal.size();
            const auto lists = app::make_sidecar(s, s.save.get());
            const unsigned curves = s.save->players[s.viewer].raw[kInfoByte] & 0xFU;
            for (const ui::InputEvent& e : events) {
                p->give(e);
            }
            p->run();
            const bool other_game = p->t->stack.finished() || !s.in_game || s.run.active || s.turn;
            const auto now = other_game ? lists : app::make_sidecar(s, s.save.get());
            const bool order =
                std::any_of(s.journal.begin() + static_cast<std::ptrdiff_t>(std::min(journal, s.journal.size())),
                            s.journal.end(), [](const std::string& line) {
                                if (line.find("build-screen ") != std::string::npos) {
                                    return false;  // what the build screen makes by itself when it opens (#1031)
                                }
                                const auto at = line.find("leaders ");  // a visit without a step
                                return at == std::string::npos || line.find(' ', at + 8) != std::string::npos;
                            });
            // Only the player's own orders, and each of them.
            if (order && !other_game && app::nothing_played(s)) {
                faults += std::format("{}, {}: the order '{}' counts as a look\n", name, what, s.journal.back());
            }
            const auto graphs = [](const app::Session& of) {
                return of.save->players[of.viewer].raw[kInfoByte] & 0xFU;
            };
            const bool plays = other_game || order || graphs(s) != curves || s.journal.size() < journal ||
                               now.map_notes != lists.map_notes || now.scouts != lists.scouts ||
                               now.build_waits != lists.build_waits || now.options != lists.options ||
                               now.message_log != lists.message_log;
            if (plays) {
                ++played;
                p.reset();
                continue;
            }
            ++looked;
            if (!app::nothing_played(s)) {
                faults += std::format("{}, {} (then {})\n", name, what, p->t->shown());
                p.reset();
                continue;
            }
            // Back to this screen when the step has led to another one.
            p->to_map();
            if (!app::nothing_played(s)) {
                faults += std::format("{}, closed after {}\n", name, what);
                p.reset();
                continue;
            }
            open(*p);
        }
        std::cout << "looks: " << name << ", " << looked << " looks, " << played << " orders so far" << std::endl;
    }
    INFO(looked << " looks, " << played << " orders\n" << faults);
    CHECK(faults.empty());
    CHECK(looked > 1000);
    CHECK(played > 10);  // the oracle sees orders, too
}

// Without the file NEW GAME does nothing, and without the other one there is no menu in the game: both are named
// instead of a main menu. A picture of the menu would be the same for both.
TEST_CASE("a named data folder without a needed file says so instead of the main menu (#1685, needs MOO2_LBX_DIR)",
          "[app][input-script][damage][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("named-folder", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    const auto picture = [&](const std::string& without) {
        const fs::path data = root / ("data-" + without);
        fs::create_directories(data);
        for (const auto& entry : fs::directory_iterator(content::from_utf8(dir))) {
            if (entry.is_regular_file() && entry.path().filename() != without &&
                !fs::exists(data / entry.path().filename())) {
                std::error_code ec;
                fs::create_hard_link(entry.path(), data / entry.path().filename(), ec);
                if (ec) {
                    fs::copy_file(entry.path(), data / entry.path().filename());
                }
            }
        }
        std::ofstream(data / "script.txt", std::ios::binary) << "at 9 key escape\n";
        app::Options o;
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.headless = true;
        o.mute = true;
        o.skip_intro = true;
        o.window_size = {640, 480};
        o.data_dir = content::to_utf8(data);
        o.input_script = content::to_utf8(data / "script.txt");
        o.snap_at = {{5, content::to_utf8(data / "seen.png")}};
        o.frames = 30;
        CHECK(app::run(o) == 0);
        std::ifstream in(data / "seen.png", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    // An import that was stopped, and a folder that has little more than the main menu.
    const auto stopped = [&] {
        const std::string name = "NEWGAME.LBX";
        std::ofstream(root / ("data-" + name) / content::kUnfinishedName) << "stopped";
        return picture(name);
    };
    const std::string menu = picture("");
    const std::string no_new_game = picture("NEWGAME.LBX");
    const std::string no_game_menu = picture("GAME.LBX");
    REQUIRE(menu.size() > 100);
    CHECK(no_new_game != menu);
    CHECK(no_game_menu != menu);
    CHECK(no_new_game != no_game_menu);  // each names its file
    CHECK(stopped() == no_new_game);
    std::error_code ec;
    fs::remove_all(root, ec);
}
