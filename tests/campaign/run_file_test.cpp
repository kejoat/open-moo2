// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The file of a run through a campaign (#2103): what is written comes back, what is damaged or of a newer program is
// said so, no station gets lost, and a new run begins beside the old one.
#include "openmoo2/campaign/run_file.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/core/sha256.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;

namespace {

using Bytes = std::vector<std::uint8_t>;

Run run_at(std::string station, std::vector<MapResult> results = {}, std::vector<Decision> decisions = {}) {
    return {.campaign = "test.small",
            .version = "1.0.0",
            .sha256 = std::string(64, 'a'),
            .seed = 7,
            .station = std::move(station),
            .variables = {0, 5},
            .results = std::move(results),
            .decisions = std::move(decisions)};
}
MapResult won(std::string station, std::int64_t points = 10) {
    return {.station = std::move(station), .result = "won", .turns = 3, .points = points, .medal = Medal::gold};
}

// first (a map) -> tale (a story) -> fork (a choice).
RunFile three() {
    RunFile out{.ruler = "Ruler \x81", .banner = 5, .race_name = "Own", .files = {1, 2, 3}};
    (void)take_entrance(out, {.run = run_at("first")});
    (void)take_entrance(out, {.run = run_at("tale", {won("first")}),
                              .behind = {.empires = {{.ruler = "A B", .race = "", .race_number = 4}},
                                         .stars = {{.number = 3, .name = "Gate"}}}});
    out.current = take_entrance(out, {.run = run_at("fork", {won("first")})});
    out.result_unread = true;
    return out;
}

// The bytes with a right check number again, after `change`.
template <class F>
Bytes changed(Bytes bytes, F change) {
    constexpr std::size_t kSum = 40;
    Bytes body{bytes.begin(), bytes.end() - static_cast<std::ptrdiff_t>(kSum)};
    Bytes tail{bytes.end() - static_cast<std::ptrdiff_t>(kSum), bytes.end() - 32};
    change(body);
    Sha256 sum;
    sum.update(std::span<const std::uint8_t>{body});
    body.insert(body.end(), tail.begin(), tail.end());
    const auto digest = sum.finish();
    body.insert(body.end(), digest.begin(), digest.end());
    return body;
}

}  // namespace

TEST_CASE("run file: what is written comes back, and writes the same bytes", "[campaign][runs]") {
    RunFile file = three();
    file.unknown.push_back({{'n', 'o', 't', 'e'}, {9, 8}});
    const Bytes bytes = write_run_file(file);
    const auto back = read_run_file(bytes);
    INFO((back ? std::string{} : back.error().text));
    REQUIRE(back.has_value());
    CHECK(*back == file);
    CHECK(write_run_file(*back) == bytes);
    file.finished = true;
    file.played = true;
    file.result_unread = false;
    file.current = 0;
    CHECK(*read_run_file(write_run_file(file)) == file);
}

TEST_CASE("run file: it says in which language's letters its names are, station by station (#2149)",
          "[campaign][runs][names]") {
    const auto text_of = [](const Bytes& b) { return std::string{b.begin(), b.end()}; };
    // Nobody knows any: the file is as before.
    CHECK(text_of(write_run_file(three())).find("letters") == std::string::npos);
    RunFile file = three();
    file.letters = DataLanguage::german;
    file.entrances[1].behind.letters = DataLanguage::french;
    const Bytes bytes = write_run_file(file);
    const std::string line = "\nletters de,unknown,fr,unknown\n";
    REQUIRE(text_of(bytes).find(line) != std::string::npos);
    CHECK(read_run_file(bytes).value() == file);
    CHECK(begin_again(file, 1, 2).letters == DataLanguage::german);
    CHECK(begin_again(file, 1, 2).entrances.back().behind.letters == DataLanguage::french);
    // The same length, so the size of the part stays: what does not fit or is not known says nothing.
    for (const std::string& other :
         {std::string{"\nletters xx,unknown,yy,unknown\n"}, std::string{"\nletters de,unknown,fr.unknown\n"},
          std::string{"\nletterz de,unknown,fr,unknown\n"}}) {  // for an older program
        INFO(other);
        const auto read = read_run_file(changed(bytes, [&](Bytes& b) {
            const std::size_t at = text_of(b).find(line);
            std::ranges::copy(other, b.begin() + static_cast<std::ptrdiff_t>(at));
        }));
        REQUIRE(read.has_value());
        CHECK(*read == three());
    }
}

