// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated (#606): behind every window a turn opens stands the map of the human it speaks to, and nobody's map behind
// a window for everybody. Two humans, both orders of ending the turn, the list of docs/design/battle-save.md. Whose map
// it is tells the picture: the money of the two humans differs. Also the message logs of the humans (#598), the word to
// a fallen one in a save (#599) and sitting down without a file (#602). Runs when MOO2_LBX_DIR names the data folder
// and OPENMOO2_HOTSEAT_BATTLE_SAVE the save of seat_table.hpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/last_save.hpp"
#include "openmoo2/app/open_windows.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/scouts.hpp"
#include "openmoo2/app/turn_record.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "seat_table.hpp"

using namespace openmoo2;
using namespace seat_test;

namespace {

constexpr std::size_t kTaxRate = 0x31;  // percent
constexpr std::size_t kMoney = 0x32, kTreaty = 0x627, kMessageTo = 0x657;
constexpr std::size_t kTacticalOff = 0x106;  // in the file: 1 = battles are computed
constexpr std::uint8_t kWar = 5;
constexpr int kEverybody = -1;

// The digits of the money on the map's right panel.
using Strip = std::vector<std::uint8_t>;
Strip strip_of(const render::Framebuffer8& picture) {
    Strip out;
    for (int y = 94; y < 106; ++y) {
        for (int x = 548; x < 606; ++x) {
            out.push_back(picture.pixels()[static_cast<std::size_t>(y * picture.width() + x)]);
        }
    }
    return out;
}
Strip strip_of(Table& t) {
    ui::Surface surface;
    t.stack.draw(surface);
    REQUIRE(surface.pixels().width() == 640);
    return strip_of(surface.pixels());
}

void press(Table& t, ui::Key key, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = key;
    e.character = c;
    t.stack.handle(e);
    for (int k = 0; k < kScreenTicks; ++k) {
        t.stack.tick();
    }
}

// The star with this name of a colony of `empire`; the first one.
std::uint16_t star_of(const save::SaveFile& g, std::uint8_t empire, std::size_t which = 0) {
    std::vector<std::uint16_t> stars;
    for (const save::Colony& c : g.colonies) {
        if (c.used() && c.owner == empire) {
            stars.push_back(g.planets[c.planet].star);
        }
    }
    REQUIRE(which < stars.size());
    return stars[which];
}
void put_ship(save::SaveFile& g, save::Ship& s, std::uint16_t star, std::uint8_t owner) {
    const auto word = [&s](std::size_t at, std::uint16_t v) {
        s.raw[at] = static_cast<std::uint8_t>(v & 0xFF);
        s.raw[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    s.owner = s.raw[0x63] = s.raw[0x5D] = owner;
    s.mode = s.raw[0x64] = 0;
    s.star_or_trip = star;
    word(0x65, star);
    s.x = g.stars[star].x;
    s.y = g.stars[star].y;
    word(0x67, s.x);
    word(0x69, s.y);
    s.trip_turns = s.raw[0x6C] = 0;
    s.trip_turns_left = s.raw[0x6D] = 0;
}
// `count` copies of ship `like` in free slots.
void add_ships(save::SaveFile& g, std::size_t like, std::uint16_t star, std::uint8_t owner, int count) {
    const save::Ship model = g.ships[like];
    for (std::size_t i = 0; i < g.ships.size() && count > 0; ++i) {
        if (i >= g.ship_count || !g.ships[i].used()) {
            g.ship_count = std::max(g.ship_count, static_cast<std::uint16_t>(i + 1));
            g.ships[i] = model;
            g.ships[i].raw[0x74] = g.ships[i].raw[0x75] = 0xFF;  // no officer
            put_ship(g, g.ships[i], star, owner);
            --count;
        }
    }
    REQUIRE(count == 0);
}
void war(save::SaveFile& g, std::size_t a, std::size_t b) {
    g.players[a].raw[kTreaty + b] = g.players[b].raw[kTreaty + a] = kWar;
}
// The ship reaches the star at the end of this turn.
void arrive(save::Ship& s, std::uint16_t star) {
    const std::uint16_t trip = 500 + star;
    s.mode = s.raw[0x64] = 1;
    s.star_or_trip = trip;
    s.raw[0x65] = static_cast<std::uint8_t>(trip & 0xFF);
    s.raw[0x66] = static_cast<std::uint8_t>(trip >> 8);
    s.trip_turns = s.raw[0x6C] = 2;
    s.trip_turns_left = s.raw[0x6D] = 1;
}
// Both humans have another sum, and no fleet of theirs stands anywhere.
void prepare(save::SaveFile& g) {
    take_ships(g, 0);
    take_ships(g, 1);
    for (const auto& [who, sum] : {std::pair{0, 1805}, std::pair{1, 432}}) {
        g.players[static_cast<std::size_t>(who)].raw[kMoney] = static_cast<std::uint8_t>(sum & 0xFF);
        g.players[static_cast<std::size_t>(who)].raw[kMoney + 1] = static_cast<std::uint8_t>(sum >> 8);
    }
}
constexpr std::size_t kWarship = 10, kTransport = 39, kUnarmed = 59;  // human 1's in the save
// A fleet of `human` that beats the guardian in this turn.
void beat_guardian(save::SaveFile& g, std::uint8_t human) {
    const auto guardian = static_cast<std::uint8_t>(sim::layout_for_slots(8).code(sim::SpecialOwner::guardian));
    const auto at = std::ranges::find(g.ships, guardian, &save::Ship::owner);
    REQUIRE(at != g.ships.end());
    // Easy to beat: no shield, computer, armour, devices and weapons.
    std::fill(at->raw.begin() + 0x14, at->raw.begin() + 0x5C, std::uint8_t{0});
    const std::uint16_t star = at->star_or_trip;
    add_ships(g, kWarship, star, human, 90);
    for (save::Ship& s : g.ships) {
        if (s.used() && s.owner == human) {
            arrive(s, star);  // who arrives attacks
        }
    }
}

// What stands behind a window.
enum class Behind : std::uint8_t { map, console, own_picture };
struct Window {
    Behind behind = Behind::map;
    bool everybody = false;
};
// The windows of a running turn. Those that fill the screen have no map behind them.
const std::map<std::string, Window>& windows() {
    static const std::map<std::string, Window> kWindows{
        {"battle-target", {Behind::map, false}},        {"colony-popup", {Behind::map, false}},
        {"monster-demand", {Behind::map, false}},       {"notice-box", {Behind::map, false}},
        {"confirm-box", {Behind::map, false}},          {"hand-over", {Behind::console, true}},
        {"audience", {Behind::own_picture, false}},     {"battle-attacked", {Behind::console, true}},
        {"combat-report", {Behind::console, true}},     {"bombing-report", {Behind::console, true}},
        {"ground-combat", {Behind::own_picture, true}}, {"tactical", {Behind::own_picture, false}},
        {"event-clip", {Behind::own_picture, false}},   {"science", {Behind::own_picture, false}}};
    return kWindows;
}

// Clicks through the box of whom to attack until something is chosen: planets first, then the fleets below them.
// Notices about what cannot be attacked are clicked away.
void choose_target(Table& t) {
    const ui::Screen* box = t.stack.top();
    for (int y = 160; y <= 356; y += 12) {
        for (int x = 170; x <= (y > 330 ? 390 : 470); x += 12) {
            t.click({x, y});
            if (t.shown() == "notice-box") {
                press(t, ui::Key::escape);
            }
            if (t.stack.top() != box) {
                return;
            }
        }
    }
    FAIL_CHECK("nothing can be attacked");
    t.click({440, 352});  // no attack
}

// Presses button `place` of the popup about a beaten colony, counted from the bottom.
void press_button(Table& t, std::size_t place) {
    const std::vector<ui::HeldButton> buttons = t.stack.top()->held_buttons();
    REQUIRE(place < buttons.size());
    const render::Rect& r = buttons[place].field;
    t.click({r.x + r.w / 2, r.y + r.h / 2});
}

enum class Siege : std::uint8_t { leave, bomb, invade };
// A turn of both humans, played to the choice of the next player.
struct Walk {
    std::vector<std::string> seen{};   // "window:human", -1 = everybody
    std::vector<std::string> calls{};  // the lines of the console
};
Walk walk(const Given& given, const Edit& edit, int asked, const std::array<std::uint16_t, 2>& order, Siege siege) {
    const auto t = given.open(given.made([&edit](save::SaveFile& g) {
        prepare(g);
        edit(g);
    }));
    audio::NullSink silent;
    t->session.audio_sink = &silent;  // the films need one
    std::array<Strip, 2> own;
    for (const std::uint16_t human : order) {
        t->sit(human);
        for (int n = 0; n < 20 && t->shown() != "galaxy-map"; ++n) {
            press(*t, ui::Key::escape);
        }
        REQUIRE(t->shown() == "galaxy-map");
        own.at(human) = strip_of(*t);
        t->click(kTurn);
    }
    REQUIRE(own[0] != own[1]);
    ui::Surface empty;
    app::hand_over_screen(t->session, -1)->draw(empty);
    const Strip console = strip_of(empty.pixels());
    Walk out;
    for (int n = 0; n < 60 && t->shown() != "next-player" && t->shown() != "galaxy-map"; ++n) {
        const std::string name = t->shown();
        const auto here = t->here();
        const int human = here ? static_cast<int>(*here) : kEverybody;
        INFO("window " << n << " " << name << " for " << human);
        out.seen.push_back(name + ":" + std::to_string(human));
        if (name == "hand-over") {
            out.calls.push_back(t->line());
        }
        const auto known = windows().find(name);
        if (known == windows().end()) {
            FAIL_CHECK("a window that is not in the list: " << name);
            break;
        }
        const Window& w = known->second;
        CHECK(here.has_value() != w.everybody);
        if (here && asked >= 0) {
            CHECK(human == asked);
        }
        if (w.behind == Behind::map) {
            CHECK(t->session.viewer == here);
            CHECK(strip_of(*t) == own.at(here.value_or(0)));
        } else if (w.behind == Behind::console) {
            CHECK(strip_of(*t) == console);
        }
        if (name == "battle-target") {
            choose_target(*t);
        } else if (name == "confirm-box") {
            press(*t, ui::Key::character, 'y');
        } else if (name == "colony-popup" && siege != Siege::leave) {
            const auto count = std::ranges::count(out.seen, out.seen.back());
            const std::size_t places = t->stack.top()->held_buttons().size() - 1;  // the last one is the whole screen
            if (siege == Siege::invade) {
                press_button(*t, places - 1);
            } else if (count == 1) {
                press_button(*t, 1);  // the first bomb falls
            } else {
                for (int k = 0; k < 6000; ++k) {
                    t->stack.tick();
                }
                press(*t, ui::Key::escape);
            }
        } else if (name == "colony-popup") {
            press(*t, ui::Key::escape);
        } else if (name == "monster-demand") {
            press(*t, ui::Key::escape);  // no money for it
        } else if (name == "tactical") {
            press(*t, ui::Key::character, 'z');  // AUTO
            for (int k = 0; k < 40000 && (t->shown() == name || t->shown() == "turn-battles"); ++k) {
                t->stack.tick();
            }
        } else {
            t->click({320, 300});
        }
        for (int k = 0; k < 3000 && t->shown() == name && name == "ground-combat"; ++k) {
            t->stack.tick();
        }
        for (int k = 0; k < 20 && t->shown() == name && name == "science"; ++k) {  // a click for each technology
            t->click({320, 300});
            for (int tick = 0; tick < 60 && t->shown() == name; ++tick) {
                t->stack.tick();
            }
        }
    }
    CHECK((t->shown() == "next-player" || t->shown() == "galaxy-map"));
    return out;
}
std::string joined(const std::vector<std::string>& words) {
    std::string out;
    for (const std::string& w : words) {
        out += w + " ";
    }
    return out;
}
constexpr std::array<std::array<std::uint16_t, 2>, 2> kOrders{{{0, 1}, {1, 0}}};

}  // namespace

TEST_CASE("hotseat: the Remake shows the map of the human a window of the turn speaks to (#606, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    const auto lay = sim::layout_for_slots(8);
    std::set<std::string> all;
    struct Scene {
        std::string name{};
        int asked = -1;  // the only human a window may speak to; -1 = both
        Edit edit{};
        Siege siege = Siege::leave;
        std::string last_call{};  // what the console says when this human did not end the turn last
    };
    std::vector<Scene> scenes;
    const std::string decide = "A battle needs your decision.";
    const std::string news = "There is news of a battle for you.";
    for (const std::uint8_t human : {std::uint8_t{0}, std::uint8_t{1}}) {
        const std::uint8_t other = human == 0 ? 1 : 0;
        const std::string who = " of human " + std::to_string(human);
        const auto siege = [human, other](save::SaveFile& g) {
            war(g, 0, 1);
            const std::uint16_t star = star_of(g, other);
            add_ships(g, kWarship, star, human, 6);
            add_ships(g, kTransport, star, human, 12);
        };
        scenes.push_back({"siege" + who, human, siege, Siege::leave, decide});
        scenes.push_back({"bombing" + who, human, siege, Siege::bomb, decide});
        scenes.push_back({"invasion" + who, human, siege, Siege::invade, decide});
        scenes.push_back({"battle by hand" + who, human,
                          [human](save::SaveFile& g) {
                              war(g, human, 2);
                              g.header.raw[kTacticalOff] = 0;
                              add_ships(g, kWarship, star_of(g, 2), human, 6);
                          },
                          Siege::leave, decide});
        scenes.push_back({"attack by a computer player" + who,
                          -1,
                          [human](save::SaveFile& g) {
                              war(g, human, 3);
                              add_ships(g, 4, star_of(g, human), 3, 12);
                          },
                          Siege::leave,
                          {}});
        // Against each of them: with fix.ai.secret_attacks a plan notes whom it is against (#985).
        scenes.push_back({"planned attack by a computer player" + who,
                          -1,
                          [human](save::SaveFile& g) {
                              constexpr std::size_t kPlan = 0x7C7, kReason = 0x7C9, kAgainst = 0x7CA, kTimer = 0x816;
                              constexpr std::uint8_t kReasonTooStrong = 0x70;
                              auto& attacker = g.players[3];
                              for (std::size_t p = 0; p < 8; ++p) {  // a plan is dropped in a war
                                  attacker.raw[kTreaty + p] = g.players[p].raw[kTreaty + 3] = 0;
                              }
                              take_ships(g, 3);
                              const std::uint16_t star = star_of(g, human);
                              const auto planet = std::ranges::find_if(g.colonies, [&](const save::Colony& c) {
                                  return c.used() && c.owner == human && g.planets[c.planet].star == star;
                              });
                              REQUIRE(planet != g.colonies.end());
                              attacker.raw[kPlan] = static_cast<std::uint8_t>(planet->planet & 0xFF);
                              attacker.raw[kPlan + 1] = static_cast<std::uint8_t>(planet->planet >> 8);
                              attacker.raw[kReason] = kReasonTooStrong;
                              attacker.raw[kAgainst] = human;
                              attacker.raw[kTimer] = 20;  // turns until the plan is dropped
                              add_ships(g, 4, star, 3, 12);
                              for (save::Ship& s : g.ships) {
                                  if (s.used() && s.owner == 3) {
                                      arrive(s, star);
                                  }
                              }
                          },
                          Siege::leave,
                          {}});
        scenes.push_back({"lost unarmed ships" + who, -1,
                          [human, other](save::SaveFile& g) {
                              war(g, 0, 1);
                              constexpr std::uint16_t kNobodysStar = 8;
                              add_ships(g, kWarship, kNobodysStar, other, 1);
                              add_ships(g, kUnarmed, kNobodysStar, human, 1);
                          },
                          Siege::leave, news});
        scenes.push_back({"monster" + who, human,
                          [human, lay](save::SaveFile& g) {
                              const std::uint16_t star = star_of(g, human);
                              const auto monster = static_cast<std::uint8_t>(lay.code(sim::SpecialOwner::monster_3));
                              add_ships(g, kWarship, star, monster, 1);
                              const auto at = std::ranges::find_if(
                                  g.ships, [monster](const save::Ship& s) { return s.used() && s.owner == monster; });
                              REQUIRE(at != g.ships.end());
                              arrive(*at, star);
                          },
                          Siege::leave, decide});
        scenes.push_back(
            {"guardian" + who, human, [human](save::SaveFile& g) { beat_guardian(g, human); }, Siege::leave, news});
    }
    for (const Scene& scene : scenes) {
        for (const auto& order : kOrders) {
            INFO(scene.name << ", human " << order[1] << " ends the turn last");
            const Walk w = walk(given, scene.edit, scene.asked, order, scene.siege);
            INFO(scene.name << " / " << order[1] << ": " << joined(w.seen) << "| " << joined(w.calls));
            for (const std::string& s : w.seen) {
                all.insert(s.substr(0, s.find(':')));
            }
            if (scene.name.starts_with("planned attack")) {  // the ruler speaks to the one who is attacked
                CHECK(std::ranges::find(w.seen, std::string("audience:") + scene.name.back()) != w.seen.end());
            }
            if (scene.asked >= 0) {
                CHECK(w.calls == (scene.asked == order[1] ? std::vector<std::string>{}
                                                          : std::vector<std::string>{scene.last_call}));
            } else if (!scene.last_call.empty()) {
                REQUIRE_FALSE(w.calls.empty());
                CHECK(w.calls.back() == scene.last_call);
            }
        }
    }
    for (const auto& [name, window] : windows()) {
        INFO(name);
        CHECK(all.contains(name));
    }
}

// The film of the beaten guardian is missing: its box with the finds still comes, and the winner alone reads afterwards
// which file was needed.
TEST_CASE("hotseat: a window left out inside a turn is told to its own human only (#1612, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    const fs::path data = given.folder / "no-film";
    fs::create_directories(data);
    for (const auto& file : fs::directory_iterator(content::from_utf8(given.dir))) {
        const std::string name = content::to_upper_ascii(content::to_utf8(file.path().filename()));
        if (file.is_regular_file() && name.ends_with(".LBX") && !name.starts_with("STREAM") && name != "ORIONFIN.LBX") {
            fs::copy_file(file.path(), data / name);
        }
    }
    for (const std::uint16_t human : {std::uint16_t{0}, std::uint16_t{1}}) {
        INFO("human " << human << " beats the guardian");
        const auto t = given.open(given.made([human](save::SaveFile& g) {
            prepare(g);
            beat_guardian(g, static_cast<std::uint8_t>(human));
        }),
                                  save::SidecarMode::modern, Language::english, data);
        REQUIRE(t);
        audio::NullSink silent;
        t->session.audio_sink = &silent;
        for (const std::uint16_t who : {std::uint16_t{0}, std::uint16_t{1}}) {
            t->sit(who);
            t->end_turn();
        }
        bool box = false;
        for (int n = 0; n < 60 && t->shown() != "next-player"; ++n) {
            INFO("window " << n << " " << t->shown());
            CHECK(t->shown() != "event-clip");
            box = box || (t->shown() == "notice-box" && t->here() == human);
            t->shown() == "battle-target" ? choose_target(*t) : t->click({320, 300});
        }
        REQUIRE(t->shown() == "next-player");
        CHECK(box);
        for (const std::uint16_t who : {std::uint16_t{0}, std::uint16_t{1}}) {
            const auto own = std::ranges::find(t->session.loaded_windows, who, &app::WaitingWindows::empire);
            const auto told = own == t->session.loaded_windows.end()
                                  ? 0
                                  : std::ranges::count_if(own->reports, [](const std::string& r) {
                                        return r.find("ORIONFIN.LBX") != std::string::npos;
                                    });
            CHECK(told == (who == human ? 1 : 0));
        }
        CHECK(t->session.pending_reports.empty());
    }
}

TEST_CASE("hotseat: the Remake calls the one who decides after a battle of two humans (#1169, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    const auto t = given.open(given.made([](save::SaveFile& g) {
        prepare(g);
        war(g, 0, 1);
        g.header.raw[kTacticalOff] = 0;
        const std::uint16_t star = star_of(g, 0);
        add_ships(g, kWarship, star, 0, 1);
        add_ships(g, kWarship, star, 1, 14);
        add_ships(g, kTransport, star, 1, 6);
    }));
    for (const std::uint16_t human : {std::uint16_t{0}, std::uint16_t{1}}) {
        t->sit(human);
        t->end_turn();
    }
    bool fought = false;
    for (int n = 0; n < 60 && t->shown() != "colony-popup" && !(fought && t->shown() == "hand-over"); ++n) {
        const std::string name = t->shown();
        INFO("window " << n << " " << name);
        if (name == "battle-target") {
            choose_target(*t);
        } else if (name == "tactical") {
            fought = true;
            CHECK_FALSE(t->here().has_value());
            press(*t, ui::Key::character, 'z');  // AUTO of the side whose ship waits
            for (int k = 0; k < 2000 && t->shown() == name; ++k) {
                t->stack.tick();
            }
        } else {
            t->click({320, 300});
        }
    }
    REQUIRE(fought);
    // Human 1 ended the turn, but human 0 has led his ships at the same computer: the map of human 1 is not for him.
    REQUIRE(t->shown() == "hand-over");
    t->click({320, 300});
    CHECK(t->shown() == "colony-popup");
    CHECK(t->here() == 1);
}

