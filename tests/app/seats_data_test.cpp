// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: nobody at one computer sees another human's game in the Remake (#567, #569, #570, #571, #572); Classic
// goes the original's way. Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_HOTSEAT_BATTLE_SAVE a save of two
// humans (0 and 1) whose fleets stand at one star, human 1 is asked for a target. The other games are made from it.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kScreenTicks = 60;  // longer than every fade
constexpr render::Point kTurn{576, 455};
using Edit = std::function<void(save::SaveFile&)>;

// The running program without its window.
struct Table {
    app::Options options;
    app::Session session;
    ui::ScreenStack stack;

    [[nodiscard]] std::string shown() { return std::string{stack.top()->name()}; }
    [[nodiscard]] std::optional<std::uint16_t> here() const { return app::human_at_computer(session); }
    void click(render::Point at) {
        ui::InputEvent e;
        e.pos = at;
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
        for (int n = 0; n < kScreenTicks; ++n) {
            stack.tick();
        }
    }
    // The row of a human on the "next player" screen.
    void sit(std::uint16_t empire) {
        REQUIRE(shown() == "next-player");
        const std::vector<ui::SeatRow> rows = dynamic_cast<const ui::NextPlayerScreen&>(*stack.top()).rows();
        const auto row = std::ranges::find(rows, empire, &ui::SeatRow::empire);
        REQUIRE(row != rows.end());
        const auto top = (480 - 81 - 36 * static_cast<int>(rows.size()) - 38) / 2;
        click({250, top + 78 + 36 * static_cast<int>(row - rows.begin())});
        REQUIRE(here() == empire);
    }
    void end_turn() {
        // The windows that wait for him are read away first.
        for (int n = 0; n < 20 && shown() != "galaxy-map"; ++n) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            e.key = ui::Key::escape;
            stack.handle(e);
            for (int k = 0; k < kScreenTicks; ++k) {
                stack.tick();
            }
        }
        REQUIRE(shown() == "galaxy-map");
        click(kTurn);
    }
    [[nodiscard]] std::string line() {
        const auto* call = dynamic_cast<const ui::HandOverScreen*>(stack.top());
        return call != nullptr ? call->line() : std::string{};
    }
    // Whose game the replay shows from here; none = a box that refuses.
    [[nodiscard]] std::optional<int> replay() {
        const ui::Transition t = app::open_replay(session);
        REQUIRE(t.next);
        const auto* screen = dynamic_cast<const app::ReplayScreen*>(t.next.get());
        return screen != nullptr ? std::optional{screen->view()} : std::nullopt;
    }
};