TEST_CASE("run file: no damaged byte and no cut gets through", "[campaign][runs]") {
    const Bytes bytes = write_run_file(three());
    for (std::size_t at = 0; at < bytes.size(); ++at) {
        Bytes other = bytes;
        other[at] ^= 0x20;
        CAPTURE(at);
        REQUIRE_FALSE(read_run_file(other).has_value());
        REQUIRE_FALSE(read_run_file(std::span{bytes}.first(at)).has_value());
    }
    Bytes longer = bytes;
    longer.push_back(0);
    CHECK_FALSE(read_run_file(longer).has_value());
    CHECK_FALSE(read_run_file({}).has_value());
}

TEST_CASE("run file: a newer one is called newer, a damaged one never", "[campaign][runs]") {
    const Bytes bytes = write_run_file(three());
    const auto newer = [](const Bytes& b) {
        const auto read = read_run_file(b);
        return !read.has_value() && read.error().newer;
    };
    CHECK(newer(changed(bytes, [](Bytes& b) { b[16] = 2; })));  // another major version
    const auto unknown_part = [](Bytes& b) {
        for (const char c : std::string_view{"XTRA\0\0\0\0", 8}) {
            b.push_back(static_cast<std::uint8_t>(c));
        }
    };
    CHECK(newer(changed(bytes, [&](Bytes& b) {
        b[18] = kRunFormatMinor + 1;  // a later minor version
        unknown_part(b);
    })));
    const auto damaged = read_run_file(changed(bytes, unknown_part));
    REQUIRE_FALSE(damaged.has_value());
    CHECK_FALSE(damaged.error().newer);
}

TEST_CASE("run file: its minor version says what it holds, so an older program knows (#2525)", "[campaign][runs]") {
    constexpr std::size_t kMinor = 18;
    RunFile file = three();
    CHECK(write_run_file(file)[kMinor] == 0);
    file.entrances.front().run.bag.money = 5;
    CHECK(write_run_file(file)[kMinor] == 1);
    RunFile planned = file;
    planned.entrances.back().run.bag.designs.push_back({.design = {.name = "Plan"}, .source = 0});
    CHECK(write_run_file(planned)[kMinor] == 2);
    file.entrances.back().run.bag.ships.push_back({.design = {.name = "Ship"}});
    CHECK(write_run_file(file)[kMinor] == 2);
    CHECK(read_run_file(write_run_file(file)).has_value());
    // The guardian's prize and a ship of the invaders: 0.167 and 0.168 may refuse them (#2860).
    for (const sim::FleetShip& ship :
         {sim::FleetShip{.design = {.name = "Prize", .hull = 3, .picture = 44}, .drive = 2},
          sim::FleetShip{.design = {.name = "Raid", .hull = 2, .picture = 2}, .drive = 2, .captured = true}}) {
        RunFile rare = file;
        rare.entrances.back().run.bag.ships.push_back(ship);
        const auto bytes = write_run_file(rare);
        CHECK(bytes[kMinor] == 3);
        const auto read = read_run_file(bytes);
        REQUIRE(read.has_value());
        CHECK(*read == rare);
        const auto lines = run_lines(rare.entrances.back().run);
        CHECK(lines.back() == "prizes 1");
        // A run of 0.167 with such a ship has no such line.
        const auto old = parse_run(std::vector<std::string>(lines.begin(), lines.end() - 1));
        REQUIRE(old.has_value());
        CHECK(run_lines(*old) == lines);
    }
    for (const std::string wrong : {"prizes 0", "prizes -1", "prizes x", "prizes 1001", "prizes"}) {
        auto lines = run_lines(file.entrances.back().run);
        lines.push_back(wrong);
        CHECK_FALSE(parse_run(lines).has_value());
    }
}

TEST_CASE("run file: stations of two runs, and a place nobody has, are refused", "[campaign][runs]") {
    RunFile file = three();
    file.entrances[1].run.seed = 8;
    CHECK_FALSE(read_run_file(write_run_file(file)).has_value());
    file = three();
    file.current = 3;
    CHECK_FALSE(read_run_file(write_run_file(file)).has_value());
    file = three();
    file.files.clear();
    CHECK_FALSE(read_run_file(write_run_file(file)).has_value());
}

TEST_CASE("run file: each station once, another way costs none", "[campaign][runs]") {
    RunFile file = three();
    Run again = run_at("first");
    again.attempts = 3;
    CHECK(take_entrance(file, {.run = again}) == 0);
    CHECK(file.entrances.size() == 3);
    CHECK(file.entrances[0].run.attempts == 3);
    again.attempts = 2;  // an old save of the second try: the third one stays known
    CHECK(take_entrance(file, {.run = again}) == 0);
    CHECK(file.entrances[0].run.attempts == 3);
    // The same map won with other points is another way through the campaign.
    CHECK(take_entrance(file, {.run = run_at("tale", {won("first", 40)})}) == 3);
    CHECK(file.entrances.size() == 4);
    CHECK_FALSE(on_the_way(file.entrances[3].run, file.entrances[2].run));
    CHECK(on_the_way(file.entrances[0].run, file.entrances[2].run));
}

