// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tutorial_marks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {
namespace {

// The brackets' picture: 35 x 35, its colours are steps of a ramp that starts at this value.
constexpr std::string_view kBracketArchive = "BUFFER0.LBX";
constexpr std::size_t kBracketEntry = 75;
constexpr std::int16_t kBracketFirst = 73;
constexpr std::int32_t kArm = 9;  // the longest arm of a corner

// The ring round a star: how far from the corners of the brackets it is, and from its middle to where it is gone.
constexpr double kRingAway = 14.0, kRingSoft = 6.0;
double ring_radius(const render::Rect& place) noexcept {
    return std::hypot(place.w, place.h) / 2.0 + kRingAway;
}

// The light of the ring and of the frame, how far from its middle it is full, and the part it keeps at its darkest:
// like the brackets it never goes out.
constexpr formats::Vga6 kLight{44, 54, 63};
constexpr double kLightFull = 1.0;
constexpr std::int32_t kLightLeast = 3;

// How strong the light is `off` pixels from its middle, 0 .. kMarkLevels.
std::int32_t light_part(double off) noexcept {
    const double share = std::clamp((kRingSoft - off) / (kRingSoft - kLightFull), 0.0, 1.0);
    return static_cast<std::int32_t>(share * share * kMarkLevels + 0.5);
}

render::Rect grown(const render::Rect& r, std::int32_t by) noexcept {
    return {r.x - by, r.y - by, r.w + 2 * by, r.h + 2 * by};
}

// The middle of the frame of light (#2501): round what one sees. Beside words there is more room than above them, where
// the next line begins; so the round corners do not cut the first and the last letter.
constexpr std::int32_t kAway = 4;  // from a place to its frame
render::Rect frame_line(const TutorialMark& mark) noexcept {
    constexpr std::int32_t kBeside = 7, kAbove = 3;
    if (mark.frame) {
        return *mark.frame;
    }
    if (mark.words) {
        const render::Rect& w = *mark.words;
        return {w.x - kBeside, w.y - kAbove, w.w + 2 * kBeside, w.h + 2 * kAbove};
    }
    return grown(mark.place, kAway);
}

// A colour between two, `part` of `whole` of the way.
formats::Vga6 between(const formats::Vga6& from, const formats::Vga6& to, std::int32_t part, std::int32_t whole) {
    const auto mix = [part, whole](std::int32_t a, std::int32_t b) {
        return static_cast<std::uint8_t>(a + (b - a) * part / whole);
    };
    return {mix(from.r, to.r), mix(from.g, to.g), mix(from.b, to.b)};
}

// A colour with `part` of the light on it, for a mark that is `level` strong.
formats::Vga6 lit_up(const formats::Vga6& c, std::int32_t part, std::int32_t level) {
    return between(c, kLight, part * (level + kLightLeast), kMarkLevels * (kMarkLevels + kLightLeast));
}

// The part of the picture a mark changes, kept on the picture.
render::Rect on_picture(const Surface& surface, render::Rect area) {
    return render::intersect(area, {0, 0, surface.width(), surface.height()});
}

// Every pixel of `area` through `wanted`, which gives the colour for a pixel; equal pairs are looked up once.
template <class Wanted>
void recolour(NativePainter& painter, render::Rect area, const Wanted& wanted) {
    render::Framebuffer8& fb = painter.surface().pixels();
    std::map<std::pair<std::uint8_t, std::uint8_t>, std::uint8_t> known;
    for (std::int32_t y = area.y; y < area.y + area.h; ++y) {
        for (std::int32_t x = area.x; x < area.x + area.w; ++x) {
            const std::uint8_t now = fb.at({x, y});
            const auto [other, colour] = wanted(render::Point{x, y}, now);
            if (!colour) {
                continue;
            }
            const auto [at, fresh] = known.try_emplace({now, other}, std::uint8_t{0});
            if (fresh) {
                at->second = painter.colour(*colour);
            }
            fb.put({x, y}, at->second);
        }
    }
}

using Change = std::pair<std::uint8_t, std::optional<formats::Vga6>>;

// The letters of a button's lit picture, and how much further right and down they stand than those of the button
// itself: the lit pictures of the game show it held down, with its word one or two pixels away (#1810).
struct Lettering {
    std::vector<render::Point> dots{};
    render::Point moved{};
};

// Looks for them in `area` of both pictures; none = no coloured letters, or not the same word on the button.
std::optional<Lettering> find_lettering(const render::Framebuffer8& now, const render::Framebuffer8& lit,
                                        const formats::Vga6Palette& colours, render::Rect area) {
    constexpr std::int32_t kWarm = 12;     // of 63: so much more red than blue has a lit letter, the metal has none
    constexpr std::int32_t kFarthest = 4;  // pixels
    constexpr double kClear = 6.0;         // of 63: the least difference between the letters and the metal round them
    Lettering out;
    std::vector<render::Point> beside;
    const auto warm = [&](render::Point p) {
        return area.contains(p) && colours[lit.at(p)].r - colours[lit.at(p)].b >= kWarm;
    };
    for (std::int32_t y = area.y; y < area.y + area.h; ++y) {
        for (std::int32_t x = area.x; x < area.x + area.w; ++x) {
            if (warm({x, y})) {
                out.dots.push_back({x, y});
            } else if (warm({x - 1, y}) || warm({x + 1, y}) || warm({x, y - 1}) || warm({x, y + 1})) {
                beside.push_back({x, y});
            }
        }
    }
    if (out.dots.empty() || beside.empty()) {
        return std::nullopt;
    }
    // The player holds the button down: it shows that picture already, with nothing left to look for.
    const auto same = std::ranges::count_if(out.dots, [&](render::Point p) { return now.at(p) == lit.at(p); });
    if (std::cmp_greater(same * 2, out.dots.size())) {
        return out;
    }
    // Where the button's own letters differ most from the metal beside them, dark or light, there the word stands.
    const auto light = [&](const std::vector<render::Point>& dots, render::Point by) {
        std::int64_t sum = 0, count = 0;
        for (const render::Point p : dots) {
            if (const render::Point at{p.x - by.x, p.y - by.y}; area.contains(at)) {
                const formats::Vga6& c = colours[now.at(at)];
                sum += c.r * 3 + c.g * 6 + c.b;
                ++count;
            }
        }
        return count == 0 ? 0.0 : static_cast<double>(sum) / (10.0 * static_cast<double>(count));
    };
    double best = kClear;
    bool found = false;
    for (std::int32_t dy = -kFarthest; dy <= kFarthest; ++dy) {
        for (std::int32_t dx = -kFarthest; dx <= kFarthest; ++dx) {
            const double clear = std::abs(light(out.dots, {dx, dy}) - light(beside, {dx, dy}));
            if (clear > best) {
                best = clear;
                out.moved = {dx, dy};
                found = true;
            }
        }
    }
    return found ? std::optional{std::move(out)} : std::nullopt;
}

// A button's own lit picture, `level` of kMarkLevels strong: its letters glow where those of the button stand, the
// button itself does not move. A picture without such letters comes as a whole.
void draw_lit(NativePainter& painter, const TutorialMark& mark, render::Rect area, std::int32_t level) {
    Surface& surface = painter.surface();
    render::Framebuffer8 lit = surface.pixels();
    render::draw_sprite(lit, *mark.lit, mark.lit_at, nullptr, surface.blend_table());
    const formats::Vga6Palette& colours = surface.palette();
    if (const auto letters = find_lettering(surface.pixels(), lit, colours, area)) {
        for (const render::Point p : letters->dots) {
            const render::Point at{p.x - letters->moved.x, p.y - letters->moved.y};
            if (!area.contains(at)) {
                continue;
            }
            const std::uint8_t to = lit.at(p);
            surface.pixels().put(at, level == kMarkLevels ? to
                                                          : painter.colour(between(colours[surface.pixels().at(at)],
                                                                                   colours[to], level, kMarkLevels)));
        }
        return;
    }
    if (level == kMarkLevels) {
        for (std::int32_t y = area.y; y < area.y + area.h; ++y) {
            for (std::int32_t x = area.x; x < area.x + area.w; ++x) {
                surface.pixels().put({x, y}, lit.at({x, y}));
            }
        }
        return;
    }
    recolour(painter, area, [&](render::Point p, std::uint8_t now) -> Change {
        const std::uint8_t to = lit.at(p);
        return {to, to == now ? std::nullopt : std::optional{between(colours[now], colours[to], level, kMarkLevels)}};
    });
}

// Figures, words and people get brighter; the dark ground stays, so no edge of the place shows.
void draw_bright(NativePainter& painter, render::Rect area, std::int32_t level) {
    const formats::Vga6Palette& colours = painter.surface().palette();
    recolour(painter, area, [&](render::Point, std::uint8_t now) -> Change {
        const formats::Vga6& c = colours[now];
        constexpr std::int32_t kGround = 12;  // of 63
        if (std::max({c.r, c.g, c.b}) < kGround) {
            return {now, std::nullopt};
        }
        const auto more = [](std::uint8_t v) { return static_cast<std::uint8_t>(std::min(63, v * 3 / 2 + 6)); };
        return {now, between(c, {more(c.r), more(c.g), more(c.b)}, level, kMarkLevels)};
    });
}

// The four corners of the brackets' picture at the corners of the place.
void draw_brackets_round(NativePainter& painter, const TutorialMarkArt& art, render::Rect place, std::int32_t level) {
    if (art.brackets.empty()) {
        return;
    }
    const auto weakest = static_cast<std::int32_t>(art.brackets.size()) - 1;
    const PixelImage& picture = art.brackets[static_cast<std::size_t>(weakest * (kMarkLevels - level) / kMarkLevels)];
    const std::int32_t arm = std::min({kArm, place.w / 3, place.h / 3});  // corners, never a closed frame
    // Silver steps, bright enough on the dark of space and on the grey of the frames.
    std::array<std::uint8_t, static_cast<std::size_t>(TutorialMarkArt::kRamp)> silver{};
    for (std::size_t i = 0; i < silver.size(); ++i) {
        const auto v = static_cast<std::uint8_t>(20 + i * 5);
        silver[i] = painter.colour({v, v, static_cast<std::uint8_t>(v + 2)});
    }
    for (std::int32_t y = 0; y < arm; ++y) {
        for (std::int32_t x = 0; x < arm; ++x) {
            for (const bool right : {false, true}) {
                for (const bool low : {false, true}) {
                    const std::int16_t v =
                        picture.at(right ? picture.size.w - 1 - x : x, low ? picture.size.h - 1 - y : y);
                    if (v < 0) {
                        continue;
                    }
                    const render::Point at{right ? place.x + place.w - 1 - x : place.x + x,
                                           low ? place.y + place.h - 1 - y : place.y + y};
                    if (render::Rect{0, 0, painter.surface().width(), painter.surface().height()}.contains(at)) {
                        painter.surface().pixels().put(at, silver[static_cast<std::size_t>(v)]);
                    }
                }
            }
        }
    }
}

// Finds the letters and small pictures the light must leave readable: what is clearly brighter than a dark ground round
// it. The long thin lines between the cells of a list are none, the light covers them.
class Letters {
public:
    Letters(const render::Framebuffer8& picture, const formats::Vga6Palette& colours, render::Rect area)
        : picture_(picture),
          colours_(colours),
          area_(area),
          known_(static_cast<std::size_t>(area.w) * static_cast<std::size_t>(area.h), Known::open) {}

