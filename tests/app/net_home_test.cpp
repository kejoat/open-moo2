// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where a network game is open and who may come (#2595): the home network first, other homes only by a switch that is
// off in every new game, and what happens when this computer gets another address. Nothing here opens a port: the cards
// of the computer and the line are made up.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/alone_question.hpp"
#include "net_programs.hpp"
#include "openmoo2/net/address.hpp"

using namespace net_programs;
using net::Reach;

namespace {

constexpr std::uint32_t kHome = 0xC0A80114, kOtherCard = 0x0A000005, kBetweenHomes = 0x64400102, kNew = 0xC0A80120;
constexpr std::uint32_t kAlone = 0x7F000001, kFarAway = 0xCB007107;  // 127.0.0.1, and 203.0.113.7 for examples

// The program of Opened on a computer with network cards, and a door that only notes where it is open and for whom. As
// a real port, it is open for one game at a time.
struct AtHome {
    struct Door final : net::Connector {
        explicit Door(AtHome& h) : home(h) {}
        Expected<std::string, std::string> listen() override { return home.o.line->listen(); }
        void stop_listening() override {
            if (home.owner == this) {
                home.owner = nullptr;
                home.open = 0;
            }
        }
        std::unique_ptr<net::Connection> accept() override {
            return home.owner == this ? home.o.line->accept() : nullptr;
        }
        std::unique_ptr<net::Connection> connect(const std::string& /*place*/) override { return nullptr; }
        AtHome& home;
    };
    explicit AtHome(const std::string& folder, std::vector<net::Card> cards_) : cards(std::move(cards_)), o(folder, 2) {
        o.session->new_net_game = [this] {
            const auto door = std::make_shared<Door>(*this);
            auto game = std::make_shared<app::HostedGame>(*o.session, door, [this] { return o.now; }, counted_luck);
            game->keep_seats_in(o.store);
            game->know_lines(
                {.address = [this](const net::Connection&) { return net::origin_of(net::bytes_of_ipv4(from)); }});
            game->find_addresses({.cards =
                                      [this](Reach most) {
                                          ++looks;
                                          return net::own_cards(cards, most);
                                      },
                                  .open_at = [this, door = door.get()](std::uint32_t address, Reach most)
                                      -> Expected<std::string, std::string> {
                                      reach = most;
                                      if (address == broken || (owner != nullptr && owner != door)) {
                                          return Unexpected<std::string>{"the port is taken"};
                                      }
                                      open = address;
                                      owner = door;
                                      (void)o.line->listen();
                                      return net::text_of_ipv4(address) + ":47624";
                                  }});
            return game;
        };
    }
    [[nodiscard]] ui::NetRoomView view() {
        const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(o.host.screens->top());
        REQUIRE(room != nullptr);
        return room->view();
    }
    std::vector<net::Card> cards;
    Opened o;
    std::uint32_t from = kHome;  // where the next one comes from
    std::uint32_t open = 0, broken = 0;
    const void* owner = nullptr;  // whose port it is
    std::optional<Reach> reach{};
    int looks = 0;
};

// Whether nothing more comes over it: what was sent before the end can still be read.
bool ended(net::Connection& line) {
    while (line.receive()) {
    }
    return !line.open();
}

const std::vector<net::Card> kCards{{.address = kBetweenHomes, .gateway = true, .bits = 32},
                                    {.address = kHome, .gateway = true, .bits = 24},
                                    {.address = kOtherCard, .bits = 24},
                                    {.address = kFarAway, .gateway = true, .bits = 24}};
// A card that is always up, as a virtual machine or a company's network has it.
const net::Card kVirtual{.address = 0xAC1E1001, .gateway = true, .bits = 20};

}  // namespace

