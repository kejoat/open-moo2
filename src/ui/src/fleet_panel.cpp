// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet box of the galaxy map: its layout, pictures, status line, drawing and input (docs/re/fleet-panel.md).
#include "openmoo2/ui/fleet_panel.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <limits>

#include "openmoo2/core/game_format.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/fleets_screen.hpp"

namespace openmoo2::ui {
namespace {

// Archives, the map window the box stays in, box sizes and the grid height per number of rows.
constexpr std::string_view kBuffer0 = "BUFFER0.LBX";
constexpr std::string_view kShips = "SHIPS.LBX";
constexpr std::size_t kShipsPerColour = 50;
constexpr std::size_t kShipPaletteEntry = 49;
// The entry with the 64 colours (192 to 255) of a fleet whose owner is no empire, by sim::SpecialOwner (0x585E0, #997).
constexpr std::array<std::size_t, sim::kSpecialOwners> kSpecialPalettes{413, 419, 417, 416, 414, 415, 418};
constexpr std::int32_t kMapLeft = 22;
constexpr std::int32_t kMapRight = 527;
constexpr std::int32_t kMapTop = 22;
constexpr std::int32_t kMapBottom = 421;
constexpr std::int32_t kSmallWidth = 198;
constexpr std::int32_t kLargeWidth = 217;
constexpr std::int32_t kGridHeights[3] = {56, 112, 169};
constexpr std::int32_t kLargeGridHeight = 169;

// BUFFER0.LBX entries.
constexpr std::size_t kEntryNameLarge = 51, kEntryNameSmall = 52, kEntryGridLarge = 53, kEntryGridSmall = 54;
constexpr std::size_t kEntryBottomLarge = 55, kEntryBottomSmall = 56, kEntryScrollBar = 57, kEntrySelection = 11;
constexpr std::size_t kEntryAll = 60;
// Button pictures: 61..66 large, 67..72 small, in the order attack, engage, colonise, transport, outpost, close.
constexpr std::size_t kEntryButtonLarge = 61, kEntryButtonSmall = 67;
// PanelButton -> offset in the entry run (the two sizes order colonise and engage differently).
constexpr std::array<std::size_t, 6> kButtonOrderSmall = {5, 4, 2, 1, 3, 0};
constexpr std::array<std::size_t, 6> kButtonOrderLarge = {5, 4, 1, 2, 3, 0};

// H strings of the status line (HESTRNGS entry numbers, docs/re/fleet-panel.md "Status line").
constexpr std::size_t kHTransitEta = 0x6B;  // "ETA n turn" (0x6C: turns), a fleet in transit
constexpr std::size_t kHFleet = 102, kHOrbiting = 103, kHToExtraStar = 104, kHTurnTo = 105, kHEta = 107,
                      kHBlackHole = 109, kHImmobile = 110, kHParsecTo = 111, kHBlockedRange = 113, kHFlux = 115,
                      kHParsecs = 235;
constexpr std::size_t kHUnknownStar = 0x94;  // the lists' word for a star the player knows nothing about

// Text: font and the 8 colour slots of the green and the red sets (docs/re/fleet-panel.md "Texts").
constexpr std::size_t kTextFont = 3;
constexpr std::size_t kTitleFont = 4;
// Fonts 3 and 4 use the first slots: slot 0 the dark shade, slot 1 the body, font 4 also slot 2 (an edge colour).
constexpr std::array<std::uint8_t, 8> kGreenTitle = {111, 115, 113, 113, 113, 113, 113, 113};
constexpr std::array<std::uint8_t, 8> kRedTitle = {75, 78, 77, 77, 77, 77, 77, 77};  // the guardian and the monsters
constexpr std::size_t kEInvaders = 658;                                              // the name of the invaders
constexpr std::array<std::uint8_t, 8> kGreen = {112, 115, 115, 115, 115, 115, 115, 115};
constexpr std::array<std::uint8_t, 8> kRed = {75, 80, 80, 80, 80, 80, 80, 80};

// An H string of the player's data, empty when it is missing.
std::string h_text(const FleetPanelArt& art, std::size_t number) {
    if (art.h_strings) {
        if (const auto s = art.h_strings->at(number)) {
            return std::string{*s};
        }
    }
    return {};
}

// An H string with its places filled.
std::string format_h(const FleetPanelArt& art, std::size_t number, std::span<const FormatArg> args) {
    return format_game_text(h_text(art, number), args);
}

// Text centred on a point; nothing without fonts.
void draw_centred(Surface& surface, const FleetPanelArt& art, const std::string& text, render::Point centre,
                  const std::array<std::uint8_t, 8>& colours, std::size_t font = kTextFont,
                  std::optional<std::int32_t> spacing = std::nullopt, unsigned outline = 0) {
    if (!art.fonts || text.empty()) {
        return;
    }
    render::TextStyle style;
    style.font = font;
    style.hspace = spacing;
    style.outline_style = outline;
    style.outline_colour = 2;
    style.outline_slot0 = std::uint8_t{1};  // around the pixels of slot 0
    style.colours = colours;
    const std::int32_t w = render::text_width(*art.fonts, style, text);
    render::draw_text(surface.pixels(), *art.fonts, style, {centre.x - w / 2, centre.y}, text,
                      surface.clip() ? &*surface.clip() : nullptr);
}

// Draws the sprite if it was loaded.
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at) {
    if (sprite) {
        surface.draw(*sprite, at);
    }
}

}  // namespace

// Screen places of a ship cell, the buttons and the scroll bar parts.
render::Point FleetPanelLayout::cell(std::int32_t index) const noexcept {
    return {box.x + kPanelCellAt.x - (large ? 1 : 0) + (index % kPanelColumns) * kPanelCellPitchX,
            box.y + kPanelCellAt.y + (index / kPanelColumns) * kPanelCellPitchY};
}

render::Rect FleetPanelLayout::title() const noexcept {
    return {box.x, box.y, box.w + 1, kPanelNameHeight + 1};
}

render::Rect FleetPanelLayout::button(std::size_t k) const noexcept {
    const std::int32_t top = box.y + kPanelNameHeight + grid_h + kPanelBottomHeight;
    return {box.x + 2, top + static_cast<std::int32_t>(k) * kPanelButtonHeight, large ? kLargeWidth : kSmallWidth,
            kPanelButtonHeight};
}

render::Rect FleetPanelLayout::all_button() const noexcept {
    return {box.x + (large ? 16 : 17), box.y + kPanelNameHeight + grid_h + 4, 48, 21};
}

