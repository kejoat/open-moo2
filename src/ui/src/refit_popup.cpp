// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/refit_popup.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <optional>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/design_info.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/titled_box.hpp"

namespace openmoo2::ui {
namespace {

// The archive's entries and the data's text numbers.
constexpr std::string_view kRefitArchive = "REFITPUP.LBX";
constexpr std::size_t kShipFrameEntry = 0;
constexpr std::size_t kScrollUpEntry = 1;
constexpr std::size_t kScrollDownEntry = 2;
constexpr std::size_t kCancelEntry = 3;
constexpr std::size_t kDesignFrameEntry = 4;
constexpr std::string_view kShipsArchive = "SHIPS.LBX";
constexpr std::size_t kShipsPerColour = 50;
constexpr std::size_t kTechHullName = 542;
constexpr std::size_t kHullClasses = 5;  // the largest one can be refitted, too

constexpr std::size_t kEOfficerQuestion = 0x212;
constexpr std::size_t kEShipRank = 776;  // + level 0..5: the ship officer's rank word
constexpr std::size_t kMaxRank = 5;
constexpr std::size_t kECapturedShip = 0x23D;
constexpr std::size_t kENoYard = 0x23E;
constexpr std::uint8_t kPulseColour = 0xFF;
constexpr std::size_t kESpecialUnit = 0x23F;
constexpr std::size_t kEGotoDesign = 0x320;
constexpr std::size_t kEPickDesign = 0x321;
constexpr std::size_t kEGotoHint = 0x322;
constexpr std::size_t kEWrongSize = 0x323;
constexpr std::size_t kEShortNoYard = 0x18B;       // text in a cell: no yard
constexpr std::size_t kEShortCaptured = 0xD8;      // text in a cell: captured ship
constexpr std::size_t kEShortSpecialUnit = 0x16A;  // text in a cell: the special unit
constexpr std::size_t kHCrewFirst = 138;           // + crew level

constexpr std::int32_t kRefitCells = kRefitColumns * kRefitRows;
constexpr std::int32_t kRefitStep = 5;  // a click on an arrow scrolls one row of the grid

}  // namespace

std::size_t refit_ship_entry(std::uint8_t colour, std::uint8_t picture) noexcept {
    return ship_block(colour) * kShipsPerColour + picture;
}

render::Rect refit_cell_rect(int k) noexcept {
    const std::int32_t col = k % kRefitColumns;
    const std::int32_t row = k / kRefitColumns;
    return {kRefitGridAt.x + col * kRefitCellPitchX, kRefitGridAt.y + row * kRefitCellPitchY, kRefitCellWidth,
            kRefitCellHeight};
}

render::Rect refit_design_row_rect(int row) noexcept {
    // The fields split a 179 / 8 pixel pitch (the original's integer arithmetic).
    const std::int32_t top = ((row + 1) * 179) / 8 + 49;
    const std::int32_t bottom = ((row + 2) * 179) / 8 + 48;
    return {kRefitDesignRowX, top, 478 - kRefitDesignRowX + 1, bottom - top + 1};
}

render::Sprite ship_icon_sprite(const render::Sprite& raw) {
    render::Sprite copy = raw;
    for (std::uint8_t& v : copy.bytes) {
        if (v >= 1 && v <= 31) {
            v = static_cast<std::uint8_t>(0x50 + v);
        } else if (v >= 0xC0 && v < 0xD0) {
            v = static_cast<std::uint8_t>(0x51 + 2 * (v - 0xC0));
        } else if (v >= 0xD0 && v < 0xE0) {
            v = static_cast<std::uint8_t>(0x51 + 2 * (v - 0xD0));
        }
    }
    return copy;
}

Expected<std::shared_ptr<const RefitPopupArt>, std::string> load_refit_popup_art(Assets& assets,
                                                                                 const sim::BuildScreenView& view) {
    auto art = std::make_shared<RefitPopupArt>();
    std::string error;
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            if (error.empty()) {
                error = std::format("refit popups: {}", s.error());
            }
            return nullptr;
        }
        return *s;
    };
    // Frames, cancel and arrow buttons.
    art->ship_box_frame = load(kRefitArchive, kShipFrameEntry);
    art->design_frame = load(kRefitArchive, kDesignFrameEntry);
    art->cancel[0] = load(kRefitArchive, kCancelEntry, 0);
    art->cancel[1] = load(kRefitArchive, kCancelEntry, 1);
    art->up_pressed = pressed_picture(assets, kRefitArchive, kScrollUpEntry);
    art->down_pressed = pressed_picture(assets, kRefitArchive, kScrollDownEntry);
    // Ship pictures: the picture's colours 1..31 and the two 16-colour ranges at 0xC0 and 0xD0 are replaced by the
    // gray ramp from 0x51 on (the original's remap before it draws the small ship).
    for (const sim::RefitShip& s : view.refit_ships) {
        const std::size_t entry = refit_ship_entry(s.colour, s.picture);
        if (art->ships.contains(entry)) {
            continue;
        }
        if (auto sprite = load(kShipsArchive, entry)) {
            render::Sprite copy = ship_icon_sprite(*sprite);
            art->ships.emplace(entry, std::make_shared<const render::Sprite>(std::move(copy)));
        }
    }
    // Fonts, texts and hull names.
    if (auto f = assets.fonts()) {
        art->fonts = *f;
    } else if (error.empty()) {
        error = std::format("refit popups: {}", f.error());
    }
    if (auto e = assets.e_strings()) {
        art->texts.e = *e;
    } else if (error.empty()) {
        error = std::format("refit popups: {}", e.error());
    }
    if (auto h = assets.h_strings()) {
        art->texts.h = *h;
    } else if (error.empty()) {
        error = std::format("refit popups: {}", h.error());
    }
    if (auto t = assets.shown_tech_names()) {
        art->texts.tech = *t;
        for (std::size_t k = 0; k < kHullClasses; ++k) {
            art->hull_names.push_back(kTechHullName + k < (*t)->size() ? (**t)[kTechHullName + k] : std::string{});
        }
    } else if (error.empty()) {
        error = std::format("refit popups: {}", t.error());
    }
    // The boxes for questions and notices.
    if (auto confirm = load_confirm_box_art(assets)) {
        art->confirm = *confirm;
    } else if (error.empty()) {
        error = confirm.error();
    }
    if (auto notice = load_notice_box_art(assets)) {
        art->notice = *notice;
    } else if (error.empty()) {
        error = notice.error();
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const RefitPopupArt>{std::move(art)};
}

