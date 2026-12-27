// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy options of the Remake: their texts (EN/DE) and the rule fix ids behind each step.
#include "openmoo2/sim/galaxy_settings.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"

namespace openmoo2::sim {
namespace {

// Name, description, sentence and the steps of each option; the step without an id is the original.
constexpr std::array<GalaxySetting, 11> kSettings{{
    {"Planets",
     "Planeten",
     "How many planets, gas giants and asteroid belts the stars have. Your home system always gets the planets "
     "it needs.",
     "Wie viele Planeten, Gasriesen und Asteroidengürtel die Sterne haben. Dein Heimatsystem bekommt immer "
     "die Planeten, die es braucht.",
     "How many planets the stars have. A click takes the next step.",
     "Wie viele Planeten die Sterne haben. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.very_rare_planets", "very rare", "sehr selten"},
       {"opt.galaxy.rare_planets", "rare", "selten"},
       {"opt.galaxy.fewer_planets", "fewer", "weniger"},
       {"", "normal", "normal"},
       {"opt.galaxy.more_planets", "more", "mehr"},
       {"opt.galaxy.lots_of_planets", "lots", "viele"},
       {"opt.galaxy.abundant_planets", "abundant", "im Überfluss"}}},
     7},
    {"Planet size",
     "Planetengröße",
     "How large the planets outside the home worlds tend to be.",
     "Wie groß die Planeten außerhalb der Heimatwelten meist sind.",
     "How large planets are. A click takes the next step.",
     "Wie groß Planeten sind. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.smaller_planets", "smaller", "kleiner"},
       {"", "original", "Original"},
       {"opt.galaxy.larger_planets", "larger", "größer"}}}},
    {"Minerals",
     "Mineralien",
     "How rich in minerals the planets outside the home worlds tend to be. Gravity follows the minerals.",
     "Wie mineralreich die Planeten außerhalb der Heimatwelten meist sind. Die Schwerkraft folgt den "
     "Mineralien.",
     "How rich in minerals planets are. A click takes the next step.",
     "Wie mineralreich Planeten sind. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.poorer_minerals", "poorer", "ärmer"},
       {"", "original", "Original"},
       {"opt.galaxy.richer_minerals", "richer", "reicher"}}}},
    {"Climates",
     "Klimazonen",
     "\"Harsher\": climates without food are more common. \"Friendlier\": climates with food are more common.",
     "\"Rauer\": Klimazonen ohne Nahrung sind häufiger. \"Milder\": Klimazonen mit Nahrung sind häufiger.",
     "How often planets give food. A click takes the next step.",
     "Wie oft Planeten Nahrung geben. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.harsher_climates", "harsher", "rauer"},
       {"", "original", "Original"},
       {"opt.galaxy.friendlier_climates", "friendlier", "milder"}}}},
    {"Special finds",
     "Besondere Funde",
     "How many systems hold something special: wormholes, gold, gems, natives, artifacts and the like.",
     "Wie viele Systeme etwas Besonderes bergen: Wurmlöcher, Gold, Edelsteine, Eingeborene, Artefakte und "
     "Ähnliches.",
     "How many systems hold something special. A click takes the next step.",
     "Wie viele Systeme etwas Besonderes bergen. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.very_rare_specials", "very rare", "sehr selten"},
       {"opt.galaxy.rare_specials", "rare", "selten"},
       {"opt.galaxy.fewer_specials", "fewer", "weniger"},
       {"", "normal", "normal"},
       {"opt.galaxy.more_specials", "more", "mehr"},
       {"opt.galaxy.lots_of_specials", "lots", "viele"},
       {"opt.galaxy.abundant_specials", "abundant", "im Überfluss"}}},
     7},
    {"No space monsters",
     "Keine Weltraummonster",
     "No planet is guarded by a space monster. While this is on, the next row has no meaning. The guardian of "
     "Orion stays.",
     "Kein Weltraummonster bewacht einen Planeten. Solange das an ist, hat die nächste Zeile keine Bedeutung. "
     "Der Wächter von Orion bleibt.",
     "No space monster guards a planet.",
     "Kein Weltraummonster bewacht einen Planeten.",
     {{{"", "off", "aus"}, {"opt.galaxy.no_space_monsters", "on", "an"}}},
     2},
    {"Space monsters",
     "Weltraummonster",
     "How many monsters guard planets. Their number also depends on the difficulty. A guarded planet is large "
     "and rich, so more monsters mean more good planets, too.",
     "Wie viele Monster Planeten bewachen. Ihre Zahl hängt auch von der Schwierigkeit ab. Ein bewachter "
     "Planet ist groß und reich: Mehr Monster heißt auch mehr gute Planeten.",
     "How many space monsters guard planets. A click takes the next step.",
     "Wie viele Weltraummonster Planeten bewachen. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.very_rare_space_monsters", "very rare", "sehr selten"},
       {"opt.galaxy.rare_space_monsters", "rare", "selten"},
       {"opt.galaxy.fewer_space_monsters", "fewer", "weniger"},
       {"", "normal", "normal"},
       {"opt.galaxy.more_space_monsters", "more", "mehr"},
       {"opt.galaxy.lots_of_space_monsters", "lots", "viele"},
       {"opt.galaxy.abundant_space_monsters", "abundant", "im Überfluss"}}},
     7},
    {"Home systems",
     "Heimatsysteme",
     "How many planets every home system is sure to have. In the original it can be only one. With the bug fix "
     "\"Guaranteed planets in home systems\" there are at least two.",
     "Wie viele Planeten jedes Heimatsystem sicher hat. Im Original kann es nur einer sein. Mit der Korrektur "
     "\"Garantierte Planeten in Heimatsystemen\" sind es mindestens zwei.",
     "How many planets a home system has. A click takes the next step.",
     "Wie viele Planeten ein Heimatsystem hat. Ein Klick nimmt die nächste Stufe.",
     {{{"", "original", "Original"},
       {"opt.galaxy.richer_home_systems", "4 planets", "4 Planeten"},
       {"opt.galaxy.five_planet_homes", "5 planets", "5 Planeten"}}}},
    {"Home distance",
     "Abstand der Heimatsysteme",
     "How far apart the empires start. \"Farther\" counts only as far as the map has room for it.",
     "Wie weit die Reiche voneinander beginnen. \"Weiter\" gilt nur, soweit die Karte Platz dafür hat.",
     "How far apart the empires start. A click takes the next step.",
     "Wie weit auseinander die Reiche beginnen. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.closer_homes", "closer", "näher"},
       {"", "original", "Original"},
       {"opt.galaxy.farther_homes", "farther", "weiter"}}}},
    {"Stars (factor)",
     "Sterne (Faktor)",
     "How many times the stars of the original the galaxy has. With more stars the map grows, so they stand as "
     "far apart as before. With fewer it stays as large, so the ways are longer and fewer empires have room.",
     "Wie viel mal so viele Sterne wie im Original die Galaxie hat. Mit mehr Sternen wächst die Karte, die "
     "Abstände bleiben also gleich. Mit weniger bleibt sie so groß: Die Wege sind länger, und weniger "
     "Reiche haben Platz.",
     "How many times the stars of the original there are. A click takes the next step.",
     "Wie viel mal so viele Sterne wie im Original es gibt. Ein Klick nimmt die nächste Stufe.",
     {{{"opt.galaxy.half_stars", "0.5", "0,5"},
       {"opt.galaxy.three_quarter_stars", "0.75", "0,75"},
       {"", "1", "1"},
       {"opt.galaxy.quarter_more_stars", "1.25", "1,25"},
       {"opt.galaxy.half_more_stars", "1.5", "1,5"},
       {"opt.galaxy.three_quarters_more_stars", "1.75", "1,75"},
       {"opt.galaxy.double_stars", "2", "2"},
       {"opt.galaxy.triple_stars", "3", "3"}}},
     8},
    {"Galaxy shape",
     "Form der Galaxie",
     "A wide galaxy fills a wide window. It is larger and has more stars: nearly 1.5 times as many for 16:9, twice for "
     "21:9, 3 times for 32:9. The stars stand as far apart as before.",
     "Eine breite Galaxie füllt ein breites Fenster. Sie ist größer und hat mehr Sterne: knapp 1,5-mal so viele bei "
     "16:9, doppelt so viele bei 21:9, dreimal so viele bei 32:9. Ihre Abstände bleiben gleich.",
     "The window the galaxy is made for. A click takes the next step.",
     "Für welches Fenster die Galaxie gemacht ist. Ein Klick nimmt die nächste Stufe.",
     {{{"", "original", "Original"},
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

bool galaxy_setting_idle(const GalaxySetting& setting, const std::vector<std::string>& enabled) noexcept {
    return &setting == galaxy_setting_of("opt.galaxy.more_space_monsters") &&
           std::ranges::find(enabled, "opt.galaxy.no_space_monsters") != enabled.end();
}

std::size_t galaxy_setting_shown(const GalaxySetting& setting, const std::vector<std::string>& enabled) noexcept {
    return galaxy_setting_idle(setting, enabled) ? setting.original() : galaxy_setting_step(setting, enabled);
}

std::size_t next_galaxy_step(const GalaxySetting& setting, const std::vector<std::string>& enabled, int by, bool round,
                             const std::function<bool(std::string_view)>& open) {
    const std::size_t now = galaxy_setting_step(setting, enabled);
    const int count = static_cast<int>(setting.count);
    for (int n = 1; n < count; ++n) {
        int at = static_cast<int>(now) + n * by;
        if (at < 0 || at >= count) {
            if (!round) {
                break;
            }
            at = (at % count + count) % count;
        }
        const std::string_view id = setting.steps.at(static_cast<std::size_t>(at)).id;
        if (id.empty() || !open || open(id)) {
            return static_cast<std::size_t>(at);
        }
    }
    return now;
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
