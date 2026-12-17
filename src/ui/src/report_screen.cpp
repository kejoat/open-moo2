// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/report_screen.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/render/paragraph.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kReportArchive = "RACERPRT.LBX";
constexpr std::string_view kRacesArchive = "RACES.LBX";
constexpr std::size_t kEStringRaceName = 645;     // E string of the first race's name
constexpr std::size_t kEStringPersonality = 616;  // + personality 0..6
constexpr std::size_t kEStringObjective = 623;    // + objective 0..5
constexpr std::size_t kMsgHeader = 6;             // BILLTEXT messages
constexpr std::size_t kMsgNoSpies = 28;
constexpr std::size_t kMsgNoAllies = 29;
constexpr std::size_t kMsgNoWars = 30;
constexpr std::size_t kMsgAlliances = 31;
constexpr std::size_t kMsgWars = 32;

constexpr std::int32_t kPortraitX = 70;
constexpr std::int32_t kPortraitY = 28;
constexpr std::array<std::int32_t, kReportTabs> kTabX{216, 318, 373, 438};
constexpr std::int32_t kTabY = 427;
constexpr render::Rect kReturnField{540, 430, 80, 40};

constexpr std::array<std::uint8_t, 8> kFrameOuter{67, 139, 147, 38, 61, 95, 106, 47};
constexpr std::array<std::uint8_t, 8> kFrameInner{70, 138, 149, 35, 59, 96, 110, 49};

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// Slot 0 of the glyphs is the grey of the plates (index 20), the others two greens.
Colours green() {
    Colours c;
    c.fill(185);
    c[0] = 20;
    c[2] = 184;
    return c;
}

render::TextStyle style_of(std::size_t font) {
    render::TextStyle s;
    s.font = font;
    s.colours = green();
    return s;
}

// A text block of centred lines, the block centred vertically on `centre_y`; `width` wraps it.
void print_block(Surface& surface, const render::FontSet& fonts, std::size_t font, std::int32_t centre_x,
                 std::int32_t centre_y, std::int32_t width, const std::string& text) {
    render::ParagraphStyle ps;
    ps.font = font;
    ps.colours[0] = green();
    ps.outline_style = 0;
    const auto layout = render::layout_paragraph(fonts, ps, text, width);
    const std::int32_t top = centre_y - (layout.height() + 1) / 2;
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        render::ParagraphLayout one = layout;
        one.lines = {layout.lines[i]};
        std::int32_t w = 0;
        for (const auto& run : layout.lines[i].runs) {
            std::string_view shown = run.text;
            while (!shown.empty() && shown.back() == ' ') {
                shown.remove_suffix(1);  // the blank at the break does not count for the centring
            }
            w += render::text_width(fonts, style_of(font), shown);
        }
        render::draw_paragraph(surface.pixels(), fonts, one,
                               {centre_x - w / 2, top + static_cast<std::int32_t>(i) * layout.pitch}, nullptr);
    }
}

// The fill behind the holes of the screen's picture (verified on the captures of three saves): the right half is a
// scanline texture of the greens 178 and 179 (a bright row, then two dark ones), and the list box, the name band and
// the description box are bands of 177 with a dark edge 176 on the right, two rows on, one row off, with rounded
// corners.
void draw_panel_fill(Surface& surface) {
    auto& fb = surface.pixels();
    for (std::int32_t y = 23; y < 463; ++y) {
        const std::uint8_t row = (y - 23) % 3 == 0 ? 178 : 179;
        for (std::int32_t x = 212; x < 640; ++x) {
            fb.put({x, y}, row);
        }
    }
    const auto box = [&](std::int32_t left, std::int32_t right, std::int32_t top, std::int32_t bottom) {
        for (std::int32_t y = top - 1; y <= bottom; ++y) {
            const bool band = y >= top && (y - 61) % 3 != 2;  // every third row shows the texture
            const std::int32_t inset = (y <= top + 1 || y >= bottom - 2) ? 2 : 0;
            if (band) {
                for (std::int32_t x = left + inset; x <= right - inset; ++x) {
                    fb.put({x, y}, 177);
                }
            }
            fb.put({right + 1 - inset, y}, band ? 176 : 178);  // the dark edge on the right, the left one is 178 / 180
            fb.put({left - 1 + inset, y}, band ? 178 : 180);
        }
    };
    box(219, 424, 61, 413);   // the list
    box(434, 611, 61, 104);   // the name of the technology
    box(434, 611, 265, 413);  // its description
}

void draw_frame(Surface& surface, std::int32_t x, std::int32_t y, std::size_t colour) {
    auto& fb = surface.pixels();
    const auto ring = [&](std::int32_t inset, std::uint8_t value) {
        for (std::int32_t i = inset; i < 76 - inset; ++i) {
            fb.put({x + i, y + inset}, value);
            fb.put({x + i, y + 87 - inset}, value);
        }
        for (std::int32_t j = inset; j < 88 - inset; ++j) {
            fb.put({x + inset, y + j}, value);
            fb.put({x + 75 - inset, y + j}, value);
        }
    };
    ring(0, kFrameOuter[colour]);
    ring(1, kFrameInner[colour]);
}

}  // namespace

