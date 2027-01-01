// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The file with the secrets of the seats (seat_store.hpp, #2766): what is written comes back, whatever is damaged does
// not count, and nobody but this account may open it.
#include "openmoo2/app/seat_store.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "../held_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/crash.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/private_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "seat_keys.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

const std::string kGame(32, 'a'), kOther(32, 'b');

app::SeatKey secret(std::uint8_t n) {
    return test::seat_key(n);
}
// A seat of a guest as the file has it.
std::string guest_line(const std::string& words) {
    return words + " " + sha256_hex(words).substr(0, 16) + "\n";
}
std::string in_file(const app::SeatKey& key) {
    return app::game_id_from(
               {key.name[0], key.name[1], key.name[2], key.name[3], key.name[4], key.name[5], key.name[6], key.name[7]})
               .substr(0, 16) +
           test::hex_of(key);
}

fs::path fresh(const char* name) {
    const fs::path folder = test::unique_root(name);
    fs::remove_all(folder);
    fs::create_directories(folder);
    return folder / "network-seats.txt";
}
std::string text_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void write(const fs::path& file, const std::string& text) {
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

}  // namespace

TEST_CASE("seat store: the seats of a game and those at other computers come back (#2766)", "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store"));
    CHECK(store.seats_of(kGame).empty());
    CHECK_FALSE(store.seat_at("192.168.1.20:47624"));
    CHECK(store.keep_seats(kGame, {}));  // nothing to say
    CHECK_FALSE(fs::exists(store.file()));
    REQUIRE(store.keep_seats(kGame, {{1, secret(1)}, {4, secret(2)}}));
    REQUIRE(store.keep_seats(kOther, {{1, secret(3)}}));
    REQUIRE(store.keep_seat_at({.place = "192.168.1.20:47624", .secret = secret(4)}));
    REQUIRE(store.keep_seat_at({.place = "[fe80::1]:47624", .secret = secret(5)}));
    const app::SeatStore again(store.file());  // the next start
    CHECK(again.seats_of(kGame) == app::SeatStore::Seats{{1, secret(1)}, {4, secret(2)}});
    CHECK(again.seats_of(kOther) == app::SeatStore::Seats{{1, secret(3)}});
    CHECK(again.seat_at("192.168.1.20:47624") == secret(4));
    CHECK(again.seat_at("[fe80::1]:47624") == secret(5));
    // A new person on a seat, and a game that is over.
    REQUIRE(store.keep_seats(kGame, {{4, secret(6)}}));
    CHECK(again.seats_of(kGame) == app::SeatStore::Seats{{4, secret(6)}});
    REQUIRE(store.keep_seats(kGame, {}));
    CHECK(again.seats_of(kGame).empty());
    CHECK(again.seats_of(kOther).size() == 1);
    // Whatever somebody types is a place of its own, and none breaks the lines of the file.
    const std::vector<std::string> typed{"192.168.1.20 : 47624", "192.168.1.20%20:%2047624", "a\nhost b", "\xC3\xBC",
                                         "%"};
    for (std::size_t n = 0; n < typed.size(); ++n) {
        REQUIRE(store.keep_seat_at({.place = typed[n], .secret = secret(static_cast<std::uint8_t>(20 + n))}));
    }
    for (std::size_t n = 0; n < typed.size(); ++n) {
        CHECK(again.seat_at(typed[n]) == secret(static_cast<std::uint8_t>(20 + n)));
    }
    CHECK(again.seats_of(kOther).size() == 1);
    // What is no place or no secret.
    CHECK_FALSE(store.keep_seat_at({.place = std::string(261, 'x'), .secret = secret(7)}));
    CHECK_FALSE(store.keep_seat_at({.place = "", .secret = secret(7)}));
    CHECK_FALSE(store.keep_seat_at({.place = "somewhere", .secret = {}}));
    CHECK_FALSE(store.keep_seats("no number", {{1, secret(1)}}));
}

