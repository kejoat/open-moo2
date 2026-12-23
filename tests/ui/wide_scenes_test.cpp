// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The landing scene and the ground combat on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md),
// with pictures made here.
#include "openmoo2/ui/wide_scenes.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <vector>

#include "openmoo2/sim/ground.hpp"
#include "openmoo2/ui/ground_screen.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

constexpr std::array<std::int32_t, 6> kWidths{704, 854, 960, 1066, 1120, 1280};

// A one-colour picture, a made-up ground fight and its art.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), colour);
    return s;
}

// Ground from row 200 on; 0 = sky.
std::shared_ptr<const render::Sprite> ground() {
    auto s = std::make_shared<render::Sprite>(*block(640, 480, 0));
    for (std::int32_t y = 200; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            s->bytes[static_cast<std::size_t>(y * 640 + x)] = static_cast<std::uint8_t>(40 + (x * 7 + y * 3) % 90);
        }
    }
    return s;
}

// Records where the landing scene puts its prompt.
class Prompt final : public ui::Screen {
public:
    explicit Prompt(std::vector<render::Point>& clicks) : clicks_(clicks) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "prompt"; }
    ui::Transition handle(const ui::InputEvent& event) override {
        clicks_.push_back(event.pos);
        return ui::Transition::stay();
    }
    void draw(ui::Surface& surface) override {
        REQUIRE(surface.width() == 640);
        surface.pixels().put({100, 50}, 201);
    }

private:
    std::vector<render::Point>& clicks_;
};

// Input events for the screen under test.
ui::InputEvent click(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}

sim::InvasionResult fight(int attackers, int defenders, std::uint8_t rifle = 0) {
    sim::InvasionResult r;
    r.seed = 4711;
    r.screen_seed = 99;
    const sim::ground::Troop troop{};
    for (const auto& [b, count] : {std::pair{&r.attacker, attackers}, {&r.defender, defenders}}) {
        (*b)[0xC] = static_cast<std::uint8_t>(count);
        sim::ground::side_setup(*b, troop, &troop);
        (*b)[0x2D] = rifle;
    }
    return r;
}

constexpr std::uint8_t kAttacker = 210;
constexpr std::uint8_t kDefender = 220;

std::shared_ptr<const ui::GroundArt> ground_art() {
    auto art = std::make_shared<ui::GroundArt>();
    auto colony = std::make_shared<ui::ColonyScreenArt>();
    colony->backdrop = ground();
    art->colony = std::move(colony);
    art->frame = block(ui::kGroundBoxW, ui::kGroundBoxH, 230);
    for (std::size_t state = 0; state < 5; ++state) {
        art->units[0][1][state].assign(20, block(23, 27, kAttacker));
        art->units[1][1][state].assign(20, block(23, 27, kDefender));
    }
    art->explosion.assign(6, block(23, 23, 240));
    return art;
}

}  // namespace

TEST_CASE("wide scenes: the landing keeps its middle, the prompt its frame", "[ui][landing][wide]") {
    auto art = std::make_shared<ui::LandingArt>();
    art->backdrop = ground();
    auto lander = std::make_shared<render::Sprite>(*block(640, 480, 0));
    lander->bytes[300 * 640 + 250] = 200;
    art->landers.assign(73, lander);
    art->loop_frame = 72;

    ui::Surface narrow;
    ui::LandingScreen(art, {}, nullptr).draw(narrow);
    CHECK(narrow.pixels().at({250, 300}) == 200);
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        std::vector<render::Point> clicks;
        ui::LandingScreen screen(art, {}, [&] { return ui::Transition::push(std::make_unique<Prompt>(clicks)); });
        REQUIRE(screen.wide());
        screen.set_canvas_width(w);
        ui::Surface surface;
        surface.set_width(w);
        screen.draw(surface);
        const std::int32_t left = (w - 640) / 2;
        CHECK(surface.pixels().at({250 + left, 300}) == 200);
        bool same = true;  // what does not belong to a continued copy is the original's picture
        for (std::int32_t x = 200; x < 440; ++x) {
            same = same && surface.pixels().at({x + left, 470}) == narrow.pixels().at({x, 470});
        }
        CHECK(same);
        bool filled = true;  // the ground reaches both edges of the window
        for (std::int32_t x = 0; x < w; ++x) {
            filled = filled && surface.pixels().at({x, 470}) != 0;
        }
        CHECK(filled);

        screen.handle(click({10, 10}));  // the prompt opens
        REQUIRE(screen.overlay() != nullptr);
        screen.draw(surface);
        CHECK(surface.pixels().at({100 + left, 50}) == 201);
        screen.handle(click({320 + left, 235}));
        REQUIRE(clicks.size() == 1);
        CHECK(clicks[0] == render::Point{320, 235});
    }
}

