// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/races_screen.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>
#include <utility>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/key_sounds.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/units.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kRaces = "RACES.LBX";
// Text numbers of the messages and treaty words.
// Entries of RACES.LBX (docs/re/diplomacy-screen.md "Pictures").
constexpr std::size_t kEntryBackground = 0;
constexpr std::size_t kEntryPointer = 4;
constexpr std::size_t kEntryCarryMark = 1;
constexpr std::size_t kEntryKnob = 2;
constexpr std::size_t kEntryMoodBar = 3;
constexpr std::size_t kEntryReturn = 9;
constexpr std::size_t kEntryEspionage = 10;  // + panel
constexpr std::size_t kEntrySabotage = 17;   // + panel
constexpr std::size_t kEntryHide = 24;       // + panel
constexpr std::size_t kEntryCross = 31;
constexpr std::size_t kEntryPortrait = 32;  // + race
constexpr std::size_t kEntrySpyIcon = 46;   // + race
constexpr std::array<std::size_t, 4> kEntryChosenButton{8, 7, 60, 6};
constexpr std::array<std::size_t, 5> kEntryWho{5, 61, 62, 5, 63};  // by text language (0 English, 1 German ...)

// BILLTEXT.LBX messages.
constexpr std::size_t kMsgMood = 0x21;
constexpr std::size_t kMsgIgnored = 0x32;
constexpr std::size_t kMsgNoContact = 0x33;
constexpr std::size_t kMsgSpy = 0x34;
constexpr std::size_t kMsgAgent = 0x35;
constexpr std::size_t kMsgResearch = 0x39;
constexpr std::size_t kMsgTrade = 0x3A;
constexpr std::size_t kMsgGiving = 0x3B;
constexpr std::size_t kMsgReceiving = 0x3C;
constexpr unsigned char kNumberCode = 0x82;  // the number placeholder inside the messages
constexpr std::size_t kETreaty = 0x275;      // + treaty number: the treaty words (E strings)

// Places of one empire's panel.
struct PanelPlace {
    std::int32_t portrait_x, portrait_y;  // the portrait picture
    std::int32_t bar_x, bar_y;            // the mood bar picture
    std::int32_t knob_x;                  // the slider knob
    std::int32_t text_x, text_y;          // the NO CONTACT text anchor and the treaty text box origin
    std::int32_t strip_x, strip_y;        // the spy mode strip
    std::int32_t box_x, box_y;            // the spy icon box (x0, y0)
};

// The seven panels: four down the left, three down the right (the original's tables).
constexpr std::array<PanelPlace, sim::kRacePanels> kPanels{{
    {21, 49, 105, 49, 96, 125, 50, 120, 126, 121, 98},
    {21, 156, 105, 155, 96, 125, 157, 120, 233, 121, 205},
    {21, 262, 105, 262, 96, 125, 262, 120, 338, 121, 311},
    {21, 369, 105, 370, 96, 125, 366, 120, 445, 121, 417},
    {544, 50, 528, 49, 520, 333, 50, 332, 126, 333, 98},
    {544, 157, 528, 156, 520, 333, 157, 332, 233, 333, 206},
    {544, 262, 528, 261, 520, 333, 262, 332, 338, 333, 311},
}};
// The page buttons: the place of the REPORT button in the background, cut narrower, without its word and with an arrow.
constexpr std::size_t kEntryReport = 7;
constexpr render::Rect kReportPlace{426, 421, 93, 20};
constexpr render::Point kReportInPlace{3, 2};           // the button's picture in it
constexpr render::Rect kReportWord{18, 6, 57, 9};       // the word in the place ...
constexpr render::Rect kReportWordHeld{20, 7, 57, 10};  // ... and pressed
constexpr std::int32_t kArrowSize = 8;                  // as high as the word
constexpr std::uint8_t kArrowInk = 122, kArrowLit = 135, kArrowLitEdge = 93, kArrowOff = 22;  // the words' colours
constexpr render::Size kPageButton{44, 20};
constexpr std::int32_t kPageMiddle = 557, kPageTop = 393, kPageWords = 24;  // "1/2" between the buttons

constexpr std::int32_t kBoxWidth = 187;  // the spy icon box and the treaty text box
constexpr std::int32_t kIconWidth = 28;
constexpr std::int32_t kSpyRowHeight = 25;             // of a frame round icons
constexpr render::Rect kHomeSpies{332, 392, 282, 24};  // the icons of the spies at home
constexpr std::int32_t kHomeSpiesWithPages = 160;      // their width beside the page buttons
constexpr render::Point kCarriedAt{3, 2};              // of the picture with the carried icons, from the pointer
constexpr render::Point kCarryMarkAt{1, 1}, kCarryNumberAt{8, 4};  // in it
constexpr std::uint8_t kPulse = 255;                               // the entry of the frames that follow the pointer
constexpr std::int32_t kTextBoxHeight = 43;  // the treaty text box: centred vertically, squeezed to this height

// The mood slider: y of the knob above the bottom of the bar by (attitude + 100) / 8.
constexpr std::array<std::uint8_t, 26> kKnobY{74, 72, 68, 66, 62, 60, 56, 54, 50, 48, 44, 42, 38,
                                              36, 32, 30, 26, 24, 20, 18, 14, 12, 8,  6,  2,  0};
// The mood word: the first of the 17 words whose limit is not below attitude + 100.
constexpr std::array<std::uint8_t, 17> kMoodLimits{9,   21,  33,  45,  57,  69,  81,  93, 107,
                                                   119, 131, 143, 155, 167, 179, 191, 255};
// The portrait frame colours by empire colour: outer ring, inner ring and the four corner pixels.
constexpr std::array<std::uint8_t, 8> kFrameOuter{67, 139, 147, 38, 61, 95, 106, 47};
constexpr std::array<std::uint8_t, 8> kFrameInner{70, 138, 149, 35, 59, 96, 110, 49};
constexpr std::array<std::uint8_t, 8> kFrameCorner{72, 97, 150, 26, 57, 116, 158, 73};

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
constexpr Colours kTextColours{176, 185, 181, 182, 184, 185, 185, 186};  // treaty lines, NO CONTACT, the spy line
constexpr Colours kNameColours{176, 191, 183, 185, 187, 188, 191, 191};  // the leader name, IGNORED

// A text style, with an outline where asked.
render::TextStyle make_style(std::size_t font, const Colours& colours, unsigned outline = 0,
                             std::uint8_t outline_colour = 0) {
    render::TextStyle s;
    s.font = font;
    s.colours = colours;
    s.outline_style = outline;
    s.outline_colour = outline_colour;
    return s;
}

