// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The recording of a long game (#1954, docs/design/replay.md "Long games"): its old turns are packed once and copied
// into every save, short recordings are written as before, and one that no load would take is left out of the save.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../save/synthetic_save.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/replay_record.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

using Kind = app::ReplayEntry::Kind;

// A running Remake game without its data; the recorder has begun.
app::Session running_game() {
    auto parsed = save::parse_save(test::loadable_galaxy_save_bytes(), "s.gam");
    REQUIRE(parsed.has_value());
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    app::Session s;
    s.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    s.save = std::make_shared<const save::SaveFile>(std::move(*parsed));
    s.comforts = ComfortFeatures{};
    s.game_mode = save::SidecarMode::modern;
    s.replay.load(s, {});
    REQUIRE(s.replay.recording());
    return s;
}

// A turn with a decision of the player: about 30 KB of the game are other ones after it, many of them as in the turn
// before.
void decided_turn(app::Session& s, std::uint32_t number) {
    const std::shared_ptr<const save::SaveFile> before = s.save;
    save::SaveFile next = *before;
    std::uint32_t lot = number;
    for (std::size_t c = 0; c < next.colonies.size(); ++c) {
        for (std::size_t at = 40; at + 10 < next.colonies[c].raw.size(); at += 10) {
            lot = lot * 1103515245U + 12345U;
            next.colonies[c].raw[at] = static_cast<std::uint8_t>(number);
            next.colonies[c].raw[at + 1] = static_cast<std::uint8_t>((lot >> 16U) % 5);
        }
    }
    next.header.rng_seed += 1;
    s.save = std::make_shared<const save::SaveFile>(std::move(next));
    s.replay.turned(s, {.kind = Kind::taken}, *before);
}

void order(app::Session& s) {
    s.replay.ordered(s, sim::Command{.player = 0, .order = sim::SetTaxRate{.percent = 20}});
}

std::string magic_of(const app::ReplayBytes& bytes) {
    return {bytes.begin(), bytes.begin() + 4};
}

// The recorder's record and its end as they are written without packing.
app::ReplayBytes plain_of(const app::Session& s) {
    return app::encode_replay(*s.replay.record(), app::replay_digest(app::replay_image(*s.save)));
}
// What a reader gets out of these bytes, in the same form.
app::ReplayBytes read_plain(std::span<const std::uint8_t> bytes) {
    const auto read = app::parse_replay(bytes);
    INFO((read ? std::string{} : read.error()));
    REQUIRE(read.has_value());
    return app::encode_replay(read->record, read->end);
}

}  // namespace

TEST_CASE("replay: the old turns of a long recording are packed once (#1954)", "[app][replay]") {
    app::Session s = running_game();
    decided_turn(s, 1);
    order(s);
    // Short: byte for byte as before, so older programs read it.
    CHECK(s.replay.encode(s, *s.save) == plain_of(s));
    CHECK(magic_of(s.replay.encode(s, *s.save)) == "RPL1");
    app::ReplayPacks before;
    for (std::uint32_t turn = 2; turn <= 150; ++turn) {
        decided_turn(s, turn);
        order(s);
        if (turn % 25 != 0) {
            continue;
        }
        INFO("turn " << turn);
        const app::ReplayBytes bytes = s.replay.encode(s, *s.save);
        const app::ReplayBytes plain = plain_of(s);
        CHECK(read_plain(bytes) == plain);
        const auto read = app::parse_replay(bytes);
        REQUIRE(read.has_value());
        // What was packed for the save before stands in this one as it was: nothing is packed twice.
        REQUIRE(read->packs.size() >= before.size());
        for (std::size_t n = 0; n < before.size(); ++n) {
            CHECK(read->packs[n]->bytes == before[n]->bytes);
            CHECK(read->packs[n]->entries == before[n]->entries);
        }
        before = read->packs;
        if (turn == 150) {
            CHECK(plain.size() > (std::size_t{3} << 20U));
            CHECK(magic_of(bytes) == "RPL4");
            CHECK(before.size() >= 3);
            CHECK(bytes.size() < plain.size() * 3 / 4);
        }
    }
    // Loaded, it goes on, with the same packed parts; also one that was written without packing.
    for (const bool packed : {true, false}) {
        INFO("packed " << packed);
        app::Session loaded = running_game();
        loaded.save = s.save;
        loaded.replay.load(loaded, packed ? s.replay.encode(s, *s.save) : plain_of(s));
        REQUIRE(loaded.replay.record()->entries.size() == s.replay.record()->entries.size());
        CHECK(loaded.replay.encode(loaded, *loaded.save) == s.replay.encode(s, *s.save));
        decided_turn(loaded, 151);
        CHECK(read_plain(loaded.replay.encode(loaded, *loaded.save)) == plain_of(loaded));
    }
}

