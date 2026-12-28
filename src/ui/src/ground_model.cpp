// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/ground_model.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

using Kind = audio::EffectOrder::Kind;

constexpr std::array<std::int32_t, 2> kFieldEdge{242, 391};  // the attackers stay left of it, the defenders right
constexpr std::int32_t kFieldBottom = 480;
constexpr std::int32_t kFarthestY = 360;   // the troops appear 1..85 rows below it
constexpr std::int32_t kMiddleFrom = 310;  // nobody walks on inside the middle strip
constexpr std::int32_t kMiddleTo = 330;
// The original's limits: explosions on the screen and the picture's size.
constexpr std::size_t kMaxExplosions = 100;
constexpr std::int32_t kExplosionFrames = 6;
constexpr std::int32_t kPictureWidth = 640;  // of the original
constexpr std::int32_t kPictureBottom = 479;

// The look and sound of the beam of each rifle technology.
struct Rifle {
    std::uint8_t tech;
    audio::Effect sound;
    std::int32_t length;
    // the beam's colours: first index, how many, chance (percent) and strength of the flicker, limits
    std::int32_t base, count, chance, strength, low, high;
    bool dashed;
    std::int32_t dash_from;
    bool bright_tip;
};
constexpr std::array<Rifle, 5> kRifles{{
    {0x49, audio::Effect::rifle_9, 70, 0xB7, 0xB, 40, 4, 0xBA, 0xBD, false, 0, false},
    {0x65, audio::Effect::rifle_1, 100, 0xEC, 4, 10, 1, 0xEC, 0xEF, true, 0, false},
    {0x80, audio::Effect::rifle_19, 20, 0xEC, 4, 40, 2, 0xEC, 0xEF, true, 1, true},
    {0x8A, audio::Effect::rifle_13, 70, 0xEC, 4, 70, 2, 0xEC, 0xEF, false, 0, true},
    {0x91, audio::Effect::rifle_12, 1, 0x5F, 0xB, 10, 2, 0x60, 0x68, false, 0, true},
}};

// None for a side without a rifle: the original then uses whatever its stack holds as colours and sound, so here such
// a side fires without a beam.
const Rifle* rifle_of(std::uint8_t tech) noexcept {
    for (const Rifle& r : kRifles) {
        if (r.tech == tech) {
            return &r;
        }
    }
    return nullptr;
}

// Muzzle and aim point by side, class and the armour picture in use.
// Where the beam leaves the firing unit and where it ends at its target, inside the unit's picture.
render::Point muzzle(const GroundUnit& u, bool alt_armour) noexcept {
    if (u.cls != 0 || u.side == 0) {
        return {16, 19};
    }
    return alt_armour ? render::Point{9, 13} : render::Point{10, 20};
}

render::Point aim_point(const GroundUnit& t, bool alt_armour) noexcept {
    if (t.side == 0) {
        return {14, 18};
    }
    if (t.cls != 0) {
        return {10, 18};
    }
    if (alt_armour) {
        return {15, 14};
    }
    return t.state == UnitState::hit ? render::Point{14, 23} : render::Point{22, 26};
}

// The original's walk along a line: `distance` steps of the longer axis from `from` towards `to`, found by halving.
render::Point along(render::Point from, render::Point to, std::int32_t distance) noexcept {
    const std::int32_t dx = to.x - from.x;
    const std::int32_t dy = to.y - from.y;
    if (distance < 1) {
        return from;
    }
    if (std::max(std::abs(dx), std::abs(dy)) <= distance) {
        return to;
    }
    if (dx == 0) {
        return {from.x, from.y + (dy > 0 ? distance : -distance)};
    }
    if (dy == 0) {
        return {from.x + (dx > 0 ? distance : -distance), from.y};
    }
    render::Point high{dx, dy};
    render::Point low{0, 0};
    render::Point p{dx >> 1, dy >> 1};          // rounded down, as the original's shift does
    for (int guard = 0; guard < 64; ++guard) {  // the original has no limit; the bounds meet long before
        const std::int32_t at = std::max(std::abs(p.x), std::abs(p.y));
        if (at == distance) {
            break;
        }
        const render::Point last = p;
        if (at > distance) {
            p = {p.x - (p.x - low.x) / 2, p.y - (p.y - low.y) / 2};
            high = last;
        } else {
            p = {p.x + (high.x - p.x) / 2, p.y + (high.y - p.y) / 2};
            low = last;
        }
    }
    return {from.x + p.x, from.y + p.y};
}