TEST_CASE(
    "network home: a game is open for the home network alone, other homes only by the switch, each time anew (#2595)",
    "[app][net]") {
    AtHome h("openmoo2-net-home-switch", kCards);
    h.o.open();
    CHECK(h.open == kHome);
    CHECK(h.reach == Reach::home);
    CHECK(h.o.game().place() == "192.168.1.20:47624");
    CHECK(h.view().title == "Game in the home network");
    CHECK(h.view().place.ends_with("192.168.1.20:47624"));
    // The address of a network between homes is no choice yet.
    CHECK(h.o.game().where().addresses == std::vector<std::uint32_t>{kHome, kOtherCard});

    // CHANGE, the second answer, and the question whether he means it. Escape: nothing has happened.
    h.o.press(Action::who);
    h.o.answers(1);
    h.o.round();
    h.o.escapes();
    h.o.rounds(3);
    CHECK_FALSE(h.o.game().where().others);
    CHECK(h.reach == Reach::home);
    REQUIRE(h.o.host.shown() == "net-room");
    h.o.press(Action::who);
    h.o.answers(1);
    h.o.round();
    h.o.answers(0);
    h.o.rounds(3);
    CHECK(h.o.game().where().others);
    CHECK(h.reach == Reach::others);
    CHECK(h.open == kHome);
    CHECK(h.o.game().where().addresses == std::vector<std::uint32_t>{kHome, kOtherCard, kBetweenHomes});
    REQUIRE(h.o.host.shown() == "net-room");
    CHECK(h.view().title == "Game over the internet");

    // Somebody of another home has a seat, and somebody else there says nothing. Off again: only the second one goes.
    h.from = kFarAway;
    Program& guest = h.o.joins();
    REQUIRE(h.o.who(1) == Who::here);
    const auto silent = h.o.line->connect("the next room");
    h.o.rounds(3);
    REQUIRE(silent->open());
    h.from = kHome;
    const auto close_by = h.o.line->connect("the next room");
    h.o.rounds(3);
    h.o.press(Action::who);
    h.o.answers(2);
    h.o.rounds(3);
    REQUIRE(h.o.host.shown() == "net-room");
    CHECK_FALSE(h.o.game().where().others);
    CHECK(h.reach == Reach::home);
    CHECK(ended(*silent));
    CHECK_FALSE(ended(*close_by));
    CHECK(h.o.who(1) == Who::here);
    CHECK(Opened::line_of(guest).here());
    CHECK(h.view().title == "Game in the home network");

    // On once more, then the game is closed: the next one begins at home.
    REQUIRE(h.o.game().open_at(kHome, true).has_value());
    h.o.game().close_for_good();
    h.o.host.screens->reset(std::make_unique<Menu>());
    h.o.rounds(3);
    REQUIRE_FALSE(h.o.session->net_game);
    h.o.open();
    CHECK_FALSE(h.o.game().where().others);
    CHECK(h.reach == Reach::home);
}

TEST_CASE("network home: another address of this computer, by hand and by the network (#2595)", "[app][net]") {
    AtHome h("openmoo2-net-home-address", kCards);
    h.o.open();
    h.o.press(Action::who);
    h.o.answers(0);
    h.o.rounds(3);
    REQUIRE(h.o.host.shown() == "net-room");
    CHECK(h.open == kOtherCard);
    CHECK(h.view().place.ends_with("10.0.0.5:47624"));
    REQUIRE(h.o.game().open_at(kHome, false).has_value());
    CHECK_FALSE(h.o.game().waiting_room().moved);

    // An address that is none of this computer: the game stays where it is.
    CHECK_FALSE(h.o.game().open_at(kFarAway, false).has_value());
    CHECK(h.open == kHome);
    // One between homes counts only with the switch, and goes with it.
    CHECK_FALSE(h.o.game().open_at(kBetweenHomes, false).has_value());
    CHECK(h.open == kHome);
    REQUIRE(h.o.game().open_at(kBetweenHomes, true).has_value());
    CHECK(h.open == kBetweenHomes);
    REQUIRE(h.o.game().open_at(kBetweenHomes, false).has_value());
    CHECK(h.open == kHome);
    CHECK(h.reach == Reach::home);

    // The network gives it another one. It is not looked for in every frame.
    h.cards = {{.address = kNew, .gateway = true, .bits = 24}, kVirtual};
    const int looks = h.looks;
    h.o.rounds(5);
    CHECK(h.looks == looks);
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK(h.looks == looks + 2);  // once to see it, once to move
    CHECK(h.open == kNew);
    CHECK(h.view().place.ends_with("192.168.1.32:47624"));
    CHECK(h.view().battles.starts_with("This computer has a new address"));
    h.o.now += app::HostedGame::kMovedFor;
    h.o.rounds(3);
    CHECK_FALSE(h.o.game().waiting_room().moved);

    // The cable is out for a while: nothing is moved for that.
    h.cards.clear();
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK(h.open == kNew);
    CHECK(h.view().battles.starts_with("This computer is in no network"));
    h.cards = {{.address = kNew, .gateway = true, .bits = 24}};
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK_FALSE(h.o.game().waiting_room().alone);
    CHECK_FALSE(h.o.game().waiting_room().moved);
}