render::Rect FleetPanelLayout::scroll_up() const noexcept {
    return {box.x + 191, box.y + 42, 14, 23};
}

render::Rect FleetPanelLayout::scroll_down() const noexcept {
    return {box.x + 191, box.y + 174, 14, 25};
}

render::Rect FleetPanelLayout::scroll_field() const noexcept {
    return {box.x + 192, box.y + 66, 11, kPanelTrack + 1};
}

render::Point FleetPanelLayout::scroll_bar_at() const noexcept {
    return {box.x + 189, box.y + 66};
}

// Size and place of the box: large above the small limit; in the map corner away from the fleet.
FleetPanelLayout fleet_panel_layout(const sim::FleetPanelView& view, render::Point anchor,
                                    std::optional<std::int32_t> last_width, std::optional<MapBoxSide> side) {
    FleetPanelLayout l;
    l.large = view.ships.size() > kPanelSmallMax;
    const auto rows = static_cast<std::int32_t>((view.ships.size() + kPanelColumns - 1) / kPanelColumns);
    l.rows = l.large ? 3 : std::clamp(rows, 1, 3);
    l.grid_h = l.large ? kLargeGridHeight : kGridHeights[l.rows - 1];
    l.buttons.push_back(PanelButton::close);
    if (view.outpost) {
        l.buttons.push_back(PanelButton::outpost);
    }
    if (view.colonize) {
        l.buttons.push_back(PanelButton::colonize);
    }
    if (view.engage) {
        l.buttons.push_back(PanelButton::engage);
    }
    if (view.transport) {
        l.buttons.push_back(PanelButton::transport);
    }
    if (view.attack) {
        l.buttons.push_back(PanelButton::attack);
    }
    const std::int32_t w = l.large ? kLargeWidth : kSmallWidth;
    const std::int32_t h = kPanelNameHeight + l.grid_h + kPanelBottomHeight +
                           static_cast<std::int32_t>(l.buttons.size()) * kPanelButtonHeight;
    std::int32_t right = kMapRight - w - (l.large ? 0 : 2);
    if (last_width) {
        right = kMapRight - *last_width;
        if (right + w > kMapRight) {
            right = kMapRight - w;
        }
    }
    const std::int32_t bottom = kMapBottom - h;
    // On the dividing lines themselves the original takes the top left corner.
    const bool to_right = side ? side->right : anchor.x < 253 && anchor.y != 200;
    const bool to_bottom = side ? side->below : anchor.y < 200 && anchor.x != 253;
    l.box = {to_right ? right : kMapLeft, to_bottom ? bottom : kMapTop, w, h};
    return l;
}

// Loads the box's pictures, fonts and strings; the first failure is the error.
Expected<std::shared_ptr<const FleetPanelArt>, std::string> load_fleet_panel_art(Assets& assets,
                                                                                 const sim::FleetPanelView& view,
                                                                                 std::uint8_t viewer_colour) {
    auto art = std::make_shared<FleetPanelArt>();
    std::string error;
    const auto load = [&](std::string_view archive, std::size_t entry,
                          std::size_t frame = 0) -> std::shared_ptr<const render::Sprite> {
        auto s = assets.sprite(archive, entry, frame);
        if (!s) {
            if (error.empty()) {
                OPENMOO2_LOG_WARN("ui", "fleet panel: not loaded: {}", s.error());
                error = std::format("fleet panel: {}", s.error());
            }
            return nullptr;
        }
        return *s;
    };
    art->name_small = load(kBuffer0, kEntryNameSmall);
    art->name_large = load(kBuffer0, kEntryNameLarge);
    art->grid_small = load(kBuffer0, kEntryGridSmall);
    art->grid_large = load(kBuffer0, kEntryGridLarge);
    art->bottom_small = load(kBuffer0, kEntryBottomSmall);
    art->bottom_large = load(kBuffer0, kEntryBottomLarge);
    art->scroll_bar = load(kBuffer0, kEntryScrollBar);
    art->arrow_up = load(kBuffer0, 58);
    art->arrow_down = load(kBuffer0, 59);
    art->up_pressed = pressed_picture(assets, kBuffer0, 58);
    art->down_pressed = pressed_picture(assets, kBuffer0, 59);
    art->selection = load(kBuffer0, kEntrySelection);
    for (std::size_t f = 0; f < 2; ++f) {
        art->all[f] = load(kBuffer0, kEntryAll, f);
        for (std::size_t b = 0; b < 6; ++b) {
            art->buttons[0][b][f] = load(kBuffer0, kEntryButtonSmall + kButtonOrderSmall[b], f);
            art->buttons[1][b][f] = load(kBuffer0, kEntryButtonLarge + kButtonOrderLarge[b], f);
        }
    }
    for (const sim::FleetsShip& ship : view.ships) {
        const std::size_t entry = ship_block(ship.colour) * kShipsPerColour + ship.picture;
        if (!art->ships.contains(entry)) {
            art->ships[entry] = load(kShips, entry);
        }
    }
    // The panel loads the colour block of the fleet's owner into the ship colours (192..239): a foreign fleet's
    // pictures are drawn in the owner's colours, not the viewer's (verified 2026-12-18, issue #222). The invaders, the
    // guardian and the monsters have colours of their own.
    const int special = view.layout.special(view.owner) ? view.layout.special_index(view.owner) : -1;
    const std::uint8_t palette_colour = sim::picture_colour(view.colour).value_or(viewer_colour);
    if (special >= 0 && special < sim::kSpecialOwners) {
        auto picture = assets.picture(kShips, kSpecialPalettes[static_cast<std::size_t>(special)]);
        if (picture) {
            art->ship_palette = (*picture)->palette;
        } else if (error.empty()) {
            OPENMOO2_LOG_WARN("ui", "fleet panel: not loaded: {}", picture.error());
            error = std::format("fleet panel: {}", picture.error());
        }
    } else if (auto colours = ship_colours(assets, kShips, kShipsPerColour, kShipPaletteEntry, palette_colour)) {
        art->ship_palette = std::move(*colours);
    }
    if (auto fonts = assets.fonts()) {
        art->fonts = *fonts;
    } else if (error.empty()) {
        OPENMOO2_LOG_WARN("ui", "fleet panel: not loaded: {}", fonts.error());
        error = std::format("fleet panel: {}", fonts.error());
    }
    if (auto h = assets.h_strings()) {
        art->h_strings = *h;
    } else if (error.empty()) {
        OPENMOO2_LOG_WARN("ui", "fleet panel: not loaded: {}", h.error());
        error = std::format("fleet panel: {}", h.error());
    }
    if (view.layout.is(sim::SpecialOwner::invaders, view.owner)) {
        if (const auto e = assets.e_strings()) {
            const auto name = (*e)->at(kEInvaders);
            art->invaders = name ? std::string{*name} : std::string{};
        }
    }
    if (!error.empty()) {
        return Unexpected<std::string>{error};
    }
    return std::shared_ptr<const FleetPanelArt>{std::move(art)};
}