namespace {

// The lines of the turn just ended in a log, without their places.
std::vector<std::string> lines_of_turn(const app::Session& session, const MessageLog& log) {
    std::vector<std::string> out;
    const int turn = session.save->header.stardate_x10 - 35000;
    for (const TurnEvent& e : log.events()) {
        if (e.turn == turn) {
            out.push_back(e.text);
        }
    }
    std::ranges::sort(out);
    return out;
}
bool each_once(const std::vector<std::string>& lines) {
    return std::ranges::adjacent_find(lines) == lines.end();
}
// Clicks the console away.
void answer_calls(Table& t) {
    for (int n = 0; n < 10 && t.shown() == "hand-over"; ++n) {
        t.click({320, 300});
    }
}
// Humans 0 .. humans - 1 play; those in `gone` have lost everything.
fs::path fallen_game(const Given& given, int humans, const std::vector<std::uint8_t>& gone) {
    return given.made([&](save::SaveFile& g) {
        if (humans == 3) {
            third_human(g);
        }
        for (const std::uint8_t who : gone) {
            take_all(g, who);
        }
        g.players[0].raw[kMessageTo] = 0;
        g.players[4].raw[kMessageTo] = 1;  // computer player 4 has something to say to human 0
    });
}
// Every human ends his turn, in this order.
void end_turns(Table& t, const std::vector<std::uint16_t>& order) {
    for (const std::uint16_t human : order) {
        t.sit(human);
        t.end_turn();
    }
}

}  // namespace

