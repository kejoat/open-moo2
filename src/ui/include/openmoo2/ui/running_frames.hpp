// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Positions of animations that the original carries on over windows and screens (docs/re/animation-speeds.md): it keeps
// them in a variable or in the loaded picture itself, so a window that opens again goes on where the last one stopped.
// One set for each loaded game data (Assets::running_frames); the screens get it with their pictures.
#include <array>
#include <cstddef>
#include <cstdint>

namespace openmoo2::ui {

// Animation frames that live on between windows.
struct RunningFrames {
    static constexpr std::uint32_t kSystemPeriod = 32000;

    // The turning planets of the system display: star box, planet choice, target dialog and leaders screen.
    std::uint32_t system = 0;
    // The star pictures of the monster's dialog: the frame the next star with this picture is drawn in.
    std::array<std::uint8_t, 11> map_stars{};
    // Battles: the field that catches missiles and the one that throws beams back; neither starts anew with a battle.
    int catching_field = 0;
    int reflecting_field = 0;

    constexpr void next_system() noexcept { system = (system + 1) % kSystemPeriod; }
};

}  // namespace openmoo2::ui
