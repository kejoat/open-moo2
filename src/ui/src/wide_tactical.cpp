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

// Into 0 .. 639.
std::int32_t wrapped(std::int32_t v) {
    const std::int32_t r = v % kScreenSize.w;
    return r < 0 ? r + kScreenSize.w : r;
}

}  // namespace

// A new canvas width keeps the middle of the view.
void TacticalCamera::set_width(std::int32_t columns) {
    const std::int32_t before = cells();
    width_ = std::max(columns, kScreenSize.w);
    if (left_) {
        jump(*left_ + (before - cells()) / 2);
    }
}

void TacticalCamera::place(TacticalSetup& setup, const sim::TacticalState& state) const {
    if (!wide()) {
        return;
    }
    if (!left_) {  // the battle has not begun
        TacticalCamera first = *this;
        first.start(state);
        first.place(setup, state);
        return;
    }
    setup.view_x = *left_;
    setup.shift = (state.view_x - *left_) * kTacticalCell;
    for (std::size_t k = 0; k < layers_.size(); ++k) {
        setup.layers[2 * k] = layers_[k];
    }
}

void TacticalCamera::place(TacticalSetup& setup) const {
    const std::int32_t to = std::clamp(setup.view_x - (cells() - kTacticalViewCells) / 2, 0, max_left());
    for (std::size_t k = 0; k < kJump.size(); ++k) {
        setup.layers[2 * k] = wrapped(setup.layers[2 * k] + (to - setup.view_x) * kJump[k]);
    }
    setup.view_x = to;
}

// Cell and size of a ship; ship 0 is the planet.
TacticalCamera::Span TacticalCamera::ship_at(const sim::TacticalState& state, int ship) {
    const sim::CombatState& c = state.combat;
    if (ship < 0 || ship >= c.ships.count()) {
        return {.size = 0};
    }
    Span out{c.ships.u8(ship, sf::grid_x), c.ships.u8(ship, sf::grid_y), 1};
    if (ship > 0) {
        const int hull = c.ships.u8(ship, sf::hull_class);
        out.size = hull == 0 ? 1 : hull < 3 ? 2 : 3;
        return out;
    }
    constexpr std::array<int, 5> kPlanet{3, 4, 6, 7, 8};
    constexpr int kOfColony = 2, kSize = 5;  // bytes of the two records
    std::size_t size = 2;
    if (c.colony_slot >= 0 && c.colony_slot < c.colony_tab.count()) {
        const int planet = c.colony_tab.u16(c.colony_slot, kOfColony);
        size = planet < state.planets.count() ? static_cast<std::size_t>(state.planets.u8(planet, kSize)) : size;
    }
    out.size = kPlanet.at(std::min(size, kPlanet.size() - 1));
    return out;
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
    const std::int32_t from = left(state);
    const std::int32_t to = from + (width_ + kTacticalCell - 1) / kTacticalCell;
    return span.size > 0 && span.x < to && span.x + span.size > from && span.y < state.view_y + kTacticalViewRows &&
           span.y + span.size > state.view_y;
}

void TacticalCamera::jump(std::int32_t left) {
    const std::int32_t to = std::clamp(left, 0, max_left());
    for (std::size_t k = 0; k < layers_.size(); ++k) {
        layers_[k] = wrapped(layers_[k] + (to - left_.value_or(to)) * kJump[k]);
    }
    left_ = to;
}

// Goes to `span`: it stands well inside, and from there as many ships as possible are in sight, so that a battle that
// fits on the screen needs no more jumps. Of equal places the one with `span` nearest to the middle.
void TacticalCamera::aim(const Span& span, const sim::TacticalState& state) {
    constexpr int kMargin = 8;
    const std::int32_t middle = span.x + span.size / 2 - cells() / 2;
    const std::int32_t first = std::clamp(span.x + span.size + kMargin - cells(), 0, max_left());
    const std::int32_t last = std::clamp(span.x - kMargin, 0, max_left());
    std::int32_t best = std::clamp(middle, 0, max_left());
    int most = -1;
    for (std::int32_t at = first; at <= last; ++at) {
        int ships = 0;
        for (int i = 0; i < state.combat.count; ++i) {
            const Span s = ship_at(state, i);
            const bool there = s.size > 0 && state.combat.ships.u8(i, sf::removed) == 0;
            const bool in_rows = s.y < state.view_y + kTacticalViewRows && s.y + s.size > state.view_y;
            // Not in the very first or last column: the pictures are larger than the cells.
            ships += there && in_rows && s.x > at && s.x + s.size < at + cells() ? 1 : 0;
        }
        if (ships > most || (ships == most && std::abs(at - middle) < std::abs(best - middle))) {
            most = ships;
            best = at;
        }
    }
    jump(best);
    OPENMOO2_LOG_DEBUG("ui", "tactical camera: to column {}, {} ships in sight", best, most);
}