// The colour indices along the beam, from its upper end to its lower one.
std::vector<std::uint8_t> beam_colours(const GroundBeam& beam, const Rifle& r) {
    sim::Rng rng(beam.seed);
    const std::int32_t length = std::max(std::abs(beam.to.x - beam.from.x), std::abs(beam.to.y - beam.from.y)) + 1;
    const std::int32_t step = r.count * 0x10000 / length;
    const bool down = beam.to.y >= beam.from.y;
    std::int32_t level = 0x7D00 / length;
    std::int32_t flicker = 0;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(length) + 2);
    const auto at = [&](std::int32_t i) -> std::uint8_t& { return out[static_cast<std::size_t>(i)]; };
    for (std::int32_t i = 0; i <= length; ++i) {
        at(down ? i + 1 : length - i + 1) = static_cast<std::uint8_t>(r.base + level / 0x10000 + flicker);
        level += step;
        flicker = 0;
        if (static_cast<std::int32_t>(rng.rnd(100)) < r.chance) {
            flicker = static_cast<std::int32_t>(rng.rnd(static_cast<std::uint32_t>(2 * r.strength + 1))) - r.strength;
        }
    }
    const auto first_colour = static_cast<std::uint8_t>(r.base);
    const auto last_colour = static_cast<std::uint8_t>(r.base + r.count - 1);
    at(0) = down ? first_colour : last_colour;
    at(length) = down ? last_colour : first_colour;
    if (r.dashed) {
        for (std::int32_t i = r.dash_from; i < length + 2; i += 8) {
            at(i) = static_cast<std::uint8_t>(at(i) + 3);
        }
    }
    for (std::uint8_t& c : out) {
        c = static_cast<std::uint8_t>(std::clamp<std::int32_t>(c, r.low, r.high));
    }
    if (r.bright_tip && (!down || length > 5)) {
        for (std::int32_t k = 0; k <= 5; ++k) {
            const std::int32_t i = down ? length - k - 1 : k + 1;
            if (std::cmp_less(i, out.size())) {
                at(i) = static_cast<std::uint8_t>(at(i) + 3);
            }
        }
    }
    for (std::uint8_t& c : out) {
        c = static_cast<std::uint8_t>(std::min<std::int32_t>(c, r.base + r.count));
    }
    return out;
}

// The original's clipping of a line against the picture: first the columns, then the rows, with truncating divisions.
// Leaves the upper end in `a`.
bool clip(render::Point& a, render::Point& b, std::int32_t right) noexcept {
    if (a.x > b.x) {
        std::swap(a, b);
    }
    if (b.x < 0 || a.x > right) {
        return false;
    }
    std::int32_t dx = b.x - a.x;
    std::int32_t dy = b.y - a.y;
    if (a.x < 0) {
        a.y += -a.x * dy / dx;
        a.x = 0;
    }
    if (b.x > right) {
        b.y = a.y + (right - a.x) * dy / dx;
        b.x = right;
    }
    if (a.y > b.y) {
        std::swap(a, b);
    }
    if (b.y < 0 || a.y > kPictureBottom) {
        return false;
    }
    dx = b.x - a.x;
    dy = b.y - a.y;
    if (a.y < 0) {
        a.x += -a.y * dx / dy;
        a.y = 0;
    }
    if (b.y > kPictureBottom) {
        b.x = a.x + (kPictureBottom - a.y) * dx / dy;
        b.y = kPictureBottom;
    }
    return true;
}

}  // namespace

// Size and frame count by side, state and class.
GroundAnim ground_anim(int side, UnitState state, int cls, bool alt_armour) noexcept {
    // frames by state: dying, standing, firing, walking, hit
    constexpr std::array<std::int32_t, 5> kAttacker{17, 1, 12, 11, 16};
    constexpr std::array<std::int32_t, 5> kInfantry{17, 1, 12, 11, 18};
    constexpr std::array<std::int32_t, 5> kArmour{16, 1, 14, 4, 15};
    constexpr std::array<std::int32_t, 5> kAltArmour{18, 1, 7, 12, 13};
    if (state == UnitState::none) {
        return {23, 23, kExplosionFrames};  // a free record stands for the explosion picture
    }
    const auto k = static_cast<std::size_t>(state) - 1;
    if (side == 1 && cls == 0) {
        return {37, 33, (alt_armour ? kAltArmour : kArmour)[k]};
    }
    return {23, 27, (side == 0 ? kAttacker : kInfantry)[k]};
}

