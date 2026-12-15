#include "openmoo2/ui/planets_list_screen.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/ui/planet_words.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kPlntsum = "PLNTSUM.LBX";
constexpr std::size_t kEntrySort = 1;    // 1..3
constexpr std::size_t kEntryFilter = 4;  // 4..8
constexpr std::size_t kEntryColony = 9;
constexpr std::size_t kEntryOutpost = 10;
constexpr std::size_t kEntryUp = 11;
constexpr std::size_t kEntryDown = 12;
constexpr std::size_t kEntryTrack = 13;
constexpr std::size_t kEntryReturn = 14;
constexpr std::size_t kEntryStars = 15;    // 15..25
constexpr std::size_t kEntryPlanets = 26;  // 26 + climate * 5 + size

// H string numbers (docs/re/planets-list.md "Texts"): printf formats of the rows.
constexpr std::size_t kHFood = 0x141;
constexpr std::size_t kHPenalty = 0x142;
constexpr std::size_t kHMaxPop = 0x143;
constexpr std::size_t kHMinerals = 0x152;
constexpr std::size_t kHBlackHole = 0x145;
constexpr std::size_t kHUnexplored = 0x94;

constexpr std::int32_t kColumnPlanet = 61;
constexpr std::int32_t kColumnClimate = 140;
constexpr std::int32_t kColumnGravity = 217;
constexpr std::int32_t kColumnMinerals = 311;
constexpr std::int32_t kColumnSize = 386;
constexpr std::int32_t kNameWidth = 86;     // the planet name is fitted to this width
constexpr std::int32_t kClimateWidth = 65;  // and the climate word to this one

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// The text colours of a row (docs/re/planets-list.md "Text colours"): `owner` is the colour number of the empire that
// has a colony on the planet; state 0 normal, 1 pointer on the row, 2 pointer on a row that cannot be reached.
Colours row_colours(std::optional<std::uint8_t> owner, int state) {
    std::uint8_t a = 0;
    std::uint8_t c = 0;
    std::uint8_t two = 0;
    if (owner) {
        const auto base = static_cast<std::uint8_t>(0xCF + 6 * *owner);
        a = base;
        c = static_cast<std::uint8_t>(base + (state == 0 ? 4 : state == 1 ? 5 : 3));
        two = static_cast<std::uint8_t>(base + (state == 0 ? 2 : state == 1 ? 3 : 1));
    } else if (state == 0) {
        a = 0x40;
        c = 0x41;
        two = 0x43;
    } else if (state == 1) {
        a = 0x40;
        c = 0xFF;
        two = 0x42;
    } else {
        a = 0;
        c = 0x8A;
        two = 0x40;
    }
    Colours colours{};
    colours[0] = a;
    for (std::size_t i = 1; i < colours.size(); ++i) {
        colours[i] = c;
    }
    colours[2] = two;
    return colours;
}

render::TextStyle make_style(std::size_t font, const Colours& colours) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = 0;  // no outline or shadow on this screen (captures)
    return s;
}

// The original's fitted font: from `font` and spacing `spacing` the spacing shrinks to 1, then the next smaller font
// restarts at the full spacing, until the text is narrower than `width`; the last font tried is the smallest allowed.
render::TextStyle fitted_style(const render::FontSet& fonts, const Colours& colours, std::string_view text,
                               std::size_t font, std::int32_t spacing, std::int32_t width, std::size_t min_font) {
    render::TextStyle style = make_style(font, colours);
    std::int32_t s = spacing;
    for (;;) {
        style.hspace = s;
        if (render::text_width(fonts, style, text) < width) {
            return style;
        }
        --s;
        if (s < 1) {
            if (style.font <= min_font) {
                return style;
            }
            --style.font;
            s = spacing;
        }
    }
}

// Centred print: the string's left edge is `x` minus half its width (integer), `y` is the top of the glyphs.
void text_centered_print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                         std::int32_t y, std::string_view text) {
    const std::int32_t left = x - render::text_width(fonts, style, text) / 2;
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {left, y}, text, clip ? &*clip : nullptr);
}

