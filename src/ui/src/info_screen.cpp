// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The information screen: loading its pictures and texts, drawing the chart and pages, and its input.
#include "openmoo2/ui/info_screen.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "info_draw.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/info_codex.hpp"
#include "openmoo2/ui/map_values.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

// Archives, picture entries and message numbers.
constexpr std::string_view kArchive = "INFO.LBX";
constexpr std::string_view kTexts = "BILLTEXT.LBX";
// Picture entries.
constexpr std::size_t kPointerEntry = 1;  // its palette is the screen's
constexpr std::size_t kReturnEntry = 2;
constexpr std::size_t kPageButtonEntry = 3;
constexpr std::size_t kGraphButtonEntry = 8;
constexpr std::size_t kArrowEntry = 12;  // up, down
constexpr std::size_t kArrowButtonEntry = 14;
constexpr std::size_t kTabEntry = 16;
constexpr std::size_t kMoreEntry = 20;
constexpr std::size_t kBackEntry = 21;
constexpr std::size_t kBarEntry = 22;
constexpr std::size_t kCapEntry = 23;
constexpr std::size_t kLegendEntry = 24;
constexpr std::size_t kBaseEntry = 25;
// Messages.
constexpr std::size_t kMsgTitle = 5;  // + page
constexpr std::size_t kMsgEliminated = 14;
constexpr std::size_t kMsgNoContact = 15;
constexpr std::size_t kMsgIncome = 17;
constexpr std::size_t kMsgMaintenance = 18;
constexpr std::size_t kMsgValue = 19;  // + value of the chart
constexpr std::size_t kMsgNetIncome = 27;
constexpr std::size_t kEStringGovernment = 636;  // + government

// Places of the buttons.
constexpr std::array<render::Point, sim::kInfoPages> kPageButtonAt{
    {{21, 50}, {21, 77}, {21, 102}, {21, 128}, {21, 154}}};
constexpr std::int32_t kPageWordsGap = 10;  // "page 1 of 4" left of it ...
constexpr std::size_t kFullPages = 8;       // ... with more empires than the original has
// Names of the places for the mark: those of a page, and those of the traits on one page of the race statistics.
constexpr std::int64_t kNamesPerPage = 1'000'000;
constexpr std::size_t kTraitNames = 1000;
constexpr std::int32_t kManyTurns = 10;  // Page Up and Page Down in the curves

// The menu of this window.
InfoMenu menu_of(const InfoState& state) noexcept {
    return info_menu(state.own != nullptr, state.own == nullptr || state.own->book);
}
// The page whose button stands at a place of the menu: the shown one, else the first there.
InfoPage button_page(const InfoState& state, std::size_t place) noexcept {
    const InfoMenu menu = menu_of(state);
    return menu.at(place).has(state.page) ? state.page : menu.at(place).first;
}
// The page a click on the place turns to.
InfoPage next_page(const InfoState& state, std::size_t place) noexcept {
    const InfoMenuPlace here = menu_of(state).at(place);
    return state.page == here.first && here.second ? *here.second : here.first;
}

// The chart: seven colours per bar and eight per legend text.
// The chart: seven colours per bar and eight per legend text.
constexpr std::array<std::array<std::uint8_t, 7>, sim::kInfoChartValues> kBarColours{{
    {176, 152, 153, 154, 155, 156, 157},
    {176, 13, 15, 17, 19, 20, 22},
    {176, 164, 165, 166, 167, 168, 169},
    {176, 170, 171, 172, 173, 174, 175},
    {176, 158, 159, 160, 161, 162, 163},
    {176, 146, 147, 148, 149, 150, 151},
    {176, 181, 182, 183, 184, 185, 186},
}};
constexpr std::array<info::Colours, sim::kInfoChartValues> kLegendColours{{
    {155, 2, 2, 2, 3, 3, 4, 4},
    {13, 2, 2, 2, 3, 3, 4, 4},
    {164, 2, 2, 2, 3, 3, 4, 4},
    {170, 2, 2, 2, 3, 3, 4, 4},
    {158, 2, 2, 2, 3, 3, 4, 4},
    {146, 2, 3, 3, 3, 3, 4, 4},
    {181, 2, 2, 2, 3, 3, 4, 4},
}};
constexpr std::array<std::uint8_t, sim::kInfoChartValues> kLegendNameGround{0, 20, 168, 174, 162, 151, 185};
constexpr std::int32_t kBarY = 212;
constexpr std::int32_t kBarHeight = 108;
constexpr std::int32_t kCapTop = 99;  // rows of the bar's picture
constexpr std::int32_t kBaseTop = 102;

// Replaces the palette values 1..7 of a picture by the chart value's colours.
using BarColours = std::array<std::uint8_t, 7>;

void recolour(std::vector<std::uint8_t>& bytes, const BarColours& colours) {
    for (std::uint8_t& value : bytes) {
        if (value >= 1 && value <= colours.size()) {
            value = colours[value - 1U];
        }
    }
}

// The pixels of a sprite on a canvas of its own (0 = transparent).
render::Framebuffer8 unpacked(const render::Sprite& sprite) {
    render::Framebuffer8 out(sprite.size);
    render::draw_sprite(out, sprite, {0, 0}, nullptr);
    return out;
}

// One bar: the column sinks by the missing percent; the cap picture cuts its point (what lies under the picture's empty
// pixels goes) and the base picture draws the edge.
InfoSprite make_bar(const render::Framebuffer8& column, const render::Framebuffer8& cap,
                    const render::Framebuffer8& base, std::int32_t percent, const BarColours& colours) {
    render::Framebuffer8 bar({column.width(), kBarHeight});
    const auto lay = [&](const render::Framebuffer8& picture, std::int32_t top, bool cut) {
        for (std::int32_t y = 0; y < picture.height(); ++y) {
            for (std::int32_t x = 0; x < picture.width(); ++x) {
                const std::uint8_t value = picture.at({x, y});
                if (cut ? value == 0 : value != 0) {
                    bar.put({x, y + top}, cut ? std::uint8_t{0} : value);
                }
            }
        }
    };
    lay(column, 100 - percent, false);
    lay(cap, kCapTop, true);
    lay(base, kBaseTop, false);
    render::Sprite out;
    out.size = {bar.width(), bar.height()};
    out.coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < bar.height(); ++y) {
        for (std::int32_t x = 0; x < bar.width(); ++x) {
            out.bytes.push_back(bar.at({x, y}));
        }
    }
    recolour(out.bytes, colours);
    return std::make_shared<const render::Sprite>(std::move(out));
}

