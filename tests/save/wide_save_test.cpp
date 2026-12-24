// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Saves for 13 empires (#573, docs/design/more-empires.md): the way into the wide records and back, the Remake's save
// with record layout 2 and its section EMPS, the values behind the ship table for the empires 8 to 12, who refuses such
// a game, damaged files. Synthetic data; real saves with MOO2_SAVE_DIR.
#include "openmoo2/save/wide_save.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../sim/wide_support.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {

// The named fields and the bytes they lie in agree, as after reading a file.
SaveFile settled(const SaveFile& s) {
    const auto b = serialize_save(s, "s.gam");
    REQUIRE(b.has_value());
    auto parsed = parse_save(*b, "s.gam");
    REQUIRE(parsed.has_value());
    return std::move(*parsed);
}

// A synthetic save the turn code accepts: colonies without owner, single player, difficulty 2.
SaveFile game(std::uint32_t seed = 7) {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(seed), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    for (Colony& c : parsed->colonies) {
        c.owner = kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.raw[kDifficultyOffset] = 2;
    parsed->header.description = "Synthetic, test";
    // Random bytes at the places a layout changes are no codes of a game: people of the ten kinds, owners up to the
    // last monster, no find, no promise.
    for (Colony& c : parsed->colonies) {
        for (std::size_t k = 0; k < 42; ++k) {
            std::uint8_t& low = c.raw[0x0C + 4 * k];
            low = static_cast<std::uint8_t>((low & 0xF0U) | (low & 0x0FU) % 10);
            std::uint8_t& high = c.raw[0x0D + 4 * k];
            high &= 0xF7U;  // bit 11 of a person, the fourth bit of the home empire in a wide record
            if (k < c.pop_job.size()) {
                c.pop_job[k] = (c.pop_job[k] & 0xFFFF0000U) | static_cast<std::uint32_t>(high << 8) | low;
            }
        }
    }
    for (Star& s : parsed->stars) {
        s.raw[0x28] = 0;
        std::fill_n(s.raw.begin() + 0x67, 8, std::uint8_t{0xFF});
    }
    for (Ship& s : parsed->ships) {
        s.owner = static_cast<std::uint8_t>(s.owner % 15);
        s.raw[0x5D] = static_cast<std::uint8_t>(s.raw[0x5D] % 15);
    }
    return settled(*parsed);
}

// The same with known codes at every place a layout changes: people, growth, special owners, finds, handed over stars.
SaveFile game_with_codes() {
    SaveFile s = game();
    for (std::size_t k = 0; k < 16; ++k) {
        s.colonies[3].pop_job[k] = static_cast<std::uint32_t>(k % 10 | (k % 8) << 4 | 0x80);
    }
    for (std::size_t i = 0; i < 15; ++i) {
        s.ships[i].owner = static_cast<std::uint8_t>(i);
        s.ships[i].raw[0x5D] = static_cast<std::uint8_t>(14 - i);
    }
    for (std::size_t i = 0; i < 30; ++i) {
        s.stars[i].raw[0x28] = static_cast<std::uint8_t>(i < 24 ? 50 + i % 3 * 10 + i % 8 : i);
        s.stars[i].raw[0x67] = static_cast<std::uint8_t>(i < 16 ? i : 0xFF);
    }
    return settled(s);
}

Bytes bytes_of(const SaveFile& s) {
    auto b = serialize_save(s, "s.gam");
    INFO((b ? std::string{} : b.error().message));
    REQUIRE(b.has_value());
    return std::move(*b);
}

SaveFile widened(const SaveFile& s) {
    auto w = widen_save(s, "w");
    INFO((w ? std::string{} : w.error().message));
    REQUIRE(w.has_value());
    return std::move(*w);
}

// A wide game with 13 empires and a different value at every place behind the ship table that only it has.
SaveFile thirteen() {
    SaveFile s = widened(game_with_codes());
    s.player_count = 13;
    for (std::size_t i = 0; i < s.wide_tail.size(); ++i) {
        s.wide_tail[i] = static_cast<std::uint8_t>(i * 7 + 1);
    }
    return s;
}

RemakeSave remake_of(const SaveFile& s) {
    auto r = from_original_save(s, std::nullopt, kOriginNewGame, "", "w");
    INFO((r ? std::string{} : r.error().message));
    REQUIRE(r.has_value());
    r->meta.remake_version = "0.4.2";
    return std::move(*r);
}

Bytes file_of(const RemakeSave& r) {
    auto b = serialize_remake_save(r, "w.omsave");
    INFO((b ? std::string{} : b.error().message));
    REQUIRE(b.has_value());
    return std::move(*b);
}

RemakeTable& table_of(RemakeSave& r, std::string_view name) {
    const auto it = std::ranges::find(r.tables, name, &RemakeTable::name);
    REQUIRE(it != r.tables.end());
    return *it;
}

// Whether the message of a refusal has the words.
bool refused_with(const Expected<SaveFile, RemakeError>& r, std::string_view words) {
    return !r.has_value() && r.error().code == RemakeErrorCode::does_not_fit &&
           r.error().message.find(words) != std::string::npos;
}

// The conversion against that of the simulation's tests, which was written apart from it.
void check_conversion(const SaveFile& s) {
    const Bytes before = bytes_of(s);
    const SaveFile w = widened(s);
    CHECK(is_wide(w));
    CHECK(w.players.size() == 13);
    CHECK(w.player_count == s.player_count);
    auto back = narrow_save(w, "back");
    REQUIRE(back.has_value());
    CHECK((bytes_of(*back) == before));  // 1 -> 2 -> 1
    // The wide image as well: written, read back, the same.
    const Bytes image = bytes_of(w);
    const auto again = parse_save(image, "again", SaveLayout::of(w));
    REQUIRE(again.has_value());
    CHECK((bytes_of(*again) == image));

    const auto old = to_economy_state(s, "s");
    const auto got = to_economy_state(w, "w");
    REQUIRE(old.has_value());
    REQUIRE(got.has_value());
    sim::EconomyState want = sim::test::wide_state(*old, sim::test::kSame, old->num_players);
    for (int star = 0; star < want.stars.count(); ++star) {
        for (int e = 8; e < 13;
             ++e) {  // the empires that are not in the game: no leader, promise or target for new ships
            want.stars.w8_of(star, 0x42, e, 0xFF);
            want.stars.w8_of(star, 0x67, e, 0xFF);
            want.stars.w16_of(star, 0x54, e, 0xFFFF);
        }
    }
    CHECK((got->colonies.bytes() == want.colonies.bytes()));
    CHECK((got->stars.bytes() == want.stars.bytes()));
    CHECK((got->players.bytes() == want.players.bytes()));
    CHECK((got->ships.bytes() == want.ships.bytes()));
    CHECK((got->leaders.bytes() == want.leaders.bytes()));
}

}  // namespace

