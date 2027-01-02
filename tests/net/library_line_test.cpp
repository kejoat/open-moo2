// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The line of network play in one program, over 127.0.0.1 (#2457, #2483): messages over a bad line, and what somebody
// between the two sees with and without the code word. The word alone: word_door_test.cpp. These tests open ports, so
// they run only where OPENMOO2_LINE_TESTS is set: ctest does on Linux and on servers (CMakeLists.txt), else nobody.
#ifndef __APPLE__  // macOS has no line (src/net/CMakeLists.txt)
#include "openmoo2/net/library_line.hpp"

#include <steam/steamnetworkingsockets.h>
#include <steam/steamnetworkingsockets_flat.h>

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef __linux__
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "openmoo2/content/paths.hpp"
#include "openmoo2/net/channel.hpp"
#include "openmoo2/net/word_door.hpp"

using namespace openmoo2;
using net::Bytes;
using net::Channel;
using net::Millis;

namespace {

#define NEEDS_PORTS()                                                                              \
    if (openmoo2::content::environment_variable("OPENMOO2_LINE_TESTS").empty()) {                  \
        SKIP("opens ports on 127.0.0.1: only with OPENMOO2_LINE_TESTS, see tests/CMakeLists.txt"); \
    }                                                                                              \
    static_cast<void>(0)

// A test that uses the address of this computer in its network, not only 127.0.0.1. Never on a player's computer, whose
// firewall would ask: the variable is set by the machines of GitHub alone (tests/CMakeLists.txt).
#define NEEDS_NETWORK()                                                                                  \
    if (openmoo2::content::environment_variable("OPENMOO2_NETWORK_TESTS").empty()) {                     \
        SKIP("listens on an address of the network: only with OPENMOO2_NETWORK_TESTS, in the CI alone"); \
    }                                                                                                    \
    static_cast<void>(0)

// A Connector that listens at a free port: the library wants a number, so numbers are tried. Many tests run side by
// side.
std::unique_ptr<net::LibraryConnector> listening(net::LibraryWay way = {}) {
    std::random_device luck;
    std::unique_ptr<net::LibraryConnector> out;
    for (int n = 0; n < 50 && !out; ++n) {
        way.port = static_cast<std::uint16_t>(20000 + luck() % 40000);
        out = std::make_unique<net::LibraryConnector>(way);
        if (!out->listen().has_value()) {
            out.reset();
        }
    }
    INFO("no free port on " << net::text_of_ipv4(way.address));
    REQUIRE(out);
    return out;
}

Millis now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
// Calls `step` every millisecond until `done` says yes; false = the time was over.
bool until(Millis most, const std::function<void()>& step, const std::function<bool()>& done) {
    for (const Millis end = now() + most; now() < end;) {
        step();
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
Channel::Largest any() {
    return [](std::uint8_t) { return std::optional{Channel::kMostBytes}; };
}
Bytes made_up(std::size_t size, std::uint32_t seed) {
    Bytes out(size);
    for (auto& b : out) {
        seed = seed * 1664525U + 1013904223U;
        b = static_cast<std::uint8_t>(seed >> 24U);
    }
    return out;
}
Bytes text(std::string_view s) {
    return {s.begin(), s.end()};
}
bool holds(const Bytes& all, std::string_view s) {
    return std::search(all.begin(), all.end(), s.begin(), s.end(),
                       [](std::uint8_t a, char b) { return a == static_cast<std::uint8_t>(b); }) != all.end();
}

// Two ends over a Connector each.
struct Pair {
    Pair(net::Connector& host, net::Connector& guest, const std::string& place) {
        auto line = guest.connect(place);
        REQUIRE(line);
        raw_guest = line.get();
        b = std::make_unique<Channel>(std::move(line), any(), now());
        accepts = [this, &host] {
            auto came = host.accept();
            if (came && !a) {
                raw_host = came.get();
                a = std::make_unique<Channel>(std::move(came), any(), now());
            }
        };
    }
    void step() {
        accepts();
        read(a.get(), at_host);
        read(b.get(), at_guest);
    }
    static void read(Channel* end, std::vector<Bytes>& got) {
        while (end != nullptr) {
            auto message = end->poll(now());
            if (!message) {
                return;
            }
            got.push_back(std::move(message->bytes));
        }
    }
    std::function<void()> accepts;
    std::unique_ptr<Channel> a, b;
    net::Connection* raw_host = nullptr;
    net::Connection* raw_guest = nullptr;
    std::vector<Bytes> at_host, at_guest;
};

// Somebody between the two: takes the guest's call, calls the host himself, and passes everything on. He is an
// ordinary user of the library, so its encryption ends at him.
class Middle {
public:
    explicit Middle(std::string there) : there_(std::move(there)) { place = door_->listen().value(); }
    void step() {
        if (auto came = door_->accept()) {
            guest_ = std::move(came);
            host_ = door_->connect(there_);
        }
        if (guest_ && host_) {
            pass(*guest_, *host_);
            pass(*host_, *guest_);
        }
    }
    std::string place;
    Bytes seen;
    bool changes = false;

private:
    void pass(net::Connection& from, net::Connection& to) {
        while (const auto packet = from.receive()) {
            seen.insert(seen.end(), packet->begin(), packet->end());
            Bytes on = *packet;
            if (changes && on.size() > 60) {
                on[on.size() - 20] ^= 1U;
            }
            to.send(on);
        }
    }
    std::unique_ptr<net::LibraryConnector> door_ = listening();
    std::string there_;
    std::unique_ptr<net::Connection> guest_, host_;
};

constexpr std::string_view kPlan = "the fleet goes to the third star";

// Both sides with one seat and its word.
struct Words {
    std::unique_ptr<net::LibraryConnector> lines = listening({.first_packets = static_cast<int>(net::kLargestProof)});
    net::LibraryConnector calls{net::LibraryWay{.first_packets = static_cast<int>(net::kLargestProof)}};
    net::WordHost host{*lines, now, net::address_of, net::take_large};
    net::WordGuest guest{calls, now, net::take_large};
    Words() { REQUIRE(guest.use(host.offer(1))); }
};

}  // namespace

TEST_CASE("library line: encrypted, but it does not know who is there, and has no way to ask for it", "[net][line]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    const auto listens = listening();
    net::LibraryConnector& host = *listens;
    net::LibraryConnector guest;
    const auto place = host.listen();
    REQUIRE(place.has_value());
    Pair two(host, guest, place.value());
    const auto connected = [&] {
        return two.raw_host != nullptr && net::facts_of(*two.raw_host) && net::facts_of(*two.raw_guest);
    };
    REQUIRE(until(5000, [&] { two.step(); }, connected));
    for (const net::Connection* end : {two.raw_host, two.raw_guest}) {
        const auto facts = net::facts_of(*end);
        REQUIRE(facts);
        CHECK(facts->encrypted);
        CHECK_FALSE(facts->knows_the_other);
    }
    // Told to take only people with a certificate, it does not even listen: the open version has no authority to ask.
    SteamNetworkingIPAddr here;
    here.Clear();
    here.SetIPv4(0x7F000001, 41000);
    SteamNetworkingConfigValue_t only{};
    only.SetInt32(k_ESteamNetworkingConfig_IP_AllowWithoutAuth, 0);
    CHECK(SteamAPI_ISteamNetworkingSockets_CreateListenSocketIP(SteamAPI_SteamNetworkingSockets_v009(), here, 1,
                                                                &only) == k_HSteamListenSocket_Invalid);
}

TEST_CASE("library line: places that are none, and one where nobody answers", "[net][line]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    net::LibraryConnector guest;
    CHECK(guest.connect("localhost:4000") == nullptr);
    CHECK(guest.connect("127.0.0.1") == nullptr);
    CHECK(guest.connect("") == nullptr);
    // Another computer is none either until the home network opens (#2595): nothing is sent there. These addresses
    // belong to nobody, they are kept for examples.
    for (const char* other : {"192.0.2.1:47624", "198.51.100.7:47624", "[2001:db8::1]:47624"}) {
        CAPTURE(other);
        CHECK(guest.connect(other) == nullptr);
    }
    const auto line = guest.connect("127.0.0.1:41629");
    REQUIRE(line);
    CHECK(line->open());
    CHECK(until(20000, [] {}, [&] { return !line->open(); }));
}

TEST_CASE("library line: messages over the library: whole, once, in order, on a good and on a bad line",
          "[net][line]") {
    NEEDS_PORTS();
    net::LineWeather weather;
    std::size_t most = 200'000;
    Millis time = 30'000;
    SECTION("a good line") {}
    SECTION("5 of 100 lost, 5 twice, 10 late, 50 ms") {
        weather = {.lost = 5, .twice = 5, .mixed = 10, .late = 40, .delay = 50, .jitter = 10};
    }
    SECTION("20 of 100 lost, 100 ms") {
        weather = {.lost = 20, .twice = 5, .mixed = 10, .late = 100, .delay = 100};
        most = 20'000;
        time = 100'000;
    }
    const net::LineLibrary library(weather);
    Words words;
    const auto place = words.host.listen();
    REQUIRE(place.has_value());
    // On a very bad line the time for the proof can run out: then the person types the word again.
    const std::string word = words.host.word(1).value();
    std::unique_ptr<Pair> pair;
    for (int tries = 0; tries < 5 && (!pair || !pair->a); ++tries) {
        REQUIRE((tries == 0 || words.guest.use(word)));
        pair = std::make_unique<Pair>(words.host, words.guest, place.value());
        (void)until(20'000, [&] { pair->step(); }, [&] { return pair->a || pair->b->ended() != net::Ended::no; });
    }
    REQUIRE(pair->a);
    Pair& two = *pair;
    std::vector<Bytes> to_host;
    std::vector<Bytes> to_guest;
    for (std::uint32_t n = 0; n < 12; ++n) {
        to_host.push_back(made_up((n * 7919U) % most, n + 1));
        to_guest.push_back(made_up((n * 104'729U) % most, n + 100));
    }
    bool sent = false;
    const auto step = [&] {
        two.step();
        if (two.a && !sent) {
            sent = true;
            for (std::size_t n = 0; n < to_host.size(); ++n) {
                two.b->send(1, to_host[n], now());
                two.a->send(1, to_guest[n], now());
            }
        }
    };
    const bool all = until(
        time, step, [&] { return two.at_host.size() == to_host.size() && two.at_guest.size() == to_guest.size(); });
    INFO("host " << (two.a ? net::to_string(two.a->ended()) : "nobody") << ", guest " << net::to_string(two.b->ended())
                 << ", " << two.at_host.size() << " and " << two.at_guest.size() << " there");
    CHECK(all);
    CHECK((two.at_host == to_host));
    CHECK((two.at_guest == to_guest));
}

TEST_CASE("library line: somebody in the middle: with the library alone he reads everything, and nobody notices",
          "[net][line]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    const auto listens = listening();
    net::LibraryConnector& host = *listens;
    net::LibraryConnector guest;
    const auto place = host.listen();
    REQUIRE(place.has_value());
    Middle middle(place.value());
    Pair two(host, guest, middle.place);
    const auto step = [&] {
        middle.step();
        two.step();
    };
    two.b->send(1, text(kPlan), now());
    REQUIRE(until(10000, step, [&] { return !two.at_host.empty(); }));
    CHECK(two.at_host[0] == text(kPlan));
    CHECK(holds(middle.seen, kPlan));
    CHECK(two.a->ended() == net::Ended::no);
    CHECK(two.b->ended() == net::Ended::no);
}

TEST_CASE("library line: somebody in the middle: with the code word he can pass on, not read and not change",
          "[net][line]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    Words words;
    const std::string word = words.host.word(1).value();
    const auto place = words.host.listen();
    REQUIRE(place.has_value());
    Middle middle(place.value());
    Pair two(words.host, words.guest, middle.place);
    const auto step = [&] {
        middle.step();
        two.step();
    };
    two.b->send(1, text(kPlan), now());
    REQUIRE(until(10000, step, [&] { return !two.at_host.empty(); }));
    CHECK(two.at_host[0] == text(kPlan));
    CHECK(middle.seen.size() > 100);
    CHECK_FALSE(holds(middle.seen, kPlan));
    CHECK_FALSE(holds(middle.seen, word));
    // He changes one bit: the line ends, and nothing false arrives.
    middle.changes = true;
    two.b->send(1, text("and home again, all of us, as soon as it is over"), now());
    CHECK(until(10000, step, [&] { return two.a->ended() != net::Ended::no; }));
    CHECK(two.at_host.size() == 1);
}

TEST_CASE("library line: before the proof a large packet ends the line, and addresses are told", "[net][line]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    Words words;
    net::LibraryConnector stranger;
    const auto place = words.host.listen();
    REQUIRE(place.has_value());
    const auto line = stranger.connect(place.value());
    REQUIRE(line);
    CHECK(net::address_of(*line).home == "127.0.0.1");
    CHECK(net::address_of(*line).device == "127.0.0.1");
    line->send(Bytes(5000, 2));
    CHECK(until(
        5000,
        [&] {
            (void)words.host.accept();
            (void)line->receive();
        },
        [&] { return !line->open(); }));
}

TEST_CASE("library line: it listens on one address at home, never on all and never on one that others reach (#2595)",
          "[net][line][places]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    // All cards, next to a network between homes, another home (kept for examples), everybody in the network.
    for (const std::uint32_t address : {0x00000000U, 0x643FFFFFU, 0xCB007107U, 0xFFFFFFFFU}) {
        CAPTURE(net::text_of_ipv4(address));
        net::LibraryConnector door({.address = address, .reach = net::Reach::others});
        const auto place = door.listen();
        REQUIRE_FALSE(place.has_value());
        CHECK(place.error().find("no address at home") != std::string::npos);
    }
}

// The lock of the test programs (stay_here.cpp). It runs everywhere and opens nothing, also when the lock is broken:
// the address is none of this computer, and nobody is called before the first check has passed.
TEST_CASE("library line: a test program opens no port and calls nobody unless it is told that it may (#2595)",
          "[net][line][lock]") {
    const bool line = !openmoo2::content::environment_variable("OPENMOO2_LINE_TESTS").empty();
    const bool network = !openmoo2::content::environment_variable("OPENMOO2_NETWORK_TESTS").empty();
    const net::LineLibrary library;
    const auto says = [](std::uint32_t address) {
        net::LibraryConnector door({.port = 41999, .address = address, .reach = net::Reach::others});
        const auto place = door.listen();
        return place ? std::string{} : place.error();
    };
    if (!network) {
        REQUIRE(says(0x0AFEFDFC).find("may not open a port there") != std::string::npos);  // 10.254.253.252
        net::LibraryConnector guest({.reach = net::Reach::others});
        CHECK(guest.connect("192.0.2.1:41999") == nullptr);  // kept for examples
    }
    if (!line && !network) {
        REQUIRE(says(0x7F000001).find("may not open a port there") != std::string::npos);
        net::LibraryConnector guest({.reach = net::Reach::others});
        CHECK(guest.connect("127.0.0.1:41999") == nullptr);
    }
}

TEST_CASE("library line: whoever is farther away than allowed is not let in, and is not called (#2595)",
          "[net][line][network]") {
    NEEDS_NETWORK();
    const net::LineLibrary library;
    const auto homes = net::own_addresses(net::cards_of_this_computer());
    REQUIRE_FALSE(homes.empty());
    // The host listens on his address at home but takes only people of this computer. A call to that address comes from
    // it as well, so it is one from the home network.
    const auto host = listening({.address = homes.front(), .reach = net::Reach::here});
    const std::string place = host->listen().value();
    net::LibraryConnector only_here;
    CHECK(only_here.connect(place) == nullptr);
    net::LibraryConnector guest({.reach = net::Reach::home});
    auto line = guest.connect(place);
    REQUIRE(line);
    std::unique_ptr<net::Connection> came;
    const auto look = [&] {
        if (!came) {
            came = host->accept();
        }
        (void)line->receive();
    };
    CHECK(until(5000, look, [&] { return !line->open(); }));
    CHECK_FALSE(came);

    // The home network may come from now on.
    host->let_in(net::Reach::home);
    line = guest.connect(place);
    REQUIRE(line);
    REQUIRE(until(5000, look, [&] { return came != nullptr; }));
    CHECK(net::address_of(*came).reach == net::Reach::home);
    CHECK(net::address_of(*came).home == net::text_of_ipv4(homes.front()));
    // And no more: this one stays, he is the matter of whoever has him; the next one at the door goes.
    auto second = guest.connect(place);
    REQUIRE(second);
    host->let_in(net::Reach::here);
    std::unique_ptr<net::Connection> no_one;
    const auto look_again = [&] {
        if (!no_one) {
            no_one = host->accept();
        }
        (void)second->receive();
    };
    CHECK(until(5000, look_again, [&] { return !second->open(); }));
    CHECK_FALSE(no_one);
    (void)line->receive();
    CHECK(line->open());
}

// A game that is closed and opened again at once: the library gives the port back a little later (#2595).
TEST_CASE("library line: the port of a game that has just ended can be opened again at once (#2595)", "[net][line]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    auto first = listening();
    const std::string place = first->listen().value();
    const auto port = static_cast<std::uint16_t>(std::stoi(place.substr(place.find(':') + 1)));
    for (int n = 0; n < 5; ++n) {
        CAPTURE(n);
        first->stop_listening();
        auto next = std::make_unique<net::LibraryConnector>(net::LibraryWay{.port = port});
        const auto again = next->listen();
        INFO((again ? std::string{} : again.error()));
        REQUIRE(again.has_value());
        first = std::move(next);
    }
}

TEST_CASE("library line: when another address cannot be opened the game goes on at the old one (#2595)",
          "[net][line][network]") {
    NEEDS_NETWORK();
    const net::LineLibrary library;
    const auto homes = net::own_addresses(net::cards_of_this_computer());
    REQUIRE_FALSE(homes.empty());
    const auto other = listening({.address = homes.front(), .reach = net::Reach::home});
    const std::string taken = other->listen().value();
    const auto port = static_cast<std::uint16_t>(std::stoi(taken.substr(taken.find(':') + 1)));
    net::LibraryConnector host({.port = port});
    const auto here = host.listen();
    REQUIRE(here.has_value());
    const auto gets_in = [&](const std::string& place) {
        net::LibraryConnector guest({.reach = net::Reach::home});
        const auto line = guest.connect(place);
        std::unique_ptr<net::Connection> came;
        return line && until(
                           5000,
                           [&] {
                               if (!came) {
                                   came = host.accept();
                               }
                               (void)other->accept();
                           },
                           [&] { return came != nullptr; });
    };
    CHECK_FALSE(host.open_at(homes.front(), net::Reach::home).has_value());
    CHECK(gets_in(here.value()));
    // With the port free it moves, and nobody new comes in at the old address.
    other->stop_listening();
    const auto moved = host.open_at(homes.front(), net::Reach::home);
    INFO((moved ? std::string{} : moved.error()));
    REQUIRE(moved.has_value());
    CHECK(moved.value() == taken);
    CHECK(gets_in(taken));
}

#ifdef __linux__
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
constexpr bool kChecked = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
constexpr bool kChecked = true;
#else
constexpr bool kChecked = false;
#endif
#else
constexpr bool kChecked = false;
#endif

// The part of a program's memory that is in use now, in KiB.
std::int64_t memory_in_use() {
    std::ifstream now("/proc/self/statm");
    std::int64_t all = 0, used = 0;
    now >> all >> used;
    return used * sysconf(_SC_PAGESIZE) / 1024;
}

// What the host of the next test tells at its end.
struct HostSays {
    std::int64_t most = 0;  // KiB more than before anybody came
    std::size_t lines = 0;  // that have come in
    std::size_t least = 0;  // messages that wait at a line, 900 = it is full
};

// The host, in a program of its own, so that nothing but what he keeps is counted. He takes every line and never reads,
// until the strangers have seen that they are still there.
[[noreturn]] void host_keeps(int place_out, int go_on, int says_out) {
    HostSays says;
    bool good = false;
    {
        const net::LineLibrary library;
        std::random_device luck;
        std::unique_ptr<net::LibraryConnector> host;
        std::string place;
        for (int n = 0; n < 50 && place.empty(); ++n) {
            host = std::make_unique<net::LibraryConnector>(
                net::LibraryWay{.port = static_cast<std::uint16_t>(20000 + luck() % 40000),
                                .first_packets = static_cast<int>(net::kLargestProof)});
            const auto open = host->listen();
            place = open ? *open : std::string{};
        }
        const std::int64_t before = memory_in_use();
        good = !place.empty() && write(place_out, place.c_str(), place.size() + 1) > 0;
        std::vector<std::unique_ptr<net::Connection>> came;
        good = good && until(
                           60'000,
                           [&] {
                               while (auto line = host->accept()) {
                                   came.push_back(std::move(line));
                               }
                               says.most = std::max(says.most, memory_in_use() - before);
                           },
                           [go_on] {
                               pollfd told{.fd = go_on, .events = POLLIN, .revents = 0};
                               return poll(&told, 1, 0) > 0;
                           });
        says.lines = came.size();
        says.least = came.empty() ? 0 : 900;
        for (const auto& line : came) {
            std::size_t messages = 0;
            while (messages < 900 && line->receive()) {
                ++messages;
            }
            says.least = std::min(says.least, messages);
        }
    }
    good = good && write(says_out, &says, sizeof(says)) == static_cast<ssize_t>(sizeof(says));
    _exit(good ? 0 : 1);  // never back to the tests
}

// As many lines without a proof as a host takes, each of which sends as much as it can while he does not come to read:
// the library keeps it for him, 1000 messages and 1 MiB of a line, and what is being put together. The strangers use
// the library directly: a line of ours gives up when more waits than can leave.
TEST_CASE("library line: 64 strangers who send without end take a limited part of the host's memory (#2595)",
          "[net][line]") {
    NEEDS_PORTS();
    const std::size_t size = GENERATE(as<std::size_t>{}, net::kLargestProof, 1);
    CAPTURE(size);
    std::array<int, 2> place_of{}, go_on{}, says_to{};
    REQUIRE((pipe(place_of.data()) == 0 && pipe(go_on.data()) == 0 && pipe(says_to.data()) == 0));
    const pid_t host = fork();  // before the library and its thread run
    REQUIRE(host >= 0);
    if (host == 0) {
        host_keeps(place_of[1], go_on[0], says_to[1]);
    }
    std::array<char, 64> place{};
    REQUIRE(read(place_of[0], place.data(), place.size() - 1) > 0);
    std::map<std::string, int> ended;  // why, and how many
    {
        const net::LineLibrary library;
        ISteamNetworkingSockets* const sockets = SteamAPI_SteamNetworkingSockets_v009();
        constexpr int kRate = 384 << 10;  // more would only be lost on the way, and nothing would press the host
        std::array<SteamNetworkingConfigValue_t, 3> how{};
        how[0].SetInt32(k_ESteamNetworkingConfig_SendBufferSize, 1 << 20);
        how[1].SetInt32(k_ESteamNetworkingConfig_SendRateMin, kRate);
        how[2].SetInt32(k_ESteamNetworkingConfig_SendRateMax, kRate);
        SteamNetworkingIPAddr there;
        there.Clear();
        REQUIRE(there.ParseString(place.data()));
        std::vector<HSteamNetConnection> lines;
        for (std::size_t n = 0; n < net::WordHost::kMostUnproven; ++n) {
            lines.push_back(SteamAPI_ISteamNetworkingSockets_ConnectByIPAddress(
                sockets, there, static_cast<int>(how.size()), how.data()));
        }
        const Bytes packet = made_up(size, 7);
        (void)until(
            10'000,
            [&] {
                net::LineLibrary::look_after();
                for (const HSteamNetConnection line : lines) {
                    for (int n = 0; n < 10 && SteamAPI_ISteamNetworkingSockets_SendMessageToConnection(
                                                  sockets, line, packet.data(), static_cast<uint32>(packet.size()),
                                                  k_nSteamNetworkingSend_Reliable, nullptr) == k_EResultOK;
                         ++n) {
                    }
                }
            },
            [] { return false; });
        for (const HSteamNetConnection line : lines) {
            SteamNetConnectionInfo_t info;
            const bool known = SteamAPI_ISteamNetworkingSockets_GetConnectionInfo(sockets, line, &info);
            if (!known || info.m_eState != k_ESteamNetworkingConnectionState_Connected) {
                ++ended[known ? std::to_string(info.m_eState) + ", " + std::to_string(info.m_eEndReason) + ": " +
                                    std::string{info.m_szEndDebug}
                              : "gone"];
            }
        }
        CHECK(write(go_on[1], "x", 1) == 1);
        HostSays says;
        REQUIRE(read(says_to[0], &says, sizeof(says)) == static_cast<ssize_t>(sizeof(says)));
        std::cout << "64 strangers who send messages of " << size << " bytes: " << says.most
                  << " KiB more at the host, " << says.lines << " lines, at least " << says.least << " messages\n";
        // With the memory checker everything is so slow that lines still come in after this time, and it keeps freed
        // memory back (305 MiB also after everything was read). So there only the host's own faults count: he has to
        // get to his end, below.
        CHECK(says.lines > 0);
        if (!kChecked) {
            CHECK(ended.empty());  // nobody was sent away or has lost the line
            CHECK(says.lines == net::WordHost::kMostUnproven);
            // The large messages are 64 MiB: a build that is not optimised does not get so many through in this time.
#ifdef NDEBUG
            const bool all_through = true;
#else
            const bool all_through = size == 1;
#endif
            CHECK(says.least >= (all_through ? 900U : 1U));
            // Measured in an optimised build: 72 to 91 MiB with the largest messages, 16 to 20 MiB with the smallest
            // ones, both flat from the moment on in which every line is full.
            CHECK(says.most < 150 * 1024);
        }
    }
    int end = 0;
    REQUIRE(waitpid(host, &end, 0) == host);
    CHECK((WIFEXITED(end) && WEXITSTATUS(end) == 0));
    for (const int fd : {place_of[0], place_of[1], go_on[0], go_on[1], says_to[0], says_to[1]}) {
        close(fd);
    }
}
#endif

TEST_CASE("library line: who is there stays when nobody new comes in any more", "[net][line]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    const auto listens = listening();
    net::LibraryConnector& host = *listens;
    net::LibraryConnector guest;
    const auto place = host.listen();
    REQUIRE(place.has_value());
    Pair two(host, guest, place.value());
    two.b->send(1, text("one"), now());
    REQUIRE(until(5000, [&] { two.step(); }, [&] { return two.at_host.size() == 1; }));
    host.stop_listening();
    const auto late = guest.connect(place.value());
    REQUIRE(late);
    two.b->send(1, text("two"), now());
    const auto step = [&] {
        two.step();
        (void)late->receive();
    };
    CHECK(until(5000, step, [&] { return two.at_host.size() == 2 && !late->open(); }));
    CHECK(two.a->ended() == net::Ended::no);
}

TEST_CASE("library line: the goodbye arrives although the host closes everything at once", "[net][line][end]") {
    NEEDS_PORTS();
    const net::LineLibrary library({.delay = 50});
    auto host = listening();
    net::LibraryConnector guest;
    const auto place = host->listen();
    REQUIRE(place.has_value());
    Pair two(*host, guest, place.value());
    REQUIRE(until(5000, [&] { two.step(); }, [&] { return two.a != nullptr; }));
    two.b->send(1, text("one"), now());
    REQUIRE(until(5000, [&] { two.step(); }, [&] { return two.at_host.size() == 1; }));
    two.a->end(net::Ended::left);
    two.a.reset();
    two.accepts = [] {};
    host.reset();
    const Millis start = now();
    const auto step = [&] {
        net::LineLibrary::look_after();
        two.step();
    };
    CHECK(until(20000, step, [&] { return two.b->ended() != net::Ended::no; }));
    CHECK(two.b->ended() == net::Ended::left);
    CHECK(two.b->told());
    CHECK(now() - start < 2000);
}

TEST_CASE("library line: a closed line whose end nobody confirms is gone after three seconds", "[net][line][end]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    const auto listens = listening();
    net::LibraryConnector& host = *listens;
    net::LibraryConnector guest;
    const auto place = host.listen();
    REQUIRE(place.has_value());
    Pair two(host, guest, place.value());
    two.b->send(1, text("one"), now());
    REQUIRE(until(5000, [&] { two.step(); }, [&] { return two.at_host.size() == 1; }));
    net::LineLibrary::weather({.lost = 100});  // from now on nothing arrives
    two.raw_host->send(text("last words"));
    two.raw_host->close();
    CHECK(net::LineLibrary::leaving() == 1);
    const Millis start = now();
    CHECK(until(10000, [] { net::LineLibrary::look_after(); }, [] { return net::LineLibrary::leaving() == 0; }));
    CHECK(now() - start > 2500);
    CHECK(now() - start < 4000);
    // And many of them: only the last ones are kept.
    net::LineLibrary::weather({});
    std::vector<std::unique_ptr<net::Connection>> strangers;
    std::vector<std::unique_ptr<net::Connection>> came;
    for (int n = 0; n < 100; ++n) {
        strangers.push_back(guest.connect(place.value()));
    }
    const auto take = [&] {
        while (auto line = host.accept()) {
            came.push_back(std::move(line));
        }
    };
    REQUIRE(until(10000, take, [&] { return came.size() >= 60; }));
    net::LineLibrary::weather({.lost = 100});
    for (const auto& line : came) {
        line->send(text("no place for you"));
        line->close();
    }
    for (const auto& line : strangers) {
        line->send(text("let me in"));
        line->close();
    }
    CHECK(net::LineLibrary::leaving() == 64);
}

TEST_CASE("library line: the host opens again while a guest plays", "[net][line][end]") {
    NEEDS_PORTS();
    const net::LineLibrary library;
    const auto listens = listening();
    net::LibraryConnector& host = *listens;
    net::LibraryConnector guest;
    const auto place = host.listen();
    REQUIRE(place.has_value());
    Pair two(host, guest, place.value());
    two.b->send(1, text("one"), now());
    REQUIRE(until(5000, [&] { two.step(); }, [&] { return two.at_host.size() == 1; }));
    host.stop_listening();
    const auto again = host.listen();
    REQUIRE(again.has_value());
    CHECK(again.value() == place.value());
    std::unique_ptr<net::Connection> second;
    const auto line = guest.connect(place.value());
    CHECK(until(5000, [&] { second = host.accept(); }, [&] { return second != nullptr; }));
    two.b->send(1, text("two"), now());
    CHECK(until(5000, [&] { two.step(); }, [&] { return two.at_host.size() == 2; }));
}

// Started by nonsense.py (ctest: network_stranger), which sends to the host's port all the time and names it here.
TEST_CASE("a stranger sends nonsense: the host lives, and his guest notices nothing", "[.stranger]") {
    NEEDS_PORTS();
    const std::string port = openmoo2::content::environment_variable("OPENMOO2_STRANGER_PORT");
    REQUIRE_FALSE(port.empty());
    const net::LineLibrary library;
    const int proof = static_cast<int>(net::kLargestProof);
    net::LibraryConnector lines(
        net::LibraryWay{.port = static_cast<std::uint16_t>(std::stoi(port)), .first_packets = proof});
    net::LibraryConnector calls(net::LibraryWay{.first_packets = proof});
    net::WordHost host(lines, now, net::address_of, net::take_large);
    net::WordGuest guest(calls, now, net::take_large);
    REQUIRE(guest.use(host.offer(1)));
    const auto place = host.listen();
    REQUIRE(place.has_value());
    for (int round = 0; round < 3; ++round) {  // the first time with the word, then with the secret of the seat
        Pair two(host, guest, place.value());
        Millis next = 0;
        std::size_t sent = 0;
        const auto step = [&] {
            two.step();
            if (now() >= next && sent < 20) {
                next = now() + 100;
                two.b->send(1, made_up(1000 * sent, static_cast<std::uint32_t>(sent)), now());
                ++sent;
            }
        };
        REQUIRE(until(20'000, step, [&] { return two.at_host.size() == 20; }));
        CHECK((two.at_host.back() == made_up(19'000, 19)));
    }
}
#endif
