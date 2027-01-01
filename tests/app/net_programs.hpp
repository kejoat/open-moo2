// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Whole programs in one test (#2766, #2877): each with its session, its screens and a round of its main loop, a made-up
// line between them, and a computer whose person opens a game for the others out of the menu. Made-up data.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/app/src/net_room_flow.hpp"
#include "../../src/app/src/running_session.hpp"
#include "../net/bad_line.hpp"
#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/net_room.hpp"
#include "openmoo2/app/round_windows.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "two_tables.hpp"

namespace net_programs {

using namespace two_tables;
using net::Millis;
using Room = app::NetRoom;
using Who = Room::Who;
using Block = Room::Block;

inline app::Luck counted_luck() {
    static std::uint8_t number = 0;
    app::Luck out{};
    out[0] = out[4] = ++number;
    out[15] = 7;
    return out;
}

// One program: its session, its screens, and a round of its main loop.
struct Program {
    app::Session* session = nullptr;
    std::unique_ptr<ui::ScreenStack> screens = std::make_unique<ui::ScreenStack>();
    app::ProgramWords words{};
    // The same step as in the main loop of the program, with everything that opens a window there.
    void round() {
        screens->tick();
        app::windows_of_the_round(*session, *screens, words);
    }
    [[nodiscard]] std::string shown() { return screens->empty() ? "" : std::string{screens->top()->name()}; }
    void click() {
        ui::InputEvent e;
        e.pos = {320, 300};
        e.button = ui::MouseButton::left;
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            screens->handle(e);
        }
    }
};

inline constexpr render::Point kTurnButton{576, 455}, kSomewhere{320, 300};
inline constexpr std::uint16_t kNobodyFalls = 0xFFFE;

// A box over the map: whoever plays reads it before he does anything else.
inline bool box_open(Program& program) {
    return program.shown() == "notice-box" || program.shown() == "titled-box";
}

inline void click_at(ui::ScreenStack& screens, render::Point at) {
    ui::InputEvent e;
    e.pos = at;
    e.button = ui::MouseButton::left;
    for (const auto type :
         {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        e.type = type;
        screens.handle(e);
    }
}

// Whoever can sit down at the host clicks his line in the list of the players.
inline void click_line(Program& program) {
    const auto places = program.screens->top()->mark_fields().places;
    REQUIRE_FALSE(places.empty());
    click_at(*program.screens, {places[0].x + places[0].w / 2, places[0].y + places[0].h / 2});
}

// Something that a person has opened at the host by hand.
class Menu final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "menu"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& /*surface*/) override {}
};

// The words of the box on top, "" = there is none.
inline std::string box_says(Program& program) {
    const auto* box = dynamic_cast<const ui::NoticeBoxScreen*>(program.screens->top());
    return box != nullptr ? box->text() : std::string{};
}
inline bool has(const std::string& words, const char* part) {
    return words.find(part) != std::string::npos;
}

inline fs::path seats_file(const char* name) {
    const fs::path folder = test::unique_root(name);
    fs::remove_all(folder);
    fs::create_directories(folder);
    return folder / "network-seats.txt";
}

// What the console of this program says about the others.
inline const ui::OthersView& says(Program& program) {
    const auto* console = dynamic_cast<const ui::HandOverScreen*>(program.screens->top());
    REQUIRE(console != nullptr);
    return console->others();
}

// A computer that opens a game for others out of its menu, and the programs of those who join it. The room stands on
// the host's screen, and nobody has joined.
struct Opened {
    // `people` of the game that is open; 0 = the program is in its main menu, without a game.
    explicit Opened(const std::string& folder, std::size_t people = 3)
        : data(data_with_room(folder)),
          saves(test::unique_root(folder + "-saves")),
          line(std::make_shared<bad_line::Connector>(now, bad_line::Weather{.least = 1, .most = 5}, 5)),
          store(std::make_shared<app::SeatStore>(seats_file((folder + "-seats").c_str()))),
          session(program(data, people > 0 ? std::optional{game_of(people)} : std::nullopt)) {
        fs::remove_all(saves);
        fs::create_directories(saves);
        dress(*session);
        host.session = session.get();
    }
    ~Opened() {
        for (Guest& guest : guests) {
            guest.program.screens.reset();
            guest.session->net_game.reset();
        }
        host.screens.reset();
        session->net_game.reset();
    }
    Opened(const Opened&) = delete;
    Opened& operator=(const Opened&) = delete;

