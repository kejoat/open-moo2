// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leaders_screen.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "leaders_parts.hpp"
#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/fleets_panel.hpp"
#include "openmoo2/ui/leader_titles.hpp"
#include "openmoo2/ui/map_values.hpp"

namespace openmoo2::ui {

namespace leaders_parts {

// A text style with black outline when asked for.
render::TextStyle make_style(std::size_t font, const Colours& colours, std::int32_t spacing, unsigned outline) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = outline;
    s.outline_colour = 0;
    s.hspace = spacing;
    return s;
}

// The original's fitted font (docs/re/planets-list.md "Fitted font"): spacing down to 1, then the next smaller font.
render::TextStyle fitted_style(const render::FontSet& fonts, const Colours& colours, std::string_view text,
                               std::size_t font, std::int32_t spacing, std::int32_t width, std::size_t min_font,
                               unsigned outline) {
    render::TextStyle style = make_style(font, colours, spacing, outline);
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

// Text at a point, right-aligned to it, or centred on it; within the surface's clip.
void print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
           std::int32_t y, std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {x, y}, text, clip ? &*clip : nullptr);
}

void print_right(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                 std::int32_t y, std::string_view text) {
    print(surface, fonts, style, x + 1 - render::text_width(fonts, style, text), y, text);
}

void print_centered(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                    std::int32_t y, std::string_view text) {
    print(surface, fonts, style, x - render::text_width(fonts, style, text) / 2, y, text);
}

// Draws a picture that may be missing.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// The scroll thumb of the ship grid (the bar picture's own thumb fills the track while three rows are enough): the same
// colour steps as the fleets screen's. The track's picture is drawn over it and leaves nothing of it to see: the
// original's fault. `visible` draws it in the track's channel afterwards, in the fleets screen's blue.
void draw_thumb(Surface& surface, const LeadersArt& art, const ScrollBar& scroll, std::int32_t dx, bool visible) {
    render::Rect bar = kLeaderScrollBar;
    bar.x += dx;
    bar.h = scroll.track;
    const std::int32_t h = scroll.height();
    const std::int32_t offset = scroll.top();
    std::int32_t colour = 166;
    for (std::int32_t k = 0; k < 12; ++k) {
        for (std::int32_t y = bar.y + offset + 1; y <= std::min(bar.y + offset + h, bar.y + bar.h); ++y) {
            surface.pixels().put({bar.x + 1 + k, y}, static_cast<std::uint8_t>(colour));
        }
        colour -= k % 2 == 0 ? 1 : 0;
    }
    if (art.thumb && bar.h > kLeaderScrollBar.h) {
        draw_tall_sprite(surface, *art.thumb, {bar.x, bar.y},
                         {.before = 62, .first = 50, .last = 62, .count = bar.h - kLeaderScrollBar.h});
    } else {
        draw_sprite(surface, art.thumb, {bar.x, bar.y});
    }
    if (visible) {
        constexpr std::array<formats::Vga6, 4> kBlue{{{0, 0, 55}, {0, 0, 45}, {3, 2, 34}, {0, 0, 27}}};
        constexpr std::int32_t kChannel = 2;  // its first column, two for each colour
        const ColourFinder finder(surface.palette());
        const std::int32_t top = bar.y + std::max(offset, kChannel);
        const std::int32_t bottom = bar.y + std::min(offset + h, bar.h - 1);
        for (std::size_t k = 0; k < kBlue.size(); ++k) {
            surface.pixels().fill_rect(
                {bar.x + kChannel + 2 * static_cast<std::int32_t>(k), top, 2, std::max(bottom - top, 1)},
                finder.closest(kBlue[k]));
        }
    }
}

}  // namespace leaders_parts

using namespace leaders_parts;