namespace {

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
// The colour sets of the colony font (slots 0..2; the glyph bodies use slot 1): the original's three tables.
constexpr Colours kSetDim{0xF4, 0xF9, 0xF8, 0, 0, 0, 0, 0};
constexpr Colours kSetNormal{0xF5, 0xFD, 0xFC, 0, 0, 0, 0, 0};
constexpr Colours kSetBright{0xF4, 0x85, 0x84, 0, 0, 0, 0, 0};
constexpr Colours kSetRed{0xEC, 0xEF, 0xEE, 0, 0, 0, 0, 0};
constexpr std::uint8_t kRefusalOutline = 0x50;

// Outlined text in one colour set.
render::TextStyle style_of(std::size_t font, const Colours& colours) {
    render::TextStyle ts;
    ts.font = font;
    ts.colours = colours;
    ts.outline_style = 1;
    ts.outline_colour = 0;
    return ts;
}

// Why a ship cannot be refitted, in its cell (#497): red in font 1, wrapped to the cell, every line and the block
// centred (the original's squeeze printer). The height is measured as a whole paragraph, but the lines are printed one
// by one and the printer always passes over one character after a line: the blank, or, where a word is too long for the
// cell, a letter of it, which is then lost (verified with the German data).
void draw_refusal(Surface& surface, const render::FontSet& fonts, const render::Rect& cell, std::string_view text) {
    render::ParagraphStyle style;
    style.font = 1;
    style.colours = {kSetRed, kSetRed, kSetRed};
    style.outline_colour = kRefusalOutline;
    const render::ParagraphLayout whole = render::squeeze_paragraph(fonts, style, text, cell.w, cell.h);
    render::TextStyle ts = style_of(whole.style.font, kSetRed);
    ts.outline_style = whole.style.outline_style;
    ts.outline_colour = whole.style.outline_colour;
    ts.hspace = whole.style.hspace;
    std::int32_t y = cell.y + cell.h / 2 - whole.height() / 2;
    while (!text.empty()) {
        const render::ParagraphLayout rest = render::layout_paragraph(fonts, whole.style, text, cell.w);
        const render::ParagraphLine& line = rest.lines.front();
        std::int32_t width = 0;
        std::size_t printed = 0;
        for (const render::ParagraphRun& run : line.runs) {
            width = std::max(width, run.x + render::text_width(fonts, ts, run.text));
            printed += run.text.size();
        }
        for (const render::ParagraphRun& run : line.runs) {
            render::draw_text(surface.pixels(), fonts, ts, {cell.x + (cell.w - width) / 2 + run.x, y}, run.text,
                              nullptr);
        }
        // Past the line's characters (a soft hyphen, code 8, is none; a hyphen the printer added is none) and one more.
        printed -= line.hyphenated && printed > 0 ? 1 : 0;
        std::size_t used = 0;
        for (; used < text.size() && printed > 0; ++used) {
            if (text[used] != '\b') {
                --printed;
            }
        }
        text.remove_prefix(std::min(used + 1, text.size()));
        y += whole.pitch;
    }
}

// Text at a place, centred or right-aligned.
void put(Surface& surface, const render::FontSet& fonts, const render::TextStyle& ts, render::Point at,
         std::string_view text) {
    render::draw_text(surface.pixels(), fonts, ts, at, text, nullptr);
}
void put_centred(Surface& surface, const render::FontSet& fonts, const render::TextStyle& ts, std::int32_t centre,
                 std::int32_t top, std::string_view text) {
    put(surface, fonts, ts, {centre - render::text_width(fonts, ts, text) / 2, top}, text);
}
void put_right(Surface& surface, const render::FontSet& fonts, const render::TextStyle& ts, std::int32_t right,
               std::int32_t top, std::string_view text) {
    put(surface, fonts, ts, {right - render::text_width(fonts, ts, text), top}, text);
}

// The style and place of a text in the design choice: in the Remake one wider than its room is squeezed, the original
// lets it run over what stands beside it (#2679).
struct FittedText {
    render::TextStyle style;
    std::string text;  // shortened when the smallest letters are too wide (a name out of a mod)
    std::int32_t down = 0;
};
FittedText fitted(const render::FontSet& fonts, const render::TextStyle& style, std::string_view text,
                  std::int32_t room, bool as_original) {
    if (as_original || room > 0) {
        return {.style = style, .text = std::string{text}};
    }
    const render::TextStyle small = render::squeezed_style(fonts, style, text, room);
    return {.style = small,
            .text = shortened_line(fonts, small, text, room),
            .down = (fonts.faces[style.font].height - fonts.faces[small.font].height) / 2};
}
constexpr std::int32_t kTitleRoom = 308;  // inside the frame, around the colon's column
constexpr std::int32_t kNameRoom = 131;   // from a design's name to the colon
constexpr std::int32_t kHullRoom = 130;   // from the colon to the end of the class name

// The bar beside the ship grid; none for less than a page.
void draw_scroll_bar(Surface& surface, std::size_t count, std::size_t first) {
    if (count < static_cast<std::size_t>(kRefitCells)) {
        return;
    }
    const auto n = static_cast<std::int32_t>(count);
    const auto f = static_cast<std::int32_t>(first);
    const std::int32_t rounded = (n + 5) / 5 * 5;
    const std::int32_t y1 = kRefitBarTop + f * kRefitBarSpan / n;
    const std::int32_t y2 = kRefitBarTop + (f + kRefitCells) * kRefitBarSpan / rounded;
    auto& fb = surface.pixels();
    for (std::int32_t y = y1; y <= y2; ++y) {
        for (std::int32_t x = kRefitBarX1; x <= kRefitBarX2; ++x) {
            fb.put({x, y}, 0xE5);
        }
    }
    for (std::int32_t x = kRefitBarX1; x <= kRefitBarX2; ++x) {
        fb.put({x, y1}, 0xE6);
        fb.put({x, y2}, 0xE4);
    }
    for (std::int32_t y = y1; y <= y2; ++y) {
        fb.put({kRefitBarX1, y}, 0xE6);
        fb.put({kRefitBarX2, y}, 0xE4);
    }
    for (const std::int32_t y : {kRefitBarTop, 0x194}) {
        for (const std::int32_t x : {kRefitBarX1, kRefitBarX2}) {
            fb.put({x, y}, 0x50);
        }
    }
}

}  // namespace