// Text centred on x.
void print_centered(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                    std::int32_t y, std::string_view text) {
    const auto& clip = surface.clip();
    render::draw_text(surface.pixels(), fonts, style, {x - render::text_width(fonts, style, text) / 2, y}, text,
                      clip ? &*clip : nullptr);
}

// Draws a picture that may be missing.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

// The portrait's frame (76 x 88): two rings in the empire's colour and four corner pixels.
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
    const EmpireInk ink(surface.palette(), kRacesEmpires, colour);
    ring(0, ink(kFrameOuter[ink.row()]));
    ring(1, ink(kFrameInner[ink.row()]));
    for (const render::Point corner : {render::Point{0, 0}, {75, 0}, {0, 87}, {75, 87}}) {
        fb.put({x + corner.x, y + corner.y}, ink(kFrameCorner[ink.row()]));
    }
}

// A page button: the word's button with its place, made narrower, and an arrow instead of the word.
std::shared_ptr<const render::Sprite> make_page_button(const PixelImage& place, render::Rect word,
                                                       const formats::Vga6Palette& palette, bool on,
                                                       RacesPageLook look) {
    PixelImage button = with_width(blank_face(place, word, palette), kPageButton.w);
    const bool held = look == RacesPageLook::held;
    const std::uint8_t ink = held ? kArrowLit : (look == RacesPageLook::end ? kArrowOff : kArrowInk);
    const std::int32_t sink = held ? 1 : 0;  // the pressed word stands lower and further right too
    const std::int32_t left = (kPageButton.w - kArrowSize) / 2 + 2 * sink;
    for (std::int32_t row = 0; row < kArrowSize; ++row) {
        const std::int32_t length = 2 * std::min(row + 1, kArrowSize - row);
        for (std::int32_t k = 0; k < length; ++k) {
            const std::int32_t x = on ? k : kArrowSize - 1 - k;
            const bool edge = held && k + 2 >= length;
            button.set(left + x, word.y + sink + row, edge ? kArrowLitEdge : ink);
        }
    }
    auto sprite = std::make_shared<render::Sprite>();
    sprite->size = button.size;
    sprite->coding = render::Sprite::Coding::raw;
    for (const std::int16_t pixel : button.pixels) {  // the black around a button is a hole of the background
        sprite->bytes.push_back(pixel <= 0 ? kArrowInk : static_cast<std::uint8_t>(pixel));
    }
    return sprite;
}

// The page buttons in all looks from the background and the pressed REPORT button.
void make_page_buttons(RacesArt& art, const render::Sprite& pressed_report) {
    formats::Vga6Palette palette{};
    std::ranges::copy(art.palette->colours, palette.begin() + static_cast<std::ptrdiff_t>(art.palette->start));
    const PixelImage place = cropped(to_pixels(*art.background), kReportPlace);
    PixelImage pressed = place;
    const PixelImage button = to_pixels(pressed_report);
    for (std::int32_t y = 0; y < button.size.h; ++y) {
        for (std::int32_t x = 0; x < button.size.w; ++x) {
            if (button.at(x, y) != PixelImage::kClear) {
                pressed.set(kReportInPlace.x + x, kReportInPlace.y + y, button.at(x, y));
            }
        }
    }
    for (std::size_t on = 0; on < art.page_buttons.size(); ++on) {
        for (const auto look : {RacesPageLook::ready, RacesPageLook::held, RacesPageLook::end}) {
            const bool held = look == RacesPageLook::held;
            art.page_buttons[on][static_cast<std::size_t>(look)] =
                make_page_button(held ? pressed : place, held ? kReportWordHeld : kReportWord, palette, on == 1, look);
        }
    }
}

// A frame one pixel wide.
void draw_box(Surface& surface, const render::Rect& r, std::uint8_t colour) {
    auto& fb = surface.pixels();
    for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
        fb.put({x, r.y}, colour);
        fb.put({x, r.y + r.h - 1}, colour);
    }
    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
        fb.put({r.x, y}, colour);
        fb.put({r.x + r.w - 1, y}, colour);
    }
}

// The viewer's spies in the row of `empire` (his own number = at home), without the carried ones.
std::int32_t spies_at(const sim::RacesView& view, const RacesState& state, std::uint8_t empire) {
    std::int32_t count = empire == view.viewer ? view.spies_home : 0;
    for (const sim::RaceRow& row : view.rows) {
        count = row.empire == empire && empire != view.viewer ? row.spies : count;
    }
    return state.carried && state.carried->from == empire ? std::max(count - state.carried->count, 0) : count;
}

bool is_known(const sim::RaceRow& row) {
    return row.contact && !row.eliminated;
}

// Whose row a line of icons is; nothing for an empty panel and for an empire that is gone or not met.
std::optional<std::uint8_t> owner_of_row(const sim::RacesView& view, const RacesState& state, std::size_t row) {
    if (row == kHomeRow) {
        return static_cast<std::uint8_t>(view.viewer);
    }
    const std::size_t k = state.page * sim::kRacePanels + row;
    return k < view.rows.size() && is_known(view.rows[k]) ? std::optional{view.rows[k].empire} : std::nullopt;
}

void draw_spy_row(Surface& surface, const RacesArt& art, const sim::RacesView& view, const render::Rect& row,
                  std::int32_t count) {
    const std::int32_t step = spy_icon_step(row.w, count);
    for (std::int32_t i = 0; i < count; ++i) {
        draw_sprite(surface, art.spy_icons[std::min<std::size_t>(view.viewer_race, 13)], {row.x + i * step, row.y});
    }
}

// The icons of every row: as many as spies, closer together when they do not fit side by side.
void draw_spy_rows(Surface& surface, const RacesArt& art, const sim::RacesView& view, const RacesState& state) {
    const bool pages = races_pages(view.rows.size()) > 1;
    for (std::size_t r = 0; r <= kHomeRow; ++r) {
        if (const auto owner = owner_of_row(view, state, r)) {
            draw_spy_row(surface, art, view, races_spy_row(r, state.places, pages), spies_at(view, state, *owner));
        }
    }
}

