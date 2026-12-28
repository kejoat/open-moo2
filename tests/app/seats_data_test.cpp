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

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/replay_screen.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/diplomacy.hpp"
#include "openmoo2/ui/audience_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/human_answer_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "seat_table.hpp"

using namespace openmoo2;
using namespace seat_test;

namespace {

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

// A demand between two people: the Remake offers to accept or to reject, Classic keeps its third line (#2040).
TEST_CASE("hotseat: who answers in a talk gets two answers to a demand (#2040, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    struct Case {
        save::SidecarMode mode;
        Language language;
        bool accept;
    };
    for (const Case c : {Case{save::SidecarMode::modern, Language::english, true},
                         Case{save::SidecarMode::modern, Language::german, false},
                         Case{save::SidecarMode::classic, Language::english, false}}) {
        CAPTURE(c.mode == save::SidecarMode::classic, c.language == Language::german, c.accept);
        const Edit at_peace = [](save::SaveFile& game) {
            game.players[0].raw[sim::dip::kTreaty + 1] = 0;
            game.players[1].raw[sim::dip::kTreaty + 0] = 0;
            for (std::size_t n = 0; n < 2; ++n) {  // no tribute runs either way
                game.players[0].raw[sim::dip::kTribute + 2 + n] = 0;
                game.players[1].raw[sim::dip::kTribute + n] = 0;
            }
        };
        const auto t = given.open(given.made(at_peace), c.mode, c.language);
        t->sit(0);
        const auto press = [&t](ui::Key which) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            e.key = which;
            t->stack.handle(e);
            for (int k = 0; k < kScreenTicks; ++k) {
                t->stack.tick();
            }
        };
        for (int n = 0; n < 6 && t->shown() != "galaxy-map"; ++n) {
            press(ui::Key::escape);
        }
        REQUIRE(t->shown() == "galaxy-map");
        t->click({421, 447});  // RACES
        t->click({378, 432});  // AUDIENCE
        t->click({60, 93});    // the first portrait: the other human
        REQUIRE(t->shown() == "audience");
        for (int k = 0; k < 400; ++k) {  // the entrance and the greeting
            t->stack.tick();
        }
        t->click({70, 188});  // demand
        t->click({70, 209});  // a tribute of 5%
        REQUIRE(t->shown() == "human-answer");
        const auto* answer = dynamic_cast<const ui::HumanAnswerScreen*>(t->stack.top());
        REQUIRE(answer != nullptr);
        CHECK(answer->mark_fields().places.size() == (c.mode == save::SidecarMode::classic ? 3U : 2U));
        if (c.accept) {
            t->click({70, 146});
        } else {
            press(ui::Key::down);
            press(ui::Key::enter);
        }
        REQUIRE(t->shown() == "audience");
        const auto tribute = [&t] {
            const auto state = save::to_turn_state(*t->session.save, "test");
            REQUIRE(state.has_value());
            return static_cast<int>(state->players.i16_of(1, sim::dip::kTribute, 0));
        };
        CHECK((tribute() > 0) == c.accept);
        const int after = tribute();
        t->click({70, 146});  // a second click sends nothing again
        CHECK(tribute() == after);
    }
}

// The lists come from the screen the player sees, not from the routine alone: once they were made without the switches
// of the game.
TEST_CASE("hotseat: the lists of a talk hold what a computer player has no use for, with the bug fix (#869)",
          "[app][hotseat][data]") {
    constexpr std::size_t kTechs = 0x117, kTechCount = 204;
    constexpr std::uint8_t kKnown = 3, kCanLearn = 1;
    const Given given;
    const auto listed = [&given](const std::vector<std::string>& options) {
        const auto t = given.open(given.made([](save::SaveFile& game) {
            for (std::size_t k = 1; k < kTechCount; ++k) {  // the other human knows every second technology
                game.players[0].raw[kTechs + k] = kKnown;
                game.players[1].raw[kTechs + k] = k % 2 == 0 ? kKnown : kCanLearn;
            }
        }));
        if (!t->session.sidecar) {
            t->session.sidecar.emplace();
        }
        t->session.sidecar->options = options;
        t->sit(0);
        auto scene = app::open_audience_screen(t->session, 1);
        INFO((scene ? std::string{} : scene.error()));
        REQUIRE(scene);
        const auto* audience = dynamic_cast<const ui::AudienceScreen*>(scene->get());
        REQUIRE(audience != nullptr);
        return audience->view().offers.gift_techs;
    };
    const auto before = listed({});
    const auto now = listed({"fix.diplomacy.human_exchange_list"});
    REQUIRE_FALSE(before.empty());
    REQUIRE(now.size() > before.size());
    CHECK(std::equal(before.begin(), before.end(), now.begin()));
}

