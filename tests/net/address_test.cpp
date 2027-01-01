// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which addresses are near (#2595): every border of every range, one number on each side of it. And which address of
// its own a computer names to the others.
#include "openmoo2/net/address.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

using namespace openmoo2::net;

namespace {

AddressBytes ipv6(std::initializer_list<std::uint8_t> first, std::uint8_t last = 1) {
    AddressBytes out{};
    std::size_t n = 0;
    for (const std::uint8_t byte : first) {
        out.at(n++) = byte;
    }
    out.back() = last;
    return out;
}

}  // namespace

TEST_CASE("address: what is this computer, what is at home and what is far away (#2595)", "[net][address]") {
    const std::vector<std::pair<std::uint32_t, Reach>> borders{
        {0x00000000, Reach::nobody}, {0x00FFFFFF, Reach::nobody}, {0x01000000, Reach::others},
        {0x09FFFFFF, Reach::others}, {0x0A000000, Reach::home},   {0x0AFFFFFF, Reach::home},
        {0x0B000000, Reach::others}, {0x643FFFFF, Reach::others}, {0x64400000, Reach::others},  // 100.64/10
        {0x647FFFFF, Reach::others}, {0x7EFFFFFF, Reach::others}, {0x7F000000, Reach::here},
        {0x7F000001, Reach::here},   {0x7FFFFFFF, Reach::here},   {0x80000000, Reach::others},
        {0xA9FDFFFF, Reach::others}, {0xA9FE0000, Reach::home},   {0xA9FEFFFF, Reach::home},
        {0xA9FF0000, Reach::others}, {0xAC0FFFFF, Reach::others}, {0xAC100000, Reach::home},
        {0xAC1FFFFF, Reach::home},   {0xAC200000, Reach::others}, {0xC0A7FFFF, Reach::others},
        {0xC0A80000, Reach::home},   {0xC0A80114, Reach::home},   {0xC0A8FFFF, Reach::home},
        {0xC0A90000, Reach::others}, {0xDFFFFFFF, Reach::others}, {0xE0000000, Reach::nobody},
        {0xFFFFFFFF, Reach::nobody},
    };
    for (const auto& [address, reach] : borders) {
        CAPTURE(text_of_ipv4(address));
        CHECK(reach_of(address) == reach);
        CHECK(reach_of(bytes_of_ipv4(address)) == reach);  // as the library names it
    }
    CHECK(reach_of(ipv6({}, 0)) == Reach::nobody);
    CHECK(reach_of(ipv6({}, 1)) == Reach::here);
    CHECK(reach_of(ipv6({}, 2)) == Reach::nobody);
    CHECK(reach_of(ipv6({0xFE, 0x7F})) == Reach::others);
    CHECK(reach_of(ipv6({0xFE, 0x80})) == Reach::home);
    CHECK(reach_of(ipv6({0xFE, 0xBF})) == Reach::home);
    CHECK(reach_of(ipv6({0xFE, 0xC0})) == Reach::others);
    CHECK(reach_of(ipv6({0xFB, 0xFF})) == Reach::others);
    CHECK(reach_of(ipv6({0xFC})) == Reach::home);
    CHECK(reach_of(ipv6({0xFD, 0xFF})) == Reach::home);
    CHECK(reach_of(ipv6({0xFF, 0x02})) == Reach::nobody);
    CHECK(reach_of(ipv6({0x20, 0x01, 0x0D, 0xB8})) == Reach::others);
    // An IPv4 address of a home in another dress is none: only ::ffff:0:0/96 is one.
    CHECK(reach_of(ipv6({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFE, 192, 168, 1})) == Reach::others);
    CHECK(reach_of(ipv6({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 192, 168, 1})) == Reach::others);
}

TEST_CASE("address: what is allowed holds for everything nearer, and nobody is never allowed (#2595)",
          "[net][address]") {
    constexpr std::array<Reach, 4> kAll{Reach::here, Reach::home, Reach::others, Reach::nobody};
    for (const Reach most : kAll) {
        for (const Reach reach : kAll) {
            CAPTURE(static_cast<int>(most), static_cast<int>(reach));
            CHECK(within(reach, most) == (reach != Reach::nobody && static_cast<int>(reach) <= static_cast<int>(most)));
        }
        CHECK_FALSE(within(Reach::nobody, most));
    }
    CHECK_FALSE(within(Reach::home, Reach::here));
    CHECK_FALSE(within(Reach::others, Reach::home));
}