std::int32_t face_height(const render::FontSet& fonts, std::size_t font) {
    return fonts.faces[font].height;
}

void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

std::string format_h(const PlanetsListTexts& texts, std::size_t number, std::int32_t value) {
    return format_game_text(texts.h_string(number), std::array<FormatArg, 1>{value});
}

std::string format_name_line(std::string_view label) {
    return std::format("({})", label);
}

// One row (docs/re/planets-list.md "Rows"): `r` is the visible row, `p` the listed planet.
void draw_row(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListPlanet& p, std::size_t r, bool hover) {
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t y0 = kPlanetRowTop + kPlanetRowDelta[r];
    const std::optional<std::uint8_t> owner =
        p.colony_owner != sim::kNoColonyOwner ? std::optional<std::uint8_t>{p.colony_colour} : std::nullopt;
    const Colours colours = row_colours(owner, hover ? 1 : 0);

    // The planet picture, centred in the cell's 86 x 25 box.
    const std::size_t key = static_cast<std::size_t>(p.climate) * 5 + std::min<std::size_t>(p.size, 4);
    if (const auto pic = art.planets.find(key); pic != art.planets.end() && pic->second) {
        const render::Size size = pic->second->size;
        draw_sprite(surface, pic->second, {kPlanetFieldLeft + (86 - size.w) / 2, y0 + 6 + (25 - size.h) / 2});
    }

    // Special line, name and the owner / guardian line, clipped to the name column.
    surface.set_clip({kPlanetFieldLeft, y0, 104, y0 + kPlanetRowDelta[r + 1]});
    if (p.special != 0) {
        text_centered_print(surface, fonts, make_style(1, colours), kColumnPlanet, y0,
                            art.texts.e_string(kPlanetSpecialWordBase + p.special));
    }
    const std::int32_t h2 = face_height(fonts, 2);
    const render::TextStyle name_style = fitted_style(fonts, colours, p.name, 2, 2, kNameWidth, 1);
    text_centered_print(surface, fonts, name_style, kColumnPlanet, y0 + 50 - 2 * face_height(fonts, name_style.font),
                        p.name);
    if (owner || p.guarded) {
        const render::TextStyle small = make_style(1, colours);
        text_centered_print(surface, fonts, small, kColumnPlanet, y0 + 50 - face_height(fonts, 1) - 2,
                            format_name_line(p.colony_label));
    }
    surface.clear_clip();

    // The four facts columns share one baseline.
    const std::int32_t base = y0 + (50 - 2 * h2) / 2 - 4;
    const std::string climate = art.texts.e_string(kPlanetClimateWords[std::min<std::size_t>(p.climate, 9)]);
    const render::TextStyle climate_style = fitted_style(fonts, colours, climate, 2, 2, kClimateWidth, 1);
    text_centered_print(surface, fonts, climate_style, kColumnClimate, base, climate);
    text_centered_print(surface, fonts, make_style(1, colours), kColumnClimate,
                        base + face_height(fonts, climate_style.font) + 4, format_h(art.texts, kHFood, p.food));

    const std::string gravity = art.texts.e_string(kPlanetGravityWords[std::min<std::size_t>(p.gravity, 2)]);
    const render::TextStyle font2 = make_style(2, colours);
    if (p.gravity_penalty == 0) {
        text_centered_print(surface, fonts, font2, kColumnGravity, base + h2 / 2, gravity);
    } else {
        text_centered_print(surface, fonts, font2, kColumnGravity, base, gravity);
        text_centered_print(surface, fonts, make_style(1, colours), kColumnGravity, base + h2 + 4,
                            format_h(art.texts, kHPenalty, p.gravity_penalty));
    }

    text_centered_print(surface, fonts, font2, kColumnMinerals, base,
                        art.texts.e_string(kPlanetMineralWords[std::min<std::size_t>(p.richness, 4)]));
    text_centered_print(surface, fonts, make_style(1, colours), kColumnMinerals, base + h2 + 4,
                        format_h(art.texts, kHMinerals, p.minerals));
    text_centered_print(surface, fonts, font2, kColumnSize, base,
                        art.texts.e_string(kPlanetSizeWords[std::min<std::size_t>(p.size, 4)]));
    text_centered_print(surface, fonts, make_style(1, colours), kColumnSize, base + h2 + 4,
                        format_h(art.texts, kHMaxPop, p.max_population));
}

