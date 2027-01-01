// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Joining a network game out of the menu (net_join_flow.hpp).
#include "net_join_flow.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

#include "game_inputs.hpp"
#include "net_room_flow.hpp"
#include "net_windows.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/game_list.hpp"
#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/net_address.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/net_join_screen.hpp"

namespace openmoo2::app {
namespace {

// What the page knows between two looks at it; it goes with the screen.
struct JoinPage {
    Session& session;
    ui::NetJoinScreen* screen = nullptr;
    std::vector<SeatStore::Guest> seats{};  // the last ones whose address can be called, as they are shown
    std::string message{};
    bool busy = false;
    // As long as the page is open no crash report holds them (a pointer: one of these stays where it is made).
    std::shared_ptr<crash::StacksOnly> no_secret_in_a_report = std::make_shared<crash::StacksOnly>();
};

std::string say(const Session& session, std::string_view english, std::string_view german) {
    return std::string{session.language == Language::german ? german : english};
}

JoinedGame* called(const JoinPage& page) {
    return page.busy ? dynamic_cast<JoinedGame*>(page.session.net_game.get()) : nullptr;
}

std::shared_ptr<SeatStore> store_of(const Session& session) {
    return session.seats_file.empty() ? nullptr : std::make_shared<SeatStore>(session.seats_file);
}

// Only what can be an address is shown: nothing else of the file ever gets onto the screen.
void look_for_places(JoinPage& page) {
    page.seats.clear();
    const auto store = store_of(page.session);
    for (SeatStore::Guest& seat : store ? store->guest_seats() : std::vector<SeatStore::Guest>{}) {
        if (const auto address = typed_address(seat.place);
            address && page.seats.size() < ui::NetJoinScreen::kMostPlaces) {
            page.seats.push_back(std::move(seat));
        }
    }
}

ui::NetJoinView view_of(const JoinPage& page) {
    const Session& session = page.session;
    ui::NetJoinView out;
    out.title = say(session, "Join a game", "Spiel beitreten");
    out.address = say(session, "Address", "Adresse");
    out.code = say(session, "Code", "Code");
    out.last = say(session, "Joined last, one click is enough to come back", "Zuletzt beigetreten, ein Klick genügt");
    out.none = say(session, "The person who opens the game tells you its address and your code.",
                   "Adresse und Code nennt dir, wer das Spiel öffnet.");
    out.about = say(
        session, "The computer that opened the game calculates it and can see everything in it. It sees your address.",
        "Der Computer, der das Spiel geöffnet hat, berechnet es und kann alles darin sehen. Er sieht deine "
        "Adresse.");
    out.join = say(session, "Join", "Beitreten");
    out.cancel = say(session, "Cancel", "Abbrechen");
    out.message = page.message;
    out.busy = page.busy;
    for (const SeatStore::Guest& seat : page.seats) {
        const std::string date =
            seat.stardate == 0 ? say(session, "not begun yet", "noch nicht begonnen")
                               : say(session, "stardate ", "Sternzeit ") + stardate_text(session, seat.stardate, 0);
        out.places.push_back({.address = seat.place, .more = seat.host.empty() ? date : seat.host + ", " + date});
    }
    return out;
}

// One try. `of_before`: the key is the secret of a seat he has had there, and no code.
ui::Transition call(JoinPage& page, const NetAddress& address, const SeatKey& key, bool of_before) {
    Session& session = page.session;
    auto game = session.join_net_game ? session.join_net_game(address.text(), key) : nullptr;
    if (!game || !game->fault().empty()) {
        OPENMOO2_LOG_WARN("app", "the page to join calls nobody: {}", game ? game->fault() : "there is no way");
        page.message = say(session, "This computer cannot join a game now. The log file says why.",
                           "Dieser Computer kann gerade keinem Spiel beitreten. Die Logdatei nennt den Grund.");
        return ui::Transition::stay();
    }
    game->keep_seat_in(store_of(session), of_before);
    game->wait_at_door();
    session.net_game = std::move(game);
    page.busy = true;
    page.message = say(session, "Connecting ...", "Die Verbindung wird aufgebaut ...");
    OPENMOO2_LOG_INFO("app", "the player joins a network game, with a seat of before: {}", of_before);
    return ui::Transition::stay();
}

// Before an address outside of the home network is called he is asked, each time: whoever listens there sees his
// address on the internet (#2595).
ui::Transition call_or_ask(JoinPage& page, const NetAddress& address, const SeatKey& key, bool of_before) {
    Session& session = page.session;
    if (address.reach() != net::Reach::others) {
        return call(page, address, key, of_before);
    }
    const auto words = [&session](std::string_view english, std::string_view german) {
        return render::utf8_to_font_text(say(session, english, german));
    };
    return net_question(session, words("Another home", "Anderer Haushalt"),
                        words("This address is outside of your home network. The computer there sees your address on "
                              "the internet. Join only people you know.",
                              "Diese Adresse liegt außerhalb deines Heimnetzes. Der Computer dort sieht deine Adresse "
                              "im Internet. Tritt nur bei Leuten bei, die du kennst."),
                        {words("Join", "Beitreten")}, [&page, address, key, of_before](std::size_t /*option*/) {
                            (void)call(page, address, key, of_before);
                            return ui::Transition::pop();
                        });
}

ui::Transition press_join(JoinPage& page, const std::string& typed, const std::string& typed_code) {
    const auto address = typed_address(typed);
    if (!address || address->reach() == net::Reach::nobody) {
        page.message = say(page.session, "This is no address. It looks like 192.168.1.20 or 192.168.1.20:47624.",
                           "Das ist keine Adresse. Sie sieht aus wie 192.168.1.20 oder 192.168.1.20:47624.");
        return ui::Transition::stay();
    }
    if (!net::within(address->reach(), page.session.join_reach)) {
        page.message = say(page.session, "This program was started only for games on this computer.",
                           "Dieses Programm wurde nur für Spiele auf diesem Computer gestartet.");
        return ui::Transition::stay();
    }
    // A code goes before a seat of an earlier game at this address: whoever types one has just got it.
    if (typed_code.find_first_not_of(" -") != std::string::npos) {
        const auto code = net::known_from_word(typed_code);
        if (!code) {
            page.message = say(page.session, "This is no code. A code has eight letters.",
                               "Das ist kein Code. Ein Code hat acht Buchstaben.");
            page.screen->ask_code();
            return ui::Transition::stay();
        }
        return call_or_ask(page, *address, *code, false);
    }
    const auto store = store_of(page.session);
    if (const auto known = store ? store->seat_at(address->text()) : std::nullopt) {
        return call_or_ask(page, *address, *known, true);
    }
    page.message = say(page.session, "Please type your code, too. The person who opened the game reads it out to you.",
                       "Bitte gib auch deinen Code ein. Wer das Spiel geöffnet hat, liest ihn dir vor.");
    page.screen->ask_code();
    return ui::Transition::stay();
}

ui::Transition press_place(JoinPage& page, std::size_t place) {
    if (place >= page.seats.size()) {
        return ui::Transition::stay();
    }
    const SeatStore::Guest seat = page.seats[place];
    page.screen->type(seat.place);
    const auto address = typed_address(seat.place);
    return address && net::within(address->reach(), page.session.join_reach)
               ? call_or_ask(page, *address, seat.secret, true)
               : press_join(page, seat.place, {});
}

// The line goes, and nobody at the other end waits for it.
void hang_up(JoinPage& page) {
    page.busy = false;
    page.session.net_game.reset();
    look_for_places(page);
}

// In every tick: he is in, or the page says why not.
ui::Transition look_at_door(JoinPage& page) {
    Session& session = page.session;
    if (!page.busy) {
        return ui::Transition::stay();
    }
    JoinedGame* const game = called(page);
    if (game == nullptr || game->over()) {
        page.message.clear();
        hang_up(page);
        return ui::Transition::stay();
    }
    if (game->turned_away()) {
        page.message = why_not_connected(session, game->guest());
        if (game->guest().ended() == net::Ended::wrong_code) {
            page.screen->ask_code();
        } else if (game->guest().secret() != SeatKey{}) {
            page.screen->type_code({});  // it has done its work: from now on the seat is his without one
        }
        hang_up(page);
        return ui::Transition::stay();
    }
    const auto& turn = game->guest().turn();
    if (!game->guest().here() || !turn || (turn->gathers && !game->guest().room())) {
        return ui::Transition::stay();
    }
    game->come_in();
    if (!game->guest().differences().empty()) {  // such as other data: they can play together all the same
        session.data_notice =
            render::utf8_to_font_text(difference_text(game->guest().differences().front(), session.language));
    }
    const std::string name = "network game";
    if (turn->gathers) {
        if (auto room = joined_room_screen(session, name)) {
            return ui::Transition::restart(std::move(*room)).fading(true, false);
        }
    }
    return ui::Transition::restart(others_play_screen(session, name)).fading(true, false);
}

}  // namespace

Expected<std::unique_ptr<ui::Screen>, std::string> open_join_page(Session& session, const std::string& address) {
    if (!session.assets || !session.join_net_game || !session.program_is_remake()) {
        return Unexpected<std::string>{"the page to join needs the Remake and a way to other computers"};
    }
    auto art = ui::load_net_room_art(*session.assets, {});
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    auto page = std::make_shared<JoinPage>(JoinPage{.session = session});
    look_for_places(*page);
    const std::string first = !address.empty()       ? address
                              : !page->seats.empty() ? page->seats.front().place
                                                     : std::string{};
    auto screen = std::make_unique<ui::NetJoinScreen>(
        std::move(*art), first, [page] { return view_of(*page); },
        ui::NetJoinScreen::Acts{.join = [page](const std::string& typed,
                                               const std::string& code) { return press_join(*page, typed, code); },
                                .again = [page](std::size_t place) { return press_place(*page, place); },
                                .cancel =
                                    [page] {
                                        if (!page->busy) {
                                            return ui::Transition::pop().fading(true, true);
                                        }
                                        page->message.clear();
                                        hang_up(*page);
                                        return ui::Transition::stay();
                                    },
                                .next = [page] { return look_at_door(*page); }});
    page->screen = screen.get();
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

ui::Transition with_join_page(Session& session, ui::Transition menu, const std::string& address) {
    auto page = open_join_page(session, address);
    if (page && menu.kind == ui::Transition::Kind::restart && !menu.above) {
        menu.above = std::move(*page);
    } else if (!page) {
        OPENMOO2_LOG_WARN("app", "the page to join is not shown: {}", page.error());
    }
    return menu;
}

}  // namespace openmoo2::app
