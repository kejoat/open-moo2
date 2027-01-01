// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How the program gets to other computers (#2595): NETWORK in the multi-player window, and the start options of a
// network game on this computer alone, for headless tests (#2482): --host, --net-seats, --join, --network. The library
// of the line runs only from the moment on in which somebody uses one of them.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

#if !defined(__APPLE__)
// This computer's end of a game that others can join at `port`: on 127.0.0.1 alone, or `at_home` at the addresses of
// this computer. Nothing listens yet.
[[nodiscard]] std::shared_ptr<HostedGame> game_at(Session& session, std::uint16_t port, bool at_home);
// This computer's end of a game at `place`, if that is not farther away than `most`. Nobody is called yet. `system`:
// answers the system while an order waits.
[[nodiscard]] std::shared_ptr<JoinedGame> joined_at(Session& session, const std::string& place, const net::Known& key,
                                                    net::Reach most, const std::function<void()>& system);
#endif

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
    // Gives the session of a player its way to other computers, for NETWORK. Only run() calls it. It does nothing in a
    // program without a window, which never opens a port by itself, nor behind a start option of a network game.
    void offer_network(Session& session, const std::function<void()>& system);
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
