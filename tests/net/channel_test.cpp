// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whole messages over a bad line (#1971, docs/design/network-messages.md section 2), and what a stranger can send
// instead of packets.
#include "openmoo2/net/channel.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "bad_line.hpp"

using namespace openmoo2;
using net::Bytes;
using net::Channel;
using net::Ended;
using net::Millis;

namespace {

constexpr std::size_t kMost = 300000;

std::optional<std::size_t> any_kind(std::uint8_t kind) {
    return kind == 0 ? std::nullopt : std::optional{kMost};
}

// Two programs and the line between them.
struct Pair {
    explicit Pair(bad_line::Weather weather, std::uint32_t seed = 7, Channel::Largest largest = any_kind)
        : connector(now, raw(weather), seed) {
        const auto place = connector.listen();
        there = std::make_unique<Channel>(connector.connect(*place), largest, now);
        here = std::make_unique<Channel>(connector.accept(), largest, now);
    }
    // Channel puts everything right that such a line does.
    static bad_line::Weather raw(bad_line::Weather weather) {
        weather.raw = true;
        return weather;
    }
    Millis now = 0;
    bad_line::Connector connector;
    std::unique_ptr<Channel> here{}, there{};
};

Bytes text_of(std::uint32_t n, std::size_t size) {
    Bytes out(size);
    for (std::size_t k = 0; k < size; ++k) {
        out[k] = static_cast<std::uint8_t>((n * 31 + k * 7 + (k >> 8U)) & 0xFFU);
    }
    return out;
}

// A side that is no channel: it sends what it likes, and sees what comes back.
struct Stranger {
    explicit Stranger(Channel::Largest largest = any_kind) : connector(now, {}, 1) {
        const auto place = connector.listen();
        line = connector.connect(*place);
        host = std::make_unique<Channel>(connector.accept(), std::move(largest), now);
    }
    // The bytes of a packet with a piece.
    struct Piece {
        std::uint32_t number = 1;
        std::uint8_t kind = 1;
        std::uint32_t place = 0, piece = 1000, size = 4;
        std::uint64_t sum = 0;
        Bytes data{1, 2, 3, 4};
    };
    static Bytes packet_of(const Piece& p) {
        Bytes out{0};
        const auto put = [&out](std::uint64_t v, int size) {
            for (int k = 0; k < size; ++k) {
                out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
            }
        };
        put(p.number, 4);
        put(p.kind, 1);
        put(1, 4);  // round
        put(1, 1);  // answer
        put(p.place, 4);
        put(p.piece, 4);
        put(p.size, 4);
        put(p.sum, 8);
        put(p.data.size(), 4);
        out.insert(out.end(), p.data.begin(), p.data.end());
        return out;
    }
    Ended after(const Bytes& packet) {
        line->send(packet);
        const auto got = host->poll(now);
        CHECK_FALSE(got.has_value());
        return host->ended();
    }
    Millis now = 0;
    bad_line::Connector connector;
    std::unique_ptr<net::Connection> line{};
    std::unique_ptr<Channel> host{};
};

// Both send 60 messages of all sizes; gives the time it took.
Millis sixty_messages(bad_line::Weather weather, std::uint32_t seed, bad_line::Counts* counts = nullptr) {
    Pair p(weather, seed);
    constexpr std::uint32_t kMessages = 60;
    const auto size_of = [](std::uint32_t n) { return std::size_t{n % 7 == 0 ? 0U : n * n * n + n}; };
    std::uint32_t sent = 0, got_here = 0, got_there = 0;
    while (got_here < kMessages || got_there < kMessages) {
        INFO("message " << got_here << " / " << got_there << " at " << p.now << ": " << net::to_string(p.here->ended())
                        << " " << p.here->detail() << " | " << net::to_string(p.there->ended()) << " "
                        << p.there->detail());
        REQUIRE(p.here->ended() == Ended::no);
        REQUIRE(p.there->ended() == Ended::no);
        REQUIRE(p.now < 3'600'000);
        if (sent < kMessages && sent <= std::min(got_here, got_there) + 20) {
            p.here->send(static_cast<std::uint8_t>(1 + sent % 9), text_of(sent, size_of(sent)), p.now);
            p.there->send(static_cast<std::uint8_t>(2 + sent % 9), text_of(sent + 500, size_of(kMessages - sent)),
                          p.now);
            ++sent;
        }
        while (const auto m = p.there->poll(p.now)) {
            REQUIRE(int{m->kind} == static_cast<int>(1 + got_there % 9));
            REQUIRE(m->bytes == text_of(got_there, size_of(got_there)));
            ++got_there;
        }
        while (const auto m = p.here->poll(p.now)) {
            REQUIRE(int{m->kind} == static_cast<int>(2 + got_here % 9));
            REQUIRE(m->bytes == text_of(got_here + 500, size_of(kMessages - got_here)));
            ++got_here;
        }
        p.now += 5;
    }
    if (counts != nullptr) {
        *counts = p.connector.counts();
    }
    return p.now;
}

}  // namespace

