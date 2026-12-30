// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleets screen's behaviour (docs/re/fleets-screen.md): what the pointer scans, the buttons and keys, and the
// orders with their questions and messages. The drawing is in fleets_screen.cpp and fleets_panel.cpp.
#include <algorithm>
#include <format>
#include <iterator>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/fleet_figures.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/key_sounds.hpp"

namespace openmoo2::ui {
namespace {

// H string numbers of the boxes.
constexpr std::size_t kHLaneBlocked = 0x21, kHFlux = 0x24, kHLearned = 0x74, kHNoOrders = 0x75, kHAllCancelled = 0x76,
                      kHAllRelocated = 0x77, kHBlackHoleGoal = 0x78, kHNoOfficers = 0x79;
constexpr std::size_t kHValueLost = 0x7A, kHValueLostMany = 0x7C;  // + 1 before a vowel
constexpr std::size_t kHOfficerLeaves = 0x7E, kHScrapAborted = 0x7F, kHScrapValue = 0x80, kHScrapValueMany = 0x81;
constexpr std::size_t kHRelocationLane = 0x82, kHRelocateToHole = 0x83, kHRelocateFromHole = 0x84,
                      kHRelocateToUnknown = 0x85, kHRelocateFromUnknown = 0x86, kHGuarded = 0x87, kHNoColony = 0x88,
                      kHRelocationEnded = 0x89;
constexpr std::size_t kHOutOfRange = 0x90, kHUnknownOutOfRange = 0x91;

constexpr std::size_t kFirstAppName = 83;  // tech name table: application a is string 83 + a

// Pointer pictures of the relocation modes (docs/re/fleets-screen.md "Pointer").
constexpr int kPointerRelocateAll = 16;

// A button's rectangle from its corner and size.
constexpr render::Rect button(render::Point at, std::int32_t w, std::int32_t h) {
    return {at.x, at.y, w, h};
}
constexpr render::Rect kPrevButton = button(kFleetsPrevAt, 32, 19);
constexpr render::Rect kNextButton = button(kFleetsNextAt, 31, 19);

// The buttons whose place depends on the canvas.
struct Buttons {
    render::Rect all, leaders, relocate, scrap, back, support, combat, up, down;
    explicit Buttons(const FleetsLayout& l)
        : all(moved(kFleetsAllAt, 0, l.down(), 74, 28)),
          leaders(moved(kFleetsLeadersAt, 0, l.down(), 73, 27)),
          relocate(moved(kFleetsRelocateAt, l.middle(), l.down(), 89, 28)),
          scrap(moved(kFleetsScrapAt, l.extra(), l.down(), 73, 28)),
          back(moved(kFleetsReturnAt, l.extra(), l.down(), 73, 27)),
          support(moved(kFleetsSupportAt, l.middle(), l.down(), 61, 19)),
          combat(moved(kFleetsCombatAt, l.middle(), l.down(), 60, 19)),
          up(moved(kFleetsUpAt, l.extra(), 0, 13, 24)),
          down(moved(kFleetsDownAt, l.extra(), l.grid_down(), 14, 25)) {}

private:
    static render::Rect moved(render::Point at, std::int32_t dx, std::int32_t dy, std::int32_t w, std::int32_t h) {
        return button({at.x + dx, at.y + dy}, w, h);
    }
};

constexpr std::uint32_t kLinePhases = 8;

// Ships of the shown fleet, 0 without one.
std::size_t ships_in(const sim::FleetsView& view, const FleetsState& state) {
    return state.icon >= 0 ? view.ships[static_cast<std::size_t>(state.icon)].size() : 0;
}

// True when the filters show this ship (combat ships are kind 0).
bool passes(const sim::FleetsShip& ship, const FleetsState& state) {
    return ship.kind == 0 ? state.combat : state.support;
}

// For the race word: some box texts differ before a vowel.
bool starts_with_vowel(std::string_view word) {
    return !word.empty() && std::string_view{"AEIOUaeiou"}.find(word.front()) != std::string_view::npos;
}

// The ship with this slot in the fleet, or null.
const sim::FleetsShip* ship_of(const std::vector<sim::FleetsShip>& fleet, std::uint16_t slot) {
    const auto it = std::ranges::find(fleet, slot, &sim::FleetsShip::slot);
    return it != fleet.end() ? &*it : nullptr;
}

// The two lists are the same ships in the same order and differ at most in their names (a rename).
bool only_names_differ(const std::vector<sim::FleetsShip>& a, const std::vector<sim::FleetsShip>& b) {
    return std::ranges::equal(a, b, [](const sim::FleetsShip& x, const sim::FleetsShip& y) {
        return x.slot == y.slot && x.owner == y.owner && x.colour == y.colour && x.picture == y.picture &&
               x.hull == y.hull && x.kind == y.kind && x.hits == y.hits && x.max_hits == y.max_hits &&
               x.details == y.details && x.travel == y.travel;
    });
}

}  // namespace

// See the header.
FleetsScreen::FleetsScreen(sim::FleetsView view, std::shared_ptr<const FleetsArt> art, FleetsHooks hooks)
    : view_(std::move(view)),
      art_(std::move(art)),
      hooks_(std::move(hooks)),
      state_(fleets_initial_state(view_)),
      revision_(hooks_.revision ? hooks_.revision() : 0) {
    state_.original_words = hooks_.original_fields;
    OPENMOO2_LOG_DEBUG("ui", "fleets screen opens: viewer {}, {} icons, {} own ships, shown icon {}", view_.viewer,
                       view_.icons.size(), view_.own_ships, state_.icon);
}

// Takes the SUPPORT / COMBAT filters kept by the app.
void FleetsScreen::set_filters(bool support, bool combat) {
    state_.support = support || !combat;
    state_.combat = combat;
    if (state_.icon >= 0 && fleets_listed(view_, state_).empty()) {
        next_fleet(1);
    }
}

// Save slots of the marked ships; none for a foreign fleet.
std::vector<std::uint16_t> FleetsScreen::selected_slots() const {
    std::vector<std::uint16_t> out;
    if (own_fleet()) {
        const auto& ships = view_.ships[static_cast<std::size_t>(state_.icon)];
        for (std::size_t k = 0; k < ships.size() && k < state_.selected.size(); ++k) {
            if (state_.selected[k]) {
                out.push_back(ships[k].slot);
            }
        }
    }
    return out;
}

// True when the shown fleet is the viewer's.
bool FleetsScreen::own_fleet() const {
    return fleets_shows_own(view_, state_);
}

// An order, a turn or another screen changed the game: take the new view and keep what still exists.
void FleetsScreen::refresh() {
    if (!hooks_.revision || !hooks_.load || hooks_.revision() == revision_) {
        return;
    }
    revision_ = hooks_.revision();
    auto fresh = hooks_.load();
    if (!fresh) {
        return;
    }
    OPENMOO2_LOG_TRACE("ui", "fleets screen: the game changed, revision {}", revision_);
    const After after = std::exchange(after_, After::nothing);
    std::vector<std::uint16_t> shown;
    if (state_.icon >= 0) {
        for (const sim::FleetsShip& s : view_.ships[static_cast<std::size_t>(state_.icon)]) {
            shown.push_back(s.slot);
        }
    }
    const std::vector<std::int32_t> old_order = view_.table_order();
    const auto place = std::ranges::find(old_order, state_.icon) - old_order.begin();
    const std::int32_t row = state_.first_row;
    const std::int32_t hover_ship = state_.hover_ship;
    // What a rename keeps (#280): when nothing but the names of the ships of the shown fleet changed, the marks, the
    // ship the data panel describes and the trip stay as they were.
    const std::int32_t old_icon = state_.icon;
    const std::vector<bool> old_marks = state_.selected;
    const std::optional<sim::MovePlan> old_plan = state_.plan;
    const std::vector<sim::FleetsShip> old_ships =
        old_icon >= 0 ? view_.ships[static_cast<std::size_t>(old_icon)] : std::vector<sim::FleetsShip>{};
    view_ = std::move(fresh->first);
    art_ = std::move(fresh->second);
    state_.hover_icon = -1;
    state_.relocate_from = -1;
    const auto icons = static_cast<std::int32_t>(view_.icons.size());
    std::int32_t icon = -1;
    bool gone = false;  // no ship of the fleet shown before is left
    if (after == After::move) {
        // The original keeps the place in its new list of fleets, whatever fleet is there now.
        const std::vector<std::int32_t> order = view_.table_order();
        icon = order.empty() ? -1 : order[std::min(static_cast<std::size_t>(place), order.size() - 1)];
    } else {
        for (std::int32_t i = 0; i < icons && icon < 0; ++i) {
            if (std::ranges::any_of(view_.ships[static_cast<std::size_t>(i)], [&](const sim::FleetsShip& s) {
                    return passes(s, state_) && std::ranges::find(shown, s.slot) != shown.end();
                })) {
                icon = i;
            }
        }
        if (icon < 0) {
            gone = true;
            icon = view_.first_own_icon();
            state_.hover_star = -1;
        }
    }
    show_icon(icon);
    if ((gone || after == After::move) && icon >= 0 && !hooks_.original_fields &&
        fleets_listed(view_, state_).empty()) {
        next_fleet(1);  // Remake: one with ships that pass the filters, as at the opening (#2207)
        icon = state_.icon;
    }
    if (after == After::nothing && icon == old_icon && icon >= 0 &&
        only_names_differ(old_ships, view_.ships[static_cast<std::size_t>(icon)])) {
        state_.selected = old_marks;
        state_.hover_ship = hover_ship;
        state_.plan = old_plan;
    }
    scroll(row);
    if (after == After::move && hover_ship < static_cast<std::int32_t>(state_.selected.size())) {
        state_.hover_ship = hover_ship;
    }
}

// Shows a fleet from its first row with nothing marked.
void FleetsScreen::show_icon(std::int32_t icon) {
    state_.icon = icon;
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: shows icon {}", icon);
    state_.first_row = 0;
    state_.hover_ship = -1;
    pointed_ = -1;
    state_.selected.assign(ships_in(view_, state_), false);
    state_.plan.reset();
}

// The arrows: the next fleet of the same side (own or foreign) that has ships to show.
void FleetsScreen::next_fleet(std::int32_t step) {
    const bool own = own_fleet();
    const std::int32_t next = view_.next_fleet(state_.icon, step, [&](std::size_t at) {
        return (view_.icons[at].owner == view_.viewer) == own &&
               std::ranges::any_of(view_.ships[at], [&](const sim::FleetsShip& s) { return passes(s, state_); });
    });
    if (next >= 0) {
        show_icon(next);
    }
}

// The arrows and their keys. The original places the bar with the height it had for the fleet before (0x743B0).
void FleetsScreen::next_fleet_by_arrow(std::int32_t step) {
    const std::int32_t before = state_.icon;
    ScrollBar old = state_.bar;
    old.total = layout_.rows_of(fleets_listed(view_, state_).size());
    next_fleet(step);
    if (!hooks_.fix_scroll_bar && state_.icon != before) {
        state_.bar.misplace(layout_.rows_of(fleets_listed(view_, state_).size()), 0, old.height());
        state_.first_row = state_.bar.first;
    }
}

// One of the two filters is always on: switching the last one off switches the other one on.
void FleetsScreen::toggle_filter(bool support) {
    if (view_.own_ships == 0) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: filters not switched: the viewer has no ships");
        return;
    }
    const std::vector<std::size_t> before = fleets_listed(view_, state_);
    bool& clicked = support ? state_.support : state_.combat;
    bool& other = support ? state_.combat : state_.support;
    clicked = !clicked;
    other = other || !clicked;
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: filters support {}, combat {}", state_.support, state_.combat);
    if (hooks_.filters) {
        hooks_.filters(state_.support, state_.combat);
    }
    if (state_.icon < 0) {
        return;
    }
    const auto& ships = view_.ships[static_cast<std::size_t>(state_.icon)];
    for (std::size_t k = 0; k < ships.size() && k < state_.selected.size(); ++k) {
        state_.selected[k] = state_.selected[k] && passes(ships[k], state_);
    }
    state_.first_row = 0;
    const std::vector<std::size_t> listed = fleets_listed(view_, state_);
    if (state_.hover_ship >= 0) {  // the place stays marked, whatever ship is there now
        const auto place = static_cast<std::size_t>(
            std::ranges::find(before, static_cast<std::size_t>(state_.hover_ship)) - before.begin());
        state_.hover_ship = place < listed.size() ? static_cast<std::int32_t>(listed[place]) : -1;
    }
    if (listed.empty()) {
        next_fleet(1);
    }
    plan_trip();
}

