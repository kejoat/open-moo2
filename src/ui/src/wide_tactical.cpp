// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_tactical.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::ui {
namespace {

using Kind = sim::TacticalEvent::Kind;
namespace sf = sim::sf;
namespace mf = sim::mf;

// How far a layer (space, stars, small stars) goes for a cell when the view jumps, and for a step of scrolling however
// long: as the battle moves its own (sim::TacticalBattle::snap_view, scroll_view).
constexpr std::array<std::int32_t, kTacticalLayerCount> kJump{20, 80, 160};
constexpr std::array<std::int32_t, kTacticalLayerCount> kScroll{10, 40, 80};
// Columns and rows: cells of the battle's own view, pixels of the layers' pictures, cells a ship is kept off the edge.
constexpr std::array<std::int32_t, 2> kBattleView{kTacticalViewCells, kTacticalViewRows};
constexpr std::array<std::int32_t, 2> kLayerSize{kScreenSize.w, kScreenSize.h};
constexpr std::array<std::int32_t, 2> kMargin{8, 4};

// Into 0 .. size of the layer's picture - 1.
std::int32_t wrapped(std::int32_t v, std::size_t axis) {
    const std::int32_t size = kLayerSize.at(axis);
    const std::int32_t r = v % size;
    return r < 0 ? r + size : r;
}

// Corner of the battle's own view.
std::int32_t battle_view(const sim::TacticalState& state, std::size_t axis) {
    return axis == 0 ? state.view_x : state.view_y;
}

}  // namespace

bool battle_shows_more(render::Size canvas) noexcept {
    return canvas.w / kTacticalCell < sim::kTacticalGridW ||
           kTacticalViewRows + (canvas.h - kScreenSize.h) / kTacticalCell < sim::kTacticalGridH;
}

// A new size of the canvas keeps the middle of the view. A direction that has no more cells than the battle's view
// follows that one and begins anew when it has more again.
void TacticalCamera::set_size(render::Size canvas) {
    const std::array<std::int32_t, 2> before{cells(), rows()};
    size_ = {std::max(canvas.w, kScreenSize.w), std::max(canvas.h, kScreenSize.h)};
    for (std::size_t k = 0; k < axes_.size(); ++k) {
        if (!own(k)) {
            axes_.at(k).at.reset();
        } else if (axes_.at(k).at) {
            jump(k, *axes_.at(k).at + (before.at(k) - whole(k)) / 2);
        }
    }
}

// The first cell in a direction.
std::int32_t TacticalCamera::first(std::size_t axis, const sim::TacticalState& state) const noexcept {
    const std::optional<std::int32_t>& at = axes_[axis].at;
    return own(axis) && at ? *at : battle_view(state, axis);
}

std::int32_t TacticalCamera::kept(std::size_t axis, std::int32_t at) const noexcept {
    return last(axis) < 0 ? last(axis) / 2 : std::clamp(at, 0, last(axis));
}

// Every direction of its own has a place.
bool TacticalCamera::started() const noexcept {
    return (!wide() || axes_[0].at) && (!tall() || axes_[1].at);
}

void TacticalCamera::place(TacticalSetup& setup, const sim::TacticalState& state) const {
    if (!started()) {  // the battle has not begun
        TacticalCamera begun = *this;
        begun.start(state);
        begun.place(setup, state);
        return;
    }
    setup.view_x = left(state);
    setup.view_y = top(state);
    setup.shift = {(state.view_x - setup.view_x) * kTacticalCell, (state.view_y - setup.view_y) * kTacticalCell};
    setup.canvas = size_;
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        for (std::size_t k = 0; own(axis) && k < kJump.size(); ++k) {
            setup.layers.at(2 * k + axis) = axes_.at(axis).layers.at(k);
        }
    }
}

void TacticalCamera::place(TacticalSetup& setup) const {
    const std::array<std::int32_t*, 2> view{&setup.view_x, &setup.view_y};
    for (std::size_t axis = 0; axis < view.size(); ++axis) {
        std::int32_t& at = *view.at(axis);
        const std::int32_t to = kept(axis, at - (whole(axis) - kBattleView.at(axis)) / 2);
        for (std::size_t k = 0; k < kJump.size(); ++k) {
            std::int32_t& layer = setup.layers.at(2 * k + axis);
            layer = wrapped(layer + (to - at) * kJump.at(k), axis);
        }
        at = to;
    }
}

