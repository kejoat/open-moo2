// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The code word without any network (#2457, #2483): the published numbers of the method, who gets in, what strangers
// and false hosts can do, and what somebody between two people can do to their packets. The line is the one of
// tests/net/bad_line.hpp without its faults, the clock is moved by the test.
#ifndef __APPLE__  // macOS has no line (src/net/CMakeLists.txt)
#include "openmoo2/net/word_door.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/net/src/code_word.hpp"
#include "bad_line.hpp"

using namespace openmoo2::net;
using Bytes = std::vector<std::uint8_t>;
using Line = std::unique_ptr<Connection>;

namespace {

constexpr const char* kPlace = "the next room";

Bytes from_hex(std::string_view hex) {
    Bytes out;
    for (std::size_t n = 0; n + 1 < hex.size(); n += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoi(std::string{hex.substr(n, 2)}, nullptr, 16)));
    }
    return out;
}
Point point_of(std::string_view hex) {
    Point out{};
    const Bytes from = from_hex(hex);
    REQUIRE(from.size() == out.size());
    std::ranges::copy(from, out.begin());
    return out;
}
Bytes text(std::string_view s) {
    return {s.begin(), s.end()};
}
Bytes joined(std::initializer_list<Data> parts) {
    Bytes out;
    for (const Data part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}
// Another word with the same first letter, so that it is meant for the same seat.
std::string other_word(std::string word) {
    word.back() = word.back() == 'A' ? 'B' : 'A';
    return word;
}

// A host with his seats and one wire that leads to him.
struct Room {
    Room() { REQUIRE(host.listen().has_value()); }
    // Everybody looks after his lines a few times. The clock stands still.
    void look() {
        for (int n = 0; n < 12; ++n) {
            while (auto line = host.accept()) {
                in.push_back(std::move(line));
            }
            for (const Line& line : out) {
                if (line) {
                    (void)line->receive();
                }
            }
        }
    }
    // Somebody types a word; his line, or null.
    Connection* join(WordGuest& who, std::string_view word) {
        REQUIRE(who.use(word));
        out.push_back(who.connect(kPlace));
        look();
        return out.back().get();
    }
    Millis now = 100'000;
    bad_line::Connector wire{now, {}, 1};
    std::string from = "home";                         // where the next one comes from; "*" = each from another address
    std::optional<std::array<std::uint8_t, 16>> at{};  // the same as the bytes of an address
    int others = 0;
    WordHost host{wire, [this] { return now; },
                  [this](const Connection&) -> Origin {
                      return at ? origin_of(*at) : from == "*" ? "other " + std::to_string(++others) : from;
                  }};
    WordGuest guest{wire, [this] { return now; }};
    std::vector<Line> in{}, out{};
};

// The packets by hand, as one who has written his own program sends them.
constexpr std::uint8_t kNo = 0, kGreeting = 1, kFirst = 2, kSecond = 3, kCallerProof = 4, kCalledProof = 5, kData = 7;
constexpr std::size_t kMarkSize = 64, kHeadSize = 24;

Point some_point() {
    Point out{};
    crypto_core_ristretto255_random(out.data());
    return out;
}
Bytes greeting(std::uint8_t version = kWordVersion) {
    return joined({Bytes{kGreeting, version}, Bytes(16, 3)});
}
Bytes first(const KnownName& name, const Point& point, std::uint8_t version = kWordVersion) {
    return joined({Bytes{kFirst, version}, name, Bytes(16, 5), point});
}
Bytes first(char letter, const Point& point, std::uint8_t version = kWordVersion) {
    return first(KnownName{static_cast<std::uint8_t>(letter)}, point, version);
}

// A guest with a word at a host whom the test plays by hand.
struct FalseHost {
    FalseHost() {
        REQUIRE(wire.listen().has_value());
        REQUIRE(guest.use("ABCD-EFGH"));
        line = guest.connect(kPlace);
        REQUIRE(line);
        line->send(text("my orders"));
        host = wire.accept();
        REQUIRE(host);
    }
    // Sends this and gives what the guest says to it; empty = nothing.
    Bytes say(const Bytes& packet) {
        host->send(packet);
        return hear();
    }
    Bytes hear() {
        const auto got = line->receive();
        CHECK_FALSE(got);
        return host->receive().value_or(Bytes{});
    }
    Millis now = 100'000;
    bad_line::Connector wire{now, {}, 1};
    WordGuest guest{wire, [this] { return now; }};
    Line line, host;
};

// Two people and somebody between them who sees every packet and passes on what he likes.
struct Between {
    // 0 = from the guest, 1 = from the host. Gives what goes on in its place.
    using Tricks = std::function<std::vector<Bytes>(int, const Bytes&)>;
    Between() {
        REQUIRE(host.listen().has_value());
        REQUIRE(to_guest.listen().has_value());
        connect(host.offer(1));
    }
    void connect(std::optional<std::string> word) {
        if (word) {
            REQUIRE(guest.use(*word));
        }
        at_guest = guest.connect(kPlace);
        REQUIRE(at_guest);
        his_guest = to_guest.accept();
        his_host = to_host.connect(kPlace);
        at_host.reset();
    }
    void look() {
        for (int n = 0; n < 12; ++n) {
            pass(0, *his_guest, *his_host);
            pass(1, *his_host, *his_guest);
            if (auto line = host.accept()) {
                at_host = std::move(line);
            }
            read(at_host.get(), host_got);
            read(at_guest.get(), guest_got);
        }
    }
    static void read(Connection* line, std::vector<Bytes>& got) {
        while (line != nullptr) {
            auto packet = line->receive();
            if (!packet) {
                return;
            }
            got.push_back(std::move(*packet));
        }
    }
    void pass(int side, Connection& from, Connection& to) {
        while (const auto packet = from.receive()) {
            seen.insert(seen.end(), packet->begin(), packet->end());
            for (const Bytes& on : tricks ? tricks(side, *packet) : std::vector<Bytes>{*packet}) {
                to.send(on);
            }
        }
    }
    Millis now = 100'000;
    bad_line::Connector to_host{now, {}, 1}, to_guest{now, {}, 2};
    WordHost host{to_host, [this] { return now; }, [](const Connection&) { return std::string{"home"}; }};
    WordGuest guest{to_guest, [this] { return now; }};
    Line at_guest, at_host, his_guest, his_host;
    Tricks tricks{};
    Bytes seen{};
    std::vector<Bytes> host_got{}, guest_got{};
};

}  // namespace