// The part of the shot's line that is lit after its passes.
GroundBeam ground_beam(const GroundShot& shot) {
    const Rifle* rifle = rifle_of(shot.rifle);
    const std::int32_t distance = std::max(std::abs(shot.aim.x - shot.muzzle.x), std::abs(shot.aim.y - shot.muzzle.y));
    const std::int32_t travelled = distance / 5 * shot.passes;
    return {.from = along(shot.muzzle, shot.aim, std::clamp(travelled, 0, distance)),
            .to = along(shot.muzzle, shot.aim, std::min(travelled + (rifle != nullptr ? rifle->length : 0), distance)),
            .rifle = shot.rifle,
            .seed = shot.seed};
}

// The beam's pixels, drawn as the original walks the line.
std::vector<BeamPixel> ground_beam_pixels(const GroundBeam& beam, std::int32_t width) {
    std::vector<BeamPixel> out;
    const Rifle* rifle = rifle_of(beam.rifle);
    // The original draws no level or upright beam. Over a longer way a part of a shot is level more often: there it is
    // drawn, or the shot would blink.
    const bool level = beam.from.y == beam.to.y && width <= kPictureWidth;
    if (rifle == nullptr || beam.from.x == beam.to.x || level) {
        return out;
    }
    const std::vector<std::uint8_t> colours = beam_colours(beam, *rifle);
    render::Point a = beam.from;
    render::Point b = beam.to;
    if (!clip(a, b, width - 1)) {
        return out;
    }
    // A line in runs of equal rows (or columns); the first and the last run are about half as long as the others.
    const std::int32_t dx = std::abs(b.x - a.x);
    const std::int32_t dy = b.y - a.y;
    const std::int32_t side_step = b.x < a.x ? -1 : 1;
    const bool flat = dx >= dy;
    const std::int32_t major = flat ? dx : dy;
    const std::int32_t minor = flat ? dy : dx;
    render::Point p = a;
    const auto run = [&](std::int32_t pixels) {
        for (std::int32_t i = 0; i < pixels; ++i) {
            out.push_back({p, colours[std::min(out.size(), colours.size() - 1)]});
            if (flat) {
                p.x += side_step;
            } else {
                ++p.y;
            }
        }
        if (flat) {
            ++p.y;
        } else {
            p.x += side_step;
        }
    };
    if (minor == 0) {
        run(major + 1);
        return out;
    }
    const std::int32_t whole = major / minor;
    const bool odd = whole % 2 != 0;
    const std::int32_t up = major % minor * 2;
    const std::int32_t end_run = whole / 2 + 1;
    std::int32_t error = major % minor - 2 * minor + (odd ? minor : 0);
    run(up == 0 && !odd ? end_run - 1 : end_run);
    for (std::int32_t i = 0; i < minor - 1; ++i) {
        error += up;
        if (error > 0) {
            error -= 2 * minor;
            run(whole + 1);
        } else {
            run(whole);
        }
    }
    run(end_run);
    return out;
}

// Places both sides, draws one pass for the first picture, then starts the replay's own generator.
GroundModel::GroundModel(const sim::InvasionResult& replay, const Setup& setup)
    : setup_(setup),
      rng_(replay.screen_seed),
      blocks_{replay.attacker, replay.defender},
      shown_(blocks_),
      counter_(setup.counter) {
    place_first(0);
    place_first(1);
    pass();
    rng_.set_seed(replay.seed);
}

// The first class with more soldiers than pictures; a soldier still dying counts as shown.
int GroundModel::next_class(int side) const noexcept {
    const auto s = static_cast<std::size_t>(side);
    for (int cls = 0; cls < 4; ++cls) {
        int shown = 0;
        for (const GroundUnit& u : units_[s]) {
            shown += u.cls == cls && u.state != UnitState::none ? 1 : 0;
        }
        if (shown < sim::ground::word(blocks_[s], 0xA + 2 * cls)) {
            return cls;
        }
    }
    return kGroundNoClass;
}