TEST_CASE("channel: every message arrives once, whole and in order (#1971)", "[net]") {
    CHECK(sixty_messages({}, 1) < 5000);
    bad_line::Counts counts;
    for (std::uint32_t seed = 1; seed <= 6; ++seed) {
        INFO("seed " << seed);
        (void)sixty_messages({.lost = 1000, .twice = 1000, .least = 5, .most = 90}, seed, &counts);
        CHECK(counts.lost > 0);
        CHECK(counts.twice > 0);
        CHECK(counts.overtaken > 0);
    }
    // One packet in three is lost and each takes up to two seconds; and packets as large as a library may take them.
    (void)sixty_messages({.lost = 3300, .twice = 2000, .least = 100, .most = 2000}, 3);
    (void)sixty_messages({.lost = 2000, .least = 0, .most = 50, .largest = 512 * 1024}, 4);
    (void)sixty_messages({.lost = 500, .largest = net::kSmallestPacket}, 5);
}

TEST_CASE("channel: a cut, silence and a goodbye end it with their reason (#1971)", "[net]") {
    SECTION("goodbye") {
        Pair p({});
        p.here->end(Ended::replaced);
        CHECK_FALSE(p.there->poll(p.now));
        CHECK(p.there->ended() == Ended::replaced);
        CHECK(p.there->told());
        CHECK_FALSE(p.here->told());
        p.there->send(1, {1}, p.now);  // nothing happens any more
        CHECK_FALSE(p.there->poll(p.now));
    }
    SECTION("a goodbye behind a message, with both under way when the line is closed") {
        Pair p({.least = 40, .most = 40});
        p.here->send(1, {5}, p.now);
        p.here->end(Ended::full);
        int got = 0;
        for (; p.now < 200; p.now += 5) {
            got += p.there->poll(p.now) ? 1 : 0;
        }
        CHECK(got == 1);
        CHECK(p.there->ended() == Ended::full);
    }
    SECTION("what was said before still arrives") {
        Pair p({.lost = 4000}, 11);
        p.here->send(3, text_of(1, 9000), p.now);
        p.here->finish(Ended::other_parts, p.now);
        std::optional<net::Message> got;
        for (; p.now < 20000 && p.there->ended() == Ended::no; p.now += 5) {
            if (auto m = p.there->poll(p.now)) {
                got = std::move(m);
            }
            CHECK_FALSE(p.here->poll(p.now));
        }
        CHECK(p.here->ended() == Ended::other_parts);
        REQUIRE(got.has_value());
        CHECK(got->bytes == text_of(1, 9000));
    }
    SECTION("cut") {
        Pair p({.cut = 10000});
        p.here->send(1, {1}, p.now);
        CHECK_FALSE(p.here->poll(p.now));
        CHECK_FALSE(p.there->poll(p.now));
        CHECK(p.here->ended() == Ended::cut);
        CHECK(p.there->ended() == Ended::cut);
    }
    SECTION("silence, and signs of life") {
        Pair p({});
        for (; p.now < 60000; p.now += 100) {
            CHECK_FALSE(p.here->poll(p.now));
            CHECK_FALSE(p.there->poll(p.now));
        }
        CHECK(p.here->ended() == Ended::no);
        const Millis alone = p.now;
        for (; p.now < alone + 60000 && p.here->ended() == Ended::no; p.now += 100) {
            CHECK_FALSE(p.here->poll(p.now));
        }
        CHECK(p.here->ended() == Ended::silent);
        CHECK(p.now - alone <= Channel::kSilentAfter + 200);
    }
    SECTION("no line at all") {
        const Channel none(nullptr, any_kind, 0);
        CHECK(none.ended() == Ended::cut);
    }
}

