// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colonies list: loading its art, the texts and sort orders of its rows, drawing it and its input.
#include "openmoo2/ui/colonies_list_screen.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <format>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/colony_marks.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/colony_sorts.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/more_overlays.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/pop_icons.hpp"
#include "openmoo2/ui/wide_columns.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kColsum = "COLSUM.LBX";
constexpr std::size_t kListPointers = 1;  // the palette whose mouse pointers the list takes
constexpr std::string_view kColony2 = "COLONY2.LBX";
constexpr std::string_view kRaceIcons = "RACEICON.LBX";
// The red line around a missing production icon, on its own canvas size.
constexpr std::int32_t kShortageCanvas = 30;
constexpr std::uint8_t kShortageOutline = 0xED;
constexpr std::size_t kWeeBase = 27;  // COLONY2.LBX: the small production icons are the big set's numbers + 27

// E string numbers (docs/re/colonies-list.md "Texts"): printf formats and words of the list.
constexpr std::size_t kFmtPlain = 0x46;
constexpr std::size_t kFmtScan = 0x4A;
constexpr std::size_t kFmtName = 0x51;
constexpr std::size_t kFmtEvent = 0x55;
constexpr std::size_t kCannotPickUp = 0x17E;
constexpr std::size_t kFmtItemTurns = 0x27;
constexpr std::size_t kFmtAutoTurns = 0x5C;
constexpr std::size_t kFmtAutoOnly = 0x5D;
constexpr std::size_t kBlockadeText = 0x86;
constexpr std::size_t kRefitWord = 0x1BD;  // before the name of a ship that is being refitted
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

// The list's two-line style; `bright` for the selected colony.
render::ParagraphStyle list_style(std::size_t font, bool bright) {
    render::ParagraphStyle s;
    s.font = font;
    s.colours = {bright ? kBright : kNormal, kHighlight, bright ? kRedBright : kRed};
    s.outline_style = 1;
    s.outline_colour = 0x50;
    return s;
}

// Icons move closer together when `count` of them do not fit into `width`.
std::int32_t squeezed_pitch(std::int32_t pitch, std::int32_t width, std::int32_t count) {
    return std::min(pitch, std::max(1, width / std::max(1, count)));
}

// The step of the colonists of a job column.
std::int32_t pop_pitch(const ColoniesListLayout& layout, std::uint8_t job, std::size_t count) {
    return squeezed_pitch(30, layout.pop_limit[job] - 10 - layout.pop_x[job] - 10, static_cast<std::int32_t>(count));
}

constexpr std::uint32_t kTicksPerBlink = 18;  // 0.3 s
// Where the morale faces of the selected colony start and end.
constexpr render::Point kMoraleAt{106, 422};
constexpr std::int32_t kMoraleLimit = 366;
constexpr std::uint8_t kDarkClass = 2;  // blend class of the colonist under the pointer

// The word of an event (E string) and whether it is a good one.
struct EventWord {
    std::size_t string = 0;
    bool good = false;
};
EventWord event_word(std::int16_t event) {
    switch (event) {
        case 2:
            return {0xF0, false};
        case 14:
            return {0x19E, false};
        case 16:
            return {0x19F, false};
        case 17:
            return {0xCE, true};
        case 24:
            return {0x18E, false};
        case 25:
            return {0xB6, false};
        default:
            return {};
    }
}

// The buttons whose place depends on the canvas.
render::Point return_at(const ColoniesListLayout& layout) {
    return {kListReturnAt.x + layout.extra(), kListReturnAt.y + layout.down()};
}
render::Point scroll_up_at(const ColoniesListArt& art, const ColoniesListLayout& layout) {
    return art.bar ? colony_bar_place(layout).up() : moved(kListScrollUpAt, layout.extra());
}
render::Point scroll_down_at(const ColoniesListArt& art, const ColoniesListLayout& layout) {
    return art.bar ? colony_bar_place(layout).down()
                   : render::Point{kListScrollDownAt.x + layout.extra(), kListScrollDownAt.y + layout.boxes_down()};
}
// Where the mouse takes the bar; its last row stands for the end of the list.
render::Rect bar_field(const ColoniesListArt& art, const ColoniesListLayout& layout) {
    return art.bar ? colony_bar_place(layout).field()
                   : render::Rect{kListBarField.x + layout.extra(), kListBarField.y, kListBarField.w,
                                  kListBarField.h + layout.boxes_down()};
}
render::Rect sort_plate(const ColoniesListLayout& layout) {
    return {kListSortPlate.x, kListSortPlate.y + layout.down(), kListSortPlate.w, kListSortPlate.h};
}

// Compares two names without regard to the case of ASCII letters.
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

// Mouse field of the name of visible row `row`.
render::Rect list_name_field(std::size_t row, const ColoniesListLayout& layout) noexcept {
    render::Rect r = kListNameField;
    r.w += layout.name_growth;
    r.y += kListRowPitch * static_cast<std::int32_t>(row);
    return r;
}

// Mouse field of the building line.
render::Rect list_queue_field(std::size_t row, const ColoniesListLayout& layout) noexcept {
    render::Rect r = kListQueueField;
    r.x = layout.queue_x;
    r.w += layout.queue_growth;
    r.y += kListRowPitch * static_cast<std::int32_t>(row);
    return r;
}

// Mouse field of one job column.
render::Rect list_job_field(std::size_t row, std::uint8_t job, const ColoniesListLayout& layout) noexcept {
    return {layout.pop_x[job], kListFieldTop - 1 + kListRowPitch * static_cast<std::int32_t>(row),
            layout.pop_limit[job] - 1 - layout.pop_x[job], 31};
}

// See the header.
std::optional<std::size_t> list_row_at(render::Point at, const ColoniesListLayout& layout) noexcept {
    const std::int32_t end = kListFieldTop + kListRowPitch * static_cast<std::int32_t>(layout.rows());
    if (at.x >= kListBuyX + layout.extra() && at.y < end) {
        std::optional<std::size_t> row;
        for (std::size_t r = 0; r < layout.rows() && at.y >= layout.buy_y(r); ++r) {
            row = r;
        }
        return row;
    }
    std::int32_t top = kListFieldTop;
    for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
        const render::Rect cell = list_job_field(0, job, layout);
        top = at.x >= cell.x && at.x < cell.x + cell.w ? cell.y : top;
    }
    return at.y >= top ? std::optional{static_cast<std::size_t>((at.y - top) / kListRowPitch)} : std::nullopt;
}

// See the header.
std::string ColoniesListTexts::e_string(std::size_t number) const {
    if (!e) {
        return {};
    }
    auto s = e->at(number);
    return s ? std::string{*s} : std::string{};
}

// A building, a special item or a ship, with the refit word.
std::string ColoniesListTexts::item_name(const sim::ColoniesListRow& row) const {
    const int q = row.item;
    if (q >= 1 && q <= 0x30) {
        const std::size_t index = sim::kBuildingNameBase + static_cast<std::size_t>(q);
        return tech && index < tech->size() ? (*tech)[index] : std::string{};
    }
    if (q <= -50) {
        return row.refit ? std::format("{} {}", e_string(kRefitWord), row.item_label)
                         : queued.of_record(row.ship_kind, row.item_label);
    }
    if (const std::string_view own = queued.of_item(row.item); !own.empty()) {
        return std::string{own};
    }
    const std::size_t special = special_item_string(q);
    return special != 0 ? e_string(special) : std::string{};
}