// Free unit records of a side.
int GroundModel::free_slots(int side) const noexcept {
    int n = 0;
    for (const GroundUnit& u : units_[static_cast<std::size_t>(side)]) {
        n += u.state == UnitState::none ? 1 : 0;
    }
    return n;
}

// The callers make sure that there is one.
GroundUnit& GroundModel::free_unit(int side) noexcept {
    Units& units = of(side);
    std::size_t i = 0;
    while (i + 1 < units.size() && units[i].state != UnitState::none) {
        ++i;
    }
    return units[i];
}

// The first soldiers along their side's edge.
void GroundModel::place_first(int side) {
    constexpr std::array<std::int32_t, 2> kX{50, 590};
    constexpr std::int32_t kLowest = 430;
    for (int made = 0; made < kGroundStartUnits; ++made) {
        const int cls = next_class(side);
        if (cls == kGroundNoClass && made > 0) {
            break;
        }
        GroundUnit& u = free_unit(side);
        u.cls = static_cast<std::int8_t>(cls);
        u.x = kX[static_cast<std::size_t>(side)];
        if (cls == kGroundNoClass) {
            break;
        }
        u.state = UnitState::standing;
        u.x += draw(50) - 20;
        u.y = draw(85) + kFarthestY < kLowest ? draw(85) + kFarthestY : kLowest;  // two draws, as in the original
        u.side = static_cast<std::uint8_t>(side);
        u.dy = draw(3) - 2;
        u.frame = 0;
    }
    sort(side);
}

// Up to ten more come in from outside while soldiers have no picture yet.
void GroundModel::reinforce(int side) {
    constexpr std::array<std::int32_t, 2> kX{-10, 640};
    for (int n = std::min(free_slots(side), 10); n > 0; --n) {
        GroundUnit& u = free_unit(side);
        const int cls = next_class(side);
        u.cls = static_cast<std::int8_t>(cls);
        u.x = kX[static_cast<std::size_t>(side)];
        if (cls == kGroundNoClass) {
            continue;
        }
        u.state = UnitState::standing;
        // The original measures the picture with the record's old side: for armour in a slot never used before that is
        // a picture that does not exist; here it is the armour's own height.
        const std::int32_t height = cls == 0 ? ground_anim(1, u.state, 0, setup_.alt_armour).h : anim(u).h;
        const std::int32_t lowest = kFieldBottom - height;
        u.y = draw(85) + kFarthestY < lowest ? draw(85) + kFarthestY : lowest;
        u.side = static_cast<std::uint8_t>(side);
        u.dy = draw(3) - 2;
        u.frame = 0;
        u.target = -1;
    }
}

// By the bottom row of the pictures: the nearest troops are drawn last. Targets stay with the slots.
void GroundModel::sort(int side) {
    Units& units = of(side);
    for (std::size_t round = 0; round < kGroundSlots; ++round) {
        for (std::size_t i = 0; i + 1 < kGroundSlots; ++i) {
            if (units[i].y + anim(units[i]).h > units[i + 1].y + anim(units[i + 1]).h) {
                std::swap(units[i], units[i + 1]);
            }
        }
    }
}

// Units of a class that has no soldiers left fall.
void GroundModel::beaten_classes_die() {
    for (std::size_t side = 0; side < 2; ++side) {
        const int front = blocks_[side][0x16];
        for (GroundUnit& u : units_[side]) {
            if (u.state > UnitState::dying && u.cls < front) {
                u.state = UnitState::dying;
                u.frame = 0;
                u.targeted = false;
            }
        }
    }
}

// Fades the engine sound of a walking unit.
void GroundModel::stop_walk_sound(GroundUnit& u) {
    if (u.walk_sound) {
        sounds_.push_back({audio::Effect::engine_start, Kind::fade});
        u.walk_sound = false;
    }
}