// The middle of the view stays, as in set_size(); a direction the canvas has no more cells in than the battle's own
// view shows that one.
void TacticalCamera::fit(TacticalSetup& setup, const sim::TacticalState& state, render::Size canvas) {
    TacticalCamera from;
    from.set_size(setup.canvas);
    TacticalCamera to;
    to.set_size(canvas);
    if (setup.canvas.w <= 0 || setup.canvas.h <= 0 || from.size_ == to.size_) {
        return;
    }
    const std::array<std::int32_t, 2> old{setup.view_x, setup.view_y};
    std::array<std::int32_t, 2> now{};
    for (std::size_t axis = 0; axis < now.size(); ++axis) {
        now.at(axis) = to.own(axis) ? to.kept(axis, old.at(axis) + (from.whole(axis) - to.whole(axis)) / 2)
                                    : battle_view(state, axis);
        for (std::size_t k = 0; k < kJump.size(); ++k) {
            std::int32_t& layer = setup.layers.at(2 * k + axis);
            layer = wrapped(layer + (now.at(axis) - old.at(axis)) * kJump.at(k), axis);
        }
    }
    setup.view_x = now[0];
    setup.view_y = now[1];
    setup.shift = {(state.view_x - now[0]) * kTacticalCell, (state.view_y - now[1]) * kTacticalCell};
    setup.canvas = to.size_;
    // What the set-up has in cells and pixels of the canvas goes along; the pointer is somewhere else now.
    const render::Point by{(old[0] - now[0]) * kTacticalCell, (old[1] - now[1]) * kTacticalCell};
    setup.hover_x = setup.hover_y = -1;
    if (setup.arcs_at) {
        setup.arcs_at = render::Point{setup.arcs_at->x + by.x, setup.arcs_at->y + by.y};
    }
    if (!setup.legal_boxes.empty()) {
        setup.legal_boxes = tactical_legal_boxes(state, {now[0], now[1]}, to.size_);
    }
}

// Cell and size of a ship; ship 0 is the planet.
TacticalCamera::Span TacticalCamera::ship_at(const sim::TacticalState& state, int ship) {
    const render::Rect cells = battle_ship_cells(state, ship);
    return {cells.x, cells.y, cells.w};
}

// What is shot at: a ship, or the cell of a stack.
TacticalCamera::Span TacticalCamera::target_of(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    if (!event.at_stack) {
        return ship_at(state, event.target);
    }
    const sim::RecordTable& K = state.combat.stacks;
    if (event.target < 0 || event.target >= K.count()) {
        return {.size = 0};
    }
    return {K.i16(event.target, mf::x) / kTacticalCell, K.i16(event.target, mf::y) / kTacticalCell, 1};
}

// A part of it is on the screen.
bool TacticalCamera::sees(const Span& span, const sim::TacticalState& state) const {
    const std::array<std::int32_t, 2> pixels{size_.w, map_height()};
    bool in = span.size > 0;
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        const std::int32_t from = first(axis, state);
        const std::int32_t to = from + (pixels.at(axis) + kTacticalCell - 1) / kTacticalCell;
        in = in && span.at(axis) < to && span.at(axis) + span.size > from;
    }
    return in;
}

// A direction goes to a cell, its background with it.
void TacticalCamera::jump(std::size_t axis, std::int32_t to) {
    Axis& a = axes_.at(axis);
    to = kept(axis, to);
    for (std::size_t k = 0; k < kJump.size(); ++k) {
        a.layers.at(k) = wrapped(a.layers.at(k) + (to - a.at.value_or(to)) * kJump.at(k), axis);
    }
    a.at = to;
}

// Whether a ship is well in sight with the first cell `at`; where the battle's own view is shown a part is enough.
bool TacticalCamera::in_sight(const Span& span, std::size_t axis, std::int32_t at,
                              const sim::TacticalState& state) const {
    const std::int32_t from = span.at(axis);
    if (!own(axis)) {
        const std::int32_t view = battle_view(state, axis);
        return from < view + kBattleView.at(axis) && from + span.size > view;
    }
    return from > at && from + span.size < at + whole(axis);  // the pictures are larger than the cells
}