TEST_CASE("wide save: into the records for 13 empires and back gives the same bytes", "[save][wide]") {
    check_conversion(game_with_codes());
    const SaveFile w = widened(game_with_codes());
    CHECK(w.ships[8].owner == 24);  // the invaders
    CHECK(w.ships[14].owner == 30);
    CHECK(w.ships[7].owner == 7);
    CHECK((w.colonies[3].pop_job[8] & 0xFU) == 13);  // an android
    CHECK((w.colonies[3].pop_job[9] & 0xFU) == 14);
    CHECK((bytes_of(widened(w)) == bytes_of(w)));  // already wide
    // More empires than the original's records hold.
    CHECK_FALSE(narrow_save(thirteen(), "13").has_value());
}

TEST_CASE("wide save: the Remake's save holds a game for 13 empires, every value of it", "[save][wide][remake]") {
    const SaveFile s = thirteen();
    const RemakeSave r = remake_of(s);
    for (const RemakeTable& t : r.tables) {
        INFO(t.name);
        const bool two = t.name == "star" || t.name == "player" || t.name == "colony" || t.name == "ship";
        CHECK(t.layout == (two ? 2 : 1));
    }
    CHECK(r.table("player")->slots() == 13);
    CHECK(r.wide_tail == s.wide_tail);
    const Bytes file = file_of(r);
    const auto back = parse_remake_save(file, "w.omsave");
    REQUIRE(back.has_value());
    CHECK(*back == r);
    CHECK((file_of(*back) == file));
    const auto played = to_game_save(*back, "w.omsave");
    REQUIRE(played.has_value());
    CHECK((bytes_of(*played) == bytes_of(s)));
    CHECK(played->player_count == 13);
    // A larger galaxy at the same time (#163).
    SaveFile large = s;
    Star star{};
    star.raw.set_wide(true);
    large.stars.resize(110, star);
    large.planets.resize(550);
    const auto both = to_game_save(remake_of(large), "l");
    REQUIRE(both.has_value());
    CHECK((bytes_of(*both) == bytes_of(large)));
}