// The title: the race's fleet, or the head ship's name in capitals for owners that are not empires.
std::string fleet_panel_title(const FleetPanelArt& art, const sim::FleetPanelView& view) {
    if (!view.layout.from_guardian(view.owner)) {
        const std::string& race = view.race_name.empty() ? art.invaders : view.race_name;
        return format_h(art, kHFleet, std::array<FormatArg, 1>{std::string_view{race}});
    }
    std::string name = view.head_name;
    for (char& c : name) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return name;
}

// The colour of the trip line on the map for a plan.
TripLineKind fleet_panel_line(const std::optional<sim::MovePlan>& plan) noexcept {
    if (!plan) {
        return TripLineKind::none;
    }
    if (plan->ok && plan->eta > 0) {
        return TripLineKind::green;
    }
    if (plan->blocked || plan->refused) {
        return TripLineKind::red;
    }
    if (!plan->out_of_range || plan->no_drive) {
        return TripLineKind::none;
    }
    return TripLineKind::red;
}

// Remake (#2221): a fleet's box does not tell the name of a star the map leaves without one.
PanelStar panel_star(const sim::StarSight& s, bool remake) {
    return {s.name, s.explored, s.spectral == sim::StarClass::black_hole,
            remake && !s.explored && s.name_tone == sim::NameTone::hidden};
}

// The status line: where the fleet is, or what the trip to the scanned star takes (red when it cannot go).
PanelStatus fleet_panel_status(const FleetPanelArt& art, const sim::FleetPanelView& view,
                               const std::vector<PanelStar>& stars, bool any_marked,
                               std::optional<std::size_t> hover_star, const std::optional<sim::MovePlan>& plan) {
    PanelStatus out;
    const auto star_name = [&](std::size_t s) { return s < stars.size() ? std::string_view{stars[s].name} : ""; };
    const auto explored = [&](std::size_t s) { return s < stars.size() && stars[s].explored; };
    const auto at_star = [&](std::size_t s) {
        return s < stars.size() && stars[s].unknown ? h_text(art, kHUnknownStar)
                                                    : format_h(art, kHOrbiting, std::array<FormatArg, 1>{star_name(s)});
    };
    if (!hover_star || !any_marked || !plan) {
        // No trip: where the fleet is.
        if (view.star != sim::kNoStar) {
            out.text = at_star(view.star);
        } else if (view.to_extra_star) {
            out.text = h_text(art, kHToExtraStar);
        } else if (view.first_mode != 0 && !view.goal_hidden) {
            // In transit or ordered (verified 2026-12-19, own and foreign fleets): the trip text of the planner, with
            // the turns left and the destination's name when the viewer has explored it, else the turns only.
            if (view.transit_star != sim::kNoStar && explored(view.transit_star)) {
                out.text = format_h(art, kHTurnTo + (view.transit_eta == 1 ? 0 : 1),
                                    std::array<FormatArg, 2>{static_cast<std::int32_t>(view.transit_eta),
                                                             star_name(view.transit_star)});
                return out;
            }
            out.text = format_h(art, kHTransitEta + (view.transit_eta == 1 ? 0 : 1),
                                std::array<FormatArg, 1>{static_cast<std::int32_t>(view.transit_eta)});
        }
        return out;
    }
    const std::size_t star = *hover_star;
    const sim::MovePlan& p = *plan;
    const auto number = [](unsigned v) { return static_cast<std::int32_t>(v); };
    if (p.ok) {
        if (p.eta == 0) {
            out.text = at_star(star);
        } else if (explored(star)) {
            out.text = format_h(art, kHTurnTo + (p.eta == 1 ? 0 : 1),
                                std::array<FormatArg, 2>{number(p.eta), star_name(star)});
        } else {
            out.text = format_h(art, kHEta + (p.eta == 1 ? 0 : 1), std::array<FormatArg, 1>{number(p.eta)});
        }
        return out;
    }
    out.green = false;
    if (p.blocked) {
        out.text = h_text(art, kHBlackHole);
    } else if (p.no_drive) {
        out.text = h_text(art, kHImmobile);
    } else if (p.out_of_range) {
        if (explored(star)) {
            out.text = format_h(art, kHParsecTo + (p.range_gap == 1 ? 0 : 1),
                                std::array<FormatArg, 2>{number(p.range_gap), star_name(star)});
        } else if (p.range_gap == 0) {
            out.text = h_text(art, kHBlockedRange);
        } else {
            out.text = format_h(art, kHParsecs, std::array<FormatArg, 1>{number(p.range_gap)});
        }
    } else if (p.refused) {
        out.text = h_text(art, kHFlux);
    }
    return out;
}

PanelStatusFit fit_panel_status(const render::FontSet& fonts, const std::string& text, std::int32_t room, bool whole) {
    PanelStatusFit out{.lines = {text}, .font = kTextFont, .spacing = 2};
    const auto width = [&](const std::string& t) {
        return render::text_width(fonts, {.font = out.font, .hspace = out.spacing}, t);
    };
    while (width(text) >= room && (out.font > 1 || out.spacing > 1)) {
        out.font -= out.spacing == 1 ? 1U : 0U;
        out.spacing = out.spacing == 1 ? 2 : 1;
    }
    if (!whole || width(text) < room) {
        return out;
    }
    // At the blank that leaves the longer line shortest.
    std::size_t best = std::string::npos;
    std::int32_t least = width(text);
    for (std::size_t at = text.find(' '); at != std::string::npos; at = text.find(' ', at + 1)) {
        if (const std::int32_t w = std::max(width(text.substr(0, at)), width(text.substr(at + 1))); w < least) {
            least = w;
            best = at;
        }
    }
    if (best != std::string::npos) {
        out.lines = {text.substr(0, best), text.substr(best + 1)};
    }
    for (std::string& line : out.lines) {
        const bool cut = width(line) >= room;
        while (cut && !line.empty() && width(line + "...") >= room) {
            line.pop_back();  // the player's own codes: one byte is one letter
        }
        line += cut ? "..." : "";
    }
    return out;
}