// The last round's loss falls on the first unit of the class whose turn comes, its hit on a random one.
void GroundModel::take_hits(GroundUnit& u, std::size_t slot) {
    sim::ground::Block& block = blocks_[u.side];
    std::uint8_t& hit_class = block[0x18];
    std::uint8_t& lost_class = block[0x19];
    const auto cls = static_cast<std::uint8_t>(u.cls);
    if (lost_class == cls && u.state != UnitState::dying) {
        u.state = UnitState::dying;
        u.frame = 0;
        u.targeted = false;
        lost_class = 0xFF;
        hit_class = 0xFF;
        redraw_ = true;
        return;
    }
    if (hit_class != cls || u.state == UnitState::dying || u.state == UnitState::hit) {
        return;
    }
    const Units& own = units_[u.side];
    std::uint32_t candidates = 0;
    for (std::size_t i = slot; i < kGroundSlots; ++i) {
        candidates += own[i].state > UnitState::dying && own[i].cls == u.cls ? 1U : 0U;
    }
    if (draw(candidates) == 1) {
        u.state = UnitState::hit;
        u.frame = 0;
        u.targeted = false;
        hit_class = 0xFF;
    }
}

// A target among the enemy's hit or dying units; without one, or by chance, the unit walks or waits.
void GroundModel::choose_target(GroundUnit& u, std::size_t slot) {
    const Units& others = of(1 - u.side);
    for (std::size_t i = 0; i < kGroundSlots; ++i) {
        const GroundUnit& t = others[i];
        if ((t.state == UnitState::hit || t.state == UnitState::dying) && !t.targeted) {
            u.target = static_cast<std::int32_t>(i);
            break;
        }
    }
    bool fires = u.target >= 0;
    if (fires) {
        const Units& own = units_[u.side];
        std::uint32_t alike = 0;
        for (std::size_t i = slot; i < kGroundSlots; ++i) {
            alike += own[i].state == u.state && own[i].cls == u.cls ? 1U : 0U;
        }
        fires = draw(alike) > 2;
    }
    if (!fires) {
        u.target = -1;
        if (draw(2) == 1) {
            u.state = UnitState::walking;  // the frame stays: it begins in the middle of the step
        } else {
            u.state = UnitState::standing;
            u.frame = 0;
        }
    }
    u.beam = 0;
    u.beam_sound.reset();
}

// The beam of a firing unit for this picture.
void GroundModel::add_beam(const GroundUnit& u) {
    const std::uint8_t tech = blocks_[u.side][0x2D];
    if (rifle_of(tech) == nullptr) {
        return;
    }
    const GroundUnit& t = of(1 - u.side)[static_cast<std::size_t>(u.target)];
    const render::Point m = muzzle(u, setup_.alt_armour);
    const render::Point aim = aim_point(t, setup_.alt_armour);
    GroundDraw d;
    d.kind = GroundDraw::Kind::beam;
    d.side = u.side;
    d.shot = {.muzzle = {u.x + m.x, u.y + m.y},
              .aim = {t.x + aim.x, t.y + aim.y},
              .passes = u.beam,
              .rifle = tech,
              .seed = rng_.seed()};
    picture_.push_back(d);
}

// One pass of a shot: the rifle sounds, after five passes the hit, after ten the rifle fades.
void GroundModel::shot_sounds(GroundUnit& u) {
    const GroundUnit& t = of(1 - u.side)[static_cast<std::size_t>(u.target)];
    if (u.beam == 5) {
        const bool armour_lost = t.cls == 0 && t.state == UnitState::dying;
        const render::Point aim = aim_point(t, setup_.alt_armour);
        sounds_.push_back({.effect = armour_lost ? audio::Effect::explosion_large : audio::Effect::ground_hit,
                           .spot = audio::EffectSpot{t.x + aim.x, t.y + aim.y, t.side}});
    }
    if (const Rifle* rifle = rifle_of(blocks_[u.side][0x2D]); u.beam == 0 && rifle != nullptr) {
        u.beam_sound = rifle->sound;
        const render::Point m = muzzle(u, setup_.alt_armour);
        sounds_.push_back({.effect = rifle->sound, .spot = audio::EffectSpot{u.x + m.x, u.y + m.y, u.side}});
    }
    if (u.beam == 10 && u.beam_sound) {
        sounds_.push_back({*u.beam_sound, Kind::fade});
    }
    if (++u.beam > 11) {
        u.target = -1;
    }
}

