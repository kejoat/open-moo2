// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Measuring the way between two stars (F9 of the original's map, docs/re/galaxy-map.md "Distances"): a click chooses
// the first star, then a green line and the distance follow the stars under the pointer. A right click, Escape or F9
// ends it. The map below goes on.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/pass_clock.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

class MapDistanceScreen final : public Screen {
public:
    using Measure = std::function<StarDistance(std::size_t from, std::size_t to)>;
    // `map` lies below and must outlive this screen.
    MapDistanceScreen(GalaxyMapScreen& map, Measure measure) : map_(map), measure_(std::move(measure)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return "map-distance"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool disables_map() const noexcept override { return true; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] std::optional<LiveBox> live_box() const override;
    [[nodiscard]] int pointer_cursor(render::Point at) const noexcept override;
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    // How many times the line pattern has stepped (once a pass of the original: 18.2 a second).
    [[nodiscard]] std::uint32_t pattern_steps() const noexcept { return steps_; }
    void draw(Surface& surface) override;

private:
    GalaxyMapScreen& map_;
    Measure measure_;
    std::optional<std::size_t> from_{};
    std::optional<std::size_t> to_{};  // the last star the pointer was on: the line stays when the pointer leaves it
    StarDistance distance_{};
    PassClock passes_{};  // one timer tick a pass
    std::uint32_t steps_ = 0;
};

}  // namespace openmoo2::ui
