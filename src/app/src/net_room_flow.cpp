// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the person at the computer that decides can do with a network game (net_room_flow.hpp). Every choice is looked
// at again when it is made: a guest may have come or gone while its box was open.
#include "net_room_flow.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>

#include "alone_question.hpp"
#include "door_seat.hpp"
#include "game_inputs.hpp"
#include "net_room_window.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/net_room_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "turn_run.hpp"

namespace openmoo2::app {
namespace {

using Block = NetRoom::Block;

// The network game that is open at this computer; null at any other, and when it was closed.
HostedGame* hosted(const Session& session) {
    auto* const game = dynamic_cast<HostedGame*>(session.net_game.get());
    return game != nullptr && game->host() != nullptr ? game : nullptr;
}

// Words of the program in the codes of the fonts, so that names out of the game can stand between them.
std::string words(const Session& session, std::string_view english, std::string_view german) {
    return render::utf8_to_font_text(session.language == Language::german ? german : english);
}

// The row of `empire` in the room as it is now.
std::optional<NetRoom::Seat> seat_of(const Session& session, std::uint16_t empire) {
    HostedGame* const game = hosted(session);
    if (game == nullptr) {
        return std::nullopt;
    }
    const NetRoom room = game->waiting_room();
    const auto seat = std::ranges::find(room.seats, empire, [](const NetRoom::Seat& s) { return s.person.empire; });
    return seat != room.seats.end() ? std::optional{*seat} : std::nullopt;
}

// A box with a title, a text and answers; CLOSE and Escape do nothing. `choose` as in ChoiceBoxScreen.
ui::Transition ask(Session& session, std::string title, std::string text, const std::vector<std::string>& answers,
                   std::function<ui::Transition(std::size_t)> choose) {
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return cannot_open(session, !art ? art.error() : fonts.error());
    }
    std::vector<ui::ChoiceOption> options;
    options.reserve(answers.size());
    for (const std::string& answer : answers) {
        options.push_back({.text = answer});
    }
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{.title = ui::fitting_box_title(**fonts, std::move(title)),
                                   .text = std::move(text),
                                   .back = words(session, "Back", "Zurück"),
                                   .next = words(session, "Next", "Weiter")},
        std::move(options),
        ui::ChoiceBoxScreen::Hooks{.choose = std::move(choose), .leave = [] { return ui::Transition::pop(); }}));
}

// ---- closing the game ----

ui::Transition ask_close(Session& session) {
    return ask(
        session, words(session, "Close the game", "Spiel schließen"),
        words(session, "The game is saved, and the others are told that it is closed. You can load it again later.",
              "Das Spiel wird gespeichert, und die anderen erfahren, dass es geschlossen ist. Du kannst es "
              "später wieder laden."),
        {words(session, "Close the game", "Spiel schließen")}, [&session](std::size_t /*option*/) {
            const auto leave = [&session] {
                if (HostedGame* const game = hosted(session)) {
                    game->close_for_good();
                }
                return to_main_menu(session);
            };
            // Saved first, while it still says who sits elsewhere at this moment.
            return session.leave_saved ? session.leave_saved(leave) : leave();
        });
}

// ---- the seats ----

// What becomes of the empire when its person is removed (S206), in the order of the answers.
enum class Removed : std::uint8_t { waits, computer, gone };

// The character of a computer player for `empire`, drawn as for a new game by its race and picks. The numbers of the
// game itself are not touched: the same moment gives the same character.
sim::LeaveGame character_of(const Session& session, std::uint16_t empire) {
    constexpr std::size_t kRace = 0x25, kPicks = 0x89F;
    const save::Player& player = session.save->players[empire];
    std::vector<sim::PlayerSetup> drawn(2);  // the first of a list is always a person
    sim::PlayerSetup& his = drawn.back();
    his.race = player.raw[kRace];
    for (std::size_t n = 0; n < his.picks.size(); ++n) {
        his.picks[n] = static_cast<std::int8_t>(player.raw[kPicks + n]);
    }
    const auto state = save::to_turn_state(*session.save, session.save_name);
    sim::Rng luck(save::luck_for_show(save::full_stardate(*session.save), static_cast<sim::PlayerId>(empire)));
    sim::ai_init(luck, new_game_rules(session)->new_game, static_cast<std::uint8_t>(state ? state->difficulty : 0),
                 drawn);
    return {.to_computer = true,
            .personality = his.personality,
            .objective = his.objective,
            .class_mix = his.class_mix,
            .theme = his.theme};
}

