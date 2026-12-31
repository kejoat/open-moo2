// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen: loading its art and texts, drawing it, and what its clicks and keys do (the edits of the queue
// itself are in build_queue_editor.cpp).
#include "openmoo2/ui/build_screen.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <span>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/sim/build_time.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/button_words.hpp"
#include "openmoo2/ui/colony_panel.hpp"
#include "openmoo2/ui/design_info.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "openmoo2/ui/quiet_line.hpp"
#include "openmoo2/ui/refit_popup.hpp"
#include "openmoo2/ui/wrapped_text.hpp"

namespace openmoo2::ui {
namespace {

// SHIPS.LBX pictures, COLONY / RACEICON entries and places of the item box (the selection panel's picture).
constexpr render::Point kBuildSpyCentre{244, 56};
constexpr std::uint8_t kPictureColonyShip =
    45;  // SHIPS.LBX picture numbers of the automatic designs and the freighters
constexpr std::uint8_t kPictureOutpostShip = 46;
constexpr std::uint8_t kPictureTransport = 47;
constexpr std::uint8_t kPictureFreighter = 48;
constexpr std::size_t kItemBuildingFrame = 30;  // the per-cell sprite of cell (5, 5): row 5 is odd, so 6 * 5 + 5 - 5
constexpr int kItemHouseId = 14;                // the house picture the housing item shows
constexpr render::Point kItemBuildingBottom{244, 93};
constexpr render::ClipRect kItemWindow{203, 9, 285, 103};
constexpr std::size_t kSatellitePictures = 9;  // COLONY.LBX: the first satellite picture (the colony screen's numbers)
constexpr std::size_t kAndroidPicture = 0xA9;  // RACEICON.LBX: all three special pops
constexpr render::Point kBuildInfoAt{212, 114};  // the design data of a ship item, and the room they have
constexpr render::Size kBuildInfoRoom{248, 186};
constexpr std::int16_t kDesignSlotFirst = -50;  // queue codes -50 .. -99 are the empire's design slots

// The screen's art in COLBLDG.LBX (entry numbers).
constexpr std::string_view kBuildArchive = "COLBLDG.LBX";
constexpr std::size_t kFrameEntry = 0;
constexpr std::string_view kColoniesListArchive = "COLSUM.LBX";  // entry 0: the colonies list's background, palette
constexpr std::size_t kCancelEntry = 1;
constexpr std::size_t kAutoEntry = 2;
constexpr std::size_t kOkEntry = 3;
constexpr std::size_t kRefitEntry = 4;
constexpr std::size_t kDesignEntry = 5;
constexpr std::size_t kRepeatEntry = 6;

// The ship under construction with queue code `code`, or null.
const sim::QueueShip* find_ship(const std::vector<sim::QueueShip>& ships, std::int16_t code) {
    const auto it = std::ranges::find_if(ships, [&](const sim::QueueShip& s) { return s.code == code; });
    return it == ships.end() ? nullptr : &*it;
}

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
// The original's two colour tables (slots 0, 1, 2 of the font; the glyph bodies use slot 1).
constexpr Colours kBright{0xB8, 0xBB, 0xBA, 0, 0, 0, 0, 0};
constexpr Colours kDim{0xB7, 0xCB, 0xCA, 0, 0, 0, 0, 0};  // items not in the queue, items the colony cannot build
constexpr std::uint8_t kShadow = 0;

// E strings.
constexpr std::size_t kTitleFormat = 0xD2;  // "Build List for %s"
constexpr std::size_t kCostFormat = 0xF2;
constexpr std::size_t kUpkeepFormat = 0x16F;
constexpr std::size_t kLargestHullName = 547;     // technology name list: the last of the six hull classes
constexpr std::size_t kSpecialCostFormat = 0x54;  // the cost line of a repeat marker, made of these two texts:
constexpr std::size_t kCostToBuild = 0xF3;
constexpr std::size_t kSpecialCost = 0x1EA;
constexpr std::size_t kBuildTimeFormat = 0xD3;
constexpr std::size_t kTurnsLeftFormat = 0x220;
constexpr std::size_t kRefitDeleteQuestion = 0x213;  // taking a refit out of the queue deletes the ship
constexpr std::size_t kRefitShipWord = 0x1BD;        // "refit ship", before the ship's name in the queue
constexpr std::size_t kDeleteFormat = 0x101;         // the picked slot's text with the pointer on it: "delete %s"
constexpr std::size_t kRefitCancelQuestion = 0x1DC;  // CANCEL with a refit ordered on this screen: the ship is lost
constexpr std::size_t kPopulationQuestion = 0x208;   // a special pop for a colony that will be full
constexpr std::size_t kNoYard = 0x237;               // the notices of a design slot the colony cannot build
constexpr std::size_t kNoLargestHull = 0x245;
constexpr std::size_t kNoTitan = 0x246;
constexpr int kHullTitan = 4;
constexpr int kHullLargest = 5;
// The outline of the picked slot (palette entries of the screen's frame).
constexpr std::uint8_t kPickedOutline = 100;
constexpr std::uint8_t kDeleteOutline = 0xEF;
constexpr render::Rect kPickedOutlineBox{207, 332, 252, 16};  // slot 0
// Pointer pictures (ui/pointer.hpp) while a mode waits for a click.
constexpr int kPointerPickItem = 16;
constexpr int kPointerPickDesign = 17;
constexpr std::size_t kShipNameFormat = 0x2A;  // a ship's name with its number, and the form for long names
constexpr std::size_t kShipNameFormatShort = 0x48;
constexpr std::size_t kLongestShipName = 14;
constexpr std::size_t kShipNameBytes = 16;
constexpr std::size_t kShipHullByte = 0x10;
constexpr std::size_t kShipKindByte = 0x11;    // 1 colony ship, 2 transport, 4 outpost ship
constexpr std::size_t kGravityFormat = 0x13A;  // the line of the gravity building: the planet's value
constexpr std::int16_t kGravityGenerator = 25;
constexpr std::size_t kPrimeWord = 0xA0;  // H string: shown instead of the numeral "I"
constexpr int kMainTextTradeGoods = 12;
constexpr int kMainTextHousing = 13;

constexpr std::size_t kTitleFont = 3;      // of the title over the build list, a paragraph of this height:
constexpr std::int32_t kTitleHeight = 17;  // one line

// A position of the original moved to the right, and down.
constexpr render::Point moved(render::Point at, std::int32_t dx) {
    return {at.x + dx, at.y};
}
constexpr render::Point moved(render::Point at, render::Point by) {
    return {at.x + by.x, at.y + by.y};
}

// Line pitch of the selection panel's cost lines.
constexpr std::int32_t kPanelLinePitch = 13;
// Turns shown when the colony has no industry.
constexpr std::int32_t kBuildTimeNever = sim::kNoTurns;

// A style in the screen's colours with the one-pixel black outline.
render::TextStyle make_style(const render::FontSet& fonts, std::size_t font, const Colours& colours) {
    render::TextStyle ts;
    ts.font = font;
    ts.colours = colours;
    ts.outline_style = 1;
    ts.outline_colour = kShadow;
    static_cast<void>(fonts);  // the font's own horizontal spacing is what the captures show
    return ts;
}

// Left aligned; a text wider than `width` is squeezed: blanks, letter spacing, then the next smaller font. `cut`: what
// is too wide even then ends at the edge (names of a mod; the original has none so long).
void draw_left(Surface& surface, const render::FontSet& fonts, render::TextStyle ts, render::Point at,
               std::string_view text, std::int32_t width, bool cut = false) {
    const render::ClipRect edge{0, 0, at.x + width, surface.height() - 1};  // the outline is one pixel wider
    render::draw_squeezed_text(surface.pixels(), fonts, ts, at, text, width, cut ? &edge : nullptr);
}

// One line centred on `centre`, squeezed into `width`.
void draw_centred(Surface& surface, const render::FontSet& fonts, render::TextStyle ts, std::int32_t centre,
                  std::int32_t top, std::string_view text, std::int32_t width) {
    ts = render::squeezed_style(fonts, ts, text, width);
    const std::int32_t w = render::text_width(fonts, ts, text);
    render::draw_text(surface.pixels(), fonts, ts, {centre - w / 2, top}, text, nullptr);
}

// The title over the build list. The original prints it as a paragraph that has to fit one line (0x1031C6), so a long
// one is squeezed until the line does not break any more, which leaves it a little wider than the queue's names
// (#1757).
void draw_title(Surface& surface, const render::FontSet& fonts, const std::string& title, render::Point top_centre,
                std::int32_t width) {
    render::TextStyle ts = make_style(fonts, kTitleFont, kBright);
    render::ParagraphStyle ps;
    ps.font = ts.font;
    ps.outline_style = ts.outline_style;
    ps.hspace = ts.hspace;
    ps.space_width = ts.space_width;
    const render::ParagraphStyle fitted = render::squeeze_paragraph(fonts, ps, title, width, kTitleHeight, true).style;
    const std::int32_t down = (fonts.faces[ts.font].height - fonts.faces[fitted.font].height) / 2;
    ts.font = fitted.font;
    ts.outline_style = fitted.outline_style;
    ts.hspace = fitted.hspace;
    ts.space_width = fitted.space_width;
    render::draw_text(surface.pixels(), fonts, ts,
                      {top_centre.x - render::text_width(fonts, ts, title) / 2, top_centre.y + down}, title, nullptr);
}

// Darkens a rectangle to half.
void darken(Surface& surface, const render::Rect& r) {
    const render::BlendTable* table = surface.blend_table();
    if (table == nullptr) {
        return;
    }
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
            const std::uint8_t old = surface.pixels().at({x, y});
            surface.pixels().put({x, y}, table->apply(0, old));
        }
    }
}

// The original's interlaced gray scale of the off page: every pixel becomes a step of a ramp by the brightness of its
// colour in the palette at that time (red + green + half of blue, 6-bit values, scaled to 0 .. levels - 1); even rows
// use 9 steps from palette index 0xF6, odd rows 10 steps from 0xF4. The frame's own palette then shows the ramp
// (docs/re/build-screen.md "Landscape").
void interlaced_gray(Surface& surface) {
    constexpr std::int32_t kMaxBrightness = 158;
    const formats::Vga6Palette& palette = surface.palette();
    std::array<std::uint8_t, 256> even{};
    std::array<std::uint8_t, 256> odd{};
    for (std::size_t i = 0; i < 256; ++i) {
        const auto lum =
            static_cast<std::int32_t>(static_cast<std::uint8_t>(palette[i].r + palette[i].g + palette[i].b / 2));
        even[i] = static_cast<std::uint8_t>(0xF6 + (9 * lum) / kMaxBrightness);
        odd[i] = static_cast<std::uint8_t>(0xF4 + (10 * lum) / kMaxBrightness);
    }
    for (std::int32_t y = 0; y < surface.height(); ++y) {
        const auto& table = (y % 2 == 0) ? even : odd;
        for (std::uint8_t& value : surface.pixels().row(y)) {
            value = table[value];
        }
    }
}

// The colony's landscape on black: the backdrop with its palette part (the colony screen's stars are not drawn here).
void draw_landscape(Surface& surface, const ColonyScreenArt& colony) {
    surface.clear_clip();
    surface.fill(0);
    surface.set_palette(colony.base_palette);
    surface.set_blend_colours(colony.blend_colours);
    if (colony.backdrop_palette) {
        surface.apply(*colony.backdrop_palette);
    }
    draw_landscape_pictures(surface, {colony.backdrop.get(), colony.wide_backdrop.get(), colony.high_sky.get()},
                            colony.places.landscape());
}

}  // namespace

