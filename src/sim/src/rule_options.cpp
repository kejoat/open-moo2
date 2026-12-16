// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/rule_options.hpp"

#include <algorithm>
#include <array>
#include <format>

namespace openmoo2::sim {
namespace {

constexpr auto F = RuleOptionKind::fix;
constexpr auto O = RuleOptionKind::opt;

// Sorted by id. Every entry is a stub (implemented = false) until the Classic behaviour it changes is verified in the
// running original and the rule is written (ADR 0006). Source of the list: open-decisions 0.1 (owner, 2026-12-15).
constexpr std::array<RuleOptionDef, 15> kRegistry{{
    {"fix.colony.landing-ship-reuse", F, true, false, "Landing ship cannot be reused",
     "Gelandetes Schiff nicht wiederverwendbar",
     "1.31: a colony or outpost ship that was used for a landing can be used again at two sites. Fix: it is used up.",
     "1.31: Ein Kolonie- oder Außenpostenschiff, das für eine Landung genutzt wurde, kann an zwei "
     "Stellen erneut genutzt werden. Fix: Es ist verbraucht."},
    {"fix.economy.cancel-repeat-refund", F, true, false, "No money from cancelled repeat builds",
     "Kein Geld aus abgebrochenen Wiederholungsbauten",
     "1.31: cancelling a bought repeating build item turns the money into production. Fix: no production from it.",
     "1.31: Wird ein gekauftes, sich wiederholendes Bauprojekt abgebrochen, wird das Geld zu Produktion. Fix: keine "
     "Produktion daraus."},
    {"fix.galaxy.home-planet-minimum", F, false, false, "Guaranteed planets in home systems",
     "Garantierte Planeten in Heimatsystemen",
     "1.31: a home system gets planets in at most 3 attempts, so it can end up with fewer than 2. Fix: repeat until "
     "at least 2. Changes the galaxy of every game.",
     "1.31: Ein Heimatsystem bekommt Planeten in höchstens 3 Versuchen und kann weniger als 2 haben. Fix: "
     "wiederholen, bis es mindestens 2 sind. Ändert die Galaxie jedes Spiels."},
    {"fix.galaxy.special-claim-keeps-specials", F, true, false, "Claiming a special keeps other specials",
     "Beanspruchte Besonderheit löscht keine anderen",
     "1.31: claiming a system's special wipes the specials of its planets. Fix: they stay.",
     "1.31: Wer die Besonderheit eines Systems beansprucht, löscht die Besonderheiten seiner Planeten. Fix: "
     "sie bleiben."},
    {"fix.turn.economy-before-colony", F, false, false, "Empire economy before colonies",
     "Imperiumswirtschaft vor den Kolonien",
     "1.31: each empire's money is booked after its colonies are calculated, so new costs are free in their first "
     "turn. Fix: the economy step runs first. Changes the turn results of every game.",
     "1.31: Das Geld jedes Imperiums wird nach der Berechnung der Kolonien gebucht, neue Kosten fallen im ersten Zug "
     "nicht an. Fix: Der Wirtschaftsschritt läuft zuerst. Ändert die Zugergebnisse jedes Spiels."},
    {"fix.ui.custom-race-picture-after-escape", F, true, false, "Custom race picture after Escape",
     "Eigenes Volksbild nach Escape",
     "1.31: leaving the custom race picture choice with Escape shows the wrong picture. Fix: the chosen picture stays.",
     "1.31: Wird die Bildwahl des eigenen Volkes mit Escape verlassen, erscheint ein falsches Bild. Fix: Das "
     "gewählte Bild bleibt."},
    {"fix.ui.fleet-screen-crash-guard", F, true, false, "Fleet screen crash guard", "Absturzschutz im Flottenbild",
     "1.31: the fleet screen can crash on some fleets. Fix: the offending reads are guarded.",
     "1.31: Das Flottenbild kann bei manchen Flotten abstürzen. Fix: Die betroffenen Zugriffe sind gesichert."},
    {"fix.ui.modem-info-button-disabled", F, true, false, "Modem info button disabled",
     "Modem-Info-Schaltfläche gesperrt",
     "1.31: the modem info button is active although modem play does not exist in the remake. Fix: disabled.",
     "1.31: Die Modem-Info-Schaltfläche ist aktiv, obwohl es Modemspiel nicht gibt. Fix: gesperrt."},
    {"fix.ui.no-false-vesa-message", F, true, false, "No false graphics-mode message",
     "Keine falsche Grafikmodus-Meldung",
     "1.31: a graphics-mode warning can appear although the mode works. Fix: the warning is only shown when needed.",
     "1.31: Eine Grafikmodus-Warnung kann erscheinen, obwohl der Modus funktioniert. Fix: Sie erscheint nur, wenn "
     "nötig."},
    {"fix.ui.no-last-race-button-multiplayer", F, true, false, "No last-race button in multiplayer",
     "Kein Letztes-Volk-Knopf im Mehrspieler",
     "1.31: the last-race button is offered in multiplayer games. Fix: it is not offered there.",
     "1.31: Der Knopf für das zuletzt gespielte Volk wird im Mehrspielerspiel angeboten. Fix: nicht dort."},
    {"fix.ui.redraw-bounds-checks", F, true, false, "Redraw bounds checks", "Grenzprüfungen beim Neuzeichnen",
     "1.31: 14 redraw routines do not check their bounds and can draw outside the screen. Fix: they are checked.",
     "1.31: 14 Zeichenroutinen prüfen ihre Grenzen nicht und können außerhalb des Bildschirms "
     "zeichnen. Fix: Sie werden geprüft."},
    {"opt.combat.special-destroys-with-initiative", O, true, false, "Destroying specials with ship initiative",
     "Zerstörende Spezialwaffen mit Schiffsinitiative",
     "1.31: with ship initiative on, a ship-destroying special weapon only holds the target. Option: it destroys it.",
     "1.31: Mit Schiffsinitiative hält eine schiffszerstörende Spezialwaffe das Ziel nur fest. Option: "
     "Sie zerstört es."},
    {"opt.newgame.extra-tech-age-and-cluster-size", O, true, false, "Extra start tech age and galaxy size",
     "Zusätzliches Starttechzeitalter und Galaxiegröße",
     "1.31 has the start tech ages and galaxy sizes of the original list. Option: one more tech age and one more "
     "(cluster) galaxy size on the new game screen.",
     "1.31 kennt die Starttechzeitalter und Galaxiegrößen der Originalliste. Option: ein weiteres "
     "Zeitalter und eine weitere (Haufen-)Galaxiegröße im Neues-Spiel-Bild."},
    {"opt.tech.cloak-expires-for-all-players", O, true, false, "Cloaking wears off for every player",
     "Tarnung lässt für jeden Spieler nach",
     "1.31: a cloaking technology wears off only for player 0. Option: it wears off for every player.",
     "1.31: Eine Tarntechnologie lässt nur für Spieler 0 nach. Option: Sie lässt für jeden "
     "Spieler nach."},
    {"opt.view.cloaked-ships-stay-hidden", O, true, false, "Cloaked ships stay hidden on the map",
     "Getarnte Schiffe bleiben auf der Karte verborgen",
     "1.31: cloaked, stealthy or phased ships can show on the galaxy map. Option: they stay hidden.",
     "1.31: Getarnte, unauffällige oder phasenverschobene Schiffe können auf der Galaxiekarte "
     "erscheinen. Option: Sie bleiben verborgen."},
}};

std::vector<std::string> collect(std::span<const RuleOptionDef> registry, RuleMode mode, bool recommended_only) {
    std::vector<std::string> out;
    for (const RuleOptionDef& d : registry) {
        if (!selectable_in(d, mode)) {
            continue;
        }
        // Classic Recommended needs the flag; Remake Recommended = all (the owner has removed none).
        if (recommended_only && mode == RuleMode::classic && !d.recommended) {
            continue;
        }
        out.emplace_back(d.id);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool word_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
}

// "<fix|opt>.<area>.<name>", each part non-empty words of [a-z0-9-].
bool id_syntax_ok(std::string_view id, RuleOptionKind kind) noexcept {
    const std::string_view prefix = kind == RuleOptionKind::fix ? "fix." : "opt.";
    if (!id.starts_with(prefix)) {
        return false;
    }
    const std::string_view rest = id.substr(prefix.size());
    const std::size_t dot = rest.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) {
        return false;
    }
    return std::all_of(rest.begin(), rest.end(), [](char c) { return c == '.' || word_char(c); }) &&
           rest.find('.', dot + 1) == std::string_view::npos;
}

}  // namespace

std::span<const RuleOptionDef> rule_option_registry() noexcept {
    return kRegistry;
}

const RuleOptionDef* find_rule_option(std::span<const RuleOptionDef> registry, std::string_view id) noexcept {
    for (const RuleOptionDef& d : registry) {
        if (d.id == id) {
            return &d;
        }
    }
    return nullptr;
}

bool available_in(const RuleOptionDef& def, RuleMode mode) noexcept {
    return def.kind == RuleOptionKind::fix || mode == RuleMode::remake;
}

bool selectable_in(const RuleOptionDef& def, RuleMode mode) noexcept {
    return def.implemented && available_in(def, mode);
}

std::string_view to_string(RulePreset preset) noexcept {
    switch (preset) {
        case RulePreset::none:
            return "none";
        case RulePreset::all:
            return "all";
        case RulePreset::recommended:
            return "recommended";
        case RulePreset::custom:
            return "custom";
    }
    return "custom";
}

std::vector<std::string> preset_options(std::span<const RuleOptionDef> registry, RuleMode mode, RulePreset preset) {
    switch (preset) {
        case RulePreset::none:
        case RulePreset::custom:
            return {};
        case RulePreset::all:
            return collect(registry, mode, false);
        case RulePreset::recommended:
            return collect(registry, mode, true);
    }
    return {};
}

RulePreset detect_preset(std::span<const RuleOptionDef> registry, RuleMode mode,
                         const std::vector<std::string>& enabled) {
    std::vector<std::string> sorted = enabled;
    std::sort(sorted.begin(), sorted.end());
    if (sorted.empty()) {
        return RulePreset::none;
    }
    // Recommended first: it is the default, and equals "all" whenever every option is recommended.
    if (sorted == preset_options(registry, mode, RulePreset::recommended)) {
        return RulePreset::recommended;
    }
    if (mode == RuleMode::classic && sorted == preset_options(registry, mode, RulePreset::all)) {
        return RulePreset::all;
    }
    return RulePreset::custom;
}

Expected<std::vector<std::string>, std::string> validate_rule_options(std::span<const RuleOptionDef> registry,
                                                                      RuleMode mode, std::vector<std::string> enabled) {
    std::sort(enabled.begin(), enabled.end());
    const char* const mode_name = mode == RuleMode::classic ? "Classic" : "Remake";
    for (std::size_t i = 0; i < enabled.size(); ++i) {
        const std::string& id = enabled[i];
        if (i > 0 && id == enabled[i - 1]) {
            return Unexpected<std::string>{std::format("rule option \"{}\" is listed twice", id)};
        }
        const RuleOptionDef* d = find_rule_option(registry, id);
        if (d == nullptr) {
            return Unexpected<std::string>{std::format("unknown rule option \"{}\"", id)};
        }
        if (!available_in(*d, mode)) {
            return Unexpected<std::string>{
                std::format("rule option \"{}\" is a rule change and is not offered in {} mode", id, mode_name)};
        }
        if (!d->implemented) {
            return Unexpected<std::string>{
                std::format("rule option \"{}\" is not implemented yet and cannot be enabled", id)};
        }
    }
    return enabled;
}

std::string check_registry(std::span<const RuleOptionDef> registry) {
    for (std::size_t i = 0; i < registry.size(); ++i) {
        const RuleOptionDef& d = registry[i];
        if (!id_syntax_ok(d.id, d.kind)) {
            return std::format("option id \"{}\" does not match its kind or the id syntax", d.id);
        }
        if (i > 0 && !(registry[i - 1].id < d.id)) {
            return std::format("option id \"{}\" is not sorted after \"{}\" or is a duplicate", d.id,
                               registry[i - 1].id);
        }
        if (d.name_en.empty() || d.name_de.empty() || d.help_en.empty() || d.help_de.empty()) {
            return std::format("option \"{}\" lacks a name or help text", d.id);
        }
    }
    return {};
}

}  // namespace openmoo2::sim