TEST_CASE("network home: a computer without a network, and an address at which nothing can be opened (#2595)",
          "[app][net]") {
    AtHome h("openmoo2-net-home-alone", {{.address = kFarAway, .gateway = true}});
    h.o.open();
    CHECK(h.open == kAlone);  // never the one of the internet
    CHECK(h.view().battles.starts_with("This computer is in no network"));
    // A network comes: nobody knows yet whether it is the one of the others, so the person here chooses.
    h.cards = kCards;
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK(h.open == kAlone);
    CHECK(h.o.game().waiting_room().lost);
    CHECK(h.view().battles.find("with CHANGE") != std::string::npos);
    h.o.press(Action::who);
    h.o.answers(0);
    h.o.rounds(3);
    CHECK(h.open == kHome);
    CHECK_FALSE(h.o.game().waiting_room().lost);

    // Off again fails at the new address: people of other homes are kept out all the same, and it is told.
    REQUIRE(h.o.game().open_at(kBetweenHomes, true).has_value());
    h.from = kFarAway;
    const auto silent = h.o.line->connect("the next room");
    h.o.rounds(3);
    REQUIRE(silent->open());
    h.broken = kHome;
    h.cards = {{.address = kHome, .gateway = true, .bits = 24}};
    CHECK_FALSE(h.o.game().open_at(kHome, false).has_value());
    h.o.rounds(3);
    CHECK(ended(*silent));
    CHECK_FALSE(h.o.game().where().others);
    CHECK(h.reach == Reach::home);

    // Nothing is open now. The room says so, and it is tried until it works.
    CHECK(h.o.game().waiting_room().failed);
    CHECK(h.view().place.ends_with("none now"));
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK(h.o.game().waiting_room().failed);
    h.broken = 0;
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK(h.open == kHome);
    CHECK_FALSE(h.o.game().waiting_room().failed);

    // The first card does not work at the start: the next one.
    AtHome two("openmoo2-net-home-second", kCards);
    two.broken = kHome;
    two.o.open();
    CHECK(two.open == kOtherCard);
    CHECK(two.o.game().where().chosen == kOtherCard);
}