std::string colonies_list_queue_text(const ColoniesListTexts& texts, const sim::ColoniesListRow& row) {
    const std::string name = texts.item_name(row);
    const bool has_turns = row.shows_turns();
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
    if (const EventWord event = event_word(row.event); event.string != 0) {
        const std::string word = texts.e_string(event.string);
        return format_game_text(texts.e_string(kFmtEvent),
                                std::array<FormatArg, 3>{std::string_view{row.planet_name}, event.good ? kSet1 : kSet2,
                                                         std::string_view{word}});
    }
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
    // The original puts its red in front when the growth is negative, but the text is never red
    // (docs/re/colonies-list.md).
    const std::string_view red{};
    return format_game_text(
        texts.e_string(kFmtScan),
        std::array<FormatArg, 10>{red, std::string_view{size}, std::string_view{climate}, std::string_view{gravity},
                                  std::string_view{mineral}, static_cast<std::int32_t>(row.population),
                                  static_cast<std::int32_t>(row.max_population), red,
                                  static_cast<std::int32_t>(row.growth), kSet0});
}

std::string colonies_list_empire_text(const ColoniesListTexts& texts, const sim::EmpireReadout& empire) {
    const std::string_view red{};  // never red, as the growth above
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

// Sorts row numbers by the chosen column; equal rows keep their order.
void colonies_list_sort(std::vector<std::size_t>& order, const sim::ColoniesListView& view,
                        const ColoniesListTexts& texts, ColoniesSort sort, bool by_column) {
    // One output of a colony: what is left of it, or all of it (the original's sort keys).
    const auto output = [by_column](const sim::ColoniesListRow& row, std::size_t kind, std::int16_t all) {
        return by_column ? colony_left_over(row, kind) : int{all};
    };
    std::vector<std::string> names;
    if (sort == ColoniesSort::producing) {
        for (const auto& row : view.rows) {
            names.push_back(texts.item_name(row));
        }
    }
    std::vector<ColonyPeople> people;
    if (sort == ColoniesSort::people) {
        for (const auto& row : view.rows) {
            people.push_back(colony_people(view, row, texts));
        }
    }
    const bool morale_counts = view.government < 6;  // from 6 on there is no morale
    const auto before = [&](std::size_t a, std::size_t b) {
        const sim::ColoniesListRow& ra = view.rows[a];
        const sim::ColoniesListRow& rb = view.rows[b];
        switch (sort) {
            case ColoniesSort::name:
                return stricmp_ascii(ra.planet_name, rb.planet_name) < 0;
            case ColoniesSort::population:
                return ra.population > rb.population;
            case ColoniesSort::food:
                return output(ra, 0, ra.food) > output(rb, 0, rb.food);
            case ColoniesSort::industry:
                return output(ra, 1, ra.industry) > output(rb, 1, rb.industry);
            case ColoniesSort::science:
                return output(ra, 2, ra.science) > output(rb, 2, rb.science);
            case ColoniesSort::bc:
                return output(ra, 3, ra.bc) > output(rb, 3, rb.bc);
            case ColoniesSort::morale:
                return morale_counts && ra.morale > rb.morale;
            case ColoniesSort::growth:
                return ra.growth > rb.growth;
            case ColoniesSort::distance:
                return ra.distance < rb.distance;
            case ColoniesSort::people: {
                if (people[a].own != people[b].own) {
                    return people[a].own;
                }
                const int c = stricmp_ascii(people[a].name, people[b].name);
                return c != 0 ? c < 0 : stricmp_ascii(ra.planet_name, rb.planet_name) < 0;
            }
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

std::vector<std::size_t> colonies_list_order(const sim::ColoniesListView& view, const ColoniesListTexts& texts,
                                             ColoniesSort sort, bool by_column) {
    std::vector<std::size_t> order(view.rows.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    colonies_list_sort(order, view, texts, sort, by_column);
    return order;
}

Expected<std::shared_ptr<const ColoniesListArt>, std::string> load_colonies_list_art(Assets& assets,
                                                                                     const sim::ColoniesListView& view,
                                                                                     ColoniesBarLook bar) {
    auto art = std::make_shared<ColoniesListArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            OPENMOO2_LOG_WARN("ui", "colonies list: not loaded: {}", what);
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
    art->pointer_images = pointer_of_palette(assets, kListPointers);
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    art->background = load(kColsum, 0);
    art->return_button = load(kColsum, 1);
    art->scroll_up = load(kColsum, 2);
    art->scroll_down = load(kColsum, 3);
    art->return_pressed = pressed_picture(assets, kColsum, 1);
    art->up_pressed = pressed_picture(assets, kColsum, 2);
    art->down_pressed = pressed_picture(assets, kColsum, 3);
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
    // One icon per kind of colonist the rows show.
    for (const sim::ColoniesListRow& row : view.rows) {
        for (const sim::PopSight& p : row.view.pops) {
            const std::size_t entry = pop_icon_entry(p);
            if (!art->race_icons.contains(entry)) {
                art->race_icons[entry] = load(kRaceIcons, entry);
            }
        }
    }
    art->faces = {load(kColony2, 43), load(kColony2, 44)};
    art->carry_cursor = load(kColony2, 52);
    art->new_colours =
        std::ranges::any_of(view.stars, [](const auto& s) { return s.picture >= sim::kFirstNewPicture; });
    const formats::Vga6Palette colours = empire_palette(art->palette, kColoniesEmpires);
    if (bar == ColoniesBarLook::tidied && art->palette && art->scroll_up && art->up_pressed &&
        !assets.own_pictures().contains({std::string{kColsum}, 0})) {
        formats::Vga6Palette shown = colours;  // with the colours of new empires, as on the screen
        for (std::size_t i = 0; !art->new_colours && i < art->palette->colours.size(); ++i) {
            shown.at(art->palette->start + i) = art->palette->colours[i];
        }
        art->bar = make_colony_bar(shown, *art->scroll_up, *art->up_pressed);
        if (art->bar) {
            art->scroll_up = art->bar->up;
            art->scroll_down = art->bar->down;
            art->up_pressed = art->bar->up_pressed;
            art->down_pressed = art->bar->down_pressed;
        }
    }
    if (auto map = load_list_map_art(assets, ListMapLook::colonies_list, art->new_colours ? &colours : nullptr)) {
        art->map = std::move(*map);
    } else {
        fail(map.error());
    }
    if (auto summary = load_planet_note_art(assets, view)) {
        art->summary = std::move(*summary);
    } else {
        fail(summary.error());
    }
    art->german = assets.language() == 1;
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
    art->texts.queued = assets.queued_ship_names();
    if (auto tech = assets.shown_tech_names()) {
        art->texts.tech = *tech;
    } else {
        fail(tech.error());
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    make_extra_sort_buttons(*art);
    OPENMOO2_LOG_DEBUG("ui", "colonies list art: {} rows, {} colonist icons", view.rows.size(), art->race_icons.size());
    return std::shared_ptr<const ColoniesListArt>{std::move(art)};
}

namespace {

// Draws the sprite if it was loaded.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// A wrapped text block at `origin`.
void draw_text_box(Surface& surface, const ColoniesListArt& art, const render::ParagraphLayout& layout,
                   render::Point origin) {
    if (!art.fonts) {
        return;
    }
    const auto& clip = surface.clip();
    render::draw_paragraph(surface.pixels(), *art.fonts, layout, origin, clip ? &*clip : nullptr);
}

// The colonists under the pointer while they are carried: the cursor picture and one icon per colonist beside it.
void draw_carried(Surface& surface, const ColoniesListArt& art, const sim::ColoniesListView& view,
                  const ColoniesListState& state) {
    const auto row = std::ranges::find(view.rows, state.carried->colony, &sim::ColoniesListRow::colony);
    if (row == view.rows.end()) {
        return;
    }
    surface.set_clip({0, 0, surface.width() - 1, surface.height() - 1});
    if (state.box == ColoniesListState::Box::none) {
        draw_sprite(surface, art.carry_cursor, state.pointer);
    }
    render::Point at{state.pointer.x + 5, state.pointer.y - 10};
    for (const sim::PopSight& p : row->view.pops) {
        if (p.employed) {
            continue;
        }
        if (const auto icon = art.race_icons.find(pop_icon_entry(p)); icon != art.race_icons.end()) {
            draw_sprite(surface, icon->second, at);
        }
        at.x += 20;
    }
    surface.clear_clip();
}

// The scroll thumb and the corner dots of its track (docs/re/colonies-list.md "Scroll bar").
void draw_scroll_thumb(Surface& surface, std::size_t count, std::size_t first, const ColoniesListLayout& layout) {
    if (count < layout.rows()) {
        return;
    }
    const std::int32_t left = 0x26D + layout.extra();
    const std::int32_t right = 0x272 + layout.extra();
    const std::int32_t track = layout.bar_height();
    const auto n = static_cast<std::int32_t>(count);
    const auto f = static_cast<std::int32_t>(first);
    const std::int32_t top = f * track / n + 0x28;
    const std::int32_t bottom = (f + static_cast<std::int32_t>(layout.rows())) * track / n + 0x28;
    auto& fb = surface.pixels();
    fb.fill_rect({left, top, 6, bottom - top + 1}, 0xE5);
    // The original's order: top edge, left edge, right edge, bottom edge (the corners show the later line).
    for (std::int32_t x = left; x <= right; ++x) {
        fb.put({x, top}, 0xE6);
    }
    for (std::int32_t y = top; y <= bottom; ++y) {
        fb.put({left, y}, 0xE6);
    }
    for (std::int32_t y = top; y <= bottom; ++y) {
        fb.put({right, y}, 0xE4);
    }
    for (std::int32_t x = left; x <= right; ++x) {
        fb.put({x, bottom}, 0xE4);
    }
    for (const render::Point p :
         {render::Point{left, 0x28}, {right, 0x28}, {left, 0x28 + track}, {right, 0x28 + track}}) {
        fb.put(p, 0x50);
    }
}

}  // namespace

// See the header.
std::string colonies_list_growth_text(const sim::ColoniesListRow& row) {
    return std::format("{}/{} {:+}k", static_cast<int>(row.population), static_cast<int>(row.max_population),
                       static_cast<int>(row.growth));
}

// The whole screen: rows, small map, the selected colony's figures, the empire's totals and the buttons.
void draw_colonies_list(Surface& surface, const ColoniesListArt& art, const sim::ColoniesListView& view,
                        const ColoniesListState& state, const OverlaySettings* overlays,
                        const ColoniesListLayout& layout, const render::Framebuffer8* background) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_pointer_images(art.pointer_images);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (art.new_colours) {
        add_empire_colours(surface, kColoniesEmpires);
    }
    if (state.under != nullptr) {  // the picture of before is the background
        ColoniesListState before = state;
        before.under = nullptr;
        before.hanging = nullptr;
        draw_colonies_list(surface, art, *state.under, before, overlays, layout, background);
    } else if (background != nullptr) {
        surface.pixels().blit(*background, {0, 0});
    } else {
        draw_sprite(surface, art.background, {0, 0});
    }
    if (state.hanging != nullptr && state.carried) {
        ColoniesListState put_down = state;
        put_down.box = ColoniesListState::Box::none;
        draw_carried(surface, art, *state.hanging, put_down);
    }
    const std::int32_t dx = layout.extra();
    const std::int32_t boxes = layout.boxes_down();

    // Rows: the pop icons of the three jobs, the name, the queue item and a BUY button where one can be used.
    for (std::size_t r = 0; r < layout.rows(); ++r) {
        const std::size_t at = state.first + r;
        if (at >= state.order.size()) {
            break;
        }
        const sim::ColoniesListRow& row = view.rows[state.order[at]];
        const auto y = kListRowTop + kListRowPitch * static_cast<std::int32_t>(r);
        for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
            if (job == 0 && !row.grows_food && art.fonts) {
                render::Rect box{layout.pop_x[0], y + (art.german ? -1 : 5), layout.pop_limit[0] - 10 - layout.pop_x[0],
                                 art.german ? 34 : 28};
                const std::string text = art.texts.e_string(kNoFarmingText);
                // The German text starts higher because it takes two lines. A wider list can hold it in one.
                if (art.german && dx > 0 &&
                    render::squeeze_paragraph(*art.fonts, list_style(3, false), text, box.w, box.h).lines.size() == 1) {
                    box.y = y + 5;
                }
                draw_no_farming_text(surface, *art.fonts, list_style(3, false), text, box);
            }
            const std::vector<std::uint8_t> pops = pops_in_row(row.view.pops, job);
            const std::int32_t pitch = pop_pitch(layout, job, pops.size());
            for (std::size_t i = 0; i < pops.size(); ++i) {
                const auto icon = art.race_icons.find(pop_icon_entry(row.view.pops[pops[i]]));
                if (icon == art.race_icons.end() || !icon->second) {
                    continue;
                }
                const render::Point icon_at{layout.pop_x[job] + pitch * static_cast<std::int32_t>(i), y};
                const render::BlendTable* blends = surface.blend_table();
                if (state.pop_lit && state.pointed_colonist == pops[i] && state.selected == row.colony &&
                    blends != nullptr) {
                    render::Sprite dark = *icon->second;
                    for (std::uint8_t& value : dark.bytes) {
                        value = value == 0 ? value : blends->apply(kDarkClass, value);
                    }
                    surface.draw(dark, icon_at);
                } else {
                    surface.draw(*icon->second, icon_at);
                }
            }
        }
        if (art.fonts) {
            const bool selected = static_cast<std::int32_t>(row.colony) == state.selected;
            const auto name_text =
                render::squeeze_paragraph(*art.fonts, list_style(2, selected), colonies_list_name_text(art.texts, row),
                                          (row.event >= 0 ? 87 : 89) + layout.name_growth, 23);
            draw_text_box(surface, art, name_text, {12, y + (23 - name_text.height()) / 2});
            if (overlays != nullptr && overlays->list_growth && layout.column(ColonyColumn::population) == nullptr) {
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
                const auto queue_layout = render::squeeze_paragraph(*art.fonts, list_style(plain_small ? 1 : 2, false),
                                                                    plain_small ? strip_colour_codes(queue) : queue,
                                                                    85 + layout.queue_growth, 22);
                draw_text_box(surface, art, queue_layout, {layout.queue_x, y});
            }
        }
        if (row.buyable) {
            draw_sprite(surface, art.buy[layout.buy_picture(r)], {kListBuyX + dx, layout.buy_y(r)});
        } else if (row.bought) {
            draw_sprite(surface, art.buy_locked[layout.buy_picture(r)], {kListBuyX + dx, layout.buy_y(r)});
        }
    }

    draw_colony_columns(surface, art, view, state, layout);

    draw_list_map(surface, art.map, view, state.scanned_star, state.pass, dx,
                  {kListMapBox.x, kListMapBox.y + layout.map_down(), kListMapBox.w, kListMapBox.h});

    // The selected colony: scan text, the small production icon rows and the morale faces.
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
                          {13, 354 + boxes});
        }
        for (std::size_t kind = 0; kind < sim::kProductionKinds; ++kind) {
            const ProductionIcons icons = production_icons(selected->view, kind);
            const std::int32_t pitch = squeezed_pitch(20, 0x16E + dx - 0x6A - 6, icons.squeeze_count);
            for (std::size_t i = 0; i < icons.slots.size(); ++i) {
                const IconSlot& slot = icons.slots[i];
                if (slot.style == IconStyle::gap) {
                    continue;
                }
                const std::size_t entry =
                    (slot.style == IconStyle::produced ? 0U : 8U) + (slot.ten ? 4U : 0U) + slot.kind;
                std::shared_ptr<const render::Sprite> icon = art.wee_icons[entry];
                if (slot.style == IconStyle::shortage && icon) {
                    // What is missing: the shipped-in icon with a red line around it, as on the colony screen.
                    icon = std::make_shared<const render::Sprite>(render::make_outlined_sprite(
                        *icon, {1, 1}, {kShortageCanvas, kShortageCanvas}, kShortageOutline));
                }
                draw_sprite(
                    surface, icon,
                    {0x6A + pitch * static_cast<std::int32_t>(i), 349 + boxes + 18 * static_cast<std::int32_t>(kind)});
            }
        }
        const MoraleFaces faces = morale_faces(selected->morale, view.government);
        if (const auto& face = art.faces[faces.good ? 0 : 1]) {
            draw_morale_faces(surface, *face, faces.count, {kMoraleAt.x, kMoraleAt.y + boxes}, kMoraleLimit + dx);
        }
    }
    if (state.scanned_star >= 0 && static_cast<std::size_t>(state.scanned_star) < view.stars.size() && art.fonts) {
        render::TextStyle style;
        style.font = 1;
        style.colours = kNormal;
        style.outline_style = 1;
        style.outline_colour = 0x50;
        const std::string& name = view.stars[static_cast<std::size_t>(state.scanned_star)].name;
        render::draw_text(surface.pixels(), *art.fonts, style,
                          {kListMapNameAt.x + dx - render::text_width(*art.fonts, style, name) / 2,
                           kListMapNameAt.y + layout.map_down()},
                          name, nullptr);
    }
    if (state.carried && selected != nullptr) {
        if (const auto from = std::ranges::find(view.rows, state.carried->colony, &sim::ColoniesListRow::colony);
            from != view.rows.end()) {
            draw_list_map_line(surface, view, from->star, selected->star, state.pass, dx, layout.map_down());
        }
    }
    if (state.summary && selected != nullptr && art.fonts && art.texts.e) {
        const auto note = [&](Surface& to) {
            draw_planet_note(to, art.summary, *art.fonts, list_style(1, false), *selected,
                             planet_note_text(*art.texts.e, *selected, view.race_name, view.half_food));
        };
        draw_over(surface, state.boxes, [&](Surface& on) { in_middle(on, note); });
    }

    if (art.fonts) {
        draw_text_box(surface, art,
                      render::layout_paragraph(*art.fonts, list_style(2, false),
                                               colonies_list_empire_text(art.texts, view.empire), 104),
                      {520 + dx, 354 + boxes});
    }
    if (art.bar) {
        draw_colony_bar(surface, *art.bar, layout, state.order.size(), state.first);
    } else {
        draw_scroll_thumb(surface, state.order.size(), state.first, layout);
    }
    draw_sprite(surface, art.scroll_up, scroll_up_at(art, layout));
    draw_sprite(surface, art.scroll_down, scroll_down_at(art, layout));
    if (layout.sorts_in_one_row() || (layout.extra_sorts && state.more_sorts)) {
        clear_sort_bar(surface, layout.extra(), layout.down());
    }
    for (std::size_t i = 0; i < kAllSortCount; ++i) {
        if (sort_shown(i, layout, state.more_sorts)) {
            const bool on = static_cast<std::size_t>(state.sort) == i;
            draw_sprite(surface, sort_picture(art, i, layout, on), {layout.sort_x(i), kListSortY + layout.down()});
        }
    }
    // Only on the second set: the first one is the original's picture.
    if (layout.extra_sorts && !layout.sorts_in_one_row() && state.more_sorts) {
        draw_more_sorts_mark(surface, layout.down());
    }
    draw_sprite(surface, art.return_button, return_at(layout));
    if (state.carried && state.box != ColoniesListState::Box::message && state.hanging == nullptr) {
        draw_carried(surface, art, view, state);
    }
}

// Opens sorted as the order says, with the first colony selected.
ColoniesListScreen::ColoniesListScreen(sim::ColoniesListView view, std::shared_ptr<const ColoniesListArt> art,
                                       OpenColony open_colony, Buy buy, Refresh refresh, OpenBuild open_build)
    : view_(std::move(view)),
      art_(std::move(art)),
      open_colony_(std::move(open_colony)),
      buy_(std::move(buy)),
      refresh_(std::move(refresh)),
      open_build_(std::move(open_build)) {
    state_.order = colonies_list_order(view_, art_->texts);
    state_.first = scroll_->first(state_.order.size(), layout_.rows());
    // The original selects the first colony of the sorted list when it opens.
    if (!state_.order.empty()) {
        state_.selected = view_.rows[state_.order.front()].colony;
        state_.scanned_star = view_.rows[state_.order.front()].star;
    }
    real_ = {.view = view_, .art = art_};
    OPENMOO2_LOG_DEBUG("ui", "colonies list opens: {} colonies, first {}, selected colony {}", view_.rows.size(),
                       state_.first, state_.selected);
}

// Takes the sort order and scroll position that the colony screen shares with the list.
void ColoniesListScreen::share_scroll(std::shared_ptr<ColonyScroll> scroll) {
    scroll_ = std::move(scroll);
    const std::size_t top = scroll_->top;
    // A Remake order is not taken over where the Remake's buttons are not.
    state_.sort = !extra_sorts_ && scroll_->list_sort >= kSortCount ? ColoniesSort::name
                                                                    : static_cast<ColoniesSort>(scroll_->list_sort);
    state_.more_sorts = static_cast<std::size_t>(state_.sort) >= kSortCount;
    state_.order = colonies_list_order(view_, art_->texts, state_.sort, sorts_by_column());
    mark_first(original_ ? top : 0);
    state_.first = scroll_->first(state_.order.size(), layout_.rows());
}

// Lights the line the original lights when the list opens: the first of the window as either list left it (0xC4562);
// where that window would pass the end of the list, the first of all.
void ColoniesListScreen::mark_first(std::size_t top) {
    if (state_.order.empty()) {
        return;
    }
    const sim::ColoniesListRow& row =
        view_.rows[state_.order[top + layout_.rows() > state_.order.size() ? std::size_t{0} : top]];
    state_.selected = row.colony;
    state_.scanned_star = row.star;
}

// Scrolls to `first` and keeps it in the shared position.
void ColoniesListScreen::show_from(std::size_t first) {
    state_.first = first;
    scroll_->keep(state_.order.size(), layout_.rows(), first);
}

// Switches the Remake's four sort keys on or off.
void ColoniesListScreen::set_extra_sorts(bool on) {
    extra_sorts_ = on;
    layout_ = ColoniesListLayout::for_canvas({layout_.width, layout_.height}, on);
    share_scroll(scroll_);  // whose order may be one of the four (#1480)
}

// A sort button or hot key.
void ColoniesListScreen::sort_by(ColoniesSort sort) {
    state_.sort = sort;
    state_.more_sorts = static_cast<std::size_t>(sort) >= kSortCount;
    scroll_->list_sort = static_cast<std::uint8_t>(sort);
    OPENMOO2_LOG_DEBUG("ui", "colonies list: sorted by column {}", static_cast<int>(sort));
    colonies_list_sort(state_.order, view_, art_->texts, sort, sorts_by_column());
    show_from(0);  // the original scrolls back to the top when the order changes
    list_sorted();
}

// Back from a screen that was opened here: the original runs the whole screen anew, so the list is built and sorted by
// the chosen order with the numbers of now.
void ColoniesListScreen::enter_again() {
    away_ = false;
    const std::size_t top = scroll_->top;
    refresh();
    state_.order = colonies_list_order(view_, art_->texts, state_.sort, sorts_by_column());
    if (original_) {
        mark_first(top);
    }
    state_.first = scroll_->first(state_.order.size(), layout_.rows());
    if (const auto pointer = std::exchange(pointer_back_, std::nullopt); original_ && pointer) {
        state_.pointer = *pointer;
        hover(*pointer);
    }
    list_sorted();  // the mark goes along with its colony
}

// Takes new rows: the order, the scroll position and the selected colony stay (the original draws the list from the
// game's tables on every pass and sorts it only when a button is pressed).
void ColoniesListScreen::show(Update update) {
    const bool same = std::ranges::equal(view_.rows, update.view.rows, {}, &sim::ColoniesListRow::colony,
                                         &sim::ColoniesListRow::colony);
    view_ = std::move(update.view);
    art_ = std::move(update.art);
    if (!same) {
        state_.order = colonies_list_order(view_, art_->texts, state_.sort, sorts_by_column());
        const std::size_t n = state_.order.size();
        show_from(n < layout_.rows() ? 0 : std::min(state_.first, n - layout_.rows()));
    }
}

// New numbers from the game, the carried colonists staying in hand.
bool ColoniesListScreen::refresh() {
    if (!refresh_) {
        return false;
    }
    auto update = refresh_();
    if (!update || !update->art) {
        return false;
    }
    real_ = std::move(*update);
    carry(state_.carried);  // the carried colonists stay in hand while BUY changes the game
    return true;
}

// Takes colonists in hand, or none: the list shows their colony without their work.
void ColoniesListScreen::carry(std::optional<CarriedColonists> colonists) {
    std::optional<Update> without;
    if (colonists && colonists_.pick_up) {
        without = colonists_.pick_up(*colonists);
    }
    state_.carried = without && without->art ? colonists : std::nullopt;
    state_.pointed_colonist = -1;
    show(state_.carried ? std::move(*without) : real_);
}

namespace {
// MarkFields::names: the colony times this, and 0 its name, 1 the building, 2 BUY, a job cell while colonists are
// carried, else a colonist of a job.
constexpr std::int64_t kPlacesPerColony = 256;
constexpr std::int64_t kCellName = 3, kColonistName = 10, kMostColonists = 64;
constexpr render::Rect kListLine{11, 37, 607, 25};  // the first line between its rails, on 640 columns
}  // namespace

// The list is left with colonists in hand: they go back to their work.
void ColoniesListScreen::leave_carried() {
    if (state_.carried && colonists_.leave) {
        OPENMOO2_LOG_DEBUG("ui", "colonies list: carried colonists of colony {} go back to their work",
                           state_.carried->colony);
        colonists_.leave(*state_.carried);
    }
}

// Scrolls by `rows`; a list that fits does not scroll.
void ColoniesListScreen::scroll(std::int32_t rows) {
    const std::size_t n = state_.order.size();
    if (n < layout_.rows()) {
        return;
    }
    const auto next = std::clamp<std::int64_t>(static_cast<std::int64_t>(state_.first) + rows, 0,
                                               static_cast<std::int64_t>(n - layout_.rows()));
    show_from(static_cast<std::size_t>(next));
    OPENMOO2_LOG_DEBUG("ui", "colonies list: scrolled by {} to row {}", rows, next);
}

// The data row of visible row `row`, or null.
const sim::ColoniesListRow* ColoniesListScreen::row_at(std::size_t row) const {
    const std::size_t at = state_.first + row;
    return row < layout_.rows() && at < state_.order.size() ? &view_.rows[state_.order[at]] : nullptr;
}

// See the header.
render::Rect ColoniesListScreen::buy_field(std::size_t row) const {
    const auto& button = art_->buy[layout_.buy_picture(row)];
    const render::Size size = button ? button->size : render::Size{};
    return {kListBuyX + layout_.extra(), layout_.buy_y(row), size.w, size.h};
}

bool ColoniesListScreen::on_field(std::size_t row, render::Point at) const {
    bool on = list_name_field(row, layout_).contains(at) || list_queue_field(row, layout_).contains(at) ||
              buy_field(row).contains(at);
    for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
        on = on || list_job_field(row, job, layout_).contains(at);
    }
    return on;
}

