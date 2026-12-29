// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A battle without a mouse (#2052, Remake, docs/design/play-without-mouse.md "The battle"): the light on the field, the
// places of the panel and what a key may not do. A press is a click at the lit place, so every order goes the way of
// the mouse (TacticalScreen::handle); here only the view is given orders of its own.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/battle_windows.hpp"
#include "openmoo2/ui/tactical_anim.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

namespace openmoo2::ui {
namespace {

using Kind = sim::TacticalOrder::Kind;
using What = BattleAim::What;

// Names of the places (MarkFields::names).
constexpr std::int64_t kFieldName = 0, kWeaponName = 10, kButtonName = 20, kWarningName = 30, kOptionName = 40,
                       kTabName = 100, kSpecialName = 500, kShipName = 1000;

// The field of the original's table (its last column and row belong to it) on this canvas.
render::Rect on_canvas(const TacticalPanelPlaces& places, const render::ClipRect& r) {
    const render::Point at = places.on_canvas(render::Point{r.x1, r.y1});
    return {at.x, at.y, r.x2 - r.x1 + 1, r.y2 - r.y1 + 1};
}

}  // namespace

// ---- where the light is
// ----------------------------------------------------------------------------------------------

// Who plays now, a hand or the keys. The stack tells of a resting hand while the window has no places, because
// something flies: that is no hand that has moved.
bool TacticalScreen::note_hand(const InputEvent& event) {
    by_key_ = event.type == InputEvent::Type::key_down || event.by_mark;
    if (event.type == InputEvent::Type::key_down) {
        return true;
    }
    if (event.type == InputEvent::Type::mouse_move && event.rests && by_light_ && mark_fields().places.empty()) {
        return false;
    }
    look_at_light_ = look_at_light_ || (event.by_mark && !by_light_);  // the hand may have moved the view
    by_light_ = event.by_mark;
    return true;
}

bool TacticalScreen::light_on_field() const {
    return by_light_ && !options_.shown() && marked_name().value_or(kFieldName) == kFieldName;
}

BattleHidden TacticalScreen::hidden_ships() const {
    const bool hide = run_->comforts != nullptr && run_->comforts->battle_hide_cloaked;
    return [this, hide](int ship) { return hide && battle_ship_cloaked(run_->state, ship, setup_.viewer); };
}

BattleLight TacticalScreen::light() const {
    if (!run_ || !battle_) {
        return {};
    }
    const auto now = light_ ? battle_light_now(*battle_, run_->state, *light_, hidden_ships()) : std::nullopt;
    return now.value_or(battle_light_on(run_->state, run_->state.current));
}

BattleAim TacticalScreen::light_aim() const {
    return run_ ? battle_aim(run_->state, light(), hidden_ships()) : BattleAim{};
}

std::string TacticalScreen::light_words() const {
    if (!waiting()) {
        return {};
    }
    if (!light_in_sight()) {  // its glimmer at the edge: a press does nothing else
        return run_->language == Language::german ? "außerhalb des Bildes. Enter: dorthin sehen"
                                                  : "out of the picture. Enter: look there";
    }
    return battle_light_words(*battle_, run_->state, light_aim(), run_->language);
}

render::Rect TacticalScreen::light_place() const {
    const sim::TacticalState& s = run_->state;
    const BattleAim aim = light_aim();
    const render::Point corner = camera_->corner(s);
    const render::Rect map{0, 0, canvas_width(), camera_->map_height()};
    render::Rect lit{(aim.cells.x - corner.x) * kTacticalCell, (aim.cells.y - corner.y) * kTacticalCell,
                     aim.cells.w * kTacticalCell, aim.cells.h * kTacticalCell};
    if (aim.what == What::stack) {  // it stands between the cells
        lit.x = s.combat.stacks.i16(aim.index, sim::mf::x) - corner.x * kTacticalCell - kTacticalCell / 2;
        lit.y = s.combat.stacks.i16(aim.index, sim::mf::y) - corner.y * kTacticalCell - kTacticalCell / 2;
    }
    const render::Rect seen = render::intersect(lit, map);
    return seen.empty() ? render::Rect{std::clamp(lit.x, 0, map.w - 1), std::clamp(lit.y, 0, map.h - 1), 1, 1} : seen;
}

// The middle of its cell is on the map's part of the picture.
bool TacticalScreen::light_in_sight() const {
    const render::Point cell = light().cell, corner = camera_->corner(run_->state);
    const render::Point middle{(cell.x - corner.x) * kTacticalCell + kTacticalCell / 2,
                               (cell.y - corner.y) * kTacticalCell + kTacticalCell / 2};
    return render::Rect{0, 0, canvas_width(), camera_->map_height()}.contains(middle);
}

void TacticalScreen::put_light(const BattleLight& light) {
    light_ = light;
    aim_seen_ = light_aim();  // the player has taken it there, so a press is meant for this place
    seen_from_ = 0;
    set_marked(0, kFieldName, light_place());
}

// ---- its ways
// ----------------------------------------------------------------------------------------------------------

bool TacticalScreen::light_step(render::Point by) {
    if (!waiting() || options_.shown()) {
        return false;
    }
    if (!light_in_sight()) {  // nobody steers what he does not see
        look_at_light_ = true;
        update();
        return true;
    }
    const sim::TacticalState& s = run_->state;
    const auto next = battle_light_step(*battle_, s, light(), by, hidden_ships());
    if (!next) {
        return false;
    }
    put_light(*next);
    // The view comes along, some cells before the light is at its edge.
    constexpr std::int32_t kAhead = 3;
    for (int k = 0; k < sim::kTacticalGridW; ++k) {
        const render::Point corner = camera_->corner(s);
        const render::Point in{next->cell.x - corner.x, next->cell.y - corner.y};
        const std::int32_t wide = camera_->cells(), high = camera_->map_height() / kTacticalCell;
        const render::Point way{by.x < 0 && in.x < kAhead           ? -1
                                : by.x > 0 && in.x >= wide - kAhead ? 1
                                                                    : 0,
                                by.y < 0 && in.y < kAhead           ? -1
                                : by.y > 0 && in.y >= high - kAhead ? 1
                                                                    : 0};
        if (way == render::Point{}) {
            break;
        }
        scroll_by(way);
        if (camera_->corner(s) == corner) {
            break;  // the field ends there
        }
    }
    update();
    return true;
}

bool TacticalScreen::light_to_enemy(bool back) {
    if (!waiting() || options_.shown()) {
        return false;
    }
    const auto next = battle_light_next(battle_light_enemies(*battle_, run_->state, hidden_ships()), light(), back);
    if (!next) {
        return false;
    }
    put_light(*next);
    if (!light_in_sight()) {
        order({Kind::look, next->cell.x, next->cell.y});
    }
    update();
    return true;
}

bool TacticalScreen::light_home() {
    if (!waiting() || options_.shown()) {
        return false;
    }
    put_light(battle_light_on(run_->state, run_->state.current));
    if (!light_in_sight()) {
        show_current();
    }
    update();
    return true;
}

// Another ship has its turn: the light begins on it, so an Enter too many finds nothing to do. The same when what it
// stood on is gone; it never goes on to another enemy by itself.
bool TacticalScreen::follow_turn() {
    if (!waiting()) {
        return false;
    }
    const bool turn = light_turn_ != run_->state.current;
    const bool chosen = std::exchange(chosen_ship_, -1) == run_->state.current;
    if (turn) {
        light_turn_ = run_->state.current;
        turn_rest_.begin(ticks_, true);
    }
    if (chosen) {
        turn_rest_ = {};  // a letter now is meant for it
    }
    if (turn || (light_ && !battle_light_now(*battle_, run_->state, *light_, hidden_ships()))) {
        light_.reset();
        look_at_light_ = true;
        forget_mark();
    }
    if (light_) {
        light_->cell = light().cell;  // as far as it has followed a stack
    }
    // A shot, a flight or a switch has made something else of the lit place: the next press was meant for what was
    // there before.
    if (const BattleAim aim = light_aim(); !(aim == aim_seen_)) {
        aim_seen_ = aim;
        seen_from_ = ticks_ + kMarkRestTicks;
    }
    if (!by_light_ || !std::exchange(look_at_light_, false) || light_in_sight()) {
        return false;
    }
    const render::Point cell = light().cell;
    seen_from_ = ticks_ + kMarkRestTicks;
    order({Kind::look, cell.x, cell.y});
    return true;
}

void TacticalScreen::keep_light_in_view() {
    if (!by_light_ || !waiting() || light_in_sight()) {
        return;
    }
    const render::Point corner = camera_->corner(run_->state), cell = light().cell;
    const std::int32_t right = std::min(corner.x + camera_->cells(), sim::kTacticalGridW) - 1;
    const std::int32_t low = std::min(corner.y + camera_->map_height() / kTacticalCell, sim::kTacticalGridH) - 1;
    const render::Point kept{std::clamp(cell.x, std::max(corner.x, 0), right),
                             std::clamp(cell.y, std::max(corner.y, 0), low)};
    light_ = battle_light_at(run_->state, kept, hidden_ships());
}

// SCAN and BOARD are for ships: the light goes to the nearest enemy, when it is on none.
void TacticalScreen::aim_at_ships() {
    if (!waiting() || !battle_picks_ships(run_->state)) {
        return;
    }
    const bool on_other = light().ship >= 0 && light().ship != run_->state.current;
    if (!by_light_) {  // a letter beside the mouse: the picture stays, the next key begins there
        const std::vector<BattleLight> enemies = battle_light_enemies(*battle_, run_->state, hidden_ships());
        if (!on_other && !enemies.empty()) {
            put_light(enemies.front());
        }
        return;
    }
    if (!on_other) {
        if (!light_to_enemy(false)) {
            light_home();
        }
        return;
    }
    put_light(light());
}

// ---- what a key may not do
// ---------------------------------------------------------------------------------------------

// A letter that ends a turn, or gives it away, was meant for the ship before when it comes right after the change.
bool TacticalScreen::pressed_too_soon(const InputEvent& event) {
    constexpr std::string_view kCosts = "adrtwz";
    return remake_input() && waiting() && kCosts.find(event.character) != std::string_view::npos &&
           turn_rest_.too_soon(ticks_);
}

// RETREAT by a key asks first, and the light of the question is on NO.
Transition TacticalScreen::ask_retreat() {
    const sim::TacticalOrder retreat{Kind::retreat};
    if (!waiting() || battle_->order_check(retreat) != sim::TacticalRefusal::none) {
        return order(retreat);
    }
    return ask(
        render::utf8_to_font_text(run_->language == Language::german
                                      ? "Soll dieses Schiff fliehen? Es verlässt den Kampf, wenn es wieder am Zug ist."
                                      : "Shall this ship retreat? It leaves the battle when its next turn comes."),
        retreat, false, true);
}

// ---- the places of the keys
// --------------------------------------------------------------------------------------------

MarkFields TacticalScreen::mark_fields() const {
    MarkFields out;
    if (!waiting() || run_->combat == nullptr) {
        return out;  // the other side moves, something flies, or a box waits
    }
    if (options_.shown()) {
        if (options_.is_open()) {
            add_option_places(out);
        }
        return out;
    }
    out.jumps = true;
    out.begin_area();
    out.add(light_place(), kFieldName);
    add_weapon_places(out);
    add_button_places(out);
    return out;
}

// The tabs of the panel or of its tiles, and the lines a click switches or chooses.
void TacticalScreen::add_weapon_places(MarkFields& out) const {
    const sim::TacticalState& s = run_->state;
    const BattleTilePlan plan = tiles();
    const TacticalPanelPlaces places = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, plan);
    const std::size_t begin = out.places.size();
    std::optional<std::size_t> first;
    out.begin_area();
    const auto weapons = [&](std::int32_t x, std::int32_t wide) {
        for (int k = 0; k < static_cast<int>(kBattleWindowRows); ++k) {
            if (s.combat.ships.i16(s.current, sim::sf::weapon(k, sim::sf::w_id)) != 0) {
                first = first.value_or(out.places.size());
                const render::Rect line{x, kTacticalRowY + k * kTacticalRowH + down(), wide, kTacticalRowH};
                out.add(line, kWeaponName + k);
                out.steps.push_back(line);  // on, held for a volley, off
            }
        }
    };
    constexpr std::int64_t kPerSide = 16;
    if (plan.tiles.empty()) {
        for (std::size_t k = 0; k < kTacticalTabFields.size(); ++k) {
            render::Rect tab = on_canvas(places, kTacticalTabFields[k]);
            --tab.w;  // the column between them belongs to the second one
            tab.x += k == 1 ? 1 : 0;
            out.add(tab, kTabName + static_cast<std::int64_t>(k));
        }
        const std::int32_t x = places.on_canvas(kTacticalRowX1), wide = kTacticalRowX2 - kTacticalRowX1 + 1;
        if (!specials_) {
            weapons(x, wide);
        } else if (run_->panel) {  // only to be explained
            const std::size_t lines = tactical_special_lines(s, run_->panel->texts, s.current).size();
            for (std::size_t row = 0; row < std::min(lines, kBattleWindowRows); ++row) {
                out.add(
                    {x, kTacticalRowY + static_cast<std::int32_t>(row) * kTacticalRowH + down(), wide, kTacticalRowH},
                    kSpecialName + static_cast<std::int64_t>(row));
            }
        }
    }
    for (const BattleTilePlace& tile : plan.tiles) {
        constexpr std::int32_t kTabY = 361, kTabRows = 14, kIndent = 8;
        const BattleContent open = open_tabs_.open(tile);
        if (tile.tabs.size() > 1) {
            for (const BattleTab& t : battle_tabs(tile, open, run_->language)) {
                out.add({t.from, kTabY + down(), t.to - t.from, kTabRows},
                        kTabName + (tile.own ? kPerSide : 2 * kPerSide) + static_cast<std::int64_t>(t.what));
            }
        }
        if (!tile.own) {
            continue;
        }
        if (open == BattleContent::weapons) {
            weapons(tile.from + kIndent, tile.width() - 2 * kIndent);
        } else if (open == BattleContent::initiative || open == BattleContent::specials) {
            // Lists that may have more entries than lines. Enter takes a ship, or says why it cannot; a special system
            // is only explained.
            const bool specials = open == BattleContent::specials;
            const std::vector<int> ships = specials ? std::vector<int>{} : battle_ships_to_move(s, setup_.viewer);
            const std::size_t entries = specials ? systems_listed() : ships.size();
            const std::size_t top = battle_list_scrolled(entries, (specials ? listed_ : waiting_).at(s.current), 0);
            for (std::size_t row = 0; row < kBattleWindowRows; ++row) {
                if (const auto entry = battle_list_entry(entries, top, row)) {
                    out.add(
                        {tile.from + kIndent, kTacticalRowY + static_cast<std::int32_t>(row) * kTacticalRowH + down(),
                         tile.width() - 2 * kIndent, kTacticalRowH},
                        specials ? kSpecialName + static_cast<std::int64_t>(*entry) : kShipName + ships[*entry]);
                }
            }
            const std::int64_t on = marked_name().value_or(kFieldName);
            if (specials ? on >= kSpecialName && on < kShipName : on >= kShipName) {  // the light is in this one
                out.list = render::Rect{tile.from, kTacticalRowY + down(), tile.width(),
                                        static_cast<std::int32_t>(kBattleWindowRows) * kTacticalRowH};
                out.lines = static_cast<std::int32_t>(kBattleWindowRows) - 2;  // its ends tell how many more there are
            }
        }
    }
    if (out.places.size() == begin) {
        out.areas.pop_back();
        return;
    }
    out.areas.back().first = first.value_or(begin);
}

