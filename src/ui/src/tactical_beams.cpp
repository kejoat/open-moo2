// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The plan of a volley: which beam is where in which frame (docs/re/tactical-animations.md "Beams").
#include "openmoo2/ui/tactical_beams.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <optional>
#include <utility>

#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "tactical_bolts.hpp"

namespace openmoo2::ui {
namespace {

using render::Point;
using Op = TacticalBeamOp;

// Entries of BEAMS.LBX.
constexpr int kEntryBurst = 0x01;         // [set][slot][direction]: the flash at the muzzle
constexpr int kEntryExplosion = 0x41;     // [slot]
constexpr int kEntryShield = 0x43;        // [size 0..3][rotation 0..4]
constexpr int kEntryBall = 0x58;          // at the head of some beams
constexpr int kEntryField = 0x59;         // as kEntryShield: the field that throws a beam back
constexpr int kEntryPierced = 0x6D;       // as kEntryShield, a shot got through
constexpr int kEntryEnveloped = 0x81;     // [size]: the whole ship is covered
constexpr int kEntryPlanetShield = 0x85;  // [size 4..7][rotation]

constexpr std::array<int, 8> kShieldDiameter{25, 46, 63, 76, 117, 155, 193, 215};

constexpr std::array<int, 4> kFieldDiameter{29, 52, 71, 86};

// Limits of the plan.
constexpr std::size_t kSlots = 2;  // beams on the screen at a time
constexpr int kEntries = 16;       // of a volley's list
constexpr int kNone = -1;          // a slot without an entry
constexpr int kWaits = -2;         // a slot that waits for the other one: the next entry is thrown back
constexpr int kStarts = 9;         // frames a beam has before the next one starts beside it
constexpr int kNumberStay = 9;     // frames of a damage number
constexpr int kPoints = 5;         // most fire points of a weapon
constexpr std::size_t kMostFrames = 3000;

// Weapon modification bits.
constexpr int kModThree = 0x80;     // three pulses one after the other
constexpr int kModStrong = 0x10;    // heavy mount
constexpr int kModEnvelop = 0x100;  // surrounds the target
constexpr int kModThin = 0x20;

// `owner` is no owner code here: at most 7 for every empire, 8 for any other side, however many empires play.
bool of_an_empire(const TacticalBeamShip& ship) noexcept {
    return ship.owner < 8;  // not an empire's number, see above
}

// How a weapon's beam looks.
struct Look {
    audio::Effect sound = audio::Effect::beam_5;
    int burst = 0;       // set of muzzle flashes
    bool three = false;  // three phases of the beam are drawn in every frame
    std::optional<BeamMix> mix{};
    // Beams without mixed colours:
    int palette = 0;
    int chance = 0;
    int jitter = 0;
    int speed = 0;
    int length = 0;
    bool wide = false;
    bool ball = false;
};

// The look of a beam by weapon number and modifications; none for a weapon that draws no beam.
std::optional<Look> look_of(int weapon, int mods) {
    using E = audio::Effect;
    const auto look = [](E sound, const BeamMix& mix, int burst = 0) {
        Look l;
        l.sound = sound;
        l.burst = burst;
        l.three = burst != 0;
        l.mix = mix;
        return l;
    };
    Look l;
    switch (weapon) {
        case 1:
            l = look(E::rifle_12, {{89, 107, 195}, {218, 252, 255}, 1, 1, 1, 4, 20, 0}, 1);
            break;
        case 2:
            l = look(E::beam_15, {{89, 103, 108}, {178, 200, 200}, 1, 1, 1, 6, 20, 0}, 1);
            break;
        case 3:
            l = look(E::rifle_1, {{200, 20, 32}, {255, 80, 10}, 1, 0, 2, 200, 50, 0});
            break;
        case 4:
            l = look(E::beam_23, {{94, 112, 205}, {186, 221, 255}, 0, 0, 2, 200, 50, 0});
            break;
        case 5:
            l = look(E::rifle_9, (mods & kModEnvelop) != 0 ? BeamMix{{210, 70, 0}, {255, 162, 0}, 1, 1, 3, 100, 25, 1}
                                                           : BeamMix{{210, 70, 0}, {255, 162, 0}, 1, 1, 2, 120, 30, 0});
            break;
        case 6:
            l = look(E::beam_14, {{148, 155, 73}, {254, 254, 148}, 2, 1, 2, 200, 50, 0});
            break;
        case 7:
            l = look(E::beam_11, {{68, 152, 143}, {147, 255, 255}, 2, 3, 3, 200, 50, 0});
            break;
        case 8:
            l = look(E::beam_22, {{146, 83, 186}, {255, 184, 255}, 1, 1, 2, 200, 50, 0});
            break;
        case 9:
        case 41:
            l = look(E::rifle_19, {{169, 43, 0}, {255, 166, 96}, 1, 0, 2, 200, 50, 0});
            break;
        case 10:
            l = look(E::beam_2, {{107, 162, 22}, {242, 255, 53}, 1, 1, 1, 40, 30, 0});
            break;
        case 11:
        case 42:
            l = look(E::beam_21, {{201, 83, 196}, {255, 184, 255}, 1, 3, 3, 200, 50, 0});
            break;
        case 12:
            l = look(E::rifle_13, {{210, 83, 0}, {255, 255, 82}, 2, 1, 3, 100, 30, 1});
            break;
        case 27:
        case 40:
        case 43:
            l.sound = E::beam_5;
            l.three = true;
            l.palette = 5;
            l.chance = 30;
            l.jitter = 5;
            l.speed = 40;
            l.length = 20;
            l.ball = true;
            break;
        case 46:
            l.sound = E::beam_18;
            l.palette = 6;
            l.chance = 10;
            l.jitter = 3;
            l.speed = 50;
            l.length = 40;
            l.wide = true;
            break;
        default:
            return std::nullopt;
    }
    if (l.mix && (mods & kModStrong) != 0) {
        l.mix->style = l.mix->strong_style;
    }
    if (!l.mix && (mods & kModThree) != 0) {
        l.speed *= 2;
        l.length /= 2;
    }
    return l;
}

// Distance on the longer axis, and the game's angle from one point to another.
int range_of(Point a, Point b) {
    return std::max(std::abs(b.x - a.x), std::abs(b.y - a.y));
}

int angle_of(Point to, Point from) {
    return sim::TacticalBattle::angle(sim::s16(to.x - from.x), sim::s16(from.y - to.y));
}

// The point `step` pixels (of the longer axis) from `at` on the way to `to`: a bisection, so the shorter axis follows
// the halvings and not the exact line.
Point towards(Point at, Point to, int step) {
    if (step <= 0) {
        return at;
    }
    Point high{to.x - at.x, to.y - at.y};
    if (step >= std::max(std::abs(high.x), std::abs(high.y))) {
        return to;
    }
    if (high.x == 0) {
        return {at.x, high.y < 1 ? at.y - step : at.y + step};
    }
    if (high.y == 0) {
        return {high.x < 1 ? at.x - step : at.x + step, at.y};
    }
    Point low{};
    Point mid{high.x >> 1, high.y >> 1};
    constexpr int kMost = 64;  // the bisection ends long before
    for (int k = 0; k < kMost; ++k) {
        const int n = std::max(std::abs(mid.x), std::abs(mid.y));
        if (n == step) {
            break;
        }
        const Point m = mid;
        if (step < n) {
            mid = {m.x - (m.x - low.x) / 2, m.y - (m.y - low.y) / 2};
            high = m;
        } else {
            mid = {m.x + (high.x - m.x) / 2, m.y + (high.y - m.y) / 2};
            low = m;
        }
    }
    return {at.x + mid.x, at.y + mid.y};
}

// A fire point turned with the ship (screen drawing only, so floating point is fine here).
Point rotated(Point p, int degrees) {
    const double a = degrees * std::numbers::pi / 180.0;
    constexpr double kOne = 65536.0;
    const auto s = static_cast<std::int64_t>(std::llround(kOne * std::sin(a)));
    const auto c = static_cast<std::int64_t>(std::llround(kOne * std::cos(a)));
    const auto part = [](std::int64_t v) {
        constexpr std::int64_t kHalf = 0x8000;
        return static_cast<std::int32_t>(v < 0 ? -((kHalf - v) >> 16) : (v + kHalf) >> 16);
    };
    return {part(p.x * c - p.y * s), part(p.x * s + p.y * c)};
}

}  // namespace

bool at_the_target(audio::Effect effect) noexcept {
    return effect == audio::Effect::beam_hit_shield || effect == audio::Effect::beam_back_at_shield ||
           effect == audio::Effect::beam_hit_hull || effect == audio::Effect::ground_hit;
}

namespace {

// Plans the frames of one volley: two slots of beams side by side, with shield, field and numbers.
class Plan {
public:
    Plan(const TacticalVolley& v, const TacticalBeamArt* art)
        : v_(v), e_(v.event), art_(art), rng_(v.seed), balls_(v.balls) {
        from_ = {e_.x - v.view_x + e_.centre, e_.y - v.view_y + e_.centre};
        to_ = {e_.x2 - v.view_x + e_.centre2, e_.y2 - v.view_y + e_.centre2};
        spread_range_ = range_of({e_.x, e_.y}, {e_.x2, e_.y2});
        field_picture_ = v.field_pictures;
        palettes_.fill(-1);
        for (const sim::TacticalShot& shot : e_.shots) {
            if (shots_.size() < kEntries) {
                shots_.push_back(shot);
            }
        }
    }

