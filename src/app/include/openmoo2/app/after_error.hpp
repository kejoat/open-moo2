// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What became of the running game when an error ended the program (#1179, last_save.hpp), for the log and for the box
// the player sees (start_box.hpp).
#include <cstdint>
#include <filesystem>
#include <string>

namespace openmoo2::app {

struct AfterError {
    enum class Game : std::uint8_t {
        none,       // no error, or no game was open
        unchanged,  // nothing was played since it was loaded: `file` still holds it
        saved,      // it is in `file`
        lost,       // it could not be saved; `why` is for the log
        never,      // its campaign allows no saving
    };
    Game game = Game::none;
    std::filesystem::path file{};
    std::string why{};
};
// Of the last main loop.
[[nodiscard]] const AfterError& after_error() noexcept;

}  // namespace openmoo2::app