TEST_CASE("wide scenes: both armies stand at the window's edges, the fight is the same", "[ui][ground][wide]") {
    const auto art = ground_art();
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto places = ui::ScenePlaces::for_width(w);
        CHECK(places.side_x(0) == 0);
        CHECK(places.side_x(1) == w - 640);
        ui::GroundScreen narrow(art, {}, {}, fight(14, 14), nullptr);
        ui::GroundScreen wide(art, {}, {}, fight(14, 14), nullptr);
        REQUIRE(wide.wide());
        wide.set_canvas_width(w);
        ui::Surface a;
        ui::Surface b;
        b.set_width(w);
        for (int tick = 0; tick < 300; ++tick) {
            narrow.tick();
            wide.tick();
            if (tick % 10 != 0) {
                continue;
            }
            CAPTURE(tick);
            REQUIRE(narrow.model().generator() == wide.model().generator());
            REQUIRE(narrow.model().block(0) == wide.model().block(0));
            narrow.draw(a);
            wide.draw(b);
            bool same = true;
            for (std::int32_t y = 340; y < 480; ++y) {
                for (std::int32_t x = 0; x < 300; ++x) {
                    const auto is = [&](ui::Surface& s, std::int32_t at, std::uint8_t colour) {
                        return s.pixels().at({at, y}) == colour;
                    };
                    same = same && is(a, x, kAttacker) == is(b, x, kAttacker) &&
                           is(a, 639 - x, kDefender) == is(b, w - 1 - x, kDefender);
                }
            }
            CHECK(same);  // no rifle, so no beam covers a soldier
        }
        // the boxes stand above their armies
        CHECK(b.pixels().at({ui::kGroundBoxX[0] + 5, 60}) == 230);
        CHECK(b.pixels().at({ui::kGroundBoxX[1] + 5 + w - 640, 60}) == 230);
        CHECK(b.pixels().at({w / 2, 60}) != 230);
        const ui::ScreenHelp help = wide.help();
        CHECK(help.record_at({100, 100}) == narrow.help().record_at({100, 100}));
        CHECK(help.record_at({w - 100, 100}) == narrow.help().record_at({540, 100}));
        CHECK(help.record_at({w - 1, 300}) == narrow.help().record_at({639, 300}));
        CHECK(help.record_at({w / 2, 100}) == narrow.help().record_at({320, 100}));
    }
}

TEST_CASE("wide scenes: a shot takes as many passes over a longer way", "[ui][ground][wide]") {
    const ui::GroundShot narrow{.muzzle = {80, 400}, .aim = {600, 420}, .passes = 3, .rifle = 0x49, .seed = 5};
    ui::GroundShot wide = narrow;
    wide.aim.x += 640;
    CHECK(ui::ground_beam(narrow).from.x == 80 + 520 / 5 * 3);
    CHECK(ui::ground_beam(wide).from.x == 80 + 1160 / 5 * 3);
    wide.passes = 5;
    CHECK(ui::ground_beam(wide).to == wide.aim);
    // pixels beyond column 639 are drawn only on a wider picture
    wide.passes = 4;
    CHECK(ui::ground_beam_pixels(ui::ground_beam(wide)).empty());
    const auto pixels = ui::ground_beam_pixels(ui::ground_beam(wide), 1280);
    REQUIRE_FALSE(pixels.empty());
    CHECK(pixels.front().at.x > 900);
    // the original draws no level beam; on a wider picture the shot must not blink
    const ui::GroundBeam level{.from = {100, 400}, .to = {170, 400}, .rifle = 0x49, .seed = 5};
    CHECK(ui::ground_beam_pixels(level).empty());
    CHECK(ui::ground_beam_pixels(level, 854).size() == 71);
}

TEST_CASE("wide scenes: the beams reach from one army to the other", "[ui][ground][wide]") {
    const auto art = ground_art();
    ui::GroundModel model(fight(14, 14, 0x49), {});
    const auto places = ui::ScenePlaces::for_width(1280);
    ui::Surface surface;
    surface.set_width(1280);
    std::int32_t least = 1280;
    std::int32_t most = 0;
    for (int pass = 0; pass < 200 && !model.fight_over(); ++pass) {
        model.pass();
        surface.fill(0);
        ui::draw_ground_troops(surface, *art, model, places);
        for (std::int32_t y = 340; y < 480; ++y) {
            for (std::int32_t x = 0; x < 1280; ++x) {
                if (const int c = surface.pixels().at({x, y}); c >= 0xB7 && c <= 0xC2) {
                    least = std::min(least, x);
                    most = std::max(most, x);
                }
            }
        }
    }
    CHECK(least < 260);
    CHECK(most > 1020);
}

TEST_CASE("width change: the landing and the ground fight", "[ui][wide]") {
    auto art = std::make_shared<ui::LandingArt>();
    art->backdrop = ground();
    art->landers.assign(73, block(640, 480, 0));
    art->loop_frame = 72;
    test::check_width_change([&] { return std::make_unique<ui::LandingScreen>(art, ui::LandingTexts{}, nullptr); });
    const auto troops = ground_art();
    test::check_width_change([&] {
        return std::make_unique<ui::GroundScreen>(troops, ui::GroundTexts{},
                                                  std::array<std::vector<ui::GroundLine>, 2>{}, fight(14, 14), nullptr);
    });
}