namespace {

constexpr std::string_view kOfficer = "OFFICER.LBX";
// Entries of OFFICER.LBX (docs/re/leaders-screen.md "Pictures").
constexpr std::size_t kEntryBackground = 0;
constexpr std::size_t kEntryFleetBox = 1;
constexpr std::size_t kEntryColonyBox = 2;
constexpr std::size_t kEntryColonyTab = 3;
constexpr std::size_t kEntryShipTab = 4;
constexpr std::size_t kEntryScrollUp = 5;
constexpr std::size_t kEntryScrollDown = 6;
constexpr std::size_t kEntryPrev = 7;
constexpr std::size_t kEntryNext = 8;
constexpr std::size_t kEntryHire = 9;
constexpr std::size_t kEntryPool = 10;
constexpr std::size_t kEntryDismiss = 11;
constexpr std::size_t kEntryReturn = 12;
constexpr std::size_t kEntryCancel = 13;
constexpr std::size_t kEntrySelectedBox = 14;
constexpr std::size_t kEntryThumb = 16;
constexpr std::size_t kEntryHireBar = 17;
constexpr std::size_t kEntryDullHire = 18;
constexpr std::size_t kEntryDullPool = 19;
constexpr std::size_t kEntryDullDismiss = 20;
constexpr std::size_t kEntryPortrait = 21;       // + record
constexpr std::size_t kEntryDarkPortrait = 143;  // + record
constexpr std::size_t kEntrySkillIcons = 88;     // + skill / 2
constexpr std::size_t kEntrySmallIcons = 115;    // + fleet picture (colours 0..7, owner 8, monsters 9..14)
constexpr std::size_t kEntryMapStars = 130;      // + marker class

// H string numbers.
constexpr std::size_t kHToHire = 0x108;
constexpr std::size_t kHMaint = 0x109;
constexpr std::size_t kHNoMaint = 0x10A;
constexpr std::size_t kHPool = 0x10B;
constexpr std::size_t kHMoving = 0x10C;
constexpr std::size_t kHForHire = 0x10D;
constexpr std::size_t kHPrice = 0x121;  // HIRE mode: cost and upkeep of the leader under the pointer
constexpr std::size_t kHPriceNoUpkeep = 0x129;
constexpr std::size_t kHEta = 0x12F;
constexpr std::size_t kHStarLeaderEta1 = 0x92;
constexpr std::size_t kHStarLeaderEta = 0x93;
constexpr std::size_t kHUnknownStar = 0x94;  // the scanned star line of a star the viewer knows nothing about
// E string numbers: the rank names (ship officers 776.., colony leaders 782..).
constexpr std::size_t kEShipRank = 776;
constexpr std::size_t kEColonyRank = 782;

std::int32_t face_height(const render::FontSet& fonts, std::size_t font) {
    return fonts.faces[font].height;
}

std::int32_t face_default_spacing(const render::FontSet& fonts, std::size_t font) {
    return fonts.faces[font].hspace;
}

std::string format_h(const LeadersTexts& texts, std::size_t number, std::int32_t value) {
    return format_game_text(texts.h_string(number), std::array<FormatArg, 1>{value});
}

// One panel (docs/re/leaders-screen.md "Panels"): `s` is the panel number, `kind` 0 ship officers, 1 colony leaders.
void draw_panel_text(Surface& surface, const LeadersArt& art, const sim::LeaderRow& row, std::size_t s,
                     std::size_t kind, bool hover, std::string_view unit, const LeadersLayout& layout,
                     const std::string& sign) {
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t growth = layout.rows_growth;
    const std::int32_t top = layout.leader_field(s).y;
    const std::int32_t y = top + 4;
    constexpr std::int32_t kLeft = 92;
    const std::int32_t row_width = 204 + growth;
    const Colours& base = hover ? kHover : kNormal;
    Colours later = base;  // after the cost lines the original sets colour slot 0 to 0x3D for everything that follows
    later[0] = 0x3D;

    // The name: rank word, a space and the record's name, centred in 160 pixels (more in a wider row) from x 114.
    const std::string name = leader_rank_name(art.texts, row, kind);
    const render::TextStyle name_style = make_style(3, base, 1, 4);
    print(surface, fonts, name_style, (160 + growth - render::text_width(fonts, name_style, name)) / 2 + 22 + kLeft, y,
          name);

    // The cost lines (font 0, colour 0x3B in slot 0), right-aligned at the panel's right edge.
    Colours cost_colours = base;
    cost_colours[0] = 0x3B;
    const render::TextStyle small = make_style(0, cost_colours, 1);
    const std::int32_t right = kLeft + row_width - 2;
    const std::int32_t small_height = face_height(fonts, 0);
    if (row.status == 4) {
        const std::string label = art.texts.h_string(kHToHire);
        const std::int32_t w = render::text_width(fonts, small, label);
        print_right(surface, fonts, small, right, y, std::format("{} {}", row.cost, unit));
        print(surface, fonts, small, right - w, y + small_height, label);
    } else {
        const std::string label = art.texts.h_string(kHMaint);
        const std::int32_t w = render::text_width(fonts, small, label);
        const std::string value =
            row.upkeep == 0 ? art.texts.h_string(kHNoMaint) : std::format("{} {}", row.upkeep, unit);
        print(surface, fonts, small, right - w, y, value);
        print(surface, fonts, small, right - w, y + small_height, label);
    }

    // The status line under the portrait, fitted to 74 pixels: font 2, colour slot 0 = 0x3D.
    std::string status;
    Colours status_colours = later;
    switch (row.status) {
        case 0:
            status = art.texts.h_string(kHPool);
            break;
        case 2:
            status = art.texts.h_string(kHMoving);
            break;
        case 1:
            status = row.place;
            break;
        case 4:
            // The original prints 30 less the age, the lifetime of its offers; a mod's can be another (#2117).
            status = format_h(art.texts, kHForHire, art.rules.offer_lifetime + 1 - row.timer);
            status_colours = kRed;
            break;
        default:  // 5: a hero who waits at a star; the original lists him when a save names an empire there
            break;
    }
    if (!status.empty()) {
        const render::TextStyle style = fitted_style(fonts, status_colours, status, 2, 2, 74, 1, 4);
        const std::int32_t h = face_height(fonts, style.font);
        const std::int32_t offset = std::min(0, 12 - (h + 12) / 2);
        print_centered(surface, fonts, style, 8 + 83 / 2, top + 96 + 1 + offset, status);
    }

    // A leader on the way shows its arrival turns on the portrait, boxed by four lines (docs/re/leaders-screen.md).
    if (row.status == 1 && row.timer > 0) {
        const render::TextStyle eta_style = make_style(2, kRed, face_default_spacing(fonts, 2), 5);
        const std::string text = format_h(art.texts, kHEta, row.timer);
        const std::int32_t h = face_height(fonts, 2);
        const std::int32_t w = render::text_width(fonts, eta_style, text);
        const std::int32_t x = 8 + 83 / 2 - w / 2;
        const std::int32_t ty = top + 45 - h / 2;
        print(surface, fonts, eta_style, x, ty, text);
        const auto line_at = [&](std::int32_t ly, std::uint8_t colour) {
            for (std::int32_t lx = x; lx <= x + w; ++lx) {
                surface.pixels().put({lx, ly}, colour);
            }
        };
        line_at(ty - 4, 0x81);
        line_at(ty - 3, 0x4B);
        line_at(ty + h, 0x4B);
        line_at(ty + h + 1, 0x81);
    }

    // The Remake's sign for a technology that is new to the empire (#1009): in the lower left corner of the portrait,
    // where the shoulder is, with a black rim, so that it does not live by its colour.
    if (!sign.empty()) {
        const std::size_t font = access_look().large_boxes ? 3 : 2;
        const render::Rect portrait = layout.portrait_field(s);
        print(surface, fonts, make_style(font, kHover, 1, 5), portrait.x + kGiftSignAt.x,
              portrait.y + kGiftSignAt.y - face_height(fonts, font), sign);
    }

    // The skill lines: icon, name and value, 17 pixels apart.
    draw_leader_skill_lines(surface, fonts, art.texts, art.rules, art.skill_icons, row.skills, {kLeft, y + 16},
                            row_width, later);
}

// A 12 x 12 frame around a star of the small map.
void draw_box(Surface& surface, render::Point centre, std::uint8_t colour) {
    auto& fb = surface.pixels();
    for (std::int32_t d = -5; d <= 5; ++d) {
        fb.put({centre.x + d, centre.y - 5}, colour);
        fb.put({centre.x + d, centre.y + 6}, colour);
    }
    for (std::int32_t d = -5; d <= 6; ++d) {
        fb.put({centre.x - 5, centre.y + d}, colour);
        fb.put({centre.x + 5, centre.y + d}, colour);
    }
}

// The star's line (colony page: the displayed star; under the map: the scanned one): the name, with the viewer's
// colony leader at the star as "name (leader)" or, while it is still on the way, the arrival text.
std::string star_text(const LeadersArt& art, const sim::LeadersStar& star) {
    if (star.leader.empty()) {
        return star.map.name;
    }
    const std::array<FormatArg, 3> args{std::string_view{star.map.name}, std::string_view{star.leader},
                                        star.leader_eta};
    return star.leader_eta <= 0
               ? std::format("{} ({})", star.map.name, star.leader)
               : format_game_text(art.texts.h_string(star.leader_eta == 1 ? kHStarLeaderEta1 : kHStarLeaderEta), args);
}

// Whether the player knows a star by name: visited, seen through an ability, or a colony of his own or of an empire he
// has met stands there.
bool star_known(const sim::LeadersView& view, std::size_t star) {
    if (view.fleets.star_facts.size() == view.stars.size()) {
        return view.fleets.star_facts[star].known;
    }
    return view.stars[star].map.explored || (star < view.has_colony.size() && view.has_colony[star]);
}

// The small map's star markers.
void draw_map(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersLayout& layout) {
    const render::Rect box = layout.map().box;
    surface.set_clip({box.x, box.y, box.x + box.w - 1, box.y + box.h - 1});
    // The marker colours come from the empire marks recomputed from the colonies (as the fleets screen does; the mark
    // byte in a save is only the last turn's).
    const bool recomputed = view.fleets.stars.size() == view.stars.size();
    const auto marker_of = [&](std::size_t i) {
        return recomputed ? view.fleets.stars[i].marker : view.stars[i].map.marker;
    };
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        const render::Point centre = leaders_star_at(view, i, layout);
        draw_sprite(surface, art.map_stars[std::min<std::size_t>(marker_of(i), art.map_stars.size() - 1)],
                    {centre.x - 2, centre.y - 2});
    }
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        draw_star_sign(surface, leaders_star_at(view, i, layout), marker_of(i));
    }
    surface.clear_clip();
}

}  // namespace

