// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// "Epilepsy friendly" (#2641): shields and webs that flow. First of all that nothing of it is seen without the switch:
// then every dot is that of the one picture the battle shows, at any time. Made-up pictures, no game data.
#include "openmoo2/ui/soft_effects.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <numeric>
#include <vector>

#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;

namespace {

constexpr int kEntry = 0x59;  // of a field that throws a beam back
constexpr int kPictures = 10;
constexpr int kSide = 20;  // of a picture
constexpr std::uint8_t kSky = 1;
constexpr render::Point kAt{100, 80};

// Switches set for one test case; all off again afterwards.
struct Switches {
    explicit Switches(const AccessSettings& on) { ui::set_access_look(on); }
    Switches(const Switches&) = delete;
    Switches& operator=(const Switches&) = delete;
    Switches(Switches&&) = delete;
    Switches& operator=(Switches&&) = delete;
    ~Switches() { ui::set_access_look({}); }
};

// Greys from black to white at 1..64; the beams' own entries are not among them.
formats::Vga6Palette greys() {
    formats::Vga6Palette p{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        p[i + 1] = {v, v, v};
    }
    return p;
}

// What the glass makes of a class: picture `k` of the field is grey number 10 + 5 k.
std::uint8_t grey_of(int picture) {
    return static_cast<std::uint8_t>(10 + 5 * picture);
}

// The light of a place, for the eye: grey 46 of 63 is half of white.
double light_of(int colour) {
    return std::pow((colour - 1) / 63.0, 2.2);
}

// A battle's pictures with nothing but that field: each of them is a full square of one class.
ui::TacticalArt made_up_art() {
    auto beams = std::make_shared<ui::TacticalBeamArt>();
    for (int k = 0; k < kPictures; ++k) {
        auto s = std::make_shared<render::Sprite>();
        s->size = {kSide, kSide};
        s->coding = render::Sprite::Coding::raw;
        s->bytes.assign(std::size_t{kSide} * kSide, static_cast<std::uint8_t>(0xF0 + k));
        beams->pictures[kEntry].push_back(std::move(s));
        std::fill_n(beams->glass.map.begin() + std::ptrdiff_t{k} * 256, 256, grey_of(k));
    }
    ui::TacticalArt art;
    art.beams = std::move(beams);
    return art;
}

// Picture `frame` of the field; `left`: how long it still lasts. A negative one: the battle shows none.
ui::TacticalBeamFrame showing(int frame, bool under_fire, int left) {
    ui::TacticalBeamFrame out;
    if (frame >= 0) {
        ui::TacticalBeamOp op;
        op.kind = ui::TacticalBeamOp::Kind::field;
        op.at = kAt;
        op.entry = kEntry;
        op.frame = frame;
        op.under_fire = under_fire;
        op.left = left;
        op.diameter = kSide;
        out.ops.push_back(op);
    }
    return out;
}

ui::Surface drawn(const ui::TacticalArt& art, const ui::TacticalBeamFrame& frame) {
    ui::Surface s;
    s.set_palette(greys());
    s.fill(kSky);
    ui::draw_beam_frame(s, art, nullptr, {}, frame);
    return s;
}

// The pictures of a field that is hit `rows` times over: it comes, repeats its middle three, goes.
std::vector<int> volley(int rows) {
    std::vector<int> out{0, 1, 2, 3};
    for (int n = 0; n < rows; ++n) {
        out.insert(out.end(), {4, 5, 6});
    }
    out.insert(out.end(), {7, 8, 9});
    return out;
}

// Nothing of an earlier test case still fades.
void quiet() {
    for (int n = 0; n < 1000; ++n) {
        ui::tick_access_clock();
    }
}

}  // namespace

