// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The save sidecar (#118, docs/design/save-sidecar.md) and the economy write-back. Synthetic data only.
#include "openmoo2/save/sidecar.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>

#include "../test_tmp.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;

namespace {

const std::string kHashA(64, 'a');
const std::string kHashB(64, 'b');

// A sidecar with made-up Modern settings.
Sidecar modern_sidecar() {
    Sidecar sc;
    sc.remake_version = "1.0.0";
    sc.mode = SidecarMode::modern;
    sc.overlays = {"opt-one"};
    sc.options = {"fix.economy.one", "opt.ui.two"};
    sc.rules_hash = kHashA;
    sc.save_sha256 = kHashB;
    return sc;
}

// The error with which a sidecar text is refused.
std::string error_text(std::string_view text) {
    const auto r = parse_sidecar(text, "t.openmoo2");
    REQUIRE_FALSE(r.has_value());
    return r.error().message;
}

}  // namespace

TEST_CASE("sidecar: a Modern sidecar round-trips through text", "[save][sidecar]") {
    const Sidecar sc = modern_sidecar();
    const auto text = serialize_sidecar(sc);
    REQUIRE(text);
    CHECK(text->starts_with("openmoo2-sidecar 4\n"));
    const auto back = parse_sidecar(*text);
    REQUIRE(back);
    CHECK(back->mode == SidecarMode::modern);
    CHECK(back->overlays == sc.overlays);
    CHECK(back->options == sc.options);
    CHECK(back->rules_hash == kHashA);
    CHECK(back->save_sha256 == kHashB);
    CHECK_FALSE(back->from_newer);
    CHECK(serialize_sidecar(*back).value() == *text);
}

TEST_CASE("sidecar: the settings that became rules are counted (#940)", "[save][sidecar]") {
    Sidecar sc = modern_sidecar();
    CHECK(serialize_sidecar(sc)->find("moved-settings") == std::string::npos);  // a game from before
    sc.moved_settings = 1;
    const auto text = serialize_sidecar(sc);
    REQUIRE(text);
    CHECK(text->find("\nmoved-settings 1\n") != std::string::npos);
    CHECK(parse_sidecar(*text)->moved_settings == 1);
    for (const std::string_view wrong : {"0", "-1", "x", "1 2", "99999999999", ""}) {
        INFO(wrong);
        std::string broken = *text;
        broken.replace(broken.find("moved-settings 1"), 16, std::format("moved-settings {}", wrong));
        CHECK_FALSE(parse_sidecar(broken));
    }
    std::string twice = *text;
    twice.insert(twice.find("moved-settings 1"), "moved-settings 1\n");
    CHECK(error_text(twice).find("appears twice") != std::string::npos);
}

TEST_CASE("sidecar: comments, blank lines and CRLF are accepted", "[save][sidecar]") {
    const std::string text =
        "# written by hand\r\n\r\nopenmoo2-sidecar 1\r\nremake 1.2.3\r\nmode classic\r\n"
        "ruleset classic-1.31\r\nrules-hash " +
        kHashA + "\r\nsave-sha256 " + kHashB + "\r\n";
    const auto sc = parse_sidecar(text, "t");
    REQUIRE(sc);
    CHECK(sc->mode == SidecarMode::classic);
    CHECK(sc->remake_version == "1.2.3");
}

TEST_CASE("sidecar: errors name file, line and value", "[save][sidecar]") {
    const std::string ok = "openmoo2-sidecar 1\nremake 1.0.0\nmode modern\nruleset classic-1.31\nrules-hash " + kHashA +
                           "\nsave-sha256 " + kHashB + "\n";
    REQUIRE(parse_sidecar(ok));
    CHECK(error_text("").find("empty") != std::string::npos);
    CHECK(error_text("hello 1\n").find("t.openmoo2:1") != std::string::npos);
    CHECK(error_text("openmoo2-sidecar 0\n").find("expected") != std::string::npos);
    CHECK(error_text(ok + "mode classic\n").find("t.openmoo2:7: key mode appears twice") != std::string::npos);
    CHECK(error_text(ok + "option Bad Name\n").find("t.openmoo2:7: invalid name \"Bad Name\" for key option") !=
          std::string::npos);
    CHECK(error_text(ok + "bogus 1\n").find("unknown key \"bogus\"") != std::string::npos);
    CHECK(error_text("openmoo2-sidecar 1\nremake 1.0\n").find("invalid version \"1.0\"") != std::string::npos);
    CHECK(error_text("openmoo2-sidecar 1\nmode fancy\n").find("neither classic nor modern") != std::string::npos);
    CHECK(error_text("openmoo2-sidecar 1\nrules-hash abc\n").find("64 lower-case hex digits") != std::string::npos);
    CHECK(error_text("openmoo2-sidecar 1\nremake 1.0.0\n").find("required key mode is missing") != std::string::npos);
    CHECK(error_text("openmoo2-sidecar 1\nremake 1.0.0\nmode classic\nruleset classic-1.31\nrules-hash " + kHashA +
                     "\nsave-sha256 " + kHashB + "\noption opt.a.b\n")
              .find("only fix.* options") != std::string::npos);
}

