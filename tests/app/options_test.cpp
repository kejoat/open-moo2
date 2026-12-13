#include "openmoo2/app/options.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>

#include "openmoo2/app/app.hpp"
#include "openmoo2/render/test_pattern.hpp"

using namespace openmoo2;
using namespace std::string_view_literals;

namespace {
app::ParseResult parse(std::initializer_list<std::string_view> args) {
    const std::vector<std::string_view> v(args);
    return app::parse_options(v);
}
}  // namespace

TEST_CASE("Modern is the default presentation, --classic selects Classic", "[app][options]") {
    CHECK(parse({}).options.presentation == app::Presentation::modern);
    CHECK(parse({"--classic"}).options.presentation == app::Presentation::classic);
}

TEST_CASE("options with values", "[app][options]") {
    const auto r = parse({"--headless", "--frames", "7", "--window", "800x600", "--log", "info,sim=trace"});
    REQUIRE(r.error.empty());
    CHECK(r.options.headless);
    CHECK(r.options.frames == 7);
    CHECK(r.options.window_size == render::Size{800, 600});
    CHECK(r.options.log_levels == "info,sim=trace");
}

TEST_CASE("invalid command lines name the argument and the value", "[app][options]") {
    CHECK(parse({"--frames", "x"}).error.find("'x'") != std::string::npos);
    CHECK(parse({"--frames"}).error.find("--frames") != std::string::npos);
    CHECK(parse({"--window", "10x"}).error.find("'10x'") != std::string::npos);
    CHECK(parse({"--nope"}).error.find("--nope") != std::string::npos);
}

TEST_CASE("scaling rules of the two presentations", "[app][scaling]") {
    // Classic: exactly 640x480 at the largest whole factor, centred.
    const auto classic = render::compute_presentation({1920, 1080}, app::scaling_for(app::Presentation::classic));
    CHECK(classic.logical == render::Size{640, 480});
    CHECK(classic.scale == 2);
    CHECK(classic.dest == render::Rect{320, 60, 1280, 960});
    CHECK_FALSE(classic.smooth);
    // Modern: the canvas follows the window at zoom floor(h / 540).
    const auto modern = render::compute_presentation({1920, 1080}, app::scaling_for(app::Presentation::modern));
    CHECK(modern.scale == 2);
    CHECK(modern.logical == render::Size{960, 540});
    // A window smaller than 640x480 never shrinks the canvas.
    CHECK(render::compute_presentation({400, 300}, app::scaling_for(app::Presentation::modern)).logical ==
          render::Size{640, 480});
}

TEST_CASE("scene: exact picture in Classic, centred picture with filled bars in Modern", "[app][scene]") {
    render::Framebuffer8 classic(render::kClassicSize);
    app::draw_scene(classic);
    CHECK(classic.at({0, 0}) == render::kPatternBorder);

    render::Framebuffer8 wide({960, 540});
    app::draw_scene(wide);
    CHECK(wide.at({0, 0}) == render::kPatternFiller);
    CHECK(wide.at({160, 30}) == render::kPatternBorder);  // top-left of the centred 640x480 picture
    CHECK(wide.at({959, 539}) == render::kPatternFiller);
    // The picture inside equals the Classic picture pixel for pixel.
    for (int y = 0; y < 480; y += 37) {
        for (int x = 0; x < 640; x += 29) {
            REQUIRE(wide.at({160 + x, 30 + y}) == classic.at({x, y}));
        }
    }
}