    std::vector<TacticalBeamFrame> run();
    // The one shot of the volley, thrown back while the pictures of `outer` go on.
    std::vector<TacticalBeamFrame> run_thrown_back(Plan& outer);
    std::vector<TacticalBeamFrame> run_stack_hit();
    std::vector<TacticalBeamFrame> run_fighters(const std::vector<Point>& units);

private:
    struct Slot {
        int entry = kNone;
        int frame = 0;
        int repeat = 0;
        Point spread{};
        bool hit = false;     // the head is at the target
        bool firing = false;  // the muzzle flashes
        std::array<bool, kPoints> sounding{};
    };
    struct Number {
        Point at{};
        int damage = 0;
        int absorbed = 0;
        bool right = false;
        int frame = 0;
    };
    using Order = audio::EffectOrder;

    int rnd(int n) { return static_cast<int>(rng_.rnd(static_cast<std::uint32_t>(n))); }
    [[nodiscard]] bool has(int entry) const { return entry >= 0 && entry < static_cast<int>(shots_.size()); }
    [[nodiscard]] sim::TacticalShot& shot(int entry) { return shots_.at(static_cast<std::size_t>(entry)); }
    [[nodiscard]] int diameter() const {
        return kShieldDiameter.at(static_cast<std::size_t>(std::clamp(v_.to.size, 0, 7)));
    }
    // Where the shield ends a beam: the original looks at the hull class, also for the planet (0xa6eae, 0xa96d2).
    [[nodiscard]] int edge() const {
        return v_.to.edge < 0 ? diameter() : kShieldDiameter.at(static_cast<std::size_t>(std::clamp(v_.to.edge, 0, 7)));
    }
    // Where the shots come from as the target sees it, 0..15.
    [[nodiscard]] int way() const { return way_ ? *way_ : angle_of(from_, to_) / 22 % 16; }