// The colonist under x in a job column.
std::optional<std::uint8_t> ColoniesListScreen::pop_at(std::size_t row, std::uint8_t job, std::int32_t x) const {
    const sim::ColoniesListRow* r = row_at(row);
    if (r == nullptr) {
        return std::nullopt;
    }
    const std::vector<std::uint8_t> pops = pops_in_row(r->view.pops, job);
    return pop_under(pops, layout_.pop_x[job], pop_pitch(layout_, job, pops.size()), x);
}

// The pointer over a row selects its colony, over a colonist marks it, over a star of the small map names the star and
// selects the viewer's colony there.
void ColoniesListScreen::hover(render::Point at) {
    state_.pointed_colonist = -1;
    if (const auto star = hidden_features_
                              ? list_map_star_under(view_, {at.x - layout_.extra(), at.y - layout_.map_down()})
                              : std::nullopt) {
        state_.scanned_star = static_cast<std::int32_t>(*star);
        if (const std::int32_t colony = view_.stars[*star].colony; colony != sim::kMapStarKeepsColony) {
            state_.selected = colony;
        }
        return;
    }
    const auto under = list_row_at(at, layout_);
    if (!under || at.x < kListNameField.x || at.x >= kListQueueField.x + kListQueueField.w + 22 + layout_.extra()) {
        return;
    }
    const std::size_t row = *under;
    const sim::ColoniesListRow* r = row_at(row);
    if (r == nullptr || (original_ && !on_field(row, at))) {
        return;
    }
    state_.selected = r->colony;
    state_.scanned_star = r->star;
    for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
        if (list_job_field(row, job, layout_).contains(at)) {
            state_.pointed_colonist = pop_at(row, job, at.x).value_or(-1);
        }
    }
}

