// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The words of the room of a network game (net_room_window.hpp).
#include "net_room_window.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/net_address.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/net/word_door.hpp"
#include "openmoo2/render/text.hpp"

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
            return {"free", "frei", {}};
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
            return {"is back", "ist zurück",
                    german ? "spielt ab dem nächsten Spielzug" : "plays from the next turn on"};
    }
    return {"", "", {}};
}

// The title says at once whether only the home network can come in.
std::string title_of(bool others, bool german) {
    if (others) {
        return german ? "Spiel übers Internet" : "Game over the internet";
    }
    return german ? "Spiel im Heimnetz" : "Game in the home network";
}

std::string computers_text(int count, bool random, bool german) {
    if (random) {
        return german ? "Zufällig viele Computerspieler" : "A random number of computer players";
    }
    if (count == 0) {
        return german ? "Ohne Computerspieler" : "Without computer players";
    }
    if (count == 1) {
        return german ? "1 Computerspieler" : "1 computer player";
    }
    return std::format("{} {}", count, german ? "Computerspieler" : "computer players");
}

// A difference as the host reads it: it names what the host has, and of the guest's program only version and build.
std::string for_the_host(const ListDifference& d, Language language) {
    using What = ListDifference::What;
    const bool german = language == Language::german;
    switch (d.what) {
        case What::program:
            return plain_program(d.guest) ? difference_text(d, language)
                   : german ? std::format("Ihr habt verschiedene Versionen von OpenMOO2: Der Gastgeber hat {}.", d.host)
                            : std::format("You have different versions of OpenMOO2: the host has {}.", d.host);
        case What::rules:
            return german ? std::format("Ihr habt verschiedene Regeltabellen: Der Gastgeber hat {}.", d.host)
                          : std::format("You have different rule tables: the host has {}.", d.host);
        case What::mod_extra:
            return german ? "Der Gast hat einen Mod an, den der Gastgeber nicht hat."
                          : "The guest has a mod on that the host has not.";
        case What::mod_other:
            return german ? std::format("Der Gast hat eine andere Fassung des Mods {}: Der Gastgeber hat {}.", d.id,
                                        d.host)
                          : std::format("The guest has another version of the mod {}: the host has {}.", d.id, d.host);
        case What::campaign:
            if (d.host.empty()) {
                return german ? "Der Gast hat eine Kampagne an, der Gastgeber nicht."
                              : "The guest has a campaign on, the host has not.";
            }
            return german
                       ? std::format("Der Gast hat die Kampagne {} nicht wie der Gastgeber ({}).", d.id, d.host)
                       : std::format("The guest does not have the campaign {} as the host has it ({}).", d.id, d.host);
        default:
            return difference_text(d, language);  // names what the host has, or nothing
    }
}

}  // namespace

std::string verdict_text(GameToBe::Verdict verdict, Language language) {
    using Verdict = GameToBe::Verdict;
    const bool german = language == Language::german;
    switch (verdict) {
        case Verdict::taken:
            return {};
        case Verdict::race_gone:
            return german ? "Dieses Volk hat inzwischen jemand anders gewählt. Bitte wähle ein anderes."
                          : "Somebody else has chosen this race meanwhile. Please choose another one.";
        case Verdict::banner_gone:
            return german ? "Dieses Banner hat inzwischen jemand anders gewählt. Bitte wähle ein anderes."
                          : "Somebody else has chosen this banner meanwhile. Please choose another one.";
        case Verdict::impossible:
            return german ? "Diese Wahl geht in diesem Spiel nicht. Bitte wähle noch einmal."
                          : "This choice is not possible in this game. Please choose again.";
        case Verdict::no_seat:
            return german ? "Diesen Platz gibt es nicht mehr." : "This seat is gone.";
    }
    return {};
}

bool plain_program(std::string_view words) {
    constexpr std::string_view kBetween = " build ";
    const std::size_t at = words.find(kBetween);
    const auto only = [](std::string_view part, std::string_view signs) {
        return !part.empty() && part.find_first_not_of(signs) == std::string_view::npos;
    };
    return at != std::string_view::npos && only(words.substr(0, at), "0123456789.") &&
           only(words.substr(at + kBetween.size()), "0123456789abcdef");
}

std::array<std::string, ui::kConsoleButtons> console_words(Language language) {
    if (language == Language::german) {
        return {"Speichern", "Raum", "Vertreten", "Nicht warten"};
    }
    return {"Save", "Room", "Play for", "Do not wait"};
}

std::string leave_word(Language language) {
    return language == Language::german ? "Verlassen" : "Leave";
}

