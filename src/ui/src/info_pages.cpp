// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The graph, technology and race pages of the information screen (docs/re/info-screen.md).
#include <algorithm>
#include <format>

#include "info_draw.hpp"
#include "openmoo2/render/pattern_line.hpp"

namespace openmoo2::ui::info {
namespace {

constexpr std::array<std::uint8_t, 3> kPlateRows{179, 177, 177};
constexpr std::array<std::uint8_t, 3> kPlateLeft{180, 178, 178};
constexpr std::array<std::uint8_t, 3> kPlateRight{178, 176, 176};

constexpr std::array<Plate, 2> kHistoryPlates{{{220, 60, 609, 122}, {220, 132, 609, 413}}};
constexpr std::array<Plate, 4> kTechnologyPlates{
    {{218, 60, 425, 413}, {433, 60, 612, 104}, {433, 114, 612, 254}, {433, 264, 612, 413}}};
constexpr std::array<Plate, 4> kRacePlates{
    {{223, 60, 410, 230}, {419, 60, 606, 230}, {223, 243, 410, 413}, {419, 243, 606, 413}}};

// The graph: the axes cross at (238, 390), one tick mark every 10 pixels with these lengths, over and over.
constexpr std::array<std::int32_t, 10> kTickLength{7, 3, 3, 3, 3, 5, 3, 3, 3, 3};
constexpr std::int32_t kAxisX = 238;
constexpr std::int32_t kAxisY = 390;
constexpr std::int32_t kGraphRight = 588;
constexpr std::int32_t kGraphTop = 140;

constexpr std::array<render::Point, 4> kRaceCards{{{226, 64}, {422, 64}, {226, 247}, {422, 247}}};
constexpr render::Size kRaceCard{183, 164};

void draw_axes(Surface& surface, const InfoArt& art, const sim::InfoView& view) {
    std::size_t tick = 0;
    for (std::int32_t x = kAxisX - 1; x <= kGraphRight; x += 10) {
        const std::int32_t bottom = kAxisY + kTickLength[tick % kTickLength.size()];
        line(surface, {x, kAxisY - 1}, {x, bottom}, kDarkLine);
        line(surface, {x + 1, kAxisY - 1}, {x + 1, bottom}, kGreenLine);
        ++tick;
    }
    line(surface, {232, kAxisY}, {kGraphRight, kAxisY}, kGreenLine);
    line(surface, {kAxisX - 1, kGraphTop}, {kAxisX - 1, kAxisY + 6}, kDarkLine);
    line(surface, {kAxisX, kGraphTop}, {kAxisX, kAxisY + 6}, kGreenLine);
    tick = 0;
    for (std::int32_t y = kAxisY; y >= kGraphTop; y -= 10) {
        const std::int32_t left = kAxisX - kTickLength[tick % kTickLength.size()];
        surface.pixels().put({left - 1, y}, kDarkLine);
        line(surface, {left, y}, {kAxisX + 1, y}, kGreenLine);
        ++tick;
    }
    const sim::HistoryAxis axis = sim::history_axis(view.stardate);
    const render::TextStyle small = style(1, kNormal);
    for (std::int32_t k = 0; k < 8; ++k) {
        const std::int32_t date = axis.first + k * axis.label_step;
        const std::int32_t tenth = date % 10;
        const std::string text =
            tenth == 5 ? std::format("{}{}{}", date / 10, art.date_separator, tenth) : std::format("{}", date / 10);
        print_centred(surface, *art.fonts, small, kAxisX + 1 + 50 * k, 400, text);
    }
}

void draw_names(Surface& surface, const InfoArt& art, const sim::InfoView& view) {
    const std::size_t count = view.graph_empires.size();
    const std::int32_t left = count <= 3 ? 351 : (count <= 6 ? 295 : 233);
    const std::int32_t step = count <= 6 ? 150 : 122;
    for (std::size_t k = 0; k < count; ++k) {
        const auto column = static_cast<std::int32_t>(std::min<std::size_t>(k / 3, 2));
        const std::int32_t row = static_cast<std::int32_t>(k) - 3 * column;
        const sim::InfoEmpire& e = view.graph_empires[k];
        print(surface, *art.fonts, style(4, kEmpire[e.colour]), {left + column * step, 64 + 19 * row}, e.race);
    }
}

void draw_curves(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    if (std::ranges::none_of(state.graphs, [](bool on) { return on; })) {
        return;
    }
    const sim::HistoryCurves curves = sim::history_curves(view, state.graphs);
    const std::int32_t step = sim::history_axis(view.stardate).turn_width;
    print(surface, *art.fonts, style(1, kNormal), {246, 138}, std::format("{}", curves.limit));
    for (std::size_t k = view.graph_empires.size(); k-- > 0;) {  // the viewer's curve is on top
        const std::uint8_t colour = kEmpire[view.graph_empires[k].colour][7];
        std::int32_t x = kAxisX;
        for (std::size_t i = 0; i + 1 < curves.heights[k].size(); ++i, x += step) {
            const std::int32_t y = kAxisY - static_cast<std::int32_t>(curves.heights[k][i]);
            const std::int32_t next = kAxisY - static_cast<std::int32_t>(curves.heights[k][i + 1]);
            line(surface, {x + 1, y + 1}, {x + step + 1, next + 1}, kDarkLine);
            line(surface, {x, y}, {x + step, next}, colour);
        }
    }
}

}  // namespace

void fill_rows(Surface& surface, const Plate& area, const std::array<std::uint8_t, 3>& rows) {
    for (std::int32_t y = area.y1; y <= area.y2; ++y) {
        const std::uint8_t colour = rows[static_cast<std::size_t>((y - area.y1) % 3)];
        for (std::int32_t x = area.x1; x <= area.x2; ++x) {
            surface.pixels().put({x, y}, colour);
        }
    }
}

void draw_plates(Surface& surface, std::span<const Plate> plates) {
    for (const Plate& p : plates) {
        // Three parts, each with its own start of the row pattern; the first and the last one are two pixels narrower
        // at both sides.
        for (const Plate& part : {Plate{p.x1 + 2, p.y1, p.x2 - 2, p.y1 + 2}, Plate{p.x1, p.y1 + 3, p.x2, p.y2 - 3},
                                  Plate{p.x1 + 2, p.y2 - 2, p.x2 - 2, p.y2}}) {
            fill_rows(surface, part, kPlateRows);
            fill_rows(surface, {part.x1, part.y1, part.x1, part.y2}, kPlateLeft);
            fill_rows(surface, {part.x2, part.y1, part.x2, part.y2}, kPlateRight);
        }
    }
}

render::TextStyle style(std::size_t font, const Colours& colours) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    return s;
}