TEST_CASE("code word: the method: the numbers of the published draft, section B.3", "[net][word]") {
    REQUIRE(sodium_init() >= 0);
    const Bytes channel = from_hex("0b415f696e69746961746f720b425f726573706f6e646572");
    const Bytes session = from_hex("7e4b4791d6a8ef019b936c79fb7f2c57");
    Point generator{};
    cpace_generator(generator, data_of("Password"), channel, session);
    CHECK(generator == point_of("222b6b195fe84b1652badb6f6a3ae3d24341e7306967f0b8115b40d5698c7e56"));
    const Scalar ya = point_of("da3d23700a9e5699258aef94dc060dfda5ebb61f02a5ea77fad53f4ff0976d08");
    const Scalar yb = point_of("d2316b454718c35362d83d69df6320f38578ed5984651435e2949762d900b80d");
    Point a{};
    Point b{};
    REQUIRE(cpace_multiply(a, ya, generator));
    REQUIRE(cpace_multiply(b, yb, generator));
    CHECK(a == point_of("d6bac480f2c386c394efc7c47adb9925dcd2630b64f240c50f8d0eec482b9157"));
    CHECK(b == point_of("3ea7e0b19560d7c0b0f5734f63b955286dfa8232b5ebe63324e2d9e7433f7258"));
    Point common{};
    Point same{};
    REQUIRE(cpace_multiply(common, ya, b));
    REQUIRE(cpace_multiply(same, yb, a));
    CHECK(common == point_of("80b69a8a76457ab6a4d7f887a4bf6b55a2f80ac19c333f917a05fc9887c8b40f"));
    CHECK(same == common);
    Hash key{};
    cpace_key(key, session, common, {.point = a, .who = "ADa"}, {.point = b, .who = "ADb"});
    CHECK(Bytes(key.begin(), key.end()) ==
          from_hex("b69effbf61b51d56401c0f65601abe428de8206feaaf0e32198896dcae7b35cd"
                   "2b38950a39dfd5d4a79164614c2984f7daa460b588c1e80c3fa2068af7900447"));
}

TEST_CASE("code word: words: eight letters at random, the first one of its own for each seat", "[net][word]") {
    REQUIRE(sodium_init() >= 0);
    std::set<std::string> seen;
    for (int n = 0; n < 500; ++n) {
        const std::string word = make_word("ABC");
        CHECK(word.size() == 8);
        CHECK(word.find_first_not_of(kLetters) == std::string::npos);
        CHECK(std::string_view{"ABC"}.find(word[0]) == std::string_view::npos);
        seen.insert(word);
    }
    CHECK(seen.size() == 500);
    CHECK(known_from_word("abcd-efgh")->same(*known_from_word("ABCD EFGH")));
    for (const char* none : {"", "A", "ABCDEFG", "ABCDEFGHJ", "ABCDEFGI", "ABCD0FGH", "ABCD.FGH"}) {
        CHECK_FALSE(known_from_word(none));
    }
    Room room;
    std::set<char> firsts;
    for (int seat = 0; seat < 8; ++seat) {
        firsts.insert(room.host.offer(seat)[0]);
    }
    CHECK(firsts.size() == 8);
}

TEST_CASE("code word: the right word: in, on the seat of the word, and from then on with a secret", "[net][word]") {
    Room room;
    const std::string one = room.host.offer(1);
    const std::string two = room.host.offer(2);
    WordGuest second(room.wire, [&room] { return room.now; });
    REQUIRE(room.join(second, two) != nullptr);
    REQUIRE(room.join(room.guest, one) != nullptr);
    REQUIRE(room.in.size() == 2);
    CHECK(WordHost::seat_of(*room.in[0]) == 2);
    CHECK(WordHost::seat_of(*room.in[1]) == 1);
    CHECK_FALSE(room.host.word(1));
    REQUIRE(room.guest.secret());
    REQUIRE(room.host.secret(1));
    CHECK(room.guest.secret()->same(*room.host.secret(1)));
    CHECK_FALSE(room.guest.secret()->same(*second.secret()));
    room.out.back()->send(text("hello"));
    CHECK(room.in[1]->receive() == text("hello"));
    room.in[1]->send(text("welcome"));
    CHECK(room.out.back()->receive() == text("welcome"));

    // He comes back by himself with the secret, and after a new start of either program, too.
    room.out.push_back(room.guest.connect(kPlace));
    room.look();
    REQUIRE(room.in.size() == 3);
    CHECK(WordHost::seat_of(*room.in[2]) == 1);
    const auto kept = room.guest.secret();
    WordGuest again(room.wire, [&room] { return room.now; });
    REQUIRE(again.use(*kept));
    REQUIRE(room.host.keep(1, *kept));
    room.out.push_back(again.connect(kPlace));
    room.look();
    REQUIRE(room.in.size() == 4);
    CHECK(WordHost::seat_of(*room.in[3]) == 1);

    // Whoever has overheard the word comes too late.
    WordGuest late(room.wire, [&room] { return room.now; });
    (void)room.join(late, one);
    CHECK(room.in.size() == 4);
    CHECK(late.why() == WordEnd::wrong_word);
    // A seat that was taken back lets nobody in with its secret.
    room.host.take_back(1);
    room.out.push_back(again.connect(kPlace));
    room.look();
    CHECK(room.in.size() == 4);
    CHECK(again.why() == WordEnd::wrong_word);
}