TEST_CASE("hotseat: the Remake writes every line of a turn once, into the log it belongs to (#598, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    for (const int humans : {2, 3}) {
        std::vector<std::vector<std::uint16_t>> orders{{0, 1}, {1, 0}};
        if (humans == 3) {
            orders = {{0, 2, 1}, {1, 2, 0}, {0, 1, 2}};
        }
        std::vector<std::string> first;
        for (const auto& order : orders) {
            INFO(humans << " humans, human " << order.back() << " ends the turn last; human 1 falls");
            const auto t = given.open(fallen_game(given, humans, {1}));
            end_turns(*t, order);
            REQUIRE(t->line() == "Your empire has fallen.");
            const auto& views = t->session.seats->views;
            for (const std::uint16_t who : order) {  // nobody's log has a line of the turn before he sits down
                CHECK(lines_of_turn(t->session, views.at(who).log).empty());
            }
            const auto to_human_0 = [humans](Table& table) {
                answer_calls(table);
                if (humans == 3) {
                    table.sit(0);
                }
                REQUIRE(table.here() == 0);
                return lines_of_turn(table.session, table.session.log);
            };
            // Once more from a save made at this moment.
            REQUIRE(app::write_auto_save(t->session).empty());
            const auto again = given.open(t->session.save_dir / "SAVE10.omsave");
            const std::vector<std::string> lines = to_human_0(*t);
            CHECK_FALSE(lines.empty());
            CHECK(each_once(lines));
            CHECK(to_human_0(*again).size() >= lines.size());
            CHECK(each_once(lines_of_turn(again->session, again->session.log)));
            if (humans == 3) {
                CHECK(lines_of_turn(t->session, t->session.seats->views[1].log).empty());
            }
            // Sat down, saved, loaded and sat down again: nothing twice.
            REQUIRE(app::write_auto_save(t->session).empty());
            const auto third = given.open(t->session.save_dir / "SAVE10.omsave");
            if (humans == 3) {
                third->sit(0);
            }
            CHECK(each_once(lines_of_turn(third->session, third->session.log)));
            if (first.empty()) {
                first = lines;
            }
            CHECK(lines.size() == first.size());  // whoever ended the turn last
        }
    }
}