// With `access_signs`: the number that ties a bar of the chart to its line in the legend.
void draw_chart_number(Surface& surface, const render::FontSet& fonts, std::size_t value, render::Point middle_top) {
    if (access_signs()) {
        info::print_centred(surface, fonts, access_label(surface, 1), middle_top.x, middle_top.y,
                            std::to_string(value));
    }
}

}  // namespace

IncomeLine income_line(const render::FontSet& fonts, std::int32_t income, std::string_view suffix, char separator) {
    constexpr std::int32_t kNameMiddle = 108, kGap = 4;
    const std::size_t begin = suffix.find_first_not_of(' ');
    suffix.remove_prefix(begin == std::string_view::npos ? suffix.size() : begin);
    const std::size_t space = suffix.find(' ');
    const std::string unit{space == std::string_view::npos ? std::string_view{} : suffix.substr(0, space)};
    IncomeLine line;
    line.word = suffix.substr(space == std::string_view::npos ? 0 : space + 1);
    const std::string whole = grouped_number(income, separator);
    const std::string brief = income >= 1000 || income <= -1000 ? std::format("{}k", income / 1000) : whole;
    const auto amount = [&unit](const std::string& number, bool with_unit) {
        const std::string padded = std::format("{:>3}", number);
        return with_unit && !unit.empty() ? std::format("{} {}", padded, unit) : padded;
    };
    render::TextStyle style = info::style(2, info::kNormal);
    // From the best to the tightest; the last one stands even if a language's word were too long for it.
    const std::array<std::pair<std::string, std::int32_t>, 4> tries{
        {{amount(whole, true), 0}, {amount(whole, true), 1}, {amount(brief, true), 1}, {amount(brief, false), 1}}};
    for (const auto& [text, hspace] : tries) {
        line.amount = text;
        line.hspace = hspace;
        if (hspace != 0) {
            style.hspace = hspace;
        }
        const std::int32_t after = kIncomeAmountAt + render::text_width(fonts, style, text) + kGap;
        const std::int32_t wide = render::text_width(fonts, style, line.word);
        // Centred like the names; further right when the amount needs the room, further left when the line ends.
        const std::int32_t leftmost = after + (wide + 1) / 2;
        const std::int32_t rightmost = kIncomeLineEnd - wide / 2;
        line.word_middle = std::max(leftmost, std::min(kNameMiddle, rightmost));
        if (leftmost <= rightmost) {
            break;
        }
    }
    return line;
}

// The bars of the maintenance, the last value rightmost.
std::array<std::optional<std::int32_t>, sim::kInfoChartValues> maintenance_bar_places(const sim::InfoChart& chart,
                                                                                      bool remake) {
    std::array<std::optional<std::int32_t>, sim::kInfoChartValues> out{};
    const auto drawn = static_cast<std::int32_t>(
        std::count_if(chart.percent.begin() + 1, chart.percent.end(), [](std::int32_t p) { return p > 0; }));
    const std::int32_t others = remake ? drawn : chart.bars - 1;
    if (others <= 0) {
        return out;
    }
    std::int32_t x = ((others - 1) * 18 - 24) / 2 + 120;
    for (std::size_t k = sim::kInfoChartValues - 1; k > 0; --k) {
        if (chart.percent[k] > 0) {
            out[k] = x;
            x -= 18;
        }
    }
    return out;
}

namespace {

// So many signs stand side by side behind a curve that ends at `x`.
std::int32_t signs_across(std::int32_t x, std::int32_t right) noexcept {
    constexpr std::int32_t kAcross = 4;
    return std::clamp((right - x) / kSignBox + 1, 1, kAcross);
}

}  // namespace

render::Point history_sign_place(render::Point end, std::size_t k, std::int32_t right) noexcept {
    return {end.x + static_cast<std::int32_t>(k) % signs_across(end.x, right) * kSignBox, end.y};
}

// Curve ends that fall on one spot: signs side by side, then rows in turn above and below, inside the graph.
std::vector<render::Point> history_sign_places(std::span<const render::Point> ends, std::int32_t top,
                                               std::int32_t bottom, std::int32_t right) {
    std::vector<render::Point> out;
    const auto free = [&out](render::Point at) {
        return std::ranges::none_of(out, [at](render::Point other) {
            return std::abs(at.x - other.x) < kSignBox && std::abs(at.y - other.y) < kSignBox;
        });
    };
    for (std::size_t k = 0; k < ends.size(); ++k) {
        const std::int32_t across = signs_across(ends[k].x, right);
        const std::int32_t own = static_cast<std::int32_t>(k) % across;
        const render::Point alone = history_sign_place(ends[k], k, right);
        render::Point at = alone;
        bool found = free(at);
        for (std::int32_t n = 0; !found && n <= 2 * ((bottom - top) / kSignBox); ++n) {
            // Rows 0, 1 above, 1 below, 2 above ...
            const std::int32_t row = (n % 2 == 1 ? -(n + 1) / 2 : n / 2) * kSignBox;
            const std::int32_t y = ends[k].y + row;
            if (row != 0 && (y < top || y > bottom)) {
                continue;
            }
            for (std::int32_t c = 0; !found && c < across; ++c) {
                at = {ends[k].x + (own + c) % across * kSignBox, y};
                found = free(at);
            }
        }
        out.push_back(found ? at : alone);
    }
    return out;
}