// What follows the pointer: with a lit button the portrait of the panel under it is framed, else the icons a click
// would take, with their number (or the place of the first one when carried spies would be put down there).
void draw_pointed(Surface& surface, const RacesArt& art, const sim::RacesView& view, const RacesState& state) {
    for (std::size_t r = 0; r <= kHomeRow; ++r) {
        const auto owner = owner_of_row(view, state, r);
        if (!owner) {
            continue;
        }
        if (state.mode != RacesMode::none) {
            if (r != kHomeRow && races_lit_field(r, state.places).contains(state.pointer)) {
                draw_box(surface, races_portrait_rect(r, state.places), kPulse);
            }
            continue;
        }
        const bool pages = races_pages(view.rows.size()) > 1;
        if (!races_spy_field(r, state.places, pages).contains(state.pointer)) {
            continue;
        }
        const render::Rect row = races_spy_row(r, state.places, pages);
        const std::int32_t count = spies_at(view, state, *owner);
        if (count == 0) {
            if (state.carried) {
                draw_box(surface, {row.x, row.y, kIconWidth, row.h}, kPulse);
            }
            continue;
        }
        const std::int32_t step = spy_icon_step(row.w, count);
        const std::int32_t taken = spies_from(row, count, state.pointer.x);
        const std::int32_t left = row.x + (count - taken) * step;
        draw_box(surface, {left, row.y, (taken - 1) * step + kIconWidth, row.h}, kPulse);
        if (taken > 1 && art.fonts) {
            render::draw_text(surface.pixels(), *art.fonts, make_style(2, kNameColours, 4, 177), {left + 3, row.y + 3},
                              std::to_string(taken), nullptr);
        }
    }
}

// The pictures at the pointer: the carried spies with their mark and number, or the question of a lit button.
void draw_at_pointer(Surface& surface, const RacesArt& art, const sim::RacesView& view, const RacesState& state) {
    const render::Point at = state.pointer;
    if (at.x < 0) {
        return;  // the pointer has not been seen yet
    }
    if (state.mode != RacesMode::none) {
        if (state.pointer_size == 100 || !art.who) {
            draw_sprite(surface, art.who, original_pointer_place(at));
        } else {
            surface.clear_clip();
            draw_pointer(surface.pixels(), *pointer_from(*art.who), kPointerNormal, original_pointer_place(at),
                         state.pointer_size, 0, true);
        }
        return;
    }
    if (!state.carried) {
        return;
    }
    // Put together in a picture of its own, which is cut at the screen's edges, as in the original.
    render::Framebuffer8 picture({kBoxWidth, kSpyRowHeight}, 0);
    const std::int32_t count = state.carried->count;
    const std::int32_t step = spy_icon_step(kBoxWidth, count);
    const auto& icon = art.spy_icons[std::min<std::size_t>(view.viewer_race, 13)];
    for (std::int32_t i = 0; icon && i < count; ++i) {
        render::draw_sprite(picture, *icon, {i * step, 0}, nullptr);
    }
    if (art.carry_mark) {
        render::draw_sprite(picture, *art.carry_mark, kCarryMarkAt, nullptr);
    }
    if (count > 1 && art.fonts) {
        render::draw_text(picture, *art.fonts, make_style(2, kNameColours, 4, 177), kCarryNumberAt,
                          std::to_string(count), nullptr);
    }
    for (std::int32_t y = 0; y < kSpyRowHeight; ++y) {
        for (std::int32_t x = 0; x < kBoxWidth; ++x) {
            if (const std::uint8_t ink = picture.at({x, y}); ink != 0) {
                surface.pixels().put({at.x + kCarriedAt.x + x, at.y + kCarriedAt.y + y}, ink);
            }
        }
    }
}

// Capitals for the treaty word.
std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

}  // namespace

// The treaty text of a panel (docs/re/diplomacy-screen.md "Treaty text"): the treaty word, the research treaty, the
// trade treaty and the tribute, each on its own line; "no treaty" when nothing applies.
std::string races_treaty_text(const RacesTexts& texts, const sim::RaceRow& row, unsigned language) {
    std::string text;
    if (row.treaty > 0) {
        text = upper(texts.treaties[std::min<std::size_t>(row.treaty, 5)]);
    }
    const bool german = language == 1;
    if (row.research) {
        const bool negative = row.research_rp < 0;
        constexpr unsigned kItalian = 4;  // French and Spanish have the English word here, unlike the map
        const std::string_view unit =
            negative ? money_unit(language) : research_unit(german || language == kItalian ? language : 0);
        text += std::format("\r{}{}{}", texts.research, row.research_rp, unit);
    }
    if (row.trade) {
        text += std::format("\r{}{}{}", texts.trade, row.trade_bc, money_unit(language));
    }
    if (row.tribute_paid != 0 || row.tribute_taken != 0) {
        // The message's number code (0x82) takes the percentage: 5 per step of the arrangement.
        const std::string& message = row.tribute_paid != 0 ? texts.giving : texts.receiving;
        const std::int32_t percent = 5 * (row.tribute_paid != 0 ? row.tribute_paid : row.tribute_taken);
        text += '\r';
        for (const char c : message) {
            if (static_cast<unsigned char>(c) == kNumberCode) {
                text += std::to_string(percent);
            } else {
                text += c;
            }
        }
    }
    if (text.empty()) {
        text = texts.treaties[0];
    }
    return text;
}