// The thumb of the scroll bar: the original's Maxima rule keeps its centre value between h/2 and the track length
// minus h/2; its top is the track length minus the centre value minus h/2 below the track's top.
void draw_thumb(Surface& surface, const PlanetsListArt& art, std::size_t count, std::int32_t centre) {
    const std::int32_t h = planets_thumb_height(count);
    const std::int32_t half = h / 2;
    centre = std::clamp(centre, half, kPlanetTrackLength - half);
    const std::int32_t pos = kPlanetTrackLength - (centre + half);
    surface.set_clip({421, 37, 431, 444});
    // Ten vertical lines whose colour steps 150, 149, 149, 148 ... down to 145 (x 423..432; the clip cuts the last).
    std::int32_t colour = 150;
    for (std::int32_t i = 0; i < 10; ++i) {
        const std::int32_t x = 423 + i;
        for (std::int32_t y = pos + 38; y <= pos + h + 37; ++y) {
            if (surface.clip() && x <= surface.clip()->x2 && y >= surface.clip()->y1 && y <= surface.clip()->y2) {
                surface.pixels().put({x, y}, static_cast<std::uint8_t>(colour));
            }
        }
        if (i % 2 == 0) {
            --colour;
        }
    }
    surface.clear_clip();
    draw_sprite(surface, art.track, kPlanetTrackAt);
}

}  // namespace

render::Point map_star_at(const sim::PlanetsListView& view, std::size_t index) {
    constexpr std::int32_t kScaleX = 1000 * 506 / 180;
    constexpr std::int32_t kScaleY = 1000 * 400 / 116;
    const sim::PlanetsMapStar& star = view.stars[index];
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    return {kPlanetMapBox.x + (star.x * 1000 / scale) * 10 / kScaleX,
            kPlanetMapBox.y + (star.y * 1000 / scale) * 10 / kScaleY};
}

namespace {

void draw_map(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view) {
    surface.set_clip({kPlanetMapBox.x, kPlanetMapBox.y, kPlanetMapBox.x + kPlanetMapBox.w - 1,
                      kPlanetMapBox.y + kPlanetMapBox.h - 1});
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const render::Point c = map_star_at(view, i);
        draw_sprite(surface, art.map_stars[std::min<std::size_t>(view.stars[i].marker, art.map_stars.size() - 1)],
                    {c.x - 2, c.y - 2});
    }
    surface.clear_clip();
}

// The frame around the scanned star and its name under the map (docs/re/planets-list.md "Scanned star").
void draw_scanned(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view, std::int32_t index) {
    if (index < 0 || static_cast<std::size_t>(index) >= view.stars.size()) {
        return;
    }
    const sim::PlanetsMapStar& star = view.stars[static_cast<std::size_t>(index)];
    const auto [cx, cy] = map_star_at(view, static_cast<std::size_t>(index));
    const auto colour = static_cast<std::uint8_t>(star.home_colour >= 0 ? star.home_colour * 6 + 0xD4 : 0xE2);
    auto& fb = surface.pixels();
    for (std::int32_t d = -4; d <= 4; ++d) {
        fb.put({cx + d, cy - 4}, colour);
        fb.put({cx + d, cy + 4}, colour);
        fb.put({cx - 4, cy + d}, colour);
        fb.put({cx + 4, cy + d}, colour);
    }
    if (!art.fonts) {
        return;
    }
    // Black holes are named in red, unexplored stars "unexplored", the others by their name, all centred under the map.
    std::string text = star.name;
    Colours colours{0x40, 0xFF, 0x43, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    if (star.black_hole) {
        text = art.texts.h_string(kHBlackHole);
        colours = {0xCF, 0xD3, 0xD2, 0xD3, 0xD3, 0xD3, 0xD3, 0xD3};
    } else if (!star.explored) {
        text = art.texts.h_string(kHUnexplored);
    }
    text_centered_print(surface, *art.fonts, make_style(2, colours), kPlanetScanTextAt.x,
                        kPlanetScanTextAt.y + (face_height(*art.fonts, 2) + 2) / 2, text);
}

}  // namespace