    // A letter is here, or so near that its dark gap is.
    [[nodiscard]] bool near(render::Point p) {
        constexpr int kDots = 2;
        if (letter(p)) {
            return true;
        }
        int dots = 0;
        for (std::int32_t y = p.y - 1; y <= p.y + 1; ++y) {
            for (std::int32_t x = p.x - 1; x <= p.x + 1; ++x) {
                dots += letter({x, y}) ? 1 : 0;
            }
        }
        return dots >= kDots;
    }

private:
    enum class Known : std::uint8_t { open, no, yes };

    // In tenths of the palette's 0 .. 63.
    [[nodiscard]] std::int32_t light(render::Point p) const {
        const formats::Vga6& c = colours_[picture_.at(p)];
        return c.r * 3 + c.g * 6 + c.b;
    }
    // Clearly brighter than more than half of what is round it, and that is dark.
    [[nodiscard]] bool stands_out(render::Point p) {
        constexpr std::int32_t kClear = 110, kGround = 150, kRound = 3;
        if (!area_.contains(p)) {
            return false;
        }
        Known& known = known_[static_cast<std::size_t>(p.y - area_.y) * static_cast<std::size_t>(area_.w) +
                              static_cast<std::size_t>(p.x - area_.x)];
        if (known == Known::open) {
            const std::int32_t limit = std::min(light(p) - kClear, kGround);
            std::int32_t darker = 0, all = 0;
            if (limit > 0) {
                const render::Rect round = render::intersect(area_, grown({p.x, p.y, 1, 1}, kRound));
                for (std::int32_t y = round.y; y < round.y + round.h; ++y) {
                    for (std::int32_t x = round.x; x < round.x + round.w; ++x) {
                        darker += light({x, y}) < limit ? 1 : 0;
                        ++all;
                    }
                }
            }
            known = darker * 2 > all ? Known::yes : Known::no;
        }
        return known == Known::yes;
    }
    [[nodiscard]] bool letter(render::Point p) {
        constexpr std::int32_t kLongest = 14;  // no stroke of a letter is as long
        // A dot with none straight beside it belongs to the pattern of an empire's area on the map, or is a far star.
        if (!stands_out(p) || (!stands_out({p.x - 1, p.y}) && !stands_out({p.x + 1, p.y}) &&
                               !stands_out({p.x, p.y - 1}) && !stands_out({p.x, p.y + 1}))) {
            return false;
        }
        const auto run = [&](std::int32_t dx, std::int32_t dy) {
            std::int32_t n = 1;
            for (const std::int32_t way : {-1, 1}) {
                for (std::int32_t k = 1; n < kLongest && stands_out({p.x + way * k * dx, p.y + way * k * dy}); ++k) {
                    ++n;
                }
            }
            return n;
        };
        return run(1, 0) < kLongest && run(0, 1) < kLongest;
    }