bool FleetsScreen::shows_more(render::Size canvas, render::Size than) const {
    const auto cells = [](render::Size size) {
        return static_cast<std::size_t>(FleetsLayout::for_canvas(size).ships());
    };
    return entries_.fills(cells(canvas), cells(than), [this] {
        std::size_t most = 0;
        for (const auto& fleet : view_.ships) {
            most = std::max(most, fleet.size());
        }
        return most;
    });
}

// New canvas: the same ship stays at the top.
void FleetsScreen::canvas_changed() {
    const std::int32_t top_ship = state_.first_row * layout_.columns;
    layout_ = FleetsLayout::for_canvas({canvas_width(), canvas_height()});
    state_.bar = {.visible = layout_.grid_rows(), .track = layout_.track()};
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: canvas {}x{}, {} x {} cells", layout_.width, layout_.height,
                       layout_.columns, layout_.grid_rows());
    state_.first_row = top_ship / layout_.columns;
    scroll(0);
}

// Scrolls the grid by `rows`.
void FleetsScreen::scroll(std::int32_t rows) {
    const std::int32_t count = layout_.rows_of(fleets_listed(view_, state_).size());
    const std::int32_t row = state_.first_row;
    state_.bar.follow(count, std::clamp(row, 0, std::max(count - layout_.grid_rows(), 0)));
    state_.bar.scroll(rows);
    bar_moved(row);
}