// What the battle's own view has in its middle.
TacticalCamera::Span TacticalCamera::aimed_at(const sim::TacticalState& state) {
    return {state.view_x + kTacticalViewCells / 2, state.view_y + kTacticalViewRows / 2, 1};
}

// The first wide view: the ship to move when the battle shows it, else what the battle looks at.
void TacticalCamera::start(const sim::TacticalState& state) {
    if (left_) {
        return;
    }
    left_ = state.view_x;  // the layers as the battle has them there
    layers_ = {state.layer[4], state.layer[2], state.layer[0]};
    const Span ship = ship_at(state, state.current);
    const bool in_view = ship.size > 0 && ship.x >= state.view_x && ship.x < state.view_x + kTacticalViewCells;
    aim(in_view ? ship : aimed_at(state), state);
}

// The battle brings what it shows into its own view. So when it is not on the screen, the screen goes there; what is
// outside of both the original does not show either.
void TacticalCamera::show(const Span& span, const sim::TacticalState& state) {
    start(state);
    const bool whole = span.x >= *left_ && span.x + span.size <= *left_ + cells();
    const bool in_battle_view = span.x < state.view_x + kTacticalViewCells && span.x + span.size > state.view_x;
    if (span.size > 0 && !whole && in_battle_view) {
        aim(span, state);
    }
}

