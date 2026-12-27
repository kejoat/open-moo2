// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy options of the Remake: their texts (EN/DE) and the rule fix ids behind each step.
#include "openmoo2/sim/galaxy_settings.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {
namespace {

// Name, description and the steps of each option; the step without an id is the original.
constexpr std::array<GalaxySetting, 10> kSettings{{
    {"Planets per star",
     "Planeten je Stern",
     "How many planets, gas giants and asteroid belts a star system tends to have.",
     "Wie viele Planeten, Gasriesen und Asteroidengürtel ein Sternsystem meist hat.",
     {{{"opt.galaxy.fewer_planets", "Fewer", "Weniger"},
       {"", "Original", "Original"},
       {"opt.galaxy.more_planets", "More", "Mehr"}}}},
    {"Planet size",
     "Planetengröße",
     "How large the planets outside the home worlds tend to be.",
     "Wie groß die Planeten außerhalb der Heimatwelten meist sind.",
     {{{"opt.galaxy.smaller_planets", "Smaller", "Kleiner"},
       {"", "Original", "Original"},
       {"opt.galaxy.larger_planets", "Larger", "Größer"}}}},
    {"Minerals",
     "Mineralien",
     "How rich in minerals the planets outside the home worlds tend to be. Gravity follows the minerals.",
     "Wie mineralreich die Planeten außerhalb der Heimatwelten meist sind. Die Schwerkraft folgt den Mineralien.",
     {{{"opt.galaxy.poorer_minerals", "Poorer", "Ärmer"},
       {"", "Original", "Original"},
       {"opt.galaxy.richer_minerals", "Richer", "Reicher"}}}},
    {"Climates",
     "Klimazonen",
     "\"Harsher\": climates without food are more common. \"Friendlier\": climates with food are more common.",
     "\"Rauer\": Klimazonen ohne Nahrung sind häufiger. \"Milder\": Klimazonen mit Nahrung sind häufiger.",
     {{{"opt.galaxy.harsher_climates", "Harsher", "Rauer"},
       {"", "Original", "Original"},
       {"opt.galaxy.friendlier_climates", "Friendlier", "Milder"}}}},
    {"Special finds",
     "Besondere Funde",
     "How many systems hold something special: wormholes, gold, gems, natives, artifacts and the like.",
     "Wie viele Systeme etwas Besonderes bergen: Wurmlöcher, Gold, Edelsteine, Eingeborene, Artefakte und Ähnliches.",
     {{{"opt.galaxy.fewer_specials", "Fewer", "Weniger"},
       {"", "Original", "Original"},
       {"opt.galaxy.more_specials", "More", "Mehr"}}}},
    {"Space monsters",
     "Weltraummonster",
     "Monsters that guard planets. Their number depends on the difficulty; \"More\" triples the chance.",
     "Monster, die Planeten bewachen. Ihre Zahl hängt von der Schwierigkeit ab; \"Mehr\" verdreifacht die Chance.",
     {{{"opt.galaxy.no_space_monsters", "None", "Keine"},
       {"", "Original", "Original"},
       {"opt.galaxy.more_space_monsters", "More", "Mehr"}}}},
    {"Home systems",
     "Heimatsysteme",
     "How many planets every home system is sure to have. In the original it can be only one. With the bug fix "
     "\"Guaranteed planets in home systems\" there are at least two.",
     "Wie viele Planeten jedes Heimatsystem sicher hat. Im Original kann es nur einer sein. Mit der Korrektur "
     "\"Garantierte Planeten in Heimatsystemen\" sind es mindestens zwei.",
     {{{"", "Original", "Original"},
       {"opt.galaxy.richer_home_systems", "4 planets", "4 Planeten"},
       {"opt.galaxy.five_planet_homes", "5 planets", "5 Planeten"}}}},
    {"Home distance",
     "Abstand der Heimatsysteme",
     "How far apart the empires start. \"Farther\" counts only as far as the map has room for it.",
     "Wie weit die Reiche voneinander beginnen. \"Weiter\" gilt nur, soweit die Karte Platz dafür hat.",
     {{{"opt.galaxy.closer_homes", "Closer", "Näher"},
       {"", "Original", "Original"},
       {"opt.galaxy.farther_homes", "Farther", "Weiter"}}}},
    {"Number of stars",
     "Anzahl der Sterne",
     "How many stars the chosen galaxy size has. The map grows with them, so they stand as far apart as before.",
     "Wie viele Sterne die gewählte Galaxiegröße hat. Die Karte wächst mit, ihre Abstände bleiben also gleich.",
     {{{"", "Original", "Original"},
       {"opt.galaxy.half_more_stars", "1.5 times", "1,5-fach"},
       {"opt.galaxy.double_stars", "Twice", "Doppelt"},
       {"opt.galaxy.triple_stars", "3 times", "Dreifach"}}},
     4},
    {"Shape",
     "Form",
     "A wide galaxy is as high as the original's and wider, with as many more stars: nearly 1.5 times for 16:9, twice "
     "for 21:9, 3 times for 32:9. The stars stand as far apart as before.",
     "Eine breite Galaxie ist so hoch wie die des Originals und breiter, mit entsprechend mehr Sternen: knapp "
     "1,5-mal so viele bei 16:9, doppelt so viele bei 21:9, dreimal bei 32:9. Ihre Abstände bleiben gleich.",
     {{{"", "Original", "Original"},
       {"opt.galaxy.shape_16_9", "16:9", "16:9", "opt.galaxy.wide"},
       {"opt.galaxy.shape_21_9", "21:9", "21:9", "opt.galaxy.wide_21_9"},
       {"opt.galaxy.shape_32_9", "32:9", "32:9", "opt.galaxy.wide_32_9"}}},
     4},
}};

}  // namespace