// After the scroll bar moved: a new first row forgets the marked place.
void FleetsScreen::bar_moved(std::int32_t row) {
    state_.first_row = state_.bar.first;
    if (row != state_.first_row) {
        state_.hover_ship = -1;
        pointed_ = -1;
    }
}

// Dragging the scroll bar; true when it took the event.
PressUse FleetsScreen::press_use(render::Point at, MouseButton button) const {
    if (button != MouseButton::left) {
        return PressUse::waits;
    }
    render::Rect bar = kFleetsBarField;
    bar.x += layout_.extra();
    bar.h += layout_.grid_down();
    if (layout_.rows_of(fleets_listed(view_, state_).size()) > layout_.grid_rows() && bar.contains(at)) {
        return PressUse::follows;
    }
    return own_fleet() && state_.mode != FleetsMode::relocate && cell_at(at) >= 0 ? PressUse::own : PressUse::waits;
}

bool FleetsScreen::hold_bar(const InputEvent& event) {
    const std::int32_t count = layout_.rows_of(fleets_listed(view_, state_).size());
    render::Rect field = kFleetsBarField;
    field.h += layout_.grid_down();
    const bool on_bar = bar_hold_.takes(event, field, layout_.extra());
    if (count <= layout_.grid_rows()) {
        return false;
    }
    if (!on_bar) {
        // Nothing else reacts to a pointer that holds the bar.
        return bar_hold_.held() && event.type == InputEvent::Type::mouse_move;
    }
    const std::int32_t row = state_.first_row;
    state_.bar.follow(count, row);
    state_.bar.hold(event.pos.y - kFleetsBarField.y);
    bar_moved(row);
    return true;
}

// The ship shown in the grid cell under a point, or -1.
std::int32_t FleetsScreen::cell_at(render::Point at) const {
    const std::vector<std::size_t> listed = fleets_listed(view_, state_);
    for (std::int32_t cell = 0; cell < layout_.ships(); ++cell) {
        const render::Point o = layout_.cell_at(cell);
        const auto k = static_cast<std::size_t>(state_.first_row * layout_.columns + cell);
        if (k < listed.size() && button(o, kFleetsCellSize + 1, kFleetsCellSize + 1).contains(at)) {
            return static_cast<std::int32_t>(listed[k]);
        }
    }
    return -1;
}

// The star of the small map under a point, or -1. The icons of the fleets lie over the stars.
std::int32_t FleetsScreen::star_at(render::Point at) const {
    if (!kFleetsMapBox.contains(at) || icon_at(at) >= 0) {
        return -1;
    }
    std::vector<render::Rect> fields;
    fields.reserve(view_.stars.size());
    for (std::size_t s = 0; s < view_.stars.size(); ++s) {
        fields.push_back(fleets_star_field(view_, s));
    }
    return star_field_at(fields, at, hooks_.original_fields);
}