TEST_CASE("wide save: a game for 8 empires has nothing of it in its file", "[save][wide][remake]") {
    const RemakeSave r = remake_of(game());
    for (const RemakeTable& t : r.tables) {
        CHECK(t.layout == 1);
    }
    CHECK(r.wide_tail.empty());
    const Bytes file = file_of(r);
    const std::string_view tag = "EMPS";
    CHECK(std::search(file.begin(), file.end(), tag.begin(), tag.end()) == file.end());
}

TEST_CASE("wide save: the original's file is refused in plain words", "[save][wide][remake]") {
    const SaveFile s = thirteen();
    CHECK(refused_with(to_original_save(remake_of(s), "w"), kTooManyEmpires));
    const auto direct = check_original_layout(s, "w.gam");
    REQUIRE(direct.has_value());
    CHECK(direct->code == SaveErrorCode::not_original_layout);
    CHECK(direct->message.find(kTooManyEmpires) != std::string::npos);
    // Also with 8 empires or fewer in the wide records, and nothing is written.
    const fs::path dir = test::unique_root("openmoo2-wide-save");
    fs::create_directories(dir);
    CHECK_FALSE(write_save_with_sidecar(dir / "SAVE1.GAM", widened(game()), Sidecar{}).empty());
    CHECK_FALSE(fs::exists(dir / "SAVE1.GAM"));
    CHECK_FALSE(fs::exists(dir / "SAVE1.GAM.openmoo2"));
    fs::remove_all(dir);
}

TEST_CASE("wide save: parts that do not belong together are refused", "[save][wide][remake]") {
    RemakeSave r = remake_of(thirteen());
    SECTION("without the section") {
        r.wide_tail.clear();
        CHECK(refused_with(to_game_save(r, "w"), "section EMPS has 0 bytes"));
    }
    SECTION("with a shorter section") {
        r.wide_tail.pop_back();
        CHECK(refused_with(to_game_save(r, "w"), "section EMPS"));
    }
    SECTION("the section in a game for 8 empires") {
        RemakeSave eight = remake_of(game());
        eight.wide_tail = r.wide_tail;
        CHECK(refused_with(to_game_save(eight, "w"), "section EMPS"));
        CHECK(refused_with(to_original_save(eight, "w"), "section EMPS"));
    }
    SECTION("a table of the other layout") {
        const RemakeSave eight = remake_of(game());
        for (const char* name : {"star", "colony", "ship", "player"}) {
            INFO(name);
            RemakeSave mixed = r;
            table_of(mixed, name) = *eight.table(name);
            CHECK_FALSE(to_game_save(mixed, "w").has_value());
            CHECK_FALSE(to_original_save(mixed, "w").has_value());
        }
    }
    SECTION("another number of player slots") {
        RemakeTable& players = table_of(r, "player");
        players.records.resize(players.records.size() - players.record_size);
        players.count = 12;
        CHECK(refused_with(to_game_save(r, "w"), "table player has 12 slots, the game holds 13"));
    }
    SECTION("a layout of a later program") {
        const Bytes good = file_of(r);
        for (const auto& [name, layout] : {std::pair<std::string, int>{"star", 3}, {"planet", 2}, {"leader", 2}}) {
            INFO(name);
            Bytes b = good;
            const std::string head = static_cast<char>(name.size()) + name;
            const auto at = std::search(b.begin(), b.end(), head.begin(), head.end());
            REQUIRE(at != b.end());
            *(at + static_cast<std::ptrdiff_t>(head.size())) = static_cast<std::uint8_t>(layout);
            const auto read = parse_remake_save(b, "x", RemakeReadOptions{.check_integrity = false});
            REQUIRE_FALSE(read.has_value());
            CHECK(read.error().code == RemakeErrorCode::newer_layout);
        }
    }
    SECTION("records of two sizes in one save") {
        SaveFile s = thirteen();
        s.stars[4].raw.set_wide(false);
        CHECK_FALSE(serialize_save(s, "x").has_value());
        SaveFile eight = game();
        eight.players[2].raw.set_wide(true);
        CHECK_FALSE(serialize_save(eight, "x").has_value());
    }
}