// Goes to `span`: it stands well inside, and from there as many ships as possible are in sight, so that a battle that
// fits on the screen needs no more jumps. Of equal places the one with `span` nearest to the middle.
void TacticalCamera::aim(const Span& span, const sim::TacticalState& state, Moves moves) {
    std::array<std::int32_t, 2> middle{}, from{}, to{}, best{};
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        const std::int32_t size = whole(axis), at = span.at(axis);
        middle.at(axis) = moves.at(axis) ? at + span.size / 2 - size / 2 : first(axis, state);
        from.at(axis) = moves.at(axis) ? kept(axis, at + span.size + kMargin.at(axis) - size) : middle.at(axis);
        to.at(axis) = moves.at(axis) ? kept(axis, at - kMargin.at(axis)) : middle.at(axis);
    }
    std::vector<Span> ships;
    for (int i = 0; i < state.combat.count; ++i) {
        if (const Span s = ship_at(state, i); s.size > 0 && state.combat.ships.u8(i, sf::removed) == 0) {
            ships.push_back(s);
        }
    }
    int most = -1, nearest = 0;
    for (std::int32_t x = from[0]; x <= to[0]; ++x) {
        for (std::int32_t y = from[1]; y <= to[1]; ++y) {
            const auto seen = static_cast<int>(std::ranges::count_if(
                ships, [&](const Span& s) { return in_sight(s, 0, x, state) && in_sight(s, 1, y, state); }));
            const int away = std::abs(x - middle[0]) + std::abs(y - middle[1]);
            if (seen > most || (seen == most && away < nearest)) {
                most = seen;
                nearest = away;
                best = {x, y};
            }
        }
    }
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        if (moves.at(axis)) {
            jump(axis, best.at(axis));
        }
    }
    OPENMOO2_LOG_DEBUG("ui", "tactical camera: to column {}, row {}, {} ships in sight", best[0], best[1], most);
}

// What the battle's own view has in its middle.
TacticalCamera::Span TacticalCamera::aimed_at(const sim::TacticalState& state) {
    return {state.view_x + kTacticalViewCells / 2, state.view_y + kTacticalViewRows / 2, 1};
}

// The first larger view: the ship to move when the battle shows it, else what the battle looks at.
void TacticalCamera::start(const sim::TacticalState& state) {
    if (started()) {
        return;
    }
    const std::array<std::array<int, kTacticalLayerCount>, 2> layers{{
        {state.layer[4], state.layer[2], state.layer[0]},
        {state.layer[5], state.layer[3], state.layer[1]},
    }};
    const Span ship = ship_at(state, state.current);
    bool in_view = ship.size > 0;
    Moves moves{};
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        if (!own(axis)) {
            continue;
        }
        const std::int32_t view = battle_view(state, axis);
        in_view = in_view && ship.at(axis) >= view && ship.at(axis) < view + kBattleView.at(axis);
        if (!axes_.at(axis).at) {
            axes_.at(axis) = {view, layers.at(axis)};  // the layers as the battle has them there
            moves.at(axis) = true;
        }
    }
    aim(in_view ? ship : aimed_at(state), state, moves);
}

// The battle brings what it shows into its own view. So when it is not on the screen, the screen goes there; what is
// outside of both the original does not show either.
void TacticalCamera::show(const Span& span, const sim::TacticalState& state) {
    start(state);
    if (span.size <= 0) {
        return;
    }
    Moves moves{};
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        if (!own(axis)) {
            continue;
        }
        const std::int32_t from = span.at(axis), view = battle_view(state, axis), at = first(axis, state);
        if (from >= view + kBattleView.at(axis) || from + span.size <= view) {
            return;
        }
        moves.at(axis) = from < at || from + span.size > at + whole(axis);
    }
    if (moves[0] || moves[1]) {
        aim(span, state, moves);
    }
}