// The fleet icon of the small map under a point, or -1.
std::int32_t FleetsScreen::icon_at(render::Point at) const {
    for (std::size_t i = 0; i < view_.icons.size(); ++i) {
        if (fleets_icon_field(view_, *art_, i).contains(at)) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

// Where a click finds each fleet and no other: its icon, or a small spot of what is free of it, nearest to its middle.
// As in icon_at() the first of several fleets has the point, so only the ones before it can cover an icon. Every field
// is worked out once: this is asked several times for each picture.
std::vector<std::optional<render::Rect>> FleetsScreen::icon_spots() const {
    std::vector<render::Rect> fields;
    fields.reserve(view_.icons.size());
    for (std::size_t i = 0; i < view_.icons.size(); ++i) {
        fields.push_back(fleets_icon_field(view_, *art_, i));
    }
    std::vector<std::optional<render::Rect>> out(fields.size());
    std::vector<render::Rect> above;  // those that overlap this one
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const render::Rect& f = fields[i];
        above.clear();
        bool hidden = f.empty();
        for (std::size_t k = 0; k < i && !hidden; ++k) {
            const render::Rect both = intersect(f, fields[k]);
            hidden = both == f;  // wholly under one other, as in a stack at one star
            if (!both.empty()) {
                above.push_back(fields[k]);
            }
        }
        if (hidden) {
            continue;
        }
        const render::Point middle{f.x + f.w / 2, f.y + f.h / 2};
        std::optional<render::Point> best;
        std::int32_t least = 1000;
        for (std::int32_t y = f.y; y < f.y + f.h; ++y) {
            for (std::int32_t x = f.x; x < f.x + f.w; ++x) {
                const std::int32_t far = std::max(std::abs(x - middle.x), std::abs(y - middle.y));
                if (far < least &&
                    std::ranges::none_of(
                        above, [x, y](const render::Rect& r) { return r.contains(render::Point{x, y}); })) {
                    best = {x, y};
                    least = far;
                }
            }
        }
        if (best) {
            out[i] = least == 0 ? f : render::Rect{best->x - 1, best->y - 1, 3, 3};
        }
    }
    return out;
}

// What the pointer is on stays scanned until it is on something else.
void FleetsScreen::scan(render::Point at) {
    pointed_ = own_fleet() ? cell_at(at) : -1;
    if (const std::int32_t k = pointed_; k >= 0) {
        state_.hover_ship = k;
        state_.hover_star = -1;
        state_.hover_icon = -1;
        state_.plan.reset();
    } else if (const std::int32_t star = star_at(at); star >= 0) {
        if (!view_.stars[static_cast<std::size_t>(star)].black_hole) {
            state_.hover_icon = -1;
            if (star != state_.hover_star) {
                state_.hover_star = star;
                plan_trip();
            }
        }
    } else if (const std::int32_t icon = icon_at(at); icon >= 0) {
        state_.hover_icon = icon;
        state_.hover_star = -1;
        state_.plan.reset();
    }
}

// The trip of the marked ships to the scanned star, for the line and the data panel.
void FleetsScreen::plan_trip() {
    state_.plan.reset();
    const std::vector<std::uint16_t> ships = selected_slots();
    if (hooks_.plan && state_.hover_star >= 0 && !ships.empty()) {
        state_.plan = hooks_.plan(ships, static_cast<std::size_t>(state_.hover_star));
    }
}

// Opens a box through the app.
Transition FleetsScreen::box(FleetsHooks::Box kind, std::string text) const {
    return hooks_.box ? hooks_.box(kind, std::move(text)) : Transition::stay();
}

// The help fields, with as many ship cells as are filled.
ScreenHelp FleetsScreen::help() const {
    const std::size_t count = fleets_listed(view_, state_).size();
    return layout_.help(count - std::min(static_cast<std::size_t>(state_.first_row * layout_.columns), count));
}

// Takes changes of the game and advances the blinking and the trip line.
Transition FleetsScreen::tick() {
    refresh();
    if (passes_.tick()) {
        state_.flash_frame =
            access_look().calm ? 0U : (state_.flash_frame + 1) % static_cast<std::uint32_t>(kFleetsSmallFrames);
        state_.line_phase = (state_.line_phase + 1) % kLinePhases;
    }
    return Transition::stay();
}

// Wheel, scroll bar, pointer, mark dragging, clicks and keys.
Transition FleetsScreen::handle(const InputEvent& event) {
    refresh();
    switch (event.type) {
        case InputEvent::Type::mouse_wheel:
            scroll(-event.wheel);
            return Transition::stay();
        case InputEvent::Type::mouse_up:
            if (event.button != MouseButton::left && remake_input()) {
                return Transition::stay();  // the drag is the left button's
            }
            drag_.reset();
            static_cast<void>(hold_bar(event));
            return Transition::stay();
        case InputEvent::Type::mouse_move: {
            if (hold_bar(event)) {
                return Transition::stay();
            }
            scan(event.pos);
            const std::int32_t k = drag_ && own_fleet() ? cell_at(event.pos) : -1;
            if (k >= 0) {
                state_.selected[static_cast<std::size_t>(k)] = *drag_;
            }
            return Transition::stay();
        }
        case InputEvent::Type::mouse_down:
            if (hold_bar(event)) {
                return Transition::stay();
            }
            scan(event.pos);
            if (event.button == MouseButton::left) {
                return click(event.pos);
            }
            if (const std::int32_t k = own_fleet() ? cell_at(event.pos) : -1;
                event.button == MouseButton::right && k >= 0 && hooks_.ship_window) {
                return hooks_.ship_window(
                    view_.ships[static_cast<std::size_t>(state_.icon)][static_cast<std::size_t>(k)].slot);
            }
            if (event.button == MouseButton::right && state_.mode == FleetsMode::relocate) {
                // Right click: a star's relocation ends, anywhere else the mode does.
                const std::int32_t star = star_at(event.pos);
                if (star >= 0) {
                    return cancel_relocation(star);
                }
                set_mode(FleetsMode::orders);
            }
            return Transition::stay();
        case InputEvent::Type::key_down:
            return press(event);
    }
    return Transition::stay();
}

// Keys: Escape and Enter close, F5 relocation, letters for buttons, scrolling and the arrows.
Transition FleetsScreen::press(const InputEvent& event) {
    if (event.key == Key::escape || event.key == Key::enter) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen closes: key");
        return Transition::pop();
    }
    if (event.key == Key::function && event.number == 5) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: F5, alt {}", event.alt);
        if (event.alt) {
            return relocate_all(-1);
        }
        set_mode(state_.mode == FleetsMode::relocate_all ? FleetsMode::orders : FleetsMode::relocate_all);
        return Transition::stay();
    }
    if (event.key != Key::character) {
        return Transition::stay();
    }
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: key '{}'", event.character);
    switch (event.character) {
        case 's':
            return scrap();
        case 'a':
            return click({kFleetsAllAt.x, kFleetsAllAt.y + layout_.down()});
        case 'r':
            return click({kFleetsRelocateAt.x + layout_.middle(), kFleetsRelocateAt.y + layout_.down()});
        case 'l':
            return open_leaders();
        case 'u':
            toggle_filter(true);
            break;
        case 'c':
            toggle_filter(false);
            break;
        case '-':
            scroll(-1);
            break;
        case '+':
            scroll(1);
            break;
        case ',':
            next_fleet_by_arrow(-1);
            break;
        case '.':
            next_fleet_by_arrow(1);
            break;
        default:
            break;
    }
    return Transition::stay();
}

