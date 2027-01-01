// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The address of a network game as somebody types it (net_address.hpp).
#include "openmoo2/app/net_address.hpp"

#include <charconv>
#include <format>
#include <system_error>

namespace openmoo2::app {
namespace {

// A whole number from 0 to `most` at the beginning of `text`, which is then shorter by it.
std::optional<std::uint32_t> take_number(std::string_view& text, std::uint32_t most) {
    std::uint32_t out = 0;
    constexpr std::size_t kMostDigits = 5;
    const std::string_view digits = text.substr(0, kMostDigits);
    const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), out);
    if (ec != std::errc{} || out > most) {
        return std::nullopt;
    }
    text.remove_prefix(static_cast<std::size_t>(end - digits.data()));
    return out;
}

}  // namespace

std::string NetAddress::text() const {
    return std::format("{}.{}.{}.{}:{}", host >> 24U, host >> 16U & 255U, host >> 8U & 255U, host & 255U, port);
}

std::optional<NetAddress> typed_address(std::string_view typed) {
    std::string plain;
    for (const char c : typed) {
        if (c != ' ') {
            plain += c;
        }
    }
    std::string_view rest = plain;
    NetAddress out;
    for (int n = 0; n < 4; ++n) {
        if (n > 0) {
            if (!rest.starts_with('.')) {
                return std::nullopt;
            }
            rest.remove_prefix(1);
        }
        const auto part = take_number(rest, 255);
        if (!part) {
            return std::nullopt;
        }
        out.host = out.host << 8U | *part;
    }
    if (rest.starts_with(':')) {
        rest.remove_prefix(1);
        const auto port = take_number(rest, 65535);
        if (!port || *port == 0) {
            return std::nullopt;
        }
        out.port = static_cast<std::uint16_t>(*port);
    }
    return rest.empty() && out.host != 0 ? std::optional{out} : std::nullopt;
}

}  // namespace openmoo2::app