// A click on visible row `row`: the name, a job cell, the queue text or BUY.
Transition ColoniesListScreen::click_row(std::size_t row, render::Point at) {
    const std::uint16_t colony = row_at(row)->colony;
    const auto put_down = [&](std::int8_t job) {
        OPENMOO2_LOG_DEBUG("ui", "colonies list: colonist {} carried from colony {} put down on colony {}, job {}",
                           state_.carried->pop, state_.carried->colony, colony, job);
        const bool sent = colony != state_.carried->colony;
        Transition next = colonists_.drop(
            *state_.carried, colony, job,
            [this, colony, job](std::optional<CarriedColonists> left) {
                if (state_.box != ColoniesListState::Box::none) {
                    state_.box = ColoniesListState::Box::message;
                }
                if (original_ && colony != state_.carried->colony) {
                    departing_ = Departing{.before = view_,
                                           .carried = state_.carried,
                                           .asked = state_.box != ColoniesListState::Box::none};
                }
                state_.carried = left;
                if (!refresh()) {
                    departing_.reset();  // nobody goes: the box that follows tells why
                }
                carry(left);
                if (departing_ &&
                    !departing_->asked) {  // the original adds the empire up only when the box is closed (0xB9E94)
                    view_.empire = departing_->before.empire;
                }
                if (!state_.carried) {
                    mark_colonists(colony, job);
                }
            },
            [this] { state_.box = ColoniesListState::Box::message; });
        // No refusal of a journey shows the colonists in hand, the one without a reason neither.
        if (sent && next.kind == Transition::Kind::push && next.next && next.next->name() == "notice-box") {
            state_.box = ColoniesListState::Box::message;
        }
        return next;
    };
    if (list_name_field(row, layout_).contains(at)) {
        if (state_.carried && colonists_.drop) {
            return put_down(sim::kKeepJob);
        }
        away_ = true;
        OPENMOO2_LOG_DEBUG("ui", "colonies list: colony {} opens", colony);
        return open_colony_ ? open_colony_(colony) : Transition::stay();
    }
    // BUY: every row's button is a mouse field, also a dimmed one (the original then explains the refusal).
    if (buy_ && buy_field(row).contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "colonies list: BUY of colony {}", colony);
        Transition next = buy_(colony);
        refresh();
        return next;
    }
    // The queue text opens the build screen (docs/re/build-screen.md "Opening"); carried colonists go back to work.
    if (open_build_ && list_queue_field(row, layout_).contains(at)) {
        leave_carried();
        carry(std::nullopt);
        OPENMOO2_LOG_DEBUG("ui", "colonies list: build screen of colony {} opens", colony);
        away_ = true;
        return open_build_(colony);
    }
    for (std::uint8_t job = 0; job < sim::kJobCount; ++job) {
        if (!list_job_field(row, job, layout_).contains(at)) {
            continue;
        }
        if (state_.carried && colonists_.drop) {
            return put_down(static_cast<std::int8_t>(job));
        }
        const auto pop = pop_at(row, job, at.x);
        if (!pop || !colonists_.pick_up) {
            break;
        }
        if (row_at(row)->view.pops[*pop].kind == sim::PopKind::native) {
            OPENMOO2_LOG_DEBUG("ui", "colonies list: colonist {} of colony {} cannot be picked up", *pop, colony);
            return colonists_.notice ? colonists_.notice(kCannotPickUp) : Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("ui", "colonies list: colonist {} of colony {} picked up", *pop, colony);
        carry(CarriedColonists{.colony = colony, .pop = *pop});
        if (state_.carried) {
            forget_mark();  // the places are others now
            set_marked(0, colony * kPlacesPerColony + kCellName + job);
        }
        break;
    }
    return Transition::stay();
}