// The buttons react on release.
MarkFields FleetsScreen::mark_fields() const {
    // MarkFields::names: stars, then ships, then the fleets of the small map.
    constexpr std::int64_t kShips = std::int64_t{1} << 32;
    constexpr std::int64_t kFleets = std::int64_t{2} << 32;
    MarkFields out;
    const std::vector<std::size_t> listed = fleets_listed(view_, state_);
    if (own_fleet() && state_.mode != FleetsMode::relocate) {
        const auto& ships = view_.ships[static_cast<std::size_t>(state_.icon)];
        const auto first = static_cast<std::size_t>(state_.first_row * layout_.columns);
        for (std::int32_t cell = 0; cell < layout_.ships() && first + static_cast<std::size_t>(cell) < listed.size();
             ++cell) {
            const render::Point o = layout_.cell_at(cell);
            out.add(button(o, kFleetsCellSize + 1, kFleetsCellSize + 1),
                    kShips + ships[listed[first + static_cast<std::size_t>(cell)]].slot);
        }
        out.lines = layout_.grid_rows();
        const render::Point top = layout_.cell_at(0);
        const render::Point end = layout_.cell_at(layout_.ships() - 1);
        out.list = render::Rect{top.x, top.y, end.x - top.x + kFleetsCellSize + 1, end.y - top.y + kFleetsCellSize + 1};
    }
    const Buttons b(layout_);
    for (const HeldButton& held : held_buttons()) {  // those that can be pressed now
        if (const render::Rect& r = held.field; r == kPrevButton || r == kNextButton) {
            out.add_step(r);  // from fleet to fleet
        } else if (r != b.up && r != b.down) {
            out.add_button(r);
        }
    }
    if (state_.mode == FleetsMode::orders && std::ranges::find(state_.selected, true) == state_.selected.end()) {
        // No ship waits for a star: a press on a fleet shows it, also a foreign one (#2564). The shown one stays a
        // place, so that the mark stays with it.
        const std::vector<std::optional<render::Rect>> spots = icon_spots();
        for (std::size_t i = 0; i < spots.size(); ++i) {
            if (spots[i]) {
                out.add(*spots[i], kFleets + static_cast<std::int64_t>(i));
            }
        }
        return out;
    }
    std::vector<render::Rect> fields;
    for (std::size_t s = 0; s < view_.stars.size(); ++s) {
        fields.push_back(fleets_star_field(view_, s));
    }
    std::vector<render::Rect> icons;
    for (std::size_t i = 0; i < view_.icons.size(); ++i) {
        if (const render::Rect field = fleets_icon_field(view_, *art_, i); !field.empty()) {
            icons.push_back(field);
        }
    }
    std::vector<render::Rect> near_fields;  // only what overlaps a star's field counts: 254 stars took 7 ms without
    std::vector<render::Rect> near_icons;
    for (std::size_t s = 0; s < fields.size(); ++s) {
        const auto overlaps = [&field = fields[s]](const render::Rect& r) { return !intersect(field, r).empty(); };
        near_fields.clear();
        std::int32_t mine = 0;
        for (std::size_t k = 0; k < fields.size(); ++k) {
            if (overlaps(fields[k])) {
                mine = k == s ? static_cast<std::int32_t>(near_fields.size()) : mine;
                near_fields.push_back(fields[k]);
            }
        }
        near_icons.clear();
        std::ranges::copy_if(icons, std::back_inserter(near_icons), overlaps);
        // Where fields or a fleet's icon overlap the middle belongs to another: the nearest spot that is this star's.
        const render::Rect& f = fields[s];
        const render::Point middle{f.x + f.w / 2, f.y + f.h / 2};
        std::optional<render::Point> best;
        std::int32_t least = 1000;
        for (std::int32_t y = f.y; y < f.y + f.h; ++y) {
            for (std::int32_t x = f.x; x < f.x + f.w; ++x) {
                const std::int32_t far = std::max(std::abs(x - middle.x), std::abs(y - middle.y));
                if (const render::Point p{x, y};
                    far < least && kFleetsMapBox.contains(p) &&
                    star_field_at(near_fields, p, hooks_.original_fields) == mine &&
                    std::ranges::none_of(near_icons, [p](const render::Rect& r) { return r.contains(p); })) {
                    best = p;
                    least = far;
                }
            }
        }
        if (best) {
            out.add(least == 0 ? f : render::Rect{best->x - 2, best->y - 2, 5, 5}, static_cast<std::int64_t>(s));
        }
    }
    return out;
}

std::int32_t FleetsScreen::scroll_list(std::int32_t lines) {
    const std::int32_t before = state_.first_row;
    scroll(lines);
    return state_.first_row - before;
}

std::vector<HeldButton> FleetsScreen::held_buttons() const {
    // FleetsArt::pressed.
    enum Picture : std::uint8_t { up, prev, next, down, all, relocate, scrap_, support, combat, leaders, back };
    const Buttons b(layout_);
    std::vector<HeldButton> out;
    const auto add = [&](Picture picture, const render::Rect& at) {
        out.push_back(held_button(art_->pressed.at(picture), {at.x, at.y}));
    };
    add(back, b.back);
    // The dim buttons (draw_fleets) cannot be pressed.
    if (view_.officers) {
        add(leaders, b.leaders);
    }
    if (scrap_lit()) {
        add(scrap_, b.scrap);
    }
    if (all_lit()) {
        add(all, b.all);
    }
    if (state_.mode != FleetsMode::relocate_all) {
        out.push_back({.field = b.relocate});  // the original's RELOCATE never looks pressed (verified)
    }
    if (view_.own_ships > 0) {  // held, a filter shows what it would become
        out.push_back(held_button(art_->support[state_.support ? 0 : 1], {b.support.x, b.support.y}));
        out.push_back(held_button(art_->combat[state_.combat ? 0 : 1], {b.combat.x, b.combat.y}));
    }
    if (scrolls()) {
        add(up, b.up);
        add(down, b.down);
    }
    add(prev, kPrevButton);
    add(next, kNextButton);
    return out;
}

// ALL and SCRAP: only for ships of the player's own that the grid shows, SCRAP for marked ones.
bool FleetsScreen::all_lit() const {
    return own_fleet() && !fleets_listed(view_, state_).empty() && state_.mode == FleetsMode::orders;
}
bool FleetsScreen::scrap_lit() const {
    return own_fleet() && !fleets_listed(view_, state_).empty() && state_.mode != FleetsMode::relocate &&
           std::ranges::find(state_.selected, true) != state_.selected.end();
}

// More ships than the grid shows: only then the original has fields for its arrows.
bool FleetsScreen::scrolls() const {
    return layout_.rows_of(fleets_listed(view_, state_).size()) > layout_.grid_rows();
}

// A left click: buttons, a ship (mark), a star of the map (order), an icon (show it).
Transition FleetsScreen::click(render::Point at) {
    const Buttons buttons(layout_);
    if (buttons.back.contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen closes: RETURN");
        return Transition::pop();
    }
    if (buttons.leaders.contains(at)) {
        return open_leaders();
    }
    if (buttons.scrap.contains(at)) {
        return scrap();
    }
    if (buttons.all.contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: ALL: own fleet {}, mode {}", own_fleet(),
                           static_cast<int>(state_.mode));
        if (own_fleet() && state_.mode == FleetsMode::orders) {
            for (const std::size_t k : fleets_listed(view_, state_)) {
                state_.selected[k] = true;
            }
            plan_trip();
        }
        return Transition::stay();
    }
    if (buttons.relocate.contains(at)) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: RELOCATE in mode {}", static_cast<int>(state_.mode));
        if (state_.mode != FleetsMode::relocate_all) {
            set_mode(state_.mode == FleetsMode::relocate ? FleetsMode::orders : FleetsMode::relocate);
        }
        return Transition::stay();
    }
    if (buttons.support.contains(at) || buttons.combat.contains(at)) {
        toggle_filter(buttons.support.contains(at));
        return Transition::stay();
    }
    if (buttons.up.contains(at) || buttons.down.contains(at)) {
        scroll(buttons.up.contains(at) ? -1 : 1);
        return Transition::stay();
    }
    if (kPrevButton.contains(at) || kNextButton.contains(at)) {
        next_fleet_by_arrow(kPrevButton.contains(at) ? -1 : 1);
        return Transition::stay();
    }
    if (const std::int32_t k = own_fleet() && state_.mode != FleetsMode::relocate ? cell_at(at) : -1; k >= 0) {
        const auto ship = static_cast<std::size_t>(k);
        state_.selected[ship] = !state_.selected[ship];
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: ship slot {} marked {}",
                           view_.ships[static_cast<std::size_t>(state_.icon)][ship].slot,
                           static_cast<bool>(state_.selected[ship]));
        drag_ = state_.selected[ship];  // held, it gives the ships it crosses the same mark
        return Transition::stay();
    }
    if (const std::int32_t star = star_at(at); star >= 0) {
        return click_star(static_cast<std::size_t>(star));
    }
    if (const std::int32_t icon = icon_at(at); icon >= 0 && icon != state_.icon) {
        show_icon(icon);
    }
    return Transition::stay();
}