TEST_CASE("sidecar: serialising refuses what would not read back", "[save][sidecar]") {
    Sidecar sc = modern_sidecar();
    sc.mode = SidecarMode::classic;  // overlays and options with Classic
    const auto r = serialize_sidecar(sc, "x");
    REQUIRE_FALSE(r);
    CHECK(r.error().code == SidecarErrorCode::inconsistent);
    sc = modern_sidecar();
    sc.rules_hash = "short";
    CHECK(serialize_sidecar(sc).error().code == SidecarErrorCode::bad_line);
}

TEST_CASE("sidecar: at most 1024 options and overlays (#1064)", "[save][sidecar]") {
    for (const auto names : {&Sidecar::options, &Sidecar::overlays}) {
        Sidecar sc = modern_sidecar();
        (sc.*names).assign(kMostRuleNames, "opt.ui.two");
        const auto text = serialize_sidecar(sc);
        REQUIRE(text);
        const auto back = parse_sidecar(*text);
        REQUIRE(back);
        CHECK((*back.*names).size() == 1024);
        const std::string one_more = *text + (names == &Sidecar::options ? "option" : "overlay") + " opt.ui.three\n";
        const auto refused = parse_sidecar(one_more, "t");
        REQUIRE_FALSE(refused);
        CHECK(refused.error().code == SidecarErrorCode::bad_line);
        CHECK(refused.error().message.find("more than 1024 lines") != std::string::npos);
    }
}

TEST_CASE("sidecar: a newer format is read as far as known and keeps its unknown keys", "[save][sidecar]") {
    const std::string text =
        "openmoo2-sidecar 7\nremake 9.0.0\nmode modern\nruleset classic-1.31\nview.zoom 3\nrules-hash " + kHashA +
        "\nsave-sha256 " + kHashB + "\n";
    const auto sc = parse_sidecar(text, "t");
    REQUIRE(sc);
    CHECK(sc->from_newer);
    CHECK(sc->format_version == 7);
    REQUIRE(sc->unknown.size() == 1);
    CHECK(sc->unknown[0].first == "view.zoom");
    const auto again = parse_sidecar(serialize_sidecar(*sc).value());
    REQUIRE(again);
    CHECK(again->unknown == sc->unknown);
    CHECK(again->format_version == 7);
}

// Found by fuzz_sidecar (#1335): the file was read, but the game could not be saved again.
TEST_CASE("sidecar: a carriage return inside an unknown value of a newer format is kept", "[save][sidecar]") {
    const auto text = serialize_sidecar(modern_sidecar());
    REQUIRE(text);
    const std::string newer = "openmoo2-sidecar 9" + text->substr(text->find('\n')) + "later-key some\rtext\r\n";
    const auto sc = parse_sidecar(newer, "t");
    REQUIRE(sc);
    REQUIRE(sc->unknown.size() == 1);
    CHECK(sc->unknown[0].second == "some\rtext");  // the one at the end belongs to the line end
    const auto written = serialize_sidecar(*sc, "t");
    REQUIRE(written);
    const auto again = parse_sidecar(*written, "t");
    REQUIRE(again);
    CHECK(again->unknown == sc->unknown);
    Sidecar two_lines = *sc;
    two_lines.unknown[0].second = "some\ntext";
    CHECK_FALSE(serialize_sidecar(two_lines, "t"));
}