// Brings what the event shows onto the screen.
void TacticalCamera::follow(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    if (!larger() || event.kind == Kind::panel) {
        return;
    }
    start(state);
    switch (event.kind) {
        case Kind::volley:
        case Kind::bombs:
        case Kind::device:
            show(target_of(event, state), state);
            break;
        case Kind::view:  // for a target, else for the ship itself
            show(event.target >= 0 ? target_of(event, state) : ship_at(state, event.ship), state);
            break;
        case Kind::fighter_attack:  // `target` is the stack of fighters
            show(event.at_stack ? Span{event.x2 / kTacticalCell, event.y2 / kTacticalCell, 1}
                                : ship_at(state, event.ship),
                 state);
            break;
        case Kind::break_up:
        case Kind::blast: {  // a ship in flight is not at its cell
            Span s = ship_at(state, event.ship);
            s.x = event.x / kTacticalCell;
            s.y = event.y / kTacticalCell;
            show(s, state);
            break;
        }
        case Kind::turn_step:
            if (event.ship != state.current) {
                break;  // ships without a drive turn at the start of a round, wherever they are
            }
            [[fallthrough]];
        case Kind::flight_begin:
        case Kind::teleport:
        case Kind::leave:
        case Kind::turn_begin:
        case Kind::launch:
        case Kind::stack_field:
        case Kind::stack_hit:
        case Kind::web_hit:
            show(ship_at(state, event.ship), state);
            break;
        case Kind::flight_step:
        case Kind::flight_end:
        case Kind::fire_begin:
        case Kind::stacks_begin:
        case Kind::stacks_step:
        case Kind::blast_step:
        case Kind::blast_harm:
        case Kind::raid_begin:
        case Kind::raid:
        case Kind::boarding:  // a box over the screen as it is
        case Kind::control:
        case Kind::panel:
        case Kind::drawn:
        case Kind::cloak:
            break;
    }
}

// Places of the flying stacks.
std::vector<render::Point> TacticalCamera::stack_places(const sim::TacticalState& state) {
    const sim::RecordTable& K = state.combat.stacks;
    std::vector<render::Point> out;
    for (int m = 0; m < std::min(sim::kTacticalStacks, K.count()); ++m) {
        constexpr render::Point kNone{-1, -1};
        out.push_back(K.i16(m, mf::weapon) > 0 ? render::Point{K.i16(m, mf::x), K.i16(m, mf::y)} : kNone);
    }
    return out;
}

// The event's visibility by the larger view, not the battle's own one.
sim::TacticalEvent TacticalCamera::shown(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    sim::TacticalEvent out = event;
    if (!larger()) {
        return out;
    }
    if (event.kind == Kind::turn_step || event.kind == Kind::cloak) {
        out.visible = sees(ship_at(state, event.ship), state);
    } else if (event.kind == Kind::stacks_begin || event.kind == Kind::launch || event.kind == Kind::stacks_step) {
        std::vector<render::Point> now = stack_places(state);
        for (std::size_t m = 0; event.kind == Kind::stacks_step && m < now.size() && !out.visible; ++m) {
            const bool moved = now[m].x >= 0 && (m >= stacks_.size() || now[m] != stacks_[m]);
            out.visible = moved && sees({now[m].x / kTacticalCell, now[m].y / kTacticalCell, 1}, state);
        }
        stacks_ = std::move(now);
    }
    return out;
}

// What the battle looked at and whose move it was.
void TacticalCamera::remember(const sim::TacticalState& state) {
    const Span ship = ship_at(state, state.current);
    settled_ = {{state.view_x, state.view_y}, {state.current, ship.x, ship.y}};
}

sim::TacticalCameraMemory TacticalCamera::memory() const {
    if (!larger() || !started()) {
        return {};
    }
    const Axis& x = axes_[0];
    const Axis& y = axes_[1];
    sim::TacticalCameraMemory out{size_.w,         x.at.value_or(0), x.layers[0],      x.layers[1],     x.layers[2],
                                  settled_.view.x, settled_.ship[0], settled_.ship[1], settled_.ship[2]};
    if (tall()) {
        const std::array<int, 6> rows{size_.h, *y.at, y.layers[0], y.layers[1], y.layers[2], settled_.view.y};
        std::ranges::copy(rows, out.begin() + sim::kTacticalCameraColumns);
    }
    return out;
}

