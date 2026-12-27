// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Galaxy block after the ship table and the conversion to the simulation records (#61). Synthetic saves only.
#include "openmoo2/save/game_state.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "openmoo2/core/log.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {
// Parses the image as a save.
save::SaveFile parsed(const save::Bytes& bytes) {
    auto s = save::parse_save(bytes, "test.GAM");
    REQUIRE(s);
    return *s;
}
}  // namespace

TEST_CASE("save: the galaxy block names the map and nebula fields", "[save][galaxy]") {
    const save::SaveFile s = parsed(test::synthetic_galaxy_save_bytes());
    auto b = save::read_galaxy_block(s, "test.GAM");
    REQUIRE(b);
    CHECK(b->whole_galaxy_scale == 15);
    CHECK(b->zoom_cap == 1);
    CHECK(b->galaxy_width == 759);
    CHECK(b->galaxy_height == 600);
    CHECK(b->nebula_count == 1);
    CHECK(b->nebulae[0].x == 99);
    CHECK(b->nebulae[0].y == 132);
    CHECK(b->nebulae[0].kind == 6);
    CHECK(b->view_scale == 10);
    CHECK(b->view_x == 264);
    CHECK(b->view_y == 199);
}

TEST_CASE("save: a loaded game shows the whole galaxy, whatever the map showed when it was saved (#1150)",
          "[save][galaxy]") {
    save::SaveFile s = parsed(test::synthetic_galaxy_save_bytes());
    const save::SaveFile before = s;
    save::show_whole_galaxy(s);
    const auto b = save::read_galaxy_block(s, "test.GAM");
    REQUIRE(b);
    CHECK(b->view_scale == b->whole_galaxy_scale);
    CHECK(b->view_x == 0);
    CHECK(b->view_y == 0);
    // Nothing but the six bytes of the view.
    REQUIRE(s.tail.size() == before.tail.size());
    for (std::size_t i = 0; i < s.tail.size(); ++i) {
        const std::size_t at = i + save::kTailOffset;
        if (at < save::kViewScaleOffset || at >= save::kGalaxyBlockEnd) {
            CHECK(s.tail[i] == before.tail[i]);
        }
    }
    // A file that ends before the view stays as it is.
    s.tail.resize(4);
    const auto cut = s.tail;
    save::show_whole_galaxy(s);
    CHECK(s.tail == cut);
}

TEST_CASE("save: the file keeps the width of the fleet panel shown last (#1758)", "[save][galaxy]") {
    save::SaveFile s;
    CHECK_FALSE(save::fleet_panel_width(s));  // a file that ends before
    save::set_fleet_panel_width(s, 198);
    CHECK(s.tail.empty());
    s.tail.assign(0x100, 0);
    CHECK_FALSE(save::fleet_panel_width(s));  // no width of a panel
    for (const std::uint16_t width : {std::uint16_t{198}, std::uint16_t{200}, std::uint16_t{217}}) {
        save::set_fleet_panel_width(s, width);
        CHECK(save::fleet_panel_width(s) == width);
        CHECK(s.tail[0x31B8A - save::kTailOffset] == width);
    }
    save::set_fleet_panel_width(s, 199);
    CHECK_FALSE(save::fleet_panel_width(s));
}

TEST_CASE("save: to_game_state copies stars and nebulae in table order", "[save][galaxy]") {
    const save::SaveFile s = parsed(test::synthetic_galaxy_save_bytes());
    auto g = save::to_game_state(s, "test.GAM");
    REQUIRE(g);
    REQUIRE(g->galaxy.stars.size() == 36);
    CHECK(g->galaxy.stars[0].name == "A");
    CHECK(g->galaxy.stars[1].x == 160);
    CHECK(g->galaxy.stars[6].y == 125);
    CHECK(g->galaxy.stars[2].size == 2);
    CHECK(g->galaxy.stars[6].spectral == sim::StarClass::black_hole);
    CHECK(g->galaxy.width == 759);
    REQUIRE(g->galaxy.nebulae.size() == 1);
    CHECK(g->galaxy.nebulae[0].kind == 6);
    CHECK(g->stardate_x10 == save::full_stardate(s));  // all 32 bits of the date (#1464)
}

TEST_CASE("save: values the original could not draw are errors with the record and value", "[save][galaxy]") {
    save::Bytes bad_class = test::synthetic_galaxy_save_bytes();
    bad_class[save::kStarOffset + 3 * save::kStarSize + 0x16] = 9;
    auto g = save::to_game_state(parsed(bad_class), "bad.GAM");
    REQUIRE_FALSE(g);
    CHECK(g.error().message.find("star 3") != std::string::npos);
    CHECK(g.error().message.find("spectral class value 9") != std::string::npos);

    save::Bytes bad_size = test::synthetic_galaxy_save_bytes();
    bad_size[save::kStarOffset + 0x13] = 3;
    CHECK_FALSE(save::to_game_state(parsed(bad_size), "bad.GAM"));

    save::Bytes bad_kind = test::synthetic_galaxy_save_bytes();
    bad_kind[0x31BF3] = 12;
    auto k = save::to_game_state(parsed(bad_kind), "bad.GAM");
    REQUIRE_FALSE(k);
    CHECK(k.error().message.find("kind value 12") != std::string::npos);

    save::Bytes many = test::synthetic_galaxy_save_bytes();
    many[0x31C03] = 5;
    auto m = save::read_galaxy_block(parsed(many), "bad.GAM");
    REQUIRE_FALSE(m);
    CHECK(m.error().code == save::SaveErrorCode::count_out_of_range);
}