Expected<std::shared_ptr<const ReportArt>, std::string> load_report_art(Assets& assets, const sim::ReportView& view) {
    auto art = std::make_shared<ReportArt>();
    const auto fail = [](const std::string& what) {
        return Unexpected<std::string>{std::format("report screen: {}", what)};
    };
    if (auto picture = assets.picture(kReportArchive, 0)) {
        art->palette = (*picture)->palette;
    } else {
        return fail(picture.error());
    }
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame = 0) -> Expected<std::shared_ptr<const render::Sprite>, std::string> {
        return assets.sprite(archive, entry, frame);
    };
    const auto set = [&](std::shared_ptr<const render::Sprite>& target, std::string_view archive, std::size_t entry,
                         std::size_t frame = 0) -> std::string {
        auto s = load(archive, entry, frame);
        if (!s) {
            return s.error();
        }
        target = *s;
        return {};
    };
    std::string error;
    const auto keep = [&](const std::string& e) {
        if (error.empty()) {
            error = e;
        }
    };
    keep(set(art->background, kReportArchive, 0));
    keep(set(art->portrait, kRacesArchive, 32 + std::min<std::size_t>(view.race, 13)));
    keep(set(art->arrow_up, kReportArchive, 2));
    keep(set(art->arrow_down, kReportArchive, 3));
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        for (std::size_t f = 0; f < 2; ++f) {
            keep(set(art->tabs[t][f], kReportArchive, 6 + t, f));
        }
    }
    if (!error.empty()) {
        return fail(error);
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        return fail(fonts.error());
    }
    const auto message = [&](std::size_t number) -> std::string {
        auto m = assets.language_message("BILLTEXT.LBX", number);
        if (!m) {
            keep(m.error());
            return {};
        }
        return *m;
    };
    art->header = message(kMsgHeader);
    art->spies = message(kMsgNoSpies);
    auto estrings = assets.e_strings();
    if (!estrings) {
        return fail(estrings.error());
    }
    const auto estring = [&](std::size_t n) -> std::string {
        auto s = (*estrings)->at(n);
        return s ? std::string{*s} : std::string{};
    };
    // The title: the first word (kEStringPersonality) and the second (kEStringObjective); the human player has only the
    // first.
    art->title = estring(kEStringPersonality + std::min<std::size_t>(view.personality, 6));
    if (view.objective != 100) {
        art->title += " " + estring(kEStringObjective + std::min<std::size_t>(view.objective, 5));
    }
    // The alliances and wars block: a label, the races (one per line) or the "none" word, an empty line between.
    const auto races = [&](const std::vector<std::uint8_t>& list, const std::string& none) {
        if (list.empty()) {
            return none;
        }
        std::string out;
        for (const std::uint8_t r : list) {
            out += (out.empty() ? "" : "\r") + estring(kEStringRaceName + std::min<std::size_t>(r, 13));
        }
        return out;
    };
    art->allies = message(kMsgAlliances) + "\r" + races(view.allies, message(kMsgNoAllies)) + "\r\r" +
                  message(kMsgWars) + "\r" + races(view.wars, message(kMsgNoWars));
    if (!error.empty()) {
        return fail(error);
    }
    return std::shared_ptr<const ReportArt>{std::move(art)};
}

void draw_report(Surface& surface, const ReportArt& art, const sim::ReportView& view, const ReportState& state) {
    surface.clear_clip();
    surface.fill(0);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    const auto draw = [&](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
        if (s) {
            surface.draw(*s, at);
        }
    };
    draw_panel_fill(surface);
    draw(art.background, {0, 0});
    draw(art.portrait, {kPortraitX, kPortraitY});
    draw_frame(surface, kPortraitX, kPortraitY, std::min<std::size_t>(view.colour, 7));
    draw(art.arrow_up, {410, 65});
    draw(art.arrow_down, {410, 395});
    for (std::size_t t = 0; t < kReportTabs; ++t) {
        draw(art.tabs[t][t == state.tab ? 1 : 0], {kTabX[t], kTabY});
    }
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    const auto centred = [&](std::size_t font, std::int32_t cx, std::int32_t y, const std::string& text) {
        const render::TextStyle s = style_of(font);
        render::draw_text(surface.pixels(), fonts, s, {cx - render::text_width(fonts, s, text) / 2, y}, text, nullptr);
    };
    centred(4, 416, 31, art.header);
    centred(3, 106, 142, view.leader);
    print_block(surface, fonts, 4, 106, 188, 128, art.title);
    centred(3, 106, 222, art.spies);
    print_block(surface, fonts, 4, 107, 376, 150, art.allies);
}

ReportScreen::ReportScreen(sim::ReportView view, std::shared_ptr<const ReportArt> art)
    : view_(std::move(view)), art_(std::move(art)) {}

Transition ReportScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (kReturnField.contains(event.pos)) {
            return Transition::pop();
        }
        for (std::size_t t = 0; t < kReportTabs; ++t) {
            const auto size = art_->tabs[t][0] ? art_->tabs[t][0]->size : render::Size{0, 0};
            if (render::Rect{kTabX[t], kTabY, size.w, size.h}.contains(event.pos)) {
                state_.tab = t;
            }
        }
    }
    return Transition::stay();
}

void ReportScreen::draw(Surface& surface) {
    draw_report(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
