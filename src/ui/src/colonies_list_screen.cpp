// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/colonies_list_screen.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <format>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/more_overlays.hpp"
#include "openmoo2/ui/planet_words.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kColsum = "COLSUM.LBX";
constexpr std::string_view kColony2 = "COLONY2.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
constexpr std::size_t kRaceIconStride = 13;
constexpr std::size_t kWeeBase = 27;  // COLONY2.LBX: the small production icons are the big set's numbers + 27

// E string numbers (docs/re/colonies-list.md "Texts"): printf formats and words of the list.
constexpr std::size_t kFmtPlain = 0x46;
constexpr std::size_t kFmtScan = 0x4A;
constexpr std::size_t kFmtName = 0x51;
constexpr std::size_t kFmtItemTurns = 0x27;
constexpr std::size_t kFmtAutoTurns = 0x5C;
constexpr std::size_t kFmtAutoOnly = 0x5D;
constexpr std::size_t kBlockadeText = 0x86;
constexpr std::size_t kFmtReserve = 0x76;
constexpr std::size_t kFmtIncome = 0x6A;
constexpr std::size_t kFmtPopulation = 0x72;
constexpr std::size_t kFmtFreighters = 0x67;
constexpr std::size_t kFmtFood = 0x66;
constexpr std::size_t kFmtResearch = 0x75;
constexpr const auto& kSizeWords = kPlanetSizeWords;
constexpr const auto& kClimateWords = kPlanetClimateWords;
constexpr const auto& kGravityWords = kPlanetGravityWords;
constexpr const auto& kMineralWords = kPlanetMineralWords;

// In-text control codes (code 27 / 26 followed by a digit, render/paragraph.hpp).
constexpr std::string_view kSet0 =
    "\x1b"
    "0";
constexpr std::string_view kSet1 =
    "\x1b"
    "1";
constexpr std::string_view kSet2 =
    "\x1b"
    "2";
constexpr std::string_view kAlignLeft =
    "\x1a"
    "0";
constexpr std::string_view kAlignRight =
    "\x1a"
    "1";

// Special queue items by code (the E string of their name); 0 = none.
std::size_t special_item_string(int q) {
    switch (q) {
        case -2:
            return 0x21D;
        case -3:
            return 0x142;
        case -4:
            return 0xB0;
        case -5:
            return 0xB2;
        case -6:
            return 0xB1;
        case -7:
            return 0x1EC;
        case -8:
            return 0x1BD;
        case -10:
            return 0x88;
        case -11:
            return 0x21E;
        case -12:
            return 0xE6;
        case -13:
            return 0xFA;
        case -15:
            return 0x12D;
        case -16:
            return 0x10F;
        case -17:
            return 0x195;
        default:
            return 0;
    }
}

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
constexpr Colours kNormal{0xF5, 0xFD, 0xFC, 0, 0, 0, 0, 0};
constexpr Colours kBright{0xF4, 0x85, 0x84, 0, 0, 0, 0, 0};
constexpr Colours kHighlight{0xE4, 0xE5, 0xE5, 0, 0, 0, 0, 0};
constexpr Colours kRed{0xEC, 0xEE, 0xED, 0, 0, 0, 0, 0};
constexpr Colours kRedBright{0xEC, 0xEF, 0xEE, 0, 0, 0, 0, 0};

render::ParagraphStyle list_style(std::size_t font, bool bright) {
    render::ParagraphStyle s;
    s.font = font;
    s.colours = {bright ? kBright : kNormal, kHighlight, bright ? kRedBright : kRed};
    s.outline_style = 1;
    s.outline_colour = 0x50;
    return s;
}

std::int32_t squeezed_pitch(std::int32_t pitch, std::int32_t width, std::int32_t count) {
    return std::min(pitch, std::max(1, width / std::max(1, count)));
}

int stricmp_ascii(std::string_view a, std::string_view b) {
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        const int ca = std::tolower(static_cast<unsigned char>(a[i]));
        const int cb = std::tolower(static_cast<unsigned char>(b[i]));
        if (ca != cb) {
            return ca < cb ? -1 : 1;
        }
    }
    return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
}

// The text without the colour switches (code 27 and its digit).
std::string strip_colour_codes(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\x1b') {
            ++i;
            continue;
        }
        out.push_back(text[i]);
    }
    return out;
}

}  // namespace