TEST_CASE("hotseat: the Remake tells no known fleet as new after a load (#1170, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    // Fleets of human 0 at two stars of human 1, in peace: one stands there, the other one comes with this turn.
    const auto play = given.open(given.made([](save::SaveFile& g) {
        prepare(g);
        g.players[0].raw[kTreaty + 1] = g.players[1].raw[kTreaty + 0] = 0;
        add_ships(g, kWarship, star_of(g, 1), 0, 2);
        const auto before = g.ships;
        const std::uint16_t second = star_of(g, 1, 1);
        add_ships(g, kWarship, second, 0, 1);
        for (std::size_t i = 0; i < g.ships.size(); ++i) {
            if (g.ships[i].used() && !before[i].used()) {
                arrive(g.ships[i], second);
            }
        }
    }));
    play->sit(1);
    play->end_turn();
    play->sit(0);
    // The save of a turn that is still played: human 1 is done with it.
    REQUIRE(app::write_auto_save(play->session).empty());
    const auto loaded = given.open(play->session.save_dir / "SAVE10.omsave");
    loaded->sit(0);
    // Computer empires may send fleets in this turn as well: only those of human 0 are counted.
    const std::string stands = play->session.save->players[0].race + ": a fleet is at ";
    std::array<std::vector<std::string>, 2> lines;
    for (std::size_t k = 0; k < 2; ++k) {
        Table& t = k == 0 ? *play : *loaded;
        t.end_turn();
        for (int n = 0; n < 40 && t.shown() != "next-player"; ++n) {
            t.click(t.shown() == "battle-target" ? render::Point{440, 352} : render::Point{320, 300});  // no attack
        }
        t.sit(1);
        lines.at(k) = lines_of_turn(t.session, t.session.log);
    }
    INFO(joined(lines[0]) << "| after the load: " << joined(lines[1]));
    CHECK(lines[0] == lines[1]);
    for (const auto& told : lines) {  // the one that came, not the one that stood there
        CHECK(std::ranges::count_if(told, [&](const std::string& line) { return line.starts_with(stands); }) == 1);
    }
}

TEST_CASE("hotseat: the Remake shows a wave of the invaders once, also after a load (#1171, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    const auto t = given.open(given.made([](save::SaveFile& g) {
        const auto put = [&g](std::size_t offset, std::uint32_t value, int bytes) {
            for (int k = 0; k < bytes; ++k) {
                g.tail[offset - save::kTailOffset + static_cast<std::size_t>(k)] =
                    static_cast<std::uint8_t>(value >> (8 * k));
            }
        };
        put(save::kInvaderLastAttackOffset, g.header.stardate_x10 - 1U, 4);  // a wave left in the last turn
        put(save::kNewsShownOffset, 0, 1);
        put(save::kReportsDoneOffset, 0, 1);
        for (std::size_t human = 0; human < 2; ++human) {  // a window that waits: both have no research
            g.players[human].raw[0x321] = 0;
            g.players[human].raw[0xC4] = 3;
        }
    }));
    REQUIRE(app::take_seat(t->session, 0, "wave").has_value());
    REQUIRE(t->session.pending_invaders.has_value());
    REQUIRE(t->session.pending_news.empty());  // no story, which would mark the turn as heard
    // He has seen it and has nothing else to read; the choice of the research still stands there.
    t->session.pending_invaders.reset();
    t->session.pending_reports.clear();
    t->session.pending_summary = false;
    REQUIRE(app::write_auto_save(t->session).empty());
    const auto again = given.open(t->session.save_dir / "SAVE10.omsave");
    REQUIRE(app::take_seat(again->session, 0, "wave").has_value());
    CHECK_FALSE(again->session.pending_invaders.has_value());
    REQUIRE(app::take_seat(again->session, 1, "wave").has_value());
    CHECK(again->session.pending_invaders.has_value());  // the other one still has to see it
}

