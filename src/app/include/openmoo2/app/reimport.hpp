// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The import screen opened again from the settings of the running program, row "Other copy of the game" (issue #292).
// The question first (the running game is saved to the auto-save slot, the program restarts after the import), then the
// import screen over the running screens, in the same window. Cancelling goes back to the settings with nothing
// changed; after a successful import the only way on is a restart (the data changed under the running game).
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/import_flow.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::platform {
class Window;
}

namespace openmoo2::app {

// The import screen as a screen of the running program. `window` serves the system dialogs (null = none, tests);
// `restart` is called when the player chose "Restart the game" after a successful import, then the screen ends the
// program loop. `config` is what ImportFlow needs (data folder, language). `game_saved`: the running game was saved
// before, the page after the import says so. `keep_texts` is told the language chosen for the game's texts there.
[[nodiscard]] std::unique_ptr<ui::Screen> make_reimport_screen(FlowConfig config, platform::Window* window,
                                                               std::function<void()> restart, bool game_saved = false,
                                                               std::function<void(DataLanguage)> keep_texts = {});

// The words of the question (UTF-8): what becomes of the running game.
[[nodiscard]] std::string reimport_question(const Session& session);
// The question, the save and then the screen above. `restart` as above; `texts` = the choice for the language of the
// game's texts that counts after it.
[[nodiscard]] ui::Transition ask_reimport(Session& session, const Options& options, platform::Window& window,
                                          std::function<void()> restart, DataLanguage texts = DataLanguage::automatic,
                                          std::function<void(DataLanguage)> keep_texts = {});

}  // namespace openmoo2::app