std::string PlanetsListTexts::e_string(std::size_t number) const {
    if (!e) {
        return {};
    }
    auto s = e->at(number);
    return s ? std::string{*s} : std::string{};
}

std::string PlanetsListTexts::h_string(std::size_t number) const {
    if (!h) {
        return {};
    }
    auto s = h->at(number);
    return s ? std::string{*s} : std::string{};
}

std::int32_t planets_thumb_height(std::size_t count) noexcept {
    const auto n = static_cast<std::int32_t>(count);
    if (n < kPlanetVisible) {
        return kPlanetTrackLength;
    }
    return (kPlanetVisible * kPlanetTrackLength + kPlanetVisible - 1) / n;
}

void planets_list_bar_frame(PlanetsListState& state) {
    const auto total = static_cast<std::int32_t>(state.list.order.size());
    const std::int32_t h = planets_thumb_height(state.list.order.size());
    const std::int32_t half = h / 2;
    // The row that belongs to a position value: the track length less the thumb's centre, in tenths of the per-row
    // step.
    const auto first_item = [&]() {
        if (total <= 0) {
            return std::int32_t{0};
        }
        std::int32_t f = (kPlanetTrackLength - (half + state.thumb)) * 10 /
                         static_cast<std::int16_t>(kPlanetTrackLength * 10 / total);
        if (total < kPlanetVisible + f ||
            (kPlanetVisible < total && kPlanetTrackLength <= h + (kPlanetTrackLength - (state.thumb + half)))) {
            f = total - kPlanetVisible;
        }
        return std::max<std::int32_t>(f, 0);
    };
    const auto clamp_thumb = [&]() {
        if (kPlanetTrackLength < state.thumb + half) {
            state.thumb = kPlanetTrackLength - half;
            return true;
        }
        if (state.thumb - half < 0) {
            state.thumb = half;
            return true;
        }
        return false;
    };
    bool commit = true;
    if (state.bar_prev != -1) {
        if (state.bar_prev == state.thumb || std::abs(state.thumb - state.bar_commit) <= half) {
            commit = false;
        } else {
            clamp_thumb();
            state.first = static_cast<std::size_t>(first_item());
        }
    }
    if (commit) {
        state.bar_prev = state.thumb;
        state.bar_commit = state.thumb;
    }
    if (clamp_thumb()) {
        state.first = static_cast<std::size_t>(first_item());
        state.bar_prev = state.thumb;
        state.bar_commit = state.thumb;
    }
}

PlanetsListState planets_list_initial_state(const sim::PlanetsListView& view) {
    PlanetsListState s;
    s.list.refilter(view, s.filters, s.sort);
    s.thumb = kPlanetTrackLength - planets_thumb_height(s.list.order.size()) / 2;
    planets_list_bar_frame(s);
    return s;
}