TEST_CASE("hotseat: the Remake keeps the word to a fallen human in a save (#599, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    const std::string word = "Your empire has fallen.";
    // The window is closed there: the others play on, so the game is not over and is saved (#1130).
    const auto reopened = [&given](Table& t) {
        const fs::path slot = t.session.save_dir / "SAVE10.omsave";
        fs::remove(slot);
        REQUIRE(app::close_program(t.options, t.session, true) == nullptr);
        return given.open(slot);
    };
    const auto leader = [](const Table& t, std::size_t who) { return t.session.save->players[who].leader; };
    for (const bool two_fall : {false, true}) {
        INFO("two of three fall: " << two_fall);
        auto t = given.open(
            fallen_game(given, 3, two_fall ? std::vector<std::uint8_t>{1, 2} : std::vector<std::uint8_t>{1}));
        end_turns(*t, {2, 0, 1});
        std::vector<std::string> told;
        for (int n = 0; n < 5 && t->line() == word; ++n) {
            t = reopened(*reopened(*t));  // saved twice over: he is still on the list
            REQUIRE(t->line() == word);
            CHECK_FALSE(t->here().has_value());
            told.push_back(dynamic_cast<const ui::HandOverScreen&>(*t->stack.top()).ruler());
            t->click({320, 300});
        }
        CHECK(told == (two_fall ? std::vector<std::string>{leader(*t, 1), leader(*t, 2)}
                                : std::vector<std::string>{leader(*t, 1)}));
        // Told: it does not come again.
        t = reopened(*t);
        CHECK(t->line() != word);
        CHECK(t->shown() == (two_fall ? "hand-over" : "next-player"));
        CHECK(t->session.seats->fallen.empty());
    }
}

TEST_CASE("hotseat: the Remake saves no game that has lost its last human (#1130, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    const auto t = given.open(fallen_game(given, 2, {0, 1}));
    end_turns(*t, {0, 1});
    REQUIRE(t->shown() == "score");
    const fs::path slot = t->session.save_dir / "SAVE10.omsave";
    fs::remove(slot);
    CHECK(app::close_program(t->options, t->session, true) == nullptr);
    CHECK_FALSE(fs::exists(slot));
}

TEST_CASE("hotseat: the Remake lets nobody sit down without a file and tells which (#602, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    // A copy of the data without videos and music, from which one file at a time is taken away.
    const fs::path data = given.folder / "data";
    fs::create_directories(data);
    for (const auto& file : fs::directory_iterator(content::from_utf8(given.dir))) {
        const std::string name = content::to_upper_ascii(content::to_utf8(file.path().filename()));
        constexpr std::uintmax_t kLargest = 8U << 20U;
        if (file.is_regular_file() && name.ends_with(".LBX") && file.file_size() <= kLargest) {
            fs::copy_file(file.path(), data / name);
        }
    }
    for (const bool alone : {false, true}) {  // between two humans, and the call to the last one
        const auto start = given.open(alone ? fallen_game(given, 2, {1}) : given.made([](save::SaveFile&) {}));
        end_turns(*start, {1, 0});
        for (int n = 0; n < 20 && start->shown() != "next-player" && start->line() != "It is your turn."; ++n) {
            start->click(start->shown() == "battle-target" ? render::Point{174, 352} : render::Point{320, 300});
        }
        REQUIRE(start->shown() == (alone ? "hand-over" : "next-player"));
        REQUIRE(app::write_auto_save(start->session).empty());
        const fs::path file = given.folder / "waiting.omsave";
        fs::copy_file(start->session.save_dir / "SAVE10.omsave", file, fs::copy_options::overwrite_existing);
        for (const std::string name : {"BUFFER0.LBX", "STARBG.LBX", "RACESTUF.LBX"}) {
            INFO(name << " is missing, one human left: " << alone);
            test::rename_when_free(data / name, given.folder / name);
            const auto t = given.open(file, save::SidecarMode::modern, Language::english, data);
            if (!t) {  // the program does not even start without it
                test::rename_when_free(given.folder / name, data / name);
                continue;
            }
            const auto sit = [&] { alone ? t->click({320, 300}) : t->click({250, 222}); };
            const auto before = t->session.save;
            const std::string shown = t->shown();
            for (int n = 0; n < 2; ++n) {
                sit();
                CHECK(t->shown() == shown);
                CHECK(t->session.data_notice.find(name) != std::string::npos);
                CHECK(t->session.save == before);  // nothing is marked as told
                CHECK_FALSE(t->here().has_value());
                CHECK(t->session.log.empty());
                t->session.data_notice.clear();  // the program shows it in a box
            }
            test::rename_when_free(given.folder / name, data / name);
            sit();
            CHECK(t->session.data_notice.empty());
            CHECK(t->here() == 0);
            // The same first window as with whole data.
            const auto whole = given.open(file, save::SidecarMode::modern, Language::english, data);
            alone ? whole->click({320, 300}) : whole->click({250, 222});
            CHECK(t->shown() == whole->shown());
            CHECK(t->session.log == whole->session.log);
        }
    }
}

TEST_CASE("hotseat: the Remake shows each human the windows after a turn over his own map (#606, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    for (const auto& order : kOrders) {
        INFO("human " << order[1] << " ends the turn last");
        const auto t = given.open(given.made([](save::SaveFile& g) {
            prepare(g);
            for (const std::size_t from : {std::size_t{2}, std::size_t{4}}) {
                for (std::size_t human = 0; human < 2; ++human) {
                    g.players[from].raw[kMessageTo + human] = 1;
                }
            }
        }));
        end_turns(*t, {order[0], order[1]});
        REQUIRE(t->shown() == "next-player");
        std::set<std::string> over_map;
        std::set<std::string> seen;
        for (const std::uint16_t human : order) {
            t->session.loaded_windows = {app::WaitingWindows{.empire = human,
                                                             .invaders = sim::InvaderNotice{.room = false, .line = 0},
                                                             .news = {{.kind = 1, .intro = "a", .text = "b"}},
                                                             .reports = {"a report"},
                                                             .summary = true}};
            t->sit(human);
            // His panel, from his map without a window.
            auto bare = app::build_galaxy_map(t->session, "bare");
            REQUIRE(bare);
            ui::ScreenStack alone;
            alone.push(std::move(*bare));
            ui::Surface surface;
            alone.draw(surface);
            const Strip own = strip_of(surface.pixels());
            for (int n = 0; n < 40 && t->shown() != "galaxy-map" && t->shown() != "turn-box"; ++n) {
                INFO("window " << n << " " << t->shown() << " of human " << human);
                CHECK(t->here() == human);
                CHECK(t->session.viewer == human);
                static const std::set<std::string> kOverMap{"notice-box", "turn-summary", "leader-offer",
                                                            "arrival-report", "colonise-question"};
                if (kOverMap.contains(t->shown())) {
                    CHECK(strip_of(*t) == own);
                    over_map.insert(t->shown());
                }
                if (t->shown() == "picks-again") {
                    t->click({540, 460});  // he takes nothing
                    seen.insert("picks-again");
                    REQUIRE(t->shown() != "picks-again");
                    continue;
                }
                seen.insert(t->shown());
                if (t->shown() == "leader-offer") {
                    press(*t, ui::Key::character, 'r');  // he does not hire him
                    press(*t, ui::Key::enter);
                    continue;
                }
                press(*t, ui::Key::escape);
                if (t->shown() != "galaxy-map" && n % 3 == 2) {
                    t->click({320, 240});
                }
            }
            t->end_turn();
        }
        INFO(joined({seen.begin(), seen.end()}));
        CHECK(seen.size() >= 6);
        CHECK(over_map.contains("notice-box"));
        CHECK(over_map.contains("turn-summary"));
    }
}