TEST_CASE("seat store: the sixteen games used last stay (#2766)", "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store-many"));
    const auto game = [](int n) { return app::game_id_from({static_cast<std::uint8_t>(n), 7}); };
    for (int n = 1; n <= 16; ++n) {
        REQUIRE(store.keep_seats(game(n), {{1, secret(1)}, {2, secret(2)}}));
        REQUIRE(store.keep_seat_at({.place = "place" + std::to_string(n), .secret = secret(3)}));
    }
    REQUIRE(store.keep_seats(game(1), {{1, secret(9)}}));  // played again
    REQUIRE(store.keep_seats(game(17), {{1, secret(1)}}));
    CHECK(store.seats_of(game(1)).size() == 1);
    CHECK(store.seats_of(game(2)).empty());
    CHECK(store.seats_of(game(3)).size() == 2);
    CHECK(store.seats_of(game(17)).size() == 1);
    CHECK(store.seat_at("place1"));  // the games of others are counted for themselves
    REQUIRE(store.keep_seat_at({.place = "place17", .secret = secret(3)}));
    CHECK_FALSE(store.seat_at("place1"));
}

TEST_CASE("seat store: a damaged entry does not count, and never gives another secret (#2766)", "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store-damaged"));
    REQUIRE(store.keep_seats(kGame, {{1, secret(1)}, {2, secret(2)}}));
    REQUIRE(store.keep_seat_at({.place = "here", .secret = secret(3)}));
    const std::string good = text_of(store.file());
    const app::SeatStore::Seats seats = store.seats_of(kGame);
    // Each byte of the file in turn is another one.
    int lost = 0;
    for (std::size_t at = 0; at < good.size(); ++at) {
        std::string bad = good;
        bad[at] = bad[at] == '0' ? '1' : '0';
        write(store.file(), bad);
        for (const auto& [empire, kept] : store.seats_of(kGame)) {
            REQUIRE(seats.contains(empire));
            REQUIRE(seats.at(empire) == kept);
        }
        const auto his = store.seat_at("here");
        REQUIRE((!his || *his == secret(3)));
        lost += store.seats_of(kGame).size() < 2 || !his ? 1 : 0;
    }
    CHECK(lost > static_cast<int>(good.size()) / 2);
    // Cut off anywhere, zeros after a power failure, no text at all.
    for (const std::string& bad : {good.substr(0, good.size() / 2), good.substr(0, 30) + std::string(200, '\0'),
                                   std::string(500, '\xFF'), std::string{}}) {
        write(store.file(), bad);
        for (const auto& [empire, kept] : store.seats_of(kGame)) {
            CHECK(seats.at(empire) == kept);
        }
        CHECK(store.keep_seats(kOther, {{1, secret(4)}}));  // the file is whole again
        CHECK(store.seats_of(kOther).size() == 1);
        CHECK(store.seats_of(kGame).size() <= 1);
    }
    // A code is no secret that is kept, and zeros after a power failure are none.
    app::SeatKey zeros = secret(5);
    zeros.secret = {};
    for (const app::SeatKey& none : {*net::known_from_word("ABCDEFGH"), zeros, app::SeatKey{}}) {
        CHECK_FALSE(store.keep_seat_at({.place = "here", .secret = none}));
    }
    // One secret for two seats: whose it is nobody knows.
    REQUIRE(store.keep_seats(kGame, {{1, secret(5)}, {2, secret(5)}, {3, secret(6)}}));
    CHECK(store.seats_of(kGame) == app::SeatStore::Seats{{3, secret(6)}});
}

TEST_CASE("seat store: only a file of this account alone counts, and the next one is such a file (#2766)",
          "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store-rights"));
    REQUIRE(store.keep_seats(kGame, {{1, secret(1)}}));
    REQUIRE(store.keep_seat_at({.place = "somewhere", .secret = secret(2)}));
    REQUIRE(only_ours(store.file()));
    const std::string same = text_of(store.file());
    REQUIRE(fs::remove(store.file()));
    write(store.file(), same);  // with the rights of its folder
#ifndef _WIN32
    fs::permissions(store.file(), fs::perms::group_read | fs::perms::others_read, fs::perm_options::add);
