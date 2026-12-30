// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The graph, technology and race pages of the information screen (docs/re/info-screen.md).
#include <algorithm>
#include <format>
#include <iterator>

#include "info_draw.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"

namespace openmoo2::ui::info {
namespace {

// Row pattern of the white plates.
constexpr std::array<std::uint8_t, 3> kPlateRows{179, 177, 177};
constexpr std::array<std::uint8_t, 3> kPlateLeft{180, 178, 178};
constexpr std::array<std::uint8_t, 3> kPlateRight{178, 176, 176};

// Plates of the history and technology pages.
std::array<Plate, 2> history_plates(const InfoPlaces& p) {
    return {{{220, 60, 609 + p.extra(), 122}, {220, 132, 609 + p.extra(), 413 + p.down()}}};
}
std::array<Plate, 4> technology_plates(const TechnologyPlaces& places) {
    const std::int32_t left = 433 + places.list;
    const std::int32_t right = 612 + places.extra;
    const std::int32_t bottom = 413 + places.down;
    return {{{218, 60, 425 + places.list, bottom},
             {left, 60, right, 104},
             {left, 114, right, 254},
             {left, 264, right, bottom}}};
}

// The graph: the axes cross at (238, 390), one tick mark every 10 pixels with these lengths, over and over.
constexpr std::array<std::int32_t, 10> kTickLength{7, 3, 3, 3, 3, 5, 3, 3, 3, 3};
constexpr std::int32_t kAxisX = 238;
constexpr std::int32_t kAxisY = 390;
constexpr std::int32_t kGraphSteps = 35;
constexpr std::int32_t kGraphWidth = 350;
constexpr std::int32_t kGraphTop = 140;
constexpr std::int32_t kGraphHeight = kAxisY - kGraphTop;  // of the highest value
constexpr std::int32_t kGraphRows = 25;                    // tick marks above the crossing

// The race cards: a plate and the corner of its text. There are eight, in a larger game as many as empires.
constexpr std::size_t kEight = 8;
std::size_t most_cards(const sim::InfoView& view) {
    return view.stat_empires.size() > kEight ? static_cast<std::size_t>(sim::kMostEmpires) : kEight;
}
constexpr std::int32_t kCardHeight = 164;
// One race card of the races page.
struct RaceCard {
    Plate plate{};
    render::Point at{};
    std::int32_t wider = 0;  // than the original's
    std::int32_t higher = 0;
};
RaceCard race_card(const InfoPlaces& places, std::size_t slot) {
    const auto columns = static_cast<std::size_t>(places.card_columns());
    const std::int32_t pitch = places.card_pitch();
    const std::int32_t x = 223 + pitch * static_cast<std::int32_t>(slot % columns);
    const std::int32_t step = places.card_step();
    const std::int32_t y = 60 + step * static_cast<std::int32_t>(slot / columns);
    return {{x, y, x + pitch - 9, y + step - 13}, {x + 3, y + 4}, pitch - 196, step - 183};
}

constexpr std::int32_t kTraitTop = 22;  // of the first trait on a card

// The graph's axes, tick marks and year labels.
void draw_axes(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    std::size_t tick = 0;
    const std::int32_t right = kAxisX + state.places.graph();
    const std::int32_t axis_y = kAxisY + state.places.down();
    for (std::int32_t k = 0; k <= kGraphSteps; ++k) {
        const std::int32_t x = kAxisX - 1 + k * state.places.graph() / kGraphSteps;
        const std::int32_t bottom = axis_y + kTickLength[tick % kTickLength.size()];
        line(surface, {x, axis_y - 1}, {x, bottom}, kDarkLine);
        line(surface, {x + 1, axis_y - 1}, {x + 1, bottom}, kGreenLine);
        ++tick;
    }
    line(surface, {232, axis_y}, {right, axis_y}, kGreenLine);
    line(surface, {kAxisX - 1, kGraphTop}, {kAxisX - 1, axis_y + 6}, kDarkLine);
    line(surface, {kAxisX, kGraphTop}, {kAxisX, axis_y + 6}, kGreenLine);
    tick = 0;
    for (std::int32_t k = 0; k <= kGraphRows; ++k) {
        const std::int32_t y = axis_y - k * state.places.graph_height() / kGraphRows;
        const std::int32_t left = kAxisX - kTickLength[tick % kTickLength.size()];
        surface.pixels().put({left - 1, y}, kDarkLine);
        line(surface, {left, y}, {kAxisX + 1, y}, kGreenLine);
        ++tick;
    }
    const sim::HistoryAxis axis = sim::history_axis(view.stardate);
    const render::TextStyle small = style(1, kNormal);
    for (std::int32_t k = 0; k < 8; ++k) {
        const std::int32_t date = axis.first + k * axis.label_step + view.date_shift;
        const std::int32_t tenth = date % 10;
        const std::string text = tenth == 5 || (view.date_shift != 0 && tenth != 0)
                                     ? std::format("{}{}{}", date / 10, art.date_separator, tenth)
                                     : std::format("{}", date / 10);
        print_centred(surface, *art.fonts, small, kAxisX + 1 + state.places.graph() * k / 7, axis_y + 10, text);
    }
}

// The names over the graph stand three to a column. The original has three columns; more than nine empires get up to
// five narrower ones in a smaller font.
constexpr std::size_t kNameRows = 3;
constexpr std::int32_t kNameTop = 64;
constexpr std::int32_t kNamePitch = 19;
constexpr std::int32_t kWideNames = 112;  // columns from here on hold the original's font
struct NamePlaces {
    std::int32_t left = 0;
    std::int32_t step = 0;
    std::size_t font = 4;
    std::int32_t down = 0;   // of the smaller letters in their line
    std::int32_t width = 0;  // of a name, 0 = as long as it is
    // The room of name `k` of `count`. In the original's columns only a sign on its right needs some.
    [[nodiscard]] std::int32_t room(std::size_t k, std::size_t count) const noexcept {
        return count > 3 * kNameRows || k + kNameRows < count ? width : 0;
    }
};
NamePlaces name_places(std::size_t count, const InfoPlaces& places) {
    if (count > 3 * kNameRows) {
        const std::int32_t sign = access_signs() ? kSignBox + kSignRoom : 0;
        const auto columns = static_cast<std::int32_t>((count + kNameRows - 1) / kNameRows);
        const std::int32_t step = (386 + places.extra()) / columns;
        const bool room = step >= kWideNames;
        return {226 + sign, step, room ? 4U : 2U, room ? 0 : 3, step - 6 - sign};
    }
    const std::int32_t step = count <= 6 ? 150 : 122;
    return {places.middle() + (count <= 3 ? 351 : (count <= 6 ? 295 : 233)), step, 4, 0,
            access_signs() ? step - 6 - kSignBox - kSignRoom : 0};
}
render::Point name_place(const NamePlaces& p, std::size_t k) {
    return {p.left + p.step * static_cast<std::int32_t>(k / kNameRows),
            kNameTop + kNamePitch * static_cast<std::int32_t>(k % kNameRows)};
}

// The empires' names over the graph.
void draw_names(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    const NamePlaces places = name_places(view.graph_empires.size(), state.places);
    for (std::size_t k = 0; k < view.graph_empires.size(); ++k) {
        const render::Point at = name_place(places, k);
        const sim::InfoEmpire& e = view.graph_empires[k];
        render::TextStyle text = style(places.font, empire_text(surface, e.colour));
        std::string name = e.race;
        std::int32_t down = places.down;
        const std::int32_t room = places.room(k, view.graph_empires.size());
        const auto too_long = [&] { return room > 0 && render::text_width(*art.fonts, text, name) > room; };
        for (const std::size_t font : {std::size_t{2}, std::size_t{1}}) {  // a long name gets smaller letters ...
            if (too_long()) {
                text.font = font;
                down = 3;
            }
        }
        while (!name.empty() && too_long()) {  // ... and is cut at last
            name.pop_back();
        }
        print(surface, *art.fonts, text, {at.x, at.y + down}, name);
        // A frame around the name of the lit curve, and a green one where a click lights one.
        const bool lit = state.lit == static_cast<int>(k);
        if (lit || state.pointed == static_cast<int>(k)) {
            const std::int32_t left = at.x - (access_signs() ? 2 : 4);
            const std::int32_t right = at.x + render::text_width(*art.fonts, text, name) + 2;
            const std::uint8_t frame = lit ? text.colours[7] : kGreenLine;
            const std::int32_t top = at.y - 1;
            const std::int32_t bottom = at.y + kNamePitch - 4;
            line(surface, {left, top}, {right, top}, frame);
            line(surface, {left, bottom}, {right, bottom}, frame);
            line(surface, {left, top}, {left, bottom}, frame);
            line(surface, {right, top}, {right, bottom}, frame);
        }
        draw_empire_sign(surface, {at.x - kSignRoom - kSignSize / 2 - 1, at.y + 7}, e.colour);
    }
}

constexpr std::uint8_t kFaintCurve = 183;  // between the lines of the page and its axes

// The chosen curves, one per empire, with its sign at the end.
void draw_curves(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    if (std::ranges::none_of(state.graphs, [](bool on) { return on; })) {
        return;
    }
    const sim::HistoryCurves curves = sim::history_curves(view, state.graphs);
    const std::int32_t step = sim::history_axis(view.stardate).turn_width;
    // The row of a value: the curves are 250 rows high in the original.
    const auto row_of = [&state](auto height) {
        return kAxisY + state.places.down() -
               static_cast<std::int32_t>(height) * state.places.graph_height() / kGraphHeight;
    };
    print(surface, *art.fonts, style(1, kNormal), {246, 138}, std::format("{}", curves.limit));
    // The viewer's curve is on top, a lit one over it; the others have the green of the page then.
    std::vector<std::size_t> order;
    for (std::size_t k = view.graph_empires.size(); k-- > 0;) {
        order.push_back(k);
    }
    // Where the signs at the curves' ends stand when none is lit. A curve's shadow, and a lit curve, take one column
    // more than its last point.
    constexpr std::int32_t kBehind = 2 + kSignRoom + kSignSize / 2;
    constexpr std::int32_t kLastSign = 27;  // columns from the end of the axis to the middle of the last sign
    const std::int32_t right = kAxisX + state.places.graph() + kLastSign;
    std::vector<render::Point> ends;
    for (const std::vector<std::uint32_t>& curve : curves.heights) {
        const auto last = static_cast<std::int32_t>(std::max<std::size_t>(curve.size(), 1) - 1);
        ends.push_back({kAxisX + last * step * state.places.graph() / kGraphWidth + kBehind,
                        row_of(curve.empty() ? 0U : curve.back())});
    }
    const std::vector<render::Point> signs = history_sign_places(ends, row_of(kGraphHeight), row_of(0), right);
    const auto lit = state.lit < 0 ? view.graph_empires.size() : static_cast<std::size_t>(state.lit);
    std::ranges::stable_partition(order, [lit](std::size_t k) { return k != lit; });
    for (const std::size_t k : order) {
        const bool faint = lit < view.graph_empires.size() && k != lit;
        const std::uint8_t colour = faint ? kFaintCurve : empire_text(surface, view.graph_empires[k].colour)[7];
        for (std::size_t i = 0; i + 1 < curves.heights[k].size(); ++i) {
            const auto turn = static_cast<std::int32_t>(i);
            const std::int32_t x = kAxisX + turn * step * state.places.graph() / kGraphWidth;
            const std::int32_t next_x = kAxisX + (turn + 1) * step * state.places.graph() / kGraphWidth;
            const std::int32_t y = row_of(curves.heights[k][i]);
            const std::int32_t next = row_of(curves.heights[k][i + 1]);
            if (k == lit) {  // twice as thick, without a gap in its steep parts
                line(surface, {x + 1, y}, {next_x + 1, next}, colour);
                line(surface, {x, y + 1}, {next_x, next + 1}, colour);
            } else {
                line(surface, {x + 1, y + 1}, {next_x + 1, next + 1}, kDarkLine);
            }
            line(surface, {x, y}, {next_x, next}, colour);
        }
    }
    // The signs at the curves' ends, over all curves: each on a spot of its own, a lit one alone and at its own end.
    for (const std::size_t k : order) {
        if (curves.heights[k].size() <= 1 || (lit < view.graph_empires.size() && k != lit)) {
            continue;
        }
        draw_empire_sign(surface, k == lit ? history_sign_place(ends[k], k, right) : signs[k],
                         view.graph_empires[k].colour);
    }
}

}  // namespace

// Drawing helpers shared by the pages (info_draw.hpp).
Colours empire_text(const Surface& surface, std::uint8_t colour) {
    const EmpireInk ink(surface.palette(), kInfoEmpires, colour);
    Colours out = kEmpire[ink.row()];
    std::ranges::transform(out, out.begin(), [&ink](std::uint8_t c) { return ink(c); });
    return out;
}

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

// The history graph page.
void draw_history_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    draw_plates(surface, history_plates(state.places));
    draw_names(surface, art, view, state);
    draw_axes(surface, art, view, state);
    draw_curves(surface, art, view, state);
}