    const render::Framebuffer8& picture_;
    const formats::Vga6Palette& colours_;
    render::Rect area_;
    std::vector<Known> known_;
};

// The frame of light round a place (#2501): the ring's light along a rectangle with round corners. `before`: the
// picture without the mark. It stays in the window of the place and moves inwards where that ends.
void draw_light_frame(NativePainter& painter, const TutorialMark& mark, const render::Framebuffer8& before,
                      std::int32_t level) {
    constexpr double kCorner = 9.0, kLineHalf = 2.0;
    const auto soft = static_cast<std::int32_t>(kRingSoft);
    const Surface& surface = painter.surface();
    const render::Rect window =
        on_picture(surface, mark.light_in.value_or(render::Rect{0, 0, surface.width(), surface.height()}));
    const render::Rect line = render::intersect(frame_line(mark), grown(window, -1));
    if (line.empty()) {
        return;
    }
    const render::Rect area = render::intersect(grown(line, soft), window);
    const double half_w = (line.w - 1) / 2.0, half_h = (line.h - 1) / 2.0;
    const double corner = std::min({kCorner, half_w, half_h});
    Letters letters(before, surface.palette(), render::intersect(grown(area, 2 * soft), window));
    recolour(painter, area, [&](render::Point p, std::uint8_t now) -> Change {
        const double dx = std::abs(p.x - line.x - half_w) - (half_w - corner);
        const double dy = std::abs(p.y - line.y - half_h) - (half_h - corner);
        const double off =
            std::abs(std::hypot(std::max(dx, 0.0), std::max(dy, 0.0)) + std::min(std::max(dx, dy), 0.0) - corner);
        const std::int32_t part = light_part(off);
        const auto key = static_cast<std::uint8_t>(part);  // as in the ring
        // A frame with a line of its own keeps clear of the words: there the corners of a table are no letters (#2613).
        const bool line_itself = mark.frame && off < kLineHalf;
        if (part == 0 || (!line_itself && letters.near(p))) {
            return {key, std::nullopt};
        }
        return {key, lit_up(painter.surface().palette()[now], part, level)};
    });
}

}  // namespace

