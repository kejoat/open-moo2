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

// A colour between two, `part` of `whole` of the way.
formats::Vga6 between(const formats::Vga6& from, const formats::Vga6& to, std::int32_t part, std::int32_t whole) {
    const auto mix = [part, whole](std::int32_t a, std::int32_t b) {
        return static_cast<std::uint8_t>(a + (b - a) * part / whole);
    };
    return {mix(from.r, to.r), mix(from.g, to.g), mix(from.b, to.b)};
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

void draw_star_ring(NativePainter& painter, const TutorialMark& mark) {
    if (!access_look().calm || !mark.ring_in) {
        return;
    }
    const render::Rect& place = mark.place;
    constexpr double kFull = 1.0;  // so far from its middle it is full
    constexpr formats::Vga6 kLight{44, 54, 63};
    const double middle_x = place.x + (place.w - 1) / 2.0, middle_y = place.y + (place.h - 1) / 2.0;
    const double radius = ring_radius(place);
    const render::Rect area = render::intersect(on_picture(painter.surface(), star_ring_area(place)), *mark.ring_in);
    const formats::Vga6Palette& colours = painter.surface().palette();
    // Letters and stars stay with a dark gap round them, so the name can be read where the ring crosses it. A single
    // bright dot of the sky is neither.
    const render::Framebuffer8 before = painter.surface().pixels();
    const auto bright = [&](render::Point p) {
        constexpr std::int32_t kBright = 24;  // of 63
        const formats::Vga6& c = colours[before.at(p)];
        return std::max({c.r, c.g, c.b}) >= kBright;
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
        const double share = std::clamp((kRingSoft - off) / (kRingSoft - kFull), 0.0, 1.0);
        const auto part = static_cast<std::int32_t>(share * share * kMarkLevels + 0.5);
        const formats::Vga6& c = colours[now];
        // The part goes into the key: the same dot gets another colour nearer to the middle of the ring.
        const auto key = static_cast<std::uint8_t>(part);
        const bool under = std::ranges::any_of(mark.ring_out, [p](const render::Rect& box) { return box.contains(p); });
        if (part == 0 || under || kept(p)) {
            return {key, std::nullopt};
        }
        return {key, between(c, kLight, part, kMarkLevels)};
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
    // Without motion, or for eyes that miss the brighter colour, the shape says it; a button that has no lit picture of
    // its own only gets a little brighter, so it has the brackets always (#532).
    const bool faint = mark.kind == Kind::button && mark.lit == nullptr;
    if (art != nullptr && (chosen || faint || access_look().calm || access_signs())) {
        const std::int32_t out = chosen ? 0 : 3;
        draw_brackets_round(painter, *art,
                            {mark.place.x - out, mark.place.y - out, mark.place.w + 2 * out, mark.place.h + 2 * out},
                            level);
    }
}

}  // namespace openmoo2::ui