namespace {

// Income chart: one bar per value, the legends (`down` rows lower than in the original) and the net income.
// `in_column`: the Remake's income line and its bars, centred by those drawn.
void draw_chart(Surface& surface, const InfoArt& art, const sim::InfoView& view, std::int32_t down, bool in_column) {
    const render::FontSet& fonts = *art.fonts;
    const sim::InfoChart chart = sim::info_chart(view.chart);
    info::draw(surface, art.bars[0], {30, kBarY});
    const auto places = maintenance_bar_places(chart, in_column);
    // From the right to the left as the original: the bars are wider than their distance, the left one lies on top.
    for (std::size_t k = sim::kInfoChartValues - 1; k > 0; --k) {
        if (const auto x = places[k]) {
            info::draw(surface, art.bars[k], {*x, kBarY});
            draw_chart_number(surface, fonts, k, {*x + 9, kBarY + 95});
        }
    }
    for (std::size_t k = 0; k < sim::kInfoChartValues; ++k) {
        const render::Point at{25, 344 + down + 16 * static_cast<std::int32_t>(k)};
        info::draw(surface, art.legends[k], at);
        if (k > 0) {
            draw_chart_number(surface, fonts, k, {at.x + 9, at.y + 5});
        }
        surface.set_clip({at.x, at.y, at.x + 159, at.y + 19});
        render::TextStyle text = info::style(2, kLegendColours[k]);
        if (k == 0 && in_column) {
            const IncomeLine line = income_line(fonts, view.chart[0], art.value_names[0], art.german ? ' ' : ',');
            if (line.hspace != 0) {
                text.hspace = line.hspace;
            }
            info::print(surface, fonts, text, {at.x + kIncomeAmountAt, at.y + 3}, line.amount);
            info::print_centred(surface, fonts, text, at.x + line.word_middle, at.y + 3, line.word);
        } else if (k == 0) {
            const std::string income = std::format("{}{}", view.chart[0], art.value_names[0]);
            if (render::text_width(fonts, text, income) > 126) {
                text.hspace = 1;
            }
            info::print_centred(surface, fonts, text, at.x + 92, at.y + 3, income);
        } else {
            info::print(surface, fonts, text, {at.x + 27, at.y + 3}, std::format("{:3}%", chart.percent[k]));
            text.colours = {kLegendNameGround[k], 1, 2, 2, 3, 3, 4, 4};
            info::print_centred(surface, fonts, text, at.x + 108, at.y + 3, art.value_names[k]);
        }
        surface.clear_clip();
    }
    const render::TextStyle small = info::style(1, info::kNormal);
    info::print_centred(surface, fonts, small, 42, 324, art.income_label);
    info::print_centred(surface, fonts, small, 120, 324, art.maintenance_label);
    info::print_centred(surface, fonts, info::style(2, view.net_income < 0 ? info::kRed : info::kNormal), 105, 196,
                        art.net_income);
}

}  // namespace

// Loads everything the screen draws; the first failure is the error, the pictures are made last.
Expected<std::shared_ptr<const InfoArt>, std::string> load_info_art(Assets& assets, const sim::InfoView& view,
                                                                    std::span<const SummaryRow> own_rows) {
    auto art = std::make_shared<InfoArt>();
    std::string error;
    const auto keep = [&](const std::string& what) {
        if (error.empty()) {
            error = what;
        }
    };
    const auto sprite = [&](std::size_t entry, std::size_t frame = 0) -> InfoSprite {
        auto s = assets.sprite(kArchive, entry, frame);
        if (!s) {
            keep(s.error());
            return nullptr;
        }
        return *s;
    };
    const auto message = [&](std::size_t number) -> std::string {
        auto m = assets.language_message(kTexts, number);
        if (!m) {
            keep(m.error());
            return {};
        }
        return *m;
    };
    if (auto picture = assets.picture(kArchive, kPointerEntry)) {
        art->palette = (*picture)->palette;
    } else {
        keep(picture.error());
    }
    art->background = sprite(0);
    const InfoSprite pointer = sprite(kPointerEntry);
    const InfoSprite bar = sprite(kBarEntry);
    const InfoSprite cap = sprite(kCapEntry);
    const InfoSprite legend = sprite(kLegendEntry);
    const InfoSprite base = sprite(kBaseEntry);
    for (std::size_t f = 0; f < 2; ++f) {
        for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
            art->page_buttons[p][f] = sprite(kPageButtonEntry + p, f);
        }
        for (std::size_t g = 0; g < sim::kHistoryGraphs; ++g) {
            art->graph_buttons[g][f] = sprite(kGraphButtonEntry + g, f);
        }
        art->more_button[f] = sprite(kMoreEntry, f);
        art->back_button[f] = sprite(kBackEntry, f);
        art->arrows[f] = sprite(kArrowEntry + f);
        art->arrow_buttons[f] = sprite(kArrowButtonEntry + f);
        for (std::size_t t = 0; t < kReportTabs; ++t) {
            art->technology.tabs[t][f] = sprite(kTabEntry + t, f);
        }
    }
    art->technology.arrow_up = art->arrows[0];
    art->technology.arrow_down = art->arrows[1];
    art->technology.arrow_buttons = art->arrow_buttons;
    if (art->background) {
        set_released_tabs(art->technology, *art->background);
    }
    art->return_pressed = pressed_picture(assets, kArchive, kReturnEntry);
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
        art->technology.fonts = *fonts;
    } else {
        keep(fonts.error());
    }
    art->german = assets.language() == 1;
    art->date_separator = assets.language() == 0 ? '.' : ',';
    art->body_font = assets.language() == 1 || assets.language() == 2 ? 3 : 4;
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        art->titles[p] = message(kMsgTitle + p);
    }
    if (art->palette && art->page_buttons[1][0]) {
        // The words of the menu are pictures, in English in every edition; so are the new ones.
        Surface colours;
        colours.apply(*art->palette);
        for (const InfoPage page : {InfoPage::over_time, InfoPage::game_wars}) {
            const auto own = static_cast<std::size_t>(page);
            art->page_buttons.at(own) = info::own_menu_button(*art, page, colours.palette());
            art->titles.at(own) = info::own_page_title(page, art->german);
        }
    }
    art->income_label = message(kMsgIncome);
    art->maintenance_label = message(kMsgMaintenance);
    for (std::size_t k = 0; k < sim::kInfoChartValues; ++k) {
        art->value_names[k] = message(kMsgValue + k);
    }
    art->eliminated = message(kMsgEliminated);
    art->no_contact = message(kMsgNoContact);
    for (const char c : message(kMsgNetIncome)) {
        if (static_cast<unsigned char>(c) == 0x82) {  // the code of a number in the game's messages
            art->net_income += std::format("{}", view.net_income);
        } else {
            art->net_income += c;
        }
    }
    info::TraitTexts traits;
    if (auto texts = content::load_race_texts(assets.files(), assets.language())) {
        traits.labels = std::move(texts->labels);
    } else {
        keep(texts.error());
    }
    if (auto strings = assets.e_strings()) {
        for (std::size_t g = 0; g < traits.governments.size(); ++g) {
            if (const auto name = (*strings)->at(kEStringGovernment + g)) {
                traits.governments[g] = std::string{*name};
            }
        }
    } else {
        keep(strings.error());
    }
    for (const sim::InfoEmpire& empire : view.stat_empires) {
        art->traits.push_back(info::trait_lines(empire, traits));
    }
    std::array<bool, 256> known{};
    known.fill(true);  // the page lists only the viewer's own technologies
    keep(load_technology_lists(assets, view.tabs, known, art->technology));
    if (art->fonts) {
        keep(info::load_summary(assets, view, own_rows, *art));
    }
    keep(info::load_reference(assets, *art));
    if (!error.empty()) {
        OPENMOO2_LOG_WARN("ui", "information screen: not loaded: {}", error);
        return Unexpected<std::string>{std::format("information screen: {}", error)};
    }
    const sim::InfoChart chart = sim::info_chart(view.chart);
    for (std::size_t k = 0; k < sim::kInfoChartValues; ++k) {
        if (k == 0 || chart.percent[k] > 0) {
            art->bars[k] = make_bar(unpacked(*bar), unpacked(*cap), unpacked(*base), chart.percent[k], kBarColours[k]);
        }
        render::Sprite strip = *legend;
        recolour(strip.bytes, kBarColours[k]);
        art->legends[k] = std::make_shared<const render::Sprite>(std::move(strip));
    }
    art->pointer_images = pointer_from(*pointer);
    return std::shared_ptr<const InfoArt>{std::move(art)};
}