// The whole box: frame pieces, buttons, scroll bar, title, ships and status line.
void draw_fleet_panel(Surface& surface, const FleetPanelArt& art, const sim::FleetPanelView& view,
                      const FleetPanelLayout& layout, const PanelState& state, const PanelStatus& status,
                      const std::string& title) {
    // A panel with many buttons moves up so far that its name piece leaves the map window: it is cut off there.
    const render::ClipRect window{0, kMapTop, surface.width() - 1, kMapBottom};
    surface.set_clip(window);
    if (art.ship_palette) {
        surface.apply(*art.ship_palette);
    }
    const render::Rect box = layout.box;
    const bool large = layout.large;
    // The frame: the name piece, the grid piece cut to its height (the original sets a clip window for it) and the
    // bottom piece; the map shows through the pictures' transparent corners outside the black below.
    constexpr std::int32_t kTrackHeight = kPanelTrack;
    const render::Rect track{box.x + 193, box.y + 68, 8, kTrackHeight};  // of the scroll bar
    // Before the pictures the original blacks out the inside of a box with one button, CLOSE, and the row below it
    // (0x70602, 0x704A6): the map shows round every further button (verified with six, 2026-12-24).
    const std::int32_t inside = std::max(box.y + kPanelNameHeight + 6, kMapTop);
    const std::int32_t below = std::min(layout.button(0).y + kPanelButtonHeight, kMapBottom);
    surface.pixels().fill_rect({box.x + 6, inside, box.w - 11, below + 1 - inside}, 0);
    draw_sprite(surface, large ? art.name_large : art.name_small, {box.x, box.y});
    surface.set_clip({0, std::max(box.y + kPanelNameHeight, kMapTop), window.x2,
                      std::min(box.y + kPanelNameHeight + layout.grid_h - 1, kMapBottom)});
    draw_sprite(surface, large ? art.grid_large : art.grid_small, {box.x, box.y + kPanelNameHeight});
    surface.set_clip(window);
    draw_sprite(surface, large ? art.bottom_large : art.bottom_small,
                {box.x, box.y + kPanelNameHeight + layout.grid_h});
    // Buttons.
    for (std::size_t k = 0; k < layout.buttons.size(); ++k) {
        const auto& frames = art.buttons[large ? 1 : 0][static_cast<std::size_t>(layout.buttons[k])];
        draw_sprite(surface, frames[0], {layout.button(k).x, layout.button(k).y});
    }
    if (view.own()) {
        draw_sprite(surface, art.all[0], {layout.all_button().x, layout.all_button().y});
    }
    if (large) {
        // Scroll bar: the picture, then the thumb of eight columns over it; the ends of the track are round.
        ScrollBar bar = state.bar;
        bar.follow(state.total_rows, state.first_row);
        const std::int32_t thumb = bar.height();
        const std::int32_t top = bar.top() - 1;
        const std::int32_t x0 = track.x, y0 = track.y;
        constexpr std::array<std::uint8_t, 8> kThumb = {115, 115, 114, 114, 113, 113, 112, 112};
        draw_sprite(surface, art.scroll_bar, layout.scroll_bar_at());
        for (std::int32_t y = std::max(top, 0); y <= std::min(top + thumb, kTrackHeight - 1); ++y) {
            const bool first = y == 0, last = y == kTrackHeight - 1;
            for (std::int32_t c = first || last ? 1 : 0; c < (last ? 6 : first ? 7 : 8); ++c) {
                surface.pixels().put({x0 + c, y0 + y}, kThumb[static_cast<std::size_t>(c)]);
            }
        }
        draw_sprite(surface, art.arrow_up, {layout.scroll_up().x, layout.scroll_up().y});
        draw_sprite(surface, art.arrow_down, {layout.scroll_down().x, layout.scroll_down().y});
    }
    // The guardian and the monsters have a red title with the font's own spacing (0x70AF1).
    const bool beast = view.layout.from_guardian(view.owner);
    draw_centred(surface, art, title, {box.x + box.w / 2, box.y + 14}, beast ? kRedTitle : kGreenTitle, kTitleFont,
                 beast ? std::nullopt : std::optional{1}, 4);
    // Ships of the visible rows.
    const std::int32_t first = state.first_row * kPanelColumns;
    for (std::int32_t i = 0; i < kPanelColumns * 3; ++i) {
        const auto index = static_cast<std::size_t>(first + i);
        if (index >= view.ships.size()) {
            break;
        }
        const render::Point at = layout.cell(i);
        if (index < state.marked.size() && state.marked[index]) {
            draw_sprite(surface, art.selection, at);
        }
        const sim::FleetsShip& ship = view.ships[index];
        const auto it = art.ships.find(ship_block(ship.colour) * kShipsPerColour + ship.picture);
        if (it != art.ships.end() && it->second) {
            const render::Size sz = it->second->size;
            surface.draw(*it->second, {at.x + (large ? 1 : 0) + (54 - sz.w) / 2, at.y + (53 - sz.h) / 2});
        }
        if (view.own()) {
            draw_damage_bar(surface, ship, {at.x + (large ? 1 : 0) + 2, at.y + 48}, 51);
        }
    }
    if (art.fonts) {
        const PanelStatusFit fit = fit_panel_status(*art.fonts, status.text, panel_status_room(large), status.whole);
        constexpr std::int32_t kPitch = 8;  // of two lines, round the middle of the one
        std::int32_t y = box.y + kPanelNameHeight + layout.grid_h + 10 + (fit.font == 1 ? 2 : 0) -
                         (static_cast<std::int32_t>(fit.lines.size()) - 1) * kPitch / 2;
        for (const std::string& line : fit.lines) {
            draw_centred(surface, art, line, {box.x + (large ? 138 : 128), y}, status.green ? kGreen : kRed, fit.font,
                         fit.spacing);
            y += kPitch;
        }
    }
    surface.clear_clip();
}

// See the header.
FleetPanel::FleetPanel(sim::FleetPanelView view, std::shared_ptr<const FleetPanelArt> art, render::Point anchor,
                       FleetPanelHooks hooks)
    : view_(std::move(view)), art_(std::move(art)), anchor_(anchor), hooks_(std::move(hooks)) {
    OPENMOO2_LOG_DEBUG("ui", "fleet box opens: owner {}, {} ships, star {}, takes orders {}", view_.owner,
                       view_.ships.size(), view_.star, takes_orders());
    state_.bar.whole = hooks_.whole_bar;
    set_view(std::move(view_));
}