formats::Vga6 refit_pulse(std::uint32_t frame) noexcept {
    // The green part steps by 2 from 17 to 39 and back (both ends twice), once per two timer ticks of 1/18.2 s.
    constexpr int kSteps = 12;
    const auto step =
        access_look().calm ? kSteps - 1 : static_cast<int>(std::uint64_t{frame} * 910 / 6000 % (2 * kSteps));
    const int above = 1 + 2 * (step < kSteps ? step : 2 * kSteps - 1 - step);
    return {static_cast<std::uint8_t>(19 + above * 13 / 24), static_cast<std::uint8_t>(16 + above),
            static_cast<std::uint8_t>(9 + above * 12 / 24)};
}

void draw_refit_ship_popup(Surface& surface, const RefitPopupArt& art, const sim::BuildScreenView& view,
                           const RefitShipState& state) {
    surface.clear_clip();
    // Frame and cancel button.
    if (art.ship_box_frame) {
        surface.draw(*art.ship_box_frame, kRefitFrameAt);
    }
    if (art.cancel[0]) {
        surface.draw(*art.cancel[0], kRefitCancelAt);
    }
    const render::FontSet& fonts = *art.fonts;
    draw_scroll_bar(surface, view.refit_ships.size(), state.first);
    // The ships: picture and, where no refit is possible, why.
    for (int k = 0; k < kRefitCells; ++k) {
        const std::size_t index = state.first + static_cast<std::size_t>(k);
        if (index >= view.refit_ships.size()) {
            break;
        }
        const sim::RefitShip& s = view.refit_ships[index];
        const render::Rect cell = refit_cell_rect(k);
        if (const auto it = art.ships.find(refit_ship_entry(s.colour, s.picture)); it != art.ships.end()) {
            const render::Sprite& sprite = *it->second;
            surface.draw(sprite, {cell.x + 27 - sprite.size.w / 2, cell.y + 28 - sprite.size.h / 2});
        }
        // A ship that cannot be refitted says why in the cell: the yard rule first, then captured ships, then the
        // special unit.
        std::size_t why = 0;
        if (!s.buildable) {
            why = kEShortNoYard;
        } else if (s.captured) {
            why = kEShortCaptured;
        } else if (s.special_unit) {
            why = kEShortSpecialUnit;
        }
        if (why != 0) {
            draw_refusal(surface, fonts, cell, art.texts.e_string(why));
        }
    }
    // The pointed ship: a pulsing frame and its design's values.
    if (state.hover >= 0 && static_cast<std::size_t>(state.hover) < view.refit_ships.size() &&
        static_cast<std::size_t>(state.hover) >= state.first) {
        formats::Vga6Palette palette = surface.palette();
        palette[kPulseColour] = refit_pulse(state.frame);
        surface.set_palette(palette);
        if (state.outline) {
            const render::Rect cell = refit_cell_rect(state.hover - static_cast<int>(state.first));
            render::Framebuffer8& fb = surface.pixels();
            fb.fill_rect({cell.x, cell.y, cell.w, 1}, kPulseColour);
            fb.fill_rect({cell.x, cell.y + cell.h - 1, cell.w, 1}, kPulseColour);
            fb.fill_rect({cell.x, cell.y, 1, cell.h}, kPulseColour);
            fb.fill_rect({cell.x + cell.w - 1, cell.y, 1, cell.h}, kPulseColour);
        }
        const sim::RefitShip& s = view.refit_ships[static_cast<std::size_t>(state.hover)];
        DesignInfoHeader header;
        std::string crew = art.texts.h_string(kHCrewFirst + std::min<std::size_t>(s.crew_level, 4));
        header.text = s.officer < 1 ? std::format("{} : {}", s.name, crew)
                                    : std::format("{} : {} - {}", s.name, s.officer_name, crew);
        draw_design_info(surface, *art.fonts, art.texts, s.design,
                         {kRefitInfoAt.x, kRefitInfoAt.y, kRefitShipInfoWidth, kRefitInfoHeight}, &header,
                         kDesignInfoColours, !view.as_original);
    }
}