void planets_list_scroll(PlanetsListState& state, std::int32_t rows) {
    const auto total = static_cast<std::int32_t>(state.list.order.size());
    if (total <= kPlanetVisible) {
        return;
    }
    const std::int32_t h = planets_thumb_height(state.list.order.size());
    const std::int32_t half = h / 2;
    state.thumb = std::clamp(state.thumb, half, kPlanetTrackLength - half);
    const std::int32_t step = kPlanetTrackLength / total;
    auto first = static_cast<std::int32_t>(state.first);
    for (std::int32_t i = 0; i < std::abs(rows); ++i) {
        if (rows > 0) {
            ++first;
            if (first > total - kPlanetVisible) {
                first = total - kPlanetVisible;
                state.thumb = half;
            } else {
                state.thumb -= step;
            }
        } else {
            --first;
            if (first <= 0) {
                first = 0;
                state.thumb = std::clamp(kPlanetTrackLength + half, half, kPlanetTrackLength - half);
            } else {
                state.thumb += step;
            }
        }
    }
    state.first = static_cast<std::size_t>(first);
    // The original's one-row scroll routines also store the new position as the bar's previous and committed one.
    state.bar_prev = state.thumb;
    state.bar_commit = state.thumb;
}

namespace {

// After a restriction changed: the first row is pulled back so that a full page shows, with the original's thumb value.
void fix_first_row(PlanetsListState& state) {
    const auto total = static_cast<std::int32_t>(state.list.order.size());
    if (total < kPlanetVisible) {
        state.first = 0;
    } else if (total < static_cast<std::int32_t>(state.first) + kPlanetVisible) {
        state.first = static_cast<std::size_t>(total - kPlanetVisible);
        const std::int32_t ratio = static_cast<std::int32_t>(state.first) * 1000 / total;
        state.thumb = kPlanetTrackLength - ratio * kPlanetTrackLength / 1000;
    }
}

}  // namespace

bool planets_list_show_star(PlanetsListState& state, const sim::PlanetsListView& view, std::size_t star) {
    const auto& order = state.list.order;
    const auto it =
        std::find_if(order.begin(), order.end(), [&](std::size_t i) { return view.planets[i].star == star; });
    if (it == order.end()) {
        return false;  // the original shows a message box instead
    }
    const auto total = static_cast<std::int32_t>(order.size());
    const auto index = static_cast<std::int32_t>(it - order.begin());
    // The original sets the first row to the planet's place and the position by its own formula; the next drawing pass
    // of the bar (planets_list_bar_frame) clamps the position and moves the row with it.
    state.first = static_cast<std::size_t>(index);
    state.thumb = kPlanetTrackLength - (kPlanetTrackLength / total + 1) * index;
    planets_list_bar_frame(state);
    return true;
}

void planets_list_toggle_filter(PlanetsListState& state, const sim::PlanetsListView& view, PlanetsFilter filter) {
    bool* flag = nullptr;
    switch (filter) {
        case PlanetsFilter::no_enemy:
            flag = &state.filters.no_enemy;
            break;
        case PlanetsFilter::normal_gravity:
            flag = &state.filters.normal_gravity;
            break;
        case PlanetsFilter::non_hostile:
            flag = &state.filters.non_hostile;
            break;
        case PlanetsFilter::mineral_rich:
            flag = &state.filters.mineral_rich;
            break;
        case PlanetsFilter::in_range:
            flag = &state.filters.in_range;
            break;
    }
    *flag = !*flag;
    if (state.list.refilter(view, state.filters, state.sort)) {
        state.scanned_star = -1;  // the original forgets the scanned star when the list is replaced
    }
    fix_first_row(state);
}

void planets_list_set_sort(PlanetsListState& state, const sim::PlanetsListView& view, sim::PlanetsSort sort) {
    if (state.sort == sort) {
        return;
    }
    state.sort = sort;
    state.list.resort(view, sort);
    state.scanned_star = -1;
}