TEST_CASE("code word: a wrong word has an end of its own, and no program tries again by itself", "[net][word]") {
    Room room;
    const std::string word = room.host.offer(1);
    (void)room.join(room.guest, other_word(word));
    CHECK(room.in.empty());
    CHECK(room.guest.why() == WordEnd::wrong_word);
    CHECK_FALSE(room.out.back()->open());
    CHECK(room.guest.connect(kPlace) == nullptr);
    CHECK_FALSE(room.guest.secret());
    REQUIRE(room.join(room.guest, word) != nullptr);
    CHECK(room.in.size() == 1);
    CHECK(room.guest.why() == WordEnd::no);
}

TEST_CASE("code word: in a home network one device does not lock out the others (#2650)", "[net][word]") {
    Room room;
    const auto address = [](std::array<std::uint8_t, 8> home, std::uint8_t device) {
        std::array<std::uint8_t, 16> out{};
        std::ranges::copy(home, out.begin());
        out[15] = device;
        return out;
    };
    // Somebody types a word at this address: why he does not get in, or WordEnd::no when he does.
    const auto types = [&](const std::array<std::uint8_t, 16>& at, const std::string& word) {
        room.at = at;
        WordGuest who(room.wire, [&room] { return room.now; });
        const std::size_t before = room.in.size();
        (void)room.join(who, word);
        return room.in.size() > before ? WordEnd::no : who.why();
    };
    const auto wrong_words = [&](const std::array<std::uint8_t, 16>& at, const std::string& word) {
        for (int n = 0; n < WordHost::kWrongOfAddress; ++n) {
            CHECK(types(at, other_word(word)) == WordEnd::wrong_word);
        }
        CHECK(types(at, word) == WordEnd::busy);  // from there not with the right one either
    };
    // Addresses of a home network: fe80::/10 and fc00::/7.
    for (const std::array<std::uint8_t, 8> home :
         {std::array<std::uint8_t, 8>{0xFE, 0x80}, std::array<std::uint8_t, 8>{0xFD, 0x12, 0x34}}) {
        CAPTURE(int{home[0]});
        const std::string word = room.host.offer(1);
        wrong_words(address(home, 1), word);
        CHECK(types(address(home, 2), word) == WordEnd::no);
    }
    // One home on the internet: all its devices count as one.
    const std::string word = room.host.offer(1);
    const std::array<std::uint8_t, 8> far{0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 7},
        other{0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 8};
    wrong_words(address(far, 1), word);
    CHECK(types(address(far, 2), word) == WordEnd::busy);
    CHECK(types(address(other, 2), word) == WordEnd::no);
    // The waiting places go by the home everywhere, and an IPv4 address has only one name.
    CHECK(origin_of(address({0xFE, 0x80}, 1)).home == origin_of(address({0xFE, 0x80}, 2)).home);
    const Origin four = origin_of(std::array<std::uint8_t, 16>{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 192, 0, 2, 1});
    CHECK(four.home == "192.0.2.1");
    CHECK(four.device == four.home);
}

TEST_CASE("code word: where somebody comes from says how far away he is (#2595)", "[net][word]") {
    CHECK(Origin("home").reach == Reach::others);  // nobody has said it
    CHECK(origin_of(bytes_of_ipv4(0x7F000001)).reach == Reach::here);
    CHECK(origin_of(bytes_of_ipv4(0xC0A80114)).reach == Reach::home);
    CHECK(origin_of(bytes_of_ipv4(0x64400001)).reach == Reach::others);
    AddressBytes six{0xFE, 0x80};
    six[15] = 1;
    CHECK(origin_of(six).reach == Reach::home);
    six = {0x20, 0x01, 0x0D, 0xB8};
    CHECK(origin_of(six).reach == Reach::others);
}

TEST_CASE("code word: no more people of other homes: who has proved nothing goes, who has a seat stays (#2595)",
          "[net][word]") {
    Room room;
    const std::string seated = room.host.offer(1), waiting = room.host.offer(2);
    const auto comes_from = [&](std::uint32_t ipv4) { room.at = bytes_of_ipv4(ipv4); };
    const auto silent = [&] {
        room.out.push_back(room.wire.connect(kPlace));
        room.look();
        return room.out.size() - 1;  // room.out moves its lines when it grows, so a number
    };
    // One with a word from another home, in on seat 1. Then three who say nothing: another home, this home, and a
    // network between homes.
    comes_from(0xCB007107);  // 203.0.113.7, kept for examples
    Connection* const proven = room.join(room.guest, seated);
    REQUIRE(room.in.size() == 1);
    comes_from(0xCB007108);
    const std::size_t far_away = silent();
    comes_from(0xC0A80114);
    const std::size_t close_by = silent();
    comes_from(0x64400001);
    const std::size_t between = silent();
    REQUIRE((room.out[far_away]->open() && room.out[close_by]->open() && room.out[between]->open()));

    room.host.only(Reach::home);
    room.look();
    CHECK_FALSE(room.out[far_away]->open());
    CHECK_FALSE(room.out[between]->open());
    CHECK(room.out[close_by]->open());
    CHECK(proven->open());
    REQUIRE(room.in.size() == 1);
    CHECK(room.in[0]->open());
    // At home a word goes on as before.
    WordGuest other{room.wire, [&room] { return room.now; }};
    comes_from(0xC0A80115);
    (void)room.join(other, waiting);
    CHECK(room.in.size() == 2);
}