// See the header.
std::string refit_price_line(const sim::BuildScreenView& view, std::size_t ship, std::size_t design) {
    const std::string& words = view.refit_price_words.at(access_language() == Language::german ? 1 : 0);
    if (words.empty() || ship >= view.refit_ships.size() || view.refit_ships[ship].price[design] < 0) {
        return {};
    }
    return render::font_text_with(words, {std::to_string(view.refit_ships[ship].price[design])});
}

void draw_refit_design_popup(Surface& surface, const RefitPopupArt& art, const sim::BuildScreenView& view,
                             const RefitDesignState& state) {
    surface.clear_clip();
    if (art.design_frame) {
        surface.draw(*art.design_frame, kRefitFrameAt);
    }
    if (art.cancel[0]) {
        surface.draw(*art.cancel[0], kRefitCancelAt);
    }
    const render::FontSet& fonts = *art.fonts;
    const sim::RefitShip* ship = state.ship < view.refit_ships.size() ? &view.refit_ships[state.ship] : nullptr;
    // Colour set of a design row: dim unless the hull size fits the ship.
    const auto set_of = [&](int row) -> const Colours& {
        const bool match = ship != nullptr && view.refit_designs[static_cast<std::size_t>(row)].hull == ship->hull;
        const bool hover = state.hover == row;
        return match ? (hover ? kSetBright : kSetNormal) : kSetDim;
    };
    // Title: "pick design for <ship>".
    if (ship != nullptr) {
        const std::string title =
            format_game_text(art.texts.e_string(kEPickDesign), std::array<FormatArg, 1>{std::string_view{ship->name}});
        const FittedText fit = fitted(fonts, style_of(4, kSetNormal), title, kTitleRoom, view.as_original);
        put_centred(surface, fonts, fit.style, kRefitDesignColonX, 20 + fit.down, fit.text);
    }
    // The five design slots.
    for (int row = 0; row < 5; ++row) {
        const sim::RefitDesign& d = view.refit_designs[static_cast<std::size_t>(row)];
        if (!d.named) {
            continue;
        }
        const render::TextStyle ts = style_of(4, set_of(row));
        const std::int32_t y = ((row + 1) * 179) / 8 + 49;
        const FittedText name = fitted(fonts, ts, d.name, kNameRoom, view.as_original);
        put(surface, fonts, name.style, {kRefitDesignNameX, y + name.down}, name.text);
        put_centred(surface, fonts, ts, kRefitDesignColonX, y, ":");
        const std::string hull = d.hull < art.hull_names.size() ? art.hull_names[d.hull] : std::string{};
        const FittedText kind = fitted(fonts, ts, hull, kHullRoom, view.as_original);
        put_right(surface, fonts, kind.style, kRefitDesignHullX, y + kind.down, kind.text);
    }
    // The line that leads to the design screen.
    {
        const render::TextStyle ts = style_of(4, state.hover == 5 ? kSetBright : kSetNormal);
        put_centred(surface, fonts, ts, kRefitDesignColonX, (7 * 179) / 8 + 49, art.texts.e_string(kEGotoDesign));
    }
    // Below: the pointed design's values, or the hint.
    if (state.hover >= 0 && state.hover < 5 && view.refit_designs[static_cast<std::size_t>(state.hover)].named) {
        const auto design = static_cast<std::size_t>(state.hover);
        const DesignInfoHeader header{refit_price_line(view, state.ship, design)};
        draw_design_info(surface, fonts, art.texts, view.refit_designs[design].record,
                         {kRefitInfoAt.x, kRefitInfoAt.y, kRefitInfoWidth, kRefitInfoHeight},
                         header.text.empty() ? nullptr : &header, kDesignInfoColours, !view.as_original);
    } else if (state.hover == 5) {
        // The hint: wrapped to the box, every line centred, the block centred in the box (font 4).
        const render::TextStyle ts = style_of(4, kSetNormal);
        std::vector<std::string> lines;
        std::string current;
        std::string rest = art.texts.e_string(kEGotoHint);
        std::size_t pos = 0;
        while (pos < rest.size()) {
            const std::size_t end = std::min(rest.find(' ', pos), rest.size());
            const std::string word = rest.substr(pos, end - pos);
            const std::string trial = current.empty() ? word : current + " " + word;
            if (!current.empty() && render::text_width(fonts, ts, trial) > kRefitInfoWidth) {
                lines.push_back(current);
                current = word;
            } else {
                current = trial;
            }
            pos = end + 1;
        }
        if (!current.empty()) {
            lines.push_back(current);
        }
        const render::FontFace& face = fonts.faces[4];
        const std::int32_t pitch = face.height + face.vspace;
        const std::int32_t height = pitch * (static_cast<std::int32_t>(lines.size()) - 1) + face.height;
        std::int32_t y = kRefitInfoAt.y + (kRefitInfoHeight - height) / 2;
        for (const std::string& line : lines) {
            put_centred(surface, fonts, ts, kRefitInfoAt.x + kRefitInfoWidth / 2 + 2, y, line);
            y += pitch;
        }
    }
}

