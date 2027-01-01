// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The start options of a network game on this computer, for headless tests (#2482): --host, --net-seats, --join. The
// library of the line runs only in a program that was started with one of them.
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

class NetStart {
public:
    explicit NetStart(const Options& options);
    ~NetStart();  // waits for the last words of the lines
    NetStart(const NetStart&) = delete;
    NetStart& operator=(const NetStart&) = delete;

    // Opens the loaded game, or joins one, and shows the screen that belongs to it. `system`: answers the system while
    // an order waits. Returns the error, "" = done, or nothing was asked for.
    // Without an option, too, it tells the session how to name its mods (Session::mods_on).
    [[nodiscard]] std::string begin(Session& session, ui::ScreenStack& stack, std::function<void()> system);
    // In every round of the main loop.
    void frame(const Session& session);

private:
    struct Library;
    void name_mods(Session& session) const;
    [[nodiscard]] std::string code_of_option(const std::function<void()>& system) const;
    void write_codes(const Session& session);
    const Options& options_;
    std::string codes_{};         // what --codes holds now
    bool codes_written_ = false;  // the file is there, perhaps without a code: it goes with this program
    std::unique_ptr<Library> library_;
};

}  // namespace openmoo2::app