TEST_CASE("code word: wrong words are counted: five from one address, 2000 for a word in all", "[net][word]") {
    Room room;
    const std::string word = room.host.offer(1);
    const auto try_wrong = [&room, &word] {
        WordGuest stranger(room.wire, [&room] { return room.now; });
        (void)room.join(stranger, other_word(word));
        return stranger.why();
    };
    SECTION("one address") {
        for (int n = 0; n < WordHost::kWrongOfAddress; ++n) {
            CHECK(try_wrong() == WordEnd::wrong_word);
        }
        CHECK(try_wrong() == WordEnd::busy);
        (void)room.join(room.guest, word);  // from there not with the right one either
        CHECK(room.guest.why() == WordEnd::busy);
        CHECK(room.in.empty());
        room.from = "another home";
        (void)room.join(room.guest, word);
        CHECK(room.in.size() == 1);
        room.from = "home";
        room.now += WordHost::kWrongTime;
        CHECK(try_wrong() == WordEnd::wrong_word);  // heard again
    }
    SECTION("many addresses: the word stays the same, and the honest guest gets in with it") {
        for (int n = 0; n < 100; ++n) {
            room.from = "stranger " + std::to_string(n);
            CHECK(try_wrong() == WordEnd::wrong_word);
        }
        CHECK(room.host.word(1) == word);
        CHECK(room.host.wrong_tries(1) == 100);  // the page warns from kWarnFrom on
        room.from = "home";
        (void)room.join(room.guest, word);
        CHECK(room.in.size() == 1);
        CHECK(room.host.wrong_tries(1) == 0);
    }
    SECTION("many lines at once from one address: five are heard") {
        std::vector<Line> lines;
        for (int n = 0; n < 20; ++n) {
            lines.push_back(room.wire.connect(kPlace));
            lines.back()->send(first(word[0], some_point()));
        }
        room.look();
        for (const Line& line : lines) {
            line->send(joined({Bytes{kCallerProof}, Bytes(kMarkSize, 0)}));
        }
        room.look();
        CHECK(room.host.wrong_tries(1) == WordHost::kWrongOfAddress);
    }
    SECTION("whoever is shut out cannot use up the tries of a word") {
        for (int n = 0; n < 50; ++n) {
            const Line line = room.wire.connect(kPlace);
            line->send(first(word[0], some_point()));
            line->send(joined({Bytes{kCallerProof}, Bytes(kMarkSize, 0)}));  // blind, at once
            room.look();
        }
        CHECK(room.host.wrong_tries(1) == WordHost::kWrongOfAddress);
        CHECK(room.host.word(1) == word);
    }
}

TEST_CASE("code word: after 2000 wrong tries the offer is closed, and the page can tell it from a used word",
          "[net][word]") {
    using Offer = WordHost::Offer;
    Room room;
    CHECK(room.host.offer_of(1) == Offer::none);
    CHECK(room.host.wrong_tries(1) == 0);
    const std::string word = room.host.offer(1);
    const std::string used = room.host.offer(2);
    int tries = 0;
    while (room.host.offer_of(1) == Offer::waits && tries < 3000) {
        room.from = "stranger " + std::to_string(++tries);
        const Line line = room.wire.connect(kPlace);
        line->send(first(word[0], some_point()));
        line->send(joined({Bytes{kCallerProof}, Bytes(kMarkSize, 0)}));
        room.look();
        room.in.clear();
    }
    CHECK(tries == WordHost::kWrongOfWord);
    CHECK(room.host.offer_of(1) == Offer::closed);
    CHECK_FALSE(room.host.word(1));
    CHECK(room.host.wrong_tries(1) == WordHost::kWrongOfWord);
    CHECK(room.host.word(2) == used);  // the other seat has nothing to do with it
    room.from = "home";
    (void)room.join(room.guest, used);
    CHECK(room.in.size() == 1);
    CHECK(room.host.offer_of(2) == Offer::used);
    WordGuest late(room.wire, [&room] { return room.now; });
    (void)room.join(late, word);
    CHECK(late.why() == WordEnd::wrong_word);
    (void)room.join(late, room.host.offer(1));
    CHECK(room.in.size() == 2);
    CHECK(room.host.offer_of(1) == Offer::used);
}

TEST_CASE("code word: wrong words of others at his address do not keep a guest out who has a seat", "[net][word]") {
    Room room;
    (void)room.join(room.guest, room.host.offer(1));
    REQUIRE(room.in.size() == 1);
    const std::string word = room.host.offer(2);
    for (int n = 0; n < 2 * WordHost::kWrongOfAddress; ++n) {
        WordGuest brother(room.wire, [&room] { return room.now; });
        (void)room.join(brother, other_word(word));
    }
    // And two of his lines say nothing.
    const Line one = room.wire.connect(kPlace);
    const Line two = room.wire.connect(kPlace);
    room.look();
    room.out.push_back(room.guest.connect(kPlace));
    room.look();
    REQUIRE(room.in.size() == 2);
    CHECK(WordHost::seat_of(*room.in[1]) == 1);
    WordGuest other(room.wire, [&room] { return room.now; });
    (void)room.join(other, word);
    CHECK(other.why() == WordEnd::busy);  // a word is not heard from there for a while
}

TEST_CASE("code word: a stream of strangers does not push out a guest who is proving himself", "[net][word]") {
    Room room;
    const std::string word = room.host.offer(1);
    std::vector<Line> strangers;
    const auto rounds = [&](Connection& line, int each) {
        const std::size_t before = room.in.size();
        room.from = "*";
        for (int n = 0; n < 12 && room.in.size() == before; ++n) {
            for (int k = 0; k < each; ++k) {
                strangers.push_back(room.wire.connect(kPlace));
            }
            while (auto in = room.host.accept()) {
                room.in.push_back(std::move(in));
            }
            (void)line.receive();
        }
        return room.in.size() > before;
    };
    REQUIRE(room.guest.use(word));
    room.out.push_back(room.guest.connect(kPlace));
    room.from = "home";
    REQUIRE_FALSE(room.host.accept());
    CHECK(rounds(*room.out.back(), 8));  // with a word: as long as the places last
    // With the secret of a seat: once he has named it, however many come.
    for (int again = 0; again < 6; ++again) {
        room.from = "home";
        room.out.push_back(room.guest.connect(kPlace));
        REQUIRE_FALSE(room.host.accept());
        (void)room.out.back()->receive();
        REQUIRE(rounds(*room.out.back(), 60));  // nearly every place gets somebody else in each round
        CHECK(WordHost::seat_of(*room.in.back()) == 1);
    }
}