// REMOVE (S206): each time it is asked what becomes of the empire, and the game is saved before.
ui::Transition ask_remove(Session& session, std::uint16_t empire) {
    const auto seat = seat_of(session, empire);
    if (!seat || seat->buttons.remove != Block::none) {
        return ui::Transition::stay();
    }
    const std::filesystem::path place =
        session.save_dir.empty() ? std::filesystem::path{} : next_kept_file(session.save_dir);
    const std::string file = place.empty() ? "KEPT" : content::to_utf8(place.stem());
    std::vector<std::string> answers{
        words(session, "The seat waits for somebody new", "Der Platz wartet auf jemand Neuen")};
    if (!session.turn) {  // a game loaded in the middle of a turn goes on with that turn first, as it was
        answers.push_back(words(session, "A computer player goes on with it", "Ein Computerspieler führt es weiter"));
        answers.push_back(words(session, "The empire leaves the game, with its colonies and ships",
                                "Das Reich verlässt das Spiel, mit seinen Kolonien und Schiffen"));
    }
    return ask(session, words(session, "Remove a player", "Jemanden entfernen"),
               seat->person.name + words(session,
                                         std::format(" loses the seat in this game. It is saved before, as {}. What "
                                                     "becomes of the empire?",
                                                     file),
                                         std::format(" verliert den Platz in diesem Spiel. Es wird vorher gespeichert, "
                                                     "als {}. Was wird aus dem Reich?",
                                                     file)),
               answers, [&session, empire](std::size_t option) {
                   const auto now = seat_of(session, empire);
                   HostedGame* const game = hosted(session);
                   if (game == nullptr || !now || now->buttons.remove != Block::none) {
                       return ui::Transition::pop();
                   }
                   if (const auto kept = keep_before_removal(session); !kept) {
                       return cannot_open(session, kept.error());  // nobody is removed without the save
                   }
                   const auto becomes = static_cast<Removed>(option);
                   OPENMOO2_LOG_INFO("app", "the person of empire {} is removed; what becomes of it: {}", empire,
                                     option);
                   const auto who = static_cast<sim::PlayerId>(empire);
                   game->host()->take_back(who);  // first: it also ends a turn in which they sit there
                   if (becomes != Removed::waits) {
                       const auto result = issue_command(
                           session,
                           {.player = who,
                            .order = becomes == Removed::computer ? character_of(session, empire) : sim::LeaveGame{}});
                       if (result.ok()) {
                           return ui::Transition::pop();
                       }
                       game->host()->give_away(who);  // the seat is free then
                       return cannot_open(session, result.message);
                   }
                   game->host()->give_away(who);
                   return ui::Transition::pop();
               });
}

// MINE: from now on the seat is played at this computer.
void take_here(Session& session, std::uint16_t empire) {
    const auto seat = seat_of(session, empire);
    if (seat && seat->buttons.mine == Block::none) {
        OPENMOO2_LOG_INFO("app", "empire {} is played at this computer from now on", empire);
        hosted(session)->host()->take_back(static_cast<sim::PlayerId>(empire));
    }
}

void offer_anew(Session& session, std::uint16_t empire) {
    const auto seat = seat_of(session, empire);
    if (seat && seat->buttons.new_code == Block::none) {
        (void)hosted(session)->host()->offer_anew(static_cast<sim::PlayerId>(empire));
    }
}

// ---- playing for somebody (S186) ----

std::vector<NetRoom::Seat> without_a_person(const Session& session) {
    HostedGame* const game = hosted(session);
    std::vector<NetRoom::Seat> out = game != nullptr ? game->waiting_room().seats : std::vector<NetRoom::Seat>{};
    std::erase_if(out, [](const NetRoom::Seat& seat) { return seat.buttons.play_for != Block::none; });
    return out;
}