// The technology page.
void draw_technology_page(Surface& surface, const InfoArt& art, const InfoState& state) {
    draw_plates(surface, technology_plates(state.technology.places));
    draw_technology_lists(surface, art.technology, state.technology);
}

// The races page: a card per contacted empire with its traits.
void draw_races_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    const render::FontSet& fonts = *art.fonts;
    const std::size_t cards = state.places.cards();
    for (std::size_t slot = 0; slot < cards; ++slot) {
        const std::size_t k = state.race_page * cards + slot;
        if (k >= most_cards(view)) {
            break;
        }
        const RaceCard card = race_card(state.places, slot);
        draw_plates(surface, std::array{card.plate});
        const render::Point at = card.at;
        const std::int32_t centre = at.x + 91 + card.wider / 2;
        surface.set_clip({at.x, at.y, at.x + 182 + card.wider, at.y + kCardHeight + card.higher - 1});
        if (k >= view.stat_empires.size()) {
            print_centred(surface, fonts, style(4, kNormal), centre, at.y, art.no_contact);
        } else {
            const sim::InfoEmpire& e = view.stat_empires[k];
            std::string heading = e.race;
            std::ranges::transform(heading, heading.begin(),
                                   [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
            const render::TextStyle name = style(4, empire_text(surface, e.colour));
            print_centred(surface, fonts, name, centre, at.y, heading);
            draw_empire_sign(surface, {centre - render::text_width(fonts, name, heading) / 2 - kSignBox, at.y + 7},
                             e.colour);
            if (k < art.traits.size()) {  // the loader makes one list for each empire of the view it was given
                const std::vector<std::string>& traits = art.traits[k];
                const RaceTraitPlaces places = race_trait_places(fonts, traits.size(), card.higher, state.all_traits);
                const render::TextStyle text = style(places.font, empire_text(surface, e.colour));
                std::int32_t y = at.y + kTraitTop;
                for (const std::string& trait : traits) {
                    print(surface, fonts, text, {at.x, y}, trait);
                    y += places.pitch;
                }
            }
        }
        surface.clear_clip();
        line(surface, {at.x + 10, at.y + 17}, {at.x + 173 + card.wider, at.y + 17}, kNormal[6]);
        if (k < view.stat_empires.size() && view.stat_empires[k].eliminated) {
            render::TextStyle red = style(2, kRed);
            red.outline_style = 4;
            red.outline_colour = 176;
            print_centred(surface, fonts, red, centre, at.y + 13, art.eliminated);
        }
    }
}

std::size_t race_pages(const sim::InfoView& view, const InfoPlaces& places) noexcept {
    return std::max<std::size_t>((view.stat_empires.size() + places.cards() - 1) / places.cards(), 1);
}

bool lights_curves(const sim::InfoView& view) noexcept {
    return view.graph_empires.size() > kEight;
}

render::Rect name_field(const sim::InfoView& view, const InfoPlaces& places, std::size_t empire) {
    const NamePlaces names = name_places(view.graph_empires.size(), places);
    const render::Point corner = name_place(names, empire);
    const std::int32_t sign = access_signs() ? kSignBox : 0;  // it belongs to its name, not to the one before
    return {corner.x - 3 - sign, corner.y - 1, names.step - 3, kNamePitch};
}

int name_at(const sim::InfoView& view, const InfoPlaces& places, render::Point at) {
    for (std::size_t k = 0; k < view.graph_empires.size(); ++k) {
        if (name_field(view, places, k).contains(at)) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

// Help places of the race cards: the lines stand as the card draws them.
std::vector<help::StatisticsHelp> statistics_help(const render::FontSet& fonts, const sim::InfoView& view,
                                                  const InfoState& state) {
    std::vector<help::StatisticsHelp> out;
    const std::size_t first = state.race_page * state.places.cards();
    for (std::size_t slot = 0; state.page == InfoPage::races && slot < state.places.cards(); ++slot) {
        if (first + slot < view.stat_empires.size()) {
            const RaceCard card = race_card(state.places, slot);
            const auto& picks = view.stat_empires[first + slot].picks;
            // The government always has a line, a pick when it is not 0.
            const auto lines = 1 + (std::ssize(picks) - 1 - std::count(picks.begin() + 1, picks.end(), 0));
            const RaceTraitPlaces places =
                race_trait_places(fonts, static_cast<std::size_t>(lines), card.higher, state.all_traits);
            out.push_back({{card.at.x, card.at.y + kTraitTop}, picks, places.pitch});
        }
    }
    return out;
}

// One line per trait of a race that differs from the normal.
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

namespace openmoo2::ui {

// Letters and step of a race's traits (see the header).
RaceTraitPlaces race_trait_places(const render::FontSet& fonts, std::size_t count, std::int32_t higher, bool all) {
    const auto pitch_of = [&](std::size_t font) { return fonts.faces[font].height + fonts.faces[font].vspace; };
    const RaceTraitPlaces original{.font = 2, .pitch = pitch_of(2)};
    if (!all || count < 2) {
        return original;
    }
    const std::int32_t room = info::kCardHeight + higher - info::kTraitTop;
    const auto steps = static_cast<std::int32_t>(count) - 1;
    for (const std::size_t font : {std::size_t{2}, std::size_t{1}}) {
        // The last line needs its letters only.
        const std::int32_t pitch = std::min(pitch_of(font), (room - fonts.faces[font].height) / steps);
        if (pitch >= fonts.faces[font].height) {
            return {.font = font, .pitch = pitch};
        }
    }
    return {.font = 1, .pitch = fonts.faces[1].height};  // more than a race can have
}

}  // namespace openmoo2::ui