#endif
    REQUIRE_FALSE(only_ours(store.file()));
    CHECK(store.seats_of(kGame).empty());
    CHECK_FALSE(store.seat_at("somewhere"));
    REQUIRE(store.keep_seats(kOther, {{1, secret(3)}}));
    CHECK(only_ours(store.file()));
    CHECK(store.seats_of(kOther) == app::SeatStore::Seats{{1, secret(3)}});
    CHECK(store.seats_of(kGame).empty());
}

TEST_CASE("seat store: nothing is written over a file this program cannot read (#2766)", "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store-newer"));
    REQUIRE(store.keep_seats(kGame, {{1, secret(1)}}));
    std::string newer = text_of(store.file());
    newer.replace(newer.find(" 3\n"), 3, " 4\n");
    write(store.file(), newer);
    CHECK(store.seats_of(kGame).empty());
    CHECK_FALSE(store.keep_seats(kOther, {{1, secret(2)}}));
    CHECK(text_of(store.file()) == newer);
    // Another program holds it for itself.
    REQUIRE(fs::remove(store.file()));
    REQUIRE(store.keep_seats(kGame, {{1, secret(1)}}));
    {
        const test::HeldFile held(store.file());
        CHECK(store.seats_of(kGame).empty());
        CHECK_FALSE(store.keep_seats(kOther, {{1, secret(2)}}));
    }
    CHECK(store.seats_of(kGame).size() == 1);
}

TEST_CASE("seat store: while another program is busy there nothing is written, and nothing is lost (#2766)",
          "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store-busy"));
    REQUIRE(store.keep_seats(kGame, {{1, secret(1)}}));
    std::atomic<bool> has{false}, let_go{false};
    std::thread other([&] {  // a lock counts between threads as between programs
        const FolderLock lock(store.file().parent_path());
        has = true;
        while (!let_go) {
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
        }
    });
    while (!has) {
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    const bool written = store.keep_seats(kOther, {{1, secret(2)}});
    let_go = true;
    other.join();
    CHECK_FALSE(written);
    CHECK(store.seats_of(kGame).size() == 1);
    CHECK(store.seats_of(kOther).empty());
    CHECK(store.keep_seats(kOther, {{1, secret(2)}}));
    CHECK(store.seats_of(kGame).size() == 1);
}

TEST_CASE("private file: only this account may open it, also after it was replaced (#2766)", "[core][net]") {
    const fs::path file = fresh("openmoo2-private-file");
    const std::vector<std::uint8_t> first{1, 2, 3}, second{4, 5};
    write(file, "open to whoever the folder lets in");
    CHECK_FALSE(only_ours(file.parent_path() / "none"));
    REQUIRE_FALSE(replace_private_file(file, first).has_value());
    CHECK(only_ours(file));
    CHECK(text_of(file) == "\x01\x02\x03");
    // What a killed program left is not written into.
    fs::path beside = file;
    beside += ".tmp";
    write(beside, "left");
    REQUIRE_FALSE(replace_private_file(file, second).has_value());
    CHECK(only_ours(file));
    CHECK(text_of(file) == "\x04\x05");
    CHECK_FALSE(fs::exists(beside));
    // A folder that is not there: no file, and no trace.
    CHECK(replace_private_file(file.parent_path() / "no folder" / "file", first).has_value());
}

TEST_CASE("crash: a minidump holds only the stacks as long as somebody asks for that (#2766)", "[core][crash]") {
    const bool before = crash::StacksOnly::now();
    {
        const crash::StacksOnly one;
        {
            const crash::StacksOnly two;
            CHECK(crash::StacksOnly::now());
        }
        CHECK(crash::StacksOnly::now());
    }
    CHECK(crash::StacksOnly::now() == before);
}

