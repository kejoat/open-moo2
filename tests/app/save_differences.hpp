// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Compares two saves of a game of several humans byte by byte, but for the places that are no state of the game
// (docs/re/hotseat.md "Verification").
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace openmoo2::save_test {

// A range of the save that may differ, and why.
struct Range {
    std::size_t from = 0, to = 0;
    const char* why = "";
};
// File offsets that are no state of the game.
inline constexpr Range kFree[] = {{0x04, 0x29, "name of the save"},
                                  {0x2E, 0x257, "options of the player's program"},
                                  {0x31B4C, 0x31BE2, "places of the map's boxes"},
                                  {0x31BEF, 0x31C03, "nebulae, rewritten by a load"},
                                  {0x32892, 0x32C80, "the map's view, then unused bytes"}};

// The original writes -2 instead of -1 into the first slot of an empty queue when the colony screen closes; both mean
// "nothing to build" (docs/re/build-queue.md).
inline bool same_empty_queue(std::size_t at, std::uint8_t ours, std::uint8_t theirs) {
    constexpr std::size_t kColonies = 0x25D, kColony = 0x169, kQueue = 0x115;
    return at >= kColonies && at < kColonies + 250 * kColony && (at - kColonies) % kColony == kQueue && ours == 0xFF &&
           theirs == 0xFE;
}

// True when the byte may differ.
inline bool is_free(std::size_t at, const std::vector<Range>& more) {
    const auto inside = [at](const Range& r) { return at >= r.from && at < r.to; };
    return std::ranges::any_of(kFree, inside) || std::ranges::any_of(more, inside);
}

// "ship 12+0x64" for a file offset.
inline std::string place(std::size_t at) {
    struct Table {
        const char* name;
        std::size_t from, size, count;
    };
    static constexpr Table kTables[] = {{"colony", 0x25D, 0x169, 250},  {"planet", 0x162E9, 0x11, 360},
                                        {"star", 0x17AD3, 0x71, 72},    {"leader", 0x19A9B, 0x3B, 67},
                                        {"player", 0x1AA0E, 0xEA9, 8},  {"ship", 0x21F58, 0x81, 500},
                                        {"message", 0x3211E, 0x12, 100}};
    for (const Table& t : kTables) {
        if (at >= t.from && at < t.from + t.size * t.count) {
            return std::format("{} {}+0x{:X}", t.name, (at - t.from) / t.size, (at - t.from) % t.size);
        }
    }
    return std::format("0x{:X}", at);
}

// Lists the first differing bytes outside the ranges that may differ.
inline std::string differences(const std::vector<std::uint8_t>& ours, const std::vector<std::uint8_t>& theirs,
                               const std::vector<Range>& left_out) {
    std::string out;
    int found = 0;
    for (std::size_t i = 0; i < ours.size() && i < theirs.size(); ++i) {
        if (ours[i] != theirs[i] && !is_free(i, left_out) && !same_empty_queue(i, ours[i], theirs[i]) &&
            ++found <= 40) {
            out += std::format("\n  {} {:02X}/{:02X}", place(i), ours[i], theirs[i]);
        }
    }
    return found == 0 ? out : std::format("{} bytes (ours/original):{}", found, out);
}

// "0xFROM[-0xTO]" of a case file.
inline Range free_range(const std::string& text) {
    const std::size_t dash = text.find('-');
    const std::size_t from = std::stoul(text, nullptr, 16);
    return {from, dash == std::string::npos ? from + 1 : std::stoul(text.substr(dash + 1), nullptr, 16)};
}

}  // namespace openmoo2::save_test