// ---- the screens -----------------------------------------------------------------------------------------------

namespace {

// A box over a popup stands where the popup stands (wide canvas).
Transition push_over(const Screen& popup, std::unique_ptr<Screen> box) {
    box->set_frame_shift(popup.frame_shift());
    return Transition::push(std::move(box));
}

}  // namespace

RefitShipScreen::RefitShipScreen(std::shared_ptr<const sim::BuildScreenView> view,
                                 std::shared_ptr<const RefitPopupArt> art, Chosen chosen)
    : view_(std::move(view)), art_(std::move(art)), chosen_(std::move(chosen)) {
    OPENMOO2_LOG_DEBUG("ui", "refit: ship list opened with {} ships", view_->refit_ships.size());
}

void RefitShipScreen::draw(Surface& surface) {
    // No outline under a notice or a question, nor between the answer and the popup's end (#498).
    RefitShipState shown = state_;
    shown.outline = !covered() && !pending_;
    draw_refit_ship_popup(surface, *art_, *view_, shown);
}

// Which ship the pointer is on; asked again after scrolling, when another one stands there.
void RefitShipScreen::point_at(render::Point at) noexcept {
    pointer_ = at;
    state_.hover = -1;
    for (int k = 0; k < kRefitCells; ++k) {
        const std::size_t index = state_.first + static_cast<std::size_t>(k);
        if (index < view_->refit_ships.size() && refit_cell_rect(k).contains(at)) {
            state_.hover = static_cast<int>(index);
        }
    }
}