std::string ColoniesListTexts::e_string(std::size_t number) const {
    if (!e) {
        return {};
    }
    auto s = e->at(number);
    return s ? std::string{*s} : std::string{};
}

std::string ColoniesListTexts::item_name(const sim::ColoniesListRow& row) const {
    const int q = row.item;
    if (q >= 1 && q <= 0x30) {
        const std::size_t index = sim::kBuildingNameBase + static_cast<std::size_t>(q);
        return tech && index < tech->size() ? (*tech)[index] : std::string{};
    }
    if (q <= -50) {
        return row.item_label;
    }
    const std::size_t special = special_item_string(q);
    return special != 0 ? e_string(special) : std::string{};
}

std::string colonies_list_queue_text(const ColoniesListTexts& texts, const sim::ColoniesListRow& row) {
    const std::string name = texts.item_name(row);
    const bool has_turns = row.turns > 0 && row.turns < sim::kNoTurns;
    const auto turns = static_cast<std::int32_t>(row.turns);
    if (row.item == sim::kNoQueueItem && !row.autobuild) {
        return {};
    }
    if (row.autobuild) {
        if (has_turns && row.item != sim::kNoQueueItem) {
            return format_game_text(texts.e_string(kFmtAutoTurns),
                                    std::array<FormatArg, 4>{kSet1, kSet0, std::string_view{name}, turns});
        }
        return format_game_text(texts.e_string(kFmtAutoOnly),
                                std::array<FormatArg, 3>{kSet1, kSet0, std::string_view{name}});
    }
    if (has_turns) {
        return format_game_text(texts.e_string(kFmtItemTurns), std::array<FormatArg, 2>{std::string_view{name}, turns});
    }
    return format_game_text(texts.e_string(kFmtPlain), std::array<FormatArg, 1>{std::string_view{name}});
}

std::string colonies_list_name_text(const ColoniesListTexts& texts, const sim::ColoniesListRow& row) {
    const std::string_view before = row.blockaded ? kSet2 : std::string_view{};
    const std::string after = row.blockaded ? texts.e_string(kBlockadeText) : std::string{};
    return format_game_text(
        texts.e_string(kFmtName),
        std::array<FormatArg, 3>{before, std::string_view{row.planet_name}, std::string_view{after}});
}

std::string colonies_list_scan_text(const ColoniesListTexts& texts, const sim::ColoniesListRow& row) {
    const sim::PlanetFacts& p = row.planet;
    const std::string size = texts.e_string(kSizeWords[std::min<std::size_t>(p.size, kSizeWords.size() - 1)]);
    const std::string climate =
        texts.e_string(kClimateWords[std::min<std::size_t>(p.climate, kClimateWords.size() - 1)]);
    const std::string gravity =
        texts.e_string(kGravityWords[std::min<std::size_t>(p.gravity, kGravityWords.size() - 1)]);
    const std::string mineral =
        texts.e_string(kMineralWords[std::min<std::size_t>(p.mineral, kMineralWords.size() - 1)]);
    const std::string_view red = row.growth < 0 ? kSet2 : std::string_view{};
    return format_game_text(
        texts.e_string(kFmtScan),
        std::array<FormatArg, 10>{red, std::string_view{size}, std::string_view{climate}, std::string_view{gravity},
                                  std::string_view{mineral}, static_cast<std::int32_t>(row.population),
                                  static_cast<std::int32_t>(row.max_population), red,
                                  static_cast<std::int32_t>(row.growth), kSet0});
}

std::string colonies_list_empire_text(const ColoniesListTexts& texts, const sim::EmpireReadout& empire) {
    const std::string_view red = empire.income < 0 ? kSet2 : std::string_view{};
    const auto line = [&](std::size_t format, std::span<const FormatArg> args) {
        return format_game_text(texts.e_string(format), args);
    };
    std::string out;
    out += line(kFmtReserve, std::array<FormatArg, 3>{kAlignLeft, kAlignRight, empire.reserve});
    out += '\n';
    out += line(kFmtIncome,
                std::array<FormatArg, 4>{kAlignLeft, kAlignRight, red, static_cast<std::int32_t>(empire.income)});
    out += '\n';
    out += line(kFmtPopulation,
                std::array<FormatArg, 3>{kAlignLeft, kAlignRight, static_cast<std::int32_t>(empire.population)});
    out += '\n';
    out += line(kFmtFreighters,
                std::array<FormatArg, 3>{kAlignLeft, kAlignRight, static_cast<std::int32_t>(empire.freighters)});
    out += '\n';
    out += line(kFmtFood, std::array<FormatArg, 3>{kAlignLeft, kAlignRight, static_cast<std::int32_t>(empire.food)});
    out += '\n';
    out += line(kFmtResearch,
                std::array<FormatArg, 3>{kAlignLeft, kAlignRight, static_cast<std::int32_t>(empire.research)});
    return out;
}