TEST_CASE("soft effects: without the switch every dot is the original's, at any time (#2641)", "[ui][access][soft]") {
    const ui::TacticalArt art = made_up_art();
    quiet();
    {  // a shield is in the middle of its flow when the player takes the switch away
        const Switches on({.epilepsy = true});
        for (int n = 0; n < 20; ++n) {
            ui::tick_access_clock();
            (void)drawn(art, showing(4 + n % 3, true, 20 - n));
        }
    }
    CHECK_FALSE(ui::soft_effects());
    for (int n = 0; n < 200; ++n) {
        for (int ticks = 0; ticks <= n % 4; ++ticks) {
            ui::tick_access_clock();
        }
        const int frame = n % (kPictures + 1) - 1;
        const ui::Surface s = drawn(art, showing(frame, frame >= 4 && frame <= 6, 1 + n % 7));
        bool right = true;
        for (std::int32_t y = 0; y < s.height(); ++y) {
            for (std::int32_t x = 0; x < s.width(); ++x) {
                const bool in = x >= kAt.x && x < kAt.x + kSide && y >= kAt.y && y < kAt.y + kSide;
                right = right && s.pixels().at({x, y}) == (in && frame >= 0 ? grey_of(frame) : kSky);
            }
        }
        CAPTURE(n, frame);
        CHECK(right);
    }
    // "Calm pictures" alone weakens flashes as ever, and also not by any clock.
    const Switches calm({.calm = true});
    CHECK_FALSE(ui::soft_effects());
    const ui::Surface before = drawn(art, showing(5, true, 3));
    quiet();
    CHECK(std::ranges::equal(drawn(art, showing(5, true, 9)).pixels().pixels(), before.pixels().pixels()));
}

TEST_CASE("soft effects: a shield flows, and is gone soon after the battle has finished with it (#2641)",
          "[ui][access][soft]") {
    const ui::TacticalArt art = made_up_art();
    const Switches on({.epilepsy = true});
    CHECK(ui::soft_effects());
    // The battle shows a picture for 3.3 ticks, at 200 percent for half of that.
    for (const double pace : {3.3, 1.65}) {
        for (const int rows : {1, 3}) {
            quiet();
            CAPTURE(pace, rows);
            const std::vector<int> frames = volley(rows);
            const auto whole = static_cast<int>(std::lround(pace * static_cast<double>(frames.size())));
            int before = kSky;
            double step = 0;
            double most = 0;
            int brightest = 0;
            int seen_until = 0;
            for (int n = 0; n < whole + 60; ++n) {
                ui::tick_access_clock();
                const auto k = static_cast<std::size_t>(n / pace);
                const bool there = k < frames.size();
                const int frame = there ? frames[k] : -1;
                const ui::Surface s =
                    drawn(art, showing(frame, frame >= 4 && frame <= 6, static_cast<int>(frames.size() - k)));
                const int now = s.pixels().at({kAt.x + kSide / 2, kAt.y + kSide / 2});
                step = std::max(step, std::abs(light_of(now) - light_of(before)));
                most = std::max(most, light_of(now));
                brightest = std::max(brightest, now);
                seen_until = now != kSky ? n + 1 : seen_until;
                before = now;
            }
            CHECK(brightest > 20);       // it is there
            CHECK(step <= 0.35 * most);  // in a tick; the original goes from nothing to its light at once
            // At 100 percent it ends with the original's; faster it is still seen as long as there.
            CHECK(seen_until <= std::max(whole, 33) + 12);
        }
    }
}