TEST_CASE("sidecar: files, missing means Classic, stale is detected", "[save][sidecar]") {
    const auto dir = test::unique_root("sidecar");
    std::filesystem::create_directories(dir);
    const auto save_path = dir / "SAVE1.GAM";
    CHECK(sidecar_path(save_path).filename() == "SAVE1.GAM.openmoo2");
    const Bytes bytes = test::synthetic_save_bytes(3);
    const auto none = read_sidecar_file(sidecar_path(save_path));
    REQUIRE(none);
    CHECK_FALSE(none->has_value());
    CHECK(match_sidecar(*none, bytes) == SidecarMatch::none);

    Sidecar sc = modern_sidecar();
    sc.save_sha256 = save_digest(bytes);
    REQUIRE_FALSE(write_sidecar_file(sidecar_path(save_path), sc));
    CHECK_FALSE(std::filesystem::exists(dir / "SAVE1.GAM.openmoo2.tmp"));
    const auto read = read_sidecar_file(sidecar_path(save_path));
    REQUIRE(read);
    REQUIRE(read->has_value());
    CHECK(match_sidecar(*read, bytes) == SidecarMatch::ok);
    Bytes changed = bytes;
    changed[100] ^= 1;
    CHECK(match_sidecar(*read, changed) == SidecarMatch::stale);

    std::ofstream(sidecar_path(save_path), std::ios::trunc) << "not a sidecar\n";
    const auto broken = read_sidecar_file(sidecar_path(save_path));
    REQUIRE_FALSE(broken);
    CHECK(broken.error().code == SidecarErrorCode::bad_header);
    std::filesystem::remove_all(dir);
}

namespace {
// A synthetic save with the values the economy rules read.
SaveFile economy_save(std::uint32_t seed = 5) {
    Bytes b = test::synthetic_save_bytes(seed);
    b[0x2E + 0xD4] = 2;  // difficulty
    b[0x25B] = 40;       // colony high-water mark
    b[0x25C] = 0;
    b[kRngSeedOffset] = 0x39;  // generator state 12345
    b[kRngSeedOffset + 1] = 0x30;
    b[kRngSeedOffset + 2] = 0;
    b[kRngSeedOffset + 3] = 0;
    auto s = parse_save(b, "t");
    REQUIRE(s);
    return *s;
}
}  // namespace

TEST_CASE("economy write-back: an unchanged state changes no byte", "[save][economy]") {
    SaveFile s = economy_save();
    const Bytes before = serialize_save(s).value();
    const auto state = to_economy_state(s, "t");
    REQUIRE(state);
    REQUIRE_FALSE(apply_economy_state(s, *state, "t"));
    CHECK(serialize_save(s).value() == before);
}

TEST_CASE("economy write-back: changed tables, counts and generator state reach the save and reload",
          "[save][economy]") {
    SaveFile s = economy_save();
    auto state = to_economy_state(s, "t").value();
    state.colonies.w8(3, 0x20, 77);
    state.colonies.w8(249, 0x168, 5);
    state.players.w8(1, 0x40, 9);
    state.ships.w8(10, 0x80, 4);
    state.planets.w8(359, 0x10, 3);
    state.stars.w8(71, 0x70, 6);
    state.leaders.w8(66, 0x3A, 1);
    state.events.w8(35, 8, 2);
    state.num_colonies = 41;
    state.num_ships = 33;
    state.rng.set_seed(0xCAFEBABEU);
    REQUIRE_FALSE(apply_economy_state(s, state, "t"));

    const Bytes out = serialize_save(s).value();
    CHECK(out[kColonyOffset + 3 * kColonySize + 0x20] == 77);
    CHECK(out[kColonyOffset + 249 * kColonySize + 0x168] == 5);
    CHECK(out[kPlayerOffset + 1 * kPlayerSize + 0x40] == 9);
    CHECK(out[kShipOffset + 10 * kShipSize + 0x80] == 4);
    CHECK(out[kPlanetOffset + 359 * kPlanetSize + 0x10] == 3);
    CHECK(out[kStarOffset + 71 * kStarSize + 0x70] == 6);
    CHECK(out[kLeaderOffset + 66 * 0x3B + 0x3A] == 1);
    CHECK(out[kEventOffset + 35 * 9 + 8] == 2);
    CHECK(out[0x25B] == 41);
    CHECK(out[kRngSeedOffset] == 0xBE);
    CHECK(out[kRngSeedOffset + 3] == 0xCA);

    const auto reloaded = to_economy_state(parse_save(out, "t").value(), "t");
    REQUIRE(reloaded);
    CHECK(reloaded->colonies.bytes() == state.colonies.bytes());
    CHECK(reloaded->players.bytes() == state.players.bytes());
    CHECK(reloaded->ships.bytes() == state.ships.bytes());
    CHECK(reloaded->leaders.bytes() == state.leaders.bytes());
    CHECK(reloaded->events.bytes() == state.events.bytes());
    CHECK(reloaded->num_colonies == 41);
    CHECK(reloaded->num_players == 5);
    CHECK(reloaded->num_ships == 33);
    CHECK(reloaded->rng.seed() == 0xCAFEBABEU);
    // typed members see the change too
    CHECK(s.header.colony_slot_high_water == 41);
    CHECK(s.ships[10].raw[0x80] == 4);
}