// A star clicked: a relocation step, or the move order for the marked ships.
Transition FleetsScreen::click_star(std::size_t star) {
    const FleetsTexts& t = art_->texts;
    const sim::PlanetsMapStar& mark = view_.stars[star];
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: star {} clicked in mode {}", star, static_cast<int>(state_.mode));
    if (state_.mode == FleetsMode::relocate) {
        return pick_relocation(static_cast<int>(star));
    }
    if (state_.mode == FleetsMode::relocate_all) {
        return relocate_all(static_cast<int>(star));
    }
    const std::vector<std::uint16_t> ships = selected_slots();
    // The original looks at the star before it looks at the ships (0x73980). In the Remake a click without a marked
    // ship does nothing at any star.
    if ((ships.empty() && !(hooks_.black_hole_first && mark.black_hole)) || !hooks_.plan || !hooks_.order) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: no order: {} ships marked", ships.size());
        return Transition::stay();
    }
    if (mark.black_hole) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: move refused: star {} is a black hole", star);
        return box(FleetsHooks::Box::warning, t.h_string(kHBlackHoleGoal));
    }
    const std::string_view name{mark.name};
    if (const auto plan = hooks_.plan(ships, star); plan && !plan->ok) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: move to star {} not possible: blocked {}, out of range {}, refused {}",
                           star, plan->blocked, plan->out_of_range, plan->refused);
        if (plan->blocked) {
            // The original names the goal in any case; the Remake does not tell a name the player does not know.
            // Its English "to" between the two is part of the program: in other languages the Remake says it without.
            const std::string blocked = t.h_string(kHLaneBlocked);
            const bool named = hooks_.names_unknown_star || view_.star_facts[star].known;
            return box(FleetsHooks::Box::warning, !named                 ? blocked
                                                  : hooks_.english_joint ? std::format("{} to {}", blocked, name)
                                                                         : std::format("{}: {}", name, blocked));
        }
        if (plan->out_of_range) {
            return box(FleetsHooks::Box::warning, view_.star_facts[star].explored ? t.format(kHOutOfRange, {name})
                                                                                  : t.h_string(kHUnknownOutOfRange));
        }
        return plan->refused ? box(FleetsHooks::Box::warning, t.h_string(kHFlux)) : Transition::stay();
    }
    const sim::CommandResult result = hooks_.order(sim::Command{
        .player = view_.viewer, .order = sim::MoveShips{.ships = ships, .star = static_cast<std::uint8_t>(star)}});
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: move of {} ships to star {}: ok {}: {}", ships.size(), star, result.ok(),
                       result.message);
    if (!result.ok()) {
        if (result.refusal == sim::CommandRefusal::unsupported) {
            return Transition::stay();  // no order was possible at all, which the program tells itself
        }
        // Ships on their way take no new orders.
        const sim::FleetsShip* ship = ship_of(view_.ships[static_cast<std::size_t>(state_.icon)], ships.front());
        return box(FleetsHooks::Box::notice,
                   t.format(kHNoOrders, {ship != nullptr ? std::string_view{ship->name} : std::string_view{}}));
    }
    after_ = After::move;
    return Transition::stay();
}

// The comfort keys that mark several ships at once (fleet_marks).
bool FleetsScreen::mark(FleetMark what) {
    if (!own_fleet() || state_.mode != FleetsMode::orders) {
        return false;
    }
    std::vector<bool> listed(ships_in(view_, state_), false);
    for (const std::size_t k : fleets_listed(view_, state_)) {
        listed[k] = true;
    }
    auto marks = fleet_marks(view_.ships[static_cast<std::size_t>(state_.icon)], what, state_.selected,
                             pointed_ >= 0 ? std::optional{static_cast<std::size_t>(pointed_)} : std::nullopt, listed);
    if (!marks) {
        return false;
    }
    state_.selected = std::move(*marks);
    plan_trip();
    OPENMOO2_LOG_TRACE("ui", "fleets screen: ships marked by key: {}", static_cast<int>(what));
    return true;
}

// Sends the marked ships as a click on the star would.
Transition FleetsScreen::send_to(std::size_t star) {
    return state_.mode == FleetsMode::orders && star < view_.stars.size() ? click_star(star) : Transition::stay();
}

// Changes between orders, relocation and relocation of all.
void FleetsScreen::set_mode(FleetsMode mode) {
    state_.mode = mode;
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: mode {}", static_cast<int>(mode));
    state_.relocate_from = -1;
}

// The two clicks of a relocation; a refused star leaves the first one as it is.
Transition FleetsScreen::pick_relocation(int star) {
    if (!hooks_.relocation_start || !hooks_.relocation_goal) {
        return Transition::stay();
    }
    const FleetsTexts& t = art_->texts;
    const std::string_view name{view_.stars[static_cast<std::size_t>(star)].name};
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: relocation: star {} picked, first star {}", star, state_.relocate_from);
    const auto refuse = [&](std::string text) { return box(FleetsHooks::Box::warning, std::move(text)); };
    if (state_.relocate_from < 0) {
        switch (hooks_.relocation_start(star)) {
            case sim::RelocationIssue::none:
                state_.relocate_from = star;
                break;
            case sim::RelocationIssue::black_hole:
                return refuse(t.h_string(kHRelocateFromHole));
            case sim::RelocationIssue::unexplored:
                return refuse(t.h_string(kHRelocateFromUnknown));
            case sim::RelocationIssue::no_colony:
                return refuse(t.format(kHNoColony, {name}));
            case sim::RelocationIssue::monster:
            case sim::RelocationIssue::lane_blocked:
                break;  // the original says nothing about a guarded star
        }
        return Transition::stay();
    }
    const int from = state_.relocate_from;
    std::string monster;
    const sim::RelocationIssue issue = hooks_.relocation_goal(from, star, monster);
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: relocation {} to {}: issue {}, guarded {}", from, star,
                       static_cast<int>(issue), !monster.empty());
    if (issue == sim::RelocationIssue::black_hole) {
        return refuse(t.h_string(kHRelocateToHole));
    }
    if (issue == sim::RelocationIssue::unexplored) {
        return refuse(t.h_string(kHRelocateToUnknown));
    }
    const bool lane_blocked = issue == sim::RelocationIssue::lane_blocked;
    if (!monster.empty() && hooks_.ask) {
        // The text has a third place the original leaves unfilled (it prints whatever is there).
        return hooks_.ask(t.format(kHGuarded, {name, std::string_view{monster}}),
                          [this, from, star, lane_blocked](bool yes) {
                              return yes ? finish_relocation(from, star, lane_blocked) : Transition::stay();
                          });
    }
    return finish_relocation(from, star, lane_blocked);
}