// The buttons, sort choices and row fields that count on release.
std::vector<HeldButton> ColoniesListScreen::held_buttons() const {
    if (state_.summary) {
        return {};  // the next click only closes the summary
    }
    std::vector<HeldButton> out{held_button(art_->return_pressed, return_at(layout_)),
                                held_button(art_->up_pressed, scroll_up_at(*art_, layout_)),
                                held_button(art_->down_pressed, scroll_down_at(*art_, layout_))};
    const auto chosen = static_cast<std::size_t>(state_.sort);
    const std::int32_t sort_y = kListSortY + layout_.down();
    const bool chosen_shown = sort_shown(chosen, layout_, state_.more_sorts);
    for (std::size_t i = 0; i < kAllSortCount; ++i) {
        if (sort_shown(i, layout_, state_.more_sorts)) {
            out.push_back(held_choice(sort_picture(*art_, i, layout_, true), {layout_.sort_x(i), sort_y},
                                      chosen_shown ? sort_picture(*art_, chosen, layout_, false) : nullptr,
                                      {layout_.sort_x(chosen), sort_y}));
        }
    }
    if (layout_.extra_sorts && !layout_.sorts_in_one_row()) {
        out.push_back({.field = sort_plate(layout_)});
    }
    // A row's name, building line and BUY count where the button is let go (fields of the original without a pressed
    // picture); the jobs follow the button themselves.
    for (std::size_t row = 0; row < layout_.rows() && row_at(row) != nullptr; ++row) {
        out.push_back({.field = list_name_field(row, layout_)});
        out.push_back({.field = list_queue_field(row, layout_)});
        if (art_->buy[layout_.buy_picture(row)]) {
            out.push_back({.field = buy_field(row)});
        }
    }
    return out;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// RETURN and the arrows are buttons, the sort choices fields; the rows, the bar and empty places are silent.
ClickSound ColoniesListScreen::click_sound(render::Point at) const {
    if (state_.summary) {
        return ClickSound::field;  // any click closes the box
    }
    const auto on = [&](const std::shared_ptr<const render::Sprite>& s, render::Point corner) {
        return held_button(s, corner).field.contains(at);
    };
    if (on(art_->return_button, return_at(layout_)) || on(art_->scroll_up, scroll_up_at(*art_, layout_)) ||
        on(art_->scroll_down, scroll_down_at(*art_, layout_))) {
        return ClickSound::button;
    }
    if (layout_.extra_sorts && !layout_.sorts_in_one_row() && sort_plate(layout_).contains(at)) {
        return ClickSound::field;
    }
    for (std::size_t i = 0; i < kAllSortCount; ++i) {
        if (sort_shown(i, layout_, state_.more_sorts) &&
            on(sort_picture(*art_, i, layout_, false), {layout_.sort_x(i), kListSortY + layout_.down()})) {
            return ClickSound::field;
        }
    }
    return ClickSound::none;
}

void ColoniesListScreen::mark_colonists(std::uint16_t colony, std::int8_t job) {
    const auto row = std::ranges::find(view_.rows, colony, &sim::ColoniesListRow::colony);
    const std::size_t count =
        job < 0 || row == view_.rows.end() ? 0 : pops_in_row(row->view.pops, static_cast<std::uint8_t>(job)).size();
    forget_mark();
    set_marked(0, colony * kPlacesPerColony +
                      (count > 0 ? kColonistName + kMostColonists * job + static_cast<std::int64_t>(count) - 1 : 0));
}

MarkFields ColoniesListScreen::mark_fields() const {
    MarkFields out;
    if (state_.summary) {
        return out;  // every key closes it
    }
    for (std::size_t row = 0; row < layout_.rows() && row_at(row) != nullptr; ++row) {
        const std::int64_t name = row_at(row)->colony * kPlacesPerColony;
        render::Rect name_place = list_name_field(row, layout_);
        name_place.w = std::min(name_place.w, layout_.pop_x[0] - name_place.x);  // it reaches under the first colonist
        out.add(name_place, name);
        out.lit_rows.push_back({kListLine.x, kListLine.y + kListRowPitch * static_cast<std::int32_t>(row),
                                kListLine.w + layout_.extra(), kListLine.h});
        for (std::uint8_t job = 0; job < sim::kJobCount && colonists_.pick_up; ++job) {
            const render::Rect cell = list_job_field(row, job, layout_);
            if (state_.carried) {
                out.add(cell, name + kCellName + job);
                continue;
            }
            const std::size_t count = pops_in_row(row_at(row)->view.pops, job).size();
            const std::int32_t pitch = pop_pitch(layout_, job, count);
            for (std::size_t k = 0; k < count; ++k) {
                out.add({cell.x + pitch * static_cast<std::int32_t>(k), cell.y, pitch, cell.h},
                        name + kColonistName + kMostColonists * job + static_cast<std::int64_t>(k));
            }
        }
        if (state_.carried) {
            continue;  // they can only be put down
        }
        if (open_build_) {
            out.add(list_queue_field(row, layout_), name + 1);
        }
        if (const auto& buy = art_->buy[layout_.buy_picture(row)]; buy_ && buy) {
            out.add({kListBuyX + layout_.extra(), layout_.buy_y(row), buy->size.w, buy->size.h}, name + 2);
        }
    }
    for (std::size_t i = 0; i < kAllSortCount; ++i) {
        const auto picture =
            sort_shown(i, layout_, state_.more_sorts) ? sort_picture(*art_, i, layout_, false) : nullptr;
        if (picture != nullptr) {
            out.add_button({layout_.sort_x(i), kListSortY + layout_.down(), picture->size.w, picture->size.h});
        }
    }
    if (layout_.extra_sorts && !layout_.sorts_in_one_row()) {
        out.add_button(sort_plate(layout_));
    }
    if (art_->return_button) {
        const render::Point at = return_at(layout_);
        out.add_button({at.x, at.y, art_->return_button->size.w, art_->return_button->size.h});
    }
    out.lines = static_cast<std::int32_t>(layout_.rows());
    out.list = render::Rect{0, kListFieldTop - 2, layout_.width, kListRowPitch * out.lines};
    return out;
}

std::int32_t ColoniesListScreen::scroll_list(std::int32_t lines) {
    const auto before = static_cast<std::int32_t>(state_.first);
    scroll(lines);
    return static_cast<std::int32_t>(state_.first) - before;
}

bool ColoniesListScreen::show_entry(std::int64_t name) {
    const auto place = std::ranges::find(state_.order, name / kPlacesPerColony, [&](std::size_t row) {
        return static_cast<std::int64_t>(view_.rows[row].colony);
    });
    if (name < 0 || place == state_.order.end()) {
        return false;
    }
    const auto at = static_cast<std::size_t>(place - state_.order.begin());
    if (at < state_.first || at >= state_.first + layout_.rows()) {
        const std::size_t half = layout_.rows() / 2;
        show_from(
            std::min(at - std::min(at, half), state_.order.size() - std::min(state_.order.size(), layout_.rows())));
    }
    return true;
}

// A left click: return, scroll arrows, sort buttons, a star of the small map, else a row.
Transition ColoniesListScreen::click(render::Point at) {
    const auto hit = [&](const std::shared_ptr<const render::Sprite>& s, render::Point corner) {
        return s && render::Rect{corner.x, corner.y, s->size.w, s->size.h}.contains(at);
    };
    if (hit(art_->return_button, return_at(layout_))) {
        leave_carried();
        OPENMOO2_LOG_DEBUG("ui", "colonies list closes: RETURN");
        return Transition::pop();
    }
    if (hit(art_->scroll_up, scroll_up_at(*art_, layout_))) {
        scroll(-1);
        return Transition::stay();
    }
    if (hit(art_->scroll_down, scroll_down_at(*art_, layout_))) {
        scroll(1);
        return Transition::stay();
    }
    if (layout_.extra_sorts && !layout_.sorts_in_one_row() && sort_plate(layout_).contains(at)) {
        state_.more_sorts = !state_.more_sorts;
        OPENMOO2_LOG_DEBUG("ui", "colonies list: sort buttons, set {}", state_.more_sorts ? 2 : 1);
        return Transition::stay();
    }
    for (std::size_t i = 0; i < kAllSortCount; ++i) {
        if (sort_shown(i, layout_, state_.more_sorts) &&
            hit(sort_picture(*art_, i, layout_, false), {layout_.sort_x(i), kListSortY + layout_.down()})) {
            sort_by(static_cast<ColoniesSort>(i));
            return Transition::stay();
        }
    }
    // A star of the small map: the list scrolls until the viewer's colony there is its first row.
    if (const auto star = hidden_features_
                              ? list_map_star_under(view_, {at.x - layout_.extra(), at.y - layout_.map_down()})
                              : std::nullopt) {
        OPENMOO2_LOG_DEBUG("ui", "colonies list: star {} of the small map clicked", *star);
        const auto place = std::ranges::find(state_.order, view_.stars[*star].colony, [&](std::size_t row) {
            return static_cast<std::int32_t>(view_.rows[row].colony);
        });
        if (const std::size_t n = state_.order.size(); place != state_.order.end() && n >= layout_.rows()) {
            show_from(std::min(static_cast<std::size_t>(place - state_.order.begin()), n - layout_.rows()));
        }
        return Transition::stay();
    }
    const auto row = list_row_at(at, layout_);
    return row && at.x >= kListNameField.x && row_at(*row) != nullptr ? click_row(*row, at) : Transition::stay();
}

PressUse ColoniesListScreen::press_use(render::Point at, MouseButton button) const {
    const render::Rect bar = bar_field(*art_, layout_);
    const bool on_bar = button == MouseButton::left && state_.order.size() >= layout_.rows() && bar.contains(at);
    return on_bar ? PressUse::follows : PressUse::waits;
}

// Keys (Escape, scrolling, sort hot keys), the wheel, the scroll bar and clicks.
Transition ColoniesListScreen::handle(const InputEvent& event) {
    const bool mouse = event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down;
    if (mouse) {
        state_.pointer = event.pos;
    }
    state_.box = ColoniesListState::Box::none;
    // The planet summary stays until the next click or key, which does nothing else.
    if (state_.summary && (event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down)) {
        state_.summary = false;
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_wheel) {
        if (state_.summary) {
            return Transition::stay();  // the box keeps its colony (#2206)
        }
        scroll(-event.wheel);
        hover(event.pos);  // another colony is under the pointer now
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape && state_.carried && hidden_features_) {  // the Remake puts them back first
            const std::uint16_t home = state_.carried->colony;
            leave_carried();
            carry(std::nullopt);
            mark_colonists(home, sim::kKeepJob);
            return Transition::stay();
        }
        if (event.key == Key::escape) {
            leave_carried();
            OPENMOO2_LOG_DEBUG("ui", "colonies list closes: escape");
            return Transition::pop();
        }
        // The original scrolls with '+' (up) and '-' (down); the arrow and page keys are conveniences of the remake.
        if (event.key == Key::up || event.key == Key::down || event.key == Key::page_up ||
            event.key == Key::page_down) {
            const auto page = static_cast<std::int32_t>(layout_.rows());
            const std::int32_t step = event.key == Key::up        ? -1
                                      : event.key == Key::down    ? 1
                                      : event.key == Key::page_up ? -page
                                                                  : page;
            scroll(step);
            return Transition::stay();
        }
        if (event.key == Key::character) {
            // The original's seven letters, then morale, growth, distance and people of the Remake.
            constexpr std::array<char, kAllSortCount> kHotkeys{'n', 'p', 'f', 'i', 's', 'r', 'b', 'm', 'g', 'd', 'v'};
            for (std::size_t i = 0; i < (extra_sorts_ ? kAllSortCount : kSortCount); ++i) {
                if (event.character == kHotkeys[i]) {
                    sort_by(static_cast<ColoniesSort>(i));
                }
            }
            if (event.character == '+' || event.character == '-') {
                scroll(event.character == '+' ? -1 : 1);
            }
        }
        return Transition::stay();
    }
    const render::Rect bar = bar_field(*art_, layout_);
    const bool on_bar = bar_hold_.takes(event, bar);
    if (mouse && !state_.summary && !bar_hold_.held()) {
        hover(event.pos);
    }
    // The thumb's lower end goes to the pointer that holds the bar.
    if (on_bar && state_.order.size() >= layout_.rows()) {
        show_from(static_cast<std::size_t>(row_at_height(event.pos.y - bar.y, bar.h - 1,
                                                         static_cast<std::int32_t>(state_.order.size()),
                                                         static_cast<std::int32_t>(layout_.rows()))));
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        Transition next = click(event.pos);
        // A plain notice leaves the carried colonists as they are.
        if (next.kind == Transition::Kind::push && next.next && next.next->name() != "notice-box") {
            // Colonists put down on a name are not drawn under the question, those put down in a job cell are.
            const bool question = next.next->name() == "confirm-box" && event.pos.x >= list_job_field(0, 0, layout_).x;
            state_.box = question ? ColoniesListState::Box::question : ColoniesListState::Box::message;
        }
        return next;
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right) {
        for (std::size_t row = 0; hidden_features_ && row < layout_.rows(); ++row) {
            if (row_at(row) != nullptr && list_name_field(row, layout_).contains(event.pos)) {
                state_.summary = true;
                OPENMOO2_LOG_DEBUG("ui", "colonies list: planet summary of the selected colony {} opens",
                                   state_.selected);
                return Transition::stay();
            }
        }
    }
    return Transition::stay();
}

