// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The stepped settings of the map generator (issue #169, docs/design/map-generator-options.md): each has three to
// five steps, one of them the 1.31 generator. A step other than that one is a rule option (`opt.galaxy.*`), so the
// choice is kept and shown like every rule option; the steps of one setting exclude each other.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2::sim {

inline constexpr std::size_t kGalaxySettingSteps = 5;  // the most steps a setting has

// The shape of a galaxy (#432, #1083, docs/design/large-galaxies.md): the same stars and area, the map wider and lower.
enum class GalaxyShape : std::uint8_t { original, wide_16_9, wide_21_9, wide_32_9 };

// "Fits my window": stands for the shape of the player's map when a game starts and is never in the rules of a game.
inline constexpr std::string_view kFitWindow = "opt.galaxy.fit_window";

// The shape next to a map area of width x height pixels, for a galaxy of this size (0..3) with so many empires. The
// longer the strip, the more homes have a single neighbour when there are few empires: 16:9 from 4 empires on, 21:9
// from 5, 32:9 from 8 in a large or huge galaxy. No number = the game draws it and tells nobody (#705): it may be 2 or
// 3, so it is the original's shape, whatever is drawn.
[[nodiscard]] GalaxyShape shape_for_window(std::int32_t width, std::int32_t height, std::uint8_t size,
                                           std::optional<std::uint8_t> empires) noexcept;
// The same with the window as it is now, for the windows of a new game.
using ShapeNow = std::function<GalaxyShape(std::optional<std::uint8_t> empires)>;
// The option of a shape (empty = the original's), and its name in the windows ("16:9").
[[nodiscard]] std::string_view shape_option(GalaxyShape shape) noexcept;
[[nodiscard]] std::string_view shape_name(GalaxyShape shape) noexcept;
// Puts `shape` in the place of "fits my window", when that is chosen; the list stays sorted. Whether it was chosen.
bool settle_shape(std::vector<std::string>& enabled, GalaxyShape shape);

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