    // What run() gives a session of the program.
    void dress(app::Session& s) {
        s.save_dir = saves;
        s.net_luck = [this](std::uint32_t /*now*/) {
            luck_given.push_back(static_cast<std::uint32_t>(luck_source()));
            return luck_given.back();
        };
        s.new_net_game = [this, &s] {
            auto game = std::make_shared<app::HostedGame>(s, line, [this] { return now; }, counted_luck);
            game->keep_seats_in(store);
            game->know_lines({.address = [this](const net::Connection&) {
                return net::Origin{from.empty() ? "line " + std::to_string(++lines) : from};
            }});
            return game;
        };
        s.main_menu = [] { return ui::Transition::restart(std::make_unique<Menu>()); };
        s.game_menu = [] { return ui::Transition::push(std::make_unique<Menu>()); };
        s.leave_saved = [this, &s](const std::function<ui::Transition()>& then) {
            ++saves_asked;
            saved = app::write_quick_save(s, saves / "left.omsave").empty();
            return then();
        };
    }
    void open() {
        auto room = app::open_net_room(*session, "one door");
        INFO((room ? std::string{} : room.error()));
        REQUIRE(room.has_value());
        host.screens->push(std::move(*room));
        round();
    }
    // START of a new game: two people gather, and whoever sits here has chosen `first` (#2877). The galaxy is made up.
    void gather(const app::NewGameChoices& first, std::uint8_t players = 5) {
        session->new_game_rule_options = recommended_rules();  // as the window with the rules leaves them
        auto room = app::gather_in_room(options, *session, to_be(players), first);
        INFO((room ? std::string{} : room.error()));
        REQUIRE(room.has_value());
        host.screens->push(std::move(*room));
        round();
    }
    // What start_new_game() does with the session, with a small galaxy of the tests. `fails`: where it gives up.
    enum class Fails : std::uint8_t { no, at_once, late };
    std::shared_ptr<app::GameToBe> to_be(std::uint8_t players = 5) {
        sim::NewGameSettings settings;
        settings.players = players;
        const auto& rules = app::new_game_race_rules(*session);
        return std::make_shared<app::GameToBe>(
            settings, app::GameToBe::Measure{.costs = rules, .races = test::plain_picks()},
            [this](std::span<const app::NewGameChoices> people) -> app::GameToBe::Made {
                if (fails == Fails::at_once) {
                    return Unexpected<std::string>{"no room for the empires"};
                }
                made.assign(people.begin(), people.end());
                app::RunningGame before(*session);
                session->in_game = true;
                session->save = std::make_shared<const save::SaveFile>(game_of(people.size()));
                session->forget_game();
                session->sidecar = save::Sidecar{};
                session->sidecar->mode = session->game_mode;
                session->sidecar->options = recommended_rules();
                session->sidecar->moved_settings = kMovedSettings;
                session->net_game->game_changed();
                auto first = app::open_next_player(*session, session->save_name);
                if (fails == Fails::late || !first) {
                    std::move(before).restore(*session);
                    return Unexpected<std::string>{first ? "a file is gone" : first.error()};
                }
                return first;
            });
    }
    // The code of the first seat that has one, as the host reads it out; a wrong one when there is none.
    [[nodiscard]] app::SeatKey free_code() {
        for (const Room::Seat& seat : game().waiting_room().seats) {
            if (seat.code) {
                return *net::known_from_word(*seat.code);
            }
        }
        return *net::known_from_word("ABCDEFGH");
    }
    // Somebody at another computer joins with the program there. `secret`: of an earlier run, else with a code.
    Program& joins(const app::SeatKey& secret = {}) {
        Guest& guest = guests.emplace_back();
        guest.session = program(data, std::nullopt);
        guest.program.session = guest.session.get();
        if (dress_guest) {
            dress_guest(*guest.session);
        }
        auto game = std::make_shared<app::JoinedGame>(
            *guest.session, line, "the next room",
            [this] {
                now += 5;
                host.round();
            },
            [this] { return now; }, secret != app::SeatKey{} ? secret : free_code());
        REQUIRE(game->fault().empty());
        guest.session->net_game = std::move(game);
        guest.program.screens->push(app::others_play_screen(*guest.session, "one door"));
        rounds(60);
        return guest.program;
    }
    static app::NetGuest& line_of(Program& guest) {
        return dynamic_cast<app::JoinedGame&>(*guest.session->net_game).guest();
    }
    void round() {
        now += 16;
        host.round();
        for (Guest& guest : guests) {
            guest.program.round();
        }
    }
    void rounds(int count) {
        for (int n = 0; n < count; ++n) {
            round();
        }
    }
    // Until `there` says so; the simulated time it took.
    template <class There>
    Millis until(const char* what, const There& there) {
        const Millis begin = now;
        for (int n = 0; n < 60'000 && !there(); ++n) {
            round();
        }
        std::string seen = "the host shows " + host.shown() + ", notice: " + session->data_notice;
        for (Guest& guest : guests) {
            seen += "; a guest " + guest.program.shown();
        }
        INFO("waited for: " << what << "; " << seen);
        REQUIRE(there());
        return now - begin;
    }
    [[nodiscard]] app::HostedGame& game() { return dynamic_cast<app::HostedGame&>(*session->net_game); }
    [[nodiscard]] Who who(std::size_t seat) { return game().waiting_room().seats.at(seat).who; }
    // A button of the room, pressed as a person does.
    void press(ui::NetRoomAction action, std::optional<std::uint16_t> empire = {}) {
        const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(host.screens->top());
        REQUIRE(room != nullptr);
        const auto place = room->place_of(action, empire);
        REQUIRE(place.has_value());
        click_at(*host.screens, {place->x + place->w / 2, place->y + place->h / 2});
    }
    // One of the console.
    void press(app::ConsoleAction action) {
        rounds(ui::kCallDeafTicks + 1);  // before that a click was meant for the screen before
        const render::Rect place = ui::HandOverScreen::button_rect(static_cast<std::size_t>(action));
        click_at(*host.screens, {place.x + place.w / 2, place.y + place.h / 2});
    }
    [[nodiscard]] bool offers(app::ConsoleAction action) {
        const auto buttons = app::console_buttons(*session);
        const auto at = static_cast<std::size_t>(action);
        return at < buttons.size() && buttons[at].enabled;
    }
    // An answer of the box that is open; every box has a CLOSE as well.
    void answers(std::size_t option) {
        rounds(60);  // an answer that comes at once counts for nothing
        const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(host.screens->top());
        REQUIRE(box != nullptr);
        const auto place = box->option_rect(option);
        REQUIRE(place.has_value());
        click_at(*host.screens, {place->x + place->w / 2, place->y + place->h / 2});
    }
    void escapes() {
        ui::InputEvent escape;
        escape.type = ui::InputEvent::Type::key_down;
        escape.key = ui::Key::escape;
        host.screens->handle(escape);
    }
    [[nodiscard]] std::size_t kept_saves() const {
        std::size_t count = 0;
        for (const auto& entry : fs::directory_iterator(saves)) {
            count += entry.path().filename().string().starts_with("KEPT") ? 1U : 0U;
        }
        return count;
    }
    // Whoever is called here sits down.
    void host_sits_down() {
        int n = 0;
        until("the host's map", [&] {
            if (host.shown() == "next-player" && !host.screens->fading() && ++n % 60 == 0) {
                click_line(host);
            }
            return host.shown() == "galaxy-map" && !host.screens->fading();
        });
    }
    // His program goes and does not come back by itself.
    static void ends_program(Program& guest) {
        line_of(guest).leave();
        guest.screens = std::make_unique<ui::ScreenStack>();
        guest.screens->push(std::make_unique<Menu>());
        guest.session->net_game.reset();
    }
    void ends(Program& who) { who.screens->request(app::end_seat(*who.session, "one door")); }

    struct Guest {
        std::unique_ptr<app::Session> session{};
        Program program{};
    };
    Fails fails = Fails::no;
    std::vector<app::NewGameChoices> made{};  // the people the game was made with last
    app::Options options{};
    Millis now = 0;
    fs::path data, saves;
    std::shared_ptr<bad_line::Connector> line;
    std::shared_ptr<app::SeatStore> store;
    std::unique_ptr<app::Session> session;
    std::deque<Guest> guests{};
    Program host{};
    bool saved = false;  // leave_saved() has written the game
    int saves_asked = 0;
    std::mt19937 luck_source{170};            // the luck of the running game, the same in every run
    std::vector<std::uint32_t> luck_given{};  // what it has got so far
    std::string from{};                       // where all lines come from; "" = each from another place
    int lines = 0;
    std::function<void(app::Session&)> dress_guest{};  // what a test gives the program of a guest before it joins
};

using Action = ui::NetRoomAction;
using app::ConsoleAction;

}  // namespace net_programs
