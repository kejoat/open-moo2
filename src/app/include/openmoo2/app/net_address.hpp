// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The address of a network game as somebody types it on the page to join (#2877): four numbers, and the port behind a
// colon when it is another than the usual one.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/net/address.hpp"

namespace openmoo2::app {

inline constexpr std::uint16_t kUsualPort = 47624;

struct NetAddress {
    std::uint32_t host = 0;  // 192.168.1.20 = 0xC0A80114
    std::uint16_t port = kUsualPort;
    // "192.168.1.20:47624", the one form in which a line is made and a seat is kept.
    [[nodiscard]] std::string text() const;
    // How far away it is: whether it may be called, and whether the person is asked before (#2595).
    [[nodiscard]] net::Reach reach() const noexcept { return net::reach_of(host); }
    friend bool operator==(const NetAddress&, const NetAddress&) = default;
};
// Blanks do not count. Nothing for all that is no such address: a name is none, and nobody is asked for one.
[[nodiscard]] std::optional<NetAddress> typed_address(std::string_view typed);

}  // namespace openmoo2::app