void ColoniesListScreen::canvas_changed() {
    layout_ = ColoniesListLayout::for_canvas({canvas_width(), canvas_height()}, extra_sorts_);
    // The columns of the outputs have come or gone: the list goes by the other numbers now.
    if (std::exchange(by_column_, sorts_by_column()) != sorts_by_column() && !state_.order.empty()) {
        const bool first_chosen = state_.selected == std::int32_t{view_.rows[state_.order.front()].colony};
        colonies_list_sort(state_.order, view_, art_->texts, state_.sort, sorts_by_column());
        if (first_chosen) {
            mark_first(0);  // as at the opening
        }
        list_sorted();
    }
    state_.first = scroll_->first(state_.order.size(), layout_.rows());
    OPENMOO2_LOG_DEBUG("ui", "colonies list: canvas {}x{}, {} rows", layout_.width, layout_.height, layout_.rows());
}

// The help fields, with the names of the rows where a right click opens the summary.
ScreenHelp ColoniesListScreen::help() const {
    if (state_.summary) {
        return {};  // the next click only closes the summary
    }
    ScreenHelp help = layout_.help();
    if (art_->bar) {  // the texts about the two arrows and the bar go with them
        const ColonyBarPlace place = colony_bar_place(layout_);
        const auto over = [](HelpArea& a, render::Point at, std::int32_t rows) {
            a = {a.record, static_cast<std::int16_t>(at.x), static_cast<std::int16_t>(at.y),
                 static_cast<std::int16_t>(at.x + kColonyBarButton.w - 1), static_cast<std::int16_t>(at.y + rows - 1)};
        };
        for (HelpArea& a : help.areas) {
            constexpr std::int16_t kUp = 514, kBar = 521, kDown = 522;
            if (a.record == kUp) {
                over(a, place.up(), kColonyBarButton.h);
            } else if (a.record == kBar) {
                over(a, {place.left, place.top}, place.bottom - place.top + 1);
            } else if (a.record == kDown) {
                over(a, place.down(), kColonyBarButton.h);
            }
        }
    }
    if (layout_.extra_sorts && !layout_.sorts_in_one_row() && state_.more_sorts) {
        // The original's seven buttons are not on show: their texts would explain the wrong ones (#2573).
        constexpr std::int16_t kFirst = 527, kLast = 533;
        std::erase_if(help.areas, [](const HelpArea& a) { return a.record >= kFirst && a.record <= kLast; });
    }
    for (std::size_t row = 0; hidden_features_ && row < layout_.rows(); ++row) {
        if (row_at(row) != nullptr) {
            help.own.push_back(list_name_field(row, layout_));
        }
    }
    return help;
}

