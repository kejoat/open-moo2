// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The stepped settings of the map generator (issue #169, docs/design/map-generator-options.md): each has two to
// four steps, one of them the 1.31 generator. A step other than that one is a rule option (`opt.galaxy.*`), so the
// choice is kept and shown like every rule option; the steps of one setting exclude each other.
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::sim {

inline constexpr std::size_t kGalaxySettingSteps = 4;  // the most steps a setting has

// One step of a galaxy option: fix id and label.
struct GalaxySettingStep {
    std::string_view id;  // the rule option of this step; empty = the original's (no option on)
    std::string_view name_en;
    std::string_view name_de;
};

// A galaxy option with its steps.
struct GalaxySetting {
    std::string_view name_en;
    std::string_view name_de;
    std::string_view help_en;
    std::string_view help_de;
    std::array<GalaxySettingStep, kGalaxySettingSteps> steps;  // in the order shown
    std::size_t count = 3;                                     // how many of them it has
    // Index of the original's step.
    [[nodiscard]] std::size_t original() const noexcept;
};

// All galaxy options.
[[nodiscard]] std::span<const GalaxySetting> galaxy_settings() noexcept;
// The setting an option id is a step of, or null.
[[nodiscard]] const GalaxySetting* galaxy_setting_of(std::string_view id) noexcept;
// The step a list of enabled ids chooses (the original's when none of the setting's ids is on).
[[nodiscard]] std::size_t galaxy_setting_step(const GalaxySetting& setting,
                                              const std::vector<std::string>& enabled) noexcept;
// Sets the step: the setting's other ids are removed, the step's id (if it has one) is added; the list stays sorted.
void set_galaxy_setting(std::vector<std::string>& enabled, const GalaxySetting& setting, std::size_t step);

}  // namespace openmoo2::sim