TEST_CASE("code word: one address with many lines gives way, not the guest: from his own address and from another one",
          "[net][word]") {
    Room room;
    (void)room.join(room.guest, room.host.offer(1));
    REQUIRE(room.in.size() == 1);
    std::vector<Line> strangers;
    // `each` new ones in every round, who name a seat and say nothing more.
    const auto rounds = [&](Connection& line, const std::string& address, int each) {
        const std::size_t before = room.in.size();
        room.from = address;
        for (int n = 0; n < 12 && room.in.size() == before; ++n) {
            for (int k = 0; k < each; ++k) {
                strangers.push_back(room.wire.connect(kPlace));
                strangers.back()->send(first('A', some_point()));
            }
            while (auto in = room.host.accept()) {
                room.in.push_back(std::move(in));
            }
            (void)line.receive();
        }
        return room.in.size() > before;
    };
    // His own address, a few in each round: he comes back with his secret.
    room.out.push_back(room.guest.connect(kPlace));
    REQUIRE_FALSE(room.host.accept());
    CHECK(rounds(*room.out.back(), "home", 8));
    // Another address with as many as it likes: new ones with a word get in all the same.
    for (int seat = 2; seat < 8; ++seat) {
        INFO("seat " << seat);
        WordGuest guest(room.wire, [&room] { return room.now; });
        REQUIRE(guest.use(room.host.offer(seat)));
        room.from = "home " + std::to_string(seat);
        room.out.push_back(guest.connect(kPlace));
        REQUIRE_FALSE(room.host.accept());
        REQUIRE(rounds(*room.out.back(), "flat", 60));
        CHECK(WordHost::seat_of(*room.in.back()) == seat);
    }
}

TEST_CASE("code word: somebody with a seat cannot take all places with the name of his secret", "[net][word]") {
    Room room;
    (void)room.join(room.guest, room.host.offer(1));
    REQUIRE(room.guest.secret());
    const std::string word = room.host.offer(2);
    std::vector<Line> lines;
    for (int n = 0; n < 64; ++n) {
        room.from = "network " + std::to_string(n / 2);
        lines.push_back(room.wire.connect(kPlace));
        lines.back()->send(first(room.guest.secret()->name, some_point()));
        CHECK_FALSE(room.host.accept());
    }
    CHECK_FALSE(room.host.accept());
    room.from = "home";
    WordGuest other(room.wire, [&room] { return room.now; });
    (void)room.join(other, word);
    REQUIRE(room.in.size() == 2);
    CHECK(WordHost::seat_of(*room.in[1]) == 2);
    room.out.push_back(room.guest.connect(kPlace));  // and the owner of the seat himself
    room.look();
    REQUIRE(room.in.size() == 3);
    CHECK(WordHost::seat_of(*room.in[2]) == 1);
}

TEST_CASE("code word: after a refusal somebody with a secret tries again without typing, and keeps it", "[net][word]") {
    Millis now = 0;
    Room room;
    (void)room.join(room.guest, room.host.offer(1));
    const Known mine = room.guest.secret().value();
    bad_line::Connector wire(now, {}, 1);
    REQUIRE(wire.listen().has_value());
    WordGuest guest(wire, [&now] { return now; });
    CHECK_FALSE(guest.try_again());
    REQUIRE(guest.use(mine));
    const Line line = guest.connect(kPlace);
    const Line host = wire.accept();
    host->send(Bytes{kNo, static_cast<std::uint8_t>(WordEnd::wrong_word), kWordVersion});
    (void)line->receive();
    CHECK(guest.why() == WordEnd::wrong_word);
    CHECK(guest.connect(kPlace) == nullptr);
    CHECK(guest.secret()->same(mine));
    CHECK(guest.try_again());
    CHECK(guest.connect(kPlace) != nullptr);
    REQUIRE(guest.use("ABCDEFGH"));
    CHECK_FALSE(guest.try_again());  // a word is typed again
}

TEST_CASE("code word: somebody who has a seat does not guess at the words of others in between", "[net][word]") {
    Room room;
    (void)room.join(room.guest, room.host.offer(1));
    REQUIRE(room.in.size() == 1);
    const std::string word = room.host.offer(2);
    int wrong = 0;
    for (int round = 0; round < 4; ++round) {
        for (int n = 0; n < WordHost::kWrongOfAddress - 1; ++n) {
            WordGuest guesses(room.wire, [&room] { return room.now; });
            (void)room.join(guesses, other_word(word));
            wrong += guesses.why() == WordEnd::wrong_word ? 1 : 0;
        }
        room.out.push_back(room.guest.connect(kPlace));
        room.look();
    }
    CHECK(wrong == WordHost::kWrongOfAddress);
    CHECK(room.host.word(2) == word);
}

TEST_CASE("code word: secrets of other games are no guesses at a word, but not heard without end (#2595)",
          "[net][word]") {
    Room room;
    const std::string word = room.host.offer(1);
    Room elsewhere;
    (void)elsewhere.join(elsewhere.guest, elsewhere.host.offer(1));
    const Known other = elsewhere.guest.secret().value();
    const auto tries = [&room, &other] {
        WordGuest person(room.wire, [&room] { return room.now; });
        REQUIRE(person.use(other));
        room.out.push_back(person.connect(kPlace));
        room.look();
        return person.why();
    };
    for (int n = 0; n < WordHost::kWrongSecretsOfAddress; ++n) {
        REQUIRE(tries() == WordEnd::wrong_word);
    }
    CHECK(room.host.wrong_tries(1) == 0);
    CHECK(tries() == WordEnd::busy);
    // His words are heard all the same, and count for themselves.
    WordGuest wrong(room.wire, [&room] { return room.now; });
    (void)room.join(wrong, other_word(word));
    CHECK(wrong.why() == WordEnd::wrong_word);
    CHECK(room.host.wrong_tries(1) == 1);
    (void)room.join(room.guest, word);
    CHECK(room.in.size() == 1);
    // A right secret is heard from there, too, and after ten minutes the others again.
    for (int n = 0; n < WordHost::kWrongSecretsOfAddress; ++n) {
        (void)tries();
    }
    REQUIRE(room.guest.try_again());
    room.out.push_back(room.guest.connect(kPlace));
    room.look();
    CHECK(room.in.size() == 2);
    room.now += WordHost::kWrongTime;
    CHECK(tries() == WordEnd::wrong_word);
}

