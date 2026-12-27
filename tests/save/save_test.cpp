// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing original saves (save/save.hpp) and the `save` commands of openmoo2-tool, on synthetic saves.
#include "openmoo2/save/save.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <sstream>

#include "../test_tmp.hpp"
#include "openmoo2/cli/tool.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {
// Name and numeric value of a field in a describe() result.
std::int64_t number(const std::vector<FieldValue>& fields, std::string_view name) {
    const auto it = std::ranges::find_if(fields, [&](const FieldValue& f) { return f.name == name; });
    REQUIRE(it != fields.end());
    return it->number;
}
}  // namespace

TEST_CASE("save: a synthetic save round-trips byte for byte", "[save]") {
    for (const std::uint32_t seed : {1U, 2U, 99U}) {
        const Bytes in = test::synthetic_save_bytes(seed);
        const auto parsed = parse_save(in, "synthetic");
        REQUIRE(parsed.has_value());
        const auto out = serialize_save(*parsed);
        REQUIRE(out.has_value());
        CHECK(*out == in);
    }
}

TEST_CASE("save: a longer file keeps its tail, 0xFF and 0x00 fills round-trip", "[save]") {
    for (const std::uint8_t fill : {std::uint8_t{0x00}, std::uint8_t{0xFF}}) {
        Bytes in(kStandardSize + 77, fill);
        in[kPlanetCountOffset] = in[kStarCountOffset] = in[kPlayerCountOffset] = in[kShipCountOffset] = 0;
        in[kPlanetCountOffset + 1] = in[kStarCountOffset + 1] = in[kPlayerCountOffset + 1] = in[kShipCountOffset + 1] =
            0;
        const auto parsed = parse_save(in);
        REQUIRE(parsed.has_value());
        CHECK(parsed->tail.size() == kStandardSize + 77 - kTailOffset);
        CHECK(*serialize_save(*parsed) == in);
    }
}

