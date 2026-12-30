// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The windows the program opens by itself in a round of the main loop, besides those of the game: what it has to say
// about files, settings and saves, as boxes over whatever is open. In a network game the question is who else waits
// while a window is open (docs/design/network-step-5.md section 2, the table "Who has to click").
#include <filesystem>
#include <functional>
#include <string>

#include "openmoo2/app/settings_notice.hpp"

namespace openmoo2::ui {
class ScreenStack;
}

namespace openmoo2::app {

struct Session;

// What is still to be said of the start of the program. The rest stands in the session.
struct ProgramWords {
    SettingsNotice settings{};                 // lines of the settings file that are not understood
    std::string lost_folder{};                 // why the folder of the saves cannot be used, UTF-8
    std::string texts_changed{};               // an update has changed the language of the game's texts, UTF-8
    std::function<void()> texts_told{};        // the box about that is open
    std::filesystem::path texts_notice_dir{};  // Classic plays with older English texts from here
    bool files = true;  // the player hears of pictures and sounds that are refused, not only the log
};

// The step of the main loop: looks after the network game, opens one box for everything that waits to be said and may
// open now, and at the end sees to it that nobody waits for a click where nobody plays (nobody_clicks).
void windows_of_the_round(Session& session, ui::ScreenStack& screens, ProgramWords& words);

}  // namespace openmoo2::app