    void play(audio::Effect effect, Order::Kind kind = Order::Kind::play, int pitch = 0) {
        Order order{.effect = effect, .kind = kind, .pitch = pitch};
        if (thrown_back_ && kind == Order::Kind::play) {  // here from_ and to_ are those of the way back
            const Point at = at_the_target(effect) ? to_ : from_;
            order.spot = audio::EffectSpot{at.x + v_.view_x, at.y + v_.view_y};
        }
        now_.effects.push_back(order);
    }
    void picture(Op::Kind kind, int entry, int frame, Point at) {
        Op op;
        op.kind = kind;
        op.entry = entry;
        op.frame = frame;
        op.at = at;
        now_.ops.push_back(std::move(op));
    }

    void beam(std::size_t slot, const Look& look, const sim::TacticalShot& s, Point a, Point b, int frame);
    void plain_bolt(int base, const Look& look, const sim::TacticalShot& s, Point a, Point b);
    void fire(std::size_t slot);
    void throw_back(int entry);
    void expect_thrown_back();
    void field();
    void spread(Slot& slot);
    [[nodiscard]] int fire_points(int weapon, int count) const;
    [[nodiscard]] Point fire_point(int weapon, int count, int index) const;
    void advance(std::size_t slot);
    void after(std::size_t slot);
    void shield();
    void numbers();

    const TacticalVolley& v_;
    const sim::TacticalEvent& e_;
    const TacticalBeamArt* art_;
    sim::Rng rng_;
    Point from_{};
    Point to_{};
    std::optional<int> way_{};  // given, not from the two places
    int spread_range_ = 0;
    std::vector<sim::TacticalShot> shots_{};
    std::array<Slot, kSlots> slots_{};
    int last_entry_ = 0;
    int balls_ = 0;
    int max_frames_ = 0;  // of the beam drawn last
    bool pierced_ = false;
    bool bare_ = false;  // a fighter's beam
    bool shield_hit_ = false;
    int shield_state_ = 0;
    int shield_frame_ = 0;
    bool shield_sounds_ = false;
    audio::Effect shield_sound_ = audio::Effect::beam_hit_shield;  // the one that sounds, for its end
    std::vector<Number> numbers_{};
    TacticalBeamFrame now_{};
    std::array<int, kSlots> palettes_{};  // whose colours a slot has
    std::vector<TacticalBeamFrame> out_{};

