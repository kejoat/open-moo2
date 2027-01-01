// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which addresses are near (address.hpp). The cards of the computer: cards.cpp.
#include "openmoo2/net/address.hpp"

#include <algorithm>
#include <format>
#include <tuple>
#include <utility>

namespace openmoo2::net {
namespace {

constexpr std::array<std::uint8_t, 12> kIpv4{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};

// Whether the first `bits` of both are the same.
constexpr bool in_range(std::uint32_t address, std::uint32_t range, unsigned bits) noexcept {
    return (address ^ range) >> (32U - bits) == 0;
}

}  // namespace

AddressBytes bytes_of_ipv4(std::uint32_t address) noexcept {
    AddressBytes out{};
    std::ranges::copy(kIpv4, out.begin());
    for (std::size_t n = 0; n < 4; ++n) {
        out[kIpv4.size() + n] = static_cast<std::uint8_t>(address >> (24U - 8U * n));
    }
    return out;
}

Reach reach_of(std::uint32_t a) noexcept {
    if (in_range(a, 0x00000000U, 8) || a >= 0xE0000000U) {
        return Reach::nobody;
    }
    if (in_range(a, 0x7F000000U, 8)) {
        return Reach::here;
    }
    const bool home = in_range(a, 0x0A000000U, 8) || in_range(a, 0xAC100000U, 12) || in_range(a, 0xC0A80000U, 16) ||
                      in_range(a, 0xA9FE0000U, 16);
    return home ? Reach::home : Reach::others;
}

Reach reach_of(std::span<const std::uint8_t, 16> address) noexcept {
    if (std::ranges::equal(address.first<kIpv4.size()>(), kIpv4)) {
        std::uint32_t ipv4 = 0;
        for (const std::uint8_t byte : address.last<4>()) {
            ipv4 = ipv4 << 8U | byte;
        }
        return reach_of(ipv4);
    }
    if (std::ranges::all_of(address.first<15>(), [](std::uint8_t b) { return b == 0; })) {
        return address[15] == 1 ? Reach::here : Reach::nobody;
    }
    if (address[0] == 0xFF) {
        return Reach::nobody;
    }
    const bool link = address[0] == 0xFE && (address[1] & 0xC0U) == 0x80U, local = (address[0] & 0xFEU) == 0xFCU;
    return link || local ? Reach::home : Reach::others;
}

bool may_listen_on(std::uint32_t ipv4, Reach most) noexcept {
    return within(reach_of(ipv4), Reach::home) || (most == Reach::others && in_range(ipv4, 0x64400000U, 10));
}

std::vector<Card> own_cards(std::vector<Card> cards, Reach most) {
    std::erase_if(cards, [most](const Card& card) {
        return reach_of(card.address) == Reach::here || !may_listen_on(card.address, most);
    });
    // First the networks at home. An address that a computer has given itself is the last choice there: nobody has
    // answered it. Without a way out a card is often one that only a program on this computer uses.
    const auto order = [](const Card& card) {
        return std::tuple{reach_of(card.address), in_range(card.address, 0xA9FE0000U, 16), !card.gateway,
                          !in_range(card.address, 0xC0A80000U, 16), card.address};
    };
    std::ranges::sort(cards, {}, order);
    std::vector<Card> out;
    for (const Card& card : cards) {
        if (std::ranges::find(out, card.address, &Card::address) == out.end()) {
            out.push_back(card);
        }
    }
    return out;
}

std::vector<std::uint32_t> own_addresses(std::vector<Card> cards, Reach most) {
    std::vector<std::uint32_t> out;
    for (const Card& card : own_cards(std::move(cards), most)) {
        out.push_back(card.address);
    }
    return out;
}

bool same_network(const Card& a, const Card& b) noexcept {
    return a.bits == b.bits && a.bits > 0 && a.bits <= 32 &&
           in_range(a.address, b.address, static_cast<unsigned>(a.bits));
}

std::string text_of_ipv4(std::uint32_t address) {
    return std::format("{}.{}.{}.{}", address >> 24U, address >> 16U & 255U, address >> 8U & 255U, address & 255U);
}

}  // namespace openmoo2::net