TEST_CASE("save: named fields decode little-endian at the documented offsets", "[save]") {
    Bytes b = test::synthetic_save_bytes();
    const auto put = [&](std::size_t off, std::uint64_t v, int n) {
        for (int i = 0; i < n; ++i) {
            b[off + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
        }
    };
    const auto text = [&](std::size_t off, std::string_view t) {
        std::copy(t.begin(), t.end(), b.begin() + static_cast<std::ptrdiff_t>(off));
        b[off + t.size()] = 0;
    };
    put(0x29, 35001, 2);
    put(0x43, 3, 1);
    put(0x257, 0x44332211, 4);
    text(0x04, "Ayla, Human, 1 colony");
    put(kColonyOffset + 2 * kColonySize + 0, 1, 1);
    put(kColonyOffset + 2 * kColonySize + 2, 40, 2);
    put(kColonyOffset + 2 * kColonySize + 0xC8, 0xFF85, 2);  // growth_race0 = -123
    put(kPlanetOffset + 4 * kPlanetSize + 8, 8, 1);
    text(kStarOffset + 7 * kStarSize, "Orion");
    put(kStarOffset + 7 * kStarSize + 15, 334, 2);
    put(kStarOffset + 7 * kStarSize + 0x4A + 8, 0xFFFF, 2);
    text(kPlayerOffset + 1, "Leader");
    put(kPlayerOffset + 0x32, 0x01020304, 4);
    text(kShipOffset + 3 * kShipSize, "Design 01");
    put(kShipOffset + 3 * kShipSize + 0x64, 5, 1);
    put(kShipOffset + 3 * kShipSize + 0x5D, 2, 1);  // built by empire 2
    put(kShipOffset + 3 * kShipSize + 0x63, 1, 1);  // captured by empire 1 (#267)

    const auto s = parse_save(b);
    REQUIRE(s.has_value());
    CHECK(s->header.stardate_x10 == 35001);
    CHECK(s->header.save_counter == 3);
    CHECK(s->header.rng_seed == 0x44332211);
    CHECK(s->header.description == "Ayla, Human, 1 colony");
    CHECK(s->colonies[2].owner == 1);
    CHECK(s->colonies[2].planet == 40);
    CHECK(s->colonies[2].growth_race[0] == -123);
    CHECK(s->planets[4].type == 8);
    CHECK(s->stars[7].name == "Orion");
    CHECK(s->stars[7].x == 334);
    CHECK(s->stars[7].orbit[4] == 0xFFFF);
    CHECK(s->players[0].leader == "Leader");
    CHECK(s->players[0].treasury_bc == 0x01020304);
    CHECK(s->ships[3].name == "Design 01");
    CHECK_FALSE(s->ships[3].used());
    CHECK(s->ships[3].owner == 1);
    const auto fields = describe(s->colonies[2]);
    CHECK(number(fields, "growth_race0") == -123);
    CHECK(number(fields, "planet") == 40);
}

TEST_CASE("save: edits are written, unnamed bytes stay", "[save]") {
    const Bytes in = test::synthetic_save_bytes();
    auto s = parse_save(in);
    REQUIRE(s.has_value());
    s->players[1].treasury_bc = 12345;
    s->players[1].leader = "Zed";
    s->header.rng_seed = 7;
    const auto out = serialize_save(*s);
    REQUIRE(out.has_value());
    CHECK(out->size() == in.size());
    std::size_t differing = 0;
    for (std::size_t i = 0; i < in.size(); ++i) {
        if ((*out)[i] != in[i]) {
            ++differing;
        }
    }
    CHECK(differing <= 4 + 21 + 4);  // treasury, the 20-byte leader field + NUL area, seed: nothing else
    const auto back = parse_save(*out);
    REQUIRE(back.has_value());
    CHECK(back->players[1].treasury_bc == 12345);
    CHECK(back->players[1].leader == "Zed");
    CHECK(back->header.rng_seed == 7);
    CHECK(back->players[0].raw == s->players[0].raw);
}

TEST_CASE("save: errors name the offset and the values", "[save]") {
    const Bytes in = test::synthetic_save_bytes();
    const auto shorter = parse_save(std::span(in).first(kTailOffset - 1), "short.gam");
    REQUIRE_FALSE(shorter.has_value());
    CHECK(shorter.error().code == SaveErrorCode::too_short);
    CHECK(shorter.error().message.find("short.gam") != std::string::npos);
    CHECK(shorter.error().message.find(std::to_string(kTailOffset - 1)) != std::string::npos);
    CHECK(parse_save(std::span(in).first(kTailOffset)).has_value());

    Bytes bad = in;
    bad[kPlayerCountOffset] = 9;
    bad[kPlayerCountOffset + 1] = 0;
    const auto count = parse_save(bad, "bad.gam");
    REQUIRE_FALSE(count.has_value());
    CHECK(count.error().code == SaveErrorCode::count_out_of_range);
    CHECK(count.error().offset == kPlayerCountOffset);
    CHECK(count.error().message.find("player count is 9") != std::string::npos);

    SaveFile broken;
    const auto ser = serialize_save(broken);
    REQUIRE_FALSE(ser.has_value());
    CHECK(ser.error().code == SaveErrorCode::bad_table_size);

    CHECK(read_save_file("does-not-exist.gam").error().code == SaveErrorCode::io);
}

TEST_CASE("save: file write and read round trip", "[save]") {
    const fs::path dir = test::unique_root("openmoo2-save-test");
    fs::create_directories(dir);
    const Bytes in = test::synthetic_save_bytes(5);
    const auto s = parse_save(in);
    REQUIRE(s.has_value());
    REQUIRE(write_save_file(dir / "SAVE1.GAM", *s).has_value());
    std::ifstream f(dir / "SAVE1.GAM", std::ios::binary);
    const Bytes back{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    CHECK(back == in);
    CHECK(read_save_file(dir / "SAVE1.GAM").has_value());
}

namespace {
// Exit code and output of one call of the tool.
struct Run {
    int code;
    std::string out;
    std::string err;
};
// Runs openmoo2-tool in this process.
Run run(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    std::ostringstream out;
    std::ostringstream err;
    const int code = cli::Tool{}.run(v, out, err);
    return {code, out.str(), err.str()};
}
}  // namespace

TEST_CASE("tool save: info and dump on a synthetic save", "[cli][save]") {
    const fs::path dir = test::unique_root("openmoo2-save-tool-test");
    fs::create_directories(dir);
    Bytes b = test::synthetic_save_bytes(3);
    b[kColonyOffset] = 0xFF;  // slot 0 free
    b[kColonyOffset + kColonySize] = 2;
    b[0x29] = 0xB9;
    b[0x2A] = 0x88;  // 35001
    b[0x2B] = 0;     // the date has 32 bits
    b[0x2C] = 0;
    std::ofstream(dir / "S.GAM", std::ios::binary)
        .write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    const std::string path = (dir / "S.GAM").generic_string();

    const Run info = run({"--json", "save", "info", path});
    CHECK(info.code == 0);
    CHECK(info.out.find("\"standard_size\": true") != std::string::npos);
    CHECK(info.out.find("\"stardate\": \"3500.1\"") != std::string::npos);
    CHECK(info.out.find("\"stars\": 36") != std::string::npos);
    CHECK(run({"save", "info", path}).out.find("stardate: 3500.1") != std::string::npos);

    const Run region = run({"--json", "save", "dump", path, "--region", "colony"});
    CHECK(region.code == 0);
    CHECK(region.out.find("\"colony\": [") != std::string::npos);
    CHECK(region.out.find("\"star\": [") == std::string::npos);
    CHECK(region.out.find("\"index\": 0,") == std::string::npos);  // free slot hidden without --all
    CHECK(run({"--json", "save", "dump", path, "--region", "colony", "--all"}).out.find("\"index\": 0,") !=
          std::string::npos);
    CHECK(run({"save", "dump", path, "--region", "nope"}).code == 2);
    CHECK(run({"save", "dump", path, "--bogus"}).code == 2);
    CHECK(run({"save", "info"}).code == 2);
    CHECK(run({"save", "info", (dir / "missing.gam").generic_string()}).code == 1);
    for (const auto* action : {"info", "dump"}) {
        CHECK(run({"save", action, "--help"}).out.find("Examples:") != std::string::npos);
    }
}

TEST_CASE("save: a save of the original is known by its first bytes (#574)", "[save]") {
    Bytes b = test::synthetic_save_bytes(3);
    b[0] = 0xE0;
    b[1] = b[2] = b[3] = 0;
    CHECK(is_original_save(b));
    CHECK(is_original_save(std::span{b}.first(kOriginalHeadSize)));
    CHECK_FALSE(is_original_save(std::span{b}.first(kOriginalHeadSize - 1)));
    CHECK_FALSE(is_original_save({}));
    CHECK_FALSE(is_original_save(Bytes(b.size(), 0)));
    b[2] = 1;  // another version
    CHECK_FALSE(is_original_save(b));
}
