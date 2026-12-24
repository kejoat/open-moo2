// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/races_screen.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/empire_look.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::string_view kRaces = "RACES.LBX";
// Text numbers of the messages and treaty words.
// Entries of RACES.LBX (docs/re/diplomacy-screen.md "Pictures").
constexpr std::size_t kEntryBackground = 0;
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
constexpr std::int32_t kBoxWidth = 187;  // the spy icon box and the treaty text box
constexpr std::int32_t kIconWidth = 28;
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
        std::string_view unit;
        switch (language) {
            case 1:
                unit = negative ? "MC" : "FP";
                break;
            case 4:
                unit = negative ? "BC" : "PR";
                break;
            default:
                unit = negative ? "BC" : "RP";
                break;
        }
        text += std::format("\r{}{}{}", texts.research, row.research_rp, unit);
    }
    if (row.trade) {
        text += std::format("\r{}{}{}", texts.trade, row.trade_bc, german ? "MC" : "BC");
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
    if (art.palette) {
        surface.apply(*art.palette);
    }
    if (std::ranges::any_of(view.rows, [](const sim::RaceRow& row) { return is_new_colour(row.colour); })) {
        add_empire_colours(surface, kRacesEmpires);
    }
    draw_sprite(surface, state.wide_background ? state.wide_background : art.background, {0, 0});
    const std::size_t count = std::min(view.rows.size(), sim::kRacePanels);

    // The portraits with their frames, the mood sliders (an empty panel keeps its knob at the bottom).
    for (std::size_t k = 0; k < sim::kRacePanels; ++k) {
        const PanelPlace place = panel_place(k, places);
        if (k >= count) {
            draw_sprite(surface, art.mood_knob, {place.knob_x, place.bar_y + 75});
            continue;
        }
        const sim::RaceRow& row = view.rows[k];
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
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    // Per empire: names, ignored mark, spy strip, spy icons and treaties.
    for (std::size_t k = 0; k < count; ++k) {
        const PanelPlace place = panel_place(k, places);
        const sim::RaceRow& row = view.rows[k];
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
        // The spy icons: as many as spies, squeezed to the box.
        if (row.spies > 0) {
            const std::int32_t n = row.spies;
            std::int32_t step = kIconWidth;
            if (n > 1) {
                step = std::clamp((box_width - kIconWidth) / (n - 1), 0, kIconWidth);
            }
            for (std::int32_t i = 0; i < n; ++i) {
                draw_sprite(surface, art.spy_icons[std::min<std::size_t>(view.viewer_race, 13)],
                            {place.box_x + i * step, place.box_y});
            }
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
    // The pointer on the mood slider: the mood word over the knob, over all texts (a long one reaches the treaty
    // lines).
    if (state.hover >= 0 && static_cast<std::size_t>(state.hover) < count) {
        const auto k = static_cast<std::size_t>(state.hover);
        const sim::RaceRow& row = view.rows[k];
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
    const std::string spy = std::format("{}{}%", art.texts.spy, view.spy_attack);
    const std::string agent = std::format("{}{}%", art.texts.agent, view.spy_defence);
    print_centered(surface, fonts, make_style(3, kTextColours), 466 + places.spy_x(), 372 + places.down(), spy);
    print_centered(surface, fonts, make_style(3, kTextColours), 567 + places.agent_x(), 372 + places.down(), agent);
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

namespace {
// Without a met, living empire the four buttons have no fields in the original (verified 2026-12-23).
bool knows_somebody(const sim::RacesView& view) {
    return std::ranges::any_of(view.rows, [](const sim::RaceRow& row) { return row.contact && !row.eliminated; });
}
}  // namespace

// Return, the four mode buttons and the spy modes of the listed empires.
std::vector<HeldButton> RacesScreen::held_buttons() const {
    std::vector<HeldButton> out{held_button(
        art_->return_pressed, {kRacesReturnAt.x + state_.places.return_x(), kRacesReturnAt.y + state_.places.down()})};
    for (std::size_t b = 0; knows_somebody(view_) && b < kRacesButtons.size(); ++b) {
        out.push_back(held_button(art_->chosen_buttons[b], {kRacesButtons[b].x + state_.places.buttons_x(),
                                                            kRacesButtons[b].y + state_.places.down()}));
    }
    // The spy modes follow the button themselves; named so a press beside them that ends on one chooses it.
    for (std::size_t k = 0; k < std::min(view_.rows.size(), kPanels.size()); ++k) {
        for (std::uint8_t m = 0; m < 3 && view_.rows[k].contact && !view_.rows[k].eliminated; ++m) {
            const auto& sprite = art_->mode_buttons[k][m][0];
            const render::Point corner = mode_button_at(k, m, state_.places);
            if (sprite) {
                out.push_back({.field = {corner.x, corner.y, sprite->size.w, sprite->size.h}, .own = true});
            }
        }
    }
    return out;
}

// The spy mode buttons of a listed empire's panel (the strip's pictures are the hot rectangles). Unlike every other
// button they count while they are held: the original keeps the mode also when the button is let go beside them
// (verified 2026-12-23, the mode is still set after the screen was left).
bool RacesScreen::choose_spy_mode(render::Point at) {
    for (std::size_t k = 0; spy_handler_ && k < std::min(view_.rows.size(), kPanels.size()); ++k) {
        sim::RaceRow& row = view_.rows[k];
        if (!row.contact || row.eliminated) {
            continue;
        }
        for (std::uint8_t m = 0; m < 3; ++m) {
            const auto& sprite = art_->mode_buttons[k][m][0];
            const render::Point corner = mode_button_at(k, m, state_.places);
            if (sprite && render::Rect{corner.x, corner.y, sprite->size.w, sprite->size.h}.contains(at)) {
                if (!mode_held_ || row.spy_mode != m) {
                    row.spy_mode = m;  // until the next view: a pointer that moves on it asks once
                    OPENMOO2_LOG_DEBUG("ui", "races screen: spy mode {} set for empire {}", static_cast<int>(m),
                                       static_cast<int>(row.empire));
                    spy_handler_(row.empire, m);
                }
                return true;
            }
        }
    }
    return false;
}

// A button switches its mode on; with one on, any button only leaves it.
void RacesScreen::press_button(std::size_t b) {
    state_.mode = state_.mode == RacesMode::none ? static_cast<RacesMode>(b + 1) : RacesMode::none;
    OPENMOO2_LOG_DEBUG("ui", "races screen: mode now {}", static_cast<int>(state_.mode));
}

// Slider hover, Escape and button keys, spy modes, buttons, then a portrait.
Transition RacesScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        // The mood slider fields exist for the met, living empires.
        state_.hover = -1;
        for (std::size_t k = 0; k < std::min(view_.rows.size(), kPanels.size()); ++k) {
            const sim::RaceRow& row = view_.rows[k];
            if (row.contact && !row.eliminated &&
                render::Rect{panel_place(k, state_.places).bar_x - 5, panel_place(k, state_.places).bar_y - 1, 16, 90}
                    .contains(event.pos)) {
                state_.hover = static_cast<std::int32_t>(k);
            }
        }
    }
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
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
    if (event.type == InputEvent::Type::mouse_up) {
        mode_held_ = false;
    } else if (event.type == InputEvent::Type::mouse_move && mode_held_) {
        choose_spy_mode(event.pos);
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        if (render::Rect{kRacesReturnAt.x + state_.places.return_x(), kRacesReturnAt.y + state_.places.down(), 73, 18}
                .contains(event.pos)) {
            OPENMOO2_LOG_DEBUG("ui", "races screen: closed by the return button");
            return Transition::pop();
        }
        mode_held_ = false;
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
        // A portrait in the chosen mode: the scene of that empire.
        const EmpireHandler& handler = state_.mode == RacesMode::audience      ? audience_handler_
                                       : state_.mode == RacesMode::report      ? report_handler_
                                       : state_.mode == RacesMode::declare_war ? war_handler_
                                                                               : ignore_handler_;
        if (state_.mode != RacesMode::none) {
            for (std::size_t k = 0; handler && k < std::min(view_.rows.size(), kPanels.size()); ++k) {
                const sim::RaceRow& row = view_.rows[k];
                if (row.contact && !row.eliminated && races_portrait_rect(k, state_.places).contains(event.pos)) {
                    OPENMOO2_LOG_DEBUG("ui", "races screen: empire {} picked in mode {}", static_cast<int>(row.empire),
                                       static_cast<int>(state_.mode));
                    state_.mode = RacesMode::none;  // the original starts the screen again after every action
                    return handler(row);
                }
            }
        }
    }
    return Transition::stay();
}

// Takes over a newer view when the caller has one.
Transition RacesScreen::tick() {
    if (refresh_) {
        if (auto view = refresh_()) {
            view_ = std::move(*view);
        }
    }
    return Transition::stay();
}

void RacesScreen::draw(Surface& surface) {
    draw_races(surface, *art_, view_, state_);
}

}  // namespace openmoo2::ui
