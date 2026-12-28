// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The checked writer and reader of messages (#1971): one description for both directions, no length or number is
// believed, and no memory is taken for what is only claimed.
#include "openmoo2/net/wire.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using namespace openmoo2;
using net::Bytes;
using net::Ref;
using net::Signs;
using net::WireReader;
using net::WireWriter;

namespace {

enum class Colour : std::uint8_t { red, green, blue };

struct Thing {
    std::uint8_t small = 0;
    std::int16_t depth = 0;
    std::uint32_t large = 0;
    int whole = 0;
    bool yes = false;
    Colour colour = Colour::red;
    std::string code{}, words{};
    std::vector<std::uint16_t> list{};
    std::optional<int> maybe{};
    std::array<std::uint8_t, 3> block{};
    Bytes bytes{};
    friend bool operator==(const Thing&, const Thing&) = default;
};

template <class Wire>
void fields(Wire& w, Ref<Wire, Thing> t) {
    w.whole(t.small, 0, 12, "small");
    w.whole(t.depth, "depth");
    w.whole(t.large, "large");
    w.whole(t.whole, -5, 1000, "whole");
    w.flag(t.yes, "yes");
    w.choice(t.colour, Colour::blue, "colour");
    w.exact(t.code, 10, Signs::printed, "code");
    w.words(t.words, 8, "words", '\x01');
    w.list(t.list, 4, "list", [](Wire& in, Ref<Wire, std::uint16_t> n) { in.whole(n, 0, 500, "entry"); });
    w.maybe(t.maybe, "maybe", [](Wire& in, Ref<Wire, int> n) { in.whole(n, -1, 9, "maybe"); });
    w.block(t.block, "block");
    w.bytes(t.bytes, 5, "bytes");
}

Thing some_thing() {
    return {.small = 12,
            .depth = -300,
            .large = 0xFFFF'FFFF,
            .whole = -5,
            .yes = true,
            .colour = Colour::blue,
            .code = "a b\xE4",
            .words = "\x01nine",
            .list = {1, 500},
            .maybe = 9,
            .block = {1, 2, 3},
            .bytes = {0, 255}};
}

}  // namespace

TEST_CASE("wire: what is written is read, and every shorter message is refused (#1971)", "[net]") {
    WireWriter w;
    fields(w, some_thing());
    REQUIRE(w.ok());
    const Bytes data = w.take();
    WireReader r(data);
    Thing read;
    fields(r, read);
    r.end();
    INFO(r.fault());
    REQUIRE(r.ok());
    CHECK(read == some_thing());
    for (std::size_t size = 0; size < data.size(); ++size) {
        WireReader cut(std::span{data}.first(size));
        Thing part;
        fields(cut, part);
        CHECK_FALSE(cut.ok());
        CHECK_FALSE(cut.fault().empty());
    }
    Bytes longer = data;
    longer.push_back(0);
    WireReader more(longer);
    fields(more, read);
    CHECK(more.ok());
    more.end();
    CHECK_FALSE(more.ok());
}

TEST_CASE("wire: numbers, texts and lists outside their limits are refused by both sides (#1971)", "[net]") {
    const auto refused = [](const Thing& t) {
        WireWriter w;
        fields(w, t);
        return !w.ok();
    };
    Thing t = some_thing();
    t.small = 13;
    CHECK(refused(t));
    t = some_thing();
    t.code = "line\nbreak";
    CHECK(refused(t));
    t = some_thing();
    t.code = "eleven signs";
    CHECK(refused(t));
    t = some_thing();
    t.list = {1, 2, 3, 4, 5};
    CHECK(refused(t));
    t = some_thing();
    t.bytes = Bytes(6);
    CHECK(refused(t));
    // Words for a person are made to fit instead.
    WireWriter w;
    w.words("a\nvery long text", 6, "words");
    const Bytes data = w.take();
    WireReader r(data);
    std::string text;
    r.words(text, 6, "words");
    CHECK(r.ok());
    CHECK(text == "a?very");

    const auto fault = [](Bytes raw, auto read) {
        WireReader in(raw);
        read(in);
        return in.fault();
    };
    std::uint8_t n = 0;
    bool yes = false;
    Colour colour = Colour::red;
    CHECK(fault({13}, [&](WireReader& in) { in.whole(n, 0, 12, "empire"); }) ==
          "empire is 13, allowed is 0 to 12 (byte 1)");
    CHECK(n == 0);
    CHECK_FALSE(fault({2}, [&](WireReader& in) { in.flag(yes, "yes"); }).empty());
    CHECK_FALSE(fault({3}, [&](WireReader& in) { in.choice(colour, Colour::blue, "colour"); }).empty());
    CHECK_FALSE(fault({2, 0, 0, 0, 'a', '\n'}, [&](WireReader& in) { in.words(text, 9, "words"); }).empty());
    // The mark is only allowed in front.
    CHECK(fault({2, 0, 0, 0, 1, 'a'}, [&](WireReader& in) { in.words(text, 9, "words", 1); }).empty());
    CHECK_FALSE(fault({2, 0, 0, 0, 'a', 1}, [&](WireReader& in) { in.words(text, 9, "words", 1); }).empty());
    CHECK_FALSE(fault({1, 0, 0, 0, 0}, [&](WireReader& in) { in.exact(text, 9, Signs::line, "line"); }).empty());
}

TEST_CASE("wire: a length that is only claimed takes no memory (#1971)", "[net]") {
    const Bytes claims{0xFF, 0xFF, 0xFF, 0x7F, 1, 2, 3};
    constexpr std::size_t kAny = 0xFFFF'FFFF;
    WireReader bytes(claims);
    Bytes data;
    bytes.bytes(data, kAny, "bytes");
    CHECK_FALSE(bytes.ok());
    CHECK(data.capacity() == 0);
    WireReader list(claims);
    std::vector<std::uint32_t> numbers;
    int asked = 0;
    list.list(numbers, kAny, "list", [&asked](WireReader& in, std::uint32_t& n) {
        ++asked;
        in.whole(n, "number");
    });
    CHECK_FALSE(list.ok());
    CHECK(asked == 0);
    // As many as there are bytes, but each needs four of them.
    const Bytes some{3, 0, 0, 0, 1, 0, 0, 0};
    WireReader few(some);
    few.list(numbers, kAny, "list", [](WireReader& in, std::uint32_t& n) { in.whole(n, "number"); });
    CHECK_FALSE(few.ok());
    CHECK(numbers.empty());
    // After a fault everything reads as nothing, and the first fault stays.
    const std::string first = few.fault();
    std::uint8_t n = 7;
    few.whole(n, "later");
    CHECK(n == 0);
    CHECK(few.fault() == first);
}