TEST_CASE("hotseat: the Remake asks when a closed window can save nowhere (#603, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    for (const auto language : {Language::english, Language::german}) {
        const auto t = given.open(given.made([](save::SaveFile&) {}), save::SidecarMode::modern, language);
        t->session.save_dir = given.folder / "blocked";
        fs::remove_all(t->session.save_dir);
        fs::create_directories(t->session.save_dir / "SAVE10.omsave" / "in-the-way");
        fs::create_directories(t->session.save_dir / "CLOSED.omsave" / "in-the-way");
        CHECK(app::close_program(t->options, t->session, false) == nullptr);
        auto token = std::make_shared<int>(0);
        const std::weak_ptr<int> stands = token;
        auto box = app::close_program(t->options, t->session, true, std::exchange(token, nullptr));
        REQUIRE(box);
        CHECK(box->name() == "confirm-box");
        const std::string before = t->shown();
        t->stack.push(std::move(box));
        CHECK_FALSE(stands.expired());
        press(*t, ui::Key::character, 'n');
        CHECK(t->shown() == before);  // NO: the game goes on
        CHECK(stands.expired());
        CHECK_FALSE(t->stack.finished());
        t->stack.push(app::close_program(t->options, t->session, true));
        press(*t, ui::Key::character, 'y');
        CHECK(t->stack.finished());
    }
}

// Everybody is done in the save, so the turn waits below the Rules window: its battles took the rules from before the
// choice, the rest of the turn those of the player.
TEST_CASE(
    "hotseat: the Remake fights the first battles of an original save by the chosen rules (#1331, needs MOO2_LBX_DIR)",
    "[app][hotseat][data]") {
    const Given given;
    const fs::path file = given.made([](save::SaveFile& g) {
        prepare(g);
        war(g, 0, 2);
        g.header.raw[kTacticalOff] = 0;
        add_ships(g, kWarship, star_of(g, 2), 0, 6);
        save::set_turn_done(g, 0, true);
        save::set_turn_done(g, 1, true);
    });
    const auto to_battle = [](Table& t) {
        for (int n = 0; n < 60 && t.shown() != "tactical"; ++n) {
            INFO("window " << n << " " << t.shown());
            if (t.shown() == "battle-target") {
                choose_target(t);
            } else if (t.shown() == "confirm-box") {
                press(t, ui::Key::character, 'y');
            } else {
                t.click({320, 300});
            }
        }
        REQUIRE(t.shown() == "tactical");
        const auto* battle = dynamic_cast<const ui::TacticalScreen*>(t.stack.top());
        REQUIRE(battle != nullptr);
        REQUIRE(battle->run() != nullptr);
        CHECK(battle->run()->combat->fix_system_exact_damage);
        REQUIRE(t.session.turn);
        CHECK(t.session.turn->options.ship_initiative);
    };
    Table t;
    t.options.data_dir = given.dir;
    t.session.rules = given.rules;
    t.session.game_mode = save::SidecarMode::modern;
    t.session.program_mode = save::SidecarMode::modern;
    t.session.save_dir = given.folder / "saves";
    t.session.comforts = ComfortFeatures{};
    auto loaded = app::load_game(t.options, t.session, file, true);
    INFO((loaded ? std::string{} : loaded.error()));
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->rules_window);
    t.stack.push(std::move(loaded->map));
    t.stack.push(std::move(loaded->rules_window));
    for (int n = 0; n < kScreenTicks; ++n) {
        t.stack.tick();
    }
    REQUIRE(t.stack.size() == 2);
    REQUIRE(app::store_import_rules(t.session, {"fix.combat.system_exact_damage", "opt.combat.ship_initiative"}));
    t.stack.request(ui::Transition::pop());
    to_battle(t);
    // Saved in this battle: the save goes on with the same rules.
    REQUIRE(app::write_auto_save(t.session).empty());
    const auto again = given.open(t.session.save_dir / "SAVE10.omsave");
    to_battle(*again);
    CHECK(again->session.data_notice.empty());
}

// To load, to sit down and to be told the news is no move: the file still holds the game (#1451).
TEST_CASE("hotseat: the Remake writes nothing when a game was only looked at (#1451, needs MOO2_LBX_DIR)",
          "[app][hotseat][data]") {
    const Given given;
    for (const auto mode : {save::SidecarMode::modern, save::SidecarMode::classic}) {
        const bool classic = mode == save::SidecarMode::classic;
        for (const int humans : {1, 2, 3}) {
            for (const bool news_seen : {false, true}) {
                INFO((classic ? "classic, " : "remake, ") << humans << " humans, news seen: " << news_seen);
                const auto edit = [&](save::SaveFile& g) {
                    if (humans == 3) {
                        third_human(g);
                    } else if (humans == 1) {
                        take_all(g, 1);
                        g.players[1].raw[save::kSeatEliminatedOffset] = 1;
                    }
                    save::clear_news_shown(g);
                    for (std::uint16_t human = 0; human < 3 && news_seen; ++human) {
                        save::set_news_shown(g, human);
                    }
                };
                const auto start = given.open(given.made(edit), mode);
                REQUIRE(app::save_to_slot(start->session, 3, "old").empty());
                const fs::path dir = start->session.save_dir;
                const fs::path three = dir / (classic ? "SAVE3.GAM" : "SAVE3.omsave");
                const fs::path ten = dir / (classic ? "SAVE10.GAM" : "SAVE10.omsave");
                const auto t = given.just_loaded(three, mode);
                // Both ways out, at this place. Classic writes slot 10, as the original does.
                const auto leaves = [&](bool writes) {
                    INFO("at " << t->shown());
                    fs::remove(ten);
                    CHECK(app::close_program(t->options, t->session, true) == nullptr);
                    CHECK(fs::exists(ten) == writes);
                    fs::remove(ten);
                    CHECK(app::leave_program(t->options, t->session).kind == ui::Transition::Kind::quit);
                    CHECK(fs::exists(ten) == writes);
                };
                leaves(classic);
                if (humans > 1) {
                    t->sit(0);
                } else if (!classic) {
                    REQUIRE(t->shown() == "hand-over");
                    t->click({320, 300});
                }
                leaves(classic);
                // An order, and it is his game.
                const auto tax = static_cast<std::uint8_t>(t->session.save->players[0].raw[kTaxRate] == 10 ? 20 : 10);
                REQUIRE(app::issue_command(t->session, {.player = 0, .order = sim::SetTaxRate{.percent = tax}}).ok());
                leaves(true);
                fs::remove_all(dir);
            }
        }
    }
}