TEST_CASE("code word: a secret out of a file is looked at before it is used", "[net][word]") {
    Room room;
    (void)room.join(room.guest, room.host.offer(1));
    const Known good = room.guest.secret().value();
    CHECK(good.seat_secret());
    Known zeros = good;
    zeros.secret = {};
    Known no_name = good;
    no_name.name = {};
    Known short_one = good;
    short_one.size = 31;
    for (const Known& bad : {Known{}, zeros, no_name, short_one, *known_from_word("ABCDEFGH")}) {
        CHECK_FALSE(room.host.keep(1, bad));
        CHECK_FALSE(room.guest.use(bad));
    }
    CHECK(room.host.secret(1)->same(good));  // both are as they were
    CHECK(room.guest.secret()->same(good));
    CHECK_FALSE(room.host.keep(2, good));  // one secret opens one seat
    CHECK(room.host.offer_of(2) == WordHost::Offer::none);
}

TEST_CASE("code word: what the one who is called says before the proof arrives after it", "[net][word]") {
    Millis now = 0;
    bad_line::Connector wire(now, {}, 1);
    REQUIRE(wire.listen().has_value());
    const Known word = *known_from_word("ABCDEFGH");
    const auto clock = [&now] { return now; };
    ProvenConnection guest(wire.connect(kPlace), word, clock);
    ProvenConnection host(wire.accept(), [&word](const KnownName&) { return std::optional{word}; }, clock);
    host.send(text("welcome"));
    guest.send(text("hello"));
    std::optional<Bytes> at_guest;
    std::optional<Bytes> at_host;
    for (int n = 0; n < 12; ++n) {
        at_guest = at_guest ? at_guest : guest.receive();
        at_host = at_host ? at_host : host.receive();
    }
    CHECK(at_guest == text("welcome"));
    CHECK(at_host == text("hello"));
}

TEST_CASE("code word: strangers who say nothing keep nobody out", "[net][word]") {
    Room room;
    const std::string word = room.host.offer(1);
    std::vector<Line> silent;
    SECTION("from his own address") {
        for (int n = 0; n < 10; ++n) {
            silent.push_back(room.wire.connect(kPlace));
        }
        room.look();
        CHECK(std::ranges::all_of(silent, [](const Line& l) { return l->open(); }));
        (void)room.join(room.guest, word);
        CHECK(room.in.size() == 1);
    }
    SECTION("one goes when all places are taken") {
        for (int n = 0; n < 100; ++n) {
            room.from = "stranger " + std::to_string(n);
            silent.push_back(room.wire.connect(kPlace));
            room.look();
        }
        CHECK(std::ranges::count_if(silent, [](const Line& l) {
                  while (l->receive()) {
                  }
                  return l->open();
              }) == static_cast<std::ptrdiff_t>(WordHost::kMostUnproven));
        room.from = "home";
        (void)room.join(room.guest, word);
        CHECK(room.in.size() == 1);
    }
    SECTION("five seconds without a word") {
        silent.push_back(room.wire.connect(kPlace));
        room.look();
        room.now += kFirstTime + 1;
        room.look();
        (void)silent[0]->receive();
        CHECK_FALSE(silent[0]->receive());
        CHECK_FALSE(silent[0]->open());
    }
    SECTION("a packet that is too large for a proof") {
        silent.push_back(room.wire.connect(kPlace));
        silent[0]->send(Bytes(kLargestProof + 1, kFirst));
        room.look();
        (void)silent[0]->receive();
        CHECK_FALSE(silent[0]->receive());
        CHECK_FALSE(silent[0]->open());
    }
}

TEST_CASE("code word: a false host does not get in and hears nothing", "[net][word]") {
    REQUIRE(sodium_init() >= 0);
    FalseHost f;
    SECTION("he guesses a proof") {
        CHECK(f.say(greeting()).front() == kFirst);
        const Bytes proof = f.say(joined({Bytes{kSecond}, some_point()}));
        CHECK(proof.front() == kCallerProof);
        CHECK(proof.size() == 1 + kMarkSize);
        CHECK(f.say(joined({Bytes{kCalledProof}, Bytes(kMarkSize + kHeadSize, 0)})).empty());
        CHECK(f.guest.why() == WordEnd::wrong_word);
    }
    SECTION("he sends the guest's own packets back") {
        const Bytes his = f.say(greeting());
        const Bytes proof = f.say(joined({Bytes{kSecond}, Data{his}.last(32)}));
        REQUIRE(proof.size() == 1 + kMarkSize);
        CHECK(f.say(joined({Bytes{kCalledProof}, Data{proof}.subspan(1), Bytes(kHeadSize, 0)})).empty());
        CHECK(f.guest.why() == WordEnd::wrong_word);
    }
    SECTION("he has seen the guest's proof and says nothing") {
        (void)f.say(greeting());
        CHECK(f.say(joined({Bytes{kSecond}, some_point()})).front() == kCallerProof);
        f.now += kProofTime + 1;
        CHECK(f.hear().empty());
        CHECK(f.guest.why() == WordEnd::wrong_word);
    }
    SECTION("he has seen it and cuts the line") {
        (void)f.say(greeting());
        CHECK(f.say(joined({Bytes{kSecond}, some_point()})).front() == kCallerProof);
        f.host->close();
        CHECK(f.hear().empty());
        CHECK(f.guest.why() == WordEnd::wrong_word);
    }
    SECTION("he has seen it and says something else: busy, nothing, nonsense, another version") {
        for (const Bytes& other :
             {Bytes{kNo, static_cast<std::uint8_t>(WordEnd::busy), kWordVersion}, Bytes{kNo}, Bytes{99}, Bytes{},
              Bytes{kNo, static_cast<std::uint8_t>(WordEnd::other_version), kWordVersion}, greeting(),
              Bytes(2000, 7)}) {
            FalseHost g;
            (void)g.say(greeting());
            CHECK(g.say(joined({Bytes{kSecond}, some_point()})).front() == kCallerProof);
            CHECK(g.say(other).empty());
            CHECK(g.guest.why() == WordEnd::wrong_word);
            CHECK(g.guest.connect(kPlace) == nullptr);
        }
        return;
    }
    SECTION("the guest's program closes the line or calls again while it waits for the host's proof") {
        for (const int how : {0, 1, 2}) {
            FalseHost g;
            (void)g.say(greeting());
            CHECK(g.say(joined({Bytes{kSecond}, some_point()})).front() == kCallerProof);
            if (how == 0) {
                g.line->close();
            } else if (how == 1) {
                g.line.reset();
            }
            CHECK(g.guest.connect(kPlace) == nullptr);
            CHECK(g.guest.why() == WordEnd::wrong_word);
        }
        return;
    }
    SECTION("points that are none, and the neutral one (B.3.11)") {
        for (const char* bad : {"2b3c6b8c4f3800e7aef6864025b4ed79bd599117e427c41bd47d93d654b4a51c",
                                "0000000000000000000000000000000000000000000000000000000000000000"}) {
            FalseHost g;
            (void)g.say(greeting());
            CHECK(g.say(joined({Bytes{kSecond}, point_of(bad)})).empty());
            CHECK(g.guest.why() == WordEnd::broken);
            CHECK_FALSE(g.line->open());
        }
        return;
    }
    SECTION("a packet at the wrong time") {
        CHECK(f.say(joined({Bytes{kCalledProof}, Bytes(kMarkSize + kHeadSize, 0)})).empty());
        CHECK(f.guest.why() == WordEnd::broken);
        return;
    }
    CHECK_FALSE(f.line->open());
    CHECK_FALSE(f.guest.secret());
    CHECK(f.guest.connect(kPlace) == nullptr);
}

