// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which computers may call this one, and which it may call (#2595, docs/design/network-step-5.md section 5). One rule
// for both: whoever listens, whoever calls and the pages ask it. It knows nothing of the library and opens nothing.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace openmoo2::net {

// How far away an address is, from the nearest on. An address may be used when it is not farther than what is allowed.
enum class Reach : std::uint8_t {
    here,    // this computer: 127.0.0.0/8, ::1
    home,    // a network at home: 10/8, 172.16/12, 192.168/16, 169.254/16, fe80::/10, fc00::/7
    others,  // any other computer. So are 100.64/10, which networks between homes use
    nobody,  // no single computer: 0/8, 224/4 and above, ::, ff00::/8
};
[[nodiscard]] constexpr bool within(Reach reach, Reach most) noexcept {
    return reach != Reach::nobody && reach <= most;
}

// The 16 bytes of an IPv6 address, or of an IPv4 address written as one (::ffff:192.0.2.1).
using AddressBytes = std::array<std::uint8_t, 16>;
[[nodiscard]] AddressBytes bytes_of_ipv4(std::uint32_t address) noexcept;  // 192.168.1.20 = 0xC0A80114
[[nodiscard]] Reach reach_of(std::span<const std::uint8_t, 16> address) noexcept;
[[nodiscard]] Reach reach_of(std::uint32_t ipv4) noexcept;

// A network card of this computer as the system names it.
struct Card {
    std::uint32_t address = 0;  // IPv4
    bool gateway = false;       // a way out of the network leads through it: most likely the one the others are in
    int bits = 0;               // that are the same in all addresses of its network; 0 = not known
    friend bool operator==(const Card&, const Card&) = default;
};
// Whether a game may be open at this address: one that only this computer reaches, one at home, and when people of
// other homes may come also one of a network between homes (100.64/10, such as a private network over the internet has
// it). Never one that everybody on the internet reaches by itself.
[[nodiscard]] bool may_listen_on(std::uint32_t ipv4, Reach most) noexcept;
// The cards under whose addresses others can find this computer by that rule, the most likely one first, each address
// once. And their addresses alone.
[[nodiscard]] std::vector<Card> own_cards(std::vector<Card> cards, Reach most = Reach::home);
[[nodiscard]] std::vector<std::uint32_t> own_addresses(std::vector<Card> cards, Reach most = Reach::home);
// Whether both are of one network. Of one that is not known: no.
[[nodiscard]] bool same_network(const Card& a, const Card& b) noexcept;
// The cards of this computer that are on. Asks the system alone; nothing goes out.
[[nodiscard]] std::vector<Card> cards_of_this_computer();

// "192.168.1.20"
[[nodiscard]] std::string text_of_ipv4(std::uint32_t address);

}  // namespace openmoo2::net