void colonies_list_sort(std::vector<std::size_t>& order, const sim::ColoniesListView& view,
                        const ColoniesListTexts& texts, ColoniesSort sort) {
    std::vector<std::string> names;
    if (sort == ColoniesSort::producing) {
        for (const auto& row : view.rows) {
            names.push_back(texts.item_name(row));
        }
    }
    const auto before = [&](std::size_t a, std::size_t b) {
        const sim::ColoniesListRow& ra = view.rows[a];
        const sim::ColoniesListRow& rb = view.rows[b];
        switch (sort) {
            case ColoniesSort::name:
                return stricmp_ascii(ra.planet_name, rb.planet_name) < 0;
            case ColoniesSort::population:
                return ra.population > rb.population;
            case ColoniesSort::food:
                return ra.food > rb.food;
            case ColoniesSort::industry:
                return ra.industry > rb.industry;
            case ColoniesSort::science:
                return ra.science > rb.science;
            case ColoniesSort::bc:
                return ra.bc > rb.bc;
            case ColoniesSort::producing: {
                if (ra.item_sort_type != rb.item_sort_type) {
                    return ra.item_sort_type > rb.item_sort_type;
                }
                const int c = std::strcmp(names[a].c_str(), names[b].c_str());
                if (c != 0) {
                    return c > 0;
                }
                return ra.turns < rb.turns;
            }
        }
        return false;
    };
    std::ranges::stable_sort(order, before);
}

