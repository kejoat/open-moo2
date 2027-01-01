// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ways to a network game (net_start.hpp).
#include "net_start.hpp"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "openmoo2/app/hotseat.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/net_address.hpp"
#include "openmoo2/app/net_game.hpp"
#include "openmoo2/app/seat_store.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/private_file.hpp"
#include "openmoo2/core/read_file.hpp"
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
void NetStart::offer_network(Session& /*session*/, const std::function<void()>& /*system*/) {}
void NetStart::frame(const Session& /*session*/) {}
#else

struct NetStart::Library {
    net::LineLibrary runs{};
};

NetStart::NetStart(const Options& options) : options_(options) {
    if (run_by_machine(options)) {
        net::LineLibrary::limit(net::Reach::here);  // it runs beside somebody, who would get the firewall's question
    }
    if (options.net_port != 0 || options.network_port != 0 || !options.net_place.empty()) {
        library_ = std::make_unique<Library>();
    }
}

// The codes of free seats do not stay behind.
NetStart::~NetStart() {
    if (codes_written_) {
        std::error_code ec;
        std::filesystem::remove(content::from_utf8(options_.net_codes), ec);
    }
}

std::shared_ptr<HostedGame> game_at(Session& session, std::uint16_t port, bool at_home) {
    // Before the proof the library itself ends a line with a packet that is larger than any of it.
    const auto line = std::make_shared<net::LibraryConnector>(
        net::LibraryWay{.port = port, .first_packets = static_cast<int>(net::kLargestProof)});
    auto game = std::make_shared<HostedGame>(session, line);
    if (at_home) {
        game->find_addresses(
            {.addresses = [](net::Reach most) { return net::own_addresses(net::cards_of_this_computer(), most); },
             .open_at = [line](std::uint32_t address, net::Reach most) { return line->open_at(address, most); }});
    }
    game->know_lines({.address = net::address_of, .grow = net::take_large});
    if (!session.seats_file.empty()) {
        game->keep_seats_in(std::make_shared<SeatStore>(session.seats_file));
    }
    return game;
}

std::shared_ptr<JoinedGame> joined_at(Session& session, const std::string& place, const SeatKey& key, net::Reach most,
                                      const std::function<void()>& system) {
    return std::make_shared<JoinedGame>(
        session,
        std::make_shared<net::LibraryConnector>(
            net::LibraryWay{.first_packets = static_cast<int>(net::kLargestProof), .reach = most}),
        place,
        [system] {
            system();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        },
        steady_millis, key, NetPatience{}, net::take_large);
}

// What a player has: games at home, and others after a question. The library starts with the first of them; when it
// does not start, nothing listens and nobody is called, and the log says why.
void NetStart::offer_network(Session& session, const std::function<void()>& system) {
    if (scripted_run(options_) || library_) {
        return;
    }
    const auto start = [this] {
        if (!library_) {
            library_ = std::make_unique<Library>();
        }
    };
    session.join_reach = net::Reach::others;
    session.new_net_game = [&session, start] {
        start();
        return game_at(session, kUsualPort, true);
    };
    session.join_net_game = [&session, start, system](const std::string& place, const SeatKey& key) {
        start();
        return joined_at(session, place, key, net::Reach::others, system);
    };
}

std::string NetStart::begin(Session& session, ui::ScreenStack& stack, std::function<void()> system) {
    name_mods(session);
    if (!library_) {
        return {};
    }
    // The options never open another address than 127.0.0.1: they are for tests, which run on people's computers.
    if (!net::LineLibrary::started()) {
        return "the library for network games does not start on this computer";
    }
    if (options_.network_port != 0) {
        session.new_net_game = [&session, port = options_.network_port] { return game_at(session, port, false); };
        session.join_net_game = [&session, system](const std::string& place, const SeatKey& key) {
            return joined_at(session, place, key, net::Reach::here, system);
        };
        return {};
    }
    const std::string name = "network game";
    if (options_.net_port != 0) {
        auto game = game_at(session, options_.net_port, false);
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
    const auto code = net::known_from_word(code_of_option(system));
    const auto known = store && !code ? store->seat_at(options_.net_place) : std::nullopt;
    if (!code && !known) {
        return "--join needs the code of a seat (--code), or a seat of before in the file beside the settings";
    }
    auto game = joined_at(session, options_.net_place, code ? *code : *known, net::Reach::here, system);
    game->keep_seat_in(store, known.has_value());
    if (!game->fault().empty()) {
        return game->fault();
    }
    session.net_game = std::move(game);
    stack.request(ui::Transition::restart(others_play_screen(session, name)));
    OPENMOO2_LOG_INFO("app", "this program joins the game at {}", options_.net_place);
    return {};
}

// --code: the first one of the file that the other program writes. Only a file of this account alone counts.
std::string NetStart::code_of_option(const std::function<void()>& system) const {
    if (!options_.net_code.starts_with('@')) {
        return {};
    }
    const auto file = content::from_utf8(options_.net_code.substr(1));
    constexpr int kTries = 600;
    for (int n = 0; n < kTries; ++n) {
        if (const auto text = read_file_text(file, 4096); text && text->find(' ') != std::string::npos) {
            if (!only_ours(file)) {
                OPENMOO2_LOG_WARN("app", "'{}' is open to others: no code is taken from it", log::path_str(file));
                return {};
            }
            const std::size_t from = text->find(' ') + 1;
            return text->substr(from, text->find('\n') - from);
        }
        system();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return {};
}

// A line for each free seat: its empire and its code.
void NetStart::write_codes(const Session& session) {
    const auto* const game = dynamic_cast<const HostedGame*>(session.net_game.get());
    if (options_.net_codes.empty() || game == nullptr) {
        return;
    }
    std::string now;
    for (const NetRoom::Seat& seat : game->waiting_room().seats) {
        now += seat.code ? std::format("{} {}\n", seat.person.empire, *seat.code) : std::string{};
    }
    if (now != codes_ && !replace_private_file(content::from_utf8(options_.net_codes), bytes_of(now))) {
        codes_ = now;
        codes_written_ = true;
    }
}

void NetStart::frame(const Session& session) {
    if (library_) {
        net::LineLibrary::look_after();  // also for lines that have ended and still say why
        write_codes(session);
    }
}
#endif

}  // namespace openmoo2::app