void TacticalCamera::restore(const sim::TacticalCameraMemory& memory) {
    constexpr std::size_t kRows = sim::kTacticalCameraColumns;
    const int height = memory[kRows] == 0 ? kScreenSize.h : memory[kRows];
    if (!larger() || memory[0] != size_.w || height != size_.h) {
        return;
    }
    const std::array<std::size_t, 2> places{1, kRows + 1};
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        if (!own(axis)) {
            continue;
        }
        const std::size_t from = places.at(axis);
        axes_.at(axis).at = kept(axis, memory.at(from));
        for (std::size_t k = 0; k < kJump.size(); ++k) {
            axes_.at(axis).layers.at(k) = wrapped(memory.at(from + 1 + k), axis);
        }
    }
    settled_ = {{memory[5], memory[kRows + 5]}, {memory[6], memory[7], memory[8]}};
}

// Follows a jump of the battle's view or a change of the ship to move.
void TacticalCamera::settle(const sim::TacticalState& state) {
    if (!larger()) {
        return;
    }
    start(state);
    const Settled before = settled_;
    remember(state);
    if ((wide() && before.view.x != settled_.view.x) || (tall() && before.view.y != settled_.view.y)) {
        show(aimed_at(state), state);  // the battle's view has jumped: what it went to is in its middle
    }
    if (before.ship != settled_.ship) {
        show(ship_at(state, state.current), state);
    }
}

bool TacticalCamera::clearly_shows_current(const sim::TacticalState& state) const {
    const Span ship = ship_at(state, state.current);
    // Whole cells above the panel: the lowest row of the view lies partly behind it.
    const std::array<std::int32_t, 2> seen{cells(), map_height() / kTacticalCell};
    const std::array<std::int32_t, 2> field{sim::kTacticalGridW, sim::kTacticalGridH};
    bool clear = true;
    for (std::size_t axis = 0; ship.size > 0 && axis < seen.size(); ++axis) {
        const std::int32_t at = first(axis, state), from = ship.at(axis), to = from + ship.size;
        const bool begins = at <= 0, ends = at + whole(axis) >= field.at(axis);  // no further that way
        clear = clear && (begins || from > at) && (ends || to < at + seen.at(axis));
    }
    return clear;
}

// Scrolls by cells; returns how far the battle's own view has to follow.
render::Point TacticalCamera::scroll(render::Point by, const sim::TacticalState& state) {
    start(state);
    std::array<std::int32_t, 2> along{by.x, by.y};
    for (std::size_t axis = 0; axis < axes_.size(); ++axis) {
        if (!own(axis)) {
            continue;
        }
        Axis& a = axes_.at(axis);
        const std::int32_t from = *a.at, view = battle_view(state, axis);
        const std::int32_t to = kept(axis, from + along.at(axis));
        const std::int32_t way = (to > from ? 1 : 0) - (to < from ? 1 : 0);
        for (std::size_t k = 0; k < kScroll.size(); ++k) {
            a.layers.at(k) = wrapped(a.layers.at(k) - way * kScroll.at(k), axis);
        }
        a.at = to;
        // An order scrolls by three cells at most; one that asks for more is refused as a whole, the other
        // direction with it (#1154). A view that a shot has taken farther away comes back in several steps.
        constexpr std::int32_t kMost = 3;
        along.at(axis) =
            std::clamp(std::clamp(view, to, to + whole(axis) - kBattleView.at(axis)) - view, -kMost, kMost);
    }
    OPENMOO2_LOG_TRACE("ui", "tactical camera: scroll of {},{} cells to {},{}", by.x, by.y, left(state), top(state));
    return {along[0], along[1]};
}

// A click on the radar: that cell goes to the middle.
void TacticalCamera::look(render::Point cell, const sim::TacticalState& state) {
    if (!larger()) {
        return;
    }
    start(state);
    if (wide()) {
        jump(0, cell.x - cells() / 2);
    }
    if (tall()) {
        jump(1, cell.y - rows() / 2);
    }
    remember(state);
}

// ---- the panel ---------------------------------------------------------------------------------------------------
namespace {

// The plate between the parts: brushed metal, short streaks of the plain columns beside the buttons in the same row.
std::int32_t plate_column(std::int32_t x, std::int32_t y) {
    constexpr std::array<std::int32_t, 6> kPlain{266, 267, 268, 269, 396, 397};
    constexpr std::int32_t kStreak = 5;
    // Any mixing of the two numbers will do: it must only look the same in every picture.
    auto h = static_cast<std::uint32_t>((x + y * 3 % kStreak) / kStreak) * 2654435761U;
    h = (h ^ static_cast<std::uint32_t>(y) * 40503U) * 2246822519U;
    return kPlain[(h >> 16) % kPlain.size()];
}
constexpr std::int32_t kPlateTop = 360, kPlateBottom = 469;
constexpr std::int32_t kPlainRail = 268;  // a column where the rails above and below the plate are plain
constexpr std::int32_t kRadarPart = 496;  // where the radar with its frame begins

}  // namespace