ui::Transition ask_play_for(Session& session, const NetRoom::Seat& seat) {
    const bool free = seat.who == NetRoom::Who::free;
    const std::string title = words(session, "Play for somebody", "Jemanden vertreten");
    const std::string text =
        (free
             ? words(session, "Nobody has the seat of ", "Niemand hat den Platz von ") + seat.person.name +
                   words(session, ". If you play it, you see everything of this empire, until somebody takes the seat.",
                         ". Spielst du ihn, dann siehst du alles von diesem Reich, bis jemand den Platz einnimmt.")
             : seat.person.name +
                   words(session,
                         " is gone. If you play for them, you see everything of their empire. They get the seat again "
                         "when they come back, and read in which turns you played.",
                         " ist nicht da. Spielst du dafür, dann siehst du alles von diesem Reich. Beim Zurückkommen "
                         "ist der Platz wieder da, und es steht dort, in welchen Runden du gespielt hast."));
    return ask(session, title, text, {words(session, "Play for ", "Spielen für ") + seat.person.name},
               [&session, empire = seat.person.empire](std::size_t /*option*/) {
                   const auto now = seat_of(session, empire);
                   if (now && now->buttons.play_for == Block::none) {
                       (void)hosted(session)->host()->play_here(empire, true);
                   }
                   return ui::Transition::pop();
               });
}

// With several who are gone he chooses first.
ui::Transition choose_play_for(Session& session) {
    const std::vector<NetRoom::Seat> seats = without_a_person(session);
    if (seats.empty()) {
        return ui::Transition::stay();
    }
    if (seats.size() == 1) {
        return ask_play_for(session, seats.front());
    }
    std::vector<std::string> names;
    names.reserve(seats.size());
    for (const NetRoom::Seat& seat : seats) {
        names.push_back(seat.person.name);
    }
    return ask(session, words(session, "Play for somebody", "Jemanden vertreten"),
               words(session, "Whose empire do you want to play?", "Wessen Reich möchtest du spielen?"), names,
               [&session, seats](std::size_t option) { return ask_play_for(session, seats.at(option)); });
}

// ---- the room ----

// The first screen of the game: its waiting turn, or whoever is next.
ui::Transition begin_game(Session& session, const std::string& name) {
    HostedGame* const game = hosted(session);
    if (game == nullptr || game->waiting_room().begin != Block::none) {
        return ui::Transition::stay();
    }
    game->begin();
    if (session.turn) {
        return ui::Transition::restart(turn_screen(session, name)).fading(true, false);
    }
    auto next = open_next_player(session, name);
    if (!next) {
        game->host()->gather(true);
        return cannot_open(session, next.error());
    }
    return ui::Transition::restart(std::move(*next)).fading(true, false);
}