std::vector<std::size_t> colonies_list_order(const sim::ColoniesListView& view, const ColoniesListTexts& texts) {
    std::vector<std::size_t> order(view.rows.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    colonies_list_sort(order, view, texts, ColoniesSort::name);
    return order;
}

std::size_t colonies_list_first_row(std::size_t colony_count) noexcept {
    return colony_count >= kListRows ? colony_count - kListRows : 0;
}

Expected<std::shared_ptr<const ColoniesListArt>, std::string> load_colonies_list_art(
    Assets& assets, const sim::ColoniesListView& view) {
    auto art = std::make_shared<ColoniesListArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("colonies list: {}", what);
        }
    };
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    if (auto picture = assets.picture(kColsum, 0)) {
        art->palette = (*picture)->palette;
    } else {
        fail(picture.error());
    }
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->background = load(kColsum, 0);
    art->return_button = load(kColsum, 1);
    art->scroll_up = load(kColsum, 2);
    art->scroll_down = load(kColsum, 3);
    for (std::size_t i = 0; i < kSortCount; ++i) {
        art->sort_normal[i] = load(kColsum, 4 + i, 0);
        art->sort_selected[i] = load(kColsum, 4 + i, 1);
    }
    for (std::size_t i = 0; i < kListRows; ++i) {
        art->buy[i] = load(kColsum, 11 + i);
        art->buy_locked[i] = load(kColsum, 11 + i, 1);
    }
    for (std::size_t i = 0; i < art->wee_icons.size(); ++i) {
        art->wee_icons[i] = load(kColony2, kWeeBase + i);
    }
    for (const sim::ColoniesListRow& row : view.rows) {
        for (const sim::PopSight& p : row.view.pops) {
            const std::size_t entry = static_cast<std::size_t>(p.race) * kRaceIconStride +
                                      (p.conquered ? 12U : static_cast<std::size_t>(2 * p.job + 1));
            if (!art->race_icons.contains(entry)) {
                art->race_icons[entry] = load(kRaceIcons, entry);
            }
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
    if (auto tech = assets.tech_names()) {
        art->texts.tech = *tech;
    } else {
        fail(tech.error());
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const ColoniesListArt>{std::move(art)};
}

namespace {

void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

void draw_text_box(Surface& surface, const ColoniesListArt& art, const render::ParagraphLayout& layout,
                   render::Point origin) {
    if (!art.fonts) {
        return;
    }
    const auto& clip = surface.clip();
    render::draw_paragraph(surface.pixels(), *art.fonts, layout, origin, clip ? &*clip : nullptr);
}

// The scroll thumb and the corner dots of its track (docs/re/colonies-list.md "Scroll bar").
void draw_scroll_thumb(Surface& surface, std::size_t count, std::size_t first) {
    if (count < kListRows) {
        return;
    }
    const auto n = static_cast<std::int32_t>(count);
    const auto f = static_cast<std::int32_t>(first);
    const std::int32_t top = f * 0x10F / n + 0x28;
    const std::int32_t bottom = (f + 10) * 0x10F / n + 0x28;
    auto& fb = surface.pixels();
    fb.fill_rect({0x26D, top, 6, bottom - top + 1}, 0xE5);
    // The original's order: top edge, left edge, right edge, bottom edge (the corners show the later line).
    for (std::int32_t x = 0x26D; x <= 0x272; ++x) {
        fb.put({x, top}, 0xE6);
    }
    for (std::int32_t y = top; y <= bottom; ++y) {
        fb.put({0x26D, y}, 0xE6);
    }
    for (std::int32_t y = top; y <= bottom; ++y) {
        fb.put({0x272, y}, 0xE4);
    }
    for (std::int32_t x = 0x26D; x <= 0x272; ++x) {
        fb.put({x, bottom}, 0xE4);
    }
    for (const render::Point p : {render::Point{0x26D, 0x28}, {0x272, 0x28}, {0x26D, 0x137}, {0x272, 0x137}}) {
        fb.put(p, 0x50);
    }
}

}  // namespace

std::string colonies_list_growth_text(const sim::ColoniesListRow& row) {
    return std::format("{}/{} {:+}k", static_cast<int>(row.population), static_cast<int>(row.max_population),
                       static_cast<int>(row.growth));
}

void draw_colonies_list(Surface& surface, const ColoniesListArt& art, const sim::ColoniesListView& view,
                        const ColoniesListState& state, const OverlaySettings* overlays) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    draw_sprite(surface, art.background, {0, 0});

    // Rows: the pop icons of the three jobs, the name, the queue item and a BUY button where one can be used.
    for (std::size_t r = 0; r < kListRows; ++r) {
        const std::size_t at = state.first + r;
        if (at >= state.order.size()) {
            break;
        }
        const sim::ColoniesListRow& row = view.rows[state.order[at]];
        const auto y = kListRowTop + kListRowPitch * static_cast<std::int32_t>(r);
        for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
            std::vector<const sim::PopSight*> pops;
            for (const sim::PopSight& p : row.view.pops) {
                if (p.job == job && p.employed) {
                    pops.push_back(&p);
                }
            }
            const std::int32_t x0 = kListPopX[job];
            const std::int32_t width = kListPopLimit[job] - 10 - x0 - 10;
            const std::int32_t pitch = squeezed_pitch(30, width, static_cast<std::int32_t>(pops.size()));
            for (std::size_t i = 0; i < pops.size(); ++i) {
                const std::size_t entry = static_cast<std::size_t>(pops[i]->race) * kRaceIconStride +
                                          (pops[i]->conquered ? 12U : static_cast<std::size_t>(2 * job + 1));
                const auto icon = art.race_icons.find(entry);
                if (icon != art.race_icons.end()) {
                    draw_sprite(surface, icon->second, {x0 + pitch * static_cast<std::int32_t>(i), y});
                }
            }
        }
        if (art.fonts) {
            const bool selected = static_cast<std::int32_t>(row.colony) == state.selected;
            const auto layout = render::squeeze_paragraph(*art.fonts, list_style(2, selected),
                                                          colonies_list_name_text(art.texts, row), 89, 23);
            draw_text_box(surface, art, layout, {12, y + (23 - layout.height()) / 2});
            if (overlays != nullptr && overlays->list_growth) {
                // Under the name; the colour switch of a negative growth is the game's own red.
                const std::string line =
                    std::string{row.growth < 0 ? kSet2 : std::string_view{}} + colonies_list_growth_text(row);
                draw_text_box(surface, art, render::squeeze_paragraph(*art.fonts, list_style(0, selected), line, 89, 8),
                              {12, y + 23});
            }
            const std::string queue = colonies_list_queue_text(art.texts, row);
            if (!queue.empty()) {
                // An empty queue slot with autobuild prints in font 1 and without colour switches (captures).
                const bool plain_small = row.item == sim::kNoQueueItem;
                const auto queue_layout =
                    render::squeeze_paragraph(*art.fonts, list_style(plain_small ? 1 : 2, false),
                                              plain_small ? strip_colour_codes(queue) : queue, 85, 22);
                draw_text_box(surface, art, queue_layout, {512, y});
            }
        }
        if (row.buyable) {
            draw_sprite(surface, art.buy[r], {kListBuyX, kListBuyY[r]});
        } else if (row.bought) {
            draw_sprite(surface, art.buy_locked[r], {kListBuyX, kListBuyY[r]});
        }
    }

    // The selected colony: scan text and the small production icon rows.
    const sim::ColoniesListRow* selected = nullptr;
    for (const sim::ColoniesListRow& row : view.rows) {
        if (static_cast<std::int32_t>(row.colony) == state.selected) {
            selected = &row;
        }
    }
    if (selected != nullptr) {
        if (art.fonts) {
            draw_text_box(surface, art,
                          render::squeeze_paragraph(*art.fonts, list_style(1, false),
                                                    colonies_list_scan_text(art.texts, *selected), 80, 88),
                          {13, 354});
        }
        for (std::size_t kind = 0; kind < sim::kProductionKinds; ++kind) {
            const ProductionIcons icons = production_icons(selected->view, kind);
            const std::int32_t pitch = squeezed_pitch(20, 0x16E - 0x6A - 6, icons.squeeze_count);
            for (std::size_t i = 0; i < icons.slots.size(); ++i) {
                const IconSlot& slot = icons.slots[i];
                if (slot.style == IconStyle::gap || slot.style == IconStyle::shortage) {
                    continue;
                }
                const std::size_t entry =
                    (slot.style == IconStyle::produced ? 0U : 8U) + (slot.ten ? 4U : 0U) + slot.kind;
                draw_sprite(surface, art.wee_icons[entry],
                            {0x6A + pitch * static_cast<std::int32_t>(i), 349 + 18 * static_cast<std::int32_t>(kind)});
            }
        }
    }

    if (art.fonts) {
        draw_text_box(surface, art,
                      render::layout_paragraph(*art.fonts, list_style(2, false),
                                               colonies_list_empire_text(art.texts, view.empire), 104),
                      {520, 354});
    }
    draw_scroll_thumb(surface, state.order.size(), state.first);
    draw_sprite(surface, art.scroll_up, kListScrollUpAt);
    draw_sprite(surface, art.scroll_down, kListScrollDownAt);
    for (std::size_t i = 0; i < kSortCount; ++i) {
        const bool on = static_cast<std::size_t>(state.sort) == i;
        draw_sprite(surface, on ? art.sort_selected[i] : art.sort_normal[i], {kListSortX[i], kListSortY});
    }
    draw_sprite(surface, art.return_button, kListReturnAt);
}