Expected<std::shared_ptr<const PlanetsListArt>, std::string> load_planets_list_art(Assets& assets,
                                                                                   const sim::PlanetsListView& view) {
    auto art = std::make_shared<PlanetsListArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("planets list: {}", what);
        }
    };
    const auto load = [&](std::size_t entry, std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(kPlntsum, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    if (auto picture = assets.picture(kPlntsum, 0)) {
        art->palette = (*picture)->palette;
    } else {
        fail(picture.error());
    }
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->background = load(0);
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        art->sort_normal[i] = load(kEntrySort + i, 0);
        art->sort_selected[i] = load(kEntrySort + i, 1);
    }
    for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
        art->filter_off[i] = load(kEntryFilter + i, 0);
        art->filter_on[i] = load(kEntryFilter + i, 1);
    }
    for (std::size_t f = 0; f < 3; ++f) {
        art->colony_button[f] = load(kEntryColony, f);
        art->outpost_button[f] = load(kEntryOutpost, f);
    }
    art->up = load(kEntryUp);
    art->down = load(kEntryDown);
    art->track = load(kEntryTrack);
    art->return_button = load(kEntryReturn);
    for (std::size_t i = 0; i < art->map_stars.size(); ++i) {
        art->map_stars[i] = load(kEntryStars + i);
    }
    for (const sim::PlanetsListPlanet& p : view.planets) {
        const std::size_t key = static_cast<std::size_t>(p.climate) * 5 + std::min<std::size_t>(p.size, 4);
        if (!art->planets.contains(key)) {
            art->planets[key] = load(kEntryPlanets + key);
        }
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    if (auto e = assets.e_strings()) {
        art->texts.e = *e;
    } else {
        fail(e.error());
    }
    if (auto h = assets.h_strings()) {
        art->texts.h = *h;
    } else {
        fail(h.error());
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const PlanetsListArt>{std::move(art)};
}

void draw_planets_list(Surface& surface, const PlanetsListArt& art, const sim::PlanetsListView& view,
                       const PlanetsListState& state) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    draw_sprite(surface, art.background, {0, 0});

    // The buttons: sort priority, restrictions, the scroll arrows and RETURN.
    for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
        const bool on = static_cast<std::size_t>(state.sort) == i;
        draw_sprite(surface, on ? art.sort_selected[i] : art.sort_normal[i], {kPlanetSortX[i], kPlanetSortY});
    }
    const std::array<bool, kPlanetFilterCount> filters{state.filters.no_enemy, state.filters.normal_gravity,
                                                       state.filters.non_hostile, state.filters.mineral_rich,
                                                       state.filters.in_range};
    for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
        draw_sprite(surface, filters[i] ? art.filter_on[i] : art.filter_off[i], {kPlanetFilterX, kPlanetFilterY[i]});
    }
    draw_sprite(surface, art.up, kPlanetUpAt);
    draw_sprite(surface, art.down, kPlanetDownAt);
    draw_sprite(surface, art.return_button, kPlanetReturnAt);

    draw_map(surface, art, view);
    draw_scanned(surface, art, view, state.scanned_star);
    draw_thumb(surface, art, state.list.order.size(), state.thumb);

    if (art.fonts) {
        for (std::size_t r = 0; r < kPlanetRows; ++r) {
            const std::size_t at = state.first + r;
            if (at >= state.list.order.size()) {
                break;
            }
            draw_row(surface, art, view.planets[state.list.order[at]], r,
                     static_cast<std::int32_t>(r) == state.hover_row);
        }
    }

    // The SEND buttons: the colony ship button is chosen when a colony ship could be sent, the outpost one is then only
    // available when outposts could be sent too (docs/re/planets-list.md "Buttons").
    const bool any = !state.list.order.empty();
    std::size_t colony = 0;
    std::size_t outpost = 0;
    if (any) {
        if (view.colony_ship) {
            colony = 2;
            outpost = view.outpost_ship ? 1 : 0;
        } else if (view.outpost_ship) {
            outpost = 2;
        }
    }
    draw_sprite(surface, art.colony_button[colony], kPlanetColonyButtonAt);
    draw_sprite(surface, art.outpost_button[outpost], kPlanetOutpostButtonAt);
}