// Index of the original's step.
std::size_t GalaxySetting::original() const noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        if (steps[i].id.empty()) {
            return i;
        }
    }
    return 0;
}

// All options; the one a fix id belongs to.
std::span<const GalaxySetting> galaxy_settings() noexcept {
    return kSettings;
}

const GalaxySetting* galaxy_setting_of(std::string_view id) noexcept {
    for (const GalaxySetting& s : kSettings) {
        for (const GalaxySettingStep& step : s.steps) {
            if (!id.empty() && (step.id == id || step.earlier == id)) {
                return &s;
            }
        }
    }
    return nullptr;
}

std::string_view shape_option(GalaxyShape shape) noexcept {
    switch (shape) {
        case GalaxyShape::original:
            break;
        case GalaxyShape::wide_16_9:
            return "opt.galaxy.shape_16_9";
        case GalaxyShape::wide_21_9:
            return "opt.galaxy.shape_21_9";
        case GalaxyShape::wide_32_9:
            return "opt.galaxy.shape_32_9";
    }
    return {};
}

std::string_view shape_name(GalaxyShape shape) noexcept {
    constexpr std::array<std::string_view, 4> kNames{"Original", "16:9", "21:9", "32:9"};
    return kNames.at(static_cast<std::size_t>(shape));
}

// The options of before, by the steps that replace them.
bool earlier_shape(std::string_view id) noexcept {
    return !id.empty() && std::ranges::any_of(kSettings, [&](const GalaxySetting& s) {
        return std::ranges::any_of(s.steps, [&](const GalaxySettingStep& step) { return step.earlier == id; });
    });
}

bool renew_shapes(std::vector<std::string>& ids) {
    constexpr std::string_view kWindow = "opt.galaxy.fit_window";
    bool any = false;
    for (std::string& id : ids) {
        std::string_view now;
        if (id == kWindow) {
            now = shape_option(GalaxyShape::wide_16_9);
        } else if (earlier_shape(id)) {
            const GalaxySetting& setting = *galaxy_setting_of(id);
            now = std::ranges::find(setting.steps, std::string_view{id}, &GalaxySettingStep::earlier)->id;
        }
        if (!now.empty()) {
            OPENMOO2_LOG_DEBUG("sim", "galaxy settings: the kept choice {} is {} now", id, now);
            id = now;
            any = true;
        }
    }
    return any;
}

// The step the enabled ids select.
std::size_t galaxy_setting_step(const GalaxySetting& setting, const std::vector<std::string>& enabled) noexcept {
    for (std::size_t i = 0; i < setting.count; ++i) {
        const GalaxySettingStep& step = setting.steps[i];
        if (std::ranges::any_of(
                enabled, [&](const std::string& id) { return !id.empty() && (id == step.id || id == step.earlier); })) {
            return i;
        }
    }
    return setting.original();
}

// Selects a step: replaces the option's ids and keeps the list sorted.
void set_galaxy_setting(std::vector<std::string>& enabled, const GalaxySetting& setting, std::size_t step) {
    std::erase_if(enabled, [&](const std::string& id) { return galaxy_setting_of(id) == &setting; });
    if (step < setting.count && !setting.steps[step].id.empty()) {
        enabled.emplace_back(setting.steps[step].id);
        std::sort(enabled.begin(), enabled.end());
    }
    OPENMOO2_LOG_DEBUG("sim", "galaxy settings: option step {} chosen ({} ids enabled)", step, enabled.size());
}

}  // namespace openmoo2::sim