// Takes new ships: layout anew, all that can be sent marked, scrolled to the top.
void FleetPanel::set_view(sim::FleetPanelView view) {
    view_ = std::move(view);
    layout_ = layout_at_anchor();
    if (hooks_.last_width) {
        *hooks_.last_width = layout_.box.w;  // the next panel takes this width
    }
    set_place(place_.value_or(place()));
    state_.marked.assign(view_.ships.size(), takes_orders());  // ships that can be sent start marked
    all_marked_ = view_.own();
    state_.first_row = 0;
    state_.total_rows = static_cast<std::int32_t>((view_.ships.size() + kPanelColumns - 1) / kPanelColumns);
    hover_star_.reset();
    hover_ship_.reset();
    plan_.reset();
    OPENMOO2_LOG_TRACE("ui", "fleet box: {} ships, {} buttons", view_.ships.size(), layout_.buttons.size());
}

// Takes a new state of the same box and keeps the marks and scroll place when the ship count is unchanged.
void FleetPanel::show(sim::FleetPanelView view) {
    const std::vector<bool> marked = state_.marked;
    const bool all_marked = all_marked_;
    const std::int32_t first_row = state_.first_row;
    set_view(std::move(view));
    if (marked.size() == state_.marked.size()) {
        state_.marked = marked;
        all_marked_ = all_marked;
        // the same ships: the list stays where it was scrolled (#280)
        state_.first_row = std::clamp(first_row, 0, std::max(0, state_.total_rows - 3));
    }
    tell_mark_again();
}

// Save slots of all ships of the box.
std::vector<std::uint16_t> FleetPanel::slots() const {
    std::vector<std::uint16_t> out;
    for (const sim::FleetsShip& ship : view_.ships) {
        out.push_back(ship.slot);
    }
    return out;
}

// Unmarks every ship.
void FleetPanel::clear_marks() {
    state_.marked.assign(view_.ships.size(), false);
    all_marked_ = false;
}

FleetPanelLayout FleetPanel::layout_at_anchor(std::optional<MapBoxSide> side) const {
    return fleet_panel_layout(view_, anchor_,
                              hooks_.last_width ? std::optional<std::int32_t>{*hooks_.last_width} : std::nullopt, side);
}

render::Rect FleetPanel::reanchor(render::Point anchor, std::optional<MapBoxSide> side) {
    anchor_ = anchor;
    layout_ = layout_at_anchor(side);
    place_ = place();
    return layout_.box;
}

// Moves the box.
void FleetPanel::set_place(render::Point place) noexcept {
    place_ = place;
    layout_.box.x = place.x;
    layout_.box.y = place.y;
}

// Save slots of the marked ships.
std::vector<std::uint16_t> FleetPanel::marked_slots() const {
    std::vector<std::uint16_t> out;
    for (std::size_t i = 0; i < view_.ships.size(); ++i) {
        if (i < state_.marked.size() && state_.marked[i]) {
            out.push_back(view_.ships[i].slot);
        }
    }
    return out;
}

// The scanned star changed: plan the trip of the marked ships and tell the map its line. The light of the keyboard does
// not go with it: only where the mark stands decides about that (handle, mouse_move).
void FleetPanel::hover(std::optional<std::size_t> star) {
    if (star == hover_star_) {
        return;
    }
    hover_star_ = star;
    plan_.reset();
    const std::vector<std::uint16_t> ships = marked_slots();
    // The planner itself would take a black hole as a goal; the original never asks it for one.
    const bool hole = star && *star < hooks_.stars.size() && hooks_.stars[*star].black_hole;
    if (star && !hole && !ships.empty() && view_.own() && hooks_.plan) {
        plan_ = hooks_.plan(ships, *star);
    }
    if (hooks_.set_line) {
        hooks_.set_line(star && plan_ ? fleet_panel_line(plan_) : TripLineKind::none, star.value_or(0));
    }
}

// Closes the box and tells the map.
Transition FleetPanel::close() {
    OPENMOO2_LOG_DEBUG("ui", "fleet box closes");
    if (hooks_.closed) {
        hooks_.closed();
    }
    return Transition::pop();
}

// The star under a point of the box's own coordinates.
std::optional<std::size_t> FleetPanel::star_under(render::Point at) const {
    return hooks_.star_at ? hooks_.star_at(in_picture(at)) : std::nullopt;
}

// What the event does to the screen below.
BoxPass FleetPanel::pass_of(const InputEvent& event) const {
    if (!hooks_.pass) {
        return BoxPass::none;
    }
    InputEvent e = event;
    e.pos = in_picture(event.pos);
    return hooks_.pass(e);
}

// Opens the box again where it stood, after a screen over it closed.
Transition FleetPanel::uncovered() {
    if (!hooks_.reopen) {
        return Transition::stay();
    }
    // The panel that comes back stands where it stood: the original keeps it, it is not placed anew.
    Transition back = hooks_.reopen();
    if (auto* again = dynamic_cast<FleetPanel*>(back.next.get());
        again != nullptr && again->stand_on(side_of_map_box(place()))) {
        again->set_place(place());
    }
    return back;
}

// The ship shown in the cell under a point.
std::optional<std::size_t> FleetPanel::cell_at(render::Point p) const {
    for (std::int32_t i = 0; i < kPanelColumns * 3; ++i) {
        const auto index = static_cast<std::size_t>(state_.first_row * kPanelColumns + i);
        const render::Point c = layout_.cell(i);
        if (index < view_.ships.size() && render::Rect{c.x, c.y, 54, 53}.contains(p)) {
            return index;
        }
    }
    return std::nullopt;
}

// Passes the event to the map's navigation.
bool FleetPanel::move_map(const InputEvent& event) {
    if (!hooks_.navigate) {
        return false;
    }
    InputEvent e = event;
    e.pos = in_picture(event.pos);
    if (!hooks_.navigate(e)) {
        return false;
    }
    hover(std::nullopt);  // the map moved under the pointer
    tell_mark_again();
    return true;
}

// Scrolls the large box's grid.
void FleetPanel::scroll(std::int32_t rows) {
    state_.bar.follow(state_.total_rows, state_.first_row);
    state_.bar.scroll(rows);
    state_.first_row = state_.bar.first;
}