// Turns the walk at the bottom and at the landscape's edge; stops a unit that reached its end.
void GroundModel::keep_on_field(GroundUnit& u) {
    const GroundAnim a = anim(u);
    const std::int32_t ahead = u.side == 0 ? 1 : -1;
    const std::int32_t y = a.frames * u.dy / 5 + u.y + a.h;
    const std::int32_t x = u.x + a.w + (u.state == UnitState::walking && u.cls == 0 ? 40 * ahead : 0);
    if (y >= kFieldBottom) {
        u.dy = -1;
        return;
    }
    if (y > setup_.horizon) {
        const std::int32_t edge = kFieldEdge[u.side];
        if (u.state == UnitState::walking && (u.side == 0 ? x >= edge : x <= edge)) {
            u.state = UnitState::standing;
            stop_walk_sound(u);
            u.dy = draw(3) - 2;
        }
        return;
    }
    // Above the horizon the troops may go on as long as they are in front of the landscape's edge, a line that rises
    // towards the side of the picture.
    struct Edge {
        render::Point a, b, inside;
    };
    constexpr std::array<Edge, 2> kEdges{{{{10, 361}, {225, 461}, {0, 479}}, {{406, 461}, {629, 364}, {630, 479}}}};
    const Edge& e = kEdges[u.side];
    const auto where = [&e](render::Point p) {
        return (e.b.x - e.a.x) * (p.y - e.a.y) - (e.b.y - e.a.y) * (p.x - e.a.x);
    };
    const std::int32_t at = where({x, y});
    if (at == 0 || (at > 0) != (where(e.inside) > 0)) {
        u.dy = 1;
    }
}

// What a unit does when its pictures are through.
void GroundModel::next_action(GroundUnit& u) {
    u.frame = 0;
    switch (u.state) {
        case UnitState::none:
            break;
        case UnitState::dying:
            u.state = UnitState::none;
            stop_walk_sound(u);
            redraw_ = true;
            break;
        case UnitState::standing:
            u.state = fight_over() ? UnitState::walking : UnitState::firing;
            break;
        case UnitState::firing:
            if (fight_over()) {
                u.state = UnitState::standing;
                break;
            }
            switch (draw(4)) {
                case 2:
                    u.x += draw(3) - 2;
                    break;
                case 4:
                    u.state = UnitState::walking;
                    u.dy = draw(3) - 2;
                    break;
                default:
                    u.state = UnitState::walking;
                    break;
            }
            break;
        case UnitState::walking:
            stop_walk_sound(u);
            if (!fight_over() && draw(2) == 1) {
                u.state = UnitState::firing;
            } else if (draw(2) == 1) {
                u.state = UnitState::standing;
            }
            break;
        case UnitState::hit:
            u.state = UnitState::standing;
            break;
    }
    keep_on_field(u);
    if (u.state == UnitState::walking && u.cls == 0 && !u.walk_sound) {
        const GroundAnim a = anim(u);
        sounds_.push_back(
            {.effect = audio::Effect::engine_start, .spot = audio::EffectSpot{u.x + a.w / 2, u.y + a.h / 2, u.side}});
        u.walk_sound = true;
    }
}

// The step for the next pass. The defender's other armour pictures slow the walk of both sides down to every second
// frame; without them all troops move a column in every pass.
void GroundModel::step(GroundUnit& u) const noexcept {
    if (u.state != UnitState::walking) {
        return;
    }
    if (u.x < kMiddleFrom || u.x > kMiddleTo) {
        const bool slow_step = u.frame % 2 == 0 && (u.cls >= 1 || u.frame > 1);
        if (!setup_.alt_armour || slow_step) {
            u.x += u.side == 0 ? 1 : -1;
        }
    }
    const bool armour_step = u.cls == 0 && !setup_.alt_armour && u.frame % 3 == 2;
    if (armour_step || u.frame == 0 || u.frame == 6) {
        u.y += u.dy;
    }
}

