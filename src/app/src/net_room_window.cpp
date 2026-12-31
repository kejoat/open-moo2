// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The words of the room of a network game (net_room_window.hpp).
#include "net_room_window.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/app/game_list.hpp"

namespace openmoo2::app {
namespace {

using Who = NetRoom::Who;
using Block = NetRoom::Block;
using Action = ui::NetRoomAction;

// What is known of a person: a word, and below it something more.
struct Known {
    std::string_view en, de;
    std::string more{};
};

// How long somebody has been gone, in whole minutes.
std::string since(net::Millis away, bool german) {
    constexpr net::Millis kMinute = 60'000;
    const net::Millis minutes = std::max<net::Millis>(away, 0) / kMinute;
    if (minutes == 0) {
        return german ? "seit weniger als einer Minute" : "for less than a minute";
    }
    if (minutes == 1) {
        return german ? "seit einer Minute" : "for one minute";
    }
    return german ? std::format("seit {} Minuten", minutes) : std::format("for {} minutes", minutes);
}

Known known(const NetRoom::Seat& seat, net::Millis now, bool german) {
    const std::string gone = seat.gone_since ? since(now - *seat.gone_since, german) : std::string{};
    switch (seat.who) {
        case Who::free:
            return {"free", "frei", seat.code ? "Code " + *seat.code : std::string{}};
        case Who::mine:
            return {"mine", "hier", german ? "an diesem Computer" : "at this computer"};
        case Who::joining:
            return {"is joining", "kommt gerade", {}};
        case Who::here:
            return {"here", "da",
                    !seat.other_data ? std::string{}
                    : german         ? "hat andere Spieldaten"
                                     : "has other game data"};
        case Who::gone:
            return {"gone", "nicht da", gone};
        case Who::stand_in:
            return {"is played for", "wird vertreten", gone};
        case Who::back:
            return {"is back", "ist zurück", german ? "spielt ab der nächsten Runde" : "plays from the next turn on"};
    }
    return {"", "", {}};
}

}  // namespace

std::array<std::string, ui::kConsoleButtons> console_words(Language language) {
    if (language == Language::german) {
        return {"Speichern", "Raum", "Vertreten", "Nicht warten"};
    }
    return {"Save", "Room", "Play for", "Do not wait"};
}

std::string refusal_text(const NetRoom::Refusal& refusal, Language language) {
    const bool german = language == Language::german;
    std::string why;
    switch (refusal.why) {
        case net::Ended::other_version:
        case net::Ended::other_parts:
            for (const ListDifference& difference : refusal.differences) {
                why += (why.empty() ? "" : " ") + difference_text(difference, language);
            }
            break;
        case net::Ended::no_seat:
            why = german ? "Es ist kein Platz frei." : "No seat is free.";
            break;
        case net::Ended::full:
            why = german ? "Zu viele auf einmal wollten herein." : "Too many tried to join at once.";
            break;
        default:
            return {};  // a line that broke before anybody had said who they are
    }
    return (german ? "Jemand kam nicht herein. " : "Somebody could not join. ") + why;
}

ui::NetRoomView net_room_view(const NetRoom& room, const std::string& place, net::Millis now, Language language) {
    const bool german = language == Language::german;
    const auto words = [german](std::string_view en, std::string_view de) { return std::string{german ? de : en}; };
    ui::NetRoomView out;
    out.title = words("Game in the home network", "Spiel im Heimnetz");
    out.place = words("Address for the others:  ", "Adresse für die anderen:  ") + place;
    for (const NetRoom::Seat& seat : room.seats) {
        Known what = known(seat, now, german);
        ui::NetRoomView::Seat line{.empire = seat.person.empire,
                                   .race = seat.person.race_picture,
                                   .banner = seat.person.banner,
                                   .name = seat.person.name,
                                   .race_name = seat.person.race,
                                   .state = words(what.en, what.de),
                                   .more = std::move(what.more),
                                   .there = seat.who == Who::here || seat.who == Who::mine};
        // Each state has its own buttons; they are dark while a turn runs.
        const auto button = [&](Action action, std::string_view en, std::string_view de, Block block) {
            line.buttons.push_back({.action = action, .word = words(en, de), .enabled = block == Block::none});
        };
        if (seat.who == Who::here || seat.who == Who::gone) {
            button(Action::remove, "Remove", "Entfernen", seat.buttons.remove);
        }
        if (seat.who == Who::gone) {
            button(Action::new_code, "New code", "Neuer Code", seat.buttons.new_code);
        }
        if (seat.who == Who::free) {
            button(Action::mine, "Mine", "Hier spielen", seat.buttons.mine);
        }
        out.seats.push_back(std::move(line));
    }
    out.players = room.computers == 0 ? words("Without computer players", "Ohne Computerspieler")
                  : room.computers == 1
                      ? words("1 computer player", "1 Computerspieler")
                      : std::to_string(room.computers) + words(" computer players", " Computerspieler");
    // What the people have to know goes before what is only good to know.
    out.battles = room.unkept ? words("Seats not remembered: after a new start everybody needs a new code.",
                                      "Plätze nicht gemerkt: Nach einem Neustart braucht jeder einen neuen Code.")
                              : words("Battles with players at other computers are calculated.",
                                      "Kämpfe mit Spielern an anderen Computern werden berechnet.");
    for (const NetRoom::Refusal& refusal : room.refused) {  // the newest one that says something
        out.refused = refusal_text(refusal, language);
        if (!out.refused.empty()) {
            break;
        }
    }
    // Over the console of a game that runs the first button leads back, and so does Escape.
    out.escape = room.begun ? Action::begin : Action::close;
    out.buttons = {{{.action = Action::begin,
                     .word = room.begun ? words("Back", "Zurück") : words("Begin", "Beginnen"),
                     .enabled = room.begun || room.begin == Block::none},
                    {.action = Action::settings, .word = words("Settings", "Einstellungen"), .enabled = true},
                    {.action = Action::close, .word = words("Close the game", "Spiel schließen"), .enabled = true}}};
    return out;
}

}  // namespace openmoo2::app