TEST_CASE("code word: a line that breaks at the proof of a secret is only a broken line", "[net][word]") {
    Room room;
    (void)room.join(room.guest, room.host.offer(1));
    REQUIRE(room.guest.secret());
    Millis now = 0;
    bad_line::Connector wire(now, {}, 1);
    REQUIRE(wire.listen().has_value());
    WordGuest guest(wire, [&now] { return now; });
    REQUIRE(guest.use(*room.guest.secret()));
    const Line line = guest.connect(kPlace);
    const Line host = wire.accept();
    host->send(greeting());
    (void)line->receive();
    host->send(joined({Bytes{kSecond}, some_point()}));
    (void)line->receive();
    host->close();
    (void)line->receive();
    CHECK(guest.why() == WordEnd::cut);
    CHECK(guest.connect(kPlace) != nullptr);  // his program may try again
}

TEST_CASE("code word: bad points and other versions at the host", "[net][word]") {
    Room room;
    const std::string word = room.host.offer(1);
    for (const char* bad : {"2b3c6b8c4f3800e7aef6864025b4ed79bd599117e427c41bd47d93d654b4a51c",
                            "0000000000000000000000000000000000000000000000000000000000000000"}) {
        const Line line = room.wire.connect(kPlace);
        line->send(first(word[0], point_of(bad)));
        room.look();
        CHECK(line->receive()->front() == kGreeting);
        CHECK_FALSE(line->receive());
        CHECK_FALSE(line->open());
    }
    const Line newer = room.wire.connect(kPlace);
    newer->send(first(word[0], some_point(), kWordVersion + 1));
    room.look();
    CHECK(newer->receive()->front() == kGreeting);
    CHECK(newer->receive() == Bytes{kNo, static_cast<std::uint8_t>(WordEnd::other_version), kWordVersion});

    FalseHost f;
    CHECK(f.say(greeting(kWordVersion + 1)).empty());
    CHECK(f.guest.why() == WordEnd::other_version);
    CHECK(f.guest.connect(kPlace) == nullptr);
    CHECK(room.host.word(1) == word);
}

TEST_CASE("code word: nobody learns whether a seat with a letter exists", "[net][word]") {
    Room room;
    const std::string word = room.host.offer(1);
    for (const char letter : {word[0], word[0] == 'A' ? 'B' : 'A'}) {
        const Line line = room.wire.connect(kPlace);
        line->send(first(letter, some_point()));
        room.look();
        CHECK(line->receive()->front() == kGreeting);
        CHECK(line->receive()->front() == kSecond);
        line->send(joined({Bytes{kCallerProof}, Bytes(kMarkSize, 0)}));
        room.look();
        CHECK(line->receive() == Bytes{kNo, static_cast<std::uint8_t>(WordEnd::wrong_word), kWordVersion});
    }
}

TEST_CASE("code word: somebody with a word of his own does not get between two others", "[net][word]") {
    // He knows the word of seat 2 and plays the host to the guest of seat 1.
    Room room;
    const std::string one = room.host.offer(1);
    const std::string two = room.host.offer(2);
    bad_line::Connector to_him(room.now, {}, 3);
    WordHost he(to_him, [&room] { return room.now; }, [](const Connection&) { return std::string{"home"}; });
    REQUIRE(he.listen().has_value());
    // The best he can do: a word of his own under the first letter of the other one.
    while (he.offer(1)[0] != one[0]) {
    }
    WordGuest guest(to_him, [&room] { return room.now; });
    REQUIRE(guest.use(one));
    const Line line = guest.connect(kPlace);
    for (int n = 0; n < 12; ++n) {
        CHECK_FALSE(he.accept());
        CHECK_FALSE(line->receive());
    }
    CHECK(guest.why() == WordEnd::wrong_word);
    // And his word gives him his own seat, never the other one.
    (void)room.join(room.guest, two);
    REQUIRE(room.in.size() == 1);
    CHECK(WordHost::seat_of(*room.in[0]) == 2);
}

TEST_CASE("code word: somebody in the middle passes everything on: he sees noise", "[net][word]") {
    Between b;
    b.look();
    REQUIRE(b.at_host);
    b.at_guest->send(text("the fleet goes to the third star"));
    b.at_host->send(text("and mine stays at home"));
    b.look();
    REQUIRE(b.host_got == std::vector<Bytes>{text("the fleet goes to the third star")});
    REQUIRE(b.guest_got == std::vector<Bytes>{text("and mine stays at home")});
    const std::string all(b.seen.begin(), b.seen.end());
    CHECK(all.find("fleet") == std::string::npos);
    CHECK(all.find("mine") == std::string::npos);
}