// E string numbers of the special queue codes (-2 .. -17).
std::size_t build_item_name_string(std::int16_t code) noexcept {
    switch (code) {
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

// Help records: the buildings' own, else those of the special items.
int build_item_help_record(std::int16_t code) noexcept {
    if (code >= 1 && code <= 0x30) {
        return sim::kBuildingHelpRecord[static_cast<std::size_t>(code)];
    }
    switch (code) {
        case -4:
            return 6;
        case -5:
            return 8;
        case -6:
            return 7;
        case -7:
            return 166;
        case -11:
            return 189;
        case -12:
            return 41;
        case -15:
            return 69;
        case -17:
            return 109;
        default:
            return -1;
    }
}

// See the header.
std::int32_t build_time_turns(std::int32_t cost, std::int32_t industry) noexcept {
    if (industry >= cost) {
        return 1;
    }
    if (industry <= 0) {
        return kBuildTimeNever;
    }
    return cost / industry + 1;
}

std::int32_t shown_build_time(const sim::BuildScreenView& view, std::int32_t cost) noexcept {
    return view.real_build_time ? sim::turns_to_build(cost, 0, view.industry - view.industry_upkeep)
                                : build_time_turns(cost, view.industry);
}

std::int32_t shown_turns_left(const sim::BuildScreenView& view, std::int32_t cost) noexcept {
    // 1.31 counts a bought item as paid in full. With the rule it is what stands stored and paid, as for production
    // left over from a gone item: a building whose older one was sold since costs more again (#2022).
    if (view.blackout && cost > 0) {
        return sim::kNoTurns;  // as every item there that is not bought
    }
    if (view.bought != 0 && !view.bought_locked) {
        return 1;
    }
    return sim::turns_to_build(cost, view.progress + view.bought, view.industry - view.industry_upkeep);
}

std::string BuildScreenTexts::e_string(std::size_t number) const {
    if (e) {
        if (auto s = e->at(number)) {
            return std::string{*s};
        }
    }
    return {};
}

std::string BuildScreenTexts::h_string(std::size_t number) const {
    if (h) {
        if (auto s = h->at(number)) {
            return std::string{*s};
        }
    }
    return {};
}

// Name of a code by its range: building, ship in the queue (-100 ..), design slot (-50 ..), special item.
std::string BuildScreenTexts::item_name(const sim::BuildScreenView& view, std::int16_t code) const {
    if (code >= 1 && code <= 0x30) {
        const std::size_t index = sim::kBuildingNameBase + static_cast<std::size_t>(code);
        return tech && index < tech->size() ? (*tech)[index] : std::string{};
    }
    if (code <= -100) {
        for (const auto& [c, name] : view.ship_names) {
            if (c == code) {
                const sim::QueueShip* ship = find_ship(view.queue_ships, code);
                return ship == nullptr || ship->refit ? name : queued.of_record(ship->design[kShipKindByte], name);
            }
        }
        return {};
    }
    if (code <= -50) {
        const auto slot = static_cast<std::size_t>(-50 - code);
        return slot < view.design_names.size() ? view.design_names[slot] : std::string{};
    }
    if (const std::string_view own = queued.of_item(code); !own.empty()) {
        return std::string{own};
    }
    const std::size_t special = build_item_name_string(code);
    return special != 0 ? e_string(special) : std::string{};
}

std::string BuildScreenTexts::queue_name(const sim::BuildScreenView& view, std::int16_t code) const {
    const std::string name = item_name(view, code);
    for (const sim::QueueShip& s : view.queue_ships) {
        if (s.code == code && s.refit) {
            return std::format("{} {}", e_string(kRefitShipWord), name);
        }
    }
    return name;
}

std::string BuildScreenTexts::record_name(const sim::QueueShip& ship) const {
    switch (ship.code) {
        case sim::kQueueColonyShip:
            return support.colony;
        case sim::kQueueOutpostShip:
            return support.outpost;
        case sim::kQueueTransport:
            return support.transport;
        default:
            break;
    }
    std::string name;
    for (std::size_t i = 0; i < kShipNameBytes && ship.design[i] != 0; ++i) {
        name.push_back(static_cast<char>(ship.design[i]));
    }
    // The view makes the simple design of the largest class (fix.design.largest_class_simple) without its name.
    if (name.empty() && ship.code == sim::kQueueLargestHull) {
        return largest_class;
    }
    return name;
}

// A new ship item reads as the ship record it becomes, with the name of a mod in place of that of the data.
std::string BuildScreenTexts::queue_name(const sim::BuildScreenView& view, const BuildQueueEditor::Queue& queue,
                                         std::size_t slot,
                                         const std::optional<std::vector<std::int16_t>>& made_before) const {
    const std::int16_t code = queue[slot];
    const sim::QueueShip* ship = find_ship(view.new_ships, code);
    if (ship == nullptr) {
        return queue_name(view, code);
    }
    const std::string name = record_name(*ship);
    // By the item, not by the design: it is the code that was clicked.
    const std::uint8_t kind = code == sim::kQueueColonyShip    ? 1
                              : code == sim::kQueueTransport   ? 2
                              : code == sim::kQueueOutpostShip ? 4
                                                               : 0;
    if (!view.numbered_ships) {
        return queued.of_record(kind, name);
    }
    // The counter of the hull class, one more for every new ship of it before this one.
    const std::size_t hull = std::min<std::size_t>(ship->design[kShipHullByte], view.ship_numbers.size() - 1);
    std::int32_t number = view.ship_numbers[hull];
    const auto count = [&](std::int16_t before) {
        const sim::QueueShip* other = find_ship(view.new_ships, before);
        number += other != nullptr && other->design[kShipHullByte] == hull ? 1 : 0;
    };
    if (made_before) {
        std::ranges::for_each(*made_before, count);
    } else {
        std::for_each_n(queue.begin(), slot, count);
    }
    for (const std::size_t format : {kShipNameFormat, kShipNameFormatShort}) {
        std::string numbered =
            format_game_text(e_string(format), std::array<FormatArg, 2>{std::string_view{name}, number});
        if (numbered.size() <= kLongestShipName) {
            return queued.of_record(kind, numbered);
        }
    }
    return queued.of_record(kind, name);
}

std::string BuildScreenTexts::planet_name(const sim::BuildScreenView& view) const {
    const std::string place = view.planet_numeral == "I" ? h_string(kPrimeWord) : view.planet_numeral;
    return std::format("{} {}", view.star_name, place);
}

std::vector<std::int16_t> build_building_list(const BuildScreenTexts& texts, const sim::BuildScreenView& view) {
    std::vector<std::int16_t> rest = view.building_ids;
    std::ranges::stable_sort(rest, [&](std::int16_t a, std::int16_t b) {
        return std::strcmp(texts.item_name(view, a).c_str(), texts.item_name(view, b).c_str()) < 0;
    });
    std::vector<std::int16_t> out{sim::kQueueTradeGoods, sim::kQueueHousing};
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

std::vector<sim::BuildListEntry> build_ship_list(const sim::BuildScreenView& view, const BuildQueueEditor& editor) {
    std::vector<sim::BuildListEntry> out;
    if (view.building11_listed && editor.building11_listed()) {
        out.push_back({sim::kColonyBaseBuilding, false});
    }
    out.insert(out.end(), view.ships.begin(), view.ships.end());
    return out;
}

Expected<std::shared_ptr<const BuildScreenArt>, std::string> load_build_screen_art(Assets& assets,
                                                                                   const sim::ColonyView& colony_view,
                                                                                   const sim::BuildScreenView& view,
                                                                                   bool from_colonies_list) {
    auto art = std::make_shared<BuildScreenArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            OPENMOO2_LOG_WARN("ui", "build screen: not loaded: {}", what);
            error = std::format("build screen: {}", what);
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
    auto colony = load_colony_screen_art(assets, colony_view);
    if (!colony) {
        OPENMOO2_LOG_WARN("ui", "build screen: colony art not loaded: {}", colony.error());
        return Unexpected<std::string>{std::format("build screen: {}", colony.error())};
    }
    art->colony = *colony;
    art->blend_colours = (*colony)->blend_colours;
    // The frame, buttons and pictures; every failure is collected and the first one reported.
    if (from_colonies_list) {
        if (auto p = assets.picture(kColoniesListArchive, 0)) {
            art->opener_palette = (*p)->palette;
        } else {
            fail(p.error());
        }
    }
    if (auto p = assets.picture(kBuildArchive, kFrameEntry)) {
        art->frame_palette = (*p)->palette;
    } else {
        fail(p.error());
    }
    art->frame = load(kBuildArchive, kFrameEntry);
    art->cancel = load(kBuildArchive, kCancelEntry);
    art->cancel_pressed = load(kBuildArchive, kCancelEntry, 1);
    art->auto_build = load(kBuildArchive, kAutoEntry, 0);
    art->auto_build_on = load(kBuildArchive, kAutoEntry, 1);
    art->ok = load(kBuildArchive, kOkEntry);
    art->ok_pressed = load(kBuildArchive, kOkEntry, 1);
    art->refit = load(kBuildArchive, kRefitEntry);
    art->refit_pressed = load(kBuildArchive, kRefitEntry, 1);
    art->design = load(kBuildArchive, kDesignEntry);
    art->design_pressed = load(kBuildArchive, kDesignEntry, 1);
    Surface shown;  // for its colours
    shown.set_palette((*colony)->base_palette);
    if (art->frame_palette) {
        shown.apply(*art->frame_palette);
    }
    const formats::Vga6Palette colours = shown.palette();
    art->fill = respelled(art->design, nullptr, button_word(ButtonWordKind::build_fill), &colours);
    art->fill_pressed =
        respelled(art->design, art->design_pressed, button_word(ButtonWordKind::build_fill_held), &colours);
    art->repeat = load(kBuildArchive, kRepeatEntry, 0);
    art->repeat_on = load(kBuildArchive, kRepeatEntry, 1);
    art->trade_goods_picture = load("COLONY2.LBX", 7);
    art->spy_picture = load("RACEICON.LBX", static_cast<std::size_t>(colony_view.owner_race) * 13 + 11);
    if (auto f = assets.fonts()) {
        art->fonts = *f;
    } else {
        fail(f.error());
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
    if (auto t = assets.shown_tech_names()) {
        art->texts.tech = *t;
    } else {
        fail(t.error());
    }
    if (const auto own = assets.tech_names(); own && kLargestHullName < (*own)->size()) {
        art->texts.largest_class = (**own)[kLargestHullName];
    }
    if (auto names = assets.support_ship_names()) {
        art->texts.support = std::move(*names);
        art->texts.queued = assets.queued_ship_names();
    } else {
        fail(names.error());
    }
    // Descriptions of every item the screen can show: the lists and the queue.
    const auto describe = [&](std::int16_t code) {
        if (art->descriptions.contains(code)) {
            return;
        }
        if (code == sim::kQueueTradeGoods || code == sim::kQueueHousing) {
            const int entry = code == sim::kQueueTradeGoods ? kMainTextTradeGoods : kMainTextHousing;
            if (auto t = assets.main_text(static_cast<std::size_t>(entry))) {
                art->descriptions.emplace(code, *t);
            }
            return;
        }
        const int record = build_item_help_record(code);
        if (record >= 0) {
            if (auto t = assets.help_text(static_cast<std::size_t>(record))) {
                art->descriptions.emplace(code, *t);
            }
        }
    };
    describe(sim::kQueueTradeGoods);
    describe(sim::kQueueHousing);
    for (const std::int16_t id : view.building_ids) {
        describe(id);
    }
    describe(sim::kColonyBaseBuilding);
    for (const sim::BuildListEntry& e : view.ships) {
        describe(e.code);
    }
    for (const std::int16_t q : view.queue) {
        describe(q);
    }
    const auto icon = [&](std::uint8_t colour, std::uint8_t picture) {
        const std::size_t entry = refit_ship_entry(colour, picture);
        if (art->ship_icons.contains(entry)) {
            return;
        }
        if (auto sprite = assets.sprite("SHIPS.LBX", entry)) {
            art->ship_icons.emplace(entry, std::make_shared<const render::Sprite>(ship_icon_sprite(**sprite)));
        }
    };
    for (const sim::RefitDesign& d : view.refit_designs) {
        if (d.named) {
            icon(view.viewer_colour, d.record[0x5C]);
        }
    }
    for (const sim::QueueShip& s : view.queue_ships) {
        icon(s.colour, s.picture);
    }
    if (std::ranges::find(view.ships, sim::kQueueLargestHull, &sim::BuildListEntry::code) != view.ships.end()) {
        if (const sim::QueueShip* largest = find_ship(view.new_ships, sim::kQueueLargestHull)) {
            icon(view.viewer_colour, largest->picture);
        }
    }
    for (const std::uint8_t n : {kPictureColonyShip, kPictureOutpostShip, kPictureTransport, kPictureFreighter}) {
        icon(view.viewer_colour, n);
    }
    // Building pictures of the grid box: the building's sprite of the cell (5, 5) (the housing item uses a house).
    // ... and the satellites' pictures of the colony screen.
    const auto building = [&](std::int16_t code, int id) {
        if (art->item_buildings.contains(code) || art->item_pictures.contains(code)) {
            return;
        }
        const auto satellite = colony_satellite_picture(static_cast<std::uint8_t>(id));
        if (satellite && code != sim::kQueueHousing) {  // the houses stand in the place of a satellite's building
            art->item_pictures.emplace(code, load("COLONY.LBX", kSatellitePictures + *satellite));
            return;
        }
        const int idv = id - 1;
        const std::size_t entry = static_cast<std::size_t>(idv % 10) * 36 + kItemBuildingFrame;
        if (auto sprite = assets.sprite(std::format("BLDG{}.LBX", idv / 10), entry)) {
            // Ship pictures of the refit popups, the queue's ships and the automatic designs, in gray.
            art->item_buildings.emplace(code, *sprite);
        }
    };
    building(sim::kQueueHousing, kItemHouseId);
    for (const std::int16_t id : view.building_ids) {
        building(id, id);
    }
    building(sim::kColonyBaseBuilding, sim::kColonyBaseBuilding);
    for (const std::int16_t q : view.queue) {
        if (q >= 1 && q <= 0x30) {
            building(q, q);
        }
    }
    const auto android = load("RACEICON.LBX", kAndroidPicture);
    for (const std::int16_t pop : {std::int16_t{-4}, std::int16_t{-5}, std::int16_t{-6}}) {
        art->item_pictures.emplace(pop, android);
    }
    if (view.design_buttons && view.refit_known) {
        if (auto refit = load_refit_popup_art(assets, view)) {
            art->refit_popups = *refit;
        } else {
            OPENMOO2_LOG_DEBUG("ui", "build screen: refit popups not loaded: {}", refit.error());
            fail(refit.error());
        }
    }
    if (auto confirm = load_confirm_box_art(assets)) {
        art->confirm = *confirm;
    } else {
        fail(confirm.error());
    }
    if (auto notice = load_notice_box_art(assets)) {
        art->notice = *notice;
    } else {
        fail(notice.error());
    }
    OPENMOO2_LOG_DEBUG(
        "ui", "build screen art of colony {}: {} buildings, {} ship entries, {} descriptions, {} ship pictures",
        view.colony, view.building_ids.size(), view.ships.size(), art->descriptions.size(), art->ship_icons.size());
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const BuildScreenArt>{std::move(art)};
}

namespace {

// The design under the pointer in DESIGN mode blinks: 30 timer ticks of 1/18.2 s bright, 30 dim.
bool design_blink(std::uint32_t frame) {
    return !access_look().calm && std::uint64_t{frame} * 910 / 3000 / 30 % 2 != 0;
}

// The style of a list's lines. In the original's size its own rules choose the font.
render::TextStyle list_style(const BuildScreenArt& art, const BuildLayout& layout, const BuildListPlace& place,
                             std::span<const std::string> names) {
    return build_list_style(*art.fonts, make_style(*art.fonts, 4, kBright), place, names, !layout.original());
}
std::vector<std::string> building_names(const BuildScreenArt& art, const sim::BuildScreenView& view,
                                        std::span<const std::int16_t> buildings) {
    std::vector<std::string> names;
    for (const std::int16_t code : buildings) {
        names.push_back(art.texts.item_name(view, code));
    }
    return names;
}
std::vector<std::string> ship_names(const BuildScreenArt& art, const sim::BuildScreenView& view,
                                    std::span<const sim::BuildListEntry> ships) {
    std::vector<std::string> names;
    for (const sim::BuildListEntry& entry : ships) {
        if (entry.code != sim::kQueueGap) {
            names.push_back(art.texts.item_name(view, entry.code));
        }
    }
    return names;
}

// How high the capitals of a list are, without the room of the font below them.
std::int32_t capital_height(const BuildScreenArt& art, const BuildLayout& layout, const BuildListPlace& place,
                            std::span<const std::string> names) {
    if (!art.fonts) {
        return place.pitch;
    }
    std::int32_t high = 0;
    for (const render::GlyphPixel& p : art.fonts->faces[list_style(art, layout, place, names).font].glyphs['H']) {
        high = std::max<std::int32_t>(high, p.y + 1);
    }
    return high > 0 ? high : place.pitch;
}

// The two lists: buildings at the left, ships at the right.
void draw_lists(Surface& surface, const BuildScreenArt& art, const sim::BuildScreenView& view,
                const BuildScreenState& state, const BuildQueueEditor& editor, const BuildLayout& layout) {
    const render::FontSet& fonts = *art.fonts;
    const auto buildings = build_building_list(art.texts, view);
    {
        const BuildListPlace place = layout.buildings(buildings.size());
        const render::TextStyle fitted = list_style(art, layout, place, building_names(art, view, buildings));
        for (std::size_t i = 0; i < buildings.size(); ++i) {
            const std::int16_t code = buildings[i];
            // Items in the queue use the bright set, the others the dim one.
            render::TextStyle ts = fitted;
            ts.colours = editor.in_queue(code) ? kBright : kDim;
            draw_left(surface, fonts, ts, place.at(i), art.texts.item_name(view, code), place.width, !view.as_original);
        }
    }
    const auto ships = build_ship_list(view, editor);
    const BuildListPlace place = layout.ships(ships.size());
    const render::TextStyle fitted = list_style(art, layout, place, ship_names(art, view, ships));
    for (std::size_t i = 0; i < ships.size(); ++i) {
        if (ships[i].code == sim::kQueueGap) {
            continue;
        }
        // In DESIGN mode every design slot is bright, buildable or not (seen on the original).
        const bool design_slot = ships[i].code <= kDesignSlotFirst && ships[i].code > kDesignSlotFirst - 50;
        render::TextStyle ts = fitted;
        bool dim = ships[i].dim && !(state.design_mode && design_slot);
        if (state.design_mode && design_slot && state.hover_code == ships[i].code) {
            dim = design_blink(state.frame);
        }
        ts.colours = dim ? kDim : kBright;
        draw_left(surface, fonts, ts, place.at(i), art.texts.item_name(view, ships[i].code), place.width,
                  !view.as_original);
    }
}

// The slots the picked item takes: its own and the one of the repeat marker that belongs to it.
bool picked_slot(const BuildQueueEditor& editor, int slot) {
    const int picked = editor.picked();
    if (picked < 0) {
        return false;
    }
    const auto marker = [&](int k) {
        return k > 0 && k < sim::kQueueSlots && editor.queue()[static_cast<std::size_t>(k)] == sim::kQueueRepeat;
    };
    return slot == picked || (slot == picked - 1 && marker(picked)) || (slot == picked + 1 && marker(slot));
}

// The pointer is on the picked item (the original compares the item codes: a slot with the same item counts too), so
// that a click would delete it.
bool delete_shown(const BuildQueueEditor& editor, const BuildScreenState& state) {
    if (editor.picked() < 0 || state.queue_slot < 0) {
        return false;
    }
    for (int i = 0; i < sim::kQueueSlots; ++i) {
        if (picked_slot(editor, i) && editor.queue()[static_cast<std::size_t>(i)] == state.hover_code) {
            return true;
        }
    }
    return false;
}

// The seven queue slots, with the picked one outlined.
void draw_queue(Surface& surface, const BuildScreenArt& art, const sim::BuildScreenView& view,
                const BuildQueueEditor& editor, const BuildScreenState& state, const BuildLayout& layout) {
    const render::TextStyle ts = make_style(*art.fonts, 3, kBright);
    const bool deletes = delete_shown(editor, state);
    for (std::size_t i = 0; i < sim::kQueueSlots; ++i) {
        const std::int16_t code = editor.queue()[i];
        if (code == sim::kQueueEmpty) {
            continue;
        }
        const std::int32_t dy = layout.bottom_y() + kBuildQueueSlotPitch * static_cast<std::int32_t>(i);
        std::string name = art.texts.queue_name(view, editor.queue(), i, editor.made_before(static_cast<int>(i)));
        const bool picked = picked_slot(editor, static_cast<int>(i));
        if (picked && deletes) {
            name =
                format_game_text(art.texts.e_string(kDeleteFormat), std::array<FormatArg, 1>{std::string_view{name}});
        }
        draw_centred(surface, *art.fonts, ts, kBuildQueueCentreX + layout.landscape_x(), kBuildQueueTextTop + dy, name,
                     kBuildQueueTextWidth + layout.middle);
        if (picked) {  // over the name
            render::Rect r = kPickedOutlineBox;
            r.x += layout.panel_x();
            r.w += layout.middle;
            render::Framebuffer8& fb = surface.pixels();
            const std::uint8_t c = deletes ? kDeleteOutline : kPickedOutline;
            fb.fill_rect({r.x, r.y + dy, r.w, 1}, c);
            fb.fill_rect({r.x, r.y + dy + r.h - 1, r.w, 1}, c);
            fb.fill_rect({r.x, r.y + dy, 1, r.h}, c);
            fb.fill_rect({r.x + r.w - 1, r.y + dy, 1, r.h}, c);
        }
    }
}

// The panel of a repeat marker below its title: no price, and its name stands in the place of the picture (0xB3466).
void draw_marker_panel(Surface& surface, const BuildScreenArt& art, const std::string& name, std::int32_t dx) {
    const render::FontSet& fonts = *art.fonts;
    const render::TextStyle ts = make_style(fonts, 3, kBright);
    const std::string cost = art.texts.e_string(kCostToBuild);
    const std::string special = art.texts.e_string(kSpecialCost);
    render::draw_text(surface.pixels(), fonts, ts, {kBuildPanelX + dx, kBuildPanelTop + 2 * kPanelLinePitch},
                      format_game_text(art.texts.e_string(kSpecialCostFormat),
                                       std::array<FormatArg, 2>{std::string_view{cost}, std::string_view{special}}),
                      nullptr);
    render::draw_text(surface.pixels(), fonts, ts,
                      {kBuildSpyCentre.x + dx - render::text_width(fonts, ts, name) / 2, kBuildSpyCentre.y}, name,
                      nullptr);
}

// The selection panel: title, cost lines, picture and description of the item under the pointer (else slot 0).
void draw_selection(Surface& surface, const BuildScreenArt& art, const sim::BuildScreenView& view,
                    const BuildQueueEditor& editor, const BuildScreenState& state, const BuildLayout& layout) {
    const std::int16_t code = state.hover_code != BuildScreenState::kNoHover
                                  ? static_cast<std::int16_t>(state.hover_code)
                                  : editor.queue()[0];
    if (code == sim::kQueueEmpty || code == sim::kQueueGap) {
        return;
    }
    // An item of the queue that is a new ship shows as the ship it becomes.
    const bool in_queue = state.queue_slot >= 0 || state.hover_code == BuildScreenState::kNoHover;
    const std::size_t slot = state.queue_slot >= 0 ? static_cast<std::size_t>(state.queue_slot) : 0;
    const sim::QueueShip* fresh = in_queue ? find_ship(view.new_ships, code) : nullptr;
    // The line of the largest hull class tells about the design it would build.
    const sim::QueueShip* in_slot = code == sim::kQueueLargestHull && fresh == nullptr
                                        ? find_ship(view.new_ships, state.slot_holds != 0 ? state.slot_holds : code)
                                        : nullptr;
    const render::FontSet& fonts = *art.fonts;
    const std::int32_t dx = layout.panel_x();
    const std::int32_t panel_x = kBuildPanelX + dx;
    const std::int32_t title_width = kBuildPanelTitleWidth + layout.middle;
    const render::Point picture_centre = moved(kBuildSpyCentre, dx);
    std::int32_t line = 0;
    const auto line_y = [&]() { return kBuildPanelTop + kPanelLinePitch * line; };
    const std::string title =
        fresh != nullptr ? art.texts.queue_name(view, editor.queue(), slot, editor.made_before(static_cast<int>(slot)))
                         : art.texts.item_name(view, code);
    // 1.31 squeezes only some titles: a long name of these runs into the frame (0xB3328, #2423). Classic does the same.
    const bool runs_on =
        view.as_original && (fresh != nullptr || code <= kDesignSlotFirst || code == sim::kQueueTransport ||
                             code == sim::kQueueFreighters || code == sim::kQueueSpy);
    if (runs_on) {
        render::draw_text(surface.pixels(), fonts, make_style(fonts, 4, kBright), {panel_x, line_y()}, title, nullptr);
    } else {
        draw_left(surface, fonts, make_style(fonts, 4, kBright), {panel_x, line_y()}, title, title_width,
                  !view.as_original);
    }
    line += 2;
    if (code == sim::kQueueRepeat) {
        draw_marker_panel(surface, art, art.texts.item_name(view, code), dx);
        return;
    }
    if (in_slot != nullptr && view.largest_from_slot) {
        // 1.31 prints the name of the design over the name of the class: with a colony ship in the slot both are seen.
        const std::string_view own = art.texts.queued.of_item(in_slot->code);  // of a mod, for a support ship
        render::draw_text(surface.pixels(), fonts, make_style(fonts, 4, kBright), {panel_x, kBuildPanelTop},
                          own.empty() ? art.texts.record_name(*in_slot) : std::string{own}, nullptr);
    }
    // The cost lines: trade goods, housing and the spy use the large font; design slots and ships in the queue the
    // small one with a one-pixel gap and the wrapped-text printer; every other item the small one with its normal gap
    // (seen on the captures).
    const bool big_lines = code == sim::kQueueTradeGoods || code == sim::kQueueHousing || code == sim::kQueueSpy;
    const bool ship_item = (code <= kDesignSlotFirst && code > kDesignSlotFirst - 5) || code <= -100 ||
                           fresh != nullptr || in_slot != nullptr;
    render::TextStyle ts = make_style(fonts, big_lines ? 4 : 3, kBright);
    if (ship_item) {
        ts.hspace = 1;
    }
    const sim::BuildItemFacts* facts = view.find_facts(in_slot != nullptr ? in_slot->code : code);
    const std::int32_t cost = facts != nullptr ? facts->cost : 0;
    const auto put = [&](std::size_t format, std::int32_t value) {
        const std::string text = format_game_text(art.texts.e_string(format), std::array<FormatArg, 1>{value});
        if (ship_item) {  // the wrapped-text printer: a space advances by its glyph only
            draw_wrapped_text(surface, fonts, ts, {panel_x, line_y()}, title_width, 13, text, TextAlign::justified);
        } else {
            draw_left(surface, fonts, ts, {panel_x, line_y()}, text, title_width);
        }
        ++line;
    };
    put(kCostFormat, cost);
    if (code >= 1 && code <= 0x30 && facts != nullptr) {
        put(kUpkeepFormat, facts->upkeep);
    }
    put(kBuildTimeFormat, shown_build_time(view, cost));
    // "Turns left" only for the item the colony itself builds now.
    if (code == view.queue[0]) {
        put(kTurnsLeftFormat, shown_turns_left(view, cost));
    }
    if (code == kGravityGenerator) {
        const std::string word = art.texts.e_string(
            kPlanetGravityWords[std::min<std::size_t>(view.gravity, kPlanetGravityWords.size() - 1)]);
        draw_left(
            surface, fonts, ts, {panel_x, line_y()},
            format_game_text(art.texts.e_string(kGravityFormat), std::array<FormatArg, 1>{std::string_view{word}}),
            title_width);
    }
    if (code == sim::kQueueTradeGoods && art.trade_goods_picture) {
        surface.set_clip(kWholeScreen);
        surface.draw(*art.trade_goods_picture, moved(kBuildItemPictureAt, dx));
    }
    if (code == sim::kQueueSpy && art.spy_picture) {
        // Centred at (244, 56) (the original's centred draw: half the width and height off the point).
        surface.set_clip(kWholeScreen);
        surface.draw(*art.spy_picture,
                     {picture_centre.x - art.spy_picture->size.w / 2, picture_centre.y - art.spy_picture->size.h / 2});
    }
    // The automatic designs and the freighters: the ship picture of their number.
    {
        std::uint8_t n = 0;
        n = code == sim::kQueueColonyShip ? kPictureColonyShip : n;
        n = code == sim::kQueueOutpostShip ? kPictureOutpostShip : n;
        n = code == sim::kQueueTransport ? kPictureTransport : n;
        n = code == sim::kQueueFreighters ? kPictureFreighter : n;
        if (n != 0 && fresh == nullptr) {
            if (const auto icon = art.ship_icons.find(refit_ship_entry(view.viewer_colour, n));
                icon != art.ship_icons.end()) {
                surface.set_clip(kWholeScreen);
                surface.draw(*icon->second, {picture_centre.x - icon->second->size.w / 2,
                                             picture_centre.y - icon->second->size.h / 2});
            }
        }
    }
    // A building or the housing item: the building's picture, bottom centred in the box.
    if (const auto it = art.item_buildings.find(code); it != art.item_buildings.end()) {
        render::ClipRect window = kItemWindow;
        window.x1 += dx;
        window.x2 += dx;
        draw_product_building(surface, *it->second, moved(kItemBuildingBottom, dx), window);
    }
    if (const auto it = art.item_pictures.find(code); it != art.item_pictures.end() && it->second) {
        surface.set_clip(kWholeScreen);
        surface.draw(*it->second,
                     {picture_centre.x - it->second->size.w / 2, picture_centre.y - it->second->size.h / 2});
    }
    // A design slot or a ship in the queue: its small picture and the design data (cost = the item's cost here).
    {
        const std::array<std::uint8_t, 99>* record = nullptr;
        std::uint8_t colour = view.viewer_colour;
        if (fresh != nullptr) {
            record = &fresh->design;
        } else if (in_slot != nullptr) {
            record = &in_slot->design;
        } else if (code <= kDesignSlotFirst && code > kDesignSlotFirst - 5) {
            const sim::RefitDesign& d = view.refit_designs[static_cast<std::size_t>(kDesignSlotFirst - code)];
            record = d.named ? &d.record : nullptr;
        } else if (code <= -100) {
            for (const sim::QueueShip& s : view.queue_ships) {
                if (s.code == code) {
                    record = &s.design;
                    colour = s.colour;
                }
            }
        }
        if (record != nullptr) {
            if (const auto icon = art.ship_icons.find(refit_ship_entry(colour, (*record)[0x5C]));
                icon != art.ship_icons.end()) {
                surface.set_clip(kWholeScreen);
                surface.draw(*icon->second, {picture_centre.x - icon->second->size.w / 2,
                                             picture_centre.y - icon->second->size.h / 2});
            }
            std::array<std::uint8_t, 99> shown = *record;
            shown[0x5E] = static_cast<std::uint8_t>(cost & 0xFF);
            shown[0x5F] = static_cast<std::uint8_t>((cost >> 8) & 0xFF);
            surface.set_clip(kWholeScreen);
            const render::Point info = moved(kBuildInfoAt, dx);
            draw_design_info(surface, fonts, art.texts, shown, {info.x, info.y, kBuildInfoRoom.w, kBuildInfoRoom.h},
                             nullptr, kBright, !view.as_original);
        }
    }
    if (const auto it = art.descriptions.find(code); it != art.descriptions.end() && fresh == nullptr) {
        // Font 3 with one pixel between glyphs, lines 15 apart, justified (checked against captures).
        render::TextStyle text_style = make_style(fonts, 3, kBright);
        text_style.hspace = 1;
        draw_wrapped_text(surface, fonts, text_style, moved(kBuildDescriptionAt, dx),
                          kBuildDescriptionWidth + layout.middle, fonts.faces[3].height + fonts.faces[3].vspace,
                          it->second, TextAlign::justified);
    }
}

// The buttons; REFIT and DESIGN only while no popup is open.
void draw_buttons(Surface& surface, const BuildScreenArt& art, const sim::BuildScreenView& view,
                  const BuildQueueEditor& editor, const BuildScreenState& state, const BuildLayout& layout) {
    surface.clear_clip();
    const auto put = [&](const std::shared_ptr<const render::Sprite>& s, render::Point at) {
        if (s) {
            surface.draw(*s, moved(at, layout.buttons()));
        }
    };
    // A held button: its pressed picture has holes, so it is drawn over the normal one. The REPEAT BUILD and DESIGN
    // modes do not show on their buttons, only AUTO BUILD has an "on" picture.
    const auto button = [&](BuildButton b, const auto& normal, const auto& pressed, render::Point at) {
        put(normal, at);
        if (state.pressed == b) {
            put(pressed, at);
        }
    };
    button(BuildButton::autobuild, editor.autobuild() ? art.auto_build_on : art.auto_build, art.auto_build_on,
           kBuildAutoAt);
    button(BuildButton::repeat, art.repeat, art.repeat_on, kBuildRepeatAt);
    button(BuildButton::cancel, art.cancel, art.cancel_pressed, kBuildCancelAt);
    button(BuildButton::ok, art.ok, art.ok_pressed, kBuildOkAt);
    if (view.design_buttons && !state.popup_open) {
        button(BuildButton::refit, art.refit, art.refit_pressed, kBuildRefitAt);
        const bool fill = state.fill && art.fill;
        button(BuildButton::design, fill ? art.fill : art.design, fill ? art.fill_pressed : art.design_pressed,
               kBuildDesignAt);
    }
}

// The quiet line under the ship list, in the middle of its panel and a little above the rail below it, as far as the
// list leaves room (#1053, Remake).
void draw_fill_line(Surface& surface, const BuildScreenArt& art, const sim::BuildScreenView& view,
                    const BuildQueueEditor& editor, const BuildScreenState& state, const BuildLayout& layout) {
    if (state.fill_line.empty() || state.popup_open || !art.fonts) {
        return;
    }
    draw_quiet_line(surface, *art.fonts, state.fill_line, fill_line_place(layout, build_ship_list(view, editor).size()),
                    kFillLineLift);
}

}  // namespace

render::Rect fill_line_place(const BuildLayout& layout, std::size_t rows) noexcept {
    constexpr std::int32_t kInset = 2;  // the list stands that much left of the panel's middle
    const BuildListPlace place = layout.ships(rows);
    const std::int32_t top = place.at(0).y + place.pitch * static_cast<std::int32_t>(rows);
    return {place.x + kInset, top, place.width, kBuildShipListBottom + layout.rows - top};
}

// The whole screen: the colony's landscape in gray under the frame, then lists, queue, panel and buttons.
void draw_build_screen(Surface& surface, const BuildScreenArt& art, const sim::BuildScreenView& view,
                       const BuildQueueEditor& editor, const BuildScreenState& state, const BuildLayout& layout,
                       const render::Sprite* wide_frame, const ColonyScreenArt* wide_ground) {
    // On a larger canvas the colony's layers are the colony screen's own, at the landscape's place of this screen.
    std::shared_ptr<const ColonyScreenArt> made;
    if (wide_ground == nullptr && !layout.original()) {
        made = colony_landscape_art(*art.colony, layout.landscape());
        wide_ground = made.get();
    }
    const ColonyScreenArt& colony = wide_ground != nullptr ? *wide_ground : *art.colony;
    // The colony screen's landscape layers first (backdrop and buildings; no stars, no satellites) in the colony's
    // palette ...
    draw_landscape(surface, colony);
    surface.set_pointer_images(colony.pointer_images);
    // After the design screen the original has made the tables of the colony's own palette (0xBF55A).
    if (state.redrawn && art.frame_palette) {
        surface.blend_with(*art.frame_palette);
    } else if (!state.redrawn && !state.after_design && art.opener_palette) {
        surface.blend_with(*art.opener_palette);
    }
    draw_colony_roads(surface, colony);
    draw_colony_buildings(surface, colony);
    // ... turned into an interlaced gray ramp, then the frame's own 256 colours replace the palette (they colour the
    // ramp), the queue box is darkened and the frame laid over it.
    interlaced_gray(surface);
    if (art.frame_palette) {
        surface.apply(*art.frame_palette);
    }
    surface.clear_clip();
    render::Rect dark = kBuildDarkRect;
    dark.x += layout.panel_x();
    dark.y += layout.bottom_y();
    dark.w += layout.middle;
    darken(surface, dark);
    if (wide_frame != nullptr) {
        surface.draw(*wide_frame, {0, 0});
    } else if (art.frame) {
        surface.draw(*art.frame, {0, 0});
    }
    const std::string title = format_game_text(art.texts.e_string(kTitleFormat),
                                               std::array<FormatArg, 1>{std::string_view{art.texts.planet_name(view)}});
    draw_title(surface, *art.fonts, title,
               {kBuildTitleCentreX + layout.landscape_x(), kBuildTitleTop + layout.bottom_y()},
               kBuildTitleWidth + layout.middle);
    draw_lists(surface, art, view, state, editor, layout);
    draw_queue(surface, art, view, editor, state, layout);
    draw_selection(surface, art, view, editor, state, layout);
    draw_buttons(surface, art, view, editor, state, layout);
    draw_fill_line(surface, art, view, editor, state, layout);
}

// See the header.
BuildScreen::BuildScreen(sim::BuildScreenView view, std::shared_ptr<const BuildScreenArt> art, Commit commit, Buy buy,
                         Switch other_colony, OpenDesign open_design)
    : view_(std::move(view)),
      art_(std::move(art)),
      commit_(std::move(commit)),
      buy_(std::move(buy)),
      other_colony_(std::move(other_colony)),
      open_design_(std::move(open_design)),
      editor_(view_) {
    OPENMOO2_LOG_DEBUG("ui", "build screen opens: colony {}, {} ship entries, design buttons {}", view_.colony,
                       view_.ships.size(), view_.design_buttons);
}

void BuildScreen::offer_fill(bool now, std::string line) {
    state_.fill = now && fill_ && art_ && art_->fill && view_.design_buttons;
    fill_line_ = fill_ && view_.design_buttons ? std::move(line) : std::string{};
    state_.fill_line = on_design_ ? fill_line_ : std::string{};
}

// The free designs get their ships; the mode of the button ends, as with any other button.
bool BuildScreen::press_fill() {
    if (!fill_ || !view_.design_buttons) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: the free designs are filled", view_.colony);
    state_.design_mode = false;
    fill_();
    return true;
}

// The layout and the larger frame follow the canvas.
void BuildScreen::canvas_changed() {
    layout_ = BuildLayout::for_canvas({canvas_width(), canvas_height()});
    ground_from_ = nullptr;
    wide_frame_ =
        !layout_.original() && art_ && art_->frame ? make_wide_build_frame(*art_->frame, layout_) : render::Sprite{};
}

// See the header.
Transition BuildScreen::cancel() {
    if (state_.design_mode || editor_.repeat_mode() || editor_.picked() >= 0) {
        OPENMOO2_LOG_DEBUG("ui", "build screen: cancel leaves the mode (design {}, repeat {}, picked slot {})",
                           state_.design_mode, editor_.repeat_mode(), editor_.picked());
        state_.design_mode = false;
        editor_.stop_repeat();
        editor_.drop_pick();
        return Transition::stay();
    }
    if (editor_.refits_in_queue() && !view_.refit_kept) {  // else nothing is lost
        OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: asks before cancelling an ordered refit", view_.colony);
        return ask(kRefitCancelQuestion, [this](bool yes) {
            if (yes) {
                finish(false);
            }
        });
    }
    finish(false);
    return Transition::stay();
}

// A window over this screen, placed like every box of it.
Transition BuildScreen::open_over(std::unique_ptr<Screen> window) {
    covered_ = true;
    return placed(Transition::push(std::move(window)));
}

// A box over the wide screen stands over the middle panel, as it does over the original's.
Transition BuildScreen::placed(Transition t) const {
    if (t.next && !t.next->opaque()) {
        t.next->set_frame_shift(layout_.box_shift());
        t.next->set_frame_place(
            [](render::Size below) { return render::Point{BuildLayout::for_canvas(below).box_shift(), 0}; },
            largest_canvas());
    }
    return t;
}

// The first event or tick after a window over this screen closed.
void BuildScreen::uncover() {
    state_.redrawn = state_.redrawn || covered_;
    covered_ = false;
    if (std::exchange(let_go_, false)) {
        editor_.decline_add();
    }
    if (std::exchange(refresh_due_, false) && refresh_) {
        refresh_(*this);
    }
}

// A YES / NO box with E string `e_string`; without its art the answer is yes.
Transition BuildScreen::ask(std::size_t e_string, std::function<void(bool)> answer) {
    if (!art_->confirm) {
        answer(true);
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: question {:#x} asked", e_string);
    return open_over(std::make_unique<ConfirmBoxScreen>(art_->confirm, art_->fonts, art_->texts.e_string(e_string),
                                                        std::move(answer)));
}

// Sends an order; a refused one leaves its notice for the next tick.
bool BuildScreen::send(const sim::SetBuildQueue& order) {
    if (!commit_) {
        return true;
    }
    if (const auto refused = commit_(order)) {
        OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: queue refused, notice {}; the screen stays open",
                           view_.colony, *refused);
        pending_notice_ = *refused;
        return false;
    }
    return true;
}

// BUY commits the queue and goes on with the screen: the picked line stays picked (docs/re/original-bugs.md R105,
// #719).
Transition BuildScreen::buy() {
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: key 'b': BUY, picked slot {}", view_.colony, editor_.picked());
    // A refit of this visit in the first place is ordered with the YES only: after NO or a notice CANCEL still gives
    // the ship back.
    const bool with_yes = buy_with_ && editor_.first_waits();
    if (!with_yes && !send(editor_.buy_command())) {
        return Transition::stay();
    }
    refresh_due_ = true;
    Transition t = placed(with_yes ? buy_with_(editor_.buy_command()) : buy_(view_.colony));
    covered_ = covered_ || t.next != nullptr;
    return t;
}

// Sends the queue (OK) or what CANCEL still has to send.
bool BuildScreen::finish(bool commit) {
    const std::optional<sim::SetBuildQueue> order = commit ? editor_.command() : editor_.cancel_command();
    if (order && !send(*order)) {
        if (commit) {
            return false;
        }
        pending_notice_.reset();  // CANCEL always leaves
    }
    leaving_ = true;
    OPENMOO2_LOG_DEBUG("ui", "build screen closes: colony {}, commit {}, order sent {}", view_.colony, commit,
                       order.has_value() && commit_ != nullptr);
    return true;
}

// Shows a waiting refusal notice, else closes when the screen is done.
Transition BuildScreen::tick() {
    uncover();
    if (pending_notice_ && art_ && art_->notice) {
        const std::size_t number = *pending_notice_;
        pending_notice_.reset();
        // It belongs to no line: the panel tells about the first item, as under a box that a key opened (#2348).
        state_.hover_code = BuildScreenState::kNoHover;
        state_.queue_slot = -1;
        OPENMOO2_LOG_DEBUG("ui", "build screen: message box {:#x}", number);
        return open_over(std::make_unique<NoticeBoxScreen>(art_->notice, art_->fonts, art_->texts.e_string(number)));
    }
    ++state_.frame;
    return leaving_ ? Transition::pop() : Transition::stay();
}

// The notice box of a refused edit.
Transition BuildScreen::notice(BuildNotice n) {
    if (n == BuildNotice::none || !art_ || !art_->notice) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: edit refused, reason {}", view_.colony, static_cast<int>(n));
    std::size_t number = 0;
    switch (n) {
        case BuildNotice::queue_full:
            number = 0x188;
            break;
        case BuildNotice::bought_locked:
            number = 0x23A;
            break;
        case BuildNotice::enough_bases:
            number = 0x232;
            break;
        case BuildNotice::not_buildable:
            number = 0x188;
            break;
        case BuildNotice::no_free_ship:
            number = 0x21A;
            break;
        case BuildNotice::no_refit:
            number = 0x244;
            break;
        case BuildNotice::refit_queue_full:
            number = 0x189;
            break;
        case BuildNotice::none:
            break;
    }
    return open_over(std::make_unique<NoticeBoxScreen>(art_->notice, art_->fonts, art_->texts.e_string(number)));
}

// The first REFIT popup: which ship.
Transition BuildScreen::open_refit() {
    if (!art_ || !art_->refit_popups) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: REFIT popup opens", view_.colony);
    pointer_stays_ = false;
    state_.design_mode = false;
    editor_.stop_repeat();
    popup_view_ = std::make_shared<const sim::BuildScreenView>(view_);
    return open_over(std::make_unique<RefitShipScreen>(
        popup_view_, art_->refit_popups, [this](std::size_t ship, bool pool) { return refit_chosen(ship, pool); }));
}

// The first popup chose a ship: the second lists the designs of its hull class; without one the original goes to the
// design screen at once.
Transition BuildScreen::refit_chosen(std::size_t ship, bool officer_to_pool) {
    const sim::RefitShip& s = popup_view_->refit_ships[ship];
    const bool any = std::ranges::any_of(popup_view_->refit_designs,
                                         [&](const sim::RefitDesign& d) { return d.named && d.hull == s.hull; });
    OPENMOO2_LOG_DEBUG("ui", "build screen: refit of ship slot {} chosen, officer to pool {}, a design of its hull {}",
                       s.ship, officer_to_pool, any);
    if (!any) {
        return own_design(ship, officer_to_pool);
    }
    return placed(Transition::replace(std::make_unique<RefitDesignScreen>(
        popup_view_, art_->refit_popups, ship,
        [this, ship, officer_to_pool](int slot) { return design_chosen(ship, officer_to_pool, slot); },
        [this, ship, officer_to_pool]() { return own_design(ship, officer_to_pool); })));
}

// The second popup chose a design: the refit item goes into the queue (the sim applies it at OK).
Transition BuildScreen::design_chosen(std::size_t ship, bool officer_to_pool, int slot) {
    const sim::RefitShip& s = popup_view_->refit_ships[ship];
    const sim::RefitDesign& d = popup_view_->refit_designs[static_cast<std::size_t>(slot)];
    OPENMOO2_LOG_DEBUG("ui", "build screen: refit of ship {} with design slot {} chosen", s.ship, slot);
    add_refit({.ship = s.ship,
               .design_slot = static_cast<std::uint8_t>(slot),
               .officer_to_pool = officer_to_pool,
               .design = std::nullopt},
              d.name, d.record, s.price[static_cast<std::size_t>(slot)]);
    return Transition::pop();
}

// The design screen takes the popup's place; BUILD there orders the refit with the design made on it.
Transition BuildScreen::own_design(std::size_t ship, bool officer_to_pool) {
    if (!open_refit_design_) {
        return Transition::pop();
    }
    const std::uint16_t record = popup_view_->refit_ships[ship].ship;
    OPENMOO2_LOG_DEBUG("ui", "build screen: refit of ship {} with an own design", popup_view_->refit_ships[ship].ship);
    Transition t = open_refit_design_(record, [this, record, officer_to_pool](const sim::DesignEditor& design) {
        add_refit({.ship = record, .design_slot = 0, .officer_to_pool = officer_to_pool, .design = design.spec()},
                  design.name(), design.record(), design.refit_price());
    });
    // Without a screen (an error, already logged) the popup closes.
    return t.next ? Transition::replace(std::move(t.next)) : Transition::pop();
}

// Puts a refit into the queue and into the view (name, price, picture) until OK sends it.
bool BuildScreen::add_refit(const sim::RefitOrder& order, const std::string& name,
                            const std::array<std::uint8_t, 99>& record, std::int32_t price) {
    if (editor_.add_refit(order) != BuildNotice::none) {
        OPENMOO2_LOG_DEBUG("ui", "build screen: refit of ship {} refused: the queue is full", order.ship);
        pending_notice_ = 0x189;
        return false;
    }
    // The queue shows the design's name now (the ship takes it) and the refit price as its cost.
    const auto code = static_cast<std::int16_t>(-(static_cast<int>(order.ship) + 100));
    std::erase_if(view_.ship_names, [&](const auto& p) { return p.first == code; });
    view_.ship_names.emplace_back(code, name);
    std::erase_if(view_.facts, [&](const sim::BuildItemFacts& f) { return f.code == code; });
    view_.facts.push_back({.code = code, .cost = price, .upkeep = 0});
    std::erase_if(view_.queue_ships, [&](const sim::QueueShip& q) { return q.code == code; });
    view_.queue_ships.push_back(
        {.code = code, .picture = record[0x5C], .colour = view_.viewer_colour, .refit = true, .design = record});
    if (const auto at = std::ranges::find(view_.refit_ships, order.ship, &sim::RefitShip::ship);
        at != view_.refit_ships.end()) {
        refitted_.push_back(std::move(*at));
        view_.refit_ships.erase(at);
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: refit of ship {} in the queue, price {}", order.ship, price);
    return true;
}

// The ships whose refit was taken out of the queue again can be chosen again, as they were.
void BuildScreen::give_back_refits() {
    if (!view_.refit_kept) {
        return;
    }
    std::erase_if(refitted_, [&](const sim::RefitShip& s) {
        const auto code = static_cast<std::int16_t>(-(static_cast<int>(s.ship) + 100));
        if (editor_.in_queue(code)) {
            return false;
        }
        OPENMOO2_LOG_DEBUG("ui", "build screen: refit of ship {} taken back, the ship stays as it was", s.ship);
        std::erase_if(view_.queue_ships, [&](const sim::QueueShip& q) { return q.code == code; });
        view_.refit_ships.insert(std::ranges::lower_bound(view_.refit_ships, s.ship, {}, &sim::RefitShip::ship), s);
        return true;
    });
}

// Puts the refits that wait for OK, and the new ships whose design slot has got another design, into a view that was
// read anew: the game does not know them yet, so their names, prices and pictures come from the view before.
void BuildScreen::keep_refits(sim::BuildScreenView& view) {
    for (const sim::QueueShip& s : view_.new_ships) {
        if (s.code <= BuildQueueEditor::kKeptDesignCode && editor_.holds(s.code)) {
            view.new_ships.push_back(s);
            if (const sim::BuildItemFacts* f = view_.find_facts(s.code)) {
                view.facts.push_back(*f);
            }
        }
    }
    for (const sim::QueueShip& q : view_.queue_ships) {
        const auto same = [&](const auto& other) { return other.code == q.code; };
        if (std::ranges::any_of(view.queue_ships, same)) {
            continue;
        }
        view.queue_ships.push_back(q);
        std::erase_if(view.refit_ships, [&](const sim::RefitShip& s) {
            const bool taken = s.ship == -(q.code + 100);
            if (const auto kept = std::ranges::find(refitted_, s.ship, &sim::RefitShip::ship);
                taken && kept != refitted_.end()) {
                *kept = s;  // with the prices of today's designs
            }
            return taken;
        });
        if (const sim::BuildItemFacts* f = view_.find_facts(q.code)) {
            view.facts.push_back(*f);
        }
        for (const auto& n : view_.ship_names) {
            if (n.first == q.code) {
                view.ship_names.push_back(n);
            }
        }
    }
}

// The items that wait for a design slot with another design now keep the old one, with its price and picture.
void BuildScreen::keep_designs(const sim::BuildScreenView& view) {
    for (std::size_t slot = 0; slot < view_.refit_designs.size(); ++slot) {
        const sim::RefitDesign& before = view_.refit_designs[slot];
        if (!before.named || before.record == view.refit_designs[slot].record) {
            continue;
        }
        const auto code = editor_.keep_design(static_cast<int>(slot), before.record);
        if (!code) {
            continue;
        }
        const auto item = static_cast<std::int16_t>(kDesignSlotFirst - static_cast<int>(slot));
        add_kept(*code, item, before.record);
    }
}

// See the header.
void BuildScreen::add_kept(std::int16_t code, std::int16_t item, const sim::DesignRecordBytes& design) {
    view_.new_ships.push_back(
        {.code = code, .picture = design[0x5C], .colour = view_.viewer_colour, .refit = false, .design = design});
    if (const sim::BuildItemFacts* f = view_.find_facts(item)) {
        view_.facts.push_back({.code = code, .cost = f->cost, .upkeep = f->upkeep});
    }
}

// See the header.
void BuildScreen::support_in_slot(std::int16_t code) {
    if (state_.slot_holds == 0) {
        const auto largest = std::ranges::find(view_.new_ships, sim::kQueueLargestHull, &sim::QueueShip::code);
        if (largest != view_.new_ships.end()) {
            const sim::DesignRecordBytes design = largest->design;
            if (const auto kept = editor_.keep_item(sim::kQueueLargestHull, design)) {
                add_kept(*kept, sim::kQueueLargestHull, design);
            }
        }
    }
    state_.slot_holds = code;
    brighten_largest(view_);
    editor_.set_ships(view_.ships);
}

// The support ship needs no yard, so the line of the largest class can be clicked now (0xB1715, #2128).
void BuildScreen::brighten_largest(sim::BuildScreenView& view) const {
    for (sim::BuildListEntry& entry : view.ships) {
        entry.dim = entry.dim && (state_.slot_holds == 0 || entry.code != sim::kQueueLargestHull);
    }
}

namespace {

// The pictures of designs that wait in the list but are in no slot any more are only in the art before.
std::shared_ptr<const BuildScreenArt> with_old_icons(std::shared_ptr<const BuildScreenArt> art,
                                                     const std::shared_ptr<const BuildScreenArt>& before) {
    const auto missing = [&](const auto& icon) { return !art->ship_icons.contains(icon.first); };
    if (!art || !before || std::ranges::none_of(before->ship_icons, missing)) {
        return art;
    }
    auto both = std::make_shared<BuildScreenArt>(*art);
    both->ship_icons.insert(before->ship_icons.begin(), before->ship_icons.end());
    return both;
}

}  // namespace

// See the header.
void BuildScreen::designs_changed(sim::BuildScreenView view, std::shared_ptr<const BuildScreenArt> art) {
    keep_designs(view);
    keep_refits(view);
    view_ = std::move(view);
    editor_.set_ships(view_.ships);
    art_ = with_old_icons(std::move(art), art_);
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: designs changed, edits stay", view_.colony);
}

void BuildScreen::bought(sim::BuildScreenView view, std::shared_ptr<const BuildScreenArt> art) {
    if (editor_.first_waits() && std::ranges::find(view.queue, editor_.queue().front()) == view.queue.end()) {
        OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: nothing bought, nothing ordered, the edits stay",
                           view_.colony);
        return;
    }
    brighten_largest(view);
    editor_.after_buy(view);
    if (view.refit_kept) {  // else BUY has ordered every refit
        const auto ordered = [&](int ship) { return !editor_.refit_waits(static_cast<std::int16_t>(-(ship + 100))); };
        std::erase_if(view_.queue_ships, [&](const sim::QueueShip& q) { return ordered(-(q.code + 100)); });
        std::erase_if(refitted_, [&](const sim::RefitShip& s) { return ordered(s.ship); });
        keep_refits(view);
    }
    view_ = std::move(view);
    art_ = with_old_icons(std::move(art), art_);
    if (state_.queue_slot >= 0) {  // a new ship of the list under the pointer has its number now
        const std::int16_t code = editor_.queue()[static_cast<std::size_t>(state_.queue_slot)];
        state_.queue_slot = code != sim::kQueueEmpty ? state_.queue_slot : -1;
        state_.hover_code = code != sim::kQueueEmpty ? code : BuildScreenState::kNoHover;
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: read anew after BUY", view_.colony);
}

void BuildScreen::queue_changed(sim::BuildScreenView view) {
    view_ = std::move(view);
    editor_ = BuildQueueEditor(view_);
    refitted_.clear();
    state_.hover_code = BuildScreenState::kNoHover;
    state_.queue_slot = -1;
    state_.design_mode = false;
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: queue replaced, edits start again", view_.colony);
}

// OK: asks about endless orders before other items, else commits.
Transition BuildScreen::on_ok() {
    auto question = settle_markers([this] { finish(true); });
    return question ? open_over(std::move(question)) : Transition::stay();
}

// See the header.
Transition BuildScreen::settle_endless(std::function<void()> done) {
    auto question = settle_markers(std::move(done));
    return question ? placed(Transition::replace(std::move(question))) : Transition::pop();
}

// See the header.
std::unique_ptr<Screen> BuildScreen::settle_markers(std::function<void()> done) {
    const int marker = editor_.first_marker_before_item();
    if (marker < 0 || !art_ || !art_->confirm) {
        done();
        return nullptr;
    }
    if (drop_endless_) {
        OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: endless orders before items are deleted without a question",
                           view_.colony);
        while (editor_.first_marker_before_item() >= 0) {
            editor_.delete_markers_before_items();
        }
        done();
        return nullptr;
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: asks about the endless order in slot {}", view_.colony, marker);
    return marker_question(marker, std::move(done));
}

// YES deletes markers and asks about the next one that still stands before an item; NO keeps the queue. `done` follows
// either way.
std::unique_ptr<Screen> BuildScreen::marker_question(int marker, std::function<void()> done) {
    const std::int16_t code = editor_.queue()[static_cast<std::size_t>(marker)];
    const std::string name = art_->texts.item_name(view_, code);
    const std::string text = format_game_text(art_->texts.e_string(0x3B),
                                              std::array<FormatArg, 2>{std::string_view{name}, std::string_view{name}});
    auto box = std::make_unique<ConfirmBoxScreen>(art_->confirm, art_->fonts, text, nullptr);
    box->set_follow_up([this, done = std::move(done)](bool yes) {
        if (yes) {
            editor_.delete_markers_before_items();
            if (const int next = editor_.first_marker_before_item(); next >= 0) {
                return placed(Transition::push(marker_question(next, done)));
            }
        }
        done();
        return Transition::stay();
    });
    return box;
}

// The button under a point.
BuildButton BuildScreen::button_at(render::Point at) const noexcept {
    const auto inside = [&](const std::shared_ptr<const render::Sprite>& s, render::Point origin) {
        return s && render::Rect{origin.x + layout_.buttons_x(), origin.y + layout_.bottom_y(), s->size.w, s->size.h}
                        .contains(at);
    };
    if (inside(art_->ok, kBuildOkAt)) {
        return BuildButton::ok;
    }
    if (inside(art_->cancel, kBuildCancelAt)) {
        return BuildButton::cancel;
    }
    if (view_.design_buttons && inside(art_->refit, kBuildRefitAt)) {
        return BuildButton::refit;
    }
    if (view_.design_buttons && inside(art_->design, kBuildDesignAt)) {
        return BuildButton::design;
    }
    if (inside(art_->auto_build, kBuildAutoAt)) {
        return BuildButton::autobuild;
    }
    return inside(art_->repeat, kBuildRepeatAt) ? BuildButton::repeat : BuildButton::none;
}

// A button was let go on itself.
Transition BuildScreen::release_button(BuildButton button) {
    static constexpr std::array<std::string_view, 7> kWords{"none",   "OK",    "cancel", "automatic build",
                                                            "repeat", "refit", "design"};
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: button {} ({})", view_.colony, static_cast<int>(button),
                       kWords[static_cast<std::size_t>(button)]);
    switch (button) {
        case BuildButton::ok:
            return on_ok();
        case BuildButton::cancel:
            return cancel();
        case BuildButton::refit:
            // Without the technologies the original answers with its notice, else the two popups open.
            return view_.refit_known ? open_refit() : notice(BuildNotice::no_refit);
        case BuildButton::design:
            if (state_.fill && press_fill()) {
                break;
            }
            state_.design_mode = true;
            pointer_stays_ = false;
            editor_.stop_repeat();
            break;
        case BuildButton::autobuild:
            editor_.toggle_autobuild();
            break;
        case BuildButton::repeat:
            state_.design_mode = false;
            pointer_stays_ = false;
            editor_.start_repeat();
            break;
        case BuildButton::none:
            break;
    }
    return Transition::stay();
}

namespace {

// Which list line or queue slot a point is on.
enum class BuildField : std::uint8_t { none, buildings, ships, queue };
struct BuildSpot {
    BuildField field = BuildField::none;
    std::size_t row = 0;
};

// The list or queue row at a screen point (it may lie behind the last entry).
BuildSpot spot_at(render::Point p, const BuildLayout& layout, std::size_t buildings, std::size_t ships) {
    if (const auto row = layout.buildings(buildings).entry_at(p)) {
        return {BuildField::buildings, *row};
    }
    if (const auto row = layout.ships(ships).entry_at(p)) {
        return {BuildField::ships, *row};
    }
    const std::int32_t slots = kBuildQueueSlotX + layout.panel_x();
    const std::int32_t down = p.y - kBuildQueueSlotTop - layout.bottom_y();
    if (p.x >= slots && p.x < slots + kBuildQueueSlotWidth + layout.middle && down >= 0 &&
        down % kBuildQueueSlotPitch < 22) {
        return {BuildField::queue, static_cast<std::size_t>(down / kBuildQueueSlotPitch)};
    }
    return {};
}

}  // namespace

// The item under the pointer, shown by the selection panel.
void BuildScreen::hover(render::Point at) {
    state_.hover_code = BuildScreenState::kNoHover;
    state_.queue_slot = -1;
    const auto buildings = build_building_list(art_->texts, view_);
    const auto ships = build_ship_list(view_, editor_);
    const BuildSpot spot = spot_at(at, layout_, buildings.size(), ships.size());
    if (spot.field == BuildField::buildings && spot.row < buildings.size()) {
        state_.hover_code = buildings[spot.row];
    } else if (spot.field == BuildField::ships && spot.row < ships.size() && ships[spot.row].code != sim::kQueueGap) {
        state_.hover_code = ships[spot.row].code;
    } else if (spot.field == BuildField::queue && spot.row < sim::kQueueSlots &&
               editor_.queue()[spot.row] != sim::kQueueEmpty) {
        state_.hover_code = editor_.queue()[spot.row];
        state_.queue_slot = static_cast<int>(spot.row);
    }
}

// The pick pointers of DESIGN and REPEAT BUILD.
int BuildScreen::pointer_cursor(render::Point /*at*/) const noexcept {
    // A picked queue slot keeps the normal pointer (seen on the original over every part of the screen).
    if (editor_.picked() >= 0) {
        return kPointerNormal;
    }
    if (state_.design_mode) {
        return kPointerPickDesign;
    }
    return editor_.repeat_mode() || pointer_stays_ ? kPointerPickItem : kPointerNormal;
}

// The notice of a ship item the colony cannot build: the original names what is missing.
std::size_t BuildScreen::unbuildable_notice(std::int16_t code) const noexcept {
    if (code == sim::kQueueLargestHull) {
        // The list has the line only with the technology, so what is missing is the yard. 1.31 names the technology.
        return remake_ ? kNoYard : kNoLargestHull;
    }
    const int slot = kDesignSlotFirst - code;
    if (slot >= 0 && slot < static_cast<int>(view_.refit_designs.size())) {
        const int hull = view_.refit_designs[static_cast<std::size_t>(slot)].hull;
        if (hull == kHullTitan && !view_.titan_known) {
            return kNoTitan;
        }
        if (hull == kHullLargest && !view_.largest_hull_known) {
            return kNoLargestHull;
        }
    }
    return kNoYard;
}

// A click on a ship entry: DESIGN mode opens the design screen, else the item is added (a special pop may ask).
Transition BuildScreen::click_ship_list(const sim::BuildListEntry& entry) {
    const std::int16_t code = entry.code;
    if (state_.design_mode) {
        // DESIGN mode: only a design slot (codes -50 .. -99) does anything: it opens the design screen.
        if (code <= kDesignSlotFirst && code > kDesignSlotFirst - 50 && open_design_) {
            OPENMOO2_LOG_DEBUG("ui", "build screen: design screen opens on slot {}", kDesignSlotFirst - code);
            state_.design_mode = false;
            // The original comes back with the screen as it opens, only the list is kept (0xB4041, #2127).
            state_.hover_code = BuildScreenState::kNoHover;
            state_.queue_slot = -1;
            state_.redrawn = false;
            state_.after_design = true;
            return open_design_(kDesignSlotFirst - code);
        }
        return Transition::stay();
    }
    if (code <= sim::kQueueSpecialPopFirst && code >= sim::kQueueSpecialPopFirst - 2 && editor_.first_empty() >= 0) {
        const int queued = editor_.count_of(-4) + editor_.count_of(-5) + editor_.count_of(-6);
        if (view_.max_population <= view_.population + queued + 1) {
            OPENMOO2_LOG_DEBUG(
                "ui",
                "build screen: colony {}: asks before adding a special pop (code {}) to a colony that will be full",
                view_.colony, code);
            return ask(kPopulationQuestion, [this, code](bool yes) {
                if (yes) {
                    static_cast<void>(editor_.click_ship(code));
                } else {
                    editor_.decline_add();
                }
            });
        }
    }
    // In the original the largest warship copies the design slot at the click, whatever stands in it.
    const bool copies = view_.largest_from_slot && state_.slot_holds != 0 && code == sim::kQueueLargestHull;
    const int had = editor_.count_of(code);
    const bool asked = editor_.repeat_mode() && editor_.picked() < 0;
    const BuildNotice n = editor_.click_ship(copies ? state_.slot_holds : code);
    // It counts by the list, not by the notice: a ship without room for its repeat marker stays with "queue full".
    if (view_.largest_from_slot && editor_.count_of(code) > had &&
        (code == sim::kQueueColonyShip || code == sim::kQueueOutpostShip || code == sim::kQueueTransport)) {
        support_in_slot(code);
    }
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: ship entry {} clicked, notice {}, queue {} {} {} {} {} {} {}",
                       view_.colony, code, static_cast<int>(n), editor_.queue()[0], editor_.queue()[1],
                       editor_.queue()[2], editor_.queue()[3], editor_.queue()[4], editor_.queue()[5],
                       editor_.queue()[6]);
    pointer_stays_ = pointer_stays_ || (view_.as_original && asked && n == BuildNotice::no_free_ship);
    // The notice about the largest hull class leaves the pick and REPEAT BUILD alone (0xB1715).
    let_go_ = view_.as_original &&
              (n == BuildNotice::no_free_ship || (n == BuildNotice::not_buildable && code != sim::kQueueLargestHull));
    if (n == BuildNotice::not_buildable && art_->notice) {
        return open_over(std::make_unique<NoticeBoxScreen>(art_->notice, art_->fonts,
                                                           art_->texts.e_string(unbuildable_notice(code))));
    }
    return notice(n);
}

// True when the queue code is a ship being refitted.
bool BuildScreen::refit_item(std::int16_t code) const noexcept {
    return std::ranges::any_of(view_.queue_ships, [&](const sim::QueueShip& q) { return q.code == code && q.refit; });
}

// The click itself. DESIGN ends with it and no line stays picked (#2042); the notice of a bought item ends nothing.
BuildNotice BuildScreen::slot_clicked(int slot) {
    const bool picked = editor_.picked() >= 0;
    const BuildNotice answer = editor_.click_slot(slot);
    pointer_stays_ = pointer_stays_ && answer != BuildNotice::none && !picked;
    if (state_.design_mode && answer == BuildNotice::none) {
        state_.design_mode = false;
        editor_.drop_pick();
    }
    return answer;
}

// A click on a queue slot; taking a refit out asks first.
Transition BuildScreen::click_queue(int slot) {
    // Taking a ship that is being refitted out of the queue deletes it: the original asks first.
    const int removed = editor_.removal_at(slot);
    const std::int16_t code = removed >= 0 ? editor_.queue()[static_cast<std::size_t>(removed)] : sim::kQueueEmpty;
    const bool given_back = view_.refit_kept && editor_.refit_waits(code);
    if (removed >= 0 && refit_item(code) && !given_back) {
        OPENMOO2_LOG_DEBUG("ui",
                           "build screen: colony {}: asks before taking a refit out of slot {} (the ship is lost)",
                           view_.colony, slot);
        return ask(kRefitDeleteQuestion, [this, slot](bool yes) {
            if (yes) {
                static_cast<void>(slot_clicked(slot));
            } else {
                editor_.drop_pick();
            }
        });
    }
    const BuildNotice answer = slot_clicked(slot);
    // The original draws the whole screen anew when a ship leaves the list (0xB1E77).
    state_.redrawn = state_.redrawn || (answer == BuildNotice::none && BuildQueueEditor::is_ship(code));
    give_back_refits();
    return notice(answer);
}

// The buttons and the list and queue lines react on release.
render::Rect BuildScreen::line_words(const BuildListPlace& list, render::Point at, std::int16_t code) const {
    if (!art_ || !art_->fonts) {
        return {};
    }
    // The font depends on all names of the list the item stands in.
    const std::vector<std::int16_t> buildings = build_building_list(art_->texts, view_);
    const std::vector<std::string> names = std::ranges::find(buildings, code) != buildings.end()
                                               ? building_names(*art_, view_, buildings)
                                               : ship_names(*art_, view_, build_ship_list(view_, editor_));
    render::TextStyle style = list_style(*art_, layout_, list, names);
    style.colours.fill(1);
    return letters_place(
        {list.width + 2, art_->fonts->faces[style.font].height + 2}, at, [&](render::Framebuffer8& on) {
            render::draw_squeezed_text(on, *art_->fonts, style, {0, 0}, art_->texts.item_name(view_, code), list.width);
        });
}

std::vector<HeldButton> BuildScreen::held_buttons() const {
    if (!art_) {
        return {};
    }
    const auto button = [this](const std::shared_ptr<const render::Sprite>& normal,
                               const std::shared_ptr<const render::Sprite>& pressed, render::Point at) {
        at = moved(at, layout_.buttons());
        HeldButton b;
        if (normal) {
            b = {.field = {at.x, at.y, normal->size.w, normal->size.h}, .picture = pressed.get(), .at = at};
        }
        return b;
    };
    std::vector<HeldButton> out{
        button(art_->cancel, art_->cancel_pressed, kBuildCancelAt), button(art_->ok, art_->ok_pressed, kBuildOkAt),
        button(art_->auto_build, editor_.autobuild() ? art_->auto_build : art_->auto_build_on, kBuildAutoAt),
        button(art_->repeat, art_->repeat_on, kBuildRepeatAt)};
    if (view_.design_buttons) {
        out.push_back(button(art_->refit, art_->refit_pressed, kBuildRefitAt));
        out.push_back(state_.fill ? button(art_->fill, art_->fill_pressed, kBuildDesignAt)
                                  : button(art_->design, art_->design_pressed, kBuildDesignAt));
    }
    // The lines of the lists have fields without a picture.
    const std::size_t buildings = build_building_list(art_->texts, view_).size();
    const std::size_t ships = build_ship_list(view_, editor_).size();
    const auto lines = [&out](const auto& list, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            out.push_back({.field = list.field(i)});
        }
    };
    lines(layout_.buildings(buildings), buildings);
    lines(layout_.ships(ships), ships);
    for (std::int32_t i = 0; i < static_cast<std::int32_t>(sim::kQueueSlots); ++i) {
        out.push_back({.field = {kBuildQueueSlotX + layout_.panel_x(),
                                 kBuildQueueSlotTop + layout_.bottom_y() + i * kBuildQueueSlotPitch,
                                 kBuildQueueSlotWidth + layout_.middle, 22}});
    }
    return out;
}

// Names of the marked places: an item of a list by its code, so the mark stays with it when the list changes.
MarkFields BuildScreen::mark_fields() const {
    constexpr std::int64_t kBuildingName = 1000, kSlotName = 2000, kShipName = 1'000'000;
    MarkFields out;
    if (!art_) {
        return out;
    }
    out.light = MarkLight::orange;
    const auto line = [&out](const render::Rect& field, std::int64_t name, const render::Rect& lit) {
        out.add(field, name);
        out.lit_rows.push_back(lit);
    };
    // A click counts from the head of the letters on; the light has them in its middle and goes from rail to rail
    // (#2432).
    const auto round = [](const render::Rect& field, std::int32_t letters, std::int32_t left, std::int32_t right) {
        return render::Rect{field.x - left, field.y - (field.h - letters) / 2, field.w + left + right, field.h};
    };
    const auto buildings = build_building_list(art_->texts, view_);
    const auto building_list = layout_.buildings(buildings.size());
    const std::int32_t building_letters =
        capital_height(*art_, layout_, building_list, building_names(*art_, view_, buildings));
    for (std::size_t i = 0; i < buildings.size() && !state_.design_mode; ++i) {
        const render::Rect field = building_list.field(i);
        line(field, kBuildingName + buildings[i], round(field, building_letters, kBuildLeftX - kBuildLeftEdge, 0));
    }
    const auto ships = build_ship_list(view_, editor_);
    const auto ship_list = layout_.ships(ships.size());
    const std::int32_t ship_letters = capital_height(*art_, layout_, ship_list, ship_names(*art_, view_, ships));
    for (std::size_t i = 0; i < ships.size(); ++i) {
        const std::int16_t code = ships[i].code;
        const bool design = code <= kDesignSlotFirst && code > kDesignSlotFirst - 50;
        if (code != sim::kQueueGap && (design || !state_.design_mode)) {
            const render::Rect field = ship_list.field(i);
            line(field, kShipName + code,
                 round(field, ship_letters, kBuildRightX - kBuildRightEdge,
                       kBuildRightEnd - kBuildRightX - kBuildRightWidth - kBuildFieldMore));
        }
    }
    for (std::size_t i = 0; i < sim::kQueueSlots; ++i) {
        if (editor_.queue()[i] != sim::kQueueEmpty || editor_.picked() >= 0) {
            const std::int32_t down = layout_.bottom_y() + static_cast<std::int32_t>(i) * kBuildQueueSlotPitch;
            line({kBuildQueueSlotX + layout_.panel_x(), kBuildQueueSlotTop + down,
                  kBuildQueueSlotWidth + layout_.middle, kBuildQueueSlotPitch},
                 kSlotName + static_cast<std::int64_t>(i),
                 {kBuildQueueGround.x + layout_.panel_x(), kBuildQueueGround.y + down,
                  kBuildQueueGround.w + layout_.middle, kBuildQueueGround.h});
        }
    }
    const auto button = [&](const std::shared_ptr<const render::Sprite>& picture, render::Point at) {
        if (picture) {
            at = moved(at, layout_.buttons());
            out.add_button({at.x, at.y, picture->size.w, picture->size.h});
        }
    };
    button(art_->auto_build, kBuildAutoAt);
    button(art_->repeat, kBuildRepeatAt);
    if (view_.design_buttons) {
        button(art_->refit, kBuildRefitAt);
        button(state_.fill ? art_->fill : art_->design, kBuildDesignAt);
    }
    button(art_->cancel, kBuildCancelAt);
    button(art_->ok, kBuildOkAt);
    return out;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// CANCEL, OK, REFIT, DESIGN and REPEAT are buttons, the auto build, the lines of the lists and the queue fields.
ClickSound BuildScreen::click_sound(render::Point at) const {
    if (!art_) {
        return ClickSound::none;
    }
    const std::vector<HeldButton> held = held_buttons();
    constexpr std::size_t kAutoBuild = 2;  // its place in held_buttons()
    for (std::size_t k = 0; k < held.size(); ++k) {
        if (held[k].field.contains(at)) {
            return held[k].picture != nullptr && k != kAutoBuild ? ClickSound::button : ClickSound::field;
        }
    }
    return ClickSound::none;
}

// REFIT and DESIGN are not there with the calculated battles.
ClickSound BuildScreen::key_sound(const InputEvent& event) const {
    const char key = field_key(event);
    return (key == 'r' || key == 'd') && !view_.design_buttons ? ClickSound::none : Screen::key_sound(event);
}

// The original forgets the line under the pointer at the start of every pass and looks for it only behind the keys
// (0xB2542): under a box that a key opened (BUY, Escape, REFIT) the panel tells about the first item of the list
// (#2348). look_back() finds the line again.
Transition BuildScreen::handle(const InputEvent& event) {
    Transition t = react(event);
    const bool clicked = event.type == InputEvent::Type::mouse_down && event.button != MouseButton::right;
    if (t.kind == Transition::Kind::push && !clicked) {
        state_.hover_code = BuildScreenState::kNoHover;
        state_.queue_slot = -1;
    }
    return t;
}

// Keys ('<' '>' 'e' 'b' 'r' 'd', Escape) and clicks.
Transition BuildScreen::react(const InputEvent& event) {
    if (leaving_) {
        return Transition::stay();  // OK or CANCEL is answered already, the screen closes with its next tick
    }
    uncover();
    if (!art_) {
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        hover(event.pos);
        on_design_ = button_at(event.pos) == BuildButton::design;
        state_.pressed = held_ != BuildButton::none && button_at(event.pos) == held_ ? held_ : BuildButton::none;
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            return cancel();
        }
        if (event.key == Key::character && (event.character == '<' || event.character == '>') && other_colony_) {
            // The original's '<' steps to the next colony index and '>' to the previous one (its colony search).
            OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: key '{}': to the other colony", view_.colony,
                               event.character);
            if (!finish(true)) {
                return Transition::stay();
            }
            return other_colony_(view_.colony, event.character == '<');
        }
        if (event.key == Key::character && event.character == 'e') {
            return release_button(BuildButton::repeat);
        }
        // Only where the buttons REFIT and DESIGN are: with Tactical Combat on.
        if (event.key == Key::character && event.character == 'r' && view_.design_buttons) {
            return release_button(BuildButton::refit);
        }
        if (event.key == Key::character && event.character == 'd' && view_.design_buttons) {
            return release_button(BuildButton::design);
        }
        if (event.key == Key::character && event.character == 'b' && buy_) {
            return buy();
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_up && event.button == MouseButton::left) {
        state_.pressed = BuildButton::none;
        const BuildButton held = std::exchange(held_, BuildButton::none);
        return held != BuildButton::none && button_at(event.pos) == held ? release_button(held) : Transition::stay();
    }
    if (event.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (event.button == MouseButton::right) {
        return cancel();
    }
    if (event.button != MouseButton::left) {
        return Transition::stay();
    }
    held_ = button_at(event.pos);
    state_.pressed = held_;
    if (held_ != BuildButton::none) {
        return Transition::stay();
    }
    const auto buildings = build_building_list(art_->texts, view_);
    const auto ships = build_ship_list(view_, editor_);
    const BuildSpot spot = spot_at(event.pos, layout_, buildings.size(), ships.size());
    OPENMOO2_LOG_DEBUG("ui", "build screen: colony {}: click at {},{}: list {}, row {}", view_.colony, event.pos.x,
                       event.pos.y, static_cast<int>(spot.field), spot.row);
    if (spot.field == BuildField::buildings && spot.row < buildings.size() && !state_.design_mode) {
        const BuildNotice answer = editor_.click_building(buildings[spot.row]);
        pointer_stays_ = pointer_stays_ && answer != BuildNotice::bought_locked;
        give_back_refits();
        return notice(answer);
    }
    if (spot.field == BuildField::ships && spot.row < ships.size()) {
        return click_ship_list(ships[spot.row]);
    }
    if (spot.field == BuildField::queue && spot.row < sim::kQueueSlots) {
        Transition next = click_queue(static_cast<int>(spot.row));
        hover(event.pos);  // another item may stand in this line now: the panel tells about that one (#1756)
        return next;
    }
    return Transition::stay();
}

// Keeps the larger landscape up to date and draws.
void BuildScreen::draw(Surface& surface) {
    if (art_) {
        // The popups hold a copy of the view they read (`popup_view_`) while they are open.
        state_.popup_open = popup_view_ && popup_view_.use_count() > 1;
        state_.redrawn = state_.redrawn || state_.popup_open;
        if (!layout_.original() && art_->colony && ground_from_ != art_->colony) {  // the art or the canvas changed
            ground_ = colony_landscape_art(*art_->colony, layout_.landscape());
            ground_from_ = art_->colony;
        }
        draw_build_screen(surface, *art_, view_, editor_, state_, layout_,
                          wide_frame_.size.w > 0 ? &wide_frame_ : nullptr,
                          layout_.original() ? nullptr : ground_.get());
    }
}

}  // namespace openmoo2::ui