// Showing the history page with no graph chosen switches all on.
static void switch_graphs_on(InfoState& state) {
    if (state.page == InfoPage::history && std::ranges::none_of(state.graphs, [](bool on) { return on; })) {
        state.graphs.fill(true);
    }
}

// Opens on the page and graphs kept from last time.
InfoState initial_info_state(const sim::InfoView& view) {
    InfoState state;
    state.page = page_in_menu(info_menu(false), static_cast<InfoPage>(std::min(view.page, kAllInfoPages - 1)));
    state.graphs = view.graphs;
    switch_graphs_on(state);
    return state;
}

// The whole screen with the chosen page.
void draw_info(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state) {
    surface.clear_clip();
    surface.fill(0);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (std::ranges::any_of(view.stat_empires, [](const auto& e) { return is_new_colour(e.colour); }) ||
        std::ranges::any_of(view.graph_empires, [](const auto& e) { return is_new_colour(e.colour); })) {
        add_empire_colours(surface, kInfoEmpires);
    }
    surface.set_pointer_images(art.pointer_images);
    const InfoPlaces& places = state.places;
    info::fill_rows(surface, {212, 23, 620 + places.extra(), 457 + places.down()}, {178, 179, 179});
    info::draw(surface, state.wide_background ? state.wide_background : art.background, {0, 0});
    const render::FontSet& fonts = *art.fonts;
    info::print_centred(surface, fonts, info::style(4, info::kNormal), 151, 27,
                        std::format("{}{}{}", (view.stardate + view.date_shift) / 10, art.date_separator,
                                    (view.stardate + view.date_shift) % 10));
    draw_chart(surface, art, view, places.down(), state.income_in_column);
    const auto page = static_cast<std::size_t>(state.page);
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        const InfoPage there = button_page(state, p);
        info::draw(surface, art.page_buttons.at(static_cast<std::size_t>(there))[there == state.page ? 1 : 0],
                   kPageButtonAt[p]);
    }
    const std::size_t title = is_own_page(state.page) ? info::title_font(art, places, art.titles.at(page)) : 5;
    info::print_centred(surface, fonts, info::style(title, info::kNormal), 416 + places.middle(), 31,
                        art.titles.at(page));
    switch (state.page) {
        case InfoPage::history:
            for (std::size_t g = 0; g < sim::kHistoryGraphs; ++g) {
                info::draw(surface, art.graph_buttons[g][state.graphs[g] ? 1 : 0], graph_button_at(places, g));
            }
            info::draw_history_page(surface, art, view, state);
            break;
        case InfoPage::technology:
            info::draw_technology_page(surface, art, state);
            break;
        case InfoPage::races:
            if (const std::size_t pages = info::race_pages(view, places); pages > 1) {
                const render::Point at = more_button_at(places);
                info::draw(surface, art.more_button[0], at);
                if (view.stat_empires.size() > kFullPages) {
                    const render::TextStyle plain = info::style(2, info::kNormal);
                    const std::string words = art.german ? std::format("Seite {} von {}", state.race_page + 1, pages)
                                                         : std::format("Page {} of {}", state.race_page + 1, pages);
                    info::print(surface, fonts, plain,
                                {at.x - kPageWordsGap - render::text_width(fonts, plain, words), at.y + 4}, words);
                }
            }
            info::draw_races_page(surface, art, view, state);
            break;
        case InfoPage::summary:
            info::draw_summary_page(surface, art, state);
            break;
        case InfoPage::reference:
            info::draw_reference_page(surface, art, state);
            break;
        case InfoPage::over_time:
            info::draw_over_time_page(surface, art, state);
            break;
        case InfoPage::game_wars:
            info::draw_game_page(surface, art, state);
            break;
    }
}