// Where the panel's parts stand on a larger canvas.
TacticalPanelPlaces TacticalPanelPlaces::for_width(std::int32_t canvas_width) {
    return for_canvas({canvas_width, kScreenSize.h});
}

TacticalPanelPlaces TacticalPanelPlaces::for_canvas(render::Size canvas) {
    return {std::max(canvas.w, kScreenSize.w), std::max(canvas.h - kScreenSize.h, 0)};
}

TacticalPanelPlaces TacticalPanelPlaces::for_tiles(render::Size canvas, const BattleTilePlan& plan) {
    TacticalPanelPlaces out = for_canvas(canvas);
    if (!plan.tiles.empty()) {
        out.tiles = Middle{plan.buttons, plan.map};
    }
    return out;
}

// The cuts lie in the plain metal: ship and weapons, buttons, systems and radar; with tiles the two ends of the panel,
// buttons and radar.
std::vector<TacticalPanelPlaces::Part> TacticalPanelPlaces::parts() const {
    const std::int32_t extra = width - kScreenSize.w;
    if (!tiles) {
        return {{0, 268, 0}, {268, 397, extra / 2}, {397, 640, extra}};
    }
    constexpr std::int32_t kLeftEnd = 10, kButtons = 268, kRightEnd = 632;
    constexpr std::int32_t kMetal = 2;  // of the panel's own metal left of both
    return {{0, kLeftEnd, 0},
            {kButtons, kButtons + kTileButtonsWide, tiles->buttons - kMetal - kButtons},
            {kRadarPart, kRadarPart + kTileButtonsWide, tiles->map - kMetal - kRadarPart},
            {kRightEnd, kScreenSize.w, extra}};
}

// The panel column under a canvas point.
std::optional<render::Point> TacticalPanelPlaces::on_panel(render::Point canvas) const {
    for (const Part& p : parts()) {
        const std::int32_t x = canvas.x - p.way;
        if (x >= p.from && x < p.to) {
            return render::Point{x, canvas.y - down};
        }
    }
    return std::nullopt;
}

// The canvas column of a panel column, and the help areas moved with their part.
std::int32_t TacticalPanelPlaces::on_canvas(std::int32_t panel_x) const {
    const std::vector<Part> all = parts();
    const auto p = std::ranges::find_if(all, [panel_x](const Part& k) { return panel_x < k.to; });
    return p == all.end() ? panel_x : panel_x + p->way;
}

ScreenHelp TacticalPanelPlaces::on_canvas(ScreenHelp help) const {
    const std::vector<Part> all = parts();
    if (tiles) {
        std::erase_if(help.areas, [&](const HelpArea& a) {
            return std::ranges::none_of(all, [&](const Part& k) { return a.x1 >= k.from && a.x1 < k.to; });
        });
    }
    for (HelpArea& a : help.areas) {
        const auto p = std::ranges::find_if(all, [&a](const Part& k) { return a.x1 < k.to; });
        if (p != all.end()) {
            a.x1 = static_cast<std::int16_t>(a.x1 + p->way);
            a.x2 = static_cast<std::int16_t>(a.x2 + p->way);
        }
        a.y1 = static_cast<std::int16_t>(a.y1 + down);
        a.y2 = static_cast<std::int16_t>(a.y2 + down);
    }
    return help;
}

// Panel to canvas: the parts with plate in the gaps.
void TacticalPanelPlaces::spread(Surface& canvas, const Surface& panel, bool plates) const {
    const std::vector<Part> all = parts();
    for (std::int32_t y = kTacticalPanelAt.y; y < kScreenSize.h; ++y) {
        const auto from = panel.pixels().row(y);
        const auto to = canvas.pixels().row(y);
        const bool plate = y >= kPlateTop && y <= kPlateBottom;  // else a rail of one shade
        std::int32_t x = 0;
        for (const Part& p : all) {
            if (!plates) {
                x = p.from + p.way;
            }
            // Between tiles the rails go on over the radar's place: its own ones belong to the panel's right end.
            const std::int32_t rail = tiles ? kPlainRail : p.from;
            const std::int32_t gap = p.way + (tiles && !plate && p.from == kRadarPart ? p.to : p.from);
            for (; x < gap; ++x) {
                to[static_cast<std::size_t>(x)] = from[static_cast<std::size_t>(plate ? plate_column(x, y) : rail)];
            }
            std::copy(from.begin() + (x - p.way), from.begin() + p.to, to.begin() + x);
            x = p.to + p.way;
        }
    }
}

