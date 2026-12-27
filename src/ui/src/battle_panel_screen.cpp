// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/battle_panel_screen.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/battle_tiles.hpp"

namespace openmoo2::ui {
namespace {

// Places in the frame of every page, and the colours of the page of the keys.
constexpr MetalPanel kPanel = kPagePanel;
constexpr std::int32_t kNameLeft = 30, kStateRight = 362, kArrowsLeft = 370, kArrowWide = 17, kTextDown = 4;
constexpr std::size_t kFrameLines = 17;  // the list is as high as that of the other pages
constexpr std::int32_t kRuleDown = kMetalFirstRow + static_cast<std::int32_t>(kFrameLines) * kMetalRowPitch + 4;
constexpr std::int32_t kNoteDown = kRuleDown + 6, kNoteLeft = 32, kNotePitch = 13;
constexpr std::size_t kNoteLines = 3;

constexpr TextLook kHeading{.font = 3, .shade = {22, 22, 25}, .body = {50, 50, 54}};
constexpr TextLook kLabel{.font = 2, .shade = {0, 14, 0}, .body = {30, 54, 24}};
constexpr TextLook kValue{.font = 2, .shade = {22, 22, 25}, .body = {50, 50, 54}};
constexpr TextLook kNoRoom{.font = 2, .shade = {30, 14, 0}, .body = BattlePanelPreview::kNoRoom};
constexpr TextLook kOff{.font = 2, .shade = {10, 14, 10}, .body = {24, 30, 22}};
constexpr TextLook kNote{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};
constexpr formats::Vga6 kArrow{50, 50, 54}, kNoArrow{17, 18, 18};

constexpr std::array<Bilingual, 2> kSides{{{"Your side, from the left", "Eigene Seite, von links"},
                                           {"The target's side, from the left", "Zielseite, von links"}}};
constexpr std::array<Bilingual, kBattleContentCount> kNames{{{"Picture of the ship", "Bild des Schiffs"},
                                                             {"Weapons", "Waffen"},
                                                             {"Crew", "Besatzung"},
                                                             {"Systems", "Systeme"},
                                                             {"Special systems", "Spezialsysteme"},
                                                             {"Ships still to move", "Schiffe noch am Zug"}}};
constexpr std::array<Bilingual, 3> kStates{
    {{"own tile", "eigenes Feld"}, {"as a tab", "als Reiter"}, {"hidden", "aus"}}};

constexpr std::size_t kOwnTiles = std::tuple_size_v<decltype(BattlePanelTiles::own)>;
constexpr std::size_t kTargetTiles = std::tuple_size_v<decltype(BattlePanelTiles::target)>;
static_assert(kPanelPageLines == kOwnTiles + kTargetTiles + kSides.size());

}  // namespace

render::Rect panel_page_line_rect(std::size_t line) noexcept {
    const render::Rect list = kPanel.list();
    return {list.x, kPanel.at.y + kMetalFirstRow + static_cast<std::int32_t>(line) * kMetalRowPitch,
            kPanel.at.x + kArrowsLeft - 2 - list.x, kMetalRowPitch};
}

render::Rect panel_page_arrow_rect(std::size_t line, bool later) noexcept {
    const render::Rect r = panel_page_line_rect(line);
    return {kPanel.at.x + kArrowsLeft + (later ? kArrowWide : 0), r.y, kArrowWide, r.h};
}

render::Rect panel_page_picture_room() noexcept {
    constexpr std::int32_t kLeft = 28, kWide = 384, kApart = 4;
    const render::Rect last = panel_page_line_rect(kPanelPageLines - 1);
    const std::int32_t top = last.y + last.h + kApart;
    return {kPanel.at.x + kLeft, top, kWide, kPanel.at.y + kRuleDown - kApart - top};
}

BattlePanelScreen::BattlePanelScreen(std::shared_ptr<const MetalArt> art, const BattlePanelTiles& tiles,
                                     std::int32_t width, bool numbers, Language language, Handler handler)
    : art_(std::move(art)),
      tiles_(tiles),
      opened_(tiles),
      width_(width),
      numbers_(numbers),
      language_(language),
      handler_(std::move(handler)),
      buttons_(page_button_rects(kPanel)) {
    OPENMOO2_LOG_DEBUG("ui", "battle panel page: opened, picture {} columns wide", width_);
    buttons_.enable(static_cast<std::size_t>(PageButton::standard), !(tiles_ == BattlePanelTiles{}));
}

// ---- lines and tiles -----------------------------------------------------------------------------------------------

std::optional<BattlePanelScreen::Row> BattlePanelScreen::row_of(std::size_t line) noexcept {
    if (line >= 1 && line <= kOwnTiles) {
        return Row{true, line - 1};
    }
    constexpr std::size_t kFirst = kOwnTiles + 2;
    return line >= kFirst && line < kPanelPageLines ? std::optional{Row{false, line - kFirst}} : std::nullopt;
}
std::size_t BattlePanelScreen::line_of(const Row& row) noexcept {
    return row.own ? row.at + 1 : kOwnTiles + 2 + row.at;
}

std::span<BattleTile> BattlePanelScreen::side(bool own) noexcept {
    return own ? std::span<BattleTile>{tiles_.own} : std::span<BattleTile>{tiles_.target};
}
std::span<const BattleTile> BattlePanelScreen::side(bool own) const noexcept {
    return own ? std::span<const BattleTile>{tiles_.own} : std::span<const BattleTile>{tiles_.target};
}

// The line with a tile under a point, its arrows included.
std::optional<std::size_t> BattlePanelScreen::line_at(render::Point at) const noexcept {
    for (std::size_t line = 0; line < kPanelPageLines; ++line) {
        if (row_of(line) &&
            (panel_page_line_rect(line).contains(at) || panel_page_arrow_rect(line, false).contains(at) ||
             panel_page_arrow_rect(line, true).contains(at))) {
            return line;
        }
    }
    return std::nullopt;
}

// What a battle at the present width does with this tile, where that is not what the player chose.
std::optional<std::string> BattlePanelScreen::no_room(const Row& row) const {
    const BattleTile& tile = side(row.own)[row.at];
    if (tile.as == TileState::hidden) {
        return std::nullopt;
    }
    const auto say = [this](std::string_view english, std::string_view german) {
        return std::string{language_ == Language::german ? german : english};
    };
    const BattleTilePlan plan = plan_battle_tiles(width_, tiles_, numbers_);
    if (plan.tiles.empty()) {
        return say("The game's window is too narrow for tiles now: a battle shows the panel of the original.",
                   "Das Fenster des Spiels ist jetzt zu schmal für Felder: Ein Kampf zeigt die Leiste des Originals.");
    }
    const BattleTilePlace* place = plan.find(row.own, tile.what);
    if (place == nullptr) {
        return say("Not seen now: the game's window has no room for it.",
                   "Jetzt nicht zu sehen: Das Fenster des Spiels hat keinen Platz dafür.");
    }
    if (tab_for_want_of_room(plan, row.own, tile)) {
        return say("A tab for now: the game's window has no room for a tile of its own.",
                   "Vorerst ein Reiter: Für ein eigenes Feld ist das Fenster des Spiels zu schmal.");
    }
    return std::nullopt;
}

std::string BattlePanelScreen::note() const {
    if (const auto row = focus_ ? row_of(*focus_) : std::nullopt) {
        if (auto text = no_room(*row)) {
            return *std::move(text);
        }
    }
    // What the orange of the picture means, while there is some.
    const auto wanting = [this](bool own) {
        const auto list = side(own);
        for (std::size_t k = 0; k < list.size(); ++k) {
            if (no_room({own, k})) {
                return true;
            }
        }
        return false;
    };
    if (preview_ && !plan_battle_tiles(width_, tiles_, numbers_).tiles.empty() && (wanting(true) || wanting(false))) {
        return language_ == Language::german
                   ? "Klick: eigenes Feld, als Reiter im Feld daneben, aus. Pfeile: weiter nach links oder rechts. "
                     "Orange und \"!\": Dafür ist das Fenster jetzt zu schmal."
                   : "Click: own tile, a tab in the tile beside it, hidden. Arrows: further left or right. Orange and "
                     "\"!\": the window has no room for it now.";
    }
    return language_ == Language::german
               ? "Klick: eigenes Feld, als Reiter im Feld daneben, aus. Pfeile: weiter nach links oder rechts. Wird es "
                 "zu eng, wird das innerste Feld zuerst zum Reiter."
               : "Click: own tile, a tab in the tile beside it, hidden. Arrows: further left or right. If there is no "
                 "room, the innermost tile becomes a tab first.";
}

// ---- changes -------------------------------------------------------------------------------------------------------

void BattlePanelScreen::changed() {
    buttons_.enable(static_cast<std::size_t>(PageButton::standard), !(tiles_ == BattlePanelTiles{}));
    if (handler_) {
        handler_(tiles_);
    }
}

void BattlePanelScreen::step(std::size_t line, int direction) {
    if (const auto row = row_of(line)) {
        BattleTile& tile = side(row->own)[row->at];
        const TileState next = next_tile_state(side(row->own), row->at, row->own, direction);
        if (next != tile.as) {
            tile.as = next;
            OPENMOO2_LOG_DEBUG("ui", "battle panel page: tile {} of the own side {}: state {}",
                               static_cast<int>(tile.what), row->own, static_cast<int>(next));
            changed();
        }
    }
}

// The focus goes along with the tile.
void BattlePanelScreen::move(std::size_t line, int direction) {
    const auto row = row_of(line);
    if (row && move_tile(side(row->own), row->at, direction)) {
        focus_ = line_of({row->own, direction < 0 ? row->at - 1 : row->at + 1});
        changed();
    }
}

Transition BattlePanelScreen::cancel() {
    OPENMOO2_LOG_DEBUG("ui", "battle panel page: cancelled");
    if (!(tiles_ == opened_)) {
        tiles_ = opened_;
        changed();
    }
    return Transition::pop();
}

Transition BattlePanelScreen::press(PageButton button) {
    switch (button) {
        case PageButton::accept:
            return Transition::pop();
        case PageButton::standard:
            if (!(tiles_ == BattlePanelTiles{})) {
                tiles_ = {};
                changed();
            }
            return Transition::stay();
        case PageButton::cancel:
            return cancel();
    }
    return Transition::stay();
}

// ---- input ---------------------------------------------------------------------------------------------------------

// Arrows choose a line, Space and Enter its state, Page up and Page down its place.
Transition BattlePanelScreen::key(const InputEvent& e) {
    const auto go = [this](int by) {
        auto line = static_cast<int>(focus_.value_or(0));
        do {
            line += by;
        } while (line >= 0 && line < static_cast<int>(kPanelPageLines) && !row_of(static_cast<std::size_t>(line)));
        if (line >= 0 && line < static_cast<int>(kPanelPageLines)) {
            focus_ = static_cast<std::size_t>(line);
        }
    };
    switch (e.key) {
        case Key::escape:
            return cancel();
        case Key::character:
            if (const auto button = page_button_of_key(e, language_)) {
                return press(*button);
            }
            break;
        case Key::up:
            go(-1);
            break;
        case Key::down:
            go(1);
            break;
        case Key::enter:
        case Key::space:
        case Key::right:
        case Key::left:
            if (focus_) {
                step(*focus_, e.key == Key::left ? -1 : 1);
            }
            break;
        case Key::page_up:
        case Key::page_down:
            if (focus_) {
                move(*focus_, e.key == Key::page_up ? -1 : 1);
            }
            break;
        default:
            break;
    }
    return Transition::stay();
}

Transition BattlePanelScreen::handle(const InputEvent& e) {
    if (e.type == InputEvent::Type::key_down) {
        return key(e);
    }
    const bool button_held = buttons_.active();
    if (const auto clicked = buttons_.handle(e)) {
        return press(kPageButtons[*clicked]);
    }
    if (button_held || buttons_.active()) {
        return Transition::stay();
    }
    const auto line = line_at(e.pos);
    if (e.type == InputEvent::Type::mouse_move) {
        focus_ = line ? line : focus_;
        return Transition::stay();
    }
    if (e.type != InputEvent::Type::mouse_down) {
        return Transition::stay();
    }
    if (e.button == MouseButton::right) {
        if (!line) {
            return cancel();
        }
        step(*line, -1);
        return Transition::stay();
    }
    if (e.button != MouseButton::left) {
        return Transition::stay();
    }
    if (!kPanel.rect().contains(e.pos)) {
        return tiles_ == opened_ ? cancel() : Transition::stay();  // as every page: changes need a button
    }
    if (line) {
        focus_ = line;
        if (panel_page_arrow_rect(*line, false).contains(e.pos)) {
            move(*line, -1);
        } else if (panel_page_arrow_rect(*line, true).contains(e.pos)) {
            move(*line, 1);
        } else {
            step(*line, 1);
        }
    }
    return Transition::stay();
}

ClickSound BattlePanelScreen::click_sound(render::Point at) const {
    if (const auto b = buttons_.at(at)) {
        return buttons_.enabled(*b) ? ClickSound::button : ClickSound::none;
    }
    return line_at(at) || (tiles_ == opened_ && !kPanel.rect().contains(at)) ? ClickSound::field : ClickSound::none;
}

// ---- drawing -------------------------------------------------------------------------------------------------------

// The line the keys stand on, for the mark's light.
MarkFields BattlePanelScreen::mark_fields() const {
    MarkFields out;
    out.light = MarkLight::orange;
    if (focus_) {
        out.chosen = metal_line(kPanel, panel_page_line_rect(*focus_));
    }
    return out;
}

void BattlePanelScreen::draw(Surface& surface) {
    if (!art_) {
        return;
    }
    width_ = width_now_ ? width_now_() : width_;
    const BattleTilePlan plan = plan_battle_tiles(width_, tiles_, numbers_);
    const bool pictured = preview_ && !plan.tiles.empty();
    surface.clear_clip();
    const MetalArt& art = *art_;
    NativePainter painter(surface, art.palette, art.fonts.get());
    draw_metal_panel(painter, art, kPanel, language_ == Language::german ? "Kampfleiste" : "Battle panel", 0);
    draw_metal_rule(painter, art, kPanel, kPanel.at.y + kRuleDown);
    // A triangle in the middle of its field; `later` points down, as the order of the lines.
    const auto arrow = [&](std::size_t line, bool later, bool works) {
        constexpr std::int32_t kRows = 5;
        const render::Rect r = panel_page_arrow_rect(line, later);
        const std::uint8_t colour = painter.colour(works ? kArrow : kNoArrow);
        for (std::int32_t y = 0; y < kRows; ++y) {
            const std::int32_t half = later ? kRows - 1 - y : y;
            for (std::int32_t x = -half; x <= half; ++x) {
                surface.pixels().put({r.x + r.w / 2 + x, r.y + (r.h - kRows) / 2 + y}, colour);
            }
        }
    };
    for (std::size_t line = 0; line < kPanelPageLines; ++line) {
        const render::Rect r = panel_page_line_rect(line);
        const render::Point at{kPanel.at.x + kNameLeft, r.y + kTextDown};
        const auto row = row_of(line);
        if (!row) {
            painter.text(kHeading, at, kSides[line == 0 ? 0 : 1].in(language_));
            continue;
        }
        const BattleTile& tile = side(row->own)[row->at];
        const bool off = tile.as == TileState::hidden;
        painter.text(off ? kOff : kLabel, at, kNames[static_cast<std::size_t>(tile.what)].in(language_));
        std::string state{kStates[static_cast<std::size_t>(tile.as)].in(language_)};
        const bool wanting = no_room(*row).has_value();
        if (wanting) {
            state += " !";  // a sign, not only the note below
        }
        if (focus_ == line) {
            state = "(" + state + ")";
        }
        painter.text(off                   ? kOff
                     : wanting && pictured ? kNoRoom
                                           : kValue,
                     {kPanel.at.x + kStateRight, at.y}, state, TextPlace::right);
        arrow(line, false, row->at > 0);
        arrow(line, true, row->at + 1 < side(row->own).size());
    }
    if (pictured) {
        const auto row = focus_ ? row_of(*focus_) : std::nullopt;
        preview_->draw(
            surface, panel_page_picture_room(), width_, plan, tiles_,
            row ? std::optional{BattlePanelPreview::Content{row->own, side(row->own)[row->at].what}} : std::nullopt);
    }
    const auto lines = painter.wrap(kNote, note(), kPageTextWidth);
    for (std::size_t k = 0; k < lines.size() && k < kNoteLines; ++k) {
        painter.line(kNote,
                     {kPanel.at.x + kNoteLeft, kPanel.at.y + kNoteDown + static_cast<std::int32_t>(k) * kNotePitch},
                     lines[k]);
    }
    draw_page_buttons(painter, art, buttons_, language_);
}

}  // namespace openmoo2::ui