// See the header.
InfoScreen::InfoScreen(sim::InfoView view, std::shared_ptr<const InfoArt> art)
    : view_(std::move(view)), art_(std::move(art)), state_(initial_info_state(view_)) {
    OPENMOO2_LOG_DEBUG("ui", "info screen opens: page {}", static_cast<int>(state_.page));
}

// The app's storage of page and graph choice.
void InfoScreen::set_keep(Keep keep) {
    keep_ = std::move(keep);
    if (keep_.graphs && state_.graphs != view_.graphs) {
        keep_.graphs(state_.graphs, false);
    }
}

void InfoScreen::set_own_pages(std::shared_ptr<const OwnPages> own) {
    state_.own = std::move(own);
    state_.page = page_in_menu(menu_of(state_), static_cast<InfoPage>(std::min(view_.page, kAllInfoPages - 1)));
    state_.looked_turn.reset();
    make_frame();
}

void InfoScreen::set_codex(Codex codex) {
    codex_ = std::move(codex);
    make_frame();
}

bool InfoScreen::codex_at(render::Point at) const noexcept {
    return state_.places.codex && codex_field(state_.places).contains(at);
}

void InfoScreen::make_frame() {
    InfoPlaces& places = state_.places;
    places.codex = codex_.open && state_.own && state_.own->book;
    state_.wide_background = nullptr;
    codex_look_ = nullptr;
    return_look_at_ = {kInfoReturn.x + places.extra() + kOldFrameEnd, kInfoReturn.y + places.down()};
    return_look_ = places.codex && art_->return_pressed
                       ? std::make_shared<const render::Sprite>(return_beside_codex(*art_->return_pressed))
                       : nullptr;
    if (!art_->background) {
        return;
    }
    if (places.original_size() && !places.codex) {
        press_plates(*art_->background);
        return;  // the original's own picture
    }
    render::Sprite frame =
        places.original_size()
            ? *art_->background
            : make_wide_info_background(*art_->background, {places.width, places.height}, InfoFrame::information);
    if (places.codex && art_->palette) {
        frame = with_codex(frame, places, *art_->palette);
    }
    press_plates(frame);
    state_.wide_background = std::make_shared<const render::Sprite>(std::move(frame));
}

// Remake: how RETURN and CODEX look held down, made of the finished frame (#2621). A picture of a mod that shows
// something stays; Classic keeps the original's, in which nothing is seen.
void InfoScreen::press_plates(const render::Sprite& frame) {
    const InfoPlaces& places = state_.places;
    if (!state_.own || !art_->palette || frame.size != render::Size{places.width, places.height}) {
        return;  // a background of another size (a mod) has no plate where ours is looked for
    }
    const render::Point plate{kInfoPlate.x + places.extra(), kInfoPlate.y + places.down()};
    const auto pressed = [&](render::Point at) {
        return std::make_shared<const render::Sprite>(pressed_plate(frame, at, *art_->palette));
    };
    // Beside CODEX a part of the data's picture is left out; what counts is what is left.
    const bool shown =
        return_look_ ? shows_press(*art_->background, *return_look_, {kInfoReturn.x + kOldFrameEnd, kInfoReturn.y})
                     : art_->return_pressed &&
                           shows_press(*art_->background, *art_->return_pressed, {kInfoReturn.x, kInfoReturn.y});
    if (!shown) {
        return_look_ = pressed(plate);
        return_look_at_ = plate;
    }
    if (places.codex) {
        codex_look_ = pressed({plate.x - kCodexColumns, plate.y});
    }
}

// Another switch since the last look: the menu with or without the two lists that the encyclopedia holds, too. A page
// that is not in it any more gives way to the one of its place.
void InfoScreen::look_at_book() {
    if (!state_.own || !book_ || book_() == state_.own->book) {
        return;
    }
    auto own = std::make_shared<OwnPages>(*state_.own);
    own->book = !own->book;
    state_.own = std::move(own);
    OPENMOO2_LOG_DEBUG("ui", "info screen: the encyclopedia is {} now", state_.own->book ? "on" : "off");
    make_frame();
    if (const InfoPage page = page_in_menu(menu_of(state_), state_.page); page != state_.page) {
        turn_to(page);
    }
}

// The curves show another turn; at the last one they show now again.
void InfoScreen::look_at_turn(std::int32_t steps) {
    if (!state_.own || state_.own->turns.size() < 2) {
        return;
    }
    const std::size_t last = state_.own->turns.size() - 1;
    const std::size_t to = turn_beside(state_.own->turns, state_.looked_turn.value_or(last), steps);
    state_.looked_turn = to < last ? std::optional{to} : std::nullopt;
}

// Turns to a page.
void InfoScreen::turn_to(InfoPage page) {
    state_.page = page;
    state_.looked_turn.reset();
    OPENMOO2_LOG_DEBUG("ui", "info screen: page {}", static_cast<int>(page));
    const auto before = state_.graphs;
    switch_graphs_on(state_);
    if (keep_.graphs && state_.graphs != before) {
        keep_.graphs(state_.graphs, false);
    }
}

// New size: the lists are cut anew and start at their first page.
void InfoScreen::canvas_changed() {
    const std::int32_t before = std::exchange(state_.places, InfoPlaces::for_canvas(frame_size())).down();
    const bool other_rows = state_.places.down() != before;
    place_technology_lists(art_->technology, state_.technology, frame_size());
    make_frame();
    auto placed = std::make_shared<InfoArt>(*art_);
    if (other_rows && art_->background) {
        set_released_tabs(placed->technology, *art_->background, state_.places.down());
    }
    if (art_->fonts) {
        info::place_summary(*placed, state_.places);
    }
    if (other_rows) {
        info::place_reference(*placed, state_.places);
    }
    art_ = std::move(placed);
    // Pages are cut differently now: the lists begin with their first one.
    state_.race_page = 0;
    state_.summary_page = 0;
    state_.chosen_messages = {0};
    state_.category_page = 0;
    state_.chosen_entry = 0;
}