// What the tests need; empty paths = skip.
struct Given {
    std::string dir = content::environment_variable("MOO2_LBX_DIR");
    std::string save = content::environment_variable("OPENMOO2_HOTSEAT_BATTLE_SAVE");
    fs::path folder = test::unique_root("seats", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    std::shared_ptr<const content::GameRules> rules;

    Given() {
        if (dir.empty() || save.empty()) {
            SKIP("MOO2_LBX_DIR or OPENMOO2_HOTSEAT_BATTLE_SAVE is not set");
        }
        auto read = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(read.has_value());
        rules = std::make_shared<const content::GameRules>(std::move(*read));
        fs::create_directories(folder);
    }
    // The game after `edit`, as a file.
    [[nodiscard]] fs::path made(const Edit& edit) const {
        auto game = save::read_save_file(content::from_utf8(save));
        REQUIRE(game.has_value());
        edit(*game);
        const fs::path file = folder / "made.GAM";
        REQUIRE(save::write_original_save_file(file, *game).has_value());
        return file;
    }
    [[nodiscard]] std::unique_ptr<Table> open(const fs::path& file, save::SidecarMode mode = save::SidecarMode::modern,
                                              Language language = Language::english) const {
        auto t = std::make_unique<Table>();
        t->options.data_dir = dir;
        t->options.load = content::to_utf8(file);
        t->session.rules = rules;
        t->session.game_mode = mode;
        t->session.program_mode = mode;
        t->session.language = language;
        t->session.language_chosen = true;
        t->session.save_dir = folder / "saves";
        if (mode == save::SidecarMode::modern) {
            t->session.comforts = ComfortFeatures{};
            t->session.comforts.turn_warning = false;
        }
        auto screen = app::open_galaxy_map(t->options, t->session);
        INFO((screen ? std::string{} : screen.error()));
        REQUIRE(screen.has_value());
        t->stack.push(std::move(*screen));
        for (int n = 0; n < kScreenTicks; ++n) {
            t->stack.tick();
        }
        return t;
    }
};

// Computer player 2 becomes a third human.
void third_human(save::SaveFile& game) {
    game.players[2].raw[save::kSeatControlOffset] = save::kHumanControl;
}
// The empire has no ships any more.
void take_ships(save::SaveFile& game, std::uint8_t empire) {
    constexpr std::size_t kMode = 0x64;
    for (save::Ship& s : game.ships) {
        if (s.owner == empire) {
            s.mode = save::kShipFreeMode;
            s.raw[kMode] = save::kShipFreeMode;
        }
    }
}
// The empire loses everything: its colonies belong to computer player 3, its ships are gone.
void take_all(save::SaveFile& game, std::uint8_t empire) {
    for (save::Colony& c : game.colonies) {
        if (c.used() && c.owner == empire) {
            c.owner = 3;
            c.raw[0] = 3;
        }
    }
    take_ships(game, empire);
    take_ships(game, 0);  // no battle: nobody is called for a question
}

// Writes the automatic save here and starts again with it: nobody sits there, nothing of a human is open.
void save_and_look(const Given& given, Table& t) {
    INFO("saved at " << t.shown());
    const std::string err = app::write_auto_save(t.session);
    INFO(err);
    REQUIRE(err.empty());
    const auto again = given.open(t.session.save_dir / "SAVE10.omsave");
    INFO("opens with " << again->shown());
    CHECK_FALSE(again->here().has_value());
    CHECK_FALSE(again->replay().has_value());
    const std::string shown = again->shown();
    CHECK((shown == "next-player" || shown == "hand-over" || shown == "battle-attacked" || shown == "combat-report"));
    CHECK(again->session.save->header.stardate_x10 == t.session.save->header.stardate_x10);
}

}  // namespace

TEST_CASE("hotseat: the Remake's replay shows only the game of the human who sits there (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    for (const int humans : {2, 3}) {
        INFO(humans << " humans");
        const auto t = given.open(given.made([humans](save::SaveFile& g) {
            if (humans == 3) {
                third_human(g);
            }
        }));
        REQUIRE(t->shown() == "next-player");
        CHECK_FALSE(t->here().has_value());
        CHECK_FALSE(t->replay().has_value());  // after loading
        for (const std::uint16_t human : std::array<std::uint16_t, 3>{1, 2, 0}) {
            if (human >= humans) {
                continue;
            }
            t->sit(human);
            CHECK(t->replay() == human);
            t->end_turn();
            if (human != 0) {
                CHECK_FALSE(t->here().has_value());
                CHECK_FALSE(t->replay().has_value());  // between two turns
            }
        }
        // Human 0 was the last. Chance decides which of the two is asked for a target; human 1 has to be called.
        const bool called = t->shown() == "hand-over";
        CHECK((called || humans == 3));
        if (called) {
            CHECK_FALSE(t->replay().has_value());
            t->click({320, 300});
        }
        REQUIRE(t->shown() == "battle-target");
        CHECK(t->here() == (called ? 1 : 0));
        CHECK(t->replay() == (called ? 1 : 0));  // his own, not that of the one who ended the turn
        if (humans == 3) {
            continue;  // the place clicked below fits the question to human 1
        }
        t->click({174, 352});
        REQUIRE(t->shown() == "battle-attacked");  // for everybody
        CHECK_FALSE(t->replay().has_value());
        t->click({320, 300});
        REQUIRE(t->shown() == "combat-report");
        CHECK_FALSE(t->replay().has_value());
        t->click({320, 300});
        CHECK(t->shown() == "next-player");
        CHECK_FALSE(t->replay().has_value());
    }
}