// The last step of a relocation: a blocked lane, the same star twice (ends it) or the order.
Transition FleetsScreen::finish_relocation(int from, int to, bool lane_blocked) {
    if (lane_blocked) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: relocation {} to {} refused: the lane is blocked", from, to);
        const std::string_view start{view_.stars[static_cast<std::size_t>(from)].name};
        const std::string_view goal{view_.stars[static_cast<std::size_t>(to)].name};
        return box(FleetsHooks::Box::warning, art_->texts.format(kHRelocationLane, {start, goal}));
    }
    if (from == to) {
        return cancel_relocation(from);
    }
    (void)order_relocation(from, to);  // nothing is said either way
    return Transition::stay();
}

// Sends the relocation; -1 means all stars (`from`) or none (`to`).
bool FleetsScreen::order_relocation(int from, int to) {
    state_.relocate_from = -1;
    if (!hooks_.order) {
        return true;
    }
    const sim::CommandResult result = hooks_.order(sim::Command{
        .player = view_.viewer,
        .order = sim::RelocateShips{.from = static_cast<std::int16_t>(from), .to = static_cast<std::int16_t>(to)}});
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: relocation {} to {}: ok {}", from, to, result.ok());
    return result.ok();
}

// Ends one star's relocation and says so.
Transition FleetsScreen::cancel_relocation(int star) {
    const auto index = static_cast<std::size_t>(star);
    // Classic orders it in any case, as the original does.
    if (!hooks_.names_unknown_star && (index >= view_.star_facts.size() || view_.star_facts[index].relocate_to < 0)) {
        state_.relocate_from = -1;  // the first star is given back
        return Transition::stay();
    }
    if (!order_relocation(star, -1)) {
        return Transition::stay();  // the program says why
    }
    const std::string_view name = hooks_.names_unknown_star || view_.star_facts[index].known
                                      ? std::string_view{view_.stars[index].name}
                                      : std::string_view{};
    return box(FleetsHooks::Box::warning, art_->texts.format(kHRelocationEnded, {name}));
}

// Every relocation of the empire at once: a new destination, or -1 for none.
Transition FleetsScreen::relocate_all(int star) {
    const FleetsTexts& t = art_->texts;
    if (star >= 0 && hooks_.fix_relocate_all && hooks_.relocation_goal) {
        std::string monster;
        const sim::RelocationIssue issue = hooks_.relocation_goal(-1, star, monster);
        if (issue == sim::RelocationIssue::unexplored || issue == sim::RelocationIssue::black_hole) {
            OPENMOO2_LOG_DEBUG("ui", "fleets screen: relocation of all to {} refused: issue {}", star,
                               static_cast<int>(issue));
            return box(FleetsHooks::Box::warning,
                       t.h_string(issue == sim::RelocationIssue::unexplored ? kHRelocateToUnknown : kHRelocateToHole));
        }
    }
    set_mode(FleetsMode::orders);
    if (!order_relocation(-1, star)) {
        return Transition::stay();
    }
    if (star < 0) {
        return box(FleetsHooks::Box::notice, t.h_string(kHAllCancelled));
    }
    const std::string_view name{view_.stars[static_cast<std::size_t>(star)].name};
    return box(FleetsHooks::Box::notice, t.format(kHAllRelocated, {name}));
}

// LEADERS: the officers screen, or why there is none.
Transition FleetsScreen::open_leaders() {
    if (!view_.officers) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: leaders refused: no officers");
        return box(FleetsHooks::Box::notice, art_->texts.h_string(kHNoOfficers));
    }
    return hooks_.leaders ? hooks_.leaders() : Transition::stay();
}

// SCRAP: the questions the original asks one after the other, each NO ends it (docs/re/fleets-screen.md "Scrapping").
Transition FleetsScreen::scrap() {
    const std::vector<std::uint16_t> ships = selected_slots();
    if (ships.empty() || state_.mode == FleetsMode::relocate || !hooks_.scrap_facts || !hooks_.ask) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: scrap refused: {} ships marked, mode {}", ships.size(),
                           static_cast<int>(state_.mode));
        return Transition::stay();
    }
    const FleetsTexts& t = art_->texts;
    const sim::ScrapFacts facts = hooks_.scrap_facts(ships);
    const bool one = ships.size() == 1;
    std::vector<std::string> questions;
    if (!facts.at_own_colony) {
        const std::string race =
            view_.viewer < view_.race_names.size() ? view_.race_names[view_.viewer] : std::string{};
        const std::size_t vowel = starts_with_vowel(race) ? 1 : 0;
        questions.push_back(t.format((one ? kHValueLost : kHValueLostMany) + vowel, {std::string_view{race}}));
    }
    const auto& fleet = view_.ships[static_cast<std::size_t>(state_.icon)];
    for (const auto slot : facts.officers_on) {
        const sim::FleetsShip* ship = ship_of(fleet, static_cast<std::uint16_t>(slot));
        if (ship != nullptr && ship->details) {
            const std::string officer = fleets_officer_name(t, *ship->details);
            // Spanish and Italian: rank, name and then the ship; the original gives them the ship and the officer, and
            // reads the third text from anywhere: here it is empty (#1613).
            if (hooks_.fix_values_in_sentences && game_format_places(t.h_string(kHOfficerLeaves), 's') == 3) {
                const std::string_view all{officer};
                const std::size_t blank = std::min(all.find(' '), all.size() - 1);
                questions.push_back(t.format(
                    kHOfficerLeaves, {all.substr(0, blank), all.substr(blank + 1), std::string_view{ship->name}}));
                continue;
            }
            questions.push_back(t.format(kHOfficerLeaves, {std::string_view{ship->name}, std::string_view{officer}}));
        }
    }
    if (facts.at_own_colony && facts.value > 0) {
        questions.push_back(t.format(one ? kHScrapValue : kHScrapValueMany, {static_cast<std::int32_t>(facts.value)}));
    }
    return ask_next(questions, 0, ships);
}