// Closes and keeps the page.
Transition InfoScreen::leave() {
    OPENMOO2_LOG_DEBUG("ui", "info screen closes on page {}", static_cast<int>(state_.page));
    if (keep_.page) {
        keep_.page(state_.page);
    }
    return Transition::pop();
}

// Buttons react on release.
std::vector<HeldButton> InfoScreen::held_buttons() const {
    const render::Point plate{kInfoReturn.x + state_.places.extra(), kInfoReturn.y + state_.places.down()};
    std::vector<HeldButton> out{held_button(art_->return_pressed, plate)};
    if (return_look_) {
        out.front() = {.field = return_field(state_.places), .picture = return_look_.get(), .at = return_look_at_};
    }
    const auto page = static_cast<std::size_t>(state_.page);
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        out.push_back(held_choice(art_->page_buttons.at(static_cast<std::size_t>(next_page(state_, p)))[1],
                                  kPageButtonAt[p], art_->page_buttons.at(page)[0],
                                  kPageButtonAt[info_place(state_.page)]));
        out.back().stays = false;  // let go beside them the page stays (the original lights the first button then)
    }
    if (state_.places.codex) {
        out.push_back(
            {.field = codex_field(state_.places),
             .picture = codex_look_.get(),
             .at = {kInfoPlate.x - kCodexColumns + state_.places.extra(), kInfoPlate.y + state_.places.down()}});
    }
    if (state_.page == InfoPage::history) {
        for (std::size_t g = 0; g < sim::kHistoryGraphs; ++g) {
            out.push_back(
                held_button(art_->graph_buttons[g][state_.graphs[g] ? 0 : 1], graph_button_at(state_.places, g)));
        }
    } else if (state_.page == InfoPage::technology) {
        add_technology_buttons(art_->technology, state_.technology, out);
    } else if (state_.page == InfoPage::races && info::race_pages(view_, state_.places) > 1) {
        out.push_back(held_button(art_->more_button[1], more_button_at(state_.places)));
    }
    out.push_back(held_everywhere());  // the lines of the pages count where the button is let go
    return out;
}

// The buttons, the lines of the page and the arrows that turn it. The traits of the races are none in the original.
bool InfoScreen::has_field_at(render::Point at) const {
    const MarkFields fields = mark_fields();
    const auto one_of = [at](const std::vector<render::Rect>& places) {
        return std::ranges::any_of(places, [at](const render::Rect& r) { return r.contains(at); });
    };
    const auto on = [at](const std::optional<render::Rect>& arrow) { return arrow && arrow->contains(at); };
    if (state_.page == InfoPage::races && one_of(fields.lit_rows)) {
        return false;
    }
    return on(fields.page_up) || on(fields.page_down) || one_of(fields.places);
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// RETURN and the buttons at the bottom of a page are buttons, the five choices fields; the lines are silent.
ClickSound InfoScreen::click_sound(render::Point at) const {
    const auto on = [at](const InfoSprite& sprite, render::Point corner) {
        return sprite && render::Rect{corner.x, corner.y, sprite->size.w, sprite->size.h}.contains(at);
    };
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        if (on(art_->page_buttons[p][0], kPageButtonAt[p])) {
            return ClickSound::field;
        }
    }
    bool button = codex_at(at) || return_field(state_.places).contains(at);
    if (state_.page == InfoPage::history) {
        for (std::size_t g = 0; g < sim::kHistoryGraphs; ++g) {
            button = button || on(art_->graph_buttons[g][0], graph_button_at(state_.places, g));
        }
    } else if (state_.page == InfoPage::technology) {
        button = button || technology_button_at(art_->technology, state_.technology, at);
    } else if (state_.page == InfoPage::races && info::race_pages(view_, state_.places) > 1) {
        button = button || on(art_->more_button[0], more_button_at(state_.places));
    }
    return button ? ClickSound::button : ClickSound::none;
}

// A left click: page buttons first, then what the page offers.
Transition InfoScreen::click(render::Point at) {
    const auto hits = [&](const InfoSprite& sprite, render::Point corner) {
        return sprite && render::Rect{corner.x, corner.y, sprite->size.w, sprite->size.h}.contains(at);
    };
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        if (hits(art_->page_buttons[p][0], kPageButtonAt[p])) {
            turn_to(next_page(state_, p));
            state_.category = -1;  // the reference starts with its lists again
            state_.topic = -1;
            return Transition::stay();
        }
    }
    if (state_.page == InfoPage::history) {
        for (std::size_t g = 0; g < sim::kHistoryGraphs; ++g) {
            if (hits(art_->graph_buttons[g][0], graph_button_at(state_.places, g))) {
                OPENMOO2_LOG_DEBUG("ui", "info screen: graph {} {}", g, state_.graphs[g] ? "off" : "on");
                state_.graphs[g] = !state_.graphs[g];
                if (keep_.graphs) {
                    keep_.graphs(state_.graphs, true);
                }
            }
        }
        if (const int name = info::name_at(view_, state_.places, at); info::lights_curves(view_) && name >= 0) {
            light(name == state_.lit ? -1 : name);
        }
    } else if (state_.page == InfoPage::technology) {
        click_technology_lists(art_->technology, state_.technology, at);
    } else if (state_.page == InfoPage::races && info::race_pages(view_, state_.places) > 1 &&
               hits(art_->more_button[0], more_button_at(state_.places))) {
        turn_race_page(1);
    } else if (state_.page == InfoPage::summary) {
        const int message = info::message_at(*art_, state_, at);
        const int colony = message >= 0 ? art_->summary.messages[static_cast<std::size_t>(message)].colony : -1;
        if (colony >= 0 && colony_handler_) {
            OPENMOO2_LOG_DEBUG("ui", "info screen: message leads to colony {}", colony);
            return colony_handler_(colony);
        }
        info::click_summary(*art_, state_, at);
    } else if (state_.page == InfoPage::reference) {
        const auto opened = info::opened_row(state_);
        info::click_reference(*art_, state_, at);
        if (opened && !info::opened_row(state_)) {
            // BACK: the mark is on the row that led there.
            set_marked(0, static_cast<std::int64_t>(state_.page) * kNamesPerPage + *opened);
        }
    }
    return Transition::stay();
}

