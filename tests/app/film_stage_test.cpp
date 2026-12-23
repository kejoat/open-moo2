// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Which runs show films as large as the window (#520), and the picture made for the window.
#include "../../src/app/src/film_stage.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "openmoo2/app/app.hpp"

using namespace openmoo2;

TEST_CASE("film: fills the window in the Remake only, and the player can switch it off", "[app][video][film]") {
    const auto fit = [](const app::Options& o, const ComfortSettings& stored) {
        return app::video_fit(o, effective_comfort_settings(stored, o.presentation == app::Presentation::classic));
    };
    const ComfortSettings fresh = default_comfort_settings();
    ComfortSettings off = fresh;
    off.video_letterbox = false;
    app::Options remake;
    CHECK(fit(remake, fresh) == ui::VideoFit::letterbox);
    CHECK(fit(remake, off) == ui::VideoFit::native);
    CHECK(fit(remake, parse_comfort_settings("video_letterbox = false\n").settings) == ui::VideoFit::native);
    CHECK(fit(remake, parse_comfort_settings("music_volume = 40\n").settings) == ui::VideoFit::letterbox);
    remake.video_letterbox = true;  // the command line
    CHECK(fit(remake, off) == ui::VideoFit::letterbox);
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    CHECK(fit(classic, fresh) == ui::VideoFit::native);
    CHECK_FALSE(effective_comfort_settings(fresh, true).video_letterbox);
}

TEST_CASE("film: made once for every picture and window size", "[app][video][film]") {
    formats::Palette palette{};
    palette.colors[7] = {200, 100, 50};
    const std::vector<std::uint8_t> pixels(std::size_t{48} * 16, 7);
    ui::FilmFrame film{.size = {48, 16}, .pixels = pixels, .palette = &palette, .number = 5};
    app::FilmStage stage;
    const auto first = stage.compose(film, {1920, 1080});
    REQUIRE(first.picture != nullptr);
    CHECK(first.fresh);
    CHECK(first.place == render::Rect{0, 220, 1920, 640});
    CHECK(first.picture->size == render::Size{192, 64});
    CHECK(first.picture->bytes[0] == 200);
    CHECK(first.picture->bytes[2] == 50);
    CHECK_FALSE(stage.compose(film, {1920, 1080}).fresh);
    // The window changes: another place, a new picture only when the factor is another one.
    CHECK_FALSE(stage.compose(film, {1000, 1000}).fresh);
    const auto small = stage.compose(film, {96, 96});
    CHECK(small.fresh);
    CHECK(small.place == render::Rect{0, 32, 96, 32});
    CHECK(small.picture->size == render::Size{96, 32});
    film.number = 6;
    CHECK(stage.compose(film, {96, 96}).fresh);
    stage.forget();
    CHECK(stage.compose(film, {96, 96}).fresh);
    // Black: no picture, and the next one is new.
    CHECK(stage.compose({}, {96, 96}).picture == nullptr);
    CHECK(stage.compose(film, {96, 96}).fresh);
    // A frame with too few pixels is never read.
    film.pixels = film.pixels.first(10);
    CHECK(stage.compose(film, {96, 96}).picture == nullptr);
}