Expected<std::shared_ptr<const TutorialMarkArt>, std::string> load_tutorial_mark_art(Assets& assets) {
    auto picture = assets.picture(kBracketArchive, kBracketEntry);
    if (!picture) {
        return Unexpected<std::string>{std::format("tutorial marks: {}", picture.error())};
    }
    auto art = std::make_shared<TutorialMarkArt>();
    // The stored frames go from bright to dark and back: the first half has every brightness once.
    for (std::size_t f = 0; f < ((*picture)->frame_count + 1U) / 2U; ++f) {
        auto sprite = assets.sprite(kBracketArchive, kBracketEntry, f);
        if (!sprite) {
            return Unexpected<std::string>{std::format("tutorial marks: {}", sprite.error())};
        }
        PixelImage image = to_pixels(**sprite);
        for (std::int16_t& v : image.pixels) {
            v = v < kBracketFirst || v >= kBracketFirst + TutorialMarkArt::kRamp
                    ? PixelImage::kClear
                    : static_cast<std::int16_t>(v - kBracketFirst);
        }
        art->brackets.push_back(std::move(image));
    }
    OPENMOO2_LOG_DEBUG("ui", "tutorial marks: {} pictures of the brackets", art->brackets.size());
    return std::shared_ptr<const TutorialMarkArt>{std::move(art)};
}