TEST_CASE("replay: a long recording goes back into its packed part (#1954)", "[app][replay]") {
    app::Session s = running_game();
    std::vector<std::pair<app::ReplayRecorder::Mark, app::ReplayBytes>> stood;
    for (std::uint32_t turn = 1; turn <= 90; ++turn) {
        if (turn % 10 == 5) {
            stood.emplace_back(s.replay.mark(), plain_of(s));
        }
        decided_turn(s, turn);
    }
    REQUIRE(magic_of(s.replay.encode(s, *s.save)) == "RPL4");
    while (!stood.empty()) {
        const auto [mark, plain] = std::move(stood.back());
        stood.pop_back();
        INFO("back to " << mark.entries << " entries");
        // A save while a window is unread: the recording up to the turn before, and the recorder stays as it is.
        const std::size_t now = s.replay.record()->entries.size();
        CHECK(read_plain(s.replay.encode(s, *mark.anchor, &mark)) == plain);
        CHECK(s.replay.record()->entries.size() == now);
        s.replay.back_to(mark);
        s.save = mark.anchor;
        CHECK(read_plain(s.replay.encode(s, *s.save)) == plain);
        decided_turn(s, 200);  // another way from there
        CHECK(read_plain(s.replay.encode(s, *s.save)) == plain_of(s));
        s.replay.back_to(mark);
        s.save = mark.anchor;
    }
}

TEST_CASE("replay: a damaged packed recording is refused (#1954)", "[app][replay][limits]") {
    app::Session s = running_game();
    for (std::uint32_t turn = 1; turn <= 60; ++turn) {
        decided_turn(s, turn);
    }
    const app::ReplayBytes good = s.replay.encode(s, *s.save);
    REQUIRE(magic_of(good) == "RPL4");
    for (std::size_t n = 0; n < good.size(); n += 1 + good.size() / 200) {
        INFO("cut to " << n);
        CHECK_FALSE(app::parse_replay(std::span(good).first(n)).has_value());
        app::ReplayBytes other = good;  // another byte: refused or read, but nothing else happens
        other[n] = static_cast<std::uint8_t>(other[n] ^ 0x55);
        if (const auto read = app::parse_replay(other)) {
            s.replay.load(s, other);
            CHECK(s.replay.recording());
        }
    }
    const auto with = [](std::vector<std::uint8_t> rest) {
        app::ReplayBytes out{'R', 'P', 'L', '4'};
        out.insert(out.end(), rest.begin(), rest.end());
        return app::parse_replay(out).has_value();
    };
    CHECK_FALSE(with({}));
    CHECK_FALSE(with({4, 0, 'R', 'P', 'L', '4'}));               // no packed one in a packed one
    CHECK_FALSE(with({0x81, 0x80, 0x80, 0x40, 4, 0x1F, 0, 1}));  // 128 MiB and one byte
    CHECK_FALSE(with({5, 3, 0x00, 1, 0}));
    // One of a program to come is not called damaged.
    const auto later = app::parse_replay(app::ReplayBytes{'R', 'P', 'L', '5', 0, 0});
    REQUIRE_FALSE(later.has_value());
    CHECK(later.error().find("newer version") != std::string::npos);
    // A small one may stand in parts as well.
    const app::ReplayBytes plain = plain_of(running_game());
    app::ReplayBytes parts{'R', 'P', 'L', '4'};
    for (const std::uint8_t b : std::span(plain).first(100)) {
        parts.insert(parts.end(), {1, 0, b});
    }
    for (std::size_t n = 100; n < plain.size(); n += 100) {
        const auto part = std::span(plain).subspan(n, std::min<std::size_t>(100, plain.size() - n));
        parts.insert(parts.end(), {static_cast<std::uint8_t>(part.size()), 0});
        parts.insert(parts.end(), part.begin(), part.end());
    }
    CHECK(read_plain(parts) == plain);
}

// Before, the save took it, and the next load gave the whole recording up without a word.
TEST_CASE("replay: a recording that no load would take stays out of the save (#1954)", "[app][replay][limits]") {
    app::Session s = running_game();
    // One turn after the other of a megabyte, up to a recording that is just as large as it may be.
    app::ReplayRecord r = *s.replay.record();
    const Sha256Digest end = app::replay_digest(app::replay_image(*s.save));
    constexpr std::size_t kEach = std::size_t{1} << 20U;
    const app::ReplayEntry change{.kind = Kind::change, .data = app::ReplayBytes(kEach, 0)};
    r.entries.assign(app::kMostReplayBytes / (kEach + 16) - 1, change);
    const std::size_t left = app::kMostReplayBytes - app::encode_replay(r, end).size();
    REQUIRE(left > 20);
    r.entries.push_back({.kind = Kind::change, .data = app::ReplayBytes(left - 200, 0)});
    s.replay.load(s, app::encode_replay(r, end));
    REQUIRE(s.replay.record()->entries.size() == r.entries.size());
    CHECK(s.replay.fits());
    REQUIRE_FALSE(s.replay.encode(s, *s.save).empty());
    CHECK(app::parse_replay(s.replay.encode(s, *s.save)).has_value());
    decided_turn(s, 1);
    CHECK_FALSE(s.replay.fits());
    CHECK(s.replay.recording());                 // it can still be watched
    CHECK(s.replay.encode(s, *s.save).empty());  // and the game is saved without it
}

// For another computer the companion data go without the recording, so nobody puts it together for them.
TEST_CASE("replay: the companion data without the recording are the others unchanged (#1954)", "[app][replay]") {
    app::Session s = running_game();
    decided_turn(s, 1);
    save::Sidecar with = app::make_sidecar(s);
    CHECK_FALSE(with.replay.empty());
    const save::Sidecar without = app::make_sidecar(s, nullptr, false);
    CHECK(without.replay.empty());
    with.replay.clear();
    CHECK(with == without);
}