std::string leader_rank_name(const LeadersTexts& texts, const sim::LeaderRow& row, std::size_t kind) {
    return texts.e_string((kind == 0 ? kEShipRank : kEColonyRank) + std::min<std::size_t>(row.level, 5)) + " " +
           row.name;
}

std::string leader_full_name(const LeadersTexts& texts, const sim::LeaderRow& row, std::size_t kind) {
    std::string name = leader_rank_name(texts, row, kind);
    if (row.title.empty()) {
        return name;
    }
    return name +
           leader_title_joiner([&texts](std::size_t number) { return texts.h_string(number); }, row.record, row.title,
                               texts.language) +
           row.title;
}

std::string leader_skill_value(const sim::LeaderRules& rules, std::size_t skill, std::int32_t value) {
    const bool lone_sign = skill == 4 || skill == 5;  // the original's fault, see the header
    switch (rules.skills[skill][5]) {
        case 0:
            return std::format("{}%", value);
        case 1:
            return std::format("+{}", value);
        case 2:
            return std::format("+{}{}", value, lone_sign ? "" : "%");
        case 3:
            return std::format("-{}%", value);
        case 4:
            return std::format("-{}BC", value);
        case 5:
            return "+10BC";
        default:
            return "+15BC";
    }
}

void draw_leader_skill_lines(Surface& surface, const render::FontSet& fonts, const LeadersTexts& texts,
                             const sim::LeaderRules& rules,
                             const std::array<std::shared_ptr<const render::Sprite>, 27>& icons,
                             const std::vector<sim::LeaderSkillLine>& skills, render::Point at, std::int32_t width,
                             const std::array<std::uint8_t, formats::kFontColourSlots>& colours, std::int32_t pitch) {
    const render::TextStyle style = make_style(3, colours, 1, 4);
    std::int32_t line = at.y;
    for (const sim::LeaderSkillLine& skill : skills) {
        const auto& entry = rules.skills[skill.skill];
        draw_sprite(surface, icons[std::min<std::size_t>(skill.skill / 2, 26)], {at.x + 2, line - 4});
        print(surface, fonts, style, at.x + 2 + 22, line, texts.e_string(static_cast<std::size_t>(entry[4])) + " ");
        print_right(surface, fonts, style, at.x + width - 3, line, leader_skill_value(rules, skill.skill, skill.value));
        line += pitch;
    }
}