std::int32_t mark_level(std::uint32_t tick) noexcept {
    if (access_look().calm) {
        return kMarkLevels;
    }
    // Smooth at both ends: 3 x^2 - 2 x^3 of the way from the dark middle of the period, in hundredths.
    constexpr auto kHalf = static_cast<std::int32_t>(kMarkPeriod / 2);
    const std::int32_t from_middle = static_cast<std::int32_t>(tick % kMarkPeriod) - kHalf;
    const std::int32_t x = (from_middle < 0 ? -from_middle : from_middle) * 100 / kHalf;
    return (x * x * (300 - 2 * x) * kMarkLevels / 100 + 5000) / 10000;
}

render::Rect star_ring_area(const render::Rect& place) noexcept {
    const auto reach = static_cast<std::int32_t>(std::ceil(ring_radius(place) + kRingSoft));
    return {place.x + (place.w - 1) / 2 - reach, place.y + (place.h - 1) / 2 - reach, 2 * reach + 2, 2 * reach + 2};
}

render::Rect mark_light_area(const TutorialMark& mark) noexcept {
    if (!mark.light || mark.framed) {
        return {};
    }
    return mark.ring_in ? star_ring_area(mark.place) : grown(frame_line(mark), static_cast<std::int32_t>(kRingSoft));
}

std::optional<render::Rect> common_frame(std::vector<render::Rect> places, std::span<const render::Rect> others) {
    constexpr std::int32_t kShared = 2;  // rows or columns two neighbours may have in common
    if (places.size() < 2) {
        return std::nullopt;
    }
    // From above to below and from left to right: a campaign may name the buttons in any order.
    std::ranges::sort(places, {}, [](const render::Rect& r) { return std::pair{r.y, r.x}; });
    std::int32_t left = places.front().x, top = places.front().y;
    std::int32_t right = left + places.front().w - 1, low = top + places.front().h - 1;
    for (const render::Rect& r : places) {
        const render::Rect all{left, top, right - left + 1, low - top + 1};
        if (render::intersect(grown(all, kAway), grown(r, kAway)).empty()) {
            return std::nullopt;
        }
        left = std::min(left, r.x);
        top = std::min(top, r.y);
        right = std::max(right, r.x + r.w - 1);
        low = std::max(low, r.y + r.h - 1);
    }
    const render::Rect all{left, top, right - left + 1, low - top + 1}, wide = grown(all, kAway);
    render::Rect line = wide;
    for (const render::Rect& o : others) {
        if (render::intersect(o, wide).empty()) {
            continue;
        }
        if (!render::intersect(o, grown(all, -kShared)).empty()) {
            return std::nullopt;
        }
        // The side towards the neighbour goes along the edge between them.
        const std::int32_t line_right = line.x + line.w - 1, line_low = line.y + line.h - 1;
        if (o.y > low - kShared) {
            line.h = std::min(line_low, o.y) - line.y + 1;
        } else if (o.y + o.h - 1 < top + kShared) {
            line.y = std::max(line.y, o.y + o.h - 1);
            line.h = line_low - line.y + 1;
        } else if (o.x > right - kShared) {
            line.w = std::min(line_right, o.x) - line.x + 1;
        } else {
            line.x = std::max(line.x, o.x + o.w - 1);
            line.w = line_right - line.x + 1;
        }
    }
    return line;
}

