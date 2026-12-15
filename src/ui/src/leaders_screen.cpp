// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leaders_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/game_format.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kOfficer = "OFFICER.LBX";
// Entries of OFFICER.LBX (docs/re/leaders-screen.md "Pictures").
constexpr std::size_t kEntryBackground = 0;
constexpr std::size_t kEntryFleetBox = 1;
constexpr std::size_t kEntryColonyBox = 2;
constexpr std::size_t kEntryColonyTab = 3;
constexpr std::size_t kEntryShipTab = 4;
constexpr std::size_t kEntryPrev = 7;
constexpr std::size_t kEntryNext = 8;
constexpr std::size_t kEntryHire = 9;
constexpr std::size_t kEntryPool = 10;
constexpr std::size_t kEntryDismiss = 11;
constexpr std::size_t kEntryReturn = 12;
constexpr std::size_t kEntryDullHire = 18;
constexpr std::size_t kEntryDullPool = 19;
constexpr std::size_t kEntryDullDismiss = 20;
constexpr std::size_t kEntryPortrait = 21;       // + record
constexpr std::size_t kEntryDarkPortrait = 143;  // + record
constexpr std::size_t kEntrySkillIcons = 88;     // + skill / 2
constexpr std::size_t kEntryMapStars = 130;      // + marker class

// H string numbers.
constexpr std::size_t kHToHire = 0x108;
constexpr std::size_t kHMaint = 0x109;
constexpr std::size_t kHNoMaint = 0x10A;
constexpr std::size_t kHPool = 0x10B;
constexpr std::size_t kHMoving = 0x10C;
constexpr std::size_t kHForHire = 0x10D;
constexpr std::size_t kHEta = 0x12F;
constexpr std::size_t kHStarLeaderEta1 = 0x92;
constexpr std::size_t kHStarLeaderEta = 0x93;
// E string numbers: the rank names (ship officers 776.., colony leaders 782..).
constexpr std::size_t kEShipRank = 776;
constexpr std::size_t kEColonyRank = 782;

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
constexpr Colours kNormal{0x3D, 0x44, 0x43, 0x44, 0x44, 0x44, 0x44, 0x44};
constexpr Colours kHover{0x3E, 0x47, 0x45, 0x47, 0x47, 0x47, 0x47, 0x47};
constexpr Colours kRed{0x4B, 0x81, 0x4D, 0x81, 0x81, 0x81, 0x81, 0x81};

render::TextStyle make_style(std::size_t font, const Colours& colours, std::int32_t spacing, unsigned outline = 0) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = outline;
    s.outline_colour = 0;
    s.hspace = spacing;
    return s;
}

std::int32_t face_height(const render::FontSet& fonts, std::size_t font) {
    return fonts.faces[font].height;
}