TEST_CASE("economy write-back: a count above its table is an error and leaves the save alone", "[save][economy]") {
    SaveFile s = economy_save();
    const Bytes before = serialize_save(s).value();
    auto state = to_economy_state(s, "t").value();
    state.num_ships = 501;
    const auto e = apply_economy_state(s, state, "t.GAM");
    REQUIRE(e);
    CHECK(e->code == SaveErrorCode::count_out_of_range);
    CHECK(e->message.find("ships 501") != std::string::npos);
    CHECK(serialize_save(s).value() == before);
}

TEST_CASE("sidecar: Classic may carry fix options but never rule changes or overlays", "[save][sidecar]") {
    Sidecar sc;
    sc.remake_version = "1.0.0";
    sc.mode = SidecarMode::classic;
    sc.options = {"fix.economy.one"};
    sc.rules_hash = kHashA;
    sc.save_sha256 = kHashB;
    const auto text = serialize_sidecar(sc);
    REQUIRE(text);
    const auto back = parse_sidecar(*text);
    REQUIRE(back);
    CHECK(back->options == sc.options);
    sc.options = {"fix.economy.one", "opt.ui.two"};
    CHECK_FALSE(serialize_sidecar(sc));
}

TEST_CASE("sidecar: the command journal round-trips; a damaged line is an error", "[save][sidecar]") {
    Sidecar sc = modern_sidecar();
    sc.journal = {"35000 build-queue 0 2 0 -7 -15 -1 -1 -1 -1 -1", "35000 buy 0 2"};
    const auto text = serialize_sidecar(sc);
    REQUIRE(text);
    CHECK(text->find("\ncommand 35000 buy 0 2\n") != std::string::npos);
    const auto back = parse_sidecar(*text, "t");
    REQUIRE(back);
    CHECK(back->journal == sc.journal);
    sc.journal = {"bad\tline"};
    CHECK(serialize_sidecar(sc).error().code == SidecarErrorCode::bad_line);
    // A version 1 file has no journal and still reads.
    const std::string v1 = "openmoo2-sidecar 1\nremake 1.0.0\nmode classic\nruleset classic-1.31\nrules-hash " +
                           kHashA + "\nsave-sha256 " + kHashB + "\n";
    const auto old = parse_sidecar(v1, "t");
    REQUIRE(old);
    CHECK(old->journal.empty());
    CHECK_FALSE(old->from_newer);
}

TEST_CASE("sidecar: the invaders' tables round-trip and a bad table is refused (#223)", "[save][sidecar]") {
    Sidecar sc = modern_sidecar();
    CHECK(sc.invader_prices.empty());
    const auto plain = serialize_sidecar(sc);
    REQUIRE(plain);
    CHECK(plain->find("invader-prices") == std::string::npos);

    sc.invader_prices = "5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 1";
    CHECK(is_invader_prices(sc.invader_prices));
    const auto text = serialize_sidecar(sc);
    REQUIRE(text);
    const auto back = parse_sidecar(*text);
    REQUIRE(back);
    CHECK(back->invader_prices == sc.invader_prices);

    CHECK_FALSE(is_invader_prices(""));
    CHECK_FALSE(is_invader_prices("1 2 3"));
    CHECK_FALSE(is_invader_prices("5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 2"));  // the cut flag is 0 or 1
    CHECK_FALSE(is_invader_prices("5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 -1"));
    CHECK_FALSE(is_invader_prices("5 6 7 8 9 0 0 0 0 1 2 3 4 5 0 0 0 0 1 "));
    Sidecar bad = sc;
    bad.invader_prices = "1 2 3";
    CHECK_FALSE(serialize_sidecar(bad));
    std::string twice = *text;
    twice += "invader-prices " + sc.invader_prices + "\n";
    const auto dup = parse_sidecar(twice);
    REQUIRE_FALSE(dup);
    CHECK(dup.error().code == SidecarErrorCode::duplicate_key);
}