void draw_star_ring(NativePainter& painter, const TutorialMark& mark, std::uint32_t tick) {
    if ((!access_look().calm && !mark.light) || !mark.ring_in) {
        return;
    }
    const std::int32_t level = mark_level(tick);
    const render::Rect& place = mark.place;
    const double middle_x = place.x + (place.w - 1) / 2.0, middle_y = place.y + (place.h - 1) / 2.0;
    const double radius = ring_radius(place);
    const render::Rect area = render::intersect(on_picture(painter.surface(), star_ring_area(place)), *mark.ring_in);
    const formats::Vga6Palette& colours = painter.surface().palette();
    // Letters and stars stay with a dark gap round them, so the name can be read where the ring crosses it. A single
    // bright dot of the sky is neither. Nebulae and the areas of the empires are as bright as a dim name, so a letter
    // is what stands out from its surroundings, and only stars are bright (#2501, #2516).
    const render::Framebuffer8 before = painter.surface().pixels();
    Letters letters(before, colours, area);
    const auto bright = [&](render::Point p) {
        constexpr std::int32_t kStar = 48;  // of 63; a nebula reaches 45
        const formats::Vga6& c = colours[before.at(p)];
        return std::max({c.r, c.g, c.b}) >= kStar;
    };
    const auto kept = [&](render::Point p) {
        constexpr std::int32_t kGap = 2, kDots = 4;
        const render::Rect around = render::intersect(area, {p.x - kGap, p.y - kGap, 2 * kGap + 1, 2 * kGap + 1});
        std::int32_t dots = 0;
        for (std::int32_t y = around.y; y < around.y + around.h; ++y) {
            for (std::int32_t x = around.x; x < around.x + around.w; ++x) {
                dots += bright({x, y}) ? 1 : 0;
            }
        }
        return bright(p) || dots >= kDots;
    };
    recolour(painter, area, [&](render::Point p, std::uint8_t now) -> Change {
        const double off = std::abs(std::hypot(p.x - middle_x, p.y - middle_y) - radius);
        const std::int32_t part = light_part(off);
        const formats::Vga6& c = colours[now];
        // The part goes into the key: the same dot gets another colour nearer to the middle of the ring.
        const auto key = static_cast<std::uint8_t>(part);
        const bool under = std::ranges::any_of(mark.ring_out, [p](const render::Rect& box) { return box.contains(p); });
        if (part == 0 || under || kept(p) || letters.near(p)) {
            return {key, std::nullopt};
        }
        return {key, lit_up(c, part, level)};
    });
}

void draw_tutorial_mark(NativePainter& painter, const TutorialMarkArt* art, const TutorialMark& mark,
                        std::uint32_t tick) {
    using Kind = TutorialMarkKind;
    const std::int32_t level = mark_level(tick);
    const render::Rect area = on_picture(painter.surface(), mark.place);
    const bool chosen = mark.kind == Kind::star || mark.kind == Kind::planet || mark.kind == Kind::fleet;
    if (area.empty()) {
        return;
    }
    const std::optional<render::Framebuffer8> before =
        mark.light && !mark.ring_in ? std::optional{painter.surface().pixels()} : std::nullopt;
    if (!chosen && level > 0) {
        if (mark.kind == Kind::button && mark.lit != nullptr) {
            if (!mark.sinks) {
                draw_lit(painter, mark, area, level);
            } else if (level * 2 >= kMarkLevels) {  // whole, as the game shows it while it is held
                painter.surface().draw(*mark.lit, mark.lit_at);
            }
        } else if (mark.parts.empty()) {
            draw_bright(painter, area, level);
        } else {
            for (const render::Rect& part : mark.parts) {
                draw_bright(painter, on_picture(painter.surface(), part), level);
            }
        }
    }
    if (mark.framed) {
        return;
    }
    if (mark.light) {  // instead of the brackets, round every kind of place; a star of the map has its ring
        if (before) {
            draw_light_frame(painter, mark, *before, level);
        }
        return;
    }
    // Without motion, or for eyes that miss the brighter colour, the shape says it; a button that has no lit picture of
    // its own only gets a little brighter, so it has the brackets always (#532).
    const bool faint = mark.kind == Kind::button && mark.lit == nullptr;
    if (art != nullptr && mark.frame) {
        draw_brackets_round(painter, *art, *mark.frame, level);
        return;
    }
    if (art != nullptr && (chosen || faint || access_look().calm || access_signs())) {
        const std::int32_t out = chosen ? 0 : 3;
        draw_brackets_round(painter, *art,
                            {mark.place.x - out, mark.place.y - out, mark.place.w + 2 * out, mark.place.h + 2 * out},
                            level);
    }
}

}  // namespace openmoo2::ui