std::int32_t face_default_spacing(const render::FontSet& fonts, std::size_t font) {
    return fonts.faces[font].hspace;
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

void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

std::string format_h(const LeadersTexts& texts, std::size_t number, std::int32_t value) {
    return format_game_text(texts.h_string(number), std::array<FormatArg, 1>{value});
}

// The value of a skill line in the format of its table row (docs/re/leaders-screen.md "Skill lines").
std::string skill_value_text(std::int32_t format, std::int32_t value) {
    switch (format) {
        case 0:
            return std::format("{}%", value);
        case 1:
            return std::format("+{}", value);
        case 2:
            return std::format("+{}%", value);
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

// One panel (docs/re/leaders-screen.md "Panels"): `s` is the panel number, `kind` 0 ship officers, 1 colony leaders.
void draw_panel_text(Surface& surface, const LeadersArt& art, const sim::LeaderRow& row, std::size_t s,
                     std::size_t kind, bool hover, std::string_view unit) {
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t top = kLeaderPanelTop + kLeaderPanelPitch * static_cast<std::int32_t>(s);
    const std::int32_t y = top + 4;
    constexpr std::int32_t kLeft = 92;
    constexpr std::int32_t kWidth = 204;
    const Colours& base = hover ? kHover : kNormal;
    Colours later = base;  // after the cost lines the original sets colour slot 0 to 0x3D for everything that follows
    later[0] = 0x3D;

    // The name: rank word, a space and the record's name, centred in 160 pixels from x 114.
    const std::string name =
        art.texts.e_string((kind == 0 ? kEShipRank : kEColonyRank) + std::min<std::size_t>(row.level, 5)) + " " +
        row.name;
    const render::TextStyle name_style = make_style(3, base, 1, 4);
    print(surface, fonts, name_style, (160 - render::text_width(fonts, name_style, name)) / 2 + 22 + kLeft, y, name);

    // The cost lines (font 0, colour 0x3B in slot 0), right-aligned at the panel's right edge.
    Colours cost_colours = base;
    cost_colours[0] = 0x3B;
    const render::TextStyle small = make_style(0, cost_colours, 1);
    const std::int32_t right = kLeft + kWidth - 2;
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
        default:
            status = format_h(art.texts, kHForHire, 30 - row.timer);
            status_colours = kRed;
            break;
    }
    if (!status.empty()) {
        const render::TextStyle style = fitted_style(fonts, status_colours, status, 2, 2, 74, 1, 4);
        const std::int32_t h = face_height(fonts, style.font);
        const std::int32_t offset = std::max(0, 12 - (h + 12) / 2);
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

    // The skill lines: icon, name and value, 17 pixels apart.
    const render::TextStyle skill_style = make_style(3, later, 1, 4);
    std::int32_t line = y + 16;
    for (const sim::LeaderSkillLine& skill : row.skills) {
        const auto& entry = art.rules.skills[skill.skill];
        draw_sprite(surface, art.skill_icons[std::min<std::size_t>(skill.skill / 2, 26)], {kLeft + 2, line - 4});
        print(surface, fonts, skill_style, kLeft + 2 + 22, line,
              art.texts.e_string(static_cast<std::size_t>(entry[4])) + " ");
        print_right(surface, fonts, skill_style, kLeft + kWidth - 3, line, skill_value_text(entry[5], skill.value));
        line += 17;
    }
}

void draw_map(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, std::int32_t chosen,
              std::int32_t flash) {
    surface.set_clip({kLeaderMapBox.x, kLeaderMapBox.y, kLeaderMapBox.x + kLeaderMapBox.w - 1,
                      kLeaderMapBox.y + kLeaderMapBox.h - 1});
    const std::int32_t scale = std::max<std::int32_t>(view.map_scale, 1);
    const std::int32_t divisor_x = 0x7B890 / kLeaderMapBox.w;
    const std::int32_t divisor_y = 400000 / kLeaderMapBox.h;
    for (const sim::LeadersStar& star : view.stars) {
        const std::int32_t cx = kLeaderMapBox.x + (star.map.x * 1000 / scale) * 10 / divisor_x;
        const std::int32_t cy = kLeaderMapBox.y + (star.map.y * 1000 / scale) * 10 / divisor_y;
        draw_sprite(surface, art.map_stars[std::min<std::size_t>(star.map.marker, art.map_stars.size() - 1)],
                    {cx - 2, cy - 2});
    }
    surface.clear_clip();
    // The chosen star of the colony page: a hollow box around its marker, in the flashing colour (6E + flash).
    if (chosen >= 0 && static_cast<std::size_t>(chosen) < view.stars.size()) {
        const sim::LeadersStar& star = view.stars[static_cast<std::size_t>(chosen)];
        const std::int32_t cx = kLeaderMapBox.x + (star.map.x * 1000 / scale) * 10 / divisor_x;
        const std::int32_t cy = kLeaderMapBox.y + (star.map.y * 1000 / scale) * 10 / divisor_y;
        const auto colour = static_cast<std::uint8_t>(0x6E + flash);
        auto& fb = surface.pixels();
        for (std::int32_t d = -5; d <= 5; ++d) {
            fb.put({cx + d, cy - 6}, colour);
            fb.put({cx + d, cy + 5}, colour);
        }
        for (std::int32_t d = -6; d <= 5; ++d) {
            fb.put({cx - 5, cy + d}, colour);
            fb.put({cx + 5, cy + d}, colour);
        }
    }
}

}  // namespace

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

LeadersState leaders_initial_state(const sim::LeadersView& view) {
    LeadersState s;
    s.star = view.capital_star;
    return s;
}

Expected<std::shared_ptr<const LeadersArt>, std::string> load_leaders_art(Assets& assets, const sim::LeadersView& view,
                                                                          const sim::LeaderRules& rules) {
    auto art = std::make_shared<LeadersArt>();
    art->rules = rules;
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("leaders screen: {}", what);
        }
    };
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
    art->dull_hire = load(kEntryDullHire);
    art->dull_pool = load(kEntryDullPool);
    art->dull_dismiss = load(kEntryDullDismiss);
    for (const auto& rows : view.rows) {
        for (const sim::LeaderRow& row : rows) {
            art->portraits[row.record] = load(kEntryPortrait + row.record);
            art->dark_portraits[row.record] = load(kEntryDarkPortrait + row.record);
        }
    }
    for (std::size_t i = 0; i < art->skill_icons.size(); ++i) {
        art->skill_icons[i] = load(kEntrySkillIcons + i);
    }
    for (std::size_t i = 0; i < art->map_stars.size(); ++i) {
        art->map_stars[i] = load(kEntryMapStars + i);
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
    return std::shared_ptr<const LeadersArt>{std::move(art)};
}

void draw_leaders(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_palette(art.base_palette);
    surface.set_pointer_images(art.pointer_images);
    const std::size_t page = std::min<std::size_t>(state.page, 1);
    const auto& rows = view.rows[page];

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
        draw_sprite(
            surface, found->second,
            {12 + (75 - size.w) / 2, 37 + kLeaderPanelPitch * static_cast<std::int32_t>(s) + (90 - size.h) / 2});
    }
    draw_sprite(surface, art.background, {0, 0});
    draw_sprite(surface, page == 0 ? art.fleet_box : art.colony_box, kLeaderBoxAt);

    draw_map(surface, art, view, page == 1 ? state.star : -1, state.flash);

    const std::string unit =
        "BC";  // the monetary unit of the English data (language 1 prints MC; docs/re/leaders-screen.md)
    if (art.fonts) {
        for (std::size_t s = 0; s < rows.size(); ++s) {
            draw_panel_text(surface, art, rows[s], s, page, static_cast<std::int32_t>(s) == state.hover, unit);
        }
    }

    // The star line of the colony page: the star's name and its colony leader with the turns until it arrives.
    if (page == 1 && art.fonts && state.star >= 0 && static_cast<std::size_t>(state.star) < view.stars.size()) {
        const sim::LeadersStar& star = view.stars[static_cast<std::size_t>(state.star)];
        std::string line = star.map.name;
        if (!star.leader.empty()) {
            const std::array<FormatArg, 3> args{std::string_view{star.map.name}, std::string_view{star.leader},
                                                star.leader_eta};
            line = star.leader_eta <= 0
                       ? std::format("{} ({})", star.map.name, star.leader)
                       : format_game_text(art.texts.h_string(star.leader_eta == 1 ? kHStarLeaderEta1 : kHStarLeaderEta),
                                          args);
        }
        const render::TextStyle style = fitted_style(*art.fonts, kNormal, line, 3, 2, 203, 1, 0);
        print_centered(surface, *art.fonts, style, kLeaderStarLineAt.x, kLeaderStarLineAt.y, line);
    }

    // The buttons that are not available are drawn dull over the background.
    if (!view.offer_waiting[page]) {
        draw_sprite(surface, art.dull_hire, kLeaderHireAt);
    }
    if (rows.empty()) {
        draw_sprite(surface, art.dull_pool, kLeaderPoolAt);
        draw_sprite(surface, art.dull_dismiss, kLeaderDismissAt);
    }

    // The two page tabs: the shown page's one is drawn in its second frame.
    draw_sprite(surface, art.ship_tab[page == 0 ? 1 : 0], kLeaderShipTabAt);
    draw_sprite(surface, art.colony_tab[page == 1 ? 1 : 0], kLeaderColonyTabAt);
}

