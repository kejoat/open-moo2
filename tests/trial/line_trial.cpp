// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The network library and the code word in one program, over 127.0.0.1 (#2457): messages over a bad line, what somebody
// between the two sees with and without the code word, and the published numbers of the method.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "code_word.hpp"
#include "library_line.hpp"
#include "openmoo2/net/channel.hpp"

using namespace openmoo2;
using net::Bytes;
using net::Channel;
using net::Millis;

namespace {

constexpr std::uint16_t kHostPort = 41620, kMiddlePort = 41621;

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
    explicit Middle(std::string there) : there_(std::move(there)) { place = door_.listen().value(); }
    void step() {
        if (auto came = door_.accept()) {
            guest_ = std::move(came);
            host_ = door_.connect(there_);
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
    trial::LibraryConnector door_{kMiddlePort};
    std::string there_;
    std::unique_ptr<net::Connection> guest_, host_;
};

constexpr std::string_view kPlan = "the fleet goes to the third star";

}  // namespace

TEST_CASE("the code word: the numbers of the published draft, section B.3") {
    const auto bytes = [](std::string_view hex) {
        Bytes out;
        for (std::size_t n = 0; n + 1 < hex.size(); n += 2) {
            out.push_back(static_cast<std::uint8_t>(std::stoi(std::string{hex.substr(n, 2)}, nullptr, 16)));
        }
        return out;
    };
    const auto fixed = [&bytes](std::string_view hex) {
        trial::Point out{};
        const Bytes from = bytes(hex);
        REQUIRE(from.size() == out.size());
        std::ranges::copy(from, out.begin());
        return out;
    };
    const Bytes channel = bytes("0b415f696e69746961746f720b425f726573706f6e646572");
    const Bytes session = bytes("7e4b4791d6a8ef019b936c79fb7f2c57");
    const auto generator = trial::cpace_generator(trial::data_of("Password"), channel, session);
    CHECK(generator == fixed("222b6b195fe84b1652badb6f6a3ae3d24341e7306967f0b8115b40d5698c7e56"));
    const auto ya = fixed("da3d23700a9e5699258aef94dc060dfda5ebb61f02a5ea77fad53f4ff0976d08");
    const auto yb = fixed("d2316b454718c35362d83d69df6320f38578ed5984651435e2949762d900b80d");
    const auto a = trial::cpace_multiply(ya, generator);
    const auto b = trial::cpace_multiply(yb, generator);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(*a == fixed("d6bac480f2c386c394efc7c47adb9925dcd2630b64f240c50f8d0eec482b9157"));
    CHECK(*b == fixed("3ea7e0b19560d7c0b0f5734f63b955286dfa8232b5ebe63324e2d9e7433f7258"));
    const auto common = trial::cpace_multiply(ya, *b);
    REQUIRE(common);
    CHECK(*common == fixed("80b69a8a76457ab6a4d7f887a4bf6b55a2f80ac19c333f917a05fc9887c8b40f"));
    CHECK(trial::cpace_multiply(yb, *a) == common);
    const auto key = trial::cpace_key(session, *common, {.point = *a, .who = "ADa"}, {.point = *b, .who = "ADb"});
    CHECK(Bytes(key.begin(), key.end()) == bytes("b69effbf61b51d56401c0f65601abe428de8206feaaf0e32198896dcae7b35cd"
                                                 "2b38950a39dfd5d4a79164614c2984f7daa460b588c1e80c3fa2068af7900447"));
    // The neutral point, and one that is none, are refused.
    CHECK_FALSE(trial::cpace_multiply(ya, trial::Point{}));
    trial::Point none{};
    none.fill(0xFF);
    CHECK_FALSE(trial::cpace_multiply(ya, none));
}

TEST_CASE("the library: encrypted, but it does not know who is there, and has no way to ask for it") {
    const trial::Library library;
    trial::LibraryConnector host(kHostPort);
    trial::LibraryConnector guest;
    const auto place = host.listen();
    REQUIRE(place.has_value());
    Pair two(host, guest, place.value());
    const auto connected = [&] {
        return two.raw_host != nullptr && trial::facts_of(*two.raw_host) && trial::facts_of(*two.raw_guest);
    };
    REQUIRE(until(5000, [&] { two.step(); }, connected));
    for (const net::Connection* end : {two.raw_host, two.raw_guest}) {
        const auto facts = trial::facts_of(*end);
        REQUIRE(facts);
        CHECK(facts->encrypted);
        CHECK_FALSE(facts->knows_the_other);
    }
    CHECK_FALSE(trial::listens_with_certificates_only(kMiddlePort));
}

TEST_CASE("the library: places that are none, and one where nobody answers") {
    const trial::Library library;
    trial::LibraryConnector guest;
    CHECK(guest.connect("localhost:4000") == nullptr);
    CHECK(guest.connect("127.0.0.1") == nullptr);
    CHECK(guest.connect("") == nullptr);
    const auto line = guest.connect("127.0.0.1:41629");
    REQUIRE(line);
    CHECK(line->open());
    CHECK(until(20000, [] {}, [&] { return !line->open(); }));
}

TEST_CASE("messages over the library: whole, once, in order, on a good and on a bad line") {
    trial::Weather weather;
    std::size_t most = 200'000;
    Millis time = 30'000;
    SECTION("a good line") {}
    SECTION("5 of 100 lost, 5 twice, 10 late, 50 ms") {
        weather = {.lost = 5, .twice = 5, .mixed = 10, .late = 40, .delay = 50, .jitter = 10};
    }
    SECTION("20 of 100 lost, 1000 ms") {
        weather = {.lost = 20, .twice = 5, .mixed = 10, .late = 100, .delay = 1000};
        most = 60'000;
        time = 170'000;
    }
    const trial::Library library(weather);
    trial::LibraryConnector host(kHostPort);
    trial::LibraryConnector guest;
    trial::WordConnector host_word(host, "ABCD EFGH");
    trial::WordConnector guest_word(guest, "abcd-efgh");
    const auto place = host_word.listen();
    REQUIRE(place.has_value());
    Pair two(host_word, guest_word, place.value());
    std::vector<Bytes> to_host;
    std::vector<Bytes> to_guest;
    for (std::uint32_t n = 0; n < 12; ++n) {
        to_host.push_back(made_up((n * 7919U) % most, n + 1));
        to_guest.push_back(made_up((n * 104'729U) % most, n + 100));
    }
    const Millis start = now();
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
    WARN(weather.lost << " % lost, " << weather.delay << " ms: " << (now() - start) << " ms for 24 messages");
}

TEST_CASE("somebody in the middle: with the library alone he reads everything, and nobody notices") {
    const trial::Library library;
    trial::LibraryConnector host(kHostPort);
    trial::LibraryConnector guest;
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

TEST_CASE("somebody in the middle: with the code word he can pass on, not read and not change") {
    const trial::Library library;
    trial::LibraryConnector host(kHostPort);
    trial::LibraryConnector guest;
    trial::WordConnector host_word(host, "ABCDEFGH");
    trial::WordConnector guest_word(guest, "ABCDEFGH");
    const auto place = host_word.listen();
    REQUIRE(place.has_value());
    Middle middle(place.value());
    Pair two(host_word, guest_word, middle.place);
    const auto step = [&] {
        middle.step();
        two.step();
    };
    two.b->send(1, text(kPlan), now());
    REQUIRE(until(10000, step, [&] { return !two.at_host.empty(); }));
    CHECK(two.at_host[0] == text(kPlan));
    CHECK(middle.seen.size() > 100);
    CHECK_FALSE(holds(middle.seen, kPlan));
    CHECK_FALSE(holds(middle.seen, "ABCDEFGH"));
    // He changes one bit: the line ends, and nothing false arrives.
    middle.changes = true;
    two.b->send(1, text("and home again, all of us, as soon as it is over"), now());
    CHECK(until(10000, step, [&] { return two.a->ended() != net::Ended::no; }));
    CHECK(two.at_host.size() == 1);
}

TEST_CASE("another code word: the host sees the wrong try, and nothing passes") {
    const trial::Library library;
    trial::LibraryConnector host(kHostPort);
    trial::LibraryConnector guest;
    const auto place = host.listen();
    REQUIRE(place.has_value());
    auto calling = guest.connect(place.value());
    trial::ProvenConnection called(std::move(calling), "ABCDEFGK", trial::Side::calls);
    called.send(text(kPlan));
    std::unique_ptr<trial::ProvenConnection> came;
    std::optional<std::vector<std::uint8_t>> got;
    const auto step = [&] {
        if (auto line = host.accept()) {
            came = std::make_unique<trial::ProvenConnection>(std::move(line), "ABCDEFGH", trial::Side::is_called);
        }
        if (came && !got) {
            got = came->receive();
        }
        (void)called.receive();
    };
    CHECK(until(10000, step, [&] { return came && came->wrong() && !called.open(); }));
    CHECK_FALSE(got);
    CHECK_FALSE(called.proven());
}

// Started beside nonsense.py, which sends to the host's port all the time.
TEST_CASE("a stranger sends nonsense: the host lives, and his guest notices nothing", "[.stranger]") {
    const trial::Library library;
    trial::LibraryConnector host(kHostPort);
    trial::LibraryConnector guest;
    trial::WordConnector host_word(host, "ABCDEFGH");
    trial::WordConnector guest_word(guest, "ABCDEFGH");
    const auto place = host_word.listen();
    REQUIRE(place.has_value());
    std::size_t said = 0;
    for (int round = 0; round < 10; ++round) {
        Pair two(host_word, guest_word, place.value());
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
        REQUIRE(until(10000, step, [&] { return two.at_host.size() == 20; }));
        said += two.at_host.size();
        CHECK(two.at_host.back() == made_up(19000, 19));
    }
    WARN(said << " messages arrived beside the nonsense");
}