render::Point leaders_star_at(const sim::LeadersView& view, std::size_t index, const LeadersLayout& layout) {
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    const sim::LeadersStar& star = view.stars[index];
    const FleetsMapLayout map = layout.map();
    return {map.box.x + (star.map.x * 1000 / scale) * 10 / map.divisor_x,
            map.box.y + (star.map.y * 1000 / scale) * 10 / map.divisor_y};
}

// Texts of the data by number; empty when the table or entry is missing.
std::string LeadersTexts::e_string(std::size_t number) const {
    if (!e) {
        return {};
    }
    auto s = e->at(number);
    return s ? std::string{*s} : std::string{};
}

std::string LeadersTexts::h_string(std::size_t number) const {
    if (!h) {
        return {};
    }
    auto s = h->at(number);
    return s ? std::string{*s} : std::string{};
}

// The chosen star's box flashes: a step every 5 calls, turned round every 25; still in the calm look.
void leaders_advance_flash(LeadersState& state) noexcept {
    if (access_look().calm) {
        return;
    }
    ++state.flash_incr;
    if (state.flash_incr % 25 == 0) {
        state.flash_dir = -state.flash_dir;
        state.flash_incr = 0;
    }
    if (state.flash_incr % 5 == 0) {
        state.flash += state.flash_dir;
    }
}

// On entering: the capital's system, or the next star with a colony, and the first own fleet.
LeadersState leaders_initial_state(const sim::LeadersView& view) {
    LeadersState s;
    s.star = view.capital_star;
    // A lost capital: the next star with a colony (0x85BDD).
    const std::size_t count = view.has_colony.size();
    for (std::size_t k = 0; s.star >= 0 && k < count; ++k) {
        const std::size_t at = (static_cast<std::size_t>(view.capital_star) + k) % count;
        if (view.has_colony[at]) {
            s.star = static_cast<std::int16_t>(at);
            break;
        }
    }
    s.chosen = s.star;
    s.fleet_icon = view.fleets.first_own_icon();
    return s;
}