LeadersScreen::LeadersScreen(sim::LeadersView view, std::shared_ptr<const LeadersArt> art)
    : view_(std::move(view)), art_(std::move(art)), state_(leaders_initial_state(view_)) {}

Transition LeadersScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            return Transition::pop();
        }
        if (event.key == Key::character && (event.character == 's' || event.character == 'S')) {
            state_.page = 0;
        } else if (event.key == Key::character && (event.character == 'c' || event.character == 'C')) {
            state_.page = 1;
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        // The panel fields (x 8..296, 109 high) exist for the listed leaders only; the pointer on one scans it.
        state_.hover = -1;
        const auto count = view_.rows[std::min<std::size_t>(state_.page, 1)].size();
        for (std::size_t s = 0; s < count; ++s) {
            const render::Rect field{8, kLeaderPanelTop + kLeaderPanelPitch * static_cast<std::int32_t>(s), 289,
                                     kLeaderPanelPitch};
            if (field.contains(event.pos)) {
                state_.hover = static_cast<std::int32_t>(s);
            }
        }
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        const auto rect_of = [](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
            return s ? render::Rect{at.x, at.y, s->size.w, s->size.h} : render::Rect{};
        };
        if (rect_of(art_->return_button, kLeaderReturnAt).contains(event.pos)) {
            return Transition::pop();
        }
        if (rect_of(art_->ship_tab[0], kLeaderShipTabAt).contains(event.pos)) {
            state_.page = 0;
        } else if (rect_of(art_->colony_tab[0], kLeaderColonyTabAt).contains(event.pos)) {
            state_.page = 1;
        }
    }
    return Transition::stay();
}

void LeadersScreen::draw(Surface& surface) {
    draw_leaders(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