TEST_CASE(
    "network home: a short loss of the network leads back to the same address, and never into another network (#2595)",
    "[app][net]") {
    const net::Card home{.address = kHome, .gateway = true, .bits = 24};
    AtHome h("openmoo2-net-home-short-loss", {home, kVirtual});
    h.o.open();
    REQUIRE(h.open == kHome);
    const auto later = [&h] {
        h.o.now += app::HostedGame::kLookForAddress;
        h.o.rounds(3);
    };
    h.cards = {kVirtual};
    later();
    CHECK(h.open == kHome);
    CHECK(h.o.game().waiting_room().lost);
    CHECK(h.view().place.ends_with("none now"));
    // The switch for other homes is no choice of an address.
    REQUIRE(h.o.game().open_at(h.o.game().where().chosen, true).has_value());
    CHECK(h.open == kHome);
    CHECK(h.o.game().waiting_room().lost);
    REQUIRE(h.o.game().open_at(h.o.game().where().chosen, false).has_value());
    h.cards = {kVirtual, home};
    later();
    CHECK(h.open == kHome);
    CHECK_FALSE(h.o.game().waiting_room().lost);
    CHECK_FALSE(h.o.game().waiting_room().moved);

    // Another address of the same network, then the wanted one again.
    h.cards = {kVirtual, {.address = kNew, .gateway = true, .bits = 24}};
    later();
    CHECK(h.open == kNew);
    CHECK(h.o.game().waiting_room().moved);
    h.cards.push_back(home);
    later();
    CHECK(h.open == kHome);

    // The address is there before the port can be opened at it.
    h.cards = {{.address = kNew, .gateway = true, .bits = 24}};
    h.broken = kNew;
    later();
    CHECK(h.o.game().waiting_room().failed);
    h.broken = 0;
    later();
    CHECK(h.open == kNew);
    CHECK_FALSE(h.o.game().waiting_room().failed);

    // The person here leads it into the other network; there it stays.
    h.cards = {kVirtual};
    later();
    REQUIRE(h.o.game().waiting_room().lost);
    REQUIRE(h.o.game().open_at(kVirtual.address, false).has_value());
    CHECK(h.open == kVirtual.address);
    h.cards = {home, kVirtual};
    later();
    CHECK(h.open == kVirtual.address);
}

TEST_CASE(
    "network home: without other homes an address between homes goes, and no network takes its place by itself (#3016)",
    "[app][net][save]") {
    const int way = GENERATE(0, 1, 2);  // the switch, another game that is loaded, the switch while the address stands
    CAPTURE(way);
    const net::Card home{.address = kHome, .gateway = true, .bits = 24};
    const net::Card between{.address = kBetweenHomes, .gateway = true, .bits = 32};
    AtHome h("openmoo2-net-home-between", {home, between, kVirtual});
    h.o.open();
    REQUIRE(h.o.game().open_at(kBetweenHomes, true).has_value());
    REQUIRE(h.open == kBetweenHomes);
    const auto later = [&h] {
        h.o.now += app::HostedGame::kLookForAddress;
        h.o.rounds(3);
    };
    h.cards = way == 2 ? std::vector{between, kVirtual} : std::vector{kVirtual};
    later();
    CHECK(h.o.game().waiting_room().lost == (way != 2));
    if (way == 1) {
        h.o.session->save = std::make_shared<const save::SaveFile>(game_of(2));
        h.o.session->own_files = std::make_shared<app::OwnFiles>();
        h.o.session->net_game_id = std::string(32, 'f');
        h.o.session->seats_elsewhere = {1};
        h.o.game().game_changed();
        h.o.rounds(5);
    } else {
        (void)h.o.game().open_at(kBetweenHomes, false);
    }
    for (int n = 0; n < 2; ++n) {
        CHECK(h.open == kAlone);
        CHECK(h.reach == Reach::home);
        CHECK_FALSE(h.o.game().where().others);
        CHECK(h.o.game().waiting_room().lost);
        later();
    }
    // The address at home that the person had before is there again: that one counts.
    h.cards = {kVirtual, home};
    later();
    CHECK(h.open == kHome);
    CHECK_FALSE(h.o.game().waiting_room().lost);
}

TEST_CASE("network home: CHANGE to an address that cannot be opened leaves the game where it was (#2595)",
          "[app][net]") {
    AtHome h("openmoo2-net-home-change-fails", kCards);
    h.o.open();
    h.broken = kOtherCard;
    h.o.press(Action::who);
    h.o.answers(0);
    h.o.rounds(3);
    // The box closes, and a sentence over the room says why nothing has changed (#3016).
    CHECK(box_says(h.o.host).find("cannot be used now") != std::string::npos);
    h.o.rounds(60);
    click_at(*h.o.host.screens, kSomewhere);
    h.o.rounds(3);
    REQUIRE(h.o.host.shown() == "net-room");
    CHECK(h.open == kHome);
    CHECK_FALSE(h.o.game().waiting_room().failed);
    CHECK(h.view().place.ends_with("192.168.1.20:47624"));
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK(h.open == kHome);
}

