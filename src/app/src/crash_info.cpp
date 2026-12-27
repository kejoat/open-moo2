// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of the running game a crash report shows (crash_info.hpp).
#include "openmoo2/app/crash_info.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/save.hpp"

namespace openmoo2::app {
namespace {

// Single values, so a report can read them at any moment without a lock.
struct RunningGame {
    std::atomic<bool> loaded{false};
    std::atomic<bool> classic{false};
    std::atomic<std::uint32_t> stardate_x10{0};
    std::atomic<std::uint32_t> empires{0};
    std::atomic<std::uint32_t> viewer{0};
    std::atomic<std::uint32_t> generator{0};
    std::array<std::atomic<char>, 32> screen{};  // up to the first zero
};
RunningGame g_game;

}  // namespace

void note_running_game(const Session& session, std::string_view screen) noexcept {
    const std::size_t letters = std::min(screen.size(), g_game.screen.size() - 1);
    for (std::size_t i = 0; i < letters; ++i) {
        g_game.screen.at(i) = screen[i];
    }
    g_game.screen.at(letters) = '\0';
    if (session.save == nullptr) {
        g_game.loaded = false;
        return;
    }
    g_game.classic = session.game_mode == save::SidecarMode::classic;
    g_game.stardate_x10 = save::full_stardate(*session.save);
    g_game.empires = session.save->player_count;
    g_game.viewer = session.viewer;
    g_game.generator = session.save->header.rng_seed;
    g_game.loaded = true;
}

crash::AppInfo running_game_info() {
    std::string screen;
    for (const std::atomic<char>& c : g_game.screen) {
        if (c == '\0') {
            break;
        }
        screen += c.load();
    }
    crash::AppInfo info{{"screen", screen.empty() ? "-" : screen}};
    if (!g_game.loaded) {
        info.emplace_back("game", "none");
        return info;
    }
    const std::uint32_t date = g_game.stardate_x10;
    info.emplace_back("game", g_game.classic ? "classic rules" : "remake rules");
    info.emplace_back("stardate", std::format("{}.{}", date / 10, date % 10));
    info.emplace_back("empires", std::to_string(g_game.empires.load()));
    info.emplace_back("player", std::to_string(g_game.viewer.load()));
    info.emplace_back("generator", std::to_string(g_game.generator.load()));
    return info;
}

}  // namespace openmoo2::app