TEST_CASE("soft effects: pictures are mixed by their light, and what none of them touches stays (#2641)",
          "[ui][access][soft]") {
    ui::Surface s;
    s.set_palette(greys());
    s.fill(kSky);
    const render::Rect square{40, 40, 10, 10};
    ui::SoftWay way;
    way.even = 0;
    const auto paint = [&](std::uint8_t colour) {
        return [&s, square, colour] { s.pixels().fill_rect(square, colour); };
    };
    {
        ui::SoftMix mix(s, {30, 30, 60, 60}, way);
        mix.add(0.5, false, paint(64));
        mix.add(0.5, false, paint(kSky));
        mix.finish();
    }
    // Half of the light of white is grey 46 of 63, not 31: an equal number of white and black dots looks like that.
    CHECK(std::abs(int{s.pixels().at({45, 45})} - 47) <= 1);
    CHECK(s.pixels().at({35, 35}) == kSky);
    CHECK(s.pixels().at({52, 45}) == kSky);
    // A whole share of one picture is that picture.
    {
        ui::SoftMix mix(s, {30, 30, 60, 60}, way);
        mix.add(1, false, paint(33));
        mix.finish();
    }
    CHECK(s.pixels().at({45, 45}) == 33);
    // Beside the canvas there is nothing to mix.
    ui::SoftMix beside(s, {-50, -50, -10, -10}, way);
    beside.add(1, false, paint(64));
    beside.finish();
    CHECK(s.pixels().at({0, 0}) == kSky);

    // A row of pictures goes round without a jump.
    std::vector<double> last = ui::soft_row(12, 4);
    for (int n = 0; n < 200; ++n) {
        ui::tick_access_clock();
        const std::vector<double> now = ui::soft_row(12, 4);
        CHECK(std::abs(std::accumulate(now.begin(), now.end(), 0.0) - 1) < 1e-9);
        for (std::size_t k = 0; k < now.size(); ++k) {
            CHECK(std::abs(now[k] - last[k]) < 0.2);
        }
        last = now;
    }
}

TEST_CASE("soft effects: a new web on a ship that burns already leaves no veil over it (#2641)", "[ui][access][soft]") {
    const Switches on({.epilepsy = true});
    constexpr int kWhole = 14;  // the first whole ball of flames of twenty pictures
    for (const bool burning : {false, true}) {
        quiet();
        CAPTURE(burning);
        const ui::SoftThing web{.kind = ui::SoftThing::Kind::web, .entry = 1, .at = {50, 50}};
        std::vector<int> drawn_now;
        const auto show = [&] {
            ui::Surface s;
            s.set_palette(greys());
            s.fill(kSky);
            drawn_now.clear();
            ui::soft_draw(
                s, {}, true, false, [](const ui::SoftThing&) { return render::Size{kSide, kSide}; },
                [&](const ui::SoftThing& thing, int frame, int) {
                    CHECK(thing.at == web.at);
                    drawn_now.push_back(frame);
                    s.pixels().fill_rect({thing.at.x, thing.at.y, kSide, kSide}, 64);
                });
            return int{s.pixels().at({55, 55})};
        };
        int ball = 0;
        int end = 0;
        for (int frame = 0; frame < 20; ++frame) {
            for (int n = 0; n < 3; ++n) {
                ui::tick_access_clock();
                ui::soft_note(web, {.frame = frame, .frames = 20, .burning = burning});
                end = show();
                ball = std::max(ball, end);
                CHECK(
                    std::ranges::none_of(drawn_now, [](int k) { return k > kWhole; }));  // they have nothing in common
            }
        }
        CHECK(ball > 50);  // the ball that grows is seen in both
        CHECK((end > 50) == !burning);
        for (int n = 0; n < 60; ++n) {
            ui::tick_access_clock();
            end = show();
        }
        CHECK(end == kSky);
    }
}

TEST_CASE("soft effects: the plan of a volley says how long its shield lasts (#2641)", "[ui][tactical][soft]") {
    ui::TacticalVolley v;
    v.event.kind = sim::TacticalEvent::Kind::volley;
    v.event.ship = 2;
    v.event.target = 1;
    v.event.x2 = 300;
    v.event.y2 = 40;
    v.event.centre = v.event.centre2 = 20;
    for (int k = 0; k < 4; ++k) {
        v.event.shots.push_back({.weapon = 3, .count = 1, .absorbed = 20, .shield_hit = true});
    }
    v.from = {.size = 1, .hull = 1};
    v.to = {.size = 2, .hull = 2, .owner = 1};
    const auto frames = ui::plan_beams(v, nullptr);
    int shields = 0;
    int after = 0;  // what the picture behind this one says
    for (std::size_t k = frames.size(); k-- > 0;) {
        int left = 0;
        for (const ui::TacticalBeamOp& op : frames[k].ops) {
            if (op.kind == ui::TacticalBeamOp::Kind::shield) {
                left = op.left;
                ++shields;
                CHECK(left == after + 1);
            }
        }
        after = left;
    }
    CHECK(shields >= kPictures);
}