TEST_CASE("code word: somebody in the middle plays with the packets: nothing false arrives, and the line ends",
          "[net][word]") {
    Between b;
    b.look();
    REQUIRE(b.at_host);
    std::vector<Bytes> held;
    bool all_arrive = false;
    SECTION("twice") {
        b.tricks = [](int, const Bytes& p) { return std::vector<Bytes>{p, p}; };
    }
    SECTION("in another order") {
        b.tricks = [&held](int, const Bytes& p) {
            held.push_back(p);
            return held.size() == 2 ? std::vector<Bytes>{held[1], held[0]} : std::vector<Bytes>{};
        };
    }
    SECTION("one left out") {
        b.tricks = [&held](int, const Bytes& p) {
            held.push_back(p);
            return held.size() == 1 ? std::vector<Bytes>{} : std::vector<Bytes>{p};
        };
    }
    SECTION("one bit changed") {
        b.tricks = [](int, const Bytes& p) {
            Bytes other = p;
            other[other.size() / 2] ^= 1U;
            return std::vector<Bytes>{other};
        };
    }
    SECTION("shortened") {
        b.tricks = [](int, const Bytes& p) { return std::vector<Bytes>{Bytes(p.begin(), p.end() - 1)}; };
    }
    SECTION("the host's own packet back to him") {
        b.at_host->send(text("from the host"));
        b.tricks = [&held](int side, const Bytes& p) {
            if (side == 1) {
                held.push_back(p);
                return std::vector<Bytes>{};
            }
            return std::vector<Bytes>{held.empty() ? p : held[0]};
        };
        b.pass(1, *b.his_host, *b.his_guest);
        REQUIRE(held.size() == 1);
    }
    SECTION("nothing") {
        all_arrive = true;
    }
    b.at_guest->send(text("first order"));
    b.at_guest->send(text("second order"));
    b.look();
    if (all_arrive) {
        CHECK(b.host_got.size() == 2);
        return;
    }
    CHECK(b.host_got.size() <= 1);
    for (const Bytes& got : b.host_got) {
        CHECK(got == text("first order"));
    }
    CHECK_FALSE(b.at_host->open());
}

TEST_CASE("code word: the line breaks at every packet of the proof: he gets in at the next try", "[net][word]") {
    // With the word as long as the proof has not come to its end, with the secret afterwards.
    for (int cut_at = 1; cut_at <= 6; ++cut_at) {
        INFO("cut instead of packet " << cut_at);
        Between b;
        int count = 0;
        b.tricks = [&](int, const Bytes& p) {
            if (++count < cut_at) {
                return std::vector<Bytes>{p};
            }
            if (count == cut_at) {
                b.his_guest->close();
                b.his_host->close();
            }
            return std::vector<Bytes>{};
        };
        const auto word = b.host.word(1);
        b.look();
        CHECK_FALSE(b.at_host);
        b.tricks = {};
        // Only when his proof was on its way does he have to type the word again.
        const bool types = b.guest.why() == WordEnd::wrong_word;
        CHECK(types == (cut_at == 4 || cut_at == 5));
        b.connect(types ? word : std::nullopt);
        b.look();
        REQUIRE(b.at_host);
        CHECK(WordHost::seat_of(*b.at_host) == 1);
        CHECK(b.guest.secret()->same(*b.host.secret(1)));
        CHECK_FALSE(b.host.word(1));
    }
}

TEST_CASE("code word: nonsense at every step of the proof: nobody gets in, nothing breaks", "[net][word]") {
    REQUIRE(sodium_init() >= 0);
    std::uint32_t luck = 2457;
    const auto roll = [&luck](std::uint32_t below) {
        luck = luck * 1664525U + 1013904223U;
        return (luck >> 8U) % below;
    };
    const auto nonsense = [&roll] {
        constexpr std::array<std::size_t, 10> kSizes{0, 1, 2, 3, 18, 33, 58, 65, 89, 1024};
        Bytes out(kSizes[roll(static_cast<std::uint32_t>(kSizes.size()))]);
        for (auto& b : out) {
            b = static_cast<std::uint8_t>(roll(256));
        }
        if (!out.empty()) {
            out[0] = static_cast<std::uint8_t>(roll(9));
        }
        if (out.size() > 1 && roll(2) == 0) {
            out[1] = kWordVersion;
        }
        return out;
    };
    Room room;
    const std::string word = room.host.offer(1);
    for (int n = 0; n < 3000; ++n) {
        room.from = "stranger " + std::to_string(n);
        const Line line = room.wire.connect(kPlace);
        if (!room.host.word(1)) {  // closed after too many wrong words
            (void)room.host.offer(1);
        }
        const auto honest = roll(3);
        if (honest > 0) {
            line->send(first(room.host.word(1)->front(), some_point()));
        }
        line->send(nonsense());
        line->send(nonsense());
        CHECK_FALSE(room.host.accept());
    }
    for (int n = 0; n < 1000; ++n) {
        FalseHost f;
        if (roll(3) > 0) {
            f.host->send(greeting());
        }
        if (roll(2) > 0) {
            f.host->send(joined({Bytes{kSecond}, some_point()}));
        }
        f.host->send(nonsense());
        for (int k = 0; k < 4; ++k) {
            CHECK_FALSE(f.line->receive());
        }
        CHECK_FALSE(f.guest.secret());
    }
    // And the first sealed packet of a line that stands.
    for (int n = 0; n < 300; ++n) {
        Between b;
        b.look();
        REQUIRE(b.at_host);
        Bytes bad = nonsense();
        if (!bad.empty()) {
            bad[0] = kData;
        }
        b.his_host->send(bad);
        b.look();
        CHECK(b.host_got.empty());
        CHECK_FALSE(b.at_host->open());
    }
}
#endif
