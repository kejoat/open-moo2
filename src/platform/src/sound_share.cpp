// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "sound_share.hpp"

#include <SDL3/SDL.h>

namespace openmoo2::platform::detail {

std::mutex& sound_change() {
    static std::mutex mutex;
    return mutex;
}

bool take_sound() {
    const std::scoped_lock lock(sound_change());
    return SDL_InitSubSystem(SDL_INIT_AUDIO);
}

void give_back_sound() {
    const std::scoped_lock lock(sound_change());
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

}  // namespace openmoo2::platform::detail
