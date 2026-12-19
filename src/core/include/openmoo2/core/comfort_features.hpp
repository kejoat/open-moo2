// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The comforts of a modern remake (#234, docs/design/comfort-features.md): keys, jumps, quick save, warnings, wheel,
// tooltips. They never change a rule, a random draw or what a save holds. Modern only; Classic switches all off.
// The tables below are the one list of the switches: the settings file and the settings page are built from them.
#include <array>
#include <string_view>

namespace openmoo2 {

inline constexpr int kAutosaveSlotsMin = 1;
inline constexpr int kAutosaveSlotsMax = 10;

struct ComfortFeatures {
    // On by default: nothing looks or happens differently until the player presses the key or turns the wheel.
    bool screen_keys = true;  // keys for every main screen, F1 = the list of keys
    bool idle_keys = true;    // jump to the next colony that builds nothing / the next fleet without orders
    bool quick_save = true;   // F5 saves, F9 loads
    bool wheel_lists = true;  // the mouse wheel scrolls the lists
    // Off by default: they show something the player did not ask for.
    bool turn_warning = false;  // a question before ending a turn with idle colonies or without a research project
    bool tooltips = false;      // a short explanation when the pointer rests on a picture without a text
    int autosave_slots = 1;     // how many files "auto-save every turn" keeps (1 = the last turn only)

    // Every comfort off: what Classic uses.
    [[nodiscard]] static constexpr ComfortFeatures none() noexcept {
        return {.screen_keys = false,
                .idle_keys = false,
                .quick_save = false,
                .wheel_lists = false,
                .turn_warning = false,
                .tooltips = false,
                .autosave_slots = kAutosaveSlotsMin};
    }
    friend bool operator==(const ComfortFeatures&, const ComfortFeatures&) = default;
};

// One switch: its key in the settings file, the value it stands for and its texts (UTF-8).
struct ComfortFlag {
    std::string_view key;
    bool ComfortFeatures::* member;
    std::string_view english;
    std::string_view german;
    std::string_view help_english;  // one sentence for the settings page; also the comment in the settings file
    std::string_view help_german;
};

inline constexpr std::array<ComfortFlag, 6> kComfortFlags{{
    {"keys_screens", &ComfortFeatures::screen_keys, "Keys for every screen", "Tasten für alle Schirme",
     "A key for every main screen; F1 shows the list of keys.",
     "Eine Taste für jeden Hauptschirm; F1 zeigt die Liste der Tasten."},
    {"keys_idle", &ComfortFeatures::idle_keys, "Keys for idle colonies and fleets",
     "Tasten für Kolonien und Flotten ohne Auftrag",
     "Tab: the next colony that builds nothing. Shift + Tab: the next fleet without orders.",
     "Tab: nächste Kolonie ohne Bauauftrag. Umschalt + Tab: nächste Flotte ohne Befehl."},
    {"quick_save", &ComfortFeatures::quick_save, "Quick save and quick load", "Sofort speichern und laden",
     "F5 saves the game at once, F9 loads that save.", "F5 speichert sofort, F9 lädt diesen Spielstand."},
    {"wheel_lists", &ComfortFeatures::wheel_lists, "Mouse wheel scrolls lists", "Mausrad blättert in Listen",
     "The mouse wheel scrolls every list.", "Das Mausrad blättert in jeder Liste."},
    {"turn_warning", &ComfortFeatures::turn_warning, "Ask before a forgotten order", "Frage bei vergessenem Auftrag",
     "Ask before a turn ends while a colony builds nothing or no research is chosen.",
     "Fragt vor dem Ende des Spielzugs nach, wenn eine Kolonie nichts baut oder nichts erforscht wird."},
    {"tooltips", &ComfortFeatures::tooltips, "Tooltips", "Kurzhilfen",
     "Explain a picture without a text when the pointer rests on it.",
     "Erklärt Bilder ohne Text, sobald der Mauszeiger darauf ruht."},
}};

}  // namespace openmoo2