ui::Transition press_room(Session& session, const std::string& name, ui::NetRoomAction action,
                          std::optional<std::uint16_t> empire) {
    using Action = ui::NetRoomAction;
    HostedGame* const game = hosted(session);
    if (game == nullptr) {
        return ui::Transition::pop();
    }
    switch (action) {
        case Action::begin:
            return game->host()->gathers() ? begin_game(session, name) : ui::Transition::pop();
        case Action::settings:
            return open_menu_of_settings(session, false);
        case Action::close:
            return ask_close(session);
        case Action::remove:
            return empire ? ask_remove(session, *empire) : ui::Transition::stay();
        case Action::new_code:
            offer_anew(session, empire.value_or(sim::kMostEmpires));
            return ui::Transition::stay();
        case Action::mine:
            take_here(session, empire.value_or(sim::kMostEmpires));
            return ui::Transition::stay();
    }
    return ui::Transition::stay();
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> net_room_screen(Session& session, const std::string& name) {
    const auto look = [&session] {
        HostedGame* const game = hosted(session);
        return game != nullptr ? net_room_view(game->waiting_room(), game->place(), game->now(), session.language)
                               : ui::NetRoomView{};
    };
    auto art = ui::load_net_room_art(*session.assets, look().seats);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::NetRoomScreen>(
        std::move(*art), look, [&session, name](ui::NetRoomAction action, std::optional<std::uint16_t> empire) {
            return press_room(session, name, action, empire);
        })};
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_net_room(Session& session, const std::string& name) {
    if (!session.save || !session.assets || !session.new_net_game || !session.program_is_remake()) {
        return Unexpected<std::string>{"a network game needs a game of the Remake and a way to other computers"};
    }
    // Whoever sat elsewhere has the seat again by open().
    std::vector<sim::PlayerId> elsewhere;
    const std::vector<save::Seat> people = save::living_seats(*session.save);
    if (std::ranges::none_of(people, [&](const auto& seat) { return session.seats_elsewhere.contains(seat.empire); })) {
        for (std::size_t n = 1; n < people.size(); ++n) {
            elsewhere.push_back(static_cast<sim::PlayerId>(people[n].empire));
        }
    }
    leave_computer(session);
    auto game = session.new_net_game();
    const auto place = game->open(elsewhere, {}, true);
    if (!place) {
        OPENMOO2_LOG_ERROR("app", "the network game cannot be opened: {}", place.error());
        return Unexpected<std::string>{session.language == Language::german
                                           ? "Dieser Computer kann gerade kein Spiel für andere öffnen. Die Logdatei "
                                             "nennt den Grund."
                                           : "This computer cannot open a game for others now. The log file says why."};
    }
    session.net_game = std::move(game);
    auto screen = net_room_screen(session, name);
    if (!screen) {
        OPENMOO2_LOG_ERROR("app", "the room of the network game cannot be shown: {}", screen.error());
        session.net_game.reset();
    }
    return screen;
}

std::vector<ui::ConsoleButton> console_buttons(const Session& session) {
    HostedGame* const game = hosted(session);
    if (game == nullptr || game->host()->gathers()) {
        return {};
    }
    const auto asked = game->host()->asked();
    const std::array<bool, ui::kConsoleButtons> enabled{
        session.in_game && session.game_menu != nullptr, session.in_game, !without_a_person(session).empty(),
        asked && asked->question != 0 && game->now() - asked->since >= kNoWaitAfter};
    const auto words_of = console_words(session.language);
    std::vector<ui::ConsoleButton> out;
    for (std::size_t n = 0; n < words_of.size(); ++n) {
        out.push_back({.word = words_of[n], .enabled = enabled[n]});
    }
    return out;
}

ui::Transition press_console(Session& session, const std::string& name, ConsoleAction action) {
    const auto buttons = console_buttons(session);
    const auto number = static_cast<std::size_t>(action);
    if (number >= buttons.size() || !buttons[number].enabled) {
        return ui::Transition::stay();
    }
    switch (action) {
        case ConsoleAction::save:
            return session.game_menu();  // with the rows of the saves
        case ConsoleAction::room: {
            auto room = net_room_screen(session, name);
            return room ? ui::Transition::push(std::move(*room)) : cannot_open(session, room.error());
        }
        case ConsoleAction::play_for:
            return choose_play_for(session);
        case ConsoleAction::do_not_wait:
            OPENMOO2_LOG_INFO("app", "the person at this computer does not wait any longer for an answer");
            hosted(session)->host()->do_not_wait();
            return ui::Transition::stay();
    }
    return ui::Transition::stay();
}

void offer_console_buttons(Session& session, const std::string& name, ui::HandOverScreen& console) {
    if (hosted(session) == nullptr || !session.assets) {
        return;
    }
    std::shared_ptr<const ui::ButtonArt> face;
    if (const auto base = ui::load_multiplayer_art(*session.assets)) {
        if (auto button = ui::load_net_button_art(*session.assets, base->palette)) {
            face = std::move(*button);
        } else {
            OPENMOO2_LOG_WARN("app", "the console has no buttons: {}", button.error());
        }
    }
    console.offer(
        std::move(face), [&session] { return console_buttons(session); },
        [&session, name](std::size_t button) {
            return press_console(session, name, static_cast<ConsoleAction>(button));
        });
}

void room_gives_way(const Session& session, ui::ScreenStack& screens) {
    if (screens.empty() || screens.fading() || screens.top()->name() != "net-room" || screens.under() == nullptr) {
        return;
    }
    if (hosted(session) == nullptr || !screens.under()->waits_for_others()) {
        screens.request(ui::Transition::pop());
    }
}

}  // namespace openmoo2::app
