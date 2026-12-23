// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The battle screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): which part of the
// battlefield it shows, and where the parts of the panel stand. The battle itself has a view of 32 x 18 cells
// (TacticalState::view_x, view_y) that the rules read: it stays as it is at every width. At 640 columns everything is
// the original's.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_events.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// The view of the battlefield: wider than the battle's own one, it decides which cells stand at its left.
class TacticalCamera {
public:
    // Columns of the canvas; the middle of what is shown stays.
    void set_width(std::int32_t columns);
    [[nodiscard]] bool wide() const noexcept { return width_ > kScreenSize.w; }
    // Whole cells in a row; a width that is no multiple of 20 shows a part of one more at the right.
    [[nodiscard]] std::int32_t cells() const noexcept { return width_ / kTacticalCell; }
    [[nodiscard]] std::int32_t max_left() const noexcept { return sim::kTacticalGridW - cells(); }
    // The cell in the first column of the screen.
    [[nodiscard]] std::int32_t left(const sim::TacticalState& state) const noexcept {
        return wide() && left_ ? *left_ : state.view_x;
    }
    // The set-up of `state` as this camera shows it.
    void place(TacticalSetup& setup, const sim::TacticalState& state) const;
    // A set-up without a battle: what it shows stands in the middle.
    void place(TacticalSetup& setup) const;

    // Something happens in the battle: what the original shows of it must be seen. The camera moves only when it is
    // not.
    void follow(const sim::TacticalEvent& event, const sim::TacticalState& state);
    // The event with its `visible` as it is for the wider view.
    [[nodiscard]] sim::TacticalEvent shown(const sim::TacticalEvent& event, const sim::TacticalState& state);
    // Nothing moves any more: the ship whose turn it is must be seen when it is another one, or at another place.
    void settle(const sim::TacticalState& state);

    // The player scrolls by `columns` cells. Returns how far the battle's own view has to go along to stay inside.
    int scroll(int columns, const sim::TacticalState& state);
    // The battle has moved its view for the player: do not take that for a jump.
    void remember(const sim::TacticalState& state);
    // The player looks at column `x` (a click on the radar).
    void look(int x, const sim::TacticalState& state);

    // What it shows, for a save (#439); at another width on the way back it begins anew. All zero = not wide.
    [[nodiscard]] std::array<int, 9> memory() const;
    void restore(const std::array<int, 9>& memory);

private:
    struct Span {  // cells
        int x = 0;
        int y = 0;
        int size = 1;
    };
    [[nodiscard]] static Span ship_at(const sim::TacticalState& state, int ship);
    [[nodiscard]] static Span target_of(const sim::TacticalEvent& event, const sim::TacticalState& state);
    [[nodiscard]] bool sees(const Span& span, const sim::TacticalState& state) const;
    void start(const sim::TacticalState& state);
    [[nodiscard]] static Span aimed_at(const sim::TacticalState& state);
    void aim(const Span& span, const sim::TacticalState& state);
    void show(const Span& span, const sim::TacticalState& state);
    void jump(std::int32_t left);
    [[nodiscard]] static std::vector<render::Point> stack_places(const sim::TacticalState& state);

    std::int32_t width_ = kScreenSize.w;
    std::optional<std::int32_t> left_{};
    // Columns of the background layers: at this width they move with this view, not with the battle's.
    std::array<std::int32_t, kTacticalLayerCount> layers_{};
    // What was settled last: the battle's view, the current ship and its cell.
    std::array<int, 4> settled_{-1, -1, -1, -1};
    std::vector<render::Point> stacks_{};  // where the stacks were at the last event
};

// The panel is drawn as the original's 640 columns and cut into parts that move apart; the metal between them goes on.
struct TacticalPanelPlaces {
    std::int32_t width = kScreenSize.w;

    [[nodiscard]] static TacticalPanelPlaces for_width(std::int32_t canvas_width);
    // The place on the panel under a pixel of the canvas; none where there is only metal.
    [[nodiscard]] std::optional<render::Point> on_panel(render::Point canvas) const;
    // The other way: the column of the canvas on which a column of the panel stands.
    [[nodiscard]] std::int32_t on_canvas(std::int32_t panel_x) const;
    // The panel's help areas where its parts stand.
    [[nodiscard]] ScreenHelp on_canvas(ScreenHelp help) const;
    // Cuts the panel out of a 640 column picture / puts its parts together again; without `plates` what stands between
    // the parts is left as it is.
    void spread(Surface& canvas, const Surface& panel, bool plates = true) const;
    void gather(Surface& panel, const Surface& canvas) const;
};

// Calls `draw` with a surface on which the panel has its original place, and shows the result where its parts stand.
// `plates`: the metal between them is drawn, too (the bare panel); else what is there stays.
void draw_on_tactical_panel(Surface& surface, const std::function<void(Surface& panel)>& draw, bool plates = false);

}  // namespace openmoo2::ui