TEST_CASE("seat store: a guest's seats have the person there and the date, one for each game at an address (#2877)",
          "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store-places"));
    const std::string here = "127.0.0.1:47624";
    CHECK(store.guest_seats().empty());
    // A game that never began makes room for the next one there.
    REQUIRE(store.keep_seat_at({.place = here, .secret = secret(1), .host = "Anna"}));
    REQUIRE(store.keep_seat_at({.place = here, .secret = secret(2), .host = "J\xC3\xBCrgen %", .stardate = 35010}));
    REQUIRE(store.guest_seats().size() == 1);
    CHECK(store.guest_seats()[0].host == "J\xC3\xBCrgen %");
    // Another one that is played: both stay, the one used last first.
    REQUIRE(store.keep_seat_at({.place = here, .secret = secret(3), .host = "-", .stardate = 35000}));
    REQUIRE(store.keep_seat_at({.place = "127.0.0.1:5000", .secret = secret(3)}));
    auto seats = store.guest_seats();
    REQUIRE(seats.size() == 3);
    CHECK(seats[0] == app::SeatStore::Guest{.place = "127.0.0.1:5000", .secret = secret(3)});
    CHECK(seats[1].host == "-");
    CHECK(seats[2].secret == secret(2));
    CHECK(store.seat_at(here) == secret(3));
    // What nobody says anew stays as it was known.
    REQUIRE(store.keep_seat_at({.place = here, .secret = secret(2)}));
    seats = app::SeatStore(store.file()).guest_seats();
    REQUIRE(seats.size() == 3);
    CHECK(seats[0] ==
          app::SeatStore::Guest{.place = here, .secret = secret(2), .host = "J\xC3\xBCrgen %", .stardate = 35010});
    REQUIRE(store.keep_seat_at({.place = here, .secret = secret(2), .stardate = 35200}));
    CHECK(store.guest_seats()[0].stardate == 35200);
    CHECK(store.guest_seats()[0].host == "J\xC3\xBCrgen %");
}

TEST_CASE("seat store: one address cannot push the seats at others out (#2877)", "[app][net]") {
    app::SeatStore store(fresh("openmoo2-seat-store-one-place"));
    const std::string other = "127.0.0.1:5000", here = "127.0.0.1:47624";
    REQUIRE(store.keep_seat_at({.place = other, .secret = secret(1), .stardate = 35010}));
    for (std::uint8_t n = 0; n < 20; ++n) {
        REQUIRE(store.keep_seat_at(
            {.place = here, .secret = secret(static_cast<std::uint8_t>(10 + n)), .stardate = 35000}));
    }
    CHECK(store.seat_at(other) == secret(1));
    CHECK(store.seat_at(here) == secret(29));
    CHECK(store.guest_seats().size() == 1 + app::SeatStore::kMostAtPlace);
}

TEST_CASE("seat store: a name with control signs out of a prepared file is none (#2877)", "[app][net]") {
    const fs::path file = fresh("openmoo2-seat-store-signs");
    const std::string line = guest_line("guest 127.0.0.1:47624 " + in_file(secret(7)) + " A%0aB 35010");
    REQUIRE_FALSE(replace_private_file(file, bytes_of("openmoo2-network-seats 3\n" + line)).has_value());
    const auto seats = app::SeatStore(file).guest_seats();
    REQUIRE(seats.size() == 1);
    CHECK(seats[0].host.empty());
    CHECK(seats[0].stardate == 35010);
}

TEST_CASE("seat store: secrets of an older version, which went over the line, do not count, and make room (#2595)",
          "[app][net]") {
    const fs::path file = fresh("openmoo2-seat-store-first");
    const std::string hex(32, '7');  // sixteen bytes
    for (const std::string version : {"1", "2"}) {
        CAPTURE(version);
        // Also one that has the size of today: nothing under an old head is believed.
        REQUIRE_FALSE(
            replace_private_file(file, bytes_of("openmoo2-network-seats " + version + "\n" +
                                                guest_line("host " + std::string{kGame} + " 4 " + hex) +
                                                guest_line("host " + std::string{kGame} + " 5 " + in_file(secret(7))) +
                                                guest_line("guest 127.0.0.1:47624 " + hex + " ANNA 35010")))
                .has_value());
        app::SeatStore store(file);
        CHECK(store.seats_of(kGame).empty());
        CHECK(store.guest_seats().empty());
        REQUIRE(store.keep_seat_at({.place = "127.0.0.1:47624", .secret = secret(7), .stardate = 35010}));
        CHECK(text_of(file).starts_with("openmoo2-network-seats 3\n"));
        CHECK(store.guest_seats().size() == 1);
    }
}