TEST_CASE("wide save: a damaged file is refused or read, never more", "[save][wide][remake]") {
    const Bytes good = file_of(remake_of(thirteen()));
    std::uint32_t x = 573;
    const auto random = [&x](std::size_t n) {
        x = x * 1664525U + 1013904223U;
        return static_cast<std::size_t>(x >> 8) % n;
    };
    const auto try_all = [](const Bytes& b) {
        const auto r = parse_remake_save(b, "x", RemakeReadOptions{.check_integrity = false});
        if (!r) {
            return;
        }
        (void)to_original_save(*r, "x");
        if (const auto s = to_game_save(*r, "x")) {
            (void)to_turn_state(*s, "x");
            (void)to_game_state(*s, "x");
            for (int e = -1; e < 14; ++e) {
                (void)queued_messages(*s, e);
                (void)messages_shown(*s, e);
            }
            (void)narrow_save(*s, "x");
        }
    };
    // The heads of the sections matter most: every byte near the start of one, then bytes anywhere.
    std::vector<std::size_t> heads;
    for (std::size_t pos = 20; pos + 8 <= good.size();) {
        heads.push_back(pos);
        pos += 8 + static_cast<std::size_t>(good[pos + 4] | good[pos + 5] << 8 | good[pos + 6] << 16);
    }
    for (int n = 0; n < 600; ++n) {
        Bytes b = good;
        const std::size_t at = n % 2 == 0 ? heads[random(heads.size())] + random(32) : random(b.size());
        if (at < b.size()) {
            b[at] = static_cast<std::uint8_t>(random(256));
        }
        try_all(b);
    }
    for (int n = 0; n < 60; ++n) {
        try_all(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(random(good.size()))));
    }
    Bytes flipped = good;
    flipped[good.size() / 2] ^= 1U;
    CHECK_FALSE(parse_remake_save(flipped, "x").has_value());
    // The image in memory, cut inside its last part.
    const SaveFile s = thirteen();
    Bytes image = bytes_of(s);
    image.resize(SaveLayout::of(s).tail_offset() + s.wide_tail.size() - 1);
    CHECK_FALSE(parse_save(image, "x", SaveLayout::of(s)).has_value());
}