// Where the mouse stands when everything over this screen is gone. Back from another screen it counts in
// enter_again(); after a box Classic's colonists in hand are at the pointer at once and the line under it is lit.
void ColoniesListScreen::look_back(render::Point pointer) {
    if (away_) {
        pointer_back_ = pointer;
    } else if (original_ && state_.carried) {
        state_.pointer = pointer;
        state_.box = ColoniesListState::Box::none;
        hover(pointer);
    }
}

// Re-enters after a screen opened here, and blinks the colonist under the pointer.
Transition ColoniesListScreen::tick() {
    if (away_) {
        enter_again();
    }
    if (departing_) {  // the box is closed
        departing_.reset();
        state_.box = ColoniesListState::Box::none;
        carry(state_.carried);
    }
    state_.box = ColoniesListState::Box::none;  // the clock runs for the top screen only: no box lies over the list
    ++ticks_;
    if (passes_.tick()) {
        ++pass_count_;
    }
    state_.pass = pass_count_;
    state_.pop_lit = access_look().calm || (ticks_ / kTicksPerBlink) % 2 == 1;
    return Transition::stay();
}

int ColoniesListScreen::pointer_cursor(render::Point /*at*/) const noexcept {
    return state_.carried ? kPointerNone : kPointerNormal;
}

