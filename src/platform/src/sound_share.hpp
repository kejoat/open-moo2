// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// SDL's sound starts with its first user and stops with the last one (#2408). Both replace what SDL_PumpEvents() looks
// at without a lock of SDL's own, and the game's loop does it beside the window's thread, which pumps in every round.
#include <mutex>

namespace openmoo2::platform::detail {

// Held while the sound starts or stops, and while the events are pumped beside the loop.
[[nodiscard]] std::mutex& sound_change();

// SDL_InitSubSystem and SDL_QuitSubSystem for the sound, one at a time. False = it does not start, SDL_GetError() says
// why. Every caller that got true gives its share back.
[[nodiscard]] bool take_sound();
void give_back_sound();

}  // namespace openmoo2::platform::detail
