// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two ends of a network game for tests/net/two_computers.py (#2595): each runs as a program of its own in a network
// of its own, with the cards and addresses that the script gives it. Hidden, because both open a port that others
// reach: the script starts them on a machine of GitHub only. Made-up data, no window.
#ifndef __APPLE__  // macOS has no line (src/net/CMakeLists.txt)
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include "../../src/app/src/net_start.hpp"
#include "net_programs.hpp"
#include "openmoo2/app/net_address.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/net/address.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/net/library_line.hpp"
#include "openmoo2/net/word_door.hpp"

using namespace net_programs;

namespace {

// The folder in which this end says what it sees and reads what it is to do; every end has its own.
class Talk {
public:
    Talk() : folder_(content::from_utf8(content::environment_variable("OPENMOO2_END"))) {
        REQUIRE(fs::is_directory(folder_));
        REQUIRE_FALSE(content::environment_variable("OPENMOO2_NETWORK_TESTS").empty());
    }
    // Written only when it has changed, in one piece.
    void says(const std::string& now) {
        if (now == said_) {
            return;
        }
        said_ = now;
        const fs::path fresh = folder_ / "says.new";
        std::ofstream(fresh) << now;
        fs::rename(fresh, folder_ / "says.txt");
    }
    // The next order, once: do-1.txt, do-2.txt and so on.
    std::optional<std::string> order() {
        const fs::path file = folder_ / std::format("do-{}.txt", orders_ + 1);
        std::ifstream in(file);
        std::string line;
        if (!in || !std::getline(in, line)) {
            return std::nullopt;
        }
        ++orders_;
        return line;
    }
    [[nodiscard]] int orders() const noexcept { return orders_; }

private:
    fs::path folder_;
    std::string said_{};
    int orders_ = 0;
};

// Rounds of the main loop until an order says stop; the script ends a program that stays longer.
void rounds(const std::function<bool()>& round) {
    while (round()) {
        net::LineLibrary::look_after();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

}  // namespace

TEST_CASE("two computers: the one that opens the game", "[.two-computers-host]") {
    Talk talk;
    const net::LineLibrary library;
    REQUIRE(net::LineLibrary::started());
    const auto session = program(data_with_room("openmoo2-two-computers-host"), game_of(4));
    auto game = app::game_at(*session, app::kUsualPort, true);
    session->net_game = game;
    const auto first = game->open({1, 2, 3}, true);
    INFO((first ? std::string{} : first.error()));
    REQUIRE(first.has_value());
    std::string wrong;
    rounds([&] {
        game->frame();
        if (const auto order = talk.order()) {
            std::istringstream words(*order);
            std::string what, address;
            int number = 0;
            words >> what;
            if (what == "stop") {
                return false;
            }
            if (what == "others") {  // others 1
                words >> number;
                const auto place = game->open_at(game->where().chosen, number != 0);
                wrong = place ? "" : place.error();
            } else if (what == "at") {  // at 10.0.0.5
                words >> address;
                const auto place = game->open_at(app::typed_address(address)->host, game->where().others);
                wrong = place ? "" : place.error();
            } else if (what == "anew") {  // anew 1
                words >> number;
                game->host()->take_back(static_cast<sim::PlayerId>(number));
                game->host()->give_away(static_cast<sim::PlayerId>(number));
            }
        }
        const Room room = game->waiting_room();
        std::string now = std::format("done {}\nplace {}\nothers {}\nmoved {}\nlost {}\nwrong {}\n", talk.orders(),
                                      game->place(), room.others ? 1 : 0, room.moved ? 1 : 0, room.lost ? 1 : 0, wrong);
        for (const Room::Seat& seat : room.seats) {
            now += std::format("seat {} {} {}\n", seat.person.empire, seat.who == Who::here ? "here" : "away",
                               seat.code.value_or("-"));
        }
        talk.says(now);
        return true;
    });
    session->net_game.reset();
}

TEST_CASE("two computers: one that joins", "[.two-computers-guest]") {
    Talk talk;
    const net::LineLibrary library;
    REQUIRE(net::LineLibrary::started());
    const auto code = net::known_from_word(content::environment_variable("OPENMOO2_CODE"));
    REQUIRE(code);
    const auto place = app::typed_address(content::environment_variable("OPENMOO2_PLACE"));
    REQUIRE(place);
    const auto session = program(data_with_room("openmoo2-two-computers-guest"), std::nullopt);
    auto game = app::joined_at(*session, place->text(), *code, place->reach(), [] {});
    REQUIRE(game->fault().empty());
    game->wait_at_door();
    session->net_game = game;
    bool came = false;
    int cuts = 0;
    rounds([&] {
        const bool before = game->guest().here();
        game->frame();
        came = came || game->guest().here();
        cuts += before && !game->guest().here() ? 1 : 0;
        talk.says(std::format("here {}\ncame {}\ncuts {}\nend {}\n", game->guest().here() ? 1 : 0, came ? 1 : 0, cuts,
                              game->turned_away() ? net::to_string(game->guest().ended()) : "-"));
        const auto order = talk.order();
        return !order || *order != "stop";
    });
    session->net_game.reset();
}
#endif
