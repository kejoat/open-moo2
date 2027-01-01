// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where a network game is open and who may come (#2595): the home network first, other homes only by a switch that is
// off in every new game, and what happens when this computer gets another address. Nothing here opens a port: the cards
// of the computer and the line are made up.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "net_programs.hpp"
#include "openmoo2/net/address.hpp"

using namespace net_programs;
using net::Reach;

namespace {

constexpr std::uint32_t kHome = 0xC0A80114, kOtherCard = 0x0A000005, kBetweenHomes = 0x64400102, kNew = 0xC0A80120;
constexpr std::uint32_t kAlone = 0x7F000001, kFarAway = 0xCB007107;  // 127.0.0.1, and 203.0.113.7 for examples

// The program of Opened on a computer with network cards, and a door that only notes where it is open and for whom.
struct AtHome {
    explicit AtHome(const std::string& folder, std::vector<net::Card> cards_) : cards(std::move(cards_)), o(folder, 2) {
        o.session->new_net_game = [this] {
            auto game = std::make_shared<app::HostedGame>(*o.session, o.line, [this] { return o.now; }, counted_luck);
            game->keep_seats_in(o.store);
            game->know_lines(
                {.address = [this](const net::Connection&) { return net::origin_of(net::bytes_of_ipv4(from)); }});
            game->find_addresses(
                {.addresses =
                     [this](Reach most) {
                         ++looks;
                         return net::own_addresses(cards, most);
                     },
                 .open_at = [this](std::uint32_t address, Reach most) -> Expected<std::string, std::string> {
                     reach = most;
                     if (address == broken) {
                         return Unexpected<std::string>{"the port is taken"};
                     }
                     open = address;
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
    std::optional<Reach> reach{};
    int looks = 0;
};

// Whether nothing more comes over it: what was sent before the end can still be read.
bool ended(net::Connection& line) {
    while (line.receive()) {
    }
    return !line.open();
}

const std::vector<net::Card> kCards{{.address = kBetweenHomes, .gateway = true},
                                    {.address = kHome, .gateway = true},
                                    {.address = kOtherCard},
                                    {.address = kFarAway, .gateway = true}};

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

    // An address that is none of this computer: the first one.
    REQUIRE(h.o.game().open_at(kFarAway, false).has_value());
    CHECK(h.open == kHome);
    // One between homes counts only with the switch, and goes with it.
    REQUIRE(h.o.game().open_at(kBetweenHomes, false).has_value());
    CHECK(h.open == kHome);
    REQUIRE(h.o.game().open_at(kBetweenHomes, true).has_value());
    CHECK(h.open == kBetweenHomes);
    REQUIRE(h.o.game().open_at(kBetweenHomes, false).has_value());
    CHECK(h.open == kHome);
    CHECK(h.reach == Reach::home);

    // The network gives it another one. It is not looked for in every frame.
    h.cards = {{.address = kNew, .gateway = true}};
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
    h.cards = {{.address = kNew, .gateway = true}};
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
    h.cards = kCards;
    h.o.now += app::HostedGame::kLookForAddress;
    h.o.rounds(3);
    CHECK(h.open == kHome);

    // Off again fails at the new address: people of other homes are kept out all the same, and it is told.
    REQUIRE(h.o.game().open_at(kBetweenHomes, true).has_value());
    h.from = kFarAway;
    const auto silent = h.o.line->connect("the next room");
    h.o.rounds(3);
    REQUIRE(silent->open());
    h.broken = kHome;
    h.cards = {{.address = kHome, .gateway = true}};
    CHECK_FALSE(h.o.game().open_at(kHome, false).has_value());
    h.o.rounds(3);
    CHECK(ended(*silent));
    CHECK_FALSE(h.o.game().where().others);
    CHECK(h.reach == Reach::home);

    // The first card does not work at the start: the next one.
    AtHome two("openmoo2-net-home-second", kCards);
    two.broken = kHome;
    two.o.open();
    CHECK(two.open == kOtherCard);
    CHECK(two.o.game().where().chosen == kOtherCard);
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
