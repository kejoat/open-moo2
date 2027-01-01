// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The start options of a network game (net_start.hpp).
#include "net_start.hpp"

#include <chrono>
#include <thread>
#include <utility>
#include <vector>

#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/net/library_line.hpp"

namespace openmoo2::app {

// Every network game of this program compares the mods that are switched on (S51, #2878).
void NetStart::name_mods(Session& session) const {
    session.mods_on = [&options = options_, &session] { return switched_on_mods(options, session); };
    session.new_game_options = &options_;  // for the pages behind a room
}

#if defined(__APPLE__)
// The library is not part of the program there (src/net/CMakeLists.txt).
struct NetStart::Library {};
NetStart::NetStart(const Options& options) : options_(options) {}
NetStart::~NetStart() = default;
std::string NetStart::begin(Session& session, ui::ScreenStack& /*stack*/, std::function<void()> /*system*/) {
    name_mods(session);
    return options_.net_port != 0 || options_.network_port != 0 || !options_.net_place.empty()
               ? "network games do not work on macOS yet"
               : "";
}
void NetStart::frame() {}
#else

struct NetStart::Library {
    net::LineLibrary runs{};
};

NetStart::NetStart(const Options& options) : options_(options) {
    if (options.net_port != 0 || options.network_port != 0 || !options.net_place.empty()) {
        library_ = std::make_unique<Library>();
    }
}

NetStart::~NetStart() = default;

namespace {
// This computer's end of a game that others can join at `port` of 127.0.0.1. Nothing listens yet.
std::shared_ptr<HostedGame> game_at(Session& session, std::uint16_t port) {
    auto game =
        std::make_shared<HostedGame>(session, std::make_shared<net::LibraryConnector>(net::LibraryWay{.port = port}));
    if (!session.seats_file.empty()) {
        game->keep_seats_in(std::make_shared<SeatStore>(session.seats_file));
    }
    return game;
}
// This computer's end of a game at `place`. Nobody is called yet.
std::shared_ptr<JoinedGame> joined_at(Session& session, const std::string& place, const SeatSecret& secret,
                                      const std::function<void()>& system) {
    return std::make_shared<JoinedGame>(
        session, std::make_shared<net::LibraryConnector>(), place,
        [system] {
            system();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        },
        steady_millis, secret);
}
}  // namespace

std::string NetStart::begin(Session& session, ui::ScreenStack& stack, std::function<void()> system) {
    name_mods(session);
    if (!library_) {
        return {};
    }
    if (!net::LineLibrary::started()) {
        return "the library for network games does not start on this computer";
    }
    if (options_.network_port != 0) {
        session.new_net_game = [&session, port = options_.network_port] { return game_at(session, port); };
        session.join_net_game = [&session, system](const std::string& place, const SeatSecret& secret) {
            return joined_at(session, place, secret, system);
        };
        return {};
    }
    const std::string name = "network game";
    if (options_.net_port != 0) {
        auto game = game_at(session, options_.net_port);
        const std::vector<sim::PlayerId> seats(options_.net_seats.begin(), options_.net_seats.end());
        const auto place = game->open(seats);
        if (!place) {
            return place.error();
        }
        session.net_game = std::move(game);
        show_net_game(session, stack, name);
        OPENMOO2_LOG_INFO("app", "this program decides, others can join at {}", *place);
        return {};
    }
    const auto store = session.seats_file.empty() ? nullptr : std::make_shared<SeatStore>(session.seats_file);
    const auto known = store ? store->seat_at(options_.net_place) : std::nullopt;
    auto game = joined_at(session, options_.net_place, known.value_or(SeatSecret{}), system);
    game->keep_seat_in(store, known.has_value());
    if (!game->fault().empty()) {
        return game->fault();
    }
    session.net_game = std::move(game);
    stack.request(ui::Transition::restart(others_play_screen(session, name)));
    OPENMOO2_LOG_INFO("app", "this program joins the game at {}", options_.net_place);
    return {};
}

void NetStart::frame() {
    if (library_) {
        net::LineLibrary::look_after();  // also for lines that have ended and still say why
    }
}
#endif

}  // namespace openmoo2::app