// The parts of the canvas back into a panel.
void TacticalPanelPlaces::gather(Surface& panel, const Surface& canvas) const {
    const std::vector<Part> all = parts();
    for (std::int32_t y = kTacticalPanelAt.y; y < kScreenSize.h; ++y) {
        const auto from = canvas.pixels().row(y).begin();
        const auto to = panel.pixels().row(y).begin();
        for (const Part& p : all) {
            std::copy(from + p.from + p.way, from + p.to + p.way, to + p.from);
        }
    }
}

// The lowest 480 rows as a picture of their own.
void draw_in_panel_rows(Surface& surface, const std::function<void(Surface& rows)>& draw) {
    const std::int32_t down = surface.height() - kScreenSize.h;
    if (down == 0) {
        draw(surface);
        return;
    }
    Surface rows;
    rows.take_frame(surface, {0, down}, {surface.width(), kScreenSize.h});
    draw(rows);
    rows.give_frame(surface, {0, down});
}

// Draws on a 640 column panel and spreads it.
void draw_on_tactical_panel(Surface& surface, const std::function<void(Surface& panel)>& draw, bool plates) {
    draw_in_panel_rows(surface, [&](Surface& canvas) {
        if (canvas.width() == kScreenSize.w) {
            draw(canvas);
            return;
        }
        const TacticalPanelPlaces places = TacticalPanelPlaces::for_width(canvas.width());
        Surface panel;
        panel.take_frame(canvas, 0);  // its colours; the part above the panel does not matter
        places.gather(panel, canvas);
        draw(panel);
        places.spread(canvas, panel, plates);
    });
}

// The whole panel anew: its parts and the metal between the tiles.
void draw_between_tiles(Surface& surface, const BattleTilePlan& plan, const std::function<void(Surface& panel)>& draw) {
    draw_in_panel_rows(surface, [&](Surface& canvas) {
        Surface panel;
        panel.take_frame(canvas, 0);
        draw(panel);
        TacticalPanelPlaces::for_tiles({canvas.width(), kScreenSize.h}, plan).spread(canvas, panel);
    });
}

PanelEdge draw_behind_panel_edge(Surface& surface, Surface& higher, const std::function<void(Surface& on)>& draw) {
    constexpr std::uint8_t kLastBlack = 1;  // colours 0 and 1
    const render::Size size{surface.width(), surface.height()};
    higher.set_size({size.w, size.h + kPanelEdgeRows});
    higher.take_colours(surface);
    draw(higher);
    surface.clear_clip();
    surface.take_colours(higher);
    const std::int32_t top = tactical_map_height(size.h);
    const auto row = [](Surface& s, std::int32_t y) { return s.pixels().row(y); };
    for (std::int32_t y = 0; y < size.h; ++y) {
        std::ranges::copy(row(higher, y < top ? y : y + kPanelEdgeRows), row(surface, y).begin());
    }
    // From above, column by column: black up to the frame is what lies outside of it.
    PanelEdge edge(static_cast<std::size_t>(size.w), 0);
    for (std::int32_t k = 0; k < kPanelEdgeRows; ++k) {
        const auto panel = row(surface, top + k);
        const auto map = row(higher, top + k);
        for (std::size_t x = 0; x < edge.size(); ++x) {
            if (edge[x] == k && panel[x] <= kLastBlack) {
                panel[x] = map[x];
                ++edge[x];
            }
        }
    }
    return edge;
}

bool in_panel_edge(const PanelEdge& edge, std::int32_t map_height, render::Point at) noexcept {
    return at.x >= 0 && at.x < std::ssize(edge) && at.y >= map_height &&
           at.y - map_height < edge[static_cast<std::size_t>(at.x)];
}

}  // namespace openmoo2::ui