TEST_CASE("network home: CHANGE offers every address of this computer (#2595)", "[app][net]") {
    std::vector<net::Card> cards;
    for (std::uint32_t n = 0; n < 6; ++n) {
        cards.push_back({.address = 0xC0A80A01 + (n << 8U), .bits = 24});
    }
    cards.push_back({.address = kBetweenHomes, .bits = 32});
    AtHome h("openmoo2-net-home-many", cards);
    h.o.open();
    REQUIRE(h.o.game().open_at(h.open, true).has_value());
    h.o.press(Action::who);
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(h.o.host.screens->top());
    REQUIRE(box != nullptr);
    REQUIRE(box->options().size() == 7);  // five more at home, the one between homes, and the switch
    CHECK(box->options()[5].text.find("100.64.1.2") != std::string::npos);
}

TEST_CASE("network home: the network game ends with its game, and the port is free for the next one (#2595)",
          "[app][net]") {
    AtHome h("openmoo2-net-home-ends", kCards);
    h.o.open();
    Program& guest = h.o.joins();
    REQUIRE(h.o.who(1) == Who::here);
    h.o.press(Action::begin);
    h.o.rounds(5);
    REQUIRE(h.o.game().open_at(kHome, true).has_value());
    h.from = kFarAway;
    const auto silent = h.o.line->connect("the next room");
    h.o.rounds(3);
    REQUIRE(silent->open());
    h.o.session->in_game = false;  // the main menu, by whatever way, or the game is over
    h.o.round();
    CHECK(h.owner == nullptr);  // the port goes at once, the lines in a moment
    CHECK(h.open == 0);
    CHECK(ended(*silent));
    const Millis since = h.o.now;
    h.o.until("the end", [&] { return h.o.session->net_game == nullptr; });
    CHECK(h.o.now - since <= app::HostedGame::kLastWords + 100);
    CHECK_FALSE(h.o.session->guests);
    // The guest hears it once: the box about the end, and none about a line.
    h.o.until("the box", [&] { return guest.shown() == "choice-box"; });
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(guest.screens->top());
    REQUIRE(box != nullptr);
    CHECK(box->words().title == "The game is over");
    const std::size_t screens = guest.screens->names().size();
    h.o.rounds(5000);
    CHECK(guest.screens->names().size() == screens);
    // A new one, at once and with the switch off.
    h.o.host.screens->reset(std::make_unique<Menu>());
    h.o.gather({.race = 1, .ruler_name = "HOST", .banner = 1});
    CHECK(h.open == kHome);
    CHECK(h.reach == Reach::home);
    CHECK_FALSE(h.o.game().where().others);
}

TEST_CASE("network home: another game that is loaded while the line is open (#2595)", "[app][net]") {
    const bool people = GENERATE(true, false);
    CAPTURE(people);
    AtHome h("openmoo2-net-home-load", kCards);
    h.o.open();
    Program& guest = h.o.joins();
    REQUIRE(h.o.who(1) == Who::here);
    REQUIRE(h.o.game().open_at(kHome, true).has_value());
    h.from = kFarAway;
    const auto silent = h.o.line->connect("the next room");
    h.o.rounds(3);
    REQUIRE(silent->open());
    // As after a load: with a seat for somebody else, or a game in which the computer plays all others.
    save::SaveFile other = game_of(2);
    if (!people) {
        constexpr std::size_t kControl = 0x28;
        other.players[1].raw[kControl] = 0;
    }
    h.o.session->save = std::make_shared<const save::SaveFile>(std::move(other));
    h.o.session->own_files = std::make_shared<app::OwnFiles>();
    h.o.session->net_game_id = std::string(32, 'f');
    h.o.session->seats_elsewhere.clear();
    h.o.game().game_changed();
    h.o.rounds(5);
    if (!people) {
        CHECK_FALSE(h.o.session->net_game);
        CHECK(h.owner == nullptr);
        return;
    }
    REQUIRE(h.o.session->net_game);
    CHECK(h.open == kHome);
    CHECK_FALSE(h.o.game().where().others);
    CHECK(h.reach == Reach::home);
    CHECK(ended(*silent));
    CHECK(h.o.game().waiting_room().shut);
    CHECK(Opened::line_of(guest).ended() == net::Ended::other_game);  // he needs a new code for this one
    REQUIRE(h.o.game().open_at(kHome, true).has_value());
    CHECK_FALSE(h.o.game().waiting_room().shut);
}

