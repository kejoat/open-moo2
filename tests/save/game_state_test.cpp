// Galaxy block after the ship table and the conversion to the simulation records (#61). Synthetic saves only.
#include "openmoo2/save/game_state.hpp"

#include <catch2/catch_test_macros.hpp>

#include "synthetic_save.hpp"

using namespace openmoo2;

namespace {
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
    CHECK(g->stardate_x10 == s.header.stardate_x10);
}

TEST_CASE("save: values the original could not draw are errors with the record and value", "[save][galaxy]") {
    save::Bytes bad_class = test::synthetic_galaxy_save_bytes();
    bad_class[save::kStarOffset + 3 * save::kStarSize + 0x16] = 9;
    auto g = save::to_game_state(parsed(bad_class), "bad.GAM");
    REQUIRE_FALSE(g);
    CHECK(g.error().message.find("star 3") != std::string::npos);
    CHECK(g.error().message.find("spectral class 9") != std::string::npos);

    save::Bytes bad_size = test::synthetic_galaxy_save_bytes();
    bad_size[save::kStarOffset + 0x13] = 3;
    CHECK_FALSE(save::to_game_state(parsed(bad_size), "bad.GAM"));

    save::Bytes bad_kind = test::synthetic_galaxy_save_bytes();
    bad_kind[0x31BF3] = 12;
    auto k = save::to_game_state(parsed(bad_kind), "bad.GAM");
    REQUIRE_FALSE(k);
    CHECK(k.error().message.find("kind 12") != std::string::npos);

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
