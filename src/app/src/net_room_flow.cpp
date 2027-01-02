// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the person at the computer that decides can do with a network game (net_room_flow.hpp). Every choice is looked
// at again when it is made: a guest may have come or gone while its box was open.
#include "net_room_flow.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

#include "alone_question.hpp"
#include "door_seat.hpp"
#include "game_inputs.hpp"
#include "net_room_window.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/empire_records.hpp"
#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/menus.hpp"
#include "openmoo2/app/net_address.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/new_game_data.hpp"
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

std::string cannot_listen(Language language) {
    return language == Language::german
               ? "Dieser Computer kann gerade kein Spiel für andere öffnen. Die Logdatei nennt den Grund."
               : "This computer cannot open a game for others now. The log file says why.";
}

}  // namespace

ui::Transition net_question(Session& session, std::string title, std::string text,
                            const std::vector<std::string>& answers,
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

namespace {

ui::Transition ask(Session& session, std::string title, std::string text, const std::vector<std::string>& answers,
                   std::function<ui::Transition(std::size_t)> choose) {
    return net_question(session, std::move(title), std::move(text), answers, std::move(choose));
}

// ---- closing the game ----

ui::Transition ask_close(Session& session) {
    HostedGame* const open = hosted(session);
    const bool made = open == nullptr || !open->next_game();
    return ask(
        session, words(session, "Close the game", "Spiel schließen"),
        made ? words(session,
                     "The game is saved, and the others are told that it is closed. You can load it again later.",
                     "Das Spiel wird gespeichert, und die anderen erfahren, dass es geschlossen ist. Du kannst es "
                     "später wieder laden.")
             : words(session, "The game has not begun, so nothing of it stays. The others are told that it is closed.",
                     "Das Spiel hat nicht begonnen, darum bleibt nichts davon. Die anderen erfahren, dass es "
                     "geschlossen ist."),
        {words(session, "Close the game", "Spiel schließen")}, [&session, made](std::size_t /*option*/) {
            const auto leave = [&session] {
                if (HostedGame* const game = hosted(session)) {
                    game->close_for_good();
                }
                return to_main_menu(session);
            };
            // Saved first, while it still says who sits elsewhere at this moment.
            return made && session.leave_saved ? session.leave_saved(leave) : leave();
        });
}

// ---- who may join (#2595) ----

ui::Transition open_there(Session& session, std::uint32_t address, bool others) {
    HostedGame* const game = hosted(session);
    if (game != nullptr) {
        if (const auto place = game->open_at(address, others); !place) {
            OPENMOO2_LOG_WARN("app", "CHANGE in the room of a network game: {}", place.error());
            if (!game->where().failed) {  // else the room itself says that nobody can join now
                session.data_notice = words(session, "This address cannot be used now. The game stays where it was.",
                                            "Diese Adresse geht gerade nicht. Das Spiel bleibt, wo es war.");
            }
        }
    }
    return ui::Transition::pop();
}

// Before people of other homes can come he reads what that means, in every game anew.
ui::Transition ask_others(Session& session) {
    return ask(session, words(session, "Other homes", "Andere Haushalte"),
               words(session,
                     std::format("Then every computer on the internet can knock here. Without a code nobody gets in. "
                                 "Your router has to pass on UDP port {} to this computer, and the others need the "
                                 "address of your router. In your next game this is off again.",
                                 kUsualPort),
                     std::format("Dann kann jeder Computer im Internet hier anklopfen. Ohne Code kommt niemand herein. "
                                 "Dein Router muss den UDP-Port {} an diesen Computer weiterleiten, und die anderen "
                                 "brauchen die Adresse deines Routers. Beim nächsten Spiel ist das wieder aus.",
                                 kUsualPort)),
               {words(session, "Let them join", "Beitreten lassen")}, [&session](std::size_t /*option*/) {
                   HostedGame* const game = hosted(session);
                   return open_there(session, game != nullptr ? game->where().chosen : 0, true);
               });
}

// CHANGE beside the address: another address of this computer, and the switch for other homes.
ui::Transition ask_who_may_join(Session& session) {
    HostedGame* const game = hosted(session);
    const HostedGame::Where where = game->where();
    std::vector<std::uint32_t> addresses;
    std::vector<std::string> answers;
    for (const std::uint32_t address : where.addresses) {
        if (address != where.chosen || where.lost || where.failed) {  // the box has pages for more
            addresses.push_back(address);
            answers.push_back(words(session, "Use the address ", "Nimm die Adresse ") + net::text_of_ipv4(address));
        }
    }
    answers.push_back(where.others ? words(session, "Only my home network again", "Wieder nur mein Heimnetz")
                                   : words(session, "People of other homes, too", "Auch Leute aus anderen Haushalten"));
    return ask(
        session, words(session, "Who may join", "Wer beitreten darf"),
        where.others
            ? words(
                  session,
                  "Whoever has a code can join, also from other homes, in this game only. If you switch it off, "
                  "whoever "
                  "has a seat stays until the line ends.",
                  "Wer einen Code hat, kann beitreten, auch aus anderen Haushalten, nur in diesem Spiel. Schaltest du "
                  "es aus, bleibt, wer schon einen Platz hat, bis die Verbindung endet.")
            : words(session, "Whoever has a code can join, but only in your home network.",
                    "Wer einen Code hat, kann beitreten, aber nur in deinem Heimnetz."),
        answers, [&session, addresses, others = where.others](std::size_t option) {
            if (option < addresses.size()) {
                return open_there(session, addresses[option], others);
            }
            const HostedGame* const now = hosted(session);
            return others ? open_there(session, now != nullptr ? now->where().chosen : 0, false) : ask_others(session);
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

// The same before the game is made: there is no empire yet and nothing to save. A seat without a person goes at once.
ui::Transition remove_before_game(Session& session, const NetRoom::Seat& seat) {
    const auto number = static_cast<sim::PlayerId>(seat.person.empire);
    HostedGame* const game = hosted(session);
    if (seat.who == NetRoom::Who::free || seat.who == NetRoom::Who::mine) {
        game->remove_seat(number);
        return ui::Transition::stay();
    }
    std::vector<std::string> answers{
        words(session, "The seat waits for somebody new", "Der Platz wartet auf jemand Neuen")};
    if (game->next_game()->can_remove(number)) {
        answers.push_back(words(session, "A computer player takes the seat", "Ein Computerspieler bekommt den Platz"));
    }
    const std::string who =
        seat.person.chosen ? seat.person.name : words(session, "Whoever sits there", "Wer dort sitzt");
    return ask(session, words(session, "Remove a player", "Jemanden entfernen"),
               who + words(session, " loses the seat. What becomes of it?", " verliert den Platz. Was wird daraus?"),
               answers, [&session, number](std::size_t option) {
                   const auto now = seat_of(session, number);
                   HostedGame* const there = hosted(session);
                   if (there == nullptr || !there->next_game() || !now || now->who == NetRoom::Who::mine) {
                       return ui::Transition::pop();
                   }
                   OPENMOO2_LOG_INFO("app", "the person of seat {} is removed; what becomes of it: {}", number, option);
                   if (option == 0) {
                       there->host()->take_back(number);
                       there->host()->give_away(number);
                   } else {
                       there->remove_seat(number);
                   }
                   return ui::Transition::pop();
               });
}

// REMOVE (S206): each time it is asked what becomes of the empire, and the game is saved before.
ui::Transition ask_remove(Session& session, std::uint16_t empire) {
    const auto seat = seat_of(session, empire);
    if (!seat || seat->buttons.remove != Block::none) {
        return ui::Transition::stay();
    }
    if (hosted(session)->next_game()) {
        return remove_before_game(session, *seat);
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
    return ask(
        session, words(session, "Remove a player", "Jemanden entfernen"),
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
            if (game == nullptr || !now || (now->buttons.remove != Block::none && now->who != NetRoom::Who::free)) {
                return ui::Transition::pop();
            }
            if (const auto kept = keep_before_removal(session); !kept) {
                return cannot_open(session, kept.error());  // nobody is removed without the save
            }
            const auto becomes = static_cast<Removed>(option);
            OPENMOO2_LOG_INFO("app", "the person of empire {} is removed; what becomes of it: {}", empire, option);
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

// ---- the races of a new game ----

ui::Transition back_to_room(Session& session) {
    auto room = net_room_screen(session, session.save_name);
    return room ? ui::Transition::replace(std::move(*room)) : cannot_open(session, room.error());
}

ui::Transition choose_race_here(const Options& options, Session& session, sim::PlayerId seat);

// The person at this computer has chosen for a seat. Somebody else may have taken the race or the banner meanwhile.
ui::Transition chosen_here(const Options& options, Session& session, sim::PlayerId seat,
                           const std::shared_ptr<HotseatHumans>& humans, const NewGameChoices& choice) {
    using Verdict = GameToBe::Verdict;
    HostedGame* const game = hosted(session);
    if (game == nullptr || !game->next_game()) {
        return to_main_menu(session);
    }
    const auto now = seat_of(session, seat);
    const Verdict verdict =
        now && now->buttons.choose == Block::none ? game->next_game()->choose(seat, choice) : Verdict::no_seat;
    if (const std::string why = verdict_text(verdict, session.language); !why.empty()) {
        session.data_notice = render::utf8_to_font_text(why);
    }
    if (verdict == Verdict::banner_gone) {
        humans->chosen = game->next_game()->others(seat);
        return choose_other_banner(options, session, humans, choice);
    }
    return verdict == Verdict::race_gone ? choose_race_here(options, session, seat) : back_to_room(session);
}

// CHOOSE and MINE: the pages of a new game for a person at this computer, and back to the room. What the others have
// taken is dark.
ui::Transition choose_race_here(const Options& options, Session& session, sim::PlayerId seat) {
    HostedGame* const game = hosted(session);
    auto humans = std::make_shared<HotseatHumans>();
    humans->settings = game->next_game()->settings();
    humans->chosen = game->next_game()->others(seat);
    humans->network = true;
    humans->leave = [&session] { return back_to_room(session); };
    humans->done = [&options, &session, seat, pages = std::weak_ptr{humans}](const NewGameChoices& choice) {
        const auto own = pages.lock();
        return own ? chosen_here(options, session, seat, own, choice) : back_to_room(session);
    };
    return choose_next_human(options, session, std::move(humans));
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
    if (!seat || seat->buttons.new_code != Block::none) {
        return;
    }
    HostedGame* const game = hosted(session);
    if (seat->who == NetRoom::Who::mine) {  // MINE is taken back: the seat waits for somebody elsewhere again
        game->next_game()->forget(static_cast<sim::PlayerId>(empire));
        game->host()->give_away(static_cast<sim::PlayerId>(empire));
        game->host()->look_anew();
    } else {
        (void)game->host()->offer_anew(static_cast<sim::PlayerId>(empire));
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
                         " ist nicht da. Vertrittst du diese Person, dann siehst du alles von ihrem Reich. Sie bekommt "
                         "den Platz "
                         "beim Zurückkommen wieder und liest, in welchen Spielzügen du gespielt hast."));
    return ask(session, title, text, {words(session, "Play for ", "Vertreten: ") + seat.person.name},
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

// BEGIN of a new game: now it is made, with the choices of all.
ui::Transition make_game(Session& session) {
    auto first = hosted(session)->make();
    if (!first) {
        OPENMOO2_LOG_WARN("app", "the network game cannot be made, the room stays: {}", first.error());
        tell_data_stop(session, DataStop::start, first.error());
        return ui::Transition::stay();
    }
    return ui::Transition::restart(std::move(*first)).fading(true, false);
}

// The buttons of a room whose game is not made yet; `options`: those of the program.
ui::Transition press_before_game(const Options& options, Session& session, ui::NetRoomAction action,
                                 std::optional<std::uint16_t> empire) {
    using Action = ui::NetRoomAction;
    HostedGame* const game = hosted(session);
    const auto seat = empire ? seat_of(session, *empire) : std::nullopt;
    switch (action) {
        case Action::begin:
            return make_game(session);
        case Action::add:
            game->add_seat();
            return ui::Transition::stay();
        case Action::mine:
            if (!seat || seat->buttons.mine != Block::none) {
                return ui::Transition::stay();
            }
            take_here(session, *empire);
            return choose_race_here(options, session, static_cast<sim::PlayerId>(*empire));
        case Action::choose:
            return seat && seat->buttons.choose == Block::none
                       ? choose_race_here(options, session, static_cast<sim::PlayerId>(*empire))
                       : ui::Transition::stay();
        default:
            return ui::Transition::stay();
    }
}

ui::Transition press_room(Session& session, const std::string& name, ui::NetRoomAction action,
                          std::optional<std::uint16_t> empire) {
    using Action = ui::NetRoomAction;
    HostedGame* const game = hosted(session);
    if (game == nullptr) {
        return ui::Transition::pop();
    }
    if (game->next_game() &&
        (action == Action::begin || action == Action::add || action == Action::mine || action == Action::choose)) {
        return session.new_game_options != nullptr
                   ? press_before_game(*session.new_game_options, session, action, empire)
                   : ui::Transition::stay();
    }
    switch (action) {
        case Action::add:
        case Action::choose:
            return ui::Transition::stay();  // only before the game is made
        case Action::begin:
            return game->host()->gathers() ? begin_game(session, name) : ui::Transition::pop();
        case Action::settings:
            return open_menu_of_settings(session, false);
        case Action::close:
            return ask_close(session);
        case Action::who:
            return game->waiting_room().can_change ? ask_who_may_join(session) : ui::Transition::stay();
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

// The banner of somebody who has chosen while the room is open.
ui::NetRoomScreen::ArtFor room_art_source(Session& session) {
    return [&session](const std::vector<ui::NetRoomView::Seat>& seats) -> std::shared_ptr<const ui::NetRoomArt> {
        auto art = ui::load_net_room_art(*session.assets, seats);
        if (!art) {
            OPENMOO2_LOG_WARN("app", "the room shows no new banner: {}", art.error());
            return nullptr;
        }
        return std::move(*art);
    };
}

// ---- the room at the computer of a guest ----

// The game this program has joined; null at any other.
JoinedGame* joined(const Session& session) {
    auto* const game = dynamic_cast<JoinedGame*>(session.net_game.get());
    return game != nullptr && !game->over() ? game : nullptr;
}

ui::Transition back_to_joined_room(Session& session, const std::string& name) {
    auto room = joined_room_screen(session, name);
    return room ? ui::Transition::replace(std::move(*room)) : cannot_open(session, room.error());
}

// What the others have, for the pages: dark there. Only the numbers count.
std::shared_ptr<HotseatHumans> pages_of_guest(Session& session, const std::string& name) {
    const RoomWord& room = *joined(session)->room();
    auto humans = std::make_shared<HotseatHumans>();
    humans->settings = room.game->settings;
    humans->network = true;
    for (const RoomWord::Seat& seat : room.seats) {
        if (seat.number != room.you && seat.chosen) {
            humans->chosen.push_back({.race = seat.race_picture, .banner = seat.banner});
        }
    }
    humans->leave = [&session, name] { return back_to_joined_room(session, name); };
    humans->done = [&session, name](const NewGameChoices& choice) {
        if (JoinedGame* const game = joined(session)) {
            game->choose(choice);
        }
        return back_to_joined_room(session, name);
    };
    return humans;
}

// The pages of a new game with the rules that it has at the other computer: the prices and the budget of a race.
ui::Transition choose_race_as_guest(Session& session, const std::string& name) {
    JoinedGame* const game = joined(session);
    if (game == nullptr || !game->room() || !game->room()->game || session.new_game_options == nullptr) {
        return ui::Transition::stay();
    }
    RuleChangeLines changes{game->room()->game->race_changes};
    if (const std::string fault = session.rules ? session.rules.fault(changes) : std::string{"no rule tables"};
        !fault.empty()) {
        return cannot_open(session, "the prices of the races in this game: " + fault);
    }
    session.new_game_rule_options = game->guest().switches();
    session.new_game_mods = {.changes = std::move(changes)};
    return choose_next_human(*session.new_game_options, session, pages_of_guest(session, name));
}

// What the room of a guest does by itself: the console when the game begins, and the pages again when somebody else was
// faster with the race or the banner.
ui::Transition joined_room_goes_on(Session& session, const std::string& name) {
    JoinedGame* const game = joined(session);
    if (game == nullptr) {
        return ui::Transition::stay();
    }
    if (game->guest().here() && !game->guest().room() && game->guest().turn() && !game->guest().turn()->gathers &&
        game->may_change()) {
        game->note_change();
        return ui::Transition::replace(others_play_screen(session, name)).fading(true, false);
    }
    const auto verdict = game->guest().take_verdict();
    if (!verdict || *verdict == GameToBe::Verdict::taken) {
        return ui::Transition::stay();
    }
    session.data_notice = render::utf8_to_font_text(verdict_text(*verdict, session.language));
    if (*verdict == GameToBe::Verdict::banner_gone && session.new_game_options != nullptr && game->room() &&
        game->room()->game) {
        return choose_other_banner(*session.new_game_options, session, pages_of_guest(session, name), game->chosen());
    }
    return choose_race_as_guest(session, name);
}

ui::Transition ask_leave(Session& session) {
    return ask(session, words(session, "Leave the game", "Spiel verlassen"),
               words(session, "Your seat stays yours: join again at the same address to come back to it.",
                     "Dein Platz bleibt dir: Tritt unter derselben Adresse wieder bei, dann hast du ihn wieder."),
               {words(session, "Leave the game", "Spiel verlassen")}, [&session](std::size_t /*option*/) {
                   JoinedGame* const game = joined(session);
                   return game != nullptr ? game->leave() : to_main_menu(session);
               });
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> joined_room_screen(Session& session, const std::string& name) {
    const auto look = [&session] {
        JoinedGame* const game = joined(session);
        if (game == nullptr || !game->room()) {
            return ui::NetRoomView{};
        }
        GuestRoom room{.word = *game->room(),
                       .place = game->place(),
                       .people = [&session](std::uint8_t picture) { return people_name(session, picture); },
                       .letters = names_language(session),
                       .waits = game->guest().choice_waits()};
        if (room.word.game) {
            room.settings = data_name(session, new_game_words(session, room.word.game->settings));
        }
        return guest_room_view(room, session.language);
    };
    const ui::NetRoomView first = look();
    auto art = ui::load_net_room_art(*session.assets, first.seats);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto screen = std::make_unique<ui::NetRoomScreen>(
        std::move(*art), look, [&session, name](ui::NetRoomAction action, std::optional<std::uint16_t> /*seat*/) {
            switch (action) {
                case ui::NetRoomAction::choose:
                    return choose_race_as_guest(session, name);
                case ui::NetRoomAction::settings:
                    return open_menu_of_settings(session, false);
                case ui::NetRoomAction::close:
                    return ask_leave(session);
                default:
                    return ui::Transition::stay();
            }
        });
    screen->set_art_source(room_art_source(session));
    screen->watch([&session, name] { return joined_room_goes_on(session, name); });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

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
    auto room = std::make_unique<ui::NetRoomScreen>(
        std::move(*art), look, [&session, name](ui::NetRoomAction action, std::optional<std::uint16_t> empire) {
            return press_room(session, name, action, empire);
        });
    room->set_art_source(room_art_source(session));
    return std::unique_ptr<ui::Screen>{std::move(room)};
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
    session.net_game.reset();  // one of before gives the port back first
    auto game = session.new_net_game();
    const auto place = game->open(elsewhere, true);
    if (!place) {
        OPENMOO2_LOG_ERROR("app", "the network game cannot be opened: {}", place.error());
        return Unexpected<std::string>{cannot_listen(session.language)};
    }
    session.net_game = std::move(game);
    auto screen = net_room_screen(session, name);
    if (!screen) {
        OPENMOO2_LOG_ERROR("app", "the room of the network game cannot be shown: {}", screen.error());
        session.net_game.reset();
    }
    return screen;
}

Expected<std::unique_ptr<ui::Screen>, std::string> gather_in_room(const Options& options, Session& session,
                                                                  std::shared_ptr<GameToBe> next,
                                                                  const NewGameChoices& first) {
    if (!session.new_net_game || !session.assets) {
        return Unexpected<std::string>{"there is no way to other computers"};
    }
    if (const auto verdict = next->choose(0, first); verdict != GameToBe::Verdict::taken) {
        return Unexpected<std::string>{verdict_text(verdict, session.language)};
    }
    session.net_game.reset();  // one of before gives the port back first
    auto game = session.new_net_game();
    if (const auto place = game->open_for(std::move(next)); !place) {
        OPENMOO2_LOG_ERROR("app", "no room for a new network game: {}", place.error());
        return Unexpected<std::string>{cannot_listen(session.language)};
    }
    session.net_game = std::move(game);
    session.new_game_options = &options;
    session.save_name = "network game";
    auto screen = net_room_screen(session, session.save_name);
    if (!screen) {
        OPENMOO2_LOG_ERROR("app", "the room of the network game cannot be shown: {}", screen.error());
        session.net_game.reset();
    }
    return screen;
}

ui::Transition open_room_for_new_game(const Options& options, Session& session, const sim::NewGameSettings& settings,
                                      const NewGameChoices& first) {
    const auto data = content::load_new_game_data(*session.files);
    if (!data) {
        return cannot_open(session, data.error());
    }
    sim::NewGameSettings chosen = settings;
    chosen.tactical_combat = false;    // battles between computers are calculated
    std::vector<std::string> changes;  // of the tables of the races: everybody's sheet has the prices of this game
    std::ranges::copy_if(session.new_game_mods.changes.lines(), std::back_inserter(changes),
                         [](const std::string& line) { return line.starts_with(kRaceTables); });
    auto next =
        std::make_shared<GameToBe>(chosen,
                                   GameToBe::Measure{.costs = new_game_race_rules(session),
                                                     .limits = sim::race_limits_of(session.new_game_rule_options),
                                                     .races = data->picks,
                                                     .race_changes = std::move(changes)},
                                   [&options, &session, chosen](std::span<const NewGameChoices> people) {
                                       return start_new_game(options, session, chosen, people);
                                   });
    auto room = gather_in_room(options, session, std::move(next), first);
    if (!room) {
        session.data_notice = render::utf8_to_font_text(room.error());
        return to_main_menu(session);
    }
    return ui::Transition::restart(std::move(*room)).fading(true, false);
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
    const bool guest = joined(session) != nullptr;
    if ((!guest && hosted(session) == nullptr) || !session.assets) {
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
    if (guest) {  // before his first map there is no menu of a game that leads out of it
        console.offer(
            std::move(face),
            [&session] {
                return joined(session) != nullptr
                           ? std::vector<ui::ConsoleButton>{{.word = leave_word(session.language), .enabled = true}}
                           : std::vector<ui::ConsoleButton>{};
            },
            [&session](std::size_t /*button*/) { return ask_leave(session); });
        return;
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