Expected<std::shared_ptr<const RacesArt>, std::string> load_races_art(Assets& assets) {
    auto art = std::make_shared<RacesArt>();
    std::string error;
    const auto fail = [&](const std::string& what) {
        if (error.empty()) {
            error = std::format("races screen: {}", what);
        }
    };
    const auto load = [&](std::size_t entry, std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(kRaces, entry, frame);
        if (!s) {
            fail(s.error());
            return nullptr;
        }
        return *s;
    };
    // Palette and the blend colours.
    art->pointer_images = pointer_of_picture(assets, kRaces, kEntryPointer);
    if (auto picture = assets.picture(kRaces, kEntryBackground)) {
        art->palette = (*picture)->palette;
    } else {
        fail(picture.error());
    }
    if (auto blends = assets.blend_colours()) {
        art->blend_colours = *blends;
    } else {
        fail(blends.error());
    }
    // Background, slider, cross, portraits and spy icons.
    art->background = load(kEntryBackground);
    art->mood_bar = load(kEntryMoodBar);
    art->mood_knob = load(kEntryKnob);
    art->cross = load(kEntryCross);
    for (std::size_t race = 0; race < art->portraits.size(); ++race) {
        art->portraits[race] = load(kEntryPortrait + race);
        art->spy_icons[race] = load(kEntrySpyIcon + race);
    }
    // The three spy mode buttons of every panel, plain and chosen.
    for (std::size_t panel = 0; panel < sim::kRacePanels; ++panel) {
        for (std::size_t frame = 0; frame < 2; ++frame) {
            art->mode_buttons[panel][0][frame] = load(kEntryEspionage + panel, frame);
            art->mode_buttons[panel][1][frame] = load(kEntrySabotage + panel, frame);
            art->mode_buttons[panel][2][frame] = load(kEntryHide + panel, frame);
        }
    }
    for (std::size_t b = 0; b < kEntryChosenButton.size(); ++b) {
        art->chosen_buttons[b] = load(kEntryChosenButton[b], 1);
    }
    art->return_pressed = pressed_picture(assets, kRaces, kEntryReturn);
    art->carry_mark = load(kEntryCarryMark);
    // The archive of version 1.30 has no French and no Italian picture: the English one then.
    const auto who = assets.sprite(kRaces, kEntryWho[std::min<std::size_t>(assets.language(), kEntryWho.size() - 1)]);
    art->who = who ? *who : load(kEntryWho[0]);
    if (const auto report = assets.sprite(kRaces, kEntryReport, 1); report && art->background && art->palette) {
        make_page_buttons(*art, **report);
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else {
        fail(fonts.error());
    }
    // Messages and treaty words.
    const auto message = [&](std::size_t number) -> std::string {
        auto m = assets.language_message("BILLTEXT.LBX", number);
        if (!m) {
            fail(m.error());
            return {};
        }
        return *m;
    };
    for (std::size_t i = 0; i < art->texts.moods.size(); ++i) {
        art->texts.moods[i] = message(kMsgMood + i);
    }
    art->texts.ignored = message(kMsgIgnored);
    art->texts.no_contact = message(kMsgNoContact);
    art->texts.spy = message(kMsgSpy);
    art->texts.agent = message(kMsgAgent);
    art->texts.research = message(kMsgResearch);
    art->texts.trade = message(kMsgTrade);
    art->texts.giving = message(kMsgGiving);
    art->texts.receiving = message(kMsgReceiving);
    if (auto e = assets.e_strings()) {
        for (std::size_t i = 0; i < art->texts.treaties.size(); ++i) {
            auto text = (*e)->at(kETreaty + i);
            art->texts.treaties[i] = text ? std::string{*text} : std::string{};
        }
    } else {
        fail(e.error());
    }
    art->language = assets.language();
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const RacesArt>{std::move(art)};
}

namespace {

// A panel's places on the canvas. The spy mode buttons have their own gaps (RacesPlaces::mode_x).
PanelPlace panel_place(std::size_t panel, const RacesPlaces& places) {
    PanelPlace p = kPanels[panel];
    p.portrait_x += places.portrait_x(panel);
    p.bar_x += places.portrait_x(panel);
    p.knob_x += places.portrait_x(panel);
    p.text_x += places.text_x(panel);
    p.box_x += places.plate_x(panel);
    for (std::int32_t* y : {&p.portrait_y, &p.bar_y, &p.text_y, &p.strip_y, &p.box_y}) {
        *y += places.panel_y(panel);
    }
    return p;
}

render::Point mode_button_at(std::size_t panel, std::size_t mode, const RacesPlaces& places) {
    static constexpr std::array<std::int32_t, 3> dx{0, 76, 149};
    return {kPanels[panel].strip_x + dx[mode] + places.mode_x(panel, mode),
            kPanels[panel].strip_y + places.panel_y(panel)};
}

}  // namespace

void draw_races(Surface& surface, const RacesArt& art, const sim::RacesView& view, const RacesState& state) {
    const RacesPlaces& places = state.places;
    const std::int32_t box_width = kBoxWidth + places.half();
    surface.clear_clip();
    surface.fill(0);
    surface.set_blend_colours(art.blend_colours);
    surface.set_pointer_images(art.pointer_images);
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (std::ranges::any_of(view.rows, [](const sim::RaceRow& row) { return is_new_colour(row.colour); })) {
        add_empire_colours(surface, kRacesEmpires);
    }
    formats::Vga6Palette palette = surface.palette();
    palette[kPulse] = races_pulse(state.pulse);
    surface.set_palette(palette);
    draw_sprite(surface, state.wide_background ? state.wide_background : art.background, {0, 0});
    // The empires of the page.
    const std::size_t pages = races_pages(view.rows.size());
    const std::size_t first = std::min(state.page, pages - 1) * sim::kRacePanels;
    const std::size_t count = std::min(view.rows.size() - first, sim::kRacePanels);

    // The portraits with their frames, the mood sliders (an empty panel keeps its knob at the bottom).
    for (std::size_t k = 0; k < sim::kRacePanels; ++k) {
        const PanelPlace place = panel_place(k, places);
        if (k >= count) {
            draw_sprite(surface, art.mood_knob, {place.knob_x, place.bar_y + 75});
            continue;
        }
        const sim::RaceRow& row = view.rows[first + k];
        draw_sprite(surface, art.portraits[std::min<std::size_t>(row.race, 13)], {place.portrait_x, place.portrait_y});
        if (row.eliminated) {
            draw_sprite(surface, art.cross, {place.portrait_x, place.portrait_y});
        }
        draw_frame(surface, place.portrait_x, place.portrait_y, row.colour);
        draw_empire_sign(surface, {place.portrait_x + 8, place.portrait_y + 8}, row.colour);
        if (row.eliminated || !row.contact) {  // no slider: the knob rests at the bottom like in an empty panel
            draw_sprite(surface, art.mood_knob, {place.knob_x, place.bar_y + 75});
            continue;
        }
        draw_sprite(surface, art.mood_bar, {place.bar_x, place.bar_y});
        const std::int32_t level = std::clamp<std::int32_t>(row.attitude + 100, 0, 200);
        draw_sprite(surface, art.mood_knob,
                    {place.knob_x, place.bar_y + kKnobY[static_cast<std::size_t>(level >> 3)] - 6});
    }
    if (state.mode != RacesMode::none) {  // the chosen button's second frame
        const auto b = static_cast<std::size_t>(state.mode) - 1;
        draw_sprite(surface, art.chosen_buttons[b],
                    {kRacesButtons[b].x + places.buttons_x(), kRacesButtons[b].y + places.down()});
    }
    for (std::size_t on = 0; pages > 1 && on < 2; ++on) {
        const bool end = state.page == (on == 1 ? pages - 1 : 0);
        const auto look = end ? RacesPageLook::end : RacesPageLook::ready;
        const render::Rect at = races_page_button(on, places);
        draw_sprite(surface, art.page_buttons[on][static_cast<std::size_t>(look)], {at.x, at.y});
    }
    if (!art.fonts) {
        draw_spy_rows(surface, art, view, state);
        draw_pointed(surface, art, view, state);
        draw_at_pointer(surface, art, view, state);
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    if (pages > 1) {
        print_centered(surface, fonts, make_style(3, kTextColours), kPageMiddle + places.page_x(),
                       kPageTop + 4 + places.down(), std::format("{}/{}", state.page + 1, pages));
    }
    // Per empire: names, ignored mark, spy strip, spy icons and treaties.
    for (std::size_t k = 0; k < count; ++k) {
        const PanelPlace place = panel_place(k, places);
        const sim::RaceRow& row = view.rows[first + k];
        const render::TextStyle name_style = make_style(2, kNameColours, 4, 177);
        print_centered(surface, fonts, name_style, place.portrait_x + 38, place.portrait_y + 76, row.leader);
        if (row.ignored && !row.eliminated && row.contact) {
            print_centered(surface, fonts, make_style(1, kNameColours, 4, 177), place.portrait_x + 37,
                           place.portrait_y + 66, art.texts.ignored);
        }
        if (view.sees_all && !row.contact) {  // seen through the lore skill, not met
            print_centered(surface, fonts, make_style(4, kTextColours), place.text_x + 91, place.text_y + 10,
                           art.texts.no_contact);
        }
        if (row.eliminated || !row.contact) {
            continue;
        }
        // The spy mode strip: the chosen mode in its second frame.
        for (std::size_t m = 0; m < 3; ++m) {
            draw_sprite(surface, art.mode_buttons[k][m][row.spy_mode == m ? 1 : 0], mode_button_at(k, m, places));
        }
        // The treaty lines, centred in their box.
        render::ParagraphStyle ps;
        ps.font = 2;
        ps.colours[0] = kTextColours;
        ps.outline_style = 0;
        const std::string text = races_treaty_text(art.texts, row, art.language);
        const auto layout = render::squeeze_paragraph(fonts, ps, text, box_width, kTextBoxHeight);
        render::Point origin{place.text_x + 91, place.text_y + (kTextBoxHeight - layout.height()) / 2};
        // (centring of each line is done by drawing the lines one by one)
        for (std::size_t i = 0; i < layout.lines.size(); ++i) {
            render::ParagraphLayout one = layout;
            one.lines = {layout.lines[i]};
            std::int32_t w = 0;
            for (const auto& run : layout.lines[i].runs) {
                render::TextStyle ts = make_style(layout.style.font, kTextColours);
                ts.hspace = layout.style.hspace;
                w += render::text_width(fonts, ts, run.text);
            }
            render::draw_paragraph(surface.pixels(), fonts, one,
                                   {origin.x - w / 2, origin.y + static_cast<std::int32_t>(i) * layout.pitch}, nullptr);
        }
    }
    draw_spy_rows(surface, art, view, state);
    // The pointer on the mood slider: the mood word over the knob, over all texts and icons (a long one reaches the
    // treaty lines).
    if (state.hover >= 0 && static_cast<std::size_t>(state.hover) < count) {
        const auto k = static_cast<std::size_t>(state.hover);
        const sim::RaceRow& row = view.rows[first + k];
        if (row.contact && !row.eliminated) {
            const std::int32_t level = std::clamp<std::int32_t>(row.attitude + 100, 0, 200);
            std::size_t word = 0;
            while (word < kMoodLimits.size() - 1 && level > kMoodLimits[word]) {
                ++word;
            }
            const PanelPlace place = panel_place(k, places);
            print_centered(surface, fonts, make_style(2, kNameColours, 4, 177), place.bar_x + 4,
                           place.bar_y + kKnobY[static_cast<std::size_t>(level >> 3)] - 5, art.texts.moods[word]);
        }
    }
    // Empty panels: "no contact".
    for (std::size_t k = count; k < sim::kRacePanels; ++k) {
        const PanelPlace place = panel_place(k, places);
        print_centered(surface, fonts, make_style(4, kTextColours), place.text_x + 91, place.text_y + 10,
                       art.texts.no_contact);
    }
    // The viewer's spy values.
    const auto spy_value = [&](int value) {
        return state.spy_points ? std::format("{:+}", value) : std::format("{}%", value);
    };
    const std::string spy = art.texts.spy + spy_value(view.spy_attack);
    const std::string agent = art.texts.agent + spy_value(view.spy_defence);
    print_centered(surface, fonts, make_style(3, kTextColours), 466 + places.spy_x(), 372 + places.down(), spy);
    print_centered(surface, fonts, make_style(3, kTextColours), 567 + places.agent_x(), 372 + places.down(), agent);
    draw_pointed(surface, art, view, state);
    draw_at_pointer(surface, art, view, state);
}

render::Rect races_spy_row(std::size_t row, const RacesPlaces& places, bool pages) noexcept {
    if (row >= kHomeRow) {
        return {kHomeSpies.x + places.buttons_x(), kHomeSpies.y + places.down(),
                (pages ? kHomeSpiesWithPages : kHomeSpies.w) + places.half(), kHomeSpies.h};
    }
    const PanelPlace p = panel_place(row, places);
    return {p.box_x, p.box_y, kBoxWidth + places.half(), kSpyRowHeight};
}

// Six rows above the icons; one row and one column more at the end, at home four columns more at the left.
render::Rect races_spy_field(std::size_t row, const RacesPlaces& places, bool pages) noexcept {
    const render::Rect icons = races_spy_row(row, places, pages);
    return row >= kHomeRow ? render::Rect{icons.x - 4, icons.y - 6, icons.w + 4, icons.h + 6}
                           : render::Rect{icons.x, icons.y - 6, icons.w + 1, icons.h + 7};
}

std::int32_t spy_icon_step(std::int32_t width, std::int32_t count) noexcept {
    return count > 1 ? std::clamp((width - kIconWidth) / (count - 1), 0, kIconWidth) : kIconWidth;
}

std::int32_t spies_from(const render::Rect& row, std::int32_t count, std::int32_t x) noexcept {
    if (count <= 0) {
        return 0;
    }
    const std::int32_t step = std::max(spy_icon_step(row.w, count), 1);
    const std::int32_t used = step * (count - 1) + kIconWidth;
    return count - std::min(std::clamp(x - row.x, 0, used - 1) / step, count - 1);
}

render::Rect races_lit_field(std::size_t panel, const RacesPlaces& places) noexcept {
    const std::size_t k = std::min(panel, kPanels.size() - 1);
    const std::int32_t wide = kScreenSize.w / 2 + places.half();
    return {k < 4 ? 0 : wide, panel_place(k, places).portrait_y, wide, 89};
}

formats::Vga6 races_pulse(int step) noexcept {
    // The green part as the original's routine steps it (calculated with the routine itself); red and blue follow it
    // from (10, 20, 5) to (40, 60, 10). It stands still for a player who wants no movement.
    constexpr std::array<int, kRacesPulseSteps> kGreen{28, 35, 42, 49, 56, 59, 52, 45, 38, 31, 24, 21};
    const int shown = access_look().calm ? 5 : (step % kRacesPulseSteps + kRacesPulseSteps) % kRacesPulseSteps;
    const int above = kGreen.at(static_cast<std::size_t>(shown)) - 20;
    return {static_cast<std::uint8_t>(10 + above * 30 / 40), static_cast<std::uint8_t>(20 + above),
            static_cast<std::uint8_t>(5 + above * 5 / 40)};
}

std::size_t races_pages(std::size_t rows) noexcept {
    return std::max<std::size_t>((rows + sim::kRacePanels - 1) / sim::kRacePanels, 1);
}

// Back is left of the words, on right of them.
render::Rect races_page_button(std::size_t direction, const RacesPlaces& places) noexcept {
    const std::int32_t middle = kPageMiddle + places.page_x();
    const std::int32_t x = direction == 0 ? middle - kPageWords / 2 - kPageButton.w : middle + kPageWords / 2;
    return {x, kPageTop + places.down(), kPageButton.w, kPageButton.h};
}

render::Rect races_portrait_rect(std::size_t panel, const RacesPlaces& places) noexcept {
    const PanelPlace p = panel_place(std::min(panel, kPanels.size() - 1), places);
    return {p.portrait_x, p.portrait_y, 76, 88};
}

render::Rect races_field_rect(std::size_t panel, const RacesPlaces& places) noexcept {
    const std::size_t k = std::min(panel, kPanels.size() - 1);
    const PanelPlace p = panel_place(k, places);
    // The right panels' portraits stand right of their plates, the left panels' left of them.
    const std::int32_t left = std::min(p.portrait_x, p.box_x);
    const std::int32_t right = std::max(p.portrait_x + 76, p.box_x + kBoxWidth + places.half());
    return {left, p.portrait_y, right - left, p.strip_y + 14 - p.portrait_y};
}

RacesScreen::RacesScreen(sim::RacesView view, std::shared_ptr<const RacesArt> art)
    : view_(std::move(view)), art_(std::move(art)) {
    OPENMOO2_LOG_DEBUG("ui", "races screen: opened, {} empires listed", view_.rows.size());
}

// A larger canvas moves the panels and continues the background.
void RacesScreen::canvas_changed() {
    state_.places = RacesPlaces::for_canvas(frame_size());
    state_.wide_background =
        !state_.places.original_size() && art_->background
            ? std::make_shared<const render::Sprite>(make_wide_races_background(*art_->background, state_.places))
            : nullptr;
    state_.hover = -1;
}

const sim::RaceRow* RacesScreen::shown(std::size_t panel) const {
    const std::size_t k = state_.page * sim::kRacePanels + panel;
    return panel < sim::kRacePanels && k < view_.rows.size() ? &view_.rows[k] : nullptr;
}

sim::RaceRow* RacesScreen::shown(std::size_t panel) {
    const std::size_t k = state_.page * sim::kRacePanels + panel;
    return panel < sim::kRacePanels && k < view_.rows.size() ? &view_.rows[k] : nullptr;
}

// The next page or the one before; the chosen button at the bottom right stays chosen.
void RacesScreen::turn_page(bool on) {
    const std::size_t last = races_pages(view_.rows.size()) - 1;
    const std::size_t page = on ? std::min(state_.page + 1, last) : state_.page - std::min<std::size_t>(state_.page, 1);
    if (page != state_.page) {
        state_.page = page;
        state_.hover = -1;
        mode_spent_ = mode_spent_ || mode_held_;  // the held mode was one of the other page
        mode_held_ = false;
        OPENMOO2_LOG_DEBUG("ui", "races screen: page {} of {}", page + 1, last + 1);
    }
}

// The original's help; the line with the page has none.
ScreenHelp RacesScreen::help() const {
    ScreenHelp out = state_.places.help();
    if (races_pages(view_.rows.size()) > 1) {
        const render::Rect back = races_page_button(0, state_.places);
        const render::Rect on = races_page_button(1, state_.places);
        out.own.push_back({back.x, back.y, on.x + on.w - back.x, back.h});
    }
    return out;
}

namespace {
// Without a met, living empire the four buttons have no fields in the original (verified 2026-12-23).
bool knows_somebody(const sim::RacesView& view) {
    return std::ranges::any_of(view.rows, [](const sim::RaceRow& row) { return row.contact && !row.eliminated; });
}
}  // namespace

// Return, the four mode buttons and the spy modes of the listed empires.
MarkFields RacesScreen::mark_fields() const {
    // MarkFields::names: the empire times this, then the panel, the three spy buttons, the spies.
    constexpr std::int64_t kPlacesPerEmpire = 256;
    constexpr std::int64_t kModes = 1;
    constexpr std::int64_t kSpies = 4;
    MarkFields out;
    const std::size_t pages = races_pages(view_.rows.size());
    for (std::size_t r = 0; r <= kHomeRow; ++r) {
        const auto owner = owner_of_row(view_, state_, r);
        if (!owner) {
            continue;
        }
        const std::int64_t name = *owner * kPlacesPerEmpire;
        if (state_.mode != RacesMode::none) {
            if (r != kHomeRow) {
                out.add(races_lit_field(r, state_.places), name);
                // The panel without the frame round it: from the portrait to the end of the text, or the other way.
                const PanelPlace p = panel_place(r, state_.places);
                const bool left = r < 4;
                constexpr std::int32_t kLeftWidth = 291, kRightWidth = 290, kStripRows = 13;
                out.lit_rows.push_back({(left ? p.portrait_x : p.box_x) - 2, p.portrait_y - 1,
                                        (left ? kLeftWidth : kRightWidth) + state_.places.half(),
                                        p.strip_y + kStripRows - p.portrait_y + 1});
            }
            continue;
        }
        for (std::uint8_t m = 0; m < 3 && r != kHomeRow; ++m) {
            if (const auto& sprite = art_->mode_buttons[r][m][0]) {
                const render::Point corner = mode_button_at(r, m, state_.places);
                out.add({corner.x, corner.y, sprite->size.w, sprite->size.h}, name + kModes + m);
            }
        }
        if (!spies_handler_) {
            continue;
        }
        const render::Rect icons = races_spy_row(r, state_.places, pages > 1);
        if (state_.carried) {  // they can be put down in every row
            out.first = state_.carried->from == *owner ? out.places.size() : out.first;
            out.add(icons, name + kSpies);
            continue;
        }
        // The icon that is pressed is taken with all to its right.
        const std::int32_t count = spies_at(view_, state_, *owner);
        const std::int32_t step = spy_icon_step(icons.w, count);
        for (std::int32_t i = 0; i < count; ++i) {
            out.add({icons.x + i * step, icons.y, std::max(step, std::int32_t{1}), icons.h}, name + kSpies + i);
        }
    }
    for (const HeldButton& held : held_buttons()) {
        if (!held.own) {
            out.add_button(held.field);
        }
    }
    if (pages > 1) {
        const render::Rect back = races_page_button(0, state_.places);
        const render::Rect on = races_page_button(1, state_.places);
        out.page_up = state_.page > 0 ? std::optional{back} : std::nullopt;
        out.page_down = state_.page + 1 < pages ? std::optional{on} : std::nullopt;
        out.steps = {back, on};
    }
    return out;
}

std::vector<HeldButton> RacesScreen::held_buttons() const {
    std::vector<HeldButton> out{held_button(
        art_->return_pressed, {kRacesReturnAt.x + state_.places.return_x(), kRacesReturnAt.y + state_.places.down()})};
    for (std::size_t b = 0; knows_somebody(view_) && b < kRacesButtons.size(); ++b) {
        out.push_back(held_button(art_->chosen_buttons[b], {kRacesButtons[b].x + state_.places.buttons_x(),
                                                            kRacesButtons[b].y + state_.places.down()}));
    }
    const std::size_t pages = races_pages(view_.rows.size());
    for (std::size_t on = 0; pages > 1 && on < 2; ++on) {
        const render::Rect at = races_page_button(on, state_.places);
        if (state_.page != (on == 1 ? pages - 1 : 0)) {
            const auto& held = art_->page_buttons[on][static_cast<std::size_t>(RacesPageLook::held)];
            out.push_back({.field = at, .picture = held.get(), .at = {at.x, at.y}});
        }
    }
    // The spy modes follow the button themselves; named so a press beside them that ends on one chooses it.
    for (std::size_t k = 0; state_.mode == RacesMode::none && shown(k) != nullptr; ++k) {
        const sim::RaceRow& row = *shown(k);
        for (std::uint8_t m = 0; m < 3 && is_known(row); ++m) {
            const auto& sprite = art_->mode_buttons[k][m][0];
            const render::Point corner = mode_button_at(k, m, state_.places);
            if (sprite) {
                out.push_back({.field = {corner.x, corner.y, sprite->size.w, sprite->size.h}, .own = true});
            }
        }
    }
    return out;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// RETURN and the four modes are buttons, the spy modes of the empires fields; panels, spies and moods are silent.
ClickSound RacesScreen::click_sound(render::Point at) const {
    for (const HeldButton& b : held_buttons()) {
        if (b.field.contains(at)) {
            return b.own ? ClickSound::field : ClickSound::button;
        }
    }
    return ClickSound::none;
}

// The four buttons have no field, and so no key, while nobody is known.
ClickSound RacesScreen::key_sound(const InputEvent& event) const {
    return field_key(event) == kEscapeKey || knows_somebody(view_) ? Screen::key_sound(event) : ClickSound::none;
}

// The spy mode buttons of a listed empire's panel (the strip's pictures are the hot rectangles). Unlike every other
// button they count while they are held: the original keeps the mode also when the button is let go beside them
// (verified 2026-12-23, the mode is still set after the screen was left).
bool RacesScreen::choose_spy_mode(render::Point at) {
    for (std::size_t k = 0; spy_handler_ && state_.mode == RacesMode::none && shown(k) != nullptr; ++k) {
        sim::RaceRow& row = *shown(k);
        if (!row.contact || row.eliminated) {
            continue;
        }
        for (std::uint8_t m = 0; m < 3; ++m) {
            const auto& sprite = art_->mode_buttons[k][m][0];
            const render::Point corner = mode_button_at(k, m, state_.places);
            if (sprite && render::Rect{corner.x, corner.y, sprite->size.w, sprite->size.h}.contains(at)) {
                const std::pair asked{row.empire, m};
                if (!mode_held_ || (row.spy_mode != m && refused_mode_ != asked)) {
                    OPENMOO2_LOG_DEBUG("ui", "races screen: spy mode {} chosen for empire {}", static_cast<int>(m),
                                       static_cast<int>(row.empire));
                    if (spy_handler_(row.empire, m)) {
                        row.spy_mode = m;  // until the next view: a pointer that moves on it asks once
                        refused_mode_.reset();
                    } else {
                        refused_mode_ = asked;
                    }
                }
                return true;
            }
        }
    }
    return false;
}

// Carried spies go back to where they were taken: they never left, so there is nothing to order.
void RacesScreen::put_spies_back() {
    if (state_.carried) {
        OPENMOO2_LOG_DEBUG("ui", "races screen: {} spies go back to place {}", state_.carried->count,
                           state_.carried->from);
        state_.carried.reset();
    }
}

// Puts the carried spies down in the row of `to`: as many as fit, the others stay on the pointer.
void RacesScreen::drop_spies(std::uint8_t to) {
    CarriedSpies& hand = *state_.carried;
    if (to == hand.from) {
        put_spies_back();
        return;
    }
    const std::int32_t room = sim::kMostSpies - spies_at(view_, state_, to);
    const auto count = static_cast<std::uint8_t>(std::clamp<std::int32_t>(hand.count, 0, std::max(room, 0)));
    OPENMOO2_LOG_DEBUG("ui", "races screen: {} of {} spies put down, from place {} to {}", count, hand.count, hand.from,
                       to);
    if (count == 0) {
        return;
    }
    if (!spies_handler_(hand.from, to, count)) {
        put_spies_back();
        return;
    }
    const auto change = [this](std::uint8_t place, int by) {  // until the next view
        std::uint8_t* number = place == view_.viewer ? &view_.spies_home : nullptr;
        for (sim::RaceRow& row : view_.rows) {
            number = place != view_.viewer && row.empire == place ? &row.spies : number;
        }
        if (number != nullptr) {
            *number = static_cast<std::uint8_t>(*number + by);
        }
    };
    change(hand.from, -int{count});
    change(to, count);
    hand.count = static_cast<std::uint8_t>(hand.count - count);
    if (hand.count == 0) {
        state_.carried.reset();
    }
}

// A click on a row of icons takes spies or puts the carried ones down; false beside the rows.
bool RacesScreen::click_spies(render::Point at) {
    const bool pages = races_pages(view_.rows.size()) > 1;
    for (std::size_t r = 0; spies_handler_ && state_.mode == RacesMode::none && r <= kHomeRow; ++r) {
        const auto owner = owner_of_row(view_, state_, r);
        if (!owner || !races_spy_field(r, state_.places, pages).contains(at)) {
            continue;
        }
        if (state_.carried) {
            drop_spies(*owner);
        } else if (const std::int32_t count = spies_at(view_, state_, *owner); count > 0) {
            const std::int32_t taken = spies_from(races_spy_row(r, state_.places, pages), count, at.x);
            state_.carried = CarriedSpies{.from = *owner, .count = static_cast<std::uint8_t>(taken)};
            forget_mark();  // it goes on from this row
            OPENMOO2_LOG_DEBUG("ui", "races screen: {} of {} spies taken from place {}", taken, count, *owner);
        }
        return true;
    }
    return false;
}

// A button switches its mode on; with one on, any button only leaves it.
void RacesScreen::press_button(std::size_t b) {
    put_spies_back();
    state_.mode = state_.mode == RacesMode::none ? static_cast<RacesMode>(b + 1) : RacesMode::none;
    OPENMOO2_LOG_DEBUG("ui", "races screen: mode now {}", static_cast<int>(state_.mode));
}

// Slider hover, Escape and button keys, spy modes, buttons, then a portrait.
Transition RacesScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        // The mood slider fields exist for the met, living empires.
        state_.pointer = event.pos;
        state_.hover = -1;
        for (std::size_t k = 0; state_.mode == RacesMode::none && shown(k) != nullptr; ++k) {
            const sim::RaceRow& row = *shown(k);
            const PanelPlace place = panel_place(k, state_.places);
            if (is_known(row) && render::Rect{place.bar_x - 6, place.bar_y - 6, 15, 95}.contains(event.pos)) {
                state_.hover = static_cast<std::int32_t>(k);
            }
        }
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        if (remake_input() && carrying()) {  // back first, as the colonists of a colony (#2565)
            put_spies_back();
            return Transition::stay();
        }
        OPENMOO2_LOG_DEBUG("ui", "races screen: closed by Escape");
        return Transition::pop();
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::character) {
        // The keys of the four buttons (the original's field table), in the order of kRacesButtons.
        constexpr std::string_view kKeys = "ardi";
        if (const auto b = kKeys.find(event.character); b != std::string_view::npos && knows_somebody(view_)) {
            press_button(b);
        }
        return Transition::stay();
    }
    // The pages; a list with one page has nothing to turn.
    if (event.type == InputEvent::Type::mouse_wheel) {
        turn_page(event.wheel < 0);
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        if (event.key == Key::page_down || event.key == Key::right) {
            turn_page(true);
        } else if (event.key == Key::page_up || event.key == Key::left) {
            turn_page(false);
        }
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_up && (event.button == MouseButton::left || !remake_input())) {
        mode_held_ = mode_spent_ = false;
    } else if (event.type == InputEvent::Type::mouse_move && mode_held_) {
        choose_spy_mode(event.pos);
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (render::Rect{kRacesReturnAt.x + state_.places.return_x(), kRacesReturnAt.y + state_.places.down(), 73, 18}
                .contains(event.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "races screen: closed by the return button");
            return Transition::pop();
        }
        for (std::size_t on = 0; races_pages(view_.rows.size()) > 1 && on < 2; ++on) {
            if (races_page_button(on, state_.places).contains(event.pos)) {
                turn_page(on == 1);
                return Transition::stay();
            }
        }
        // Which field counts (docs/re/diplomacy-screen.md "Click fields"): without a lit button none of them overlap,
        // and a click beside the rows of icons puts carried spies back before it does its own work. With one lit an
        // empire's panel is a single field over the icons and the spy buttons.
        if (click_spies(event.pos)) {
            return Transition::stay();
        }
        put_spies_back();
        mode_held_ = mode_spent_ = false;
        mode_held_ = choose_spy_mode(event.pos);
        if (mode_held_) {
            return Transition::stay();
        }
        // The four buttons choose a mode; while one is on, a click on any of them only leaves it.
        for (std::size_t b = 0; knows_somebody(view_) && b < kRacesButtons.size(); ++b) {
            if (kRacesButtons[b].contains(
                    {event.pos.x - state_.places.buttons_x(), event.pos.y - state_.places.down()})) {
                press_button(b);
                return Transition::stay();
            }
        }
        // A panel in the chosen mode: the scene of that empire. A click anywhere else puts the button out.
        const EmpireHandler& handler = state_.mode == RacesMode::audience      ? audience_handler_
                                       : state_.mode == RacesMode::report      ? report_handler_
                                       : state_.mode == RacesMode::declare_war ? war_handler_
                                                                               : ignore_handler_;
        if (state_.mode != RacesMode::none) {
            for (std::size_t k = 0; handler && shown(k) != nullptr; ++k) {
                const sim::RaceRow& row = *shown(k);
                if (is_known(row) && races_lit_field(k, state_.places).contains(event.pos)) {
                    OPENMOO2_LOG_DEBUG("ui", "races screen: empire {} picked in mode {}", static_cast<int>(row.empire),
                                       static_cast<int>(state_.mode));
                    state_.mode = RacesMode::none;  // the original starts the screen again after every action
                    return handler(row);
                }
            }
            state_.mode = RacesMode::none;
            OPENMOO2_LOG_DEBUG("ui", "races screen: mode left by a click beside the empires");
        }
    }
    return Transition::stay();
}

// Takes over a newer view when the caller has one.
Transition RacesScreen::tick() {
    if (pulse_clock_.tick()) {
        state_.pulse = (state_.pulse + 1) % kRacesPulseSteps;
    }
    if (refresh_) {
        if (auto view = refresh_()) {
            view_ = std::move(*view);
            state_.page = std::min(state_.page, races_pages(view_.rows.size()) - 1);
            // The game changed under the carried spies (an order taken back): they stay only when they are still there.
            if (state_.carried) {
                const CarriedSpies hand = *std::exchange(state_.carried, std::nullopt);
                if (spies_at(view_, state_, hand.from) >= hand.count) {
                    state_.carried = hand;
                }
            }
        }
    }
    return Transition::stay();
}

void RacesScreen::draw(Surface& surface) {
    state_.pointer_size = pointer_size();
    draw_races(surface, *art_, view_, state_);
}

// What hangs at the pointer lies over a pressed button's picture, too.
void RacesScreen::draw_over_held(Surface& surface) {
    state_.pointer_size = pointer_size();
    draw_at_pointer(surface, *art_, view_, state_);
}

int RacesScreen::pointer_cursor(render::Point /*at*/) const noexcept {
    const bool own = state_.mode != RacesMode::none ? art_->who != nullptr : state_.carried.has_value();
    return own && state_.pointer.x >= 0 ? kPointerNone : kPointerNormal;
}

}  // namespace openmoo2::ui
