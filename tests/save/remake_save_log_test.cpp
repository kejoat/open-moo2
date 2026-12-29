// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The message log in the Remake save (#293, docs/design/remake-save.md section `mlog`): written and read back, an older
// file without it, damaged lines, and a game given back to the original starts without one.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../log_to_file.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;

namespace {

// A Remake save with the given message log.
RemakeSave game(std::vector<std::string> log) {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(3), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    for (Colony& c : parsed->colonies) {
        c.owner = kColonyFreeOwner;
        c.raw[0] = kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->tail[0x32698 - kTailOffset] = 0;  // a byte of the message queue, part of the pinned file below
    parsed->header.description = "Synthetic, test";
    Sidecar settings;
    settings.mode = SidecarMode::modern;
    settings.remake_version = "0.4.2";
    settings.rules_hash = std::string(64, 'a');
    settings.message_log = std::move(log);
    auto bytes = serialize_save(*parsed, "s.gam");
    REQUIRE(bytes.has_value());
    auto r = from_original_save(*parsed, settings, kOriginNewGame, "", "s.gam");
    REQUIRE(r.has_value());
    r->meta.remake_version = "0.4.2";
    return std::move(*r);
}

// Writes it; a failure ends the test.
Bytes written(const RemakeSave& r) {
    auto b = serialize_remake_save(r, "r.omsave");
    INFO((b ? std::string{} : b.error().message));
    REQUIRE(b.has_value());
    return std::move(*b);
}

// Where the section with this tag begins, the size of the file when it has none. The sections stand one after the
// other, each with its size behind the tag; the first one is META.
std::size_t section_at(const Bytes& file, std::string_view tag) {
    std::size_t at = kRemakeMagic.size() + 4;
    while (at + 8 <= file.size() && !std::ranges::equal(std::span{file}.subspan(at, 4), tag)) {
        std::size_t size = 0;
        for (std::size_t k = 0; k < 4; ++k) {
            size |= std::size_t{file[at + 4 + k]} << (8 * k);
        }
        at += 8 + size;
    }
    return std::min(at, file.size());
}

}  // namespace

TEST_CASE("remake save: the message log comes back as it was written", "[save][remake][log]") {
    MessageLog log;
    TurnEvent e;
    e.kind = EventKind::spy;
    e.turn = 4;
    e.place = EventPlace::colony;
    e.number = 9;
    e.text = "Grüße from a spy";  // UTF-8 stays
    log.add(e);
    log.add({EventKind::fleet, 5, EventPlace::star, 3, "Ships have arrived."});
    const RemakeSave r = game(log.to_lines());
    CHECK(r.message_log.size() == 2);
    const auto back = parse_remake_save(written(r), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->message_log == r.message_log);
    CHECK(MessageLog::from_lines(back->message_log, 500) == log);
    // The settings of the file carry it to the game that is loaded.
    CHECK(remake_settings_sidecar(*back).message_log == r.message_log);
}

TEST_CASE("remake save: the planet and the star of a message come back (#1144)", "[save][remake][log]") {
    MessageLog log;
    log.add(
        {.kind = EventKind::colony, .turn = 4, .place = EventPlace::colony, .number = 9, .text = "a", .anchor = 12});
    log.add({.kind = EventKind::fleet,
             .turn = 5,
             .place = EventPlace::fleet,
             .number = 3,
             .text = "b",
             .anchor = 6,
             .owner = 2});
    const auto back = parse_remake_save(written(game(log.to_lines())), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(MessageLog::from_lines(back->message_log, 500) == log);
}

TEST_CASE("remake save: a game without a log writes no log section, so older files stay what they were",
          "[save][remake][log]") {
    const RemakeSave r = game({});
    const Bytes b = written(r);
    const std::string text(b.begin(), b.end());
    CHECK(text.find("mlog") == std::string::npos);
    const auto back = parse_remake_save(b, "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->message_log.empty());
    // The same bytes with a log differ only by that section.
    const Bytes with = written(game({"1 event none 0 hello"}));
    CHECK(with.size() > b.size());
    CHECK(std::string(with.begin(), with.end()).find("mlog") != std::string::npos);
}

// One bad line must not cost every save (#1264): a message keeps what is text. A wrong place goes, and so does what
// follows an empty line, or it would count for the message before.
TEST_CASE("remake save: a log line that is not text is mended, the game is saved", "[save][remake][log]") {
    const std::string head = "2 event none 0 ";
    const RemakeSave bad =
        game({"@0", "1 fleet fleet 3 ok", "at 5 1", "2 colony colony 7 bad\x01", "at 9", head + "\xFF\xFE\xC3\xA4\xC3",
              "at 4\x02", "", "at 8", head + std::string(1008, 'x') + "\xC3\xA4", "3 event none 0 last"});
    const std::vector<std::string> good{"@0",
                                        "1 fleet fleet 3 ok",
                                        "at 5 1",
                                        "2 colony colony 7 bad?",
                                        "at 9",
                                        head + "??\xC3\xA4?",
                                        head + std::string(1008, 'x'),
                                        "3 event none 0 last"};
    const auto root = test::unique_root("bad-log-lines");
    std::filesystem::create_directories(root);
    const auto file = root / "x.log";
    test::log_to(file);
    const Bytes b = written(bad);
    std::string log;
    for (const std::string& line : test::end_log(file)) {
        log += line + '\n';
    }
    const auto back = parse_remake_save(b, "r.omsave");
    INFO((back ? std::string{} : back.error().message));
    REQUIRE(back.has_value());
    CHECK(back->message_log == good);
    for (const int line : {4, 6, 7, 8, 9, 10}) {
        INFO(line);
        CHECK(log.find("line " + std::to_string(line) + " of the message log") != std::string::npos);
    }
    CHECK(log.find("line 3 of the message log") == std::string::npos);
    CHECK(log.find("colony 7 bad") == std::string::npos);  // what a line says stays out of the log

    CHECK(parse_remake_save(written(game({"at 3\x01"})), "r.omsave")->message_log.empty());
}

TEST_CASE("remake save: the message log is not in the sidecar given to the original", "[save][remake][log]") {
    const RemakeSave r = game({"1 event none 0 hello"});
    Sidecar sc = remake_settings_sidecar(r);
    sc.remake_version = "0.4.2";
    sc.rules_hash = std::string(64, 'a');
    sc.save_sha256 = std::string(64, 'b');
    auto text = serialize_sidecar(sc, "x.openmoo2");
    REQUIRE(text.has_value());
    CHECK(text->find("hello") == std::string::npos);
    auto back = parse_sidecar(*text, "x.openmoo2");
    REQUIRE(back.has_value());
    CHECK(back->message_log.empty());
}

TEST_CASE("remake save: the records of the empires come back, and an older program keeps them (#2416)",
          "[save][remake][record]") {
    const std::vector<std::string> lines{"@0", "since 0", "0 5 10 3 2 8 1 5", "1 6 11 3 2 8 1 5", "planets 4 9"};
    RemakeSave r = game({});
    const Bytes without = written(r);
    CHECK(section_at(without, "stat") == without.size());  // without them no section
    r.statistics = lines;
    const auto back = parse_remake_save(written(r), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->statistics == lines);
    CHECK(back->unknown_sections.empty());
    CHECK(remake_settings_sidecar(*back).statistics == lines);
    // For a program from before it the section is one it does not know: the small letters say that it may go on, and it
    // writes it back as it was. The same bytes under a name nobody knows stand for that here.
    Bytes b = written(r);
    const std::size_t at = section_at(b, "stat");
    REQUIRE(at != b.size());
    b[at] = 'x';
    const Sha256Digest sum = [&b] {
        Sha256 sha;
        sha.update(std::span{b}.first(b.size() - 40));
        return sha.finish();
    }();
    std::ranges::copy(sum, b.end() - 32);
    const auto older = parse_remake_save(b, "r.omsave");
    INFO((older ? std::string{} : older.error().message));
    REQUIRE(older.has_value());
    CHECK(older->statistics.empty());
    REQUIRE(older->unknown_sections.size() == 1);
    const auto again = parse_remake_save(written(*older), "r.omsave");
    REQUIRE(again.has_value());
    CHECK(again->unknown_sections == older->unknown_sections);
    // What is no text is refused, on both ways.
    r.statistics.push_back("line\nbreak");
    CHECK_FALSE(serialize_remake_save(r, "r.omsave").has_value());
}

TEST_CASE("remake save: the exploring ships come back (#301)", "[save][remake][scouts]") {
    RemakeSave r = game({});
    const Bytes without = written(r);
    CHECK(std::string(without.begin(), without.end()).find("xplr") == std::string::npos);
    r.scouts = {"0 12 3735928559", "1 7 1"};
    const auto back = parse_remake_save(written(r), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->scouts == r.scouts);
    CHECK(remake_settings_sidecar(*back).scouts == r.scouts);
    r.scouts = {"0 1 2\n1 2 3"};
    CHECK_FALSE(serialize_remake_save(r, "r.omsave").has_value());
}

TEST_CASE("remake save: what the orders of the turn changed at once comes back (#1617)", "[save][remake][hotseat]") {
    RemakeSave r = game({});
    const std::size_t without = written(r).size();
    r.before_orders = {"35000 ship 3 00ff", "35000 colony 1 8 3"};
    const auto back = parse_remake_save(written(r), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->before_orders == r.before_orders);
    CHECK(written(r).size() > without);  // no section without lines
    CHECK(remake_settings_sidecar(*back).before_orders == r.before_orders);
    CHECK(to_original_save(*back, "r.omsave").has_value());  // the original gets the game without them
}

TEST_CASE("remake save: the windows that wait after a turn come back (#554)", "[save][remake][open-windows]") {
    RemakeSave r = game({});
    const Bytes without = written(r);
    CHECK(std::string(without.begin(), without.end()).find("wind") == std::string::npos);
    r.windows = {"empire 0", "news 3 a|b", "summary"};
    const auto back = parse_remake_save(written(r), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->windows == r.windows);
    CHECK(remake_settings_sidecar(*back).windows == r.windows);
    CHECK(to_original_save(*back, "r.omsave").has_value());  // the original gets the game without them
    r.windows = {"news 3 a|b\nsummary"};
    CHECK_FALSE(serialize_remake_save(r, "r.omsave").has_value());
}

TEST_CASE("remake save: what waits outside the build queues comes back (#295)", "[save][remake][build-lists]") {
    RemakeSave r = game({});
    const Bytes without = written(r);
    CHECK(std::string(without.begin(), without.end()).find("bwai") == std::string::npos);
    r.build_waits = {"0 3 9 4 trade", "1 5 7"};
    const auto back = parse_remake_save(written(r), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->build_waits == r.build_waits);
    CHECK(remake_settings_sidecar(*back).build_waits == r.build_waits);
    r.build_waits = {"0 3 9\n1 5 7"};
    CHECK_FALSE(serialize_remake_save(r, "r.omsave").has_value());
}

TEST_CASE("remake save: a turn saved in a battle comes back and is never given to the original (#439)",
          "[save][remake][battle-save]") {
    RemakeSave r = game({});
    const Bytes without = written(r);
    CHECK(std::string(without.begin(), without.end()).find("TURN") == std::string::npos);
    CHECK(to_original_save(r, "r.omsave").has_value());
    r.turn = {"options 3", "battle", "step 12", "order move 30 34"};
    const auto back = parse_remake_save(written(r), "r.omsave");
    REQUIRE(back.has_value());
    CHECK(back->turn == r.turn);
    CHECK(remake_settings_sidecar(*back).turn == r.turn);
    CHECK(to_game_save(*back, "r.omsave").has_value());
    const auto original = to_original_save(*back, "r.omsave");
    REQUIRE_FALSE(original.has_value());
    CHECK(original.error().code == RemakeErrorCode::does_not_fit);
    CHECK(original.error().message.find("battle") != std::string::npos);
    r.turn = {"step 1\nstep 2"};
    CHECK_FALSE(serialize_remake_save(r, "r.omsave").has_value());
}