void print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
           std::string_view text) {
    render::draw_text(surface.pixels(), fonts, style, at, text, surface.clip() ? &*surface.clip() : nullptr);
}

void print_centred(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                   std::int32_t centre_x, std::int32_t y, std::string_view text) {
    print(surface, fonts, style, {centre_x - render::text_width(fonts, style, text) / 2, y}, text);
}

void line(Surface& surface, render::Point a, render::Point b, std::uint8_t colour) {
    render::LinePattern plain{};
    plain.fill(colour);
    render::draw_pattern_line(surface.pixels(), a, b, plain, 0, nullptr);
}

void draw(Surface& surface, const InfoSprite& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

void draw_history_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    draw_plates(surface, kHistoryPlates);
    draw_names(surface, art, view);
    draw_axes(surface, art, view);
    draw_curves(surface, art, view, state);
}

void draw_technology_page(Surface& surface, const InfoArt& art, const InfoState& state) {
    draw_plates(surface, kTechnologyPlates);
    draw_technology_lists(surface, art.technology, state.technology);
}

void draw_races_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    draw_plates(surface, kRacePlates);
    const render::FontSet& fonts = *art.fonts;
    for (std::size_t slot = 0; slot < kRaceCards.size(); ++slot) {
        const std::size_t k = state.race_page * kRaceCards.size() + slot;
        const render::Point at = kRaceCards[slot];
        const std::int32_t centre = at.x + 91;
        surface.set_clip({at.x, at.y, at.x + kRaceCard.w - 1, at.y + kRaceCard.h - 1});
        if (k >= view.stat_empires.size()) {
            print_centred(surface, fonts, style(4, kNormal), centre, at.y, art.no_contact);
        } else {
            const sim::InfoEmpire& e = view.stat_empires[k];
            std::string heading = e.race;
            std::ranges::transform(heading, heading.begin(),
                                   [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
            print_centred(surface, fonts, style(4, kEmpire[e.colour]), centre, at.y, heading);
            const render::FontFace& face = fonts.faces[2];
            std::int32_t y = at.y + 22;
            if (k < art.traits.size()) {  // the loader makes one list for each empire of the view it was given
                for (const std::string& text : art.traits[k]) {
                    print(surface, fonts, style(2, kEmpire[e.colour]), {at.x, y}, text);
                    y += face.height + face.vspace;
                }
            }
        }
        surface.clear_clip();
        line(surface, {at.x + 10, at.y + 17}, {at.x + 173, at.y + 17}, kNormal[6]);
        if (k < view.stat_empires.size() && view.stat_empires[k].eliminated) {
            render::TextStyle red = style(2, kRed);
            red.outline_style = 4;
            red.outline_colour = 176;
            print_centred(surface, fonts, red, centre, at.y + 13, art.eliminated);
        }
    }
}

std::vector<help::StatisticsHelp> statistics_help(const sim::InfoView& view, const InfoState& state) {
    std::vector<help::StatisticsHelp> out;
    const std::size_t first = state.race_page * kRaceCards.size();
    for (std::size_t slot = 0; state.page == InfoPage::races && slot < kRaceCards.size(); ++slot) {
        if (first + slot < view.stat_empires.size()) {
            out.push_back({{kRaceCards[slot].x, kRaceCards[slot].y + 22}, view.stat_empires[first + slot].picks});
        }
    }
    return out;
}

std::vector<std::string> trait_lines(const sim::InfoEmpire& empire, const TraitTexts& texts) {
    // A line starts with the fonts' list mark ('^') and a blank.
    const auto label = [&](std::size_t k) { return k < texts.labels.size() ? texts.labels[k] : std::string{}; };
    std::vector<std::string> out;
    const auto government = static_cast<std::size_t>(std::clamp<int>(empire.picks[0], 0, 7));
    out.push_back("^ " + texts.governments[government]);
    for (std::size_t k = 1; k < empire.picks.size(); ++k) {
        const int value = empire.picks[k];
        if (value == 0) {
            continue;
        }
        std::string text = "^ " + label(k == 15 && value < 0 ? 31 : k);
        if (k == 2) {  // half units: the original prints the three values the races can have
            text += value < 0 ? "-0.5" : (value == 2 ? "+1" : "+2");
        } else if (k == 5) {
            text += value < 0 ? "-" : "+";
            text += value == 2 ? "1 BC" : "0.5 BC";
        } else if (k < 10) {
            text += std::format("{:+}", value);
        }
        out.push_back(std::move(text));
    }
    return out;
}

}  // namespace openmoo2::ui::info