// The view of the next person is in place before the fade has begun; the original fades the old picture. The same
// with the notes of the Remake.
TEST_CASE("hotseat: Classic's zoomed map stands still while it fades out after TURN (#1453, needs MOO2_LBX_DIR)",
          "[app][hotseat][data][classic]") {
    const Given given;
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        INFO((classic ? "classic" : "remake, with a note"));
        const auto t = given.open(given.made([](save::SaveFile&) {}), mode);
        t->sit(0);
        for (int n = 0; n < 20 && t->shown() != "galaxy-map"; ++n) {
            press(*t, ui::Key::escape);
        }
        REQUIRE(t->shown() == "galaxy-map");
        const ui::MapZoomView zoom{.scale = 10, .corner = {100, 100}};
        if (classic) {
            t->session.map_zoom = zoom;
        }
        ui::InputEvent e;
        e.pos = kTurn;
        e.type = ui::InputEvent::Type::mouse_move;
        t->stack.handle(e);
        // The window of the map; the button beside it is pressed or not.
        const auto map = [&t] {
            ui::Surface surface;
            t->stack.draw(surface);
            std::vector<std::uint8_t> out;
            for (int y = 21; y < 421; ++y) {
                for (int x = 21; x < 527; ++x) {
                    out.push_back(surface.pixels().at({x, y}));
                }
            }
            return out;
        };
        if (!classic) {
            t->session.comforts.map_notes = true;
            const auto bare = map();
            t->session.notes[0].set({.star = star_of(*t->session.save, 0), .text = "a note"});
            REQUIRE((map() != bare));
        }
        const auto before = map();
        e.button = ui::MouseButton::left;
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            t->stack.handle(e);
        }
        REQUIRE(t->stack.fading());
        CHECK(t->session.map_zoom == ui::MapZoomView{});
        CHECK((map() == before));
        for (int n = 0; n < kScreenTicks; ++n) {
            t->stack.tick();
        }
        t->sit(1);
        CHECK(t->session.map_zoom == ui::MapZoomView{});  // his own
        CHECK((t->session.seats->views[0].map_zoom == zoom) == classic);
    }
}

// The panel stays open under the page of the settings, so the strip has to follow.
TEST_CASE("hotseat: the Remake's forecast on the fleet panel follows the language (#1455, needs MOO2_LBX_DIR)",
          "[app][hotseat][forecast][data]") {
    const Given given;
    const auto t = given.open(given.made([](save::SaveFile& g) {
        war(g, 0, 2);
        add_ships(g, kWarship, star_of(g, 0), 0, 6);
    }));
    t->sit(0);
    app::Session& s = t->session;
    s.comforts.battle_forecast = true;
    const std::uint16_t home = star_of(*s.save, 0);
    const auto ship = std::ranges::find_if(s.save->ships, [home](const save::Ship& one) {
        return one.used() && one.owner == 0 && one.mode == 0 && one.star_or_trip == home;
    });
    REQUIRE(ship != s.save->ships.end());
    const auto view = save::fleet_panel_of_ship(*s.save, 0, static_cast<std::uint16_t>(ship - s.save->ships.begin()),
                                                "forecast", app::session_view_options(s));
    REQUIRE(view.has_value());
    REQUIRE(view->has_value());
    const auto art = ui::load_fleet_panel_art(*s.assets, **view, 0);
    REQUIRE(art.has_value());
    const ui::FleetPanel panel(**view, *art, {100, 100}, {});
    REQUIRE_FALSE(panel.marked_slots().empty());
    const auto opened = [&s] {
        ui::FleetPanelHooks hooks;
        app::add_panel_extras(s, hooks);
        REQUIRE(hooks.footer);
        return hooks;
    };
    // What the strip shows for a star; empty without a forecast.
    const auto strip = [&](const ui::FleetPanelHooks& hooks, std::size_t star) {
        const auto footer = hooks.footer(panel, star);
        std::vector<std::uint8_t> out;
        if (footer) {
            ui::Surface surface;
            t->stack.draw(surface);  // for the colours
            surface.clear_clip();
            footer->draw(surface, {0, 0, footer->size.w, footer->size.h});
            const auto pixels = surface.pixels().pixels();
            out.assign(pixels.begin(), pixels.end());
        }
        return out;
    };
    const ui::FleetPanelHooks open = opened();
    int seen = 0;
    for (std::size_t star = 0; star < s.save->stars.size(); ++star) {
        s.language = Language::english;
        const auto english = strip(open, star);
        if (english.empty()) {
            continue;
        }
        ++seen;
        s.language = Language::german;  // F10, with the panel open and the pointer where it was
        const auto now = strip(open, star);
        CHECK((now != english));
        CHECK((now == strip(opened(), star)));  // as on a panel opened now
    }
    CHECK(seen > 0);
}

// With the forecast on the panel has its strip also when nobody may explore.
TEST_CASE("hotseat: the Remake says of no ship that it explores when exploring is off (#1585, needs MOO2_LBX_DIR)",
          "[app][scouts][data]") {
    const Given given;
    const auto t = given.open(given.made([](save::SaveFile& g) { add_ships(g, kWarship, star_of(g, 0), 0, 2); }));
    t->sit(0);
    app::Session& s = t->session;
    s.comforts.battle_forecast = s.comforts.scouts = true;
    const std::uint16_t home = star_of(*s.save, 0);
    const auto ship = std::ranges::find_if(s.save->ships, [home](const save::Ship& one) {
        return one.used() && one.owner == 0 && one.mode == 0 && one.star_or_trip == home && one.raw[0x11] == 0;
    });
    REQUIRE(ship != s.save->ships.end());
    const auto slot = static_cast<std::uint16_t>(ship - s.save->ships.begin());
    const auto view = save::fleet_panel_of_ship(*s.save, 0, slot, "scouts", app::session_view_options(s));
    REQUIRE(view.has_value());
    REQUIRE(view->has_value());
    const auto art = ui::load_fleet_panel_art(*s.assets, **view, 0);
    REQUIRE(art.has_value());
    const ui::FleetPanel panel(**view, *art, {100, 100}, {});
    s.scouts = {{.empire = 0, .ship = slot, .name = scout_name(s.save->ships[slot].name)}};
    REQUIRE(app::is_scout(s, slot));
    ui::FleetPanelHooks hooks;
    app::add_panel_extras(s, hooks);
    REQUIRE(hooks.footer);
    // Whether the letter on the ship's cell draws anything.
    const auto letter = [&] {
        ui::Surface surface;
        t->stack.draw(surface);  // for the colours
        surface.clear_clip();
        const auto pixels = surface.pixels().pixels();
        const std::vector<std::uint8_t> before(pixels.begin(), pixels.end());
        hooks.cell_mark(surface, {100, 100}, slot);
        return !std::ranges::equal(before, surface.pixels().pixels());
    };
    CHECK(hooks.footer(panel, std::nullopt));
    CHECK(letter());
    s.comforts.scouts = false;
    CHECK_FALSE(hooks.footer(panel, std::nullopt));
    CHECK_FALSE(letter());
    s.comforts.scouts = true;  // the list was kept
    CHECK(hooks.footer(panel, std::nullopt));
}