// Draws, with the background made for a larger canvas.
void ColoniesListScreen::draw(Surface& surface) {
    if (!departing_) {
        refresh();
    }
    state_.boxes = box_scale();
    state_.first = scroll_->first(state_.order.size(), layout_.rows());  // the box of a colony screen may have moved it
    const render::Size size{layout_.width, layout_.height};
    const bool wide = !layout_.original_size() && surface.pixels().size() == size;
    if (wide && wide_background_.size() != size && art_->background) {
        wide_background_ = make_colonies_picture(*art_->background, layout_);
    }
    ColoniesListState shown = state_;
    if (departing_) {  // the line on the small map stays
        shown.carried = departing_->carried;
        shown.box = ColoniesListState::Box::message;
        if (!departing_->asked && state_.pointer.x >= list_job_field(0, 0, layout_).x) {
            shown.hanging = &departing_->before;  // those put down on a name are gone already
            shown.under = &departing_->before;
        }
    } else if (original_ && state_.carried && state_.box == ColoniesListState::Box::question) {
        shown.hanging = &view_;  // the original draws the lines once more over what stood there (#2126)
    }
    draw_colonies_list(surface, *art_, view_, shown, overlays_, layout_, wide ? &wide_background_ : nullptr);
    // A figure with a column of its own is not shown twice.
    if (!state_.summary && overlays_ != nullptr && overlays_->list_net && art_->fonts &&
        layout_.column(ColonyColumn::food) == nullptr) {
        draw_net_output(surface, *art_->fonts, view_, state_, layout_);
    }
}

void ColoniesListScreen::draw_over_held(Surface& surface) {
    if (state_.carried && state_.box != ColoniesListState::Box::message) {
        draw_carried(surface, *art_, view_, state_);
    }
}

}  // namespace openmoo2::ui