// Scrolls by one row of five; 15 cells are shown.
void RefitShipScreen::scroll(bool down) {
    const auto count = view_->refit_ships.size();
    if (!down) {
        state_.first = state_.first >= kRefitStep ? state_.first - kRefitStep : 0;
    } else if (state_.first + 15 < count) {
        state_.first = std::min(state_.first + kRefitStep, (count + 4) / 5 * 5 - 15);
    }
    point_at(pointer_);
    OPENMOO2_LOG_DEBUG("ui", "refit: ship list from {}", state_.first);
}

PressUse RefitShipScreen::press_use(render::Point at, MouseButton button) const {
    const bool on_bar = button == MouseButton::left && kRefitBarField.contains(at);
    return on_bar ? PressUse::follows : PressUse::waits;
}

std::vector<HeldButton> RefitShipScreen::held_buttons() const {
    std::vector<HeldButton> out{held_button(art_->cancel[1], kRefitCancelAt),
                                held_button(art_->up_pressed, {kRefitScrollUp.x, kRefitScrollUp.y}),
                                held_button(art_->down_pressed, {kRefitScrollDown.x, kRefitScrollDown.y})};
    // The ships have fields without a picture: they only wait for the release (verified).
    for (int k = 0; k < kRefitCells && state_.first + static_cast<std::size_t>(k) < view_->refit_ships.size(); ++k) {
        out.push_back({.field = refit_cell_rect(k)});
    }
    return out;
}

MarkFields RefitShipScreen::mark_fields() const {
    MarkFields out;
    if (pending_) {
        return out;  // the question is answered, the popup closes
    }
    const std::size_t last = std::min(state_.first + static_cast<std::size_t>(kRefitCells), view_->refit_ships.size());
    for (std::size_t i = state_.first; i < last; ++i) {
        out.add(refit_cell_rect(static_cast<int>(i - state_.first)), static_cast<std::int64_t>(i));
    }
    out.list =
        render::Rect{kRefitGridAt.x, kRefitGridAt.y, kRefitColumns * kRefitCellPitchX, kRefitRows * kRefitCellPitchY};
    out.lines = kRefitRows;
    out.add_button(held_button(art_->cancel[0], kRefitCancelAt).field);
    return out;
}

std::int32_t RefitShipScreen::scroll_list(std::int32_t lines) {
    const std::size_t before = state_.first;
    for (std::size_t n = std::min(static_cast<std::size_t>(std::abs(lines)), view_->refit_ships.size()); n > 0; --n) {
        scroll(lines > 0);
    }
    return (static_cast<std::int32_t>(state_.first) - static_cast<std::int32_t>(before)) / kRefitColumns;
}