// The seven buttons, and the warning of a missile where the small map was. They begin on SCAN, which costs nothing.
void TacticalScreen::add_button_places(MarkFields& out) const {
    const TacticalPanelPlaces places = TacticalPanelPlaces::for_tiles({canvas_width(), canvas_height()}, tiles());
    out.begin_area();
    out.areas.back().first = out.places.size() + static_cast<std::size_t>(TacticalButton::scan);
    for (std::size_t k = 0; k < kTacticalButtonCount; ++k) {
        out.add(on_canvas(places, kTacticalButtons[k].hit), kButtonName + static_cast<std::int64_t>(k));
    }
    if (run_->state.step_word == 1) {
        out.add(on_canvas(places, kTacticalWarning), kWarningName);
    }
}

// The options panel: the button that closes it first, then SELF DESTRUCT and the lamps.
void TacticalScreen::add_option_places(MarkFields& out) const {
    const BoxScale boxes = box_scale();
    const render::Point by = options_shift(boxes.picture);
    const auto add = [&](render::Rect r, std::int64_t name) {
        r.x += by.x;
        r.y += by.y;
        if (options_zoom_) {  // drawn enlarged
            const std::int32_t f = options_zoom_->factor;
            r = {options_zoom_->dest.x + (r.x - options_zoom_->box.x) * f,
                 options_zoom_->dest.y + (r.y - options_zoom_->box.y) * f, r.w * f, r.h * f};
        }
        out.add(boxes.to_whole(r), name);
    };
    const auto button = [&](render::Point at, const std::shared_ptr<const render::Sprite>& picture, std::int64_t name) {
        if (picture) {
            add({at.x, at.y, picture->size.w, picture->size.h}, name);
        }
    };
    if (run_->panel && run_->panel->options) {
        button(kOptionsInfoAt, run_->panel->options->info[0], kOptionName);
        button(kOptionsDestructAt, run_->panel->options->destruct[0], kOptionName + 1);
    }
    for (std::size_t k = 0; k < kLampZoneY.size(); ++k) {
        add({kLampZoneX1, kLampZoneY[k][0], kLampZoneX2 - kLampZoneX1 + 1, kLampZoneY[k][1] - kLampZoneY[k][0] + 1},
            kOptionName + 2 + static_cast<std::int64_t>(k));
        out.steps.push_back(out.places.back());
    }
}

