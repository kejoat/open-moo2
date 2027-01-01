// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// "Epilepsy friendly" (#2641): the shields and burning webs of a battle with the original's own pictures, but flowing
// into each other instead of being switched, and with the light of each place evened out. Drawing only.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_beams.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// How soft: one set for the webs, one for the shields (and the fields that throw a beam back).
struct SoftWay {
    double ticks = 12;    // of the 60 a second that a picture takes to become the next one
    double even = 0.6;    // 0..1: how far each place keeps its mean light
    int blur = 4;         // pixels round a place whose light counts together
    double follow = 0.1;  // share of the way to what the battle shows, for each tick
    double fade = 6;      // ticks for each of a shield's last pictures, where its time allows
    double hue = 4;       // how much a mixed colour keeps its hue rather than its light
    double ebb = 0.3;     // as `follow`, while a shield goes
    double least = 33;    // ticks a shield is seen at the least: as long as one volley keeps it at 100 percent
};
struct SoftWays {
    SoftWay web{};
    SoftWay shield{};
};
// The two ways that were shown to the owner (#2641, Q171): `kSoftLively` is a third faster. The chosen one is this
// line:
inline constexpr SoftWays kSoftCalm{.web = {.follow = 0.12}, .shield = {}};
inline constexpr SoftWays kSoftLively{.web = {.ticks = 9, .follow = 0.15},
                                      .shield = {.ticks = 9, .follow = 0.2, .fade = 4}};
inline constexpr const SoftWays& kSoftChosen = kSoftCalm;

[[nodiscard]] bool soft_effects() noexcept;  // the switch is on
[[nodiscard]] const SoftWays& soft_ways() noexcept;
// Only for measurements and tests: another way than the chosen one.
void set_soft_ways(const SoftWays& ways) noexcept;

// Mixes several ways to draw a part of the surface, in linear light, and puts back the nearest colours of the palette.
class SoftMix {
public:
    SoftMix(Surface& surface, render::ClipRect area, const SoftWay& way);
    // `share` of what `draw` draws; `row`: it is one of the pictures whose light is evened out among each other.
    void add(double share, bool row, const std::function<void()>& draw);
    void finish();

private:
    struct Part {
        double share = 0;
        bool row = false;
        std::vector<std::uint8_t> pixels{};
    };
    [[nodiscard]] std::vector<std::uint8_t> read() const;
    void write(const std::vector<std::uint8_t>& pixels);
    Surface& surface_;
    render::ClipRect area_;
    SoftWay way_;
    std::vector<std::uint8_t> under_{};
    std::vector<Part> parts_{};
};

// The shares of a row of `count` pictures at this moment, one flowing into the next.
[[nodiscard]] std::vector<double> soft_row(double ticks, int count);
// How much of the web round the ship `slot` is there: it comes softly.
[[nodiscard]] double soft_presence(int slot);

// A picture that a battle shows for one moment, followed softly; the same thing has the same values here.
struct SoftThing {
    enum class Kind : std::uint8_t { shield, field, web };  // web: one that opens
    Kind kind = Kind::shield;
    int ship = -1;
    int entry = 0;
    int facing = 0;
    render::Point at{};  // on the whole map, pixels
    friend bool operator==(const SoftThing&, const SoftThing&) = default;
};
using SoftDraw = std::function<void(const SoftThing& thing, int frame, int diameter)>;
// What the battle shows of it at this moment.
struct SoftMoment {
    int frame = 0;
    int frames = 0;           // pictures it has
    bool under_fire = false;  // it is in the row 4, 5, 6
    int left = 0;             // pictures of the battle until it is over, this one included; 0: not known
    int diameter = 0;
    bool burning = false;  // a web that opens: round a ship that has one already
};
void soft_note(const SoftThing& thing, const SoftMoment& now);
// Draws what is there or still fades: the webs that open, or all others. `rest`: only what this picture has not drawn
// yet. `size`: of a picture.
void soft_draw(Surface& surface, const TacticalSetup& setup, bool webs, bool rest,
               const std::function<render::Size(const SoftThing& thing)>& size, const SoftDraw& draw);

// The shields and webs that still fade, over the ships (tactical_beam_draw.cpp, tactical_effects.cpp).
void draw_soft_shields(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, bool rest);
void draw_soft_webs(Surface& surface, const TacticalArt& map, const TacticalSetup& setup, bool rest);

}  // namespace openmoo2::ui