TEST_CASE("run file: beginning again takes the way to the station and leaves the old run", "[campaign][runs]") {
    RunFile file = three();
    (void)take_entrance(file, {.run = run_at("tale", {won("first", 40)})});  // 3: another way
    file.entrances[2].run.attempts = 4;
    const RunFile before = file;
    const RunFile again = begin_again(file, 2, 6);
    CHECK(file == before);
    REQUIRE(again.entrances.size() == 3);
    CHECK(again.last().station == "fork");
    CHECK(again.last().attempts == 1);
    CHECK(again.last().again == 6);
    CHECK(again.entrances[1].behind == file.entrances[1].behind);
    CHECK_FALSE(again.result_unread);
    CHECK_FALSE(same_run(again.last(), file.last()));
    CHECK(read_run_file(write_run_file(again)).has_value());
    CHECK(begin_again(file, 0, 1).entrances.size() == 1);
}

TEST_CASE("run file: the number of a run is a line of the save, and only when it has one", "[campaign][runs]") {
    Run run = run_at("first");
    const std::vector<std::string> plain = run_lines(run);
    CHECK(std::ranges::none_of(plain, [](const std::string& l) { return l.starts_with("again"); }));
    run.again = 2;
    const auto back = parse_run(run_lines(run));
    REQUIRE(back.has_value());
    CHECK(*back == run);
    for (const std::string bad : {"again 0", "again -1", "again x", "again 99999999999"}) {
        std::vector<std::string> lines = plain;
        lines.push_back(bad);
        CHECK_FALSE(parse_run(lines).has_value());
    }
    std::vector<std::string> twice = run_lines(run);
    twice.emplace_back("again 3");
    CHECK_FALSE(parse_run(twice).has_value());
}

TEST_CASE("run file: a way of more stations than it may have stays readable", "[campaign][runs]") {
    RunFile file = three();
    for (std::int64_t n = 0; n < 1100; ++n) {
        file.current = take_entrance(file, {.run = run_at("tale", {won("first", 100 + n)})});
    }
    CHECK(file.entrances.size() == 1000);
    CHECK(file.last().results.front().points == 1199);
    CHECK(read_run_file(write_run_file(file)).has_value());
}

TEST_CASE("run file: every station behind a map knows its names, also in an older file (#2361)", "[campaign][runs]") {
    RunFile file = three();
    const NamesBehind names = file.entrances[1].behind;
    REQUIRE_FALSE(names.empty());
    CHECK(file.entrances[0].behind.empty());  // no map before it
    CHECK(file.entrances[2].behind == names);
    // Behind a choice, and at the entrance of the next map.
    const Run next = run_at("next", {won("first")}, {{.station = "fork", .option = "a"}});
    CHECK(file.entrances[take_entrance(file, {.run = next})].behind == names);
    // Another way, and a station behind another map, get none of them.
    const Run other = run_at("tale", {won("first", 40)});
    CHECK(file.entrances[take_entrance(file, {.run = other})].behind.empty());
    const Run later = run_at("end", {won("first"), won("next")}, {{.station = "fork", .option = "a"}});
    CHECK(file.entrances[take_entrance(file, {.run = later})].behind.empty());
    // A file from before: its later stations are without names, and get them when he comes there again.
    file.entrances[2].behind = {};
    CHECK(names_behind(file, file.entrances[2].run) == names);
    CHECK(take_entrance(file, {.run = file.entrances[2].run}) == 2);
    CHECK(file.entrances[2].behind == names);
}

TEST_CASE("run file: a full file that learns of another way keeps the station where he stands (#2968)",
          "[campaign][runs]") {
    RunFile full = three();
    for (std::int64_t n = 0; full.entrances.size() < 1000; ++n) {
        (void)take_entrance(full, {.run = run_at("tale", {won("first", 100 + n)})});
    }
    const Run other = run_at("tale", {won("first", 5000)});
    for (const std::size_t stands :
         {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{500}, std::size_t{999}}) {
        INFO("stands at " << stands);
        RunFile file = full;
        file.current = stands;
        const Entrance here = file.entrances[stands];
        const std::size_t added = take_entrance(file, {.run = other});
        CHECK(file.entrances.size() == 1000);
        CHECK(file.entrances[added].run == other);
        REQUIRE(file.current < file.entrances.size());
        CHECK(file.entrances[file.current] == here);
    }
}