// The pages of the end at the host: the game is over, and the line still stands.
TEST_CASE("network home: whoever tries again after the end of a game is not told of the same end at once (#3016)",
          "[app][net]") {
    AtHome h("openmoo2-net-home-again", kCards);
    h.o.open();
    Program& guest = h.o.joins();
    REQUIRE(h.o.who(1) == Who::here);
    h.o.press(Action::begin);
    h.o.rounds(5);
    h.o.session->game_end = app::GameEnd{.over = true};
    h.o.until("the box", [&] { return guest.shown() == "choice-box"; });
    const auto* const box = dynamic_cast<const ui::ChoiceBoxScreen*>(guest.screens->top());
    REQUIRE(box != nullptr);
    // A game that was played to its end has no seats any more, so none is promised.
    CHECK(box->words().text.find("waits for you") == std::string::npos);
    CHECK(box->words().text.find("new code") != std::string::npos);
    h.o.rounds(60);
    const auto place = box->option_rect(0);
    REQUIRE(place.has_value());
    click_at(*guest.screens, {place->x + place->w / 2, place->y + place->h / 2});
    bool anew = false;
    for (int n = 0; n < 200 && !anew; ++n) {
        h.o.round();
        anew = !Opened::line_of(guest).here();
        CHECK(guest.shown() != "choice-box");
    }
    CHECK(anew);  // his program has called again
}

// CONTINUE or LOAD in the main menu, faster than the last words of the game before.
TEST_CASE("network home: a game that is loaded right after the end of another one has nothing of it (#2595)",
          "[app][net][save]") {
    AtHome h("openmoo2-net-home-at-once", kCards);
    h.o.open();
    (void)h.o.joins();
    REQUIRE(h.o.who(1) == Who::here);
    const std::string before = h.o.session->net_game_id;
    const auto seats = h.o.store->seats_of(before);
    REQUIRE(seats.size() == 1);
    h.o.line->weather().lost = 10'000;  // nothing arrives any more, so the line stays as long as it may
    h.o.session->in_game = false;
    h.o.round();
    REQUIRE(h.o.session->net_game);
    h.o.session->save = std::make_shared<const save::SaveFile>(game_of(2));
    h.o.session->own_files = std::make_shared<app::OwnFiles>();
    h.o.session->net_game_id = std::string(32, 'f');
    h.o.session->seats_elsewhere = {1};
    h.o.session->in_game = true;
    h.o.game().game_changed();
    CHECK_FALSE(h.o.session->guests);
    CHECK(app::others_missing(*h.o.session));  // so he is asked whether he goes on alone (S204)
    h.o.round();
    CHECK_FALSE(h.o.session->net_game);
    CHECK(h.o.store->seats_of(before) == seats);
    CHECK(h.o.store->seats_of(std::string(32, 'f')).empty());
}

// The games that the start options open have no such choice: they stay on this computer.
TEST_CASE("network home: a game without cards is open on this computer alone (#2595)", "[app][net]") {
    Opened o("openmoo2-net-home-none", 2);
    o.open();
    CHECK_FALSE(o.game().open_at(kHome, true).has_value());
    CHECK_FALSE(o.game().waiting_room().can_change);
    const auto* const room = dynamic_cast<const ui::NetRoomScreen*>(o.host.screens->top());
    REQUIRE(room != nullptr);
    CHECK_FALSE(room->place_of(Action::who).has_value());
}