TEST_CASE("channel: what is no packet ends the connection, whoever sent it (#1971)", "[net]") {
    using Piece = Stranger::Piece;
    const auto end_after = [](const Bytes& packet) { return Stranger{}.after(packet); };
    CHECK(end_after({}) == Ended::broken_packet);
    CHECK(end_after({9}) == Ended::broken_packet);
    CHECK(end_after({2, 0}) == Ended::broken_packet);       // a sign of life with something behind it
    CHECK(end_after({3, 200}) == Ended::left);              // a reason of a later version
    CHECK(end_after(Bytes(1201)) == Ended::broken_packet);  // larger than a packet
    const Bytes whole = Stranger::packet_of({});
    for (std::size_t size = 1; size < whole.size(); ++size) {
        CHECK(end_after(Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size))) ==
              Ended::broken_packet);
    }
    CHECK(end_after(Stranger::packet_of({.kind = 0})) == Ended::unexpected);
    CHECK(end_after(Stranger::packet_of({.number = 2})) == Ended::unexpected);
    CHECK(end_after(Stranger::packet_of({.number = 0})) == Ended::broken_packet);
    CHECK(end_after(Stranger::packet_of({.size = kMost + 1})) == Ended::too_large);
    CHECK(end_after(Stranger::packet_of({.size = 0xFFFF'FFFF})) == Ended::broken_packet);
    CHECK(end_after(Stranger::packet_of({.piece = 0})) == Ended::broken_packet);
    CHECK(end_after(Stranger::packet_of({.piece = 4, .size = 4000})) == Ended::broken_packet);  // tiny pieces
    CHECK(end_after(Stranger::packet_of({.place = 1})) == Ended::broken_packet);
    CHECK(end_after(Stranger::packet_of({.place = 0xFFFF'FFFF})) == Ended::broken_packet);
    CHECK(end_after(Stranger::packet_of({.size = 5})) == Ended::broken_packet);
    CHECK(end_after(Stranger::packet_of({})) == Ended::broken_message);  // the sum is wrong
    // A second piece that says something else about the message.
    for (const Piece& other : {Piece{.kind = 2, .place = 1, .size = 2000, .data = Bytes(1000)},
                               Piece{.place = 1, .size = 2001, .data = Bytes(1000)},
                               Piece{.place = 1, .size = 2000, .sum = 5, .data = Bytes(1000)},
                               Piece{.place = 1, .piece = 999, .size = 2000, .data = Bytes(999)}}) {
        Stranger s;
        CHECK(s.after(Stranger::packet_of({.size = 2000, .data = Bytes(1000)})) == Ended::no);
        CHECK(s.after(Stranger::packet_of(other)) == Ended::broken_packet);
    }
    // A word about a message nobody has sent.
    CHECK(end_after({1, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0}) == Ended::unexpected);
}

TEST_CASE("channel: a word about missing pieces is checked before anything is sent (#1971)", "[net]") {
    const auto word = [](std::uint32_t round, bool whole, const std::vector<std::uint32_t>& missing) {
        net::WireWriter w;
        w.whole(std::uint8_t{1}, "packet");
        w.whole(std::uint32_t{1}, "number");
        w.whole(round, "round");
        w.flag(whole, "whole");
        w.list(missing, 1000, "missing", [](net::WireWriter& o, std::uint32_t n) { o.whole(n, "place"); });
        return w.take();
    };
    const auto end_after = [&](const Bytes& packet) {
        Stranger s;
        s.host->send(1, text_of(1, 5000), s.now);
        return s.after(packet);
    };
    CHECK(end_after(word(1, true, {})) == Ended::no);
    CHECK(end_after(word(1, false, {1, 2})) == Ended::no);
    CHECK(end_after(word(1, false, {})) == Ended::broken_packet);
    CHECK(end_after(word(1, true, {1})) == Ended::broken_packet);
    CHECK(end_after(word(1, false, {2, 1})) == Ended::broken_packet);
    CHECK(end_after(word(1, false, {1, 1})) == Ended::broken_packet);
    CHECK(end_after(word(1, false, {99})) == Ended::broken_packet);
    CHECK(end_after(word(2, false, {1})) == Ended::broken_packet);
    CHECK(end_after(word(1, false, std::vector<std::uint32_t>(65, 1))) == Ended::broken_packet);

    // Somebody who asks for the same pieces again and again does not make this program send for ever.
    Stranger s;
    s.host->send(1, text_of(1, 5000), s.now);
    std::uint32_t round = 1;
    for (; round < 100000 && s.host->ended() == Ended::no; ++round) {
        (void)s.after(word(round, false, {0, 1, 2, 3}));
    }
    CHECK(s.host->ended() == Ended::too_much);
    CHECK(round < 200);
}

TEST_CASE("channel: what waits to be sent has a limit (#1971)", "[net]") {
    Pair p({});
    for (std::size_t n = 0; n <= Channel::kMostWaiting; ++n) {
        p.here->send(1, {1}, p.now);
    }
    CHECK(p.here->ended() == Ended::no);
    p.here->send(1, {1}, p.now);
    CHECK(p.here->ended() == Ended::too_much);
    Pair q({});
    q.here->send(1, Bytes(Channel::kMostBytes + 1), q.now);
    CHECK(q.here->ended() == Ended::too_much);
}

// Counts what the side that puts a message together looks at, not the time.
TEST_CASE("channel: to say what is missing costs little, and a message has to become whole (#1971)", "[net]") {
    const auto any_size = [](std::uint8_t) { return std::optional{Channel::kMostBytes}; };
    const auto piece = [](std::uint32_t place, std::uint32_t size) {
        return Stranger::packet_of({.place = place, .piece = 256, .size = size, .data = Bytes(256, 1)});
    };
    const auto give = [](Stranger& s, const Bytes& packet) {
        s.line->send(packet);
        CHECK_FALSE(s.host->poll(s.now).has_value());
    };
    // Every piece of a large message but the first one, and then the same small packet again and again.
    constexpr std::uint32_t kSize = 6U << 20U, kCount = kSize / 256, kAgain = 500;
    Stranger s(any_size);
    for (std::uint32_t n = 1; n < kCount; ++n) {
        give(s, piece(n, kSize));
    }
    REQUIRE(s.host->ended() == Ended::no);
    const std::uint64_t before = s.host->looks();
    for (std::uint32_t n = 0; n < kAgain; ++n) {
        give(s, piece(1, kSize));
    }
    CHECK(s.host->ended() == Ended::no);
    CHECK(s.host->looks() - before <= std::uint64_t{kAgain} * (kCount / 64 + 1));
    // It does not go on for ever.
    constexpr std::uint32_t kSmall = 64U << 10U;
    Stranger other(any_size);
    std::uint32_t came = 0;
    for (; came < 100000 && other.host->ended() == Ended::no; ++came) {
        give(other, piece(1, kSmall));
    }
    CHECK(other.host->ended() == Ended::too_much);
    CHECK(std::size_t{came} * 256 < 33 * std::size_t{kSmall});
}
