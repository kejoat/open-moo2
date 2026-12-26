// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The music that belongs to the screens of the stack (docs/re/game-audio.md): the main loop calls both once per
// picture.
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

// One clock tick of the screens. The screen in front may have come up a moment ago, under a closed one, and may open
// the next with this tick: its music is noted before.
void tick_screens(ui::ScreenStack& stack, audio::GameAudio& music);

// The music of the screen in front, after the ticks.
void music_of_screens(ui::ScreenStack& stack, audio::GameAudio& music);

}  // namespace openmoo2::app
