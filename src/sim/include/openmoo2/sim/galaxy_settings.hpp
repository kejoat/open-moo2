// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The stepped settings of the map generator (issues #169, #1693 to #1698, docs/design/map-generator-options.md): each
// has two to eight steps, one of them the 1.31 generator. A step other than that one is a rule option (`opt.galaxy.*`),
// so the choice is kept like every rule option; the steps of one setting exclude each other. The rules window and the
// window of the galaxy show a setting as one row with the chosen step at the right.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::sim {

inline constexpr std::size_t kGalaxySettingSteps = 8;  // the most steps a setting has

// The shape of a galaxy (#432, #1083, #1430, docs/design/large-galaxies.md): a wide one has
// more stars on as much more room, and the form of a wide window (#1683).
enum class GalaxyShape : std::uint8_t { original, wide_16_9, wide_21_9, wide_32_9 };

// The option of a shape (empty = the original's), and its name in the windows ("16:9").
[[nodiscard]] std::string_view shape_option(GalaxyShape shape) noexcept;
[[nodiscard]] std::string_view shape_name(GalaxyShape shape) noexcept;
// Until 2026-12-26 a wide galaxy had the original's number of stars on a wider and lower map (#1430). The options of
// those shapes are offered no more, but a campaign or a game that names one keeps it, and it still makes the same map.
[[nodiscard]] bool earlier_shape(std::string_view id) noexcept;
// For a choice kept for the next game: the shapes of before become those of today, and "Window" (gone as well) becomes
// 16:9, the narrowest of the wide ones. The other ids stay; whether there was such a one.
bool renew_shapes(std::vector<std::string>& ids);

// One step of a galaxy option: fix id and label.
struct GalaxySettingStep {
    std::string_view id;  // the rule option of this step; empty = the original's (no option on)
    std::string_view name_en;
    std::string_view name_de;
    std::string_view earlier{};  // an option that chose this step before and is offered no more
};

// A galaxy option with its steps.
struct GalaxySetting {
    std::string_view name_en;
    std::string_view name_de;
    std::string_view help_en;
    std::string_view help_de;
    std::string_view line_en;  // the one sentence of the rules window while the step is the original's
    std::string_view line_de;
    std::array<GalaxySettingStep, kGalaxySettingSteps> steps;  // in the order shown
    std::size_t count = 3;                                     // how many of them it has
    // Index of the original's step.
    [[nodiscard]] std::size_t original() const noexcept;
    // Only on and off: the rules window shows it as an ordinary switch.
    [[nodiscard]] bool is_switch() const noexcept { return count == 2; }
};

// All galaxy options.
[[nodiscard]] std::span<const GalaxySetting> galaxy_settings() noexcept;
// The setting an option id is a step of, or null.
[[nodiscard]] const GalaxySetting* galaxy_setting_of(std::string_view id) noexcept;
// The step a list of enabled ids chooses (the original's when none of the setting's ids is on).
[[nodiscard]] std::size_t galaxy_setting_step(const GalaxySetting& setting,
                                              const std::vector<std::string>& enabled) noexcept;
// The setting has no meaning now: how many space monsters while there are none (#1697). Its row is dimmed and cannot be
// changed; the chosen step stays in the list and counts again afterwards.
[[nodiscard]] bool galaxy_setting_idle(const GalaxySetting& setting, const std::vector<std::string>& enabled) noexcept;
// The step a window shows: the chosen one, the original's while the setting is idle.
[[nodiscard]] std::size_t galaxy_setting_shown(const GalaxySetting& setting,
                                               const std::vector<std::string>& enabled) noexcept;
// The next step in a direction (+1, -1) that `open` allows, by its id (the original's always is); with `round` the
// first one follows the last. The step that is chosen now when there is none.
[[nodiscard]] std::size_t next_galaxy_step(const GalaxySetting& setting, const std::vector<std::string>& enabled,
                                           int by, bool round, const std::function<bool(std::string_view)>& open = {});
// Sets the step: the setting's other ids are removed, the step's id (if it has one) is added; the list stays sorted.
void set_galaxy_setting(std::vector<std::string>& enabled, const GalaxySetting& setting, std::size_t step);

}  // namespace openmoo2::sim