TEST_CASE(
    "hotseat: the Remake tells a human that his empire has fallen before the next one sees his game "
    "(needs MOO2_LBX_DIR)",
    "[app][hotseat][data]") {
    const Given given;
    for (const auto language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        for (const int humans : {2, 3}) {
            for (const bool fallen_last : {true, false}) {
                INFO(humans << " humans, the fallen one ends the turn " << (fallen_last ? "last" : "first")
                            << ", german " << german);
                const auto t = given.open(given.made([humans](save::SaveFile& g) {
                    take_all(g, 1);
                    if (humans == 3) {
                        third_human(g);
                    }
                }),
                                          save::SidecarMode::modern, language);
                if (humans == 3) {
                    t->sit(2);
                    t->end_turn();
                }
                for (const std::uint16_t human :
                     fallen_last ? std::vector<std::uint16_t>{0, 1} : std::vector<std::uint16_t>{1, 0}) {
                    t->sit(human);
                    t->end_turn();
                }
                REQUIRE(t->shown() == "hand-over");
                CHECK(t->line() == (german ? "Dein Reich ist untergegangen." : "Your empire has fallen."));
                CHECK_FALSE(t->here().has_value());
                CHECK_FALSE(t->replay().has_value());
                CHECK(t->session.pending_news.empty());
                save_and_look(given, *t);
                t->click({320, 300});
                if (humans == 3) {
                    REQUIRE(t->shown() == "next-player");
                    CHECK(dynamic_cast<const ui::NextPlayerScreen&>(*t->stack.top()).rows().size() == 2);
                    continue;
                }
                REQUIRE(t->shown() == "hand-over");
                CHECK(t->line() == (german ? "Du bist am Zug." : "It is your turn."));
                CHECK_FALSE(t->here().has_value());
                save_and_look(given, *t);
                t->click({320, 300});
                CHECK(t->here() == 0);
                CHECK(t->shown() != "hand-over");
                CHECK(save::game_mode(*t->session.save) == save::GameMode::single);
            }
        }
    }
}

TEST_CASE("hotseat: the Remake keeps Classic's way: one human left goes on at once (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    const auto t = given.open(given.made([](save::SaveFile& g) { take_all(g, 1); }), save::SidecarMode::classic);
    t->sit(0);
    t->session.shown_star = 5;
    t->session.fleet_filters.combat = false;
    t->end_turn();
    CHECK(t->session.shown_star == 5);  // one value for all, as in the original
    CHECK_FALSE(t->session.fleet_filters.combat);
    t->sit(1);
    CHECK(t->session.shown_star == 5);
    CHECK_FALSE(t->session.fleet_filters.combat);
    t->end_turn();
    CHECK(t->shown() != "hand-over");
    CHECK(t->shown() != "next-player");
    CHECK(t->session.viewer == 0);
    CHECK(save::game_mode(*t->session.save) == save::GameMode::single);
}

TEST_CASE(
    "hotseat: the Remake calls the human before the question of a loaded game in which all are done "
    "(needs MOO2_LBX_DIR)",
    "[app][hotseat][data]") {
    const Given given;
    for (const int humans : {2, 3}) {
        // Whoever ended the turn as the last: he is called too when it is he who is asked.
        for (const std::uint16_t last : std::array<std::uint16_t, 2>{0, 1}) {
            INFO(humans << " humans, the last one was " << last);
            const fs::path file = given.made([humans, last](save::SaveFile& g) {
                if (humans == 3) {
                    third_human(g);
                }
                for (int h = 0; h < humans; ++h) {
                    save::set_turn_done(g, static_cast<std::uint16_t>(h), true);
                }
                save::set_current_player(g, last);
            });
            const auto t = given.open(file);
            REQUIRE(t->shown() == "hand-over");
            CHECK_FALSE(t->here().has_value());
            CHECK_FALSE(t->replay().has_value());
            t->click({320, 300});
            REQUIRE(t->shown() == "battle-target");
            REQUIRE(t->here().has_value());
            CHECK(*t->here() <= 1);
            CHECK(t->replay() == static_cast<int>(*t->here()));
            const auto classic = given.open(file, save::SidecarMode::classic);
            CHECK(classic->shown() == "battle-target");  // nobody is called, as in the original
        }
    }
}