// Dragging the box by its title; true when it took the event.
bool FleetPanel::pull_aside(const InputEvent& event) {
    if (!hooks_.movable) {
        return false;
    }
    const bool held = drag_.held();
    render::Point corner = place();
    if (!drag_.takes(event,
                     {.title = layout_.title(),
                      .box = {layout_.box.w, layout_.box.h},
                      .window = {kMapLeft, kMapTop, kMapRight, kMapBottom},
                      .title_rows = 0},
                     corner)) {
        return false;
    }
    if (!held) {
        hover(std::nullopt);
    }
    if (corner != place()) {
        set_place(corner);
    }
    if (held && !drag_.held()) {
        OPENMOO2_LOG_DEBUG("ui", "fleet box: dragged to {},{}", corner.x, corner.y);
    }
    return true;
}

PressUse FleetPanel::press_use(render::Point at, MouseButton button) const {
    if (hooks_.movable && layout_.title().contains(at)) {
        return PressUse::own;  // either button pulls the box aside (#986)
    }
    if (button != MouseButton::left) {
        return PressUse::waits;
    }
    if (layout_.large && state_.total_rows > kPanelRows && layout_.scroll_field().contains(at)) {
        return PressUse::follows;
    }
    return cell_at(at) && takes_orders() ? PressUse::own : PressUse::waits;
}

// Dragging the scroll bar; true when it took the event.
bool FleetPanel::hold_bar(const InputEvent& event) {
    const render::Rect field = layout_.scroll_field();
    const bool on_bar = bar_hold_.takes(event, field);
    if (!layout_.large || state_.total_rows <= kPanelRows) {
        return false;
    }
    if (!on_bar) {
        // Nothing else reacts to a pointer that holds the bar.
        return bar_hold_.held() && event.type == InputEvent::Type::mouse_move;
    }
    state_.bar.follow(state_.total_rows, state_.first_row);
    state_.bar.hold(event.pos.y - field.y);
    state_.first_row = state_.bar.first;
    return true;
}

// The comfort keys that mark several ships at once.
bool FleetPanel::mark(FleetMark what) {
    if (!takes_orders()) {
        return false;
    }
    auto marks =
        fleet_marks(view_.ships, what, state_.marked, hover_ship_, std::vector<bool>(view_.ships.size(), true));
    if (!marks) {
        return false;
    }
    state_.marked = std::move(*marks);
    all_marked_ = marked_slots().size() == view_.ships.size();
    hover(std::nullopt);  // the trip belonged to the ships marked before
    tell_mark_again();
    return true;
}

// Sends the marked ships to a star, or says why they cannot go.
Transition FleetPanel::send_to(std::size_t star) {
    const std::vector<std::uint16_t> ships = marked_slots();
    if (ships.empty() || !view_.own() || !hooks_.order) {
        OPENMOO2_LOG_DEBUG("ui", "fleet box: send to star {}: {} ships marked, own {}", star, ships.size(),
                           view_.own());
        return Transition::stay();
    }
    hover(std::nullopt);  // the plan of the ships marked now, not an older one for the same star
    hover(star);
    if (plan_ && plan_->ok) {
        const auto stays = std::ranges::find(state_.marked, false);
        const auto unmarked = stays != state_.marked.end()
                                  ? std::optional{static_cast<std::size_t>(std::distance(state_.marked.begin(), stays))}
                                  : std::nullopt;
        auto next = hooks_.order(ships, star, slots(), unmarked);
        if (hooks_.set_line) {
            hooks_.set_line(TripLineKind::none, 0);
        }
        if (!next) {
            OPENMOO2_LOG_DEBUG("ui", "fleet box: ships sent to star {}, none stays: the box closes", star);
            return close();
        }
        set_view(std::move(*next));
        clear_marks();
    } else if (plan_ && hooks_.message) {
        OPENMOO2_LOG_DEBUG("ui", "fleet box: star {} not reachable: blocked {}, no drive {}, refused {}", star,
                           plan_->blocked, plan_->no_drive, plan_->refused);
        // The original explains refusals by a black hole, immobile ships or a flux (not range) in a box.
        if (plan_->blocked) {
            return hooks_.message(h_text(*art_, 33));
        } else if (plan_->no_drive) {
            return hooks_.message(h_text(*art_, 35));
        } else if (plan_->refused) {
            return hooks_.message(h_text(*art_, 36));
        }
    }
    return Transition::stay();
}

// The extra strip next to the box, if the app gives one, and its place.
std::optional<std::pair<PanelFooter, render::Rect>> FleetPanel::footer_for(std::optional<std::size_t> star) const {
    if (!hooks_.footer) {
        return std::nullopt;
    }
    std::optional<PanelFooter> strip = hooks_.footer(*this, star);
    if (!strip) {
        return std::nullopt;
    }
    // Under the box, above it when the map window ends there, else over its lower edge.
    const render::Rect box = layout_.box;
    const std::int32_t x = std::clamp(box.x + (box.w - strip->size.w) / 2, 0, kScreenSize.w - strip->size.w);
    std::int32_t y = box.y + box.h;
    if (y + strip->size.h > kMapBottom) {
        y = box.y - strip->size.h >= kMapTop ? box.y - strip->size.h : box.y + box.h - strip->size.h;
    }
    const render::Rect rect{x, y, strip->size.w, strip->size.h};
    return std::pair{std::move(*strip), rect};
}

namespace {
constexpr std::int64_t kGoalName = 1'000'000;    // MarkFields::names: a ship has its slot, a star this and its number
constexpr std::int64_t kNoGoal = kGoalName - 1;  // no star is in sight
}  // namespace