// On the field the arrows are the light's; in the panel they go from place to place as in every window.
bool TacticalScreen::walk_mark(MarkStep step) {
    if (options_.shown() || marked_name().value_or(kFieldName) != kFieldName) {
        return false;
    }
    switch (step) {
        case MarkStep::left:
            light_step({-1, 0});
            return true;
        case MarkStep::right:
            light_step({1, 0});
            return true;
        case MarkStep::up:
            light_step({0, -1});
            return true;
        case MarkStep::down:
            light_step({0, 1});
            return true;
        case MarkStep::next:
        case MarkStep::previous:
            break;
    }
    return false;
}

// How many special systems the ship has whose turn it is.
std::size_t TacticalScreen::systems_listed() const {
    return run_->panel ? tactical_special_lines(run_->state, run_->panel->texts, run_->state.current).size() : 0;
}

// The list of the wide panel the light is in, by its lines; the wheel turns the same ones.
std::int32_t TacticalScreen::scroll_list(std::int32_t lines) {
    if (!waiting()) {
        return 0;
    }
    const bool specials = marked_name().value_or(kFieldName) < kShipName;
    BattleListScroll& list = specials ? listed_ : waiting_;
    const std::size_t entries = specials ? systems_listed() : battle_ships_to_move(run_->state, setup_.viewer).size();
    const int current = run_->state.current;
    const std::size_t before = battle_list_scrolled(entries, list.at(current), 0);
    list.turn(current, entries, lines);
    return static_cast<std::int32_t>(list.at(current)) - static_cast<std::int32_t>(before);
}

bool TacticalScreen::jump_mark(Key to) {
    switch (to) {
        case Key::page_down:
            return light_to_enemy(false);
        case Key::page_up:
            return light_to_enemy(true);
        case Key::home:
            return light_home();
        default:
            return false;
    }
}

bool TacticalScreen::walks_on() const {
    return waiting() && light_on_field();
}

// What a press would do, beside the light, and the way of a flight. Not under a box, which has the keys then.
void TacticalScreen::draw_light_words(Surface& surface) const {
    if (!light_on_field() || !waiting() || covered() || !run_->panel || !run_->panel->fonts) {
        return;
    }
    std::optional<render::Point> from;
    if (light_aim().what == What::move && light_in_sight()) {
        const render::Rect own = battle_ship_cells(run_->state, run_->state.current);
        const render::Point corner = camera_->corner(run_->state);
        from = render::Point{(own.x - corner.x) * kTacticalCell + own.w * kTacticalCell / 2,
                             (own.y - corner.y) * kTacticalCell + own.h * kTacticalCell / 2};
    }
    draw_battle_light_words(surface, *run_->panel->fonts, light_words(), light_place(), camera_->map_height(), from);
}

}  // namespace openmoo2::ui