TEST_CASE("hotseat: the Remake's replay draws the fleets of the one who watches (needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    // Human 0 has no ships, so it knows the fleets of no other colour, and it ends every turn last (#1949).
    const auto t = given.open(given.made([](save::SaveFile& g) {
        third_human(g);
        take_ships(g, 0);
    }));
    for (int round = 0; round < 2; ++round) {
        for (const std::uint16_t human : std::array<std::uint16_t, 3>{1, 2, 0}) {
            t->sit(human);
            // The windows that wait are read away here: a leader who offers service does not go by Escape.
            for (int n = 0; n < 40 && t->shown() != "galaxy-map"; ++n) {
                if (t->shown() == "picks-again") {
                    t->click({540, 460});  // it takes nothing
                    continue;
                }
                const bool offer = t->shown() == "leader-offer";
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::key_down;
                e.key = offer ? ui::Key::character : ui::Key::escape;
                e.character = offer ? 'r' : 0;
                t->stack.handle(e);
                if (offer) {
                    e.key = ui::Key::enter;  // he is not hired
                    t->stack.handle(e);
                }
                for (int k = 0; k < kScreenTicks; ++k) {
                    t->stack.tick();
                }
            }
            t->end_turn();
        }
    }
    t->sit(1);
    const ui::Transition opened = app::open_replay(t->session);
    auto* replay = dynamic_cast<app::ReplayScreen*>(opened.next.get());
    REQUIRE(replay != nullptr);
    REQUIRE(replay->player().turns() == 3);

    const auto map = [replay] {
        auto* found = dynamic_cast<ui::GalaxyMapScreen*>(replay->map());
        REQUIRE(found != nullptr);
        return found;
    };
    const auto drawn = [&map] {
        CHECK_FALSE(map()->lacks_icons(map()->view()));
        CHECK(std::ranges::any_of(map()->view().fleets,
                                  [&map](const sim::FleetSight& f) { return f.owner == map()->view().viewer; }));
    };
    ui::Surface surface;
    drawn();
    replay->draw(surface);
    const auto before = map()->view().values;
    REQUIRE(before.has_value());

    // Two turns are a way of several ticks: meanwhile the panel tells nothing of whoever ended the turn on it.
    replay->press(app::ReplayButton::forward_ten);
    for (int n = 0; n < 200 && replay->player().turn() < 2; ++n) {
        replay->draw(surface);
        CHECK(map()->view().values == before);
        replay->tick();
    }
    REQUIRE(replay->player().turn() == 2);
    CHECK(replay->player().problem().empty());
    drawn();

    // Another size of the window on the way builds the map anew: the panel has the watched person's figures, not none.
    replay->press(app::ReplayButton::back_ten);
    REQUIRE(replay->player().turn() == 0);
    replay->press(app::ReplayButton::forward_ten);
    REQUIRE(replay->player().turn() < 2);
    replay->set_canvas({800, 480});
    replay->draw(surface);
    const auto& values = map()->view().values;
    REQUIRE(values.has_value());
    CHECK(values->command_used > 0);  // human 1 has ships, human 0, who ended that turn, none
}

TEST_CASE(
    "hotseat: the Remake's replay that begins inside a turn shows no order of another human "
    "(needs MOO2_LBX_DIR)",
    "[app][hotseat][data]") {
    const Given given;
    const auto t = given.open(given.made([](save::SaveFile&) {}));
    const auto ships_of_one = [&t] {
        const auto view = app::session_galaxy_view(t->session);
        REQUIRE(view.has_value());
        int n = 0;
        for (const sim::FleetSight& f : view->fleets) {
            n += f.owner == 1 ? f.ships : 0;
        }
        return n;
    };
    t->sit(1);
    std::optional<std::uint16_t> slot;
    for (std::size_t i = 0; i < t->session.save->ships.size() && !slot; ++i) {
        const save::Ship& ship = t->session.save->ships[i];
        if (ship.owner == 1 && ship.mode == 0) {
            slot = static_cast<std::uint16_t>(i);
        }
    }
    REQUIRE(slot.has_value());
    const auto scrapped = app::issue_command(t->session, {.player = 1, .order = sim::ScrapShips{.ships = {*slot}}});
    INFO(scrapped.message);
    REQUIRE(scrapped.ok());
    t->end_turn();
    t->sit(0);
    const int shown = ships_of_one();
    REQUIRE(shown > 0);
    t->session.replay.reset();  // as with the switch off so far: the recording begins now, inside the turn

    const ui::Transition opened = app::open_replay(t->session);
    auto* replay = dynamic_cast<app::ReplayScreen*>(opened.next.get());
    REQUIRE(replay != nullptr);
    const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(replay->map());
    REQUIRE(map != nullptr);
    int in_replay = 0;
    for (const sim::FleetSight& f : map->view().fleets) {
        in_replay += f.owner == 1 ? f.ships : 0;
    }
    CHECK(in_replay == shown);
}