// Scroll bar, hover, keys, then clicks: cancel, arrows, a ship.
Transition RefitShipScreen::handle(const InputEvent& event) {
    const auto notice = [&](std::size_t number) {
        OPENMOO2_LOG_DEBUG("ui", "refit: message box {:#x}", number);
        return push_over(*this,
                         std::make_unique<NoticeBoxScreen>(art_->notice, art_->fonts, art_->texts.e_string(number)));
    };
    const auto cancel_rect = [&] {
        return art_->cancel[0]
                   ? render::Rect{kRefitCancelAt.x, kRefitCancelAt.y, art_->cancel[0]->size.w, art_->cancel[0]->size.h}
                   : render::Rect{};
    };
    if (const auto ships = static_cast<std::int32_t>(view_->refit_ships.size());
        bar_hold_.takes(event, kRefitBarField) && ships >= kRefitCells) {
        // The list is counted up to whole rows and one more when they are full, as the original does.
        const std::int32_t row =
            row_at_height(event.pos.y - kRefitBarField.y, kRefitBarField.h - 1, (ships + 5) / 5 * 5, kRefitCells);
        state_.first = static_cast<std::size_t>(row / 5 * 5);
        point_at(event.pos);
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_move) {
        point_at(event.pos);
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::escape) {
            OPENMOO2_LOG_DEBUG("ui", "refit: ship list closed by Escape");
            return Transition::pop();
        }
        // The keys of the arrows (verified in the field table): '+' goes on, '-' back.
        if (event.key == Key::character && (event.character == '+' || event.character == '-')) {
            scroll(event.character == '+');
        }
        return Transition::stay();
    }
    const bool wheel_up = event.type == InputEvent::Type::mouse_wheel && event.wheel > 0;
    const bool wheel_down = event.type == InputEvent::Type::mouse_wheel && event.wheel < 0;
    if (event.type != InputEvent::Type::mouse_down && !wheel_up && !wheel_down) {
        return Transition::stay();
    }
    if (event.button == MouseButton::right) {
        OPENMOO2_LOG_DEBUG("ui", "refit: ship list closed by right click");
        return Transition::pop();
    }
    if (event.button != MouseButton::left && !wheel_up && !wheel_down) {
        return Transition::stay();
    }
    if (cancel_rect().contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "refit: cancel field of the ship list used, by wheel {}", wheel_up || wheel_down);
        return wheel_up || wheel_down ? Transition::stay() : Transition::pop();
    }
    const auto count = view_->refit_ships.size();
    if (wheel_down || (!wheel_up && kRefitScrollDown.contains(event.pos))) {
        scroll(true);
        return Transition::stay();
    }
    if (wheel_up || kRefitScrollUp.contains(event.pos)) {
        scroll(false);
        return Transition::stay();
    }
    for (int k = 0; k < kRefitCells; ++k) {
        const std::size_t index = state_.first + static_cast<std::size_t>(k);
        if (index >= count || !refit_cell_rect(k).contains(event.pos)) {
            continue;
        }
        const sim::RefitShip& s = view_->refit_ships[index];
        // The original's order: the special unit, the yard rule, captured ships; then the question about a leader.
        if (s.special_unit) {
            OPENMOO2_LOG_DEBUG("ui", "refit: ship {} is the special unit, refused", index);
            return notice(kESpecialUnit);
        }
        if (!s.buildable) {
            OPENMOO2_LOG_DEBUG("ui", "refit: ship {} has no yard that can build it, refused", index);
            return notice(kENoYard);
        }
        if (s.captured) {
            OPENMOO2_LOG_DEBUG("ui", "refit: ship {} is captured, refused", index);
            return notice(kECapturedShip);
        }
        if (s.officer >= 0 && art_->confirm) {
            // The question names the leader with the rank word, as the original does (#509).
            const std::size_t rank = kEShipRank + std::min<std::size_t>(s.officer_level, kMaxRank);
            const std::string officer = art_->texts.e_string(rank) + " " + s.officer_name;
            const std::string text = format_game_text(art_->texts.e_string(kEOfficerQuestion),
                                                      std::array<FormatArg, 1>{std::string_view{officer}});
            OPENMOO2_LOG_DEBUG("ui", "refit: ship {} has an officer, asking", index);
            return push_over(*this,
                             std::make_unique<ConfirmBoxScreen>(art_->confirm, art_->fonts, text,
                                                                [this, index](bool yes) { pending_ = {index, yes}; }));
        }
        OPENMOO2_LOG_DEBUG("ui", "refit: ship {} chosen", index);
        return chosen_(index, false);
    }
    return Transition::stay();
}

// The answer about the officer is acted on in the next tick.
Transition RefitShipScreen::tick() {
    ++state_.frame;
    if (pending_) {
        const auto [index, pool] = *pending_;
        pending_.reset();
        OPENMOO2_LOG_DEBUG("ui", "refit: ship {} chosen, officer to the pool {}", index, pool);
        return chosen_(index, pool);
    }
    return Transition::stay();
}

RefitDesignScreen::RefitDesignScreen(std::shared_ptr<const sim::BuildScreenView> view,
                                     std::shared_ptr<const RefitPopupArt> art, std::size_t ship, Chosen chosen,
                                     std::function<Transition()> design_screen)
    : view_(std::move(view)),
      art_(std::move(art)),
      chosen_(std::move(chosen)),
      design_screen_(std::move(design_screen)) {
    state_.ship = ship;
    OPENMOO2_LOG_DEBUG("ui", "refit: design choice opened for ship {}", ship);
}

void RefitDesignScreen::draw(Surface& surface) {
    draw_refit_design_popup(surface, *art_, *view_, state_);
}

std::vector<HeldButton> RefitDesignScreen::held_buttons() const {
    std::vector<HeldButton> out{held_button(art_->cancel[1], kRefitCancelAt),
                                {.field = refit_design_row_rect(kRefitDesignLineField)}};
    for (int row = 0; row < 5; ++row) {
        if (view_->refit_designs[static_cast<std::size_t>(row)].named) {
            out.push_back({.field = refit_design_row_rect(row)});
        }
    }
    return out;
}