TEST_CASE("wide save: marks, messages and spy reports of the empires 8 to 12", "[save][wide]") {
    SaveFile s = widened(game());
    s.player_count = 13;
    for (Player& p : s.players) {
        p.raw[kSeatEliminatedOffset] = 0;
    }
    // Every empire has its own share of the longer queue and reads its own messages.
    share_message_queue(s, s);
    std::vector<std::pair<int, sim::Message>> sent;
    const auto numbered = [](int n) { return sim::colony_message(sim::ColonyNote::produced, n); };
    for (int e = 0; e < 13; ++e) {
        for (int n = 0; n < 20; ++n) {
            sent.emplace_back(e, numbered(e * 10 + n % 10));
        }
    }
    write_queued_messages(s, sent);
    std::size_t kept = 0;
    for (int e = 0; e < 13; ++e) {
        INFO("empire " << e);
        const auto mine = queued_messages(s, e);
        CHECK(mine.size() >= 12);  // as many as each of 8 empires has in the original
        kept += mine.size();
        for (std::size_t n = 0; n < mine.size(); ++n) {
            CHECK(sim::message_from_bytes(mine[n]) == numbered(e * 10 + static_cast<int>(n) % 10));
        }
    }
    CHECK(kept == 163);
    CHECK(queued_messages(s, 13).empty());
    // The marks: only the empire's own.
    clear_news_shown(s);
    for (const int e : {8, 12}) {
        set_messages_shown(s, e);
        set_news_shown(s, static_cast<std::uint16_t>(e));
    }
    for (int e = 0; e < 14; ++e) {
        INFO("empire " << e);
        CHECK(messages_shown(s, e) == (e == 8 || e == 12));
        CHECK(news_shown(s, static_cast<std::uint16_t>(e)) == (e == 8 || e == 12));
    }
    // What a turn writes there comes back.
    auto turn = to_turn_state(s, "w");
    REQUIRE(turn.has_value());
    turn->reports_done = 0x1505;
    turn->interesting = {1, 0, 0, 0, 0, 0, 0, 2, 3, 0, 0, 0, 4};
    turn->spy_reports.assign(sim::kWideSpyReportSlots, {});
    for (std::size_t k = 0; k < turn->spy_reports.size(); ++k) {
        turn->spy_reports[k].fill(static_cast<std::uint8_t>(k + 1));
    }
    const auto error = apply_turn_state(s, *turn, "w");
    INFO((error ? error->message : std::string{}));
    REQUIRE_FALSE(error);
    const auto again = to_turn_state(*to_game_save(remake_of(s), "w"), "w");
    REQUIRE(again.has_value());
    CHECK(again->reports_done == 0x1505);
    CHECK(again->interesting == turn->interesting);
    CHECK(again->spy_reports == turn->spy_reports);
    CHECK(reports_done(s, 12));
    CHECK_FALSE(reports_done(s, 11));
    CHECK(queued_messages(s, 12).size() >= 12);  // and nothing of the messages was touched
    // A game for 8 empires has no place for them.
    SaveFile eight = game();
    const Bytes before = bytes_of(eight);
    set_messages_shown(eight, 8);
    set_news_shown(eight, 12);
    CHECK((bytes_of(eight) == before));
}

TEST_CASE("wide save: the program's entry reads it, and says when a file is a newer program's", "[save][wide]") {
    const fs::path dir = test::unique_root("openmoo2-wide-entry");
    fs::create_directories(dir);
    const SaveFile s = thirteen();
    const std::string error = write_remake_game(dir / "MANY.omsave", s, Sidecar{}, kOriginNewGame, "");
    INFO(error);
    REQUIRE(error.empty());
    const auto loaded = load_save_with_sidecar(dir / "MANY.omsave");
    REQUIRE(loaded.has_value());
    CHECK(is_wide(loaded->save));
    CHECK((bytes_of(loaded->save) == bytes_of(s)));
    // What this program is to a later one: a layout it does not know.
    Bytes b = file_of(remake_of(s));
    b[16] = 2;
    {
        std::ofstream out(dir / "LATER.omsave", std::ios::binary);
        out.write(reinterpret_cast<const char*>(b.data()),  // NOLINT(*-reinterpret-cast)
                  static_cast<std::streamsize>(b.size()));
    }
    const auto later = load_save_with_sidecar(dir / "LATER.omsave");
    REQUIRE_FALSE(later.has_value());
    CHECK(later.error().code == SaveErrorCode::newer_program);
    fs::remove_all(dir);
}

TEST_CASE("wide save: real saves into the records for 13 empires and back (needs MOO2_SAVE_DIR)",
          "[save][wide][data]") {
    const std::string dir = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    int done = 0;
    for (const auto& e : fs::recursive_directory_iterator(content::from_utf8(dir))) {
        if (!e.is_regular_file() || content::to_upper_ascii(content::to_utf8(e.path().extension())) != ".GAM") {
            continue;
        }
        INFO(e.path().generic_string());
        const auto s = read_save_file(e.path());
        REQUIRE(s.has_value());
        check_conversion(*s);
        const SaveFile w = widened(*s);
        const auto played = to_game_save(*parse_remake_save(file_of(remake_of(w)), "w"), "w");
        REQUIRE(played.has_value());
        CHECK((bytes_of(*played) == bytes_of(w)));
        ++done;
    }
    CHECK(done > 0);
}