    // The field that throws beams back: at the target while such a beam is awaited, then at the ship it leaves from.
    enum class Field : std::uint8_t { none, target, source };
    [[nodiscard]] static int field_diameter(const TacticalBeamShip& ship) {
        return kFieldDiameter.at(static_cast<std::size_t>(std::clamp(ship.size, 0, 3)));
    }
    Field field_ = Field::none;
    int field_state_ = 0;    // as shield_state_
    int field_picture_ = 0;  // never starts again at 0
    bool field_hit_ = false;
    bool thrown_back_ = false;  // this plan is one beam that goes back
    int units_lost_ = 0;        // of the stack that is the target
    bool again_ = false;        // the picture is drawn again after a beam that went back: not the last one
};

// A beam without mixed colours.
void Plan::plain_bolt(int base, const Look& look, const sim::TacticalShot& s, Point a, Point b) {
    Bolt t;
    t.base = base;
    t.colours = 15;
    t.chance = look.chance;
    t.jitter = look.jitter;
    t.frame = 1;
    t.dots = !look.wide;
    t.tip = true;
    t.rising = (s.mods & kModThin) == 0;
    t.pulse = true;
    t.core = {10, 15};
    t.beside = look.wide ? Bolt::Part{8, 12} : Bolt::Part{0, 7};
    t.outside = {7, 10};
    if (look.wide) {
        add_wide_bolt(now_.ops, rng_, a, b, t);
    } else {
        add_bolt(now_.ops, rng_, a, b, t);
    }
}

// One frame of a slot's beam from a to b: muzzle flash, head and tail, explosion, shield or field reached.
void Plan::beam(std::size_t slot, const Look& look, const sim::TacticalShot& s, Point a, Point b, int frame) {
    const int way = (angle_of(a, b) / 22 + 8) % 16;
    for (Slot& k : slots_) {
        k.hit = false;
    }
    const int range = range_of(a, b);
    // A fighter's beam (bare_) has no muzzle flash and no explosion, nothing stops it short of the target, it lasts two
    // frames at least, and one that is not mixed is short and slow.
    const int length = look.mix ? look.mix->length : bare_ ? std::min(look.length, 20) : look.length;
    int speed = look.mix ? look.mix->speed : bare_ ? 5 : look.speed;
    constexpr int kShortest = 60;
    const int kFewest = bare_ ? 2 : 3;
    constexpr int kSlow = 6;  // a beam of more frames flies twice as fast
    const int shown = std::min(std::max(length, kShortest), range);
    if (std::max(kFewest, (range + shown) / speed) > kSlow) {
        speed *= 2;
    }
    max_frames_ = std::max(kFewest, (range + shown) / speed);
    if (frame >= max_frames_) {
        return;
    }
    const auto i = static_cast<int>(slot);
    const int burst = kEntryBurst + look.burst * 32 + i * 16 + way;
    if (frame == 0 && !bare_) {
        picture(Op::Kind::centred, burst, 0, a);
        return;
    }
    const bool whole = look.mix && look.mix->style == 2;
    const int head = whole ? range : std::clamp(frame * speed, 0, range);
    Slot& me = slots_.at(slot);
    if (towards(a, b, head) == b || max_frames_ - 2 <= frame) {
        me.hit = true;
        (void)rnd(3);  // drawn, not used
        (void)rnd(3);
    }
    int stop = 0;
    // A shield or the throwing field stops the beam short until a shot gets through.
    if (s.shield_hit && !s.hull_hit && !pierced_ && !bare_) {
        stop = edge() / 3;
    } else if (field_ == Field::target && !s.hull_hit && !pierced_ && !bare_) {
        stop = field_diameter(v_.to) / 3;
    } else {
        pierced_ = true;
    }
    const Point end = towards(a, b, head - std::min(stop, length - 1));
    int tail = whole ? 0 : std::clamp(frame * speed - length, 0, range);
    if (field_ == Field::source) {
        tail += field_diameter(v_.from) / 3;  // it leaves from the edge of the field
    }
    const Point start = towards(a, b, tail);
    const int base = kBeamColours + 16 * i;
    if (look.mix) {
        if (field_ == Field::source) {
            a = start;
        }
        add_mixed_beam(now_.ops, rng_, {a, b, start, end}, *look.mix, frame, base);
        std::ranges::copy(mixed_colours(*look.mix), now_.colours.begin() + 16 * static_cast<std::ptrdiff_t>(slot));
    } else if (!(start == end)) {
        plain_bolt(base, look, s, start, end);
        if (look.ball && !me.hit) {
            constexpr int kBallPictures = 4;
            picture(Op::Kind::centred, kEntryBall, balls_++ % kBallPictures, end);
        }
    }
    me.firing = frame < 3 || start == a;
    if (me.firing && !bare_) {
        picture(Op::Kind::centred, burst, frame % 3, a);
    }
    if (me.hit && (s.hull_hit || s.shield_hit) && !bare_) {
        const int k = frame < max_frames_ - 1 ? (frame - (range + 10) / speed - 1) % 5 : 7 - (max_frames_ - frame);
        constexpr int kPictures = 6;  // of its seven frames
        picture(Op::Kind::picture, kEntryExplosion + i, std::abs(k) % kPictures, {b.x - 8, b.y - 8});
    }
    const int reach = edge() / 2;
    shield_hit_ = s.shield_hit && std::abs(end.x - b.x) <= reach && std::abs(end.y - b.y) <= reach;
    const int field = field_diameter(v_.to) / 2;
    field_hit_ = field_ == Field::target && std::abs(end.x - b.x) <= field && std::abs(end.y - b.y) <= field;
}

// More fire points the more of a weapon fire.
int Plan::fire_points(int weapon, int count) const {
    const int n = thrown_back_ || count < 11 ? 1 : count < 30 ? 2 : count < 60 ? 3 : count < 99 ? 4 : kPoints;
    constexpr int kTwin = 0x1B;
    return weapon == kTwin ? std::max(n, 2) : n;
}

// Where shot `index` of a weapon leaves the ship, from the middle of its picture.
Point Plan::fire_point(int weapon, int count, int index) const {
    const int n = fire_points(weapon, count);
    if (art_ == nullptr || e_.ship <= 0 || (n % 2 == 1 && index == n - 1)) {
        return {};
    }
    const std::size_t of = of_an_empire(v_.from) ? ship_block(static_cast<std::size_t>(v_.from.colour)) & 7U : 0U;
    const auto& table = art_->fire_points.at(of);
    const int side = sim::Combat::facing_shield(e_.bearing);
    const auto at = static_cast<std::size_t>(v_.from.picture * 8 + (index + side) % 4 * 2);
    if (v_.from.picture < 0 || at + 1 >= table.size()) {
        return {};
    }
    constexpr Point kMiddle{0x1A, 0x18};
    return rotated({table[at] - kMiddle.x, table[at + 1] - kMiddle.y}, -(v_.from.facing * 360 / 16));
}

// A shot that misses goes past: how far is drawn anew for every beam.
void Plan::spread(Slot& slot) {
    const sim::TacticalShot& s = shot(slot.entry);
    const int half = spread_range_ / 2;
    const auto past = [&](int wide, int steps) {
        const auto axis = [&] {
            const int far = wide / 2 + rnd(steps);
            return far * (rnd(2) - 1);
        };
        const int x = axis();
        slot.spread = {x, axis()};
    };
    if (!s.shield_hit && !s.hull_hit && !s.reflected && e_.target != 0 && !e_.at_stack) {
        const int n = std::min(diameter() / 2, half);
        const int x = rnd(n) - n / 2;
        slot.spread = {x, rnd(n) - n / 2};
    } else if (e_.target == 0 && s.damage == 0) {  // the planet; the original takes stack 0 for it, too
        const int n = std::min(half, 30);
        past(n, n / 4);
    } else if (e_.at_stack && s.damage == 0) {
        const int n = std::min(kShieldDiameter.front() / 2, half);
        past(n, n / 4 + 1);
    } else {
        slot.spread = {};
    }
}

// One frame of a slot: every fire point's beam and its sound.
void Plan::fire(std::size_t slot) {
    Slot& k = slots_.at(slot);
    const sim::TacticalShot s = shot(k.entry);
    if (k.frame == 0) {
        spread(k);
    }
    const auto look = look_of(s.weapon, s.mods);
    if (!look) {
        max_frames_ = 0;
        return;
    }
    if (!look->mix && palettes_.at(slot) != look->palette && art_ != nullptr) {
        palettes_.at(slot) = look->palette;
        for (std::size_t c = 0; c < 16; ++c) {
            const std::size_t from = static_cast<std::size_t>(look->palette) * 16 + c;
            if (from < art_->colours.size()) {
                now_.colours.at(slot * 16 + c) = art_->colours[from];
            }
        }
    }
    const int points =
        e_.ship < 1 || !of_an_empire(v_.from) || field_ == Field::source ? 1 : fire_points(s.weapon, s.count);
    for (int p = 0; p < points; ++p) {
        const Point at = fire_point(s.weapon, s.count, p);
        const Point a{from_.x + at.x, from_.y + at.y};
        const Point b{to_.x + k.spread.x, to_.y + k.spread.y};
        for (int f = k.frame; f < k.frame + (look->three ? 3 : 1); ++f) {
            beam(slot, *look, s, a, b, f);
        }
        bool& sounding = k.sounding.at(static_cast<std::size_t>(p));
        if (k.frame == p || k.frame == 0) {
            play(look->sound);
            sounding = true;
        } else if ((!k.firing || max_frames_ - 1 <= k.frame) && sounding) {
            play(look->sound, Order::Kind::fade);
            sounding = false;
        }
    }
}

// The beam after the next one is thrown back: the field lights up at the target.
void Plan::expect_thrown_back() {
    if (has(last_entry_ + 1) && shot(last_entry_ + 1).reflected) {
        field_ = Field::target;
        field_state_ = 1;
    }
}

// The beam goes back to the ship that fired, in pictures of its own; meanwhile the volley stands still.
void Plan::throw_back(int entry) {
    TacticalVolley back = v_;
    std::swap(back.from, back.to);
    sim::TacticalEvent& e = back.event;
    std::swap(e.ship, e.target);
    std::swap(e.x, e.x2);
    std::swap(e.y, e.y2);
    std::swap(e.centre, e.centre2);
    e.shots = {shot(entry)};
    back.colours = now_.colours;
    std::ranges::move(Plan(back, art_).run_thrown_back(*this), std::back_inserter(out_));
}

// The slot's beam is over: again (three pulses) or the next of the list.
void Plan::advance(std::size_t index) {
    Slot& slot = slots_.at(index);
    Slot& other = slots_.at(1 - index);
    --slot.repeat;
    slot.frame = 0;
    if (slot.repeat >= 1) {
        return;
    }
    slot.repeat = 0;
    const int next = last_entry_ + 1;
    if (!has(next)) {
        slot.entry = kNone;
        return;
    }
    if (shot(next).reflected) {
        if (other.entry == kWaits && (other.hit || slot.entry < 0)) {
            last_entry_ = next;
            throw_back(next);
        } else {
            slot.entry = kWaits;
            expect_thrown_back();
        }
        return;
    }
    last_entry_ = next;
    slot.entry = next;
    expect_thrown_back();
    if ((shot(next).mods & kModThree) != 0) {
        slot.repeat = 3;
    }
}

// The next frame, or the next entry once the beam is over or old enough to run beside a new one.
void Plan::after(std::size_t slot) {
    Slot& k = slots_.at(slot);
    const Slot& other = slots_.at(1 - slot);
    const bool may_start = k.entry < 0 && ((has(other.entry) && other.frame >= kStarts) || other.entry == kWaits);
    if (may_start || (k.entry >= 0 && max_frames_ <= k.frame)) {
        advance(slot);
    } else {
        ++k.frame;
    }
}

// The shield lights up where a shot meets it and fades when the last one is over.
void Plan::shield() {
    constexpr int kUsual = 10;
    const int frames = art_ != nullptr ? std::max(1, art_->frames(kEntryShield)) : kUsual;
    if (shield_state_ == 0) {
        if (!shield_hit_) {
            return;
        }
        shield_state_ = 1;
        shield_frame_ = 0;
    } else {
        ++shield_frame_;
        if (shield_state_ == 1) {
            shield_state_ = shield_frame_ > 3 ? 2 : 1;
        } else if (shield_state_ == 2 && shield_frame_ > 6) {
            if (shield_hit_) {
                shield_frame_ = 4;
            } else {
                shield_state_ = 3;
            }
        } else if (shield_state_ == 3 && shield_frame_ >= frames) {
            shield_state_ = 0;
            return;
        }
    }
    // Which shield picture: pierced, enveloping, a planet's or the usual, by where the shot comes from.
    const int first = slots_[0].entry;
    const int with_second = first == 0 ? 1 : 0;  // the original looks at the wrong one of the list here
    const bool through = pierced_ || (has(first) && shot(first).hull_hit) ||
                         (slots_[1].entry >= 0 && has(with_second) && shot(with_second).hull_hit);
    const bool around = has(first) && (shot(first).mods & kModEnvelop) != 0;
    const int size = std::clamp(v_.to.size, 0, 7);
    Op op;
    op.kind = Op::Kind::shield;
    op.ship = e_.target;
    op.diameter = diameter();
    op.at = {to_.x - op.diameter / 2, to_.y - op.diameter / 2};
    op.facing = way();
    const int turn = 4 - std::abs(op.facing % 8 - 4);  // 0 1 2 3 4 3 2 1
    if (size >= 4) {
        op.entry = kEntryPlanetShield + (size - 4) * 5 + turn;
    } else if (around) {
        op.entry = kEntryEnveloped + size;
    } else {
        op.entry = (through ? kEntryPierced : kEntryShield) + size * 5 + turn;
    }
    const int count = art_ != nullptr ? std::max(1, art_->frames(op.entry)) : kUsual;
    if (shield_frame_ == 0 && !shield_sounds_) {
        constexpr int kDeeper = -2500;  // for every hull class; a planet sounds like the largest
        // A sound of its own while a beam is thrown back or waits for it (docs/re/game-audio.md, #1678).
        const bool back = thrown_back_ || (field_ == Field::target && field_state_ != 0);
        shield_sound_ = back ? audio::Effect::beam_back_at_shield : audio::Effect::beam_hit_shield;
        play(shield_sound_, Order::Kind::play, kDeeper * (e_.target == 0 ? 6 : v_.to.hull));
        shield_sounds_ = true;
    } else if (shield_frame_ >= count - 1 && shield_sounds_) {
        play(shield_sound_, Order::Kind::fade);
        shield_sounds_ = false;
    }
    op.frame = shield_frame_ % count;
    op.under_fire = shield_state_ == 2;
    now_.ops.push_back(std::move(op));
}

// The field is drawn as long as its state lasts; the counter of its pictures goes on from volley to volley.
void Plan::field() {
    if (field_state_ == 0 || field_ == Field::none) {
        return;
    }
    constexpr int kUsual = 10;
    const bool at_target = field_ == Field::target;
    const int frames = art_ != nullptr ? std::max(1, art_->frames(kEntryField)) : kUsual;
    ++field_picture_;
    if (field_state_ == 1) {
        field_state_ = field_picture_ > 3 ? 2 : 1;
    } else if (field_state_ == 2 && field_picture_ > 6) {
        if (field_hit_) {
            field_picture_ = 4;
        } else {
            field_state_ = 3;
        }
    } else if (field_state_ == 3 && field_picture_ >= frames) {
        field_state_ = 0;
        field_ = Field::none;
        return;
    }
    const TacticalBeamShip& ship = at_target ? v_.to : v_.from;
    const Point middle = at_target ? to_ : from_;
    Op op;
    op.kind = Op::Kind::field;
    op.diameter = field_diameter(ship);
    op.at = {middle.x - op.diameter / 2, middle.y - op.diameter / 2};
    op.facing = at_target ? way() : angle_of(to_, from_) / 22 % 16;
    const int turn = 4 - std::abs(op.facing % 8 - 4);
    op.entry = kEntryField + std::clamp(ship.size, 0, 3) * 5 + turn;
    op.frame = field_picture_ % (art_ != nullptr ? std::max(1, art_->frames(op.entry)) : kUsual);
    op.under_fire = field_state_ == 2;
    now_.ops.push_back(std::move(op));
}

// The damage of a shot rises from the target when the beam is there.
void Plan::numbers() {
    for (const Slot& k : slots_) {
        if (!has(k.entry) || !k.hit) {
            continue;
        }
        sim::TacticalShot& s = shot(k.entry);
        if (s.damage <= 0 && s.absorbed <= 0) {
            continue;
        }
        Number n;
        n.damage = s.damage;
        int aside = v_.to.hull * 8;
        if (e_.at_stack) {
            aside = 8;
            n.right = true;
            units_lost_ += std::max(s.damage, 0);
            play(audio::Effect::ground_hit);
        } else {
            n.right = (angle_of(to_, from_) / 22 + 4) % 16 < 8;  // on the far side of the target
            n.absorbed = s.absorbed;
            play(audio::Effect::beam_hit_hull);
        }
        n.at = {to_.x + (n.right ? aside : -aside), to_.y - aside};
        numbers_.push_back(n);
        s.damage = -1;
        s.absorbed = -1;
    }
    for (std::size_t k = 0; k < numbers_.size(); ++k) {
        Number& n = numbers_[k];
        const auto show = [&](int value, int dx, bool absorbed) {
            if (value <= 0) {
                return;
            }
            Op op;
            op.kind = Op::Kind::number;
            op.at = {n.at.x + (n.right ? n.frame : -n.frame) + dx, n.at.y - n.frame};
            op.value = value;
            op.absorbed = absorbed;
            op.frame = n.frame;
            now_.ops.push_back(std::move(op));
        };
        show(n.damage, 0, false);
        show(n.absorbed, -20, true);
        if (++n.frame >= kNumberStay) {
            // The original steps on after closing the gap: the next number is left out of this picture and waits.
            numbers_.erase(numbers_.begin() + static_cast<std::ptrdiff_t>(k));
        }
    }
}

// The thrown-back beam's own frames; counters and numbers pass to and from the outer plan.
std::vector<TacticalBeamFrame> Plan::run_thrown_back(Plan& outer) {
    thrown_back_ = true;
    rng_ = outer.rng_;
    balls_ = outer.balls_;
    numbers_ = std::move(outer.numbers_);
    field_ = Field::source;
    field_state_ = outer.field_state_;
    field_picture_ = outer.field_picture_;
    // The first hit on a shield may still sound: then no second one starts, and it ends with this shield.
    shield_sounds_ = outer.shield_sounds_;
    shield_sound_ = outer.shield_sound_;
    // What was drawn of the outer picture is never seen, its sounds are heard.
    std::vector<Order> sounds = std::exchange(outer.now_.effects, {});
    auto frames = run();
    if (!frames.empty()) {
        std::ranges::copy(frames.front().effects, std::back_inserter(sounds));
        frames.front().effects = std::move(sounds);
        frames.front().unseen = 1;
    }
    outer.balls_ = balls_;
    outer.pierced_ = pierced_;
    outer.palettes_ = palettes_;
    outer.numbers_ = std::move(numbers_);
    outer.now_.ops.clear();
    outer.now_.colours = now_.colours;
    outer.field_ = Field::none;
    outer.field_picture_ = field_picture_;
    outer.field_state_ = 0;
    outer.shield_state_ = 0;
    outer.shield_hit_ = false;
    outer.shield_sounds_ = false;
    for (Slot& k : outer.slots_) {
        k.hit = false;
    }
    outer.again_ = true;
    return frames;
}

// Frame after frame until both slots, the shield, the field and the numbers are done.
std::vector<TacticalBeamFrame> Plan::run() {
    if (shots_.empty()) {
        return {};
    }
    std::vector<TacticalBeamFrame>& out = out_;
    slots_[0].entry = 0;
    slots_[0].repeat = (shot(0).mods & kModThree) != 0 ? 3 : 0;
    now_.colours = v_.colours;
    bool over = false;
    while (!over && out.size() < kMostFrames) {
        now_.ops.clear();
        now_.effects.clear();
        now_.units_lost = units_lost_;
        again_ = false;
        for (std::size_t k = 0; k < kSlots; ++k) {
            if (slots_.at(k).entry >= 0) {
                fire(k);
            }
            after(k);
            if (slots_[0].entry < 0 && slots_[1].entry < 0) {
                shield_hit_ = false;
                field_hit_ = false;
            }
        }
        over = slots_[0].entry < 0 && slots_[1].entry < 0 && shield_state_ == 0 && field_state_ == 0 &&
               numbers_.empty() && !again_;
        if (!e_.at_stack) {
            shield();
            field();
        }
        numbers();
        now_.balls = balls_;
        now_.field_pictures = field_picture_;
        out.push_back(now_);
    }
    return std::move(out_);
}

// A missile hit: the shield lights once and the number rises.
std::vector<TacticalBeamFrame> Plan::run_stack_hit() {
    std::vector<TacticalBeamFrame> out;
    to_ = {e_.x - v_.view_x, e_.y - v_.view_y};
    way_ = e_.facing;
    const int aside = v_.to.hull * 8;
    numbers_.push_back(
        {.at = {to_.x + aside, to_.y - aside}, .damage = e_.damage, .absorbed = e_.absorbed, .right = true});
    now_.colours = v_.colours;
    now_.balls = balls_;
    shield_hit_ = e_.absorbed > 0;
    do {
        now_.ops.clear();
        now_.effects.clear();
        if (e_.absorbed > 0 && e_.kind == sim::TacticalEvent::Kind::stack_hit) {  // a web lights no shield
            shield();
        }
        shield_hit_ = false;
        numbers();
        out.push_back(now_);
    } while ((shield_state_ != 0 || !numbers_.empty()) && out.size() < kMostFrames);
    return out;
}

// One beam from each fighter (0xa9033), all in the first slot, frame after frame until the last one is over; then the
// numbers of the damage rise like those of a stack's hit.
std::vector<TacticalBeamFrame> Plan::run_fighters(const std::vector<Point>& units) {
    std::vector<TacticalBeamFrame> out;
    to_ = {e_.x2 - v_.view_x, e_.y2 - v_.view_y};
    bare_ = true;
    const auto look = look_of(e_.weapon, 0);
    sim::TacticalShot s;
    s.weapon = e_.weapon;
    s.count = 1;
    now_.colours = v_.colours;
    if (look) {
        const Point middle{e_.x - v_.view_x - 2, e_.y - v_.view_y - 2};
        bool going = true;
        for (int f = 0; going && out.size() < kMostFrames; ++f) {
            now_.ops.clear();
            now_.effects.clear();
            now_.fighters_apart = true;
            rng_ = sim::Rng(v_.seed);  // every frame's beams put the random state back when they are drawn
            for (const Point& u : units) {
                if (max_frames_ < f) {
                    break;
                }
                beam(0, *look, s, {middle.x + u.x, middle.y + u.y}, to_, f);
                if (f == 0) {
                    play(look->sound);
                } else if (max_frames_ - 1 == f) {
                    play(look->sound, Order::Kind::fade);
                }
            }
            going = max_frames_ > f;
            now_.balls = balls_;
            out.push_back(now_);
        }
    }
    now_.fighters_apart = false;
    now_.ops.clear();
    now_.effects.clear();
    const int absorbed = e_.at_stack ? 0 : e_.absorbed;
    if (e_.damage > 0 || absorbed > 0) {
        constexpr int kAsideStack = 8;
        const int aside = e_.at_stack ? kAsideStack : v_.to.hull * 8;
        numbers_.push_back(
            {.at = {to_.x + aside, to_.y - aside}, .damage = e_.damage, .absorbed = absorbed, .right = true});
        while (!numbers_.empty() && out.size() < kMostFrames) {
            now_.ops.clear();
            now_.effects.clear();
            numbers();
            out.push_back(now_);
        }
    }
    return out;
}

}  // namespace

// Tells each shield and field how many pictures it still lasts. Nothing in the original's look asks for it.
static std::vector<TacticalBeamFrame> with_ends(std::vector<TacticalBeamFrame> frames) {
    for (const Op::Kind kind : {Op::Kind::shield, Op::Kind::field}) {
        int left = 0;
        for (std::size_t k = frames.size(); k-- > 0;) {
            bool there = false;
            for (Op& op : frames[k].ops) {
                if (op.kind == kind) {
                    op.left = left + 1;
                    there = true;
                }
            }
            left = there ? left + 1 : 0;
        }
    }
    return frames;
}

// The public entry points.
int TacticalBeamArt::frames(int entry) const {
    const auto it = pictures.find(entry);
    return it == pictures.end() ? 0 : static_cast<int>(it->second.size());
}

std::vector<TacticalBeamFrame> plan_beams(const TacticalVolley& volley, const TacticalBeamArt* art) {
    return with_ends(Plan(volley, art).run());
}

std::vector<TacticalBeamFrame> plan_fighter_attack(const TacticalVolley& volley, const std::vector<Point>& units,
                                                   const TacticalBeamArt* art) {
    return with_ends(Plan(volley, art).run_fighters(units));
}

std::vector<TacticalBeamFrame> plan_stack_hit(const TacticalVolley& volley, const TacticalBeamArt* art) {
    return with_ends(Plan(volley, art).run_stack_hit());
}

}  // namespace openmoo2::ui