// It begins on the first design that fits the ship, else on the line that leads to the design screen.
MarkFields RefitDesignScreen::mark_fields() const {
    constexpr std::int32_t kLettersUp = 4;  // the names stand at the head of their fields
    MarkFields out;
    std::optional<std::size_t> fits;
    for (int row = 0; row < 5; ++row) {
        const sim::RefitDesign& d = view_->refit_designs[static_cast<std::size_t>(row)];
        if (!d.named) {
            continue;
        }
        if (!fits && d.hull == view_->refit_ships[state_.ship].hull) {
            fits = out.places.size();
        }
        out.add_line(refit_design_row_rect(row), row, kLettersUp);
    }
    out.first = fits.value_or(out.places.size());
    out.add_line(refit_design_row_rect(kRefitDesignLineField), kRefitDesignLineField, kLettersUp);
    out.add_button(held_button(art_->cancel[0], kRefitCancelAt).field);
    return out;
}

// The help of this window (0xC1E74): not a list of areas but a title and a text of the program for CANCEL, a design,
// the line below them and everything else, the build screen beside the window too.
Transition RefitDesignScreen::explain(render::Point at) const {
    constexpr std::size_t kLine = 0x326, kWindow = 0x328, kCancel = 0x32A;  // a title, its text is the next one
    constexpr std::size_t kDesignText = 0x324, kDesignTitle = 0x325;
    const BuildScreenTexts& t = art_->texts;
    const std::size_t number = held_button(art_->cancel[1], kRefitCancelAt).field.contains(at) ? kCancel
                               : refit_design_row_rect(kRefitDesignLineField).contains(at)     ? kLine
                                                                                               : kWindow;
    std::string title = t.e_string(number);
    std::string text = t.e_string(number + 1);
    for (int row = 0; row < 5; ++row) {
        const sim::RefitDesign& d = view_->refit_designs[static_cast<std::size_t>(row)];
        if (d.named && refit_design_row_rect(row).contains(at)) {
            const std::string_view ship{view_->refit_ships[state_.ship].name};
            title = t.e_string(kDesignTitle);
            text = format_game_text(t.e_string(kDesignText), std::array<FormatArg, 2>{ship, std::string_view{d.name}});
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "refit: help of the design choice at {},{}", at.x, at.y);
    return push_over(*this,
                     std::make_unique<TitledBoxScreen>(art_->notice, art_->fonts, std::move(title), std::move(text)));
}

// Hover, Escape, the help, cancel, the design screen line, or a design of the ship's hull size.
Transition RefitDesignScreen::handle(const InputEvent& event) {
    const auto cancel_rect = [&] {
        return art_->cancel[0]
                   ? render::Rect{kRefitCancelAt.x, kRefitCancelAt.y, art_->cancel[0]->size.w, art_->cancel[0]->size.h}
                   : render::Rect{};
    };
    if (event.type == InputEvent::Type::mouse_move) {
        state_.hover = -1;
        for (int row = 0; row < 5; ++row) {
            if (view_->refit_designs[static_cast<std::size_t>(row)].named &&
                refit_design_row_rect(row).contains(event.pos)) {
                state_.hover = row;
            }
        }
        if (refit_design_row_rect(kRefitDesignLineField).contains(event.pos)) {
            state_.hover = 5;
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        OPENMOO2_LOG_DEBUG("ui", "refit: key in the design choice, closing {}", event.key == Key::escape);
        return event.key == Key::escape ? Transition::pop() : Transition::stay();
    }
    if (event.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (event.button == MouseButton::right) {
        return explain(event.pos);
    }
    if (event.button != MouseButton::left) {
        return Transition::stay();
    }
    if (cancel_rect().contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "refit: design choice closed by cancel");
        return Transition::pop();
    }
    if (refit_design_row_rect(kRefitDesignLineField).contains(event.pos)) {
        OPENMOO2_LOG_DEBUG("ui", "refit: design screen asked for");
        return design_screen_ ? design_screen_() : Transition::pop();
    }
    const sim::RefitShip& ship = view_->refit_ships[state_.ship];
    for (int row = 0; row < 5; ++row) {
        const sim::RefitDesign& d = view_->refit_designs[static_cast<std::size_t>(row)];
        if (!d.named || !refit_design_row_rect(row).contains(event.pos)) {
            continue;
        }
        if (d.hull == ship.hull) {
            OPENMOO2_LOG_DEBUG("ui", "refit: design row {} chosen", row);
            return chosen_(row);
        }
        OPENMOO2_LOG_DEBUG("ui", "refit: design row {} has another hull size, refused", row);
        return push_over(
            *this, std::make_unique<NoticeBoxScreen>(art_->notice, art_->fonts, art_->texts.e_string(kEWrongSize)));
    }
    return Transition::stay();
}

}  // namespace openmoo2::ui