// All pictures of the screen, the fleet icons and the system boxes of the colony stars.
Expected<std::shared_ptr<const LeadersArt>, std::string> load_leaders_art(Assets& assets, const sim::LeadersView& view,
                                                                          const sim::LeaderRules& rules) {
    auto art = std::make_shared<LeadersArt>();
    art->running = assets.running_frames();
    art->rules = rules;
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("leaders screen: {}", what);
        }
    };
    // Whether a star or fleet of the map belongs to an empire beyond the eighth.
    const bool new_colours = fleets_show_new_colours(view.fleets) || std::ranges::any_of(view.stars, [](const auto& s) {
                                 return s.map.marker >= sim::kFirstNewPicture;
                             });
    const auto load = [&](std::size_t entry, std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(kOfficer, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    if (auto palette = assets.font_palette(0)) {
        art->base_palette = (*palette)->colours;
        art->pointer_images = *palette;
        if (new_colours) {
            add_empire_colours(art->base_palette, kMapEmpires);
        }
    } else {
        fail(palette.error());
    }
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->background = load(kEntryBackground);
    art->fleet_box = load(kEntryFleetBox);
    art->colony_box = load(kEntryColonyBox);
    for (std::size_t f = 0; f < 2; ++f) {
        art->colony_tab[f] = load(kEntryColonyTab, f);
        art->ship_tab[f] = load(kEntryShipTab, f);
    }
    art->prev = load(kEntryPrev);
    art->next = load(kEntryNext);
    art->hire = load(kEntryHire);
    art->pool = load(kEntryPool);
    art->dismiss = load(kEntryDismiss);
    art->return_button = load(kEntryReturn);
    art->scroll_up = load(kEntryScrollUp);
    art->scroll_down = load(kEntryScrollDown);
    art->cancel = load(kEntryCancel);
    art->hire_bar = load(kEntryHireBar);
    for (std::size_t k = 0; k < art->pressed.size(); ++k) {
        art->pressed[k] = pressed_picture(assets, kOfficer, kEntryScrollUp + k);
    }
    art->pool_on = load(kEntryPool, 1);
    art->dismiss_on = load(kEntryDismiss, 1);
    art->selected_box = load(kEntrySelectedBox);
    art->thumb = load(kEntryThumb);
    art->dull_hire = load(kEntryDullHire);
    art->dull_pool = load(kEntryDullPool);
    art->dull_dismiss = load(kEntryDullDismiss);
    // Portraits of the listed leaders, then skill and star icons.
    for (const std::uint8_t record : view.records) {
        art->portraits[record] = load(kEntryPortrait + record);
        art->dark_portraits[record] = load(kEntryDarkPortrait + record);
    }
    for (std::size_t i = 0; i < art->skill_icons.size(); ++i) {
        art->skill_icons[i] = load(kEntrySkillIcons + i);
    }
    for (std::size_t i = 0; i < art->map_stars.size(); ++i) {
        if (has_marker(i, new_colours)) {
            auto s = marker_sprite(assets, kOfficer, kEntryMapStars, i, 0, art->base_palette, kMapEmpires);
            s ? static_cast<void>(art->map_stars[i] = *s) : fail(s.error());
        }
    }
    if (auto fleets = load_fleets_art(assets, view.fleets)) {
        // The map's fleet icons are this screen's own pictures: the shapes of the fleets screen in brighter colours.
        auto own = std::make_shared<FleetsArt>(**fleets);
        for (std::size_t p = 0; p < own->small_icons.size(); ++p) {
            if (!own->small_icons[p][0]) {
                continue;  // no fleet with this picture
            }
            own->small_icons[p] = {};
            for (std::size_t frame = 0; frame < kLeadersSmallFrames; ++frame) {
                if (auto s =
                        marker_sprite(assets, kOfficer, kEntrySmallIcons, p, frame, art->base_palette, kMapEmpires)) {
                    own->small_icons[p][frame] = *s;
                } else if (frame == 0) {
                    fail(s.error());  // the monster icons have seven frames
                }
            }
        }
        art->fleets = std::move(own);
    } else {
        fail(fleets.error());
    }
    for (const sim::StarSystemView& system : view.systems) {
        auto popup = load_star_system_popup_art(assets, system, PopupLayout::leaders);
        if (popup) {
            art->systems[system.star] = *popup;
        } else {
            fail(popup.error());
        }
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    if (auto e = assets.e_strings()) {
        art->texts.e = *e;
        art->texts.money_unit = money_unit(assets.language());
        art->texts.language = assets.language();
    } else {
        fail(e.error());
    }
    if (auto h = assets.h_strings()) {
        art->texts.h = *h;
    } else {
        fail(h.error());
    }
    if (auto names = assets.shown_tech_names()) {
        art->texts.tech_names = *names;
    } else {
        OPENMOO2_LOG_WARN("ui", "leaders screen: no names of technologies: {}", names.error());
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    OPENMOO2_LOG_DEBUG("ui", "leaders screen: pictures loaded for {} leaders and {} systems", view.records.size(),
                       view.systems.size());
    return std::shared_ptr<const LeadersArt>{std::move(art)};
}

// Portraits, background, system or ship grid, small map, panels, star lines and buttons.
void draw_leaders(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state,
                  const LeadersLayout& given, const render::Framebuffer8* wide_background, Language language,
                  std::span<const LeadersMapLabel> labels, bool gifts) {
    LeadersLayout layout = given;
    layout.page = std::min<std::size_t>(state.page, 1);
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    const std::size_t page = layout.page;
    const auto& rows = view.rows[page];
    const std::int32_t left = layout.rows_growth;
    const std::int32_t middle = layout.middle();
    const std::int32_t right = layout.right();
    const std::int32_t upper = layout.upper();
    // The buttons at the bottom.
    const auto moved = [&layout](render::Point at, std::int32_t dx) {
        return render::Point{at.x + dx, at.y + layout.down()};
    };
    if (wide_background != nullptr) {
        surface.pixels().blit(*wide_background, {0, 0});
    }

    // The panels' portraits first (the background has holes there), a darkened one for an offer or a leader on the way.
    for (std::size_t s = 0; s < rows.size(); ++s) {
        const sim::LeaderRow& row = rows[s];
        const bool dark = row.timer > 0 || row.status == 4;
        const auto& map = dark ? art.dark_portraits : art.portraits;
        const auto found = map.find(row.record);
        if (found == map.end() || !found->second) {
            continue;
        }
        const render::Size size = found->second->size;
        draw_sprite(surface, found->second,
                    {12 + (75 - size.w) / 2, layout.portrait_field(s).y + 3 + (90 - size.h) / 2});
    }
    if (wide_background != nullptr) {
        for (std::size_t s = 0; s < rows.size(); ++s) {  // the frames of the portraits
            const render::Rect portrait = layout.portrait_field(s);
            surface.set_clip({0, portrait.y, 90, portrait.y + portrait.h - 1});
            draw_sprite(surface, art.background, {0, layout.leader_down(s)});
        }
        surface.clear_clip();
    } else {
        draw_sprite(surface, art.background, {0, 0});
        draw_sprite(surface, page == 0 ? art.fleet_box : art.colony_box, kLeaderBoxAt);
    }
    if (page == 1 && state.star >= 0) {
        if (const auto found = art.systems.find(static_cast<std::uint16_t>(state.star)); found != art.systems.end()) {
            if (layout.original_size()) {
                PopupFirstPass first{.no_planets = state.first_pass};
                if (const auto before = art.systems.find(static_cast<std::uint16_t>(state.fleets_of));
                    state.fleets_of >= 0 && before != art.systems.end()) {
                    first.fleets = before->second.get();
                }
                draw_star_system_popup(surface, *found->second, kLeadersSystemOrigin, state.system_frame,
                                       state.system_hover, first);
            } else {  // it knows the original's places only: drawn in a frame of that size
                Surface frame;
                frame.take_frame(surface, render::Point{layout.system(), layout.system_down()});
                draw_star_system_popup(frame, *found->second, kLeadersSystemOrigin, state.system_frame,
                                       state.system_hover);
                frame.give_frame(surface, render::Point{layout.system(), layout.system_down()});
            }
        }
    }

    // Ship page: the grid of the shown fleet's ships.
    const std::int32_t grid = state.grid_of >= 0 ? state.grid_of : state.fleet_icon;
    const std::int32_t first_row = state.grid_of >= 0 ? state.grid_first_row : state.first_row;
    if (page == 0 && art.fleets && grid >= 0 && static_cast<std::size_t>(grid) < view.fleets.ships.size() &&
        view.fleets.icons[static_cast<std::size_t>(grid)].owner == view.viewer) {
        fleets_apply_ship_palette(surface, *art.fleets, view.fleets, grid);
        const auto& ships = view.fleets.ships[static_cast<std::size_t>(grid)];
        const std::size_t first = static_cast<std::size_t>(first_row * layout.columns);
        for (std::size_t k = first; k < ships.size() && k < first + static_cast<std::size_t>(layout.ships()); ++k) {
            const render::Point at = layout.cell_at(static_cast<std::int32_t>(k - first));
            if (ships[k].slot == state.selected_ship) {
                draw_sprite(surface, art.selected_box, {at.x - 1, at.y - 1});
            }
            fleets_draw_ship(surface, *art.fleets, ships[k], at);
            draw_damage_bar(surface, ships[k], {at.x + 3, at.y + kFleetsCellSize - 5}, 55);
        }
        const std::int32_t rows_needed = layout.rows_of(ships.size());
        if (rows_needed > layout.grid_rows()) {
            ScrollBar bar = state.bar;
            bar.follow(rows_needed, first_row);
            draw_thumb(surface, art, bar, right, state.bar_visible);
        }
    }
    draw_map(surface, art, view, layout);
    // On the colony page the displayed star's box, flashing while it is the chosen one, under the fleet icons.
    if (page == 1 && state.star >= 0 && static_cast<std::size_t>(state.star) < view.stars.size()) {
        const auto colour = static_cast<std::uint8_t>(state.chosen == state.star ? 0x6E + state.flash : 0x1E);
        draw_box(surface, leaders_star_at(view, static_cast<std::size_t>(state.star), layout), colour);
    }
    if (art.fleets) {
        fleets_draw_courses(surface, *art.fleets, view.fleets, layout.map(), state.line_phase);
        fleets_draw_small_icons(surface, *art.fleets, view.fleets, layout.map(), page == 0 ? state.fleet_icon : -1,
                                state.fleet_flash % kLeadersSmallFrames);
    }
    if (page == 1) {
        draw_map_labels(surface, art, view, labels);
        draw_posts(surface, art, view, state, layout, language);
    }
    draw_card(surface, art, view, state, layout, language, gifts);

    if (art.fonts) {
        for (std::size_t s = 0; s < rows.size(); ++s) {
            const bool lit = static_cast<std::int32_t>(s) == state.hover ||
                             static_cast<std::int32_t>(rows[s].record) == state.selected;
            draw_panel_text(surface, art, rows[s], s, page, lit, art.texts.money_unit, layout,
                            gifts ? gift_sign(gift_words(art.texts, rows[s].gifts, language)) : std::string{});
        }
    }

    // The star line of the colony page: the star's name and its colony leader with the turns until it arrives.
    if (page == 1 && art.fonts && state.star >= 0 && static_cast<std::size_t>(state.star) < view.stars.size()) {
        const sim::LeadersStar& star = view.stars[static_cast<std::size_t>(state.star)];
        const std::string line = state.names_unknown_star || star_known(view, static_cast<std::size_t>(state.star))
                                     ? star_text(art, star)
                                     : std::string{art.texts.h_string(kHUnknownStar)};
        const render::TextStyle style = fitted_style(*art.fonts, kNormal, line, 3, 2, 203 + right - left, 1, 0);
        print_centered(surface, *art.fonts, style, kLeaderStarLineAt.x + middle, kLeaderStarLineAt.y + upper, line);
    }

    // The same line on the ship page: the ship the pointer was on last, with its officer.
    if (page == 0 && art.fonts && state.hover_ship >= 0 && state.fleet_icon >= 0 &&
        static_cast<std::size_t>(state.fleet_icon) < view.fleets.ships.size()) {
        const auto& ships = view.fleets.ships[static_cast<std::size_t>(state.fleet_icon)];
        if (const auto k = static_cast<std::size_t>(state.hover_ship); k < ships.size()) {
            sim::LeadersStar ship;
            ship.map.name = ships[k].name;
            for (const sim::LeaderRow& row : rows) {
                if (row.status == 1 && row.place_index == static_cast<std::int16_t>(ships[k].slot)) {
                    ship.leader = row.name;
                    ship.leader_eta = row.timer;
                }
            }
            const std::string line = star_text(art, ship);
            const render::TextStyle style = fitted_style(*art.fonts, kNormal, line, 3, 2, 204 + right - left, 1, 4);
            print_centered(surface, *art.fonts, style, kLeaderStarLineAt.x + middle, kLeaderStarLineAt.y + 1 + upper,
                           line);
        }
    }

    // The fleet of the map the pointer is on: its ships, in the original's box for this line (0x957E3).
    if (art.fleets && state.scanned_icon >= 0) {
        draw_fleets_icon_line(surface, art.fleets->texts, view.fleets, static_cast<std::size_t>(state.scanned_icon),
                              {0x16C + middle, 0x19C + layout.down(), 0xCB, 0x15});
    }

    // The star the pointer is on: a box (colour 0x71) and its line under the map (the original keeps it after the
    // pointer left).
    if (state.scanned >= 0 && static_cast<std::size_t>(state.scanned) < view.stars.size()) {
        const auto index = static_cast<std::size_t>(state.scanned);
        const sim::LeadersStar& star = view.stars[index];
        draw_box(surface, leaders_star_at(view, index, layout), 0x71);
        if (art.fonts) {
            std::string line = art.texts.h_string(kHUnknownStar);
            Colours colours{0x21, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26, 0x26};
            const bool colony = index < view.has_colony.size() && view.has_colony[index];
            if (star_known(view, index)) {
                line = colony ? star_text(art, star) : star.map.name;
                // The star's holder (recomputed from the colonies like the marker colours; the colour of its empire).
                const bool recomputed = view.fleets.stars.size() == view.stars.size();
                constexpr std::uint8_t kNoHolder = 0xFF;
                const int holder = recomputed
                                       ? int{sim::picture_colour(view.fleets.stars[index].marker).value_or(kNoHolder)}
                                       : star.map.home_colour;
                if (holder >= 0 && holder < kNoHolder) {
                    const EmpireInk ink(surface.palette(), kMapEmpires, static_cast<std::size_t>(holder));
                    const std::uint8_t base = kEmpireTextBase[ink.row()];
                    colours.fill(ink(base + 5));
                    colours[0] = ink(base + 1);
                }
            }
            const render::TextStyle style = fitted_style(*art.fonts, colours, line, 3, 2, 203 + right - left, 1, 0);
            print_centered(surface, *art.fonts, style, kLeaderScanLineAt.x + middle,
                           kLeaderScanLineAt.y + layout.down(), line);
        }
    }

    // The buttons that are not available are drawn dull over the background, the one of the mode in its second frame.
    if (state.mode == LeadersMode::dismiss || rows.empty()) {
        draw_sprite(surface, rows.empty() ? art.dull_dismiss : art.dismiss_on, moved(kLeaderDismissAt, left));
    }
    if (state.mode == LeadersMode::pool || rows.empty()) {
        draw_sprite(surface, rows.empty() ? art.dull_pool : art.pool_on, moved(kLeaderPoolAt, left));
    }
    if (!view.offer_waiting[page]) {
        draw_sprite(surface, art.dull_hire, moved(kLeaderHireAt, left));
    }
    if (state.mode == LeadersMode::hire) {
        draw_sprite(surface, art.hire_bar, moved(kLeaderHireBarAt, left));
        draw_sprite(surface, art.cancel,
                    moved({kLeaderCancelAt.x, kLeaderCancelAt.y + (state.popup_open ? 2 : 0)}, left));
        if (art.fonts && state.hover >= 0 && static_cast<std::size_t>(state.hover) < rows.size()) {
            const sim::LeaderRow& row = rows[static_cast<std::size_t>(state.hover)];
            const std::array<FormatArg, 2> args{row.cost, row.upkeep};
            const std::string line =
                format_game_text(art.texts.h_string(row.upkeep == 0 ? kHPriceNoUpkeep : kHPrice), args);
            const render::TextStyle style = fitted_style(*art.fonts, kNormal, line, 3, 2, 132, 1, 0);
            print(surface, *art.fonts, style, 315 + left, 450 + layout.down(), line);
        }
    }

    // The two page tabs: the shown page's one is drawn in its second frame.
    draw_sprite(surface, art.ship_tab[page == 0 ? 1 : 0], {kLeaderShipTabAt.x + left, kLeaderShipTabAt.y});
    draw_sprite(surface, art.colony_tab[page == 1 ? 1 : 0], kLeaderColonyTabAt);
}

LeadersScreen::LeadersScreen(sim::LeadersView view, std::shared_ptr<const LeadersArt> art)
    : view_(std::move(view)), art_(std::move(art)), state_(leaders_initial_state(view_)) {
    if (art_) {
        OPENMOO2_LOG_DEBUG("ui", "leaders screen: opened for viewer {}, {} officers, {} colony leaders, star {}",
                           view_.viewer, view_.rows[0].size(), view_.rows[1].size(), state_.star);
        state_.system_frame = art_->running->system;
    }
}

// The help areas depend on the page, the leaders' skill counts and the ships shown.
ScreenHelp LeadersScreen::help() const {
    std::vector<int> skills;
    for (const sim::LeaderRow& row : view_.rows[std::min<std::size_t>(state_.page, 1)]) {
        skills.push_back(static_cast<int>(row.skills.size()));
    }
    std::size_t ships = 0;
    if (state_.fleet_icon >= 0 && static_cast<std::size_t>(state_.fleet_icon) < view_.fleets.ships.size()) {
        const std::size_t all = view_.fleets.ships[static_cast<std::size_t>(state_.fleet_icon)].size();
        ships = all - std::min(all, static_cast<std::size_t>(state_.first_row * layout_.columns));
    }
    return layout_.help(state_.page == 0, skills, ships);
}

std::vector<render::Rect> LeadersScreen::skill_rects(std::size_t s) const {
    const auto& rows = view_.rows[page()];
    if (s >= rows.size()) {
        return {};
    }
    // Where draw_panel_text puts the lines.
    constexpr std::int32_t kLeft = 92, kDown = 4 + 16, kWidth = 204;
    return leader_skill_rects({kLeft, layout_.leader_field(s).y + kDown}, kWidth + layout_.rows_growth,
                              rows[s].skills.size(), kLeaderSkillPitch);
}

// What the leader on offer under the pointer brings along, asked for at his portrait, and that a click hires (#2403):
// not in the modes DISMISS and POOL and not at the selected one, where it does something else (click_panel), and not
// when it only refuses: too little money, no place (hire).
std::string LeadersScreen::tooltip(render::Point at) const {
    if (!extras_.gifts || !art_ || state_.popup_open) {
        return {};
    }
    const auto& rows = view_.rows[page()];
    for (std::size_t s = 0; s < rows.size(); ++s) {
        if (layout_.portrait_field(s).contains(at)) {
            std::string text =
                gift_tooltip(gift_words(art_->texts, rows[s].gifts, extras_.language), extras_.data_language);
            const bool hires = host_.assets != nullptr && host_.preview && state_.selected != rows[s].record &&
                               view_.treasury >= rows[s].cost && !rows[s].no_place &&
                               (state_.mode == LeadersMode::none || state_.mode == LeadersMode::hire);
            if (!text.empty() && hires) {
                text += extras_.language == Language::german ? "\nKlick: anheuern" : "\nClick: hire";
            }
            return text;
        }
    }
    return {};
}

// A larger canvas stretches the background per page.
void LeadersScreen::draw(Surface& surface) {
    follow_extras();
    const auto& box = state_.page == 0 ? art_->fleet_box : art_->colony_box;
    const bool wide = !layout_.original_size() && surface.width() == layout_.width &&
                      surface.height() == layout_.height && art_->background && box;
    render::Framebuffer8& background = wide_backgrounds_[page()];
    if (wide && background.size() != render::Size{layout_.width, layout_.height}) {
        background = make_wide_leaders_picture(*art_->background, *box, art_->hire_bar.get(), art_->colony_box.get(),
                                               page(), layout_);
    }
    draw_leaders(surface, *art_, view_, state_, layout_, wide ? &background : nullptr, extras_.language, labels_,
                 extras_.gifts);
}

void LeadersScreen::end_first_pass() noexcept {
    state_.first_pass = false;
    state_.fleets_of = -1;
    state_.grid_of = -1;
}

// A pass of the screen loop: icons, courses, the system display and the flashing box.
Transition LeadersScreen::tick() {
    if (!passes_.tick()) {
        return Transition::stay();
    }
    end_first_pass();
    if (!access_look().calm) {
        ++state_.fleet_flash;
    }
    state_.line_phase = (state_.line_phase + 1) % 8;
    if (state_.page == 1) {
        art_->running->next_system();
        state_.system_frame = art_->running->system;
        if (const auto found = art_->systems.find(static_cast<std::uint16_t>(state_.star));
            found != art_->systems.end()) {
            popup_advance_animation(*found->second, state_.system_hover);
        }
    }
    leaders_advance_flash(state_);
    return Transition::stay();
}

}  // namespace openmoo2::ui
