// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which ships the player sent scouting, as lines of a file (the ship's name only as a hash).
#include "openmoo2/core/scouts.hpp"

#include <charconv>
#include <format>

namespace openmoo2 {

std::uint32_t scout_name(std::string_view name) noexcept {
    std::uint32_t h = 2166136261U;  // FNV-1a: it only has to tell two ships apart
    for (const char c : name) {
        h = static_cast<std::uint32_t>(static_cast<std::uint64_t>(h ^ static_cast<unsigned char>(c)) * 16777619U);
    }
    return h;
}

std::string format_scout(const Scout& scout) {
    return std::format("{} {} {}", scout.empire, scout.ship, scout.name);
}

std::optional<Scout> parse_scout(std::string_view line) {
    Scout out;
    const char* p = line.data();
    const char* const end = line.data() + line.size();
    const auto number = [&](auto& value, bool last) {
        const auto [next, ec] = std::from_chars(p, end, value);
        if (ec != std::errc{} || (last ? next != end : next == end || *next != ' ')) {
            return false;
        }
        p = last ? next : next + 1;
        return true;
    };
    if (!number(out.empire, false) || !number(out.ship, false) || !number(out.name, true)) {
        return std::nullopt;
    }
    return out;
}

}  // namespace openmoo2