// Asks question `k`, then the next; after the last one the ships are scrapped.
Transition FleetsScreen::ask_next(const std::vector<std::string>& questions, std::size_t k,
                                  const std::vector<std::uint16_t>& ships) {
    if (k >= questions.size()) {
        return do_scrap(ships);
    }
    return hooks_.ask(questions[k], [this, questions, k, ships](bool yes) {
        OPENMOO2_LOG_DEBUG("ui", "fleets screen: scrap question {} answered {}", k, yes);
        return yes ? ask_next(questions, k + 1, ships)
                   : box(FleetsHooks::Box::warning, art_->texts.h_string(kHScrapAborted));
    });
}

// Sends the scrap order and reports what was learned from the ships.
Transition FleetsScreen::do_scrap(const std::vector<std::uint16_t>& ships) {
    if (!hooks_.order) {
        return Transition::stay();
    }
    const sim::CommandResult result =
        hooks_.order(sim::Command{.player = view_.viewer, .order = sim::ScrapShips{.ships = ships}});
    OPENMOO2_LOG_DEBUG("ui", "fleets screen: scrap of {} ships: ok {}: {}", ships.size(), result.ok(), result.message);
    if (!result.ok()) {
        return Transition::stay();
    }
    after_ = After::scrap;
    const FleetsTexts& t = art_->texts;
    const auto& fleet = view_.ships[static_cast<std::size_t>(state_.icon)];
    std::vector<ScrapReport> reports;
    std::uint16_t last = 0;
    const auto& drawn = result.technologies;
    for (auto it = drawn.begin(); it != drawn.end(); ++it) {
        const sim::CommandResult::Learned& learned = *it;
        // An empty part of the ship and a second mention are only told by the original.
        if (hooks_.fix_scrap_message && (learned.app == 0 || std::find(drawn.begin(), it, learned) != it)) {
            continue;
        }
        if (reports.empty() || learned.ship != last) {
            last = learned.ship;
            const sim::FleetsShip* ship = ship_of(fleet, learned.ship);
            const std::string name = ship != nullptr ? ship->name : std::string{};
            reports.push_back({.title = name, .text = t.format(kHLearned, {std::string_view{name}})});
        }
        // Each in a line of its own, indented, behind the font's bullet.
        if (learned.app != 0) {
            reports.back().text += std::format(
                " \x1A"
                "0^ {}\n",
                t.tech_name(kFirstAppName + static_cast<std::size_t>(learned.app)));
        }
    }
    return reports.empty() || !hooks_.reports ? Transition::stay() : hooks_.reports(std::move(reports));
}

// The pointer shows which star of a relocation is picked next, or that a place takes no click.
int FleetsScreen::pointer_cursor(render::Point at) const noexcept {
    if (state_.mode == FleetsMode::orders) {
        return kPointerNormal;
    }
    const render::Rect relocate{447 + layout_.middle(), 383 + layout_.down(), 71, 23};
    const render::Rect bottom_row{345, 428 + layout_.down(), 281 + layout_.extra(), 31};
    const bool from = state_.mode == FleetsMode::relocate && state_.relocate_from < 0;
    if (kFleetsMapBox.contains(at)) {
        return state_.mode == FleetsMode::relocate_all ? kPointerRelocateAll : from ? kPointerFrom : kPointerTo;
    }
    if (relocate.contains(at)) {
        return from ? kPointerFrom : kPointerNormal;
    }
    return bottom_row.contains(at) ? kPointerNormal : kPointerNo;
}

// A key sounds while its button can be pressed: SCRAP with a marked ship, LEADERS with an officer. The arrows have a
// field only when the fleet has more rows than the grid.
ClickSound FleetsScreen::key_sound(const InputEvent& event) const {
    const Buttons b(layout_);
    const char key = field_key(event);
    const render::Rect* field = nullptr;
    switch (key) {
        case 'a':
            field = &b.all;
            break;
        case 's':
            field = &b.scrap;
            break;
        case 'l':
            field = &b.leaders;
            break;
        case 'r':
            field = &b.relocate;
            break;
        case 'u':
            field = &b.support;
            break;
        case 'c':
            field = &b.combat;
            break;
        case '+':
        case '-':
            if (layout_.rows_of(fleets_listed(view_, state_).size()) <= layout_.grid_rows()) {
                return ClickSound::none;
            }
            break;
        default:
            break;
    }
    if (field != nullptr) {
        const std::vector<HeldButton> held = held_buttons();
        const render::Point middle{field->x + field->w / 2, field->y + field->h / 2};
        if (std::ranges::none_of(held, [middle](const HeldButton& h) { return h.field.contains(middle); })) {
            return ClickSound::none;
        }
    }
    return Screen::key_sound(event);
}

// The sounds of the original's fields (docs/re/game-audio.md "The fields of the main screens and their sounds", #1422):
// RELOCATE, the two filters, ships, stars and fleets are fields; empty places are silent.
ClickSound FleetsScreen::click_sound(render::Point at) const {
    const Buttons b(layout_);
    // ALL without ships of the player, SCRAP without a marked one and the arrows of a short grid are no fields there.
    for (const auto& [r, field] : {std::pair{b.all, all_lit()}, std::pair{b.scrap, scrap_lit()},
                                   std::pair{b.up, scrolls()}, std::pair{b.down, scrolls()}}) {
        if (r.contains(at)) {
            return field ? ClickSound::button : ClickSound::none;
        }
    }
    for (const render::Rect& r : {b.leaders, b.back, kPrevButton, kNextButton}) {
        if (r.contains(at)) {
            return ClickSound::button;
        }
    }
    const bool field = b.relocate.contains(at) || b.support.contains(at) || b.combat.contains(at) ||
                       (own_fleet() && cell_at(at) >= 0) || star_at(at) >= 0 || icon_at(at) >= 0;
    return field ? ClickSound::field : ClickSound::none;
}

// Takes changes, then draws; larger canvases use a picture made for them.
void FleetsScreen::draw(Surface& surface) {
    if (after_ != After::scrap) {  // the reports of a scrapping show over the old list
        refresh();
    }
    const render::Size size{layout_.width, layout_.height};
    const bool wide = !layout_.original_size() && surface.pixels().size() == size && art_->background;
    if (wide && wide_background_.size() != size) {
        wide_background_ = make_wide_fleets_picture(*art_->background, layout_);
    }
    draw_fleets(surface, *art_, view_, state_, layout_, wide ? &wide_background_ : nullptr);
    if (overlays_ != nullptr && overlays_->fleet_figures && art_->texts.fonts) {
        draw_fleet_figures(surface, *art_->texts.fonts, view_, state_, language_, layout_);
    }
}

// The fleet figures overlay and its language.
void FleetsScreen::set_overlays(const OverlaySettings* settings, Language language) {
    overlays_ = settings;
    language_ = language;
}

}  // namespace openmoo2::ui