// What the page lists: the names beside the curves (a game with more than 8 empires), the technologies, the traits of
// the races (a right click explains them), the messages, the rows and entries of the reference.
void InfoScreen::add_list(MarkFields& out) const {
    switch (state_.page) {
        case InfoPage::history:
            if (info::lights_curves(view_)) {
                out.begin_area();
                for (std::size_t k = 0; k < view_.graph_empires.size(); ++k) {
                    out.add(info::name_field(view_, state_.places, k), static_cast<std::int64_t>(k));
                }
            }
            break;
        case InfoPage::technology:
            add_technology_entries(art_->technology, state_.technology, out);
            break;
        case InfoPage::races: {
            constexpr std::size_t kPageAreas = 3;  // the last ones of the help: buttons, income, the whole page
            const std::vector<HelpArea> areas = help().areas;
            const std::size_t traits = areas.size() - std::min(areas.size(), kPageAreas);
            if (traits > 0) {
                out.begin_area();
            }
            for (std::size_t k = 0; k < traits; ++k) {
                const HelpArea& a = areas[k];
                const render::Rect field{a.x1, a.y1, a.x2 - a.x1 + 1, a.y2 - a.y1 + 1};
                out.add(field, static_cast<std::int64_t>(state_.race_page * kTraitNames + k));
                out.lit_rows.push_back(field);
            }
            break;
        }
        case InfoPage::summary:
            info::mark_summary(*art_, state_, out);
            break;
        case InfoPage::reference:
            info::mark_reference(*art_, state_, out);
            break;
        case InfoPage::over_time:
            if (state_.own && state_.own->turns.size() > 1) {
                out.begin_area();
                out.add(info::turn_strip(state_.places), 0);
            }
            break;
        case InfoPage::game_wars:
            break;
    }
}

MarkFields InfoScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::green;
    out.begin_area();
    for (std::size_t p = 0; p < sim::kInfoPages; ++p) {
        if (p == info_place(state_.page)) {
            out.areas.back().first = out.places.size();
        }
        out.add_button(info::field_of(art_->page_buttons[p][0], kPageButtonAt[p]));
    }
    // An entry of one page must not have the name of one of another page.
    const std::size_t listed = out.places.size();
    add_list(out);
    for (std::size_t k = listed; k < out.names.size(); ++k) {
        out.names[k] += static_cast<std::int64_t>(state_.page) * kNamesPerPage;
    }
    out.begin_area();
    if (state_.page == InfoPage::history) {
        for (std::size_t g = 0; g < sim::kHistoryGraphs; ++g) {
            out.add_button(info::field_of(art_->graph_buttons[g][0], graph_button_at(state_.places, g)));
        }
    } else if (state_.page == InfoPage::technology) {
        add_technology_tabs(art_->technology, state_.technology, out);
    } else if (state_.page == InfoPage::races && info::race_pages(view_, state_.places) > 1) {
        const render::Rect more = info::field_of(art_->more_button[0], more_button_at(state_.places));
        if (more.w > 0) {
            out.add_step(more);
        }
    } else if (state_.page == InfoPage::reference) {
        out.add_button(info::reference_back(*art_, state_));
    }
    // Of RETURN and CODEX only the plate, without the frame; the plate and its word are grey, so in the light of metal
    // (#2517). CODEX has RETURN's plate, only further left (#2480).
    const render::Rect plate{kInfoPlate.x + state_.places.extra(), kInfoPlate.y + state_.places.down(), kInfoPlate.w,
                             kInfoPlate.h};
    if (state_.places.codex) {
        out.parts.push_back({.place = out.places.size(),
                             .area = {plate.x - kCodexColumns, plate.y, plate.w, plate.h},
                             .light = MarkLight::metal,
                             .plate = true});
        out.add_button(codex_field(state_.places));
    }
    out.parts.push_back({.place = out.places.size(), .area = plate, .light = MarkLight::metal, .plate = true});
    out.add_button(return_field(state_.places));
    if (state_.places.codex && out.areas.back().begin + 2 == out.places.size()) {
        out.areas.back().first = out.places.size() - 1;  // no button of the page: Tab comes to RETURN first, as ever
    }
    out.first = out.areas.front().first;
    return out;
}

// In a list of several pages up and down go through all of it and turn the pages.
bool InfoScreen::walk_mark(MarkStep step) {
    const std::int64_t base = static_cast<std::int64_t>(state_.page) * kNamesPerPage;
    const std::int64_t name = marked_name().value_or(-1) - base;  // of a button: below 0
    std::optional<std::int64_t> next;
    if (state_.page == InfoPage::over_time && name == 0 && (step == MarkStep::left || step == MarkStep::right)) {
        look_at_turn(step == MarkStep::left ? -1 : 1);
        return true;
    }
    if (state_.page == InfoPage::technology) {
        next = next_technology_entry(art_->technology, state_.technology, name, step);
    } else if (state_.page == InfoPage::summary) {
        next = info::next_message(*art_, state_, name, step);
    } else if (state_.page == InfoPage::reference) {
        next = info::next_reference_entry(*art_, state_, name, step);
    }
    if (next) {
        set_marked(0, base + *next);
    }
    return next.has_value();
}

// Another page of the race statistics; after the last one comes the first.
void InfoScreen::turn_race_page(int step) {
    const std::size_t pages = info::race_pages(view_, state_.places);
    state_.race_page = (state_.race_page + (step < 0 ? pages - 1 : 1)) % pages;
    OPENMOO2_LOG_DEBUG("ui", "info screen: race statistics page {} of {}", state_.race_page + 1, pages);
}