// Brings what the event shows onto the screen.
void TacticalCamera::follow(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    if (!wide() || event.kind == Kind::panel) {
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

// The event's visibility by the wide view, not the battle's narrower one.
sim::TacticalEvent TacticalCamera::shown(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    sim::TacticalEvent out = event;
    if (!wide()) {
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
    settled_ = {state.view_x, state.current, ship.x, ship.y};
}

std::array<int, 9> TacticalCamera::memory() const {
    if (!wide() || !left_) {
        return {};
    }
    return {width_, *left_, layers_[0], layers_[1], layers_[2], settled_[0], settled_[1], settled_[2], settled_[3]};
}

void TacticalCamera::restore(const std::array<int, 9>& memory) {
    if (!wide() || memory[0] != width_) {
        return;
    }
    left_ = std::clamp(memory[1], 0, max_left());
    for (std::size_t k = 0; k < layers_.size(); ++k) {
        layers_[k] = wrapped(memory[2 + k]);
    }
    std::copy_n(memory.begin() + 5, settled_.size(), settled_.begin());
}

// Follows a jump of the battle's view or a change of the ship to move.
void TacticalCamera::settle(const sim::TacticalState& state) {
    if (!wide()) {
        return;
    }
    start(state);
    const std::array<int, 4> before = settled_;
    remember(state);
    if (before[0] != settled_[0]) {  // the battle's view has jumped: what it went to is in its middle
        show(aimed_at(state), state);
    }
    if (!std::equal(before.begin() + 1, before.end(), settled_.begin() + 1)) {
        show(ship_at(state, state.current), state);
    }
}

// Scrolls by columns; returns how far the battle's own view has to follow.
int TacticalCamera::scroll(int columns, const sim::TacticalState& state) {
    start(state);
    const std::int32_t to = std::clamp(*left_ + columns, 0, max_left());
    const std::int32_t way = (to > *left_ ? 1 : 0) - (to < *left_ ? 1 : 0);
    for (std::size_t k = 0; k < layers_.size(); ++k) {
        layers_[k] = wrapped(layers_[k] - way * kScroll[k]);
    }
    left_ = to;
    OPENMOO2_LOG_TRACE("ui", "tactical camera: scroll of {} columns to {}", columns, to);
    return std::clamp(state.view_x, to, to + cells() - kTacticalViewCells) - state.view_x;
}

// A click on the radar: that column goes to the middle.
void TacticalCamera::look(int x, const sim::TacticalState& state) {
    if (wide()) {
        start(state);
        jump(x - cells() / 2);
        remember(state);
    }
}

// ---- the panel ---------------------------------------------------------------------------------------------------
namespace {

// Columns from .. to - 1 of the panel, moved by `halves` of the extra width: ship and weapons, buttons, systems and
// radar. The cuts lie in the plain metal beside the buttons.
struct PanelPart {
    std::int32_t from = 0;
    std::int32_t to = 0;
    std::int32_t halves = 0;
    [[nodiscard]] std::int32_t way(std::int32_t width) const { return (width - kScreenSize.w) * halves / 2; }
};
constexpr std::array<PanelPart, 3> kParts{{{0, 268, 0}, {268, 397, 1}, {397, 640, 2}}};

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

}  // namespace

// Where the panel's parts stand on a wide canvas.
TacticalPanelPlaces TacticalPanelPlaces::for_width(std::int32_t canvas_width) {
    return {std::max(canvas_width, kScreenSize.w)};
}

// The panel column under a canvas point.
std::optional<render::Point> TacticalPanelPlaces::on_panel(render::Point canvas) const {
    for (const PanelPart& p : kParts) {
        const std::int32_t x = canvas.x - p.way(width);
        if (x >= p.from && x < p.to) {
            return render::Point{x, canvas.y};
        }
    }
    return std::nullopt;
}

// The canvas column of a panel column, and the help areas moved with it.
std::int32_t TacticalPanelPlaces::on_canvas(std::int32_t panel_x) const {
    const auto p = std::ranges::find_if(kParts, [panel_x](const PanelPart& k) { return panel_x < k.to; });
    return p == kParts.end() ? panel_x : panel_x + p->way(width);
}

ScreenHelp TacticalPanelPlaces::on_canvas(ScreenHelp help) const {
    for (HelpArea& a : help.areas) {
        const auto p = std::ranges::find_if(kParts, [&a](const PanelPart& k) { return a.x1 < k.to; });
        if (p != kParts.end()) {
            a.x1 = static_cast<std::int16_t>(a.x1 + p->way(width));
            a.x2 = static_cast<std::int16_t>(a.x2 + p->way(width));
        }
    }
    return help;
}

// Panel to canvas: the three parts with plate in the gaps.
void TacticalPanelPlaces::spread(Surface& canvas, const Surface& panel, bool plates) const {
    for (std::int32_t y = kTacticalPanelAt.y; y < kScreenSize.h; ++y) {
        const auto from = panel.pixels().row(y);
        const auto to = canvas.pixels().row(y);
        const bool plate = y >= kPlateTop && y <= kPlateBottom;  // else a rail of one shade
        std::int32_t x = 0;
        for (const PanelPart& p : kParts) {
            if (!plates) {
                x = p.from + p.way(width);
            }
            for (; x < p.from + p.way(width); ++x) {
                to[static_cast<std::size_t>(x)] = from[static_cast<std::size_t>(plate ? plate_column(x, y) : p.from)];
            }
            std::copy(from.begin() + p.from, from.begin() + p.to, to.begin() + x);
            x += p.to - p.from;
        }
    }
}

// The parts of the canvas back into a panel.
void TacticalPanelPlaces::gather(Surface& panel, const Surface& canvas) const {
    for (std::int32_t y = kTacticalPanelAt.y; y < kScreenSize.h; ++y) {
        const auto from = canvas.pixels().row(y).begin();
        const auto to = panel.pixels().row(y).begin();
        for (const PanelPart& p : kParts) {
            std::copy(from + p.from + p.way(width), from + p.to + p.way(width), to + p.from);
        }
    }
}

// Draws on a 640 column panel and spreads it.
void draw_on_tactical_panel(Surface& surface, const std::function<void(Surface& panel)>& draw, bool plates) {
    if (surface.width() == kScreenSize.w) {
        draw(surface);
        return;
    }
    const TacticalPanelPlaces places = TacticalPanelPlaces::for_width(surface.width());
    Surface panel;
    panel.take_frame(surface, 0);  // its colours; the part above the panel does not matter
    places.gather(panel, surface);
    draw(panel);
    places.spread(surface, panel, plates);
}

}  // namespace openmoo2::ui