// One unit's pass: hits, shot, picture, next frame and step.
void GroundModel::unit_turn(int side, std::size_t slot) {
    GroundUnit& u = of(side)[slot];
    if (u.state == UnitState::none) {
        return;
    }
    take_hits(u, slot);
    if (u.state == UnitState::firing || u.target >= 0) {
        if (u.frame == 0 && u.state == UnitState::firing && u.beam >= 10) {
            u.target = -1;
        }
        if (u.target < 0) {
            choose_target(u, slot);
        }
        if (u.target >= 0) {
            GroundUnit& t = of(1 - side)[static_cast<std::size_t>(u.target)];
            if (t.cls != kGroundNoClass) {
                t.targeted = true;
                add_beam(u);
            }
        }
    }
    // The picture of this pass; a record that goes on to its next action shows the old one's first frame.
    GroundDraw d;
    d.side = u.side;
    d.cls = u.cls;
    d.state = u.state;
    if (u.frame < anim(u).frames - 1 && u.state != UnitState::standing) {
        if (counter_ % 2 == 0) {
            ++u.frame;
        }
        if (u.target >= 0) {
            shot_sounds(u);
        }
    } else {
        next_action(u);
    }
    if (u.state == UnitState::none) {
        return;
    }
    d.at = {u.x, u.y};
    d.frame = u.frame;
    picture_.push_back(d);
    step(u);
}

// Every soldier who falls gets a shooter: the enemy who is earliest in a shot without a target, else one who stands,
// else one who walks. With none left an explosion shows why he fell.
void GroundModel::pair_the_dying() {
    for (int side = 0; side < 2; ++side) {
        Units& own = of(side);
        std::size_t slot = 0;
        while (slot < kGroundSlots && !(own[slot].state == UnitState::dying && !own[slot].targeted)) {
            ++slot;
        }
        if (slot == kGroundSlots) {
            continue;
        }
        GroundUnit& fallen = own[slot];
        GroundUnit* shooter = nullptr;
        for (const UnitState state : {UnitState::firing, UnitState::standing, UnitState::walking}) {
            std::int32_t frame = 100;
            for (GroundUnit& u : of(1 - side)) {
                if (u.state == state && u.frame <= frame && (state != UnitState::firing || u.target < 0)) {
                    shooter = &u;
                    frame = u.frame;
                }
            }
            if (shooter != nullptr) {
                break;
            }
        }
        if (shooter == nullptr) {
            if (explosions_.size() < kMaxExplosions) {
                explosions_.push_back({{fallen.x + 15, fallen.y + 15}, 0, fallen.side});
            }
            continue;
        }
        shooter->state = UnitState::firing;
        shooter->frame = 0;
        shooter->target = static_cast<std::int32_t>(slot);
        fallen.targeted = true;
    }
}

// Each explosion's next frame.
void GroundModel::explosions() {
    for (std::size_t i = 0; i < explosions_.size(); ++i) {
        Explosion& e = explosions_[i];
        GroundDraw d;
        d.kind = GroundDraw::Kind::explosion;
        d.side = e.side;
        d.at = e.at;
        d.frame = e.frame;
        picture_.push_back(d);
        if (++e.frame >= kExplosionFrames) {
            // The one moving up into this place is left out of this pass, as in the original.
            explosions_.erase(explosions_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}

// One picture: every unit of both sides, pairing, reinforcement and explosions; the generator is put back.
void GroundModel::draw_pass() {
    picture_.clear();
    sounds_.clear();
    if (redraw_) {
        shown_ = blocks_;
        redraw_ = false;
    }
    if (fight_over() && !end_title_) {
        end_title_ = true;
        redraw_ = true;
    }
    const std::uint32_t before = rng_.seed();
    beaten_classes_die();
    for (int side = 0; side < 2; ++side) {
        for (std::size_t slot = 0; slot < kGroundSlots; ++slot) {
            unit_turn(side, slot);
        }
        pair_the_dying();
        reinforce(side);
        sort(side);
    }
    explosions();
    rng_.set_seed(before);
}

// One timer tick: draw, then fight a round every sixth pass, or all of them when fast.
void GroundModel::pass() {
    draw_pass();
    do {
        // a 16-bit counter that wraps after half an hour
        counter_ = static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint16_t>(counter_) + 1U));
        if (!started_) {
            started_ = true;
        } else if (!fight_over() && (fast_ || counter_ % kGroundPassesPerRound == 0)) {
            sim::ground::fight_round(rng_, blocks_[0], blocks_[1]);
            ++rounds_;
            OPENMOO2_LOG_TRACE("ui", "ground combat screen: round {} shown", rounds_);
        }
    } while (fast_ && !fight_over());
}

}  // namespace openmoo2::ui