ColoniesListScreen::ColoniesListScreen(sim::ColoniesListView view, std::shared_ptr<const ColoniesListArt> art,
                                       OpenColony open_colony, Buy buy, Refresh refresh, OpenBuild open_build)
    : view_(std::move(view)),
      art_(std::move(art)),
      open_colony_(std::move(open_colony)),
      buy_(std::move(buy)),
      refresh_(std::move(refresh)),
      open_build_(std::move(open_build)) {
    state_.order = colonies_list_order(view_, art_->texts);
    state_.first = colonies_list_first_row(state_.order.size());
    // The original selects the first colony of the sorted list when it opens.
    if (!state_.order.empty()) {
        state_.selected = view_.rows[state_.order.front()].colony;
    }
}

void ColoniesListScreen::sort_by(ColoniesSort sort) {
    state_.sort = sort;
    colonies_list_sort(state_.order, view_, art_->texts, sort);
    state_.first = 0;  // the original scrolls back to the top when the order changes
}

// The game changed: take the new rows, keep the sort order, the scroll position and the selected colony (the original
// draws the list from the game's tables on every pass).
void ColoniesListScreen::refresh() {
    if (!refresh_) {
        return;
    }
    auto update = refresh_();
    if (!update || !update->art) {
        return;
    }
    view_ = std::move(update->view);
    art_ = std::move(update->art);
    state_.order = colonies_list_order(view_, art_->texts);
    if (state_.sort != ColoniesSort::name) {
        colonies_list_sort(state_.order, view_, art_->texts, state_.sort);
    }
    const std::size_t n = state_.order.size();
    state_.first = n < kListRows ? 0 : std::min(state_.first, n - kListRows);
}