PlanetsListScreen::PlanetsListScreen(sim::PlanetsListView view, std::shared_ptr<const PlanetsListArt> art)
    : view_(std::move(view)), art_(std::move(art)), state_(planets_list_initial_state(view_)) {}

Transition PlanetsListScreen::handle(const InputEvent& event) {
    Transition transition = handle_event(event);
    planets_list_bar_frame(state_);  // the original's bar is drawn (and settled) once per input pass
    return transition;
}

Transition PlanetsListScreen::handle_event(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            return Transition::pop();
        }
        if (event.key == Key::up || event.key == Key::down || event.key == Key::page_up ||
            event.key == Key::page_down) {
            const std::int32_t step = event.key == Key::up        ? -1
                                      : event.key == Key::down    ? 1
                                      : event.key == Key::page_up ? -kPlanetVisible
                                                                  : kPlanetVisible;
            planets_list_scroll(state_, step);
        }
        // The digits 1..5 switch the restrictions (the keys of the original; verified), '-' and '+' scroll up and down.
        if (event.key == Key::character && event.character >= '1' && event.character <= '5') {
            planets_list_toggle_filter(state_, view_,
                                       static_cast<PlanetsFilter>(static_cast<std::size_t>(event.character - '1')));
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        const std::int32_t previous_row = state_.hover_row;
        state_.hover_row = -1;
        if (event.pos.x >= kPlanetFieldLeft && event.pos.x <= kPlanetFieldRight) {
            for (std::size_t r = 0; r < kPlanetRows; ++r) {
                if (event.pos.y >= kPlanetFieldTop + kPlanetRowDelta[r] &&
                    event.pos.y <= kPlanetFieldBottom + kPlanetRowDelta[r] &&
                    state_.first + r < state_.list.order.size()) {
                    state_.hover_row = static_cast<std::int32_t>(r);
                }
            }
        }
        if (state_.hover_row >= 0 && state_.hover_row != previous_row) {
            const auto& row =
                view_.planets[state_.list.order[state_.first + static_cast<std::size_t>(state_.hover_row)]];
            state_.scanned_star = row.star;
        }
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        const auto rect_of = [](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
            return s ? render::Rect{at.x, at.y, s->size.w, s->size.h} : render::Rect{};
        };
        if (rect_of(art_->return_button, kPlanetReturnAt).contains(event.pos)) {
            return Transition::pop();
        }
        if (rect_of(art_->up, kPlanetUpAt).contains(event.pos)) {
            planets_list_scroll(state_, -1);
        } else if (rect_of(art_->down, kPlanetDownAt).contains(event.pos)) {
            planets_list_scroll(state_, 1);
        }
        for (std::size_t i = 0; i < view_.stars.size(); ++i) {
            const render::Point at = map_star_at(view_, i);
            if (event.pos.x >= at.x - 2 && event.pos.x <= at.x + 3 && event.pos.y >= at.y - 2 &&
                event.pos.y <= at.y + 3) {
                state_.scanned_star = static_cast<std::int32_t>(i);  // a click on a star scans it ...
                if (state_.list.order.size() > kPlanetVisible) {
                    planets_list_show_star(state_, view_, i);  // ... and scrolls the list to it
                }
                break;
            }
        }
        for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
            if (rect_of(art_->sort_normal[i], {kPlanetSortX[i], kPlanetSortY}).contains(event.pos)) {
                planets_list_set_sort(state_, view_, static_cast<sim::PlanetsSort>(i));
            }
        }
        for (std::size_t i = 0; i < kPlanetFilterCount; ++i) {
            if (rect_of(art_->filter_off[i], {kPlanetFilterX, kPlanetFilterY[i]}).contains(event.pos)) {
                planets_list_toggle_filter(state_, view_, static_cast<PlanetsFilter>(i));
            }
        }
    }
    return Transition::stay();
}

void PlanetsListScreen::draw(Surface& surface) {
    draw_planets_list(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
