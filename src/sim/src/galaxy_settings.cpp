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
     "How many planets every home system is sure to have. In the original it can end with only two.",
     "Wie viele Planeten jedes Heimatsystem sicher hat. Im Original können es nur zwei sein.",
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
     "Wide: the same stars and distances on a map a fifth wider and a sixth lower. All of it fills a wide window.",
     "Breit: gleiche Sterne und Abstände, die Karte ist ein Fünftel breiter und ein Sechstel niedriger. So füllt sie "
     "ein breites Fenster.",
     {{{"", "Original", "Original"}, {"opt.galaxy.wide", "Wide", "Breit"}}},
     2},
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
            if (!id.empty() && step.id == id) {
                return &s;
            }
        }
    }
    return nullptr;
}

// The step the enabled ids select.
std::size_t galaxy_setting_step(const GalaxySetting& setting, const std::vector<std::string>& enabled) noexcept {
    for (std::size_t i = 0; i < setting.count; ++i) {
        const std::string_view id = setting.steps[i].id;
        if (!id.empty() && std::find(enabled.begin(), enabled.end(), id) != enabled.end()) {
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