void ColoniesListScreen::scroll(std::int32_t rows) {
    const std::size_t n = state_.order.size();
    if (n < kListRows) {
        return;
    }
    const auto next = std::clamp<std::int64_t>(static_cast<std::int64_t>(state_.first) + rows, 0,
                                               static_cast<std::int64_t>(n - kListRows));
    state_.first = static_cast<std::size_t>(next);
}

Transition ColoniesListScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_wheel) {
        scroll(-event.wheel);
        InputEvent move = event;  // another colony is under the pointer now
        move.type = InputEvent::Type::mouse_move;
        return handle(move);
    }
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            return Transition::pop();
        }
        // The original scrolls with '+' (up) and '-' (down); the arrow and page keys are conveniences of the remake.
        if (event.key == Key::up || event.key == Key::down || event.key == Key::page_up ||
            event.key == Key::page_down) {
            const std::int32_t step = event.key == Key::up        ? -1
                                      : event.key == Key::down    ? 1
                                      : event.key == Key::page_up ? -10
                                                                  : 10;
            scroll(step);
            return Transition::stay();
        }
        if (event.key == Key::character) {
            constexpr std::array<char, kSortCount> kHotkeys{'n', 'p', 'f', 'i', 's', 'r', 'b'};
            for (std::size_t i = 0; i < kSortCount; ++i) {
                if (event.character == kHotkeys[i]) {
                    sort_by(static_cast<ColoniesSort>(i));
                }
            }
        }
        return Transition::stay();
    }
    const auto rect_of = [](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
        return s ? render::Rect{at.x, at.y, s->size.w, s->size.h} : render::Rect{};
    };
    // The row under the pointer (name, pop icons, queue item or BUY): hovering selects its colony.
    std::optional<std::size_t> hover_row;
    if (event.pos.x >= kListNameField.x && event.pos.x < kListQueueField.x + kListQueueField.w + 22 &&
        event.pos.y >= kListFieldTop) {
        const std::int32_t row = (event.pos.y - kListFieldTop) / kListFieldHeight;
        if (row >= 0 && row < static_cast<std::int32_t>(kListRows) &&
            state_.first + static_cast<std::size_t>(row) < state_.order.size()) {
            hover_row = state_.first + static_cast<std::size_t>(row);
        }
    }
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        if (hover_row) {
            state_.selected = view_.rows[state_.order[*hover_row]].colony;
        }
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (rect_of(art_->return_button, kListReturnAt).contains(event.pos)) {
            return Transition::pop();
        }
        if (rect_of(art_->scroll_up, kListScrollUpAt).contains(event.pos)) {
            scroll(-1);
        } else if (rect_of(art_->scroll_down, kListScrollDownAt).contains(event.pos)) {
            scroll(1);
        }
        for (std::size_t i = 0; i < kSortCount; ++i) {
            if (rect_of(art_->sort_normal[i], {kListSortX[i], kListSortY}).contains(event.pos)) {
                sort_by(static_cast<ColoniesSort>(i));
            }
        }
        if (hover_row && kListNameField.contains(event.pos) && open_colony_) {
            return open_colony_(view_.rows[state_.order[*hover_row]].colony);
        }
        // BUY: every row's button is a mouse field, also a dimmed one (the original then explains the refusal).
        if (hover_row && buy_) {
            const std::size_t r = *hover_row - state_.first;
            if (rect_of(art_->buy[r], {kListBuyX, kListBuyY[r]}).contains(event.pos)) {
                Transition next = buy_(view_.rows[state_.order[*hover_row]].colony);
                refresh();
                return next;
            }
        }
        // The queue text opens the build screen (docs/re/build-screen.md "Opening").
        if (hover_row && kListQueueField.contains(event.pos) && open_build_) {
            return open_build_(view_.rows[state_.order[*hover_row]].colony);
        }
    }
    return Transition::stay();
}

void ColoniesListScreen::draw(Surface& surface) {
    refresh();
    draw_colonies_list(surface, *art_, view_, state_, overlays_);
    if (overlays_ != nullptr && overlays_->list_net && art_->fonts) {
        draw_net_output(surface, *art_->fonts, view_, state_);
    }
}

}  // namespace openmoo2::ui