// Two people attack a treaty partner at two of his stars; at the second window the game is saved and loaded, or not.
// Once per pair and turn the game asks whether to risk a war (docs/re/turn-sequence.md "A treaty partner").
TEST_CASE(
    "hotseat: the Remake asks once in a turn about a treaty partner, also over a load (#1467, needs MOO2_LBX_DIR)",
    "[app][hotseat][battle-save][data]") {
    const Given given;
    constexpr std::size_t kTrade = 0x62F;
    constexpr std::uint8_t kPartner = 2;
    enum class Way : std::uint8_t { yes, no, other_human };
    struct End {
        std::vector<bool> asked{};  // at every target window: did the question come
        app::ReplayBytes game{};
    };
    const auto play = [&](Way way, bool loads) {
        auto t = given.open(given.made([way](save::SaveFile& g) {
            prepare(g);
            g.header.raw[kTacticalOff] = 1;
            const std::uint16_t first = star_of(g, kPartner);
            // Another star without a human's colony; whatever stands at the two belongs to the partner.
            const auto at = [&g](const save::Colony& c) { return g.planets[c.planet].star; };
            std::optional<std::uint16_t> second;
            for (const save::Colony& c : g.colonies) {
                if (c.used() && c.owner >= kPartner && at(c) != first && !second &&
                    std::ranges::none_of(g.colonies, [&](const save::Colony& other) {
                        return other.used() && other.owner < kPartner && at(other) == at(c);
                    })) {
                    second = at(c);
                }
            }
            REQUIRE(second.has_value());
            for (save::Colony& c : g.colonies) {
                if (c.used() && (at(c) == first || at(c) == *second)) {
                    c.owner = c.raw[0] = kPartner;
                }
            }
            for (const std::size_t human : {std::size_t{0}, std::size_t{1}}) {
                g.players[human].raw[kTreaty + kPartner] = g.players[kPartner].raw[kTreaty + human] = 0;
                g.players[human].raw[kTrade + kPartner] = g.players[kPartner].raw[kTrade + human] = 1;
            }
            add_ships(g, kWarship, first, 0, 6);
            add_ships(g, kWarship, *second, way == Way::other_human ? 1 : 0, 6);
        }));
        end_turns(*t, {0, 1});
        End out;
        for (int n = 0; n < 80 && t->shown() != "next-player" && t->shown() != "galaxy-map"; ++n) {
            INFO("window " << n << " " << t->shown());
            if (t->shown() != "battle-target") {
                if (t->shown() == "colony-popup" || t->shown() == "monster-demand") {
                    press(*t, ui::Key::escape);
                } else {
                    t->click({320, 300});
                }
                continue;
            }
            if (out.asked.size() == 1 && loads) {
                const fs::path slot = t->session.save_dir / "SAVE10.omsave";
                fs::remove(slot);
                REQUIRE(app::write_auto_save(t->session).empty());
                t = given.open(slot);
                loads = false;
                continue;  // two people: the call to the one who decides comes again
            }
            choose_target(*t);
            out.asked.push_back(t->shown() == "confirm-box");
            if (out.asked.back()) {
                const bool no = way == Way::no && out.asked.size() == 1;
                press(*t, ui::Key::character, no ? 'n' : 'y');
                if (no) {
                    REQUIRE(t->shown() == "battle-target");
                    t->click({440, 352});  // no attack
                }
            }
        }
        CHECK((t->shown() == "next-player" || t->shown() == "galaxy-map"));
        out.game = app::replay_image(*t->session.save);
        std::fill_n(out.game.begin() + 0x04, 0x25, std::uint8_t{0});  // the name and the slot of the save
        out.game[0x43] = 0;
        return out;
    };
    for (const Way way : {Way::yes, Way::no, Way::other_human}) {
        INFO("way " << static_cast<int>(way));
        const End through = play(way, false);
        REQUIRE(through.asked.size() >= 2);
        CHECK(through.asked[0]);
        CHECK(through.asked[1] == (way != Way::yes));
        const End loaded = play(way, true);
        CHECK(loaded.asked == through.asked);
        CHECK((loaded.game == through.game));
    }
}

// The file has the order, the game no longer has it: leaving has to write it down (#1451).
TEST_CASE("hotseat: the Remake writes a game whose saved order was taken back (#1451, needs MOO2_LBX_DIR)",
          "[app][hotseat][undo][data]") {
    const Given given;
    enum class Way : std::uint8_t { slot, quick, note };
    for (const int humans : {1, 2}) {
        for (const Way way : {Way::slot, Way::quick, Way::note}) {
            INFO(humans << " humans, way " << static_cast<int>(way));
            const auto start = given.open(given.made([humans](save::SaveFile& g) {
                if (humans == 1) {
                    take_all(g, 1);
                    g.players[1].raw[save::kSeatEliminatedOffset] = 1;
                    save::set_game_mode(g, save::GameMode::single);
                }
            }));
            const fs::path dir = start->session.save_dir;
            const fs::path file =
                way == Way::quick ? app::quick_save_path(start->options, start->session) : dir / "SAVE3.omsave";
            const auto save_over = [&](Table& t) {
                REQUIRE((way == Way::quick ? app::write_quick_save(t.session, file)
                                           : app::save_to_slot(t.session, 3, "old")) == "");
            };
            save_over(*start);
            const auto t = given.just_loaded(file);
            app::Session& s = t->session;
            if (humans == 2) {
                t->sit(0);
            }
            s.comforts.map_notes = true;
            s.undo.observe(s);
            save_over(*t);  // the very state that was loaded: still a mere look
            CHECK(app::nothing_played(s));
            const auto before = s.save;
            if (way == Way::note) {
                s.notes[0].set({.star = 3, .text = "a note"});
            } else {
                const auto tax = static_cast<std::uint8_t>(s.save->players[0].raw[kTaxRate] == 10 ? 20 : 10);
                REQUIRE(app::issue_command(s, {.player = 0, .order = sim::SetTaxRate{.percent = tax}}).ok());
                s.undo.observe(s);
            }
            save_over(*t);
            if (way == Way::note) {
                s.notes[0].erase(3);
            } else {
                REQUIRE(s.undo.take_back(s).has_value());
            }
            REQUIRE(s.save == before);
            CHECK_FALSE(app::nothing_played(s));
            const fs::path ten = dir / "SAVE10.omsave";
            fs::remove(ten);
            CHECK(app::close_program(t->options, s, true) == nullptr);
            CHECK(fs::exists(ten));
            fs::remove(ten);
            CHECK(app::leave_program(t->options, s).kind == ui::Transition::Kind::quit);
            CHECK(fs::exists(ten));
            app::LastSave net(s, app::write_error_save);
            net.save_now();
            CHECK(app::after_error().game == app::AfterError::Game::saved);
            fs::remove_all(dir);
        }
    }
}