TEST_CASE("hotseat: the Remake keeps the star looked at last and the log's filter per human (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    for (const int humans : {2, 3}) {
        const auto t = given.open(given.made([humans](save::SaveFile& g) {
            if (humans == 3) {
                third_human(g);
            }
        }));
        t->sit(0);
        t->session.shown_star = 5;
        t->session.log_filter = 1;
        t->end_turn();
        CHECK(t->session.shown_star == -1);
        for (std::uint16_t human = 1; human < humans; ++human) {
            t->sit(human);
            CHECK(t->session.shown_star == -1);
            CHECK(t->session.log_filter == kAllEventKinds);
            t->session.shown_star = static_cast<std::int16_t>(6 + human);
            if (human + 1 < humans) {
                t->end_turn();
            }
        }
        REQUIRE(t->session.seats);
        CHECK(t->session.seats->views[0].shown_star == 5);
        CHECK(t->session.seats->views[0].log_filter == 1);
    }
}

TEST_CASE(
    "hotseat: the Remake's automatic save opens with nobody at the computer wherever it was written (needs "
    "MOO2_LBX_DIR)",
    "[app][hotseat][data]") {
    const Given given;
    const auto t = given.open(given.made([](save::SaveFile&) {}));
    save_and_look(given, *t);
    t->sit(0);
    save_and_look(given, *t);
    t->end_turn();
    save_and_look(given, *t);
    t->sit(1);
    save_and_look(given, *t);
    t->end_turn();
    // Human 1 ended the turn and is asked.
    REQUIRE(t->shown() == "battle-target");
    save_and_look(given, *t);
    t->click({174, 352});
    REQUIRE(t->shown() == "battle-attacked");
    save_and_look(given, *t);
    t->click({320, 300});
    REQUIRE(t->shown() == "combat-report");
    save_and_look(given, *t);
    t->click({320, 300});
    REQUIRE(t->shown() == "next-player");
    save_and_look(given, *t);
}

TEST_CASE("hotseat: who answers in a talk sits at the computer until the talk goes back (#596, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    for (const std::uint16_t asker : {std::uint16_t{0}, std::uint16_t{1}}) {
        const int other = asker == 0 ? 1 : 0;
        INFO("human " << asker << " asks");
        // At war: the asker proposes peace.
        const auto t = given.open(given.made([](save::SaveFile& game) {
            game.players[0].raw[0x627 + 1] = 5;
            game.players[1].raw[0x627 + 0] = 5;
        }));
        t->sit(asker);
        const auto press = [&t](ui::Key key, char c) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            e.key = key;
            e.character = c;
            t->stack.handle(e);
            for (int k = 0; k < kScreenTicks; ++k) {
                t->stack.tick();
            }
        };
        for (int n = 0; n < 6 && t->shown() != "galaxy-map"; ++n) {
            press(ui::Key::escape, '\0');
        }
        REQUIRE(t->shown() == "galaxy-map");
        const auto ask = [&] {
            t->click({70, 145});  // propose a treaty
            t->click({70, 187});  // peace
            REQUIRE(t->shown() == "human-answer");
            CHECK(t->here() == other);
            CHECK(t->replay() == other);
        };
        const auto open_talk = [&] {
            t->click({421, 447});  // RACES
            CHECK(t->shown() == "races");
            t->click({378, 432});  // AUDIENCE
            t->click({60, 93});    // the first portrait: the other human
            REQUIRE(t->shown() == "audience");
            for (int k = 0; k < 400; ++k) {  // the entrance and the greeting
                t->stack.tick();
            }
            CHECK(t->here() == asker);
        };
        open_talk();
        ask();
        t->click({70, 166});  // he refuses: the talk goes back
        REQUIRE(t->shown() == "audience");
        CHECK(t->here() == asker);
        CHECK(t->replay() == asker);
        ask();
        t->stack.reset(nullptr);  // broken off: every screen closes
        CHECK(t->here() == asker);
    }
}