TEST_CASE("save: a file that ends before the galaxy block is too short", "[save][galaxy]") {
    save::Bytes b = test::synthetic_galaxy_save_bytes();
    b.resize(save::kGalaxyBlockEnd - 1);
    auto r = save::read_galaxy_block(parsed(b), "short.GAM");
    REQUIRE_FALSE(r);
    CHECK(r.error().code == save::SaveErrorCode::too_short);
    CHECK(r.error().message.find("short.GAM") != std::string::npos);
}

namespace {
// The error with which the save is refused.
std::string error_of(const save::Bytes& bytes) {
    auto g = save::to_game_state(parsed(bytes), "bad.GAM");
    REQUIRE_FALSE(g);
    return g.error().message;
}
// Writes a little-endian value into the save image.
void put16(save::Bytes& b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFF);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}
// True when the log holds that text.
bool logged(std::string_view needle) {
    for (const std::string& line : log::recent_lines()) {
        if (line.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}
}  // namespace

TEST_CASE("save: corrupted map fields are refused with offset and value", "[save][galaxy][sanity]") {
    save::Bytes scale = test::synthetic_galaxy_save_bytes();
    put16(scale, save::kWholeGalaxyScaleOffset, 7);
    const std::string e1 = error_of(scale);
    CHECK(e1.find("bad.GAM") != std::string::npos);
    CHECK(e1.find("0x31BE4") != std::string::npos);
    CHECK(e1.find("value 7") != std::string::npos);

    save::Bytes zoom = test::synthetic_galaxy_save_bytes();
    put16(zoom, save::kZoomCapOffset, 0xFFFF);
    CHECK(error_of(zoom).find("value -1 outside 0..3") != std::string::npos);

    save::Bytes width = test::synthetic_galaxy_save_bytes();
    put16(width, save::kGalaxyWidthOffset, 0xFFFF);
    CHECK(error_of(width).find("value 65535 outside 1..1518") != std::string::npos);
    save::Bytes height = test::synthetic_galaxy_save_bytes();
    put16(height, save::kGalaxyHeightOffset, 0);
    CHECK(error_of(height).find("galaxy height value 0 outside 1..1200") != std::string::npos);

    save::Bytes star = test::synthetic_galaxy_save_bytes();
    put16(star, save::kStarOffset + 5 * save::kStarSize + 15, 0xFFFF);
    const std::string e2 = error_of(star);
    CHECK(e2.find("star 5") != std::string::npos);
    CHECK(e2.find("outside the 759x600 galaxy") != std::string::npos);

    save::Bytes player = test::synthetic_galaxy_save_bytes();
    put16(player, save::kCurrentPlayerOffset, 0xFFFF);
    CHECK(error_of(player).find("current player value 65535 outside 0..4") != std::string::npos);

    save::Bytes kind = test::synthetic_galaxy_save_bytes();
    kind[save::kNebulaOffset + 4] = 0xFF;
    CHECK(error_of(kind).find("value 255 outside 0..11") != std::string::npos);
}

TEST_CASE("save: eight 0xFF bytes anywhere never crash and either load or name a value", "[save][galaxy][sanity]") {
    const save::Bytes base = test::synthetic_galaxy_save_bytes();
    for (std::size_t at = 0; at + 8 <= base.size(); at += 1021) {
        save::Bytes b = base;
        for (std::size_t i = 0; i < 8; ++i) {
            b[at + i] = 0xFF;
        }
        auto s = save::parse_save(b, "ff.GAM");
        if (!s) {
            continue;  // a table count is out of range: refused by the parser
        }
        auto g = save::to_game_state(*s, "ff.GAM");
        if (!g) {
            CHECK(g.error().message.find("ff.GAM") != std::string::npos);
            CHECK(g.error().message.find("offset 0x") != std::string::npos);
        }
    }
}

TEST_CASE("save: damaged links the map does not read only warn", "[save][galaxy][sanity]") {
    save::Bytes b = test::synthetic_galaxy_save_bytes();
    put16(b, save::kStarOffset + 2 * save::kStarSize + 0x4A,
          4000);  // star 2, first orbit slot: planet 4000 of 90 (planet_count)
    auto g = save::to_game_state(parsed(b), "warn.GAM");
    REQUIRE(g);
    CHECK(logged("warn.GAM"));
    CHECK(logged("point past the planet table"));
}

TEST_CASE("save: apply_game_state after to_game_state changes no byte", "[save][galaxy]") {
    const save::Bytes in = test::synthetic_galaxy_save_bytes();
    save::SaveFile s = parsed(in);
    const auto g = save::to_game_state(s, "test.GAM");
    REQUIRE(g);
    REQUIRE_FALSE(save::apply_game_state(s, *g, "test.GAM").has_value());
    const auto out = save::serialize_save(s);
    REQUIRE(out);
    CHECK(*out == in);
}

TEST_CASE("save: apply_game_state writes all 32 bits of the date (#1639)", "[save][galaxy]") {
    save::SaveFile s = parsed(test::synthetic_galaxy_save_bytes());
    save::set_full_stardate(s, 65535);
    auto g = save::to_game_state(s, "test.GAM");
    REQUIRE(g);
    g->stardate_x10 = 65536;
    REQUIRE_FALSE(save::apply_game_state(s, *g, "test.GAM").has_value());
    CHECK(save::full_stardate(s) == 65536);
}

TEST_CASE("save: apply_game_state writes the simulation records into the file layout", "[save][galaxy]") {
    const save::Bytes in = test::synthetic_galaxy_save_bytes();
    save::SaveFile s = parsed(in);
    auto g = save::to_game_state(s, "test.GAM");
    REQUIRE(g);
    g->stardate_x10 = 35042;
    g->current_player = 2;
    g->galaxy.stars[5].name = "Renamed";
    g->galaxy.stars[5].x = 700;
    g->galaxy.stars[5].spectral = sim::StarClass::red;
    g->galaxy.stars[5].explored_by = 0x05;
    g->galaxy.nebulae.push_back({.x = 300, .y = 200, .kind = 11});
    g->empires[1].colour = 6;
    g->empires[1].known = 0x06;
    REQUIRE_FALSE(save::apply_game_state(s, *g, "test.GAM").has_value());
    CHECK(s.header.stardate_x10 == 35042);
    CHECK(s.stars[5].name == "Renamed");
    CHECK(s.stars[5].x == 700);
    CHECK(s.stars[5].color == 4);
    CHECK(s.stars[5].raw[save::kStarExploredOffset] == 0x05);
    CHECK(s.players[1].raw[save::kPlayerColourOffset] == 6);
    CHECK((s.players[1].raw[save::kPlayerKnownOffset + 1] != 0));
    CHECK((s.players[1].raw[save::kPlayerKnownOffset + 2] != 0));
    CHECK((s.players[1].raw[save::kPlayerKnownOffset + 0] == 0));
    const auto bytes = save::serialize_save(s);
    REQUIRE(bytes);
    const auto back = save::to_game_state(parsed(*bytes), "test.GAM");
    REQUIRE(back);
    CHECK(back->current_player == 2);
    CHECK(back->galaxy.stars[5].name == "Renamed");
    CHECK(back->galaxy.stars[5].spectral == sim::StarClass::red);
    REQUIRE(back->galaxy.nebulae.size() == 2);
    CHECK(back->galaxy.nebulae[1].kind == 11);
    CHECK(back->galaxy.nebulae[1].x == 300);
    CHECK(back->empires[1].known == 0x06);
}

TEST_CASE("save: a star name that fills its field goes back as it was (found by fuzz_links, #1045)", "[save][galaxy]") {
    save::Bytes in = test::synthetic_galaxy_save_bytes();
    const std::size_t star = save::kStarOffset + 3 * save::kStarSize;
    std::fill_n(in.begin() + static_cast<std::ptrdiff_t>(star), 15, std::uint8_t{'x'});
    save::SaveFile s = parsed(in);
    CHECK(s.stars[3].name.size() == 15);
    const auto g = save::to_game_state(s, "test.GAM");
    REQUIRE(g);
    CHECK_FALSE(save::apply_game_state(s, *g, "test.GAM").has_value());
    CHECK(*save::serialize_save(s) == in);
}

TEST_CASE("save: apply_game_state names the record and value that does not fit, and changes nothing",
          "[save][galaxy]") {
    const save::Bytes in = test::synthetic_galaxy_save_bytes();
    save::SaveFile s = parsed(in);
    auto g = save::to_game_state(s, "test.GAM");
    REQUIRE(g);
    auto bad_name = *g;
    bad_name.galaxy.stars[3].name = "A star name that is too long";
    auto e = save::apply_game_state(s, bad_name, "t.GAM");
    REQUIRE(e.has_value());
    CHECK(e->code == save::SaveErrorCode::value_out_of_range);
    CHECK(e->message.find("star 3") != std::string::npos);
    CHECK(e->message.find("at most 14") != std::string::npos);
    auto too_many = *g;
    too_many.galaxy.nebulae.resize(5);
    CHECK(save::apply_game_state(s, too_many).has_value());
    auto empires = *g;
    empires.empires.resize(9);
    CHECK(save::apply_game_state(s, empires).has_value());
    CHECK(*save::serialize_save(s) == in);
}