TEST_CASE("address: the address for the others is the one of the home network (#2595)", "[net][address]") {
    CHECK(own_addresses({}).empty());
    CHECK(own_addresses({{.address = 0x7F000001}, {.address = 0x08080808, .gateway = true}}).empty());
    // A card of a virtual machine, one that got no answer, one between homes, and the real one.
    const std::vector<std::uint32_t> all = own_addresses({{.address = 0xA9FE0A0B, .gateway = true},
                                                          {.address = 0xAC1E1001},
                                                          {.address = 0x64400102, .gateway = true},
                                                          {.address = 0x0A000005},
                                                          {.address = 0xC0A80114, .gateway = true},
                                                          {.address = 0xC0A80114}});
    CHECK(all == std::vector<std::uint32_t>{0xC0A80114, 0x0A000005, 0xAC1E1001, 0xA9FE0A0B});
    CHECK(text_of_ipv4(all.front()) == "192.168.1.20");
    // When people of other homes may come, the network between homes is a choice as well, but never the first one.
    CHECK(own_addresses({{.address = 0x64400102, .gateway = true},
                         {.address = 0xCB007107, .gateway = true},
                         {.address = 0xA9FE0A0B},
                         {.address = 0x7F000001}},
                        Reach::others) == std::vector<std::uint32_t>{0xA9FE0A0B, 0x64400102});
    // A network with other numbers, when the way out leads through it.
    CHECK(own_addresses({{.address = 0xC0A83801}, {.address = 0x0A000005, .gateway = true}}).front() == 0x0A000005);
}

TEST_CASE("address: two addresses are of one network when its part of them is the same (#2595)", "[net][address]") {
    const auto card = [](std::uint32_t address, int bits) { return Card{.address = address, .bits = bits}; };
    CHECK(same_network(card(0xC0A80114, 24), card(0xC0A80120, 24)));
    CHECK_FALSE(same_network(card(0xC0A80114, 24), card(0xC0A80214, 24)));
    CHECK(same_network(card(0xC0A80114, 16), card(0xC0A80214, 16)));
    CHECK_FALSE(same_network(card(0x0A000005, 24), card(0x0A000006, 8)));  // a large network that holds the small one
    CHECK_FALSE(same_network(card(0x0A000005, 32), card(0x0A000006, 32)));
    CHECK(same_network(card(0x0A000005, 32), card(0x0A000005, 32)));
    CHECK_FALSE(same_network(card(0xC0A80114, 0), card(0xC0A80114, 0)));  // not known
    for (const Card& own : cards_of_this_computer()) {
        CHECK(own.bits > 0);
        CHECK(own.bits <= 32);
    }
}

TEST_CASE("address: a game is never open on all cards, nor at an address of the internet (#2595)", "[net][address]") {
    for (const Reach most : {Reach::here, Reach::home, Reach::others}) {
        CAPTURE(static_cast<int>(most));
        CHECK(may_listen_on(0x7F000001, most));
        CHECK(may_listen_on(0xC0A80114, most));
        CHECK(may_listen_on(0x64400102, most) == (most == Reach::others));
        for (const std::uint32_t never :
             {0x00000000U, 0xCB007107U, 0x643FFFFFU, 0x64800000U, 0xE0000001U, 0xFFFFFFFFU}) {
            CAPTURE(text_of_ipv4(never));
            CHECK_FALSE(may_listen_on(never, most));
        }
    }
}

TEST_CASE("address: the system names the cards, and the computer itself is never among them (#2595)",
          "[net][address]") {
    for (const Card& card : cards_of_this_computer()) {
        CHECK(reach_of(card.address) != Reach::here);
        CHECK(card.address != 0);
    }
    for (const std::uint32_t address : own_addresses(cards_of_this_computer())) {
        CHECK(reach_of(address) == Reach::home);
    }
}