std::string refusal_text(const NetRoom::Refusal& refusal, Language language) {
    const bool german = language == Language::german;
    std::string why;
    switch (refusal.why) {
        case net::Ended::other_version:
        case net::Ended::other_parts:
            for (const ListDifference& difference : refusal.differences) {
                why += (why.empty() ? "" : " ") + for_the_host(difference, language);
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
    out.title = title_of(room.others, german);
    // The address at home is none for people of other homes: they need the one of the router.
    const auto address = typed_address(place);
    const bool only_home = room.others && address && address->reach() != net::Reach::others;
    const bool nowhere = room.lost || room.failed || room.alone;
    out.place = nowhere ? words("Address for the others:  none now", "Adresse für die anderen:  gerade keine")
                        : (only_home ? words("Address in your home network:  ", "Adresse in deinem Heimnetz:  ")
                                     : words("Address for the others:  ", "Adresse für die anderen:  ")) +
                              place;
    if (room.can_change) {
        out.place_button = {.action = Action::who, .word = words("Change", "Ändern")};
    }
    bool free_codes = false, closed = false;
    int guessed = 0;  // the most wrong codes of one seat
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
        if (!seat.person.chosen) {
            line.name = render::utf8_to_font_text(words("No race yet", "Noch kein Volk"));
            line.no_banner = true;
        }
        if (seat.code) {
            // What is to be read out stands in the large letters, in two groups of four.
            const std::string code = seat.code->substr(0, 4) + " " + seat.code->substr(4);
            free_codes = true;
            if (seat.who == Who::free) {
                line.more = line.state;
                line.state = code;
            } else {
                line.more = "Code " + code;
            }
        } else if (seat.closed) {
            line.state = words("closed", "zu");
        }
        if (seat.closed || seat.wrong_codes >= net::WordHost::kWarnFrom) {
            guessed = std::max(guessed, seat.wrong_codes);
            closed = closed || seat.closed;
            line.more = std::format("{} {}", seat.wrong_codes, words("wrong codes", "falsche Codes"));
        }
        // Each state has its own buttons; they are dark while a turn runs.
        const auto button = [&](Action action, std::string_view en, std::string_view de, Block block) {
            line.buttons.push_back({.action = action, .word = words(en, de), .enabled = block == Block::none});
        };
        if (room.to_be && seat.who == Who::mine) {
            button(Action::choose, "Race", "Volk", seat.buttons.choose);
        }
        // Before the game is made a computer player can have the place of any seat but the first.
        if ((seat.who != Who::free && seat.who != Who::mine) || (room.to_be && seat.buttons.remove != Block::mine)) {
            button(Action::remove, "Remove", "Entfernen", seat.buttons.remove);
        }
        if (seat.closed) {
            button(Action::new_code, "Offer again", "Neu anbieten", seat.buttons.new_code);
        } else if (seat.who == Who::mine ? room.to_be && seat.buttons.new_code == Block::none
                                         : seat.who != Who::here && seat.who != Who::back) {
            button(Action::new_code, "New code", "Neuer Code", seat.buttons.new_code);
        }
        if (seat.who == Who::free) {
            button(Action::mine, "Mine", "Hier spielen", seat.buttons.mine);
        }
        out.seats.push_back(std::move(line));
    }
    // Of a game that is made nobody knows any more whether the number was to stay a secret (#705).
    out.players = room.to_be ? computers_text(room.computers, room.random, german) : std::string{};
    // What the people have to know goes before what is only good to know.
    out.battles =
        room.alone        ? words("This computer is in no network now, so nobody else can join.",
                                  "Dieser Computer ist gerade in keinem Netz, darum kann niemand beitreten.")
        : room.lost       ? words("Nobody can join now: choose an address of this computer with CHANGE.",
                                  "Gerade kann niemand beitreten: Wähle mit ÄNDERN eine Adresse dieses Computers.")
        : room.failed     ? words("Nobody can join now: the address cannot be used yet. It is tried again.",
                                  "Gerade kann niemand beitreten: Die Adresse geht noch nicht. Neuer Versuch folgt.")
        : room.moved      ? words("This computer has a new address. Tell it to the others.",
                                  "Dieser Computer hat eine neue Adresse. Sag sie den anderen.")
        : room.shut       ? words("Another game: people of other homes cannot join until you allow it again.",
                                  "Ein anderes Spiel: Andere Haushalte können erst beitreten, wenn du es erlaubst.")
        : room.may_return ? words("Seats not remembered: whoever you removed may be back after a new start.",
                                  "Plätze nicht gemerkt: Entfernte können nach einem Neustart wieder da sein.")
        : room.unkept     ? words("Seats not remembered: after a new start everybody needs a new code.",
                                  "Plätze nicht gemerkt: Nach einem Neustart braucht jeder einen neuen Code.")
        : closed          ? words("Too many wrong codes: that seat takes nobody until you offer it again.",
                                  "Zu viele falsche Codes: Der Platz nimmt niemanden, bis du ihn neu anbietest.")
        : guessed > 0     ? words("Somebody is guessing codes. Nobody finds one in so few tries.",
                                  "Jemand rät Codes. In so wenigen Versuchen findet niemand einen.")
        : free_codes      ? words("Each code is for one seat. Read it out to the person who is to have it.",
                                  "Jeder Code gehört zu einem Platz. Lies ihn der Person vor, die ihn bekommt.")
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
    out.buttons = {{.action = Action::begin,
                    .word = room.begun ? words("Back", "Zurück") : words("Begin", "Beginnen"),
                    .enabled = room.begun || room.begin == Block::none},
                   {.action = Action::settings, .word = words("Settings", "Einstellungen"), .enabled = true},
                   {.action = Action::close, .word = words("Close the game", "Spiel schließen"), .enabled = true}};
    if (room.to_be) {
        out.buttons.insert(
            out.buttons.begin() + 1,
            {.action = Action::add, .word = words("One more seat", "Noch ein Platz"), .enabled = room.can_add});
    }
    return out;
}

ui::NetRoomView guest_room_view(const GuestRoom& room, Language language) {
    const bool german = language == Language::german;
    const auto words = [german](std::string_view en, std::string_view de) { return std::string{german ? de : en}; };
    using Sits = RoomWord::Who;
    ui::NetRoomView out;
    const auto address = typed_address(room.place);
    out.title = title_of(address && address->reach() == net::Reach::others, german);
    out.place = words("Joined at:  ", "Beigetreten bei:  ") + room.place;
    bool chosen = true;
    for (const RoomWord::Seat& seat : room.word.seats) {
        const bool his = seat.number == room.word.you;
        ui::NetRoomView::Seat line{.empire = seat.number,
                                   .race = seat.race_picture,
                                   .banner = seat.banner,
                                   .name = render::turned_name(seat.name, room.word.letters, room.letters),
                                   .race_name = !seat.chosen ? std::string{}
                                                : seat.race.empty()
                                                    ? (room.people ? room.people(seat.race_picture) : "")
                                                    : render::turned_name(seat.race, room.word.letters, room.letters),
                                   .there = seat.who == Sits::here || seat.who == Sits::host,
                                   .no_banner = !seat.chosen};
        if (!seat.chosen) {
            line.name = render::utf8_to_font_text(words("No race yet", "Noch kein Volk"));
        }
        switch (seat.who) {
            case Sits::free:
                line.state = words("free", "frei");
                break;
            case Sits::host:
                line.state = words("here", "da");
                line.more = words("at the computer that calculates", "am Computer, der rechnet");
                break;
            case Sits::joining:
                line.state = words("is joining", "kommt gerade");
                break;
            case Sits::here:
                line.state = words("here", "da");
                break;
            case Sits::gone:
                line.state = words("gone", "nicht da");
                break;
        }
        if (his) {
            chosen = seat.chosen;
            line.state = words("you", "du");
            line.more = room.waits ? words("your choice is on its way", "deine Wahl ist unterwegs")
                                   : words("at this computer", "an diesem Computer");
            if (room.word.game) {
                line.buttons.push_back(
                    {.action = Action::choose, .word = words("Race", "Volk"), .enabled = !room.waits});
            }
        }
        out.seats.push_back(std::move(line));
    }
    const bool random = room.word.game && room.word.game->settings.random_players;
    out.players = room.word.game ? computers_text(room.word.computers, random, german) : std::string{};
    out.battles = room.word.game ? room.settings
                                 : words("Battles with players at other computers are calculated.",
                                         "Kämpfe mit Spielern an anderen Computern werden berechnet.");
    out.refused = chosen ? words("The game begins when everybody is here.", "Das Spiel beginnt, wenn alle da sind.")
                         : words("Choose a race, a name and a banner. The game begins when everybody has done so.",
                                 "Wähle Volk, Namen und Banner. Das Spiel beginnt, wenn alle gewählt haben.");
    out.escape = Action::close;
    out.buttons = {{.action = Action::settings, .word = words("Settings", "Einstellungen"), .enabled = true},
                   {.action = Action::close, .word = words("Leave the game", "Spiel verlassen"), .enabled = true}};
    return out;
}

}  // namespace openmoo2::app