MarkFields FleetPanel::mark_fields() const {
    MarkFields out;
    out.begin_area();
    for (std::int32_t i = 0; i < kPanelColumns * kPanelRows; ++i) {
        const auto index = static_cast<std::size_t>(state_.first_row * kPanelColumns + i);
        if (index < view_.ships.size()) {
            const render::Point c = layout_.cell(i);
            out.add({c.x, c.y, 54, 53}, view_.ships[index].slot);
        }
    }
    if (layout_.large) {
        const render::Point top = layout_.cell(0);
        out.list = render::Rect{top.x, top.y, kPanelColumns * kPanelCellPitchX, kPanelRows * kPanelCellPitchY};
        out.lines = kPanelRows;
    }
    if (takes_orders()) {
        out.add_button(layout_.all_button());
    }
    for (std::size_t k = 0; k < layout_.buttons.size(); ++k) {
        // The field has the holders at both sides, too; the light covers the button in its ring alone (#2432).
        const render::Rect field = layout_.button(k);
        out.parts.push_back(
            {.place = out.places.size(), .area = {field.x + 10, field.y + 2, field.w - 23, field.h - 3}});
        out.add_button(field);
    }
    const auto strip = footer_for(std::nullopt);  // once, not for every star: it goes through all ships of the box
    if (strip && strip->first.open) {
        out.add_button(strip->second);
    }
    if (!hooks_.stars_in_sight) {
        return out;
    }
    const std::size_t begin = out.places.size();
    std::size_t first = begin;
    std::int64_t least = std::numeric_limits<std::int64_t>::max();  // how far the first one is from the ships
    for (const auto& [star, at] : hooks_.stars_in_sight()) {
        const render::Point own = in_frame(at);
        const bool covered = layout_.box.contains(own) || (strip && strip->second.contains(own));
        if (covered || star_under(own) != star) {  // under the box, or lost between larger dots
            continue;
        }
        const std::int64_t dx = own.x - anchor_.x;
        const std::int64_t dy = own.y - anchor_.y;
        const std::int64_t far = star == view_.star ? -1 : dx * dx + dy * dy;
        if (far < least) {
            least = far;
            first = out.places.size();
        }
        out.parts.push_back({.place = out.places.size()});  // the map lights it
        out.add({own.x, own.y, 1, 1}, kGoalName + static_cast<std::int64_t>(star));
    }
    if (out.places.size() == begin) {  // the line that names the goal; Enter does nothing there, the arrows find a star
        const std::int32_t room = panel_status_room(layout_.large);
        out.add({layout_.box.x + (layout_.large ? 138 : 128) - room / 2,
                 layout_.box.y + kPanelNameHeight + layout_.grid_h + 5, room, 18},
                kNoGoal);
    }
    out.areas.push_back({.begin = begin, .first = first});
    return out;
}

// From star to star; the map moves along when the next one lies near its edge.
bool FleetPanel::walk_mark(MarkStep step) {
    if (!marked_name() || *marked_name() < kNoGoal || !hooks_.next_star) {
        return false;
    }
    const auto from =
        *marked_name() == kNoGoal ? std::nullopt : std::optional{static_cast<std::size_t>(*marked_name() - kGoalName)};
    const auto strip = footer_for(std::nullopt);
    const auto uncovered = [this, &strip](render::Point at) {
        const render::Point own = in_frame(at);
        return !layout_.box.contains(own) && !(strip && strip->second.contains(own));
    };
    if (const auto to = hooks_.next_star(from, step, uncovered)) {
        const std::int64_t name = kGoalName + static_cast<std::int64_t>(*to);
        // The map has moved: the star can lie under the box now, then the map goes on that way until it looks out.
        InputEvent on;
        on.key = step == MarkStep::left    ? Key::left
                 : step == MarkStep::right ? Key::right
                 : step == MarkStep::up    ? Key::up
                                           : Key::down;
        for (int n = 0; n < 20 && !mark_fields().named(name) && move_map(on); ++n) {
        }
        if (mark_fields().named(name)) {  // else it lies under the box at the edge of the galaxy: the light stays
            set_marked(0, name);
        }
    }
    return true;
}

std::int32_t FleetPanel::scroll_list(std::int32_t lines) {
    const std::int32_t before = state_.first_row;
    if (layout_.large) {
        scroll(lines);
    }
    return state_.first_row - before;
}