// Lights the curve of one empire (-1: none).
void InfoScreen::light(int empire) {
    state_.lit = empire;
    OPENMOO2_LOG_DEBUG("ui", "info screen: curve {} lit", empire);
}

// The wheel turns the pages like a click on an arrow.
void InfoScreen::scroll(bool up) {
    if (state_.page == InfoPage::technology) {
        turn_technology_page(art_->technology, state_.technology, up ? -1 : 1);
    } else if (state_.page == InfoPage::summary) {
        info::turn_summary_page(*art_, state_, up ? -1 : 1);
    } else if (state_.page == InfoPage::reference) {
        info::turn_category_page(*art_, state_, up ? -1 : 1);
    } else if (state_.page == InfoPage::races && view_.stat_empires.size() > kFullPages) {
        turn_race_page(up ? -1 : 1);
    }
}

// The pointer chooses entries of the lists.
void InfoScreen::hover(render::Point at) {
    const bool names = state_.page == InfoPage::history && info::lights_curves(view_);
    state_.pointed = names ? info::name_at(view_, state_.places, at) : -1;
    if (state_.page == InfoPage::over_time && state_.own) {
        // On the strip the keys choose the turn; anywhere else beside the curves they show now.
        if (!info::turn_strip(state_.places).contains(at)) {
            state_.looked_turn = turn_at(state_.own->turns, state_.places, at);
        }
    } else if (state_.page == InfoPage::technology) {
        if (const int hit = entry_at(art_->technology, state_.technology, at); hit >= 0) {
            state_.technology.chosen[state_.technology.tab] = hit;
        }
    } else if (state_.page == InfoPage::summary) {
        info::hover_summary(*art_, state_, at);
    } else if (state_.page == InfoPage::reference) {
        info::hover_reference(*art_, state_, at);
    }
}

// Escape and RETURN leave; wheel, pointer and clicks act on the page.
Transition InfoScreen::handle(const InputEvent& event) {
    look_at_book();
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        return leave();
    }
    if (event.type == InputEvent::Type::key_down && state_.page == InfoPage::over_time) {
        // The curves: a turn, ten turns, the first one and now.
        if (event.key == Key::left || event.key == Key::right) {
            look_at_turn(event.key == Key::left ? -1 : 1);
        } else if (event.key == Key::page_up || event.key == Key::page_down) {
            look_at_turn(event.key == Key::page_up ? -kManyTurns : kManyTurns);
        } else if (event.key == Key::home || event.key == Key::end) {
            look_at_turn(event.key == Key::home ? -sim::kHighestRecordNumber : sim::kHighestRecordNumber);
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        const bool on = event.key == Key::page_down || event.key == Key::right || event.key == Key::down;
        const bool back = event.key == Key::page_up || event.key == Key::left || event.key == Key::up;
        if (state_.page == InfoPage::races && view_.stat_empires.size() > kFullPages && (on || back)) {
            turn_race_page(on ? 1 : -1);
        } else if (state_.page == InfoPage::history && info::lights_curves(view_) && (on || back)) {
            // One curve after the other; between the last and the first one all are alike.
            const int places = static_cast<int>(view_.graph_empires.size()) + 1;
            light((state_.lit + 1 + (on ? 1 : places - 1)) % places - 1);
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        hover(event.pos);
    }
    if (event.type == InputEvent::Type::mouse_wheel) {
        scroll(event.wheel > 0);
        hover(event.pos);  // another entry is under the pointer now
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && codex_at(event.pos)) {
        if (event.button == MouseButton::left && event.clicks > 1) {
            OPENMOO2_LOG_DEBUG("ui", "info screen: the second half of a double click on what lay here before");
            return Transition::stay();  // INFO on the map, or Close of the encyclopedia
        }
        const auto& does = event.button == MouseButton::left ? codex_.open : codex_.explain;
        OPENMOO2_LOG_DEBUG("ui", "info screen: CODEX, mouse button {}", static_cast<int>(event.button));
        return does ? does() : Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (return_field(state_.places).contains(event.pos)) {
            if (state_.places.codex && event.clicks > 1) {  // Close of the encyclopedia lay here (#2681)
                OPENMOO2_LOG_DEBUG("ui", "info screen: the second half of a double click does not leave");
                return Transition::stay();
            }
            return leave();
        }
        const bool was_open = info::opened_row(state_).has_value();
        Transition next = click(event.pos);
        if (event.by_mark && !was_open && state_.page == InfoPage::reference && state_.category >= 0) {
            state_.chosen_entry = 0;  // a key opened it: no pointer rests on an entry (#2424)
        }
        return next;
    }
    return Transition::stay();
}

// The help fields.
ScreenHelp InfoScreen::help() const {
    const auto lines =
        art_->fonts ? info::statistics_help(*art_->fonts, view_, state_) : std::vector<help::StatisticsHelp>{};
    ScreenHelp out = help::information(state_, lines);
    if (!out.areas.empty() && !is_own_page(state_.page)) {  // the last one is the page
        out.areas.back().x2 = static_cast<std::int16_t>(out.areas.back().x2 + state_.places.extra());
    }
    for (HelpArea& a : out.areas) {  // it and the income reach down to the edge
        a.y2 = static_cast<std::int16_t>(a.y2 + (a.y2 == kScreenSize.h - 1 ? state_.places.down() : 0));
    }
    if (state_.places.codex) {
        out.own.push_back(codex_field(state_.places));
    }
    return out;
}

// Pulses the chosen list entry.
Transition InfoScreen::tick() {
    if (pulse_clock_.tick()) {
        pulse_ = (pulse_ + 1) % kListPulseSteps;
    }
    return Transition::stay();
}

// Draws the screen.
void InfoScreen::draw(Surface& surface) {
    look_at_book();
    draw_info(surface, *art_, view_, state_);
    apply_list_pulse(surface, pulse_);
}

}  // namespace openmoo2::ui