// The buttons react on release.
std::vector<HeldButton> FleetPanel::held_buttons() const {
    std::vector<HeldButton> out;
    if (hooks_.movable) {
        out.push_back({.field = layout_.title(), .own = true});
    }
    const auto add = [&out](const render::Rect& field, const std::shared_ptr<const render::Sprite>& picture) {
        out.push_back({.field = field, .picture = picture.get(), .at = {field.x, field.y}});
    };
    for (std::size_t k = 0; k < layout_.buttons.size(); ++k) {
        add(layout_.button(k), art_->buttons[layout_.large ? 1 : 0][static_cast<std::size_t>(layout_.buttons[k])][1]);
    }
    if (layout_.large) {
        add(layout_.scroll_up(), art_->up_pressed);
        add(layout_.scroll_down(), art_->down_pressed);
    }
    if (takes_orders()) {
        add(layout_.all_button(), art_->all[1]);
    }
    return out;
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// ALL, the wide buttons and the arrows are buttons, the ships fields; the title and the rest of the box are silent.
ClickSound FleetPanel::click_sound(render::Point at) const {
    for (const HeldButton& b : held_buttons()) {
        if (!b.own && b.field.contains(at)) {
            return ClickSound::button;
        }
    }
    const auto strip = footer_for(std::nullopt);
    const bool field = cell_at(at) || (strip && strip->first.open && strip->second.contains(at));
    return field ? ClickSound::field : ClickSound::none;
}

// Escape and CLOSE close; else the strip, keys and wheel, the scroll bar, map moves, cells, buttons and stars.
Transition FleetPanel::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down && event.key == Key::escape) {
        OPENMOO2_LOG_DEBUG("ui", "fleet box: key escape");
        hover(std::nullopt);
        return close();
    }
    if ((event.type == InputEvent::Type::mouse_down || event.type == InputEvent::Type::mouse_up) &&
        event.button == MouseButton::left) {
        map_press_ = false;  // the stack has asked drag_from() by now
    }
    if (pull_aside(event)) {
        return Transition::stay();
    }
    const bool pointer = event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down ||
                         event.type == InputEvent::Type::mouse_wheel;
    // Without what it says about the star under the pointer: that may lie over the very star, which stays clickable.
    const auto strip = pointer ? footer_for(std::nullopt) : std::nullopt;
    const auto in_box = [&](render::Point p) {
        return layout_.box.contains(p) || (strip && strip->second.contains(p));
    };
    if (strip && event.type == InputEvent::Type::mouse_down && strip->second.contains(event.pos)) {
        if (event.button == MouseButton::left && strip->first.open) {
            OPENMOO2_LOG_DEBUG("ui", "fleet box: strip below the box clicked");
            return strip->first.open(*this);
        }
        return Transition::stay();
    }
    const bool arrow =
        event.key == Key::left || event.key == Key::right || event.key == Key::up || event.key == Key::down;
    if (event.type == InputEvent::Type::key_down && event.shift && arrow) {
        move_map(event);  // the map alone
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        const BoxPass pass = pass_of(event);
        if (pass == BoxPass::none) {
            return Transition::stay();
        }
        hover(std::nullopt);
        tell_mark_again();
        if (pass == BoxPass::close && hooks_.closed) {
            hooks_.closed();
        }
        return Transition::below(event, pass);
    }
    if (event.type == InputEvent::Type::mouse_wheel && in_box(event.pos)) {
        if (layout_.large && (hooks_.wheel_lists == nullptr || *hooks_.wheel_lists)) {
            scroll(-event.wheel);
        }
        return Transition::stay();
    }
    if (hold_bar(event)) {
        return Transition::stay();
    }
    const bool left_click = event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left;
    // Moves and releases always go to the map too: a drag may cross the box.
    const bool starts_inside =
        (event.type == InputEvent::Type::mouse_down || event.type == InputEvent::Type::mouse_wheel) &&
        in_box(event.pos);
    if (!left_click && !starts_inside && move_map(event)) {
        return Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right && !in_box(event.pos)) {
        const BoxPass pass = pass_of(event);
        if (pass == BoxPass::none) {
            return Transition::stay();
        }
        hover(std::nullopt);  // the map may move under the pointer
        return Transition::below(event, pass);
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right && view_.own() &&
        hooks_.ship_window) {
        if (const auto index = cell_at(event.pos)) {
            hover(std::nullopt);
            hover_ship_.reset();  // the window covers the panel: its name line is empty
            return hooks_.ship_window(*this, view_.ships[*index].slot);
        }
    }
    if (event.type == InputEvent::Type::mouse_move) {
        hover(!in_box(event.pos) ? star_under(event.pos) : std::nullopt);
        if (hooks_.light_star) {
            hooks_.light_star(event.by_mark ? hover_star_ : std::nullopt);
        }
        hover_ship_ = cell_at(event.pos);
        return Transition::stay();
    }
    if (left_click) {
        const render::Point p = event.pos;
        if (in_box(p)) {
            // CLOSE and the extra buttons.
            for (std::size_t k = 0; k < layout_.buttons.size(); ++k) {
                if (layout_.button(k).contains(p)) {
                    if (layout_.buttons[k] == PanelButton::close) {
                        OPENMOO2_LOG_DEBUG("ui", "fleet box: CLOSE");
                        hover(std::nullopt);
                        return close();
                    }
                    static constexpr std::array<std::string_view, 6> kWords{"close",  "outpost",   "colonize",
                                                                            "engage", "transport", "attack"};
                    OPENMOO2_LOG_DEBUG("ui", "fleet box: button {} ({}) clicked", static_cast<int>(layout_.buttons[k]),
                                       kWords[static_cast<std::size_t>(layout_.buttons[k])]);
                    const bool outpost = layout_.buttons[k] == PanelButton::outpost;
                    if ((outpost || layout_.buttons[k] == PanelButton::colonize) && hooks_.settle) {
                        hover(std::nullopt);
                        if (view_.star == sim::kNoStar) {  // only ordered there: the marks go, nothing else (Classic)
                            clear_marks();
                            return Transition::stay();
                        }
                        return hooks_.settle(*this, outpost);  // the marks do not matter (verified)
                    }
                    hover(std::nullopt);
                    return hooks_.war ? hooks_.war(*this, layout_.buttons[k]) : Transition::stay();
                }
            }
            if (layout_.large && (layout_.scroll_up().contains(p) || layout_.scroll_down().contains(p))) {
                scroll(layout_.scroll_up().contains(p) ? -1 : 1);
                return Transition::stay();
            }
            // Ships between stars out of reach of orders cannot be marked: clicks on the cells and ALL change nothing
            // (verified 2026-12-17, docs/re/fleet-panel.md).
            const bool markable = takes_orders();
            if (markable && layout_.all_button().contains(p)) {
                all_marked_ = !all_marked_ && marked_slots().size() != view_.ships.size();
                state_.marked.assign(view_.ships.size(), all_marked_);
                OPENMOO2_LOG_DEBUG("ui", "fleet box: ALL: marked {}", all_marked_);
                hover(std::nullopt);
                return Transition::stay();
            }
            if (const auto index = cell_at(p); index && markable) {
                state_.marked[*index] = !state_.marked[*index];
                OPENMOO2_LOG_DEBUG("ui", "fleet box: ship slot {} marked {}", view_.ships[*index].slot,
                                   static_cast<bool>(state_.marked[*index]));
                hover(std::nullopt);
            }
            return Transition::stay();
        }
        const auto star = star_under(p);
        const std::vector<std::uint16_t> ships = marked_slots();
        if (star && (ships.empty() || !view_.own()) && hooks_.open_star) {
            hover(std::nullopt);
            OPENMOO2_LOG_DEBUG("ui", "fleet box: star {} opens", *star);
            Transition box = hooks_.open_star(*star);
            if (!box.next) {
                return Transition::stay();
            }
            if (hooks_.closed) {
                hooks_.closed();
            }
            return Transition::replace(std::move(box.next));
        }
        if (!star) {  // a star wins over the icon beside it, an icon over the ground
            if (const BoxPass pass = pass_of(event); pass != BoxPass::none) {
                hover(std::nullopt);
                if (pass == BoxPass::close && hooks_.closed) {
                    hooks_.closed();
                }
                return Transition::below(event, pass);
            }
            if (move_map(event)) {
                map_press_ = true;
                return Transition::stay();
            }
        }
        if (star) {
            return send_to(*star);
        }
    }
    return Transition::stay();
}

// Draws the box, the app's cell marks and the strip.
void FleetPanel::draw(Surface& surface) {
    PanelStatus status = fleet_panel_status(
        *art_, view_, hooks_.stars, std::ranges::any_of(state_.marked, [](bool b) { return b; }), hover_star_, plan_);
    if (hover_ship_ && *hover_ship_ < view_.ships.size()) {
        status = {.text = view_.ship_label(*hover_ship_)};
    }
    status.whole = hooks_.whole_status;
    draw_fleet_panel(surface, *art_, view_, layout_, state_, status, fleet_panel_title(*art_, view_));
    if (hooks_.cell_mark) {
        surface.clear_clip();
        for (std::int32_t i = 0; i < kPanelColumns * kPanelRows; ++i) {
            const auto index = static_cast<std::size_t>(state_.first_row * kPanelColumns + i);
            if (index < view_.ships.size()) {
                hooks_.cell_mark(surface, layout_.cell(i), view_.ships[index].slot);
            }
        }
    }
    if (const auto strip = footer(); strip && strip->first.draw) {
        surface.clear_clip();
        strip->first.draw(surface, strip->second);
    }
}

}  // namespace openmoo2::ui
