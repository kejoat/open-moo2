// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The lists of keys of the campaign editor (editor_keys.hpp).
#include "openmoo2/ui/editor_keys.hpp"

#include <array>

#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_check.hpp"
#include "openmoo2/ui/editor_rules.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/editor_texts.hpp"

namespace openmoo2::ui {
namespace {

// "editor" names no action: the player's own keys change none of these (KeyHelp::action). Only the key of this list can
// be moved.
constexpr std::array<KeyHelp, 12> kGuide{{
    {"F1", "F1", "This list", "Diese Liste", nullptr, "help"},
    {"Right click", "Rechtsklick", "Explains almost everything", "Erklärt fast alles", nullptr, "editor"},
    {"Page Down / Up", "Bild ab / auf", "To the next page / the one before", "Zur nächsten / vorigen Seite", nullptr,
     "editor"},
    {"Tab", "Tab", "To the next part, with Shift back", "Zum nächsten Teil, mit Umschalt zurück", nullptr, "editor"},
    {"Arrows, Enter", "Pfeile, Enter", "Go to a button and press it", "Zu einem Knopf gehen, drücken", nullptr,
     "editor"},
    {"Arrows, Enter", "Pfeile, Enter", "On the galaxy: choose a star", "In der Galaxie: Stern wählen", nullptr,
     "editor"},
    {"Left / Right", "Links / Rechts", "In a goal: another value", "In einem Ziel: ein anderer Wert", nullptr,
     "editor"},
    {"0 to 9", "0 bis 9", "In a goal: type its number", "In einem Ziel: die Zahl tippen", nullptr, "editor"},
    {"Del", "Entf", "In a goal: remove it", "In einem Ziel: es entfernen", nullptr, "editor"},
    {"Ctrl + Z / Y", "Strg + Z / Y", "Undo / do it again", "Rückgängig / wieder tun", nullptr, "editor"},
    {"Text fields", "Textfelder", "Take every character you type", "Nehmen jedes getippte Zeichen", nullptr, "editor"},
    {"Esc", "Esc", "Back", "Zurück", nullptr, "editor"},
}};
constexpr std::array<KeyHelp, 15> kConsole{{
    {"F1", "F1", "This list", "Diese Liste", nullptr, "help"},
    {"Right click", "Rechtsklick", "Explains almost everything", "Erklärt fast alles", nullptr, "editor"},
    {"Page Down / Up", "Bild ab / auf", "Map, goals, words in turn", "Karte, Ziele, Text reihum", nullptr, "editor"},
    {"Tab", "Tab", "To the next part, with Shift back", "Zum nächsten Teil, mit Umschalt zurück", nullptr, "editor"},
    {"Arrows, Enter", "Pfeile, Enter", "Go to a button and press it", "Zu einem Knopf gehen, drücken", nullptr,
     "editor"},
    {"Arrows, Enter", "Pfeile, Enter", "On the galaxy: choose a star", "In der Galaxie: Stern wählen", nullptr,
     "editor"},
    {"Left / Right", "Links / Rechts", "In a goal: another value", "In einem Ziel: ein anderer Wert", nullptr,
     "editor"},
    {"0 to 9", "0 bis 9", "In a goal: type its number", "In einem Ziel: die Zahl tippen", nullptr, "editor"},
    {"Del", "Entf", "In a goal: remove it", "In einem Ziel: es entfernen", nullptr, "editor"},
    {"F6", "F6", "All texts, in two languages", "Alle Texte, in zwei Sprachen", nullptr, "editor"},
    {"F7", "F7", "All that is wrong or missing", "Alles, was falsch ist oder fehlt", nullptr, "editor"},
    {"Ctrl + Z / Y", "Strg + Z / Y", "Undo / do it again", "Rückgängig / wieder tun", nullptr, "editor"},
    {"Ctrl and + / -", "Strg und + / -", "Everything larger / smaller", "Alles größer / kleiner", nullptr, "editor"},
    {"Text fields", "Textfelder", "Take every character you type", "Nehmen jedes getippte Zeichen", nullptr, "editor"},
    {"Esc", "Esc", "Back", "Zurück", nullptr, "editor"},
}};
constexpr std::array<KeyHelp, 16> kChart{{
    {"F1", "F1", "This list", "Diese Liste", nullptr, "help"},
    {"Right click", "Rechtsklick", "Explains almost everything", "Erklärt fast alles", nullptr, "editor"},
    {"Arrows, Enter", "Pfeile, Enter", "From station to station, open it", "Von Station zu Station, öffnen", nullptr,
     "editor"},
    {"M  S  C  E", "M  S  C  E", "Add map, scene, choice, ending", "Dazu: Karte, Szene, Wahl, Ende", nullptr, "editor"},
    {"Del", "Entf", "Remove the chosen station", "Die gewählte Station entfernen", nullptr, "editor"},
    {"+ / -", "+ / -", "Larger / smaller cards", "Größere / kleinere Bilder", nullptr, "editor"},
    {"Page Down / Up", "Bild ab / auf", "Picture, station, campaign in turn", "Bild, Station, Kampagne reihum", nullptr,
     "editor"},
    {"Tab", "Tab", "To the next part, with Shift back", "Zum nächsten Teil, mit Umschalt zurück", nullptr, "editor"},
    {"F5", "F5", "Play it", "Spielen", nullptr, "editor"},
    {"F6", "F6", "All texts, in two languages", "Alle Texte, in zwei Sprachen", nullptr, "editor"},
    {"F7", "F7", "All that is wrong or missing", "Alles, was falsch ist oder fehlt", nullptr, "editor"},
    {"F8", "F8", "To the next thing that is missing", "Zum Nächsten, was noch fehlt", nullptr, "editor"},
    {"Ctrl + Z / Y", "Strg + Z / Y", "Undo / do it again", "Rückgängig / wieder tun", nullptr, "editor"},
    {"Ctrl and + / -", "Strg und + / -", "Everything larger / smaller", "Alles größer / kleiner", nullptr, "editor"},
    {"Text fields", "Textfelder", "Take every character you type", "Nehmen jedes getippte Zeichen", nullptr, "editor"},
    {"Esc", "Esc", "Back", "Zurück", nullptr, "editor"},
}};
constexpr std::array<KeyHelp, 22> kRules{{
    {"F1", "F1", "This list", "Diese Liste", nullptr, "help"},
    {"Right click", "Rechtsklick", "Explains almost everything", "Erklärt fast alles", nullptr, "editor"},
    {"Up / Down", "Auf / Ab", "In the list: the goals and events", "In der Liste: Ziele, Ereignisse", nullptr,
     "editor"},
    {"Home / End", "Pos1 / Ende", "In the list: to the first / last", "In der Liste: ganz nach oben / unten", nullptr,
     "editor"},
    {"Enter", "Enter", "From the list to its sentence", "Von der Liste zum Satz", nullptr, "editor"},
    {"Left / Right", "Links / Rechts", "In a sentence: another value", "Im Satz: ein anderer Wert", nullptr, "editor"},
    {"0 to 9", "0 bis 9", "In a sentence: type a number", "Im Satz: eine Zahl tippen", nullptr, "editor"},
    {"Del", "Entf", "Remove what is chosen", "Entfernen, was gewählt ist", nullptr, "editor"},
    {"Alt + Up / Down", "Alt + Auf / Ab", "Extended: move a line", "Erweitert: Zeile verschieben", nullptr, "editor"},
    {"Left / Right", "Links / Rechts", "Time line: from mark to mark", "Zeitleiste: von Zeichen zu Zeichen", nullptr,
     "editor"},
    {"+ / -", "+ / -", "Time line: move the event", "Zeitleiste: Ereignis verschieben", nullptr, "editor"},
    {"Arrows, Enter", "Pfeile, Enter", "On the galaxy: choose a star", "In der Galaxie: Stern wählen", nullptr,
     "editor"},
    {"Page Down / Up", "Bild ab / auf", "Small window: map, list, sentence", "Kleines Fenster: Karte, Liste, Satz",
     nullptr, "editor"},
    {"Tab", "Tab", "To the next part, with Shift back", "Zum nächsten Teil, mit Umschalt zurück", nullptr, "editor"},
    {"F5", "F5", "Play it", "Spielen", nullptr, "editor"},
    {"F6", "F6", "All texts, in two languages", "Alle Texte, in zwei Sprachen", nullptr, "editor"},
    {"F7", "F7", "All that is wrong or missing", "Alles, was falsch ist oder fehlt", nullptr, "editor"},
    {"F8", "F8", "To the next thing that is missing", "Zum Nächsten, was noch fehlt", nullptr, "editor"},
    {"Ctrl + Z / Y", "Strg + Z / Y", "Undo / do it again", "Rückgängig / wieder tun", nullptr, "editor"},
    {"Ctrl and + / -", "Strg und + / -", "Everything larger / smaller", "Alles größer / kleiner", nullptr, "editor"},
    {"Text fields", "Textfelder", "Take every character you type", "Nehmen jedes getippte Zeichen", nullptr, "editor"},
    {"Esc", "Esc", "Back", "Zurück", nullptr, "editor"},
}};

constexpr std::array<KeyHelp, 13> kCheck{{
    {"F1", "F1", "This list", "Diese Liste", nullptr, "help"},
    {"Right click", "Rechtsklick", "Explains almost everything", "Erklärt fast alles", nullptr, "editor"},
    {"Up / Down", "Auf / Ab", "To the line above / below", "Zur Zeile darüber / darunter", nullptr, "editor"},
    {"Page Down / Up", "Bild ab / auf", "Several lines at once", "Mehrere Zeilen auf einmal", nullptr, "editor"},
    {"Home / End", "Pos1 / Ende", "To the first / last line", "Ganz nach oben / unten", nullptr, "editor"},
    {"Enter", "Enter", "Shows where to change it", "Zeigt, wo sich das ändern lässt", nullptr, "editor"},
    {"Tab", "Tab", "To the next part, with Shift back", "Zum nächsten Teil, mit Umschalt zurück", nullptr, "editor"},
    {"F5", "F5", "Play it", "Spielen", nullptr, "editor"},
    {"F6", "F6", "All texts, in two languages", "Alle Texte, in zwei Sprachen", nullptr, "editor"},
    {"F8", "F8", "To the next line, round the end", "Zur nächsten Zeile, reihum", nullptr, "editor"},
    {"Ctrl + Z / Y", "Strg + Z / Y", "Undo / do it again", "Rückgängig / wieder tun", nullptr, "editor"},
    {"Ctrl and + / -", "Strg und + / -", "Everything larger / smaller", "Alles größer / kleiner", nullptr, "editor"},
    {"Esc", "Esc", "Back", "Zurück", nullptr, "editor"},
}};

constexpr std::array<KeyHelp, 14> kTexts{{
    {"F1", "F1", "This list", "Diese Liste", nullptr, "help"},
    {"Right click", "Rechtsklick", "Explains almost everything", "Erklärt fast alles", nullptr, "editor"},
    {"Up / Down", "Auf / Ab", "In the list: the text above / below", "In der Liste: Text darüber / darunter", nullptr,
     "editor"},
    {"Page Down / Up", "Bild ab / auf", "Several texts at once", "Mehrere Texte auf einmal", nullptr, "editor"},
    {"Enter", "Enter", "In the list: write the translation", "In der Liste: Übersetzung schreiben", nullptr, "editor"},
    {"Tab", "Tab", "In a translation: to the next text", "In einer Übersetzung: zum nächsten Text", nullptr, "editor"},
    {"Shift + Enter", "Umschalt + Enter", "In a text: a new line", "In einem Text: eine neue Zeile", nullptr, "editor"},
    {"F5", "F5", "Play it", "Spielen", nullptr, "editor"},
    {"F7", "F7", "All that is wrong or missing", "Alles, was falsch ist oder fehlt", nullptr, "editor"},
    {"F8", "F8", "To the next text that is missing", "Zum nächsten Text, der fehlt", nullptr, "editor"},
    {"Ctrl + Z / Y", "Strg + Z / Y", "Undo / do it again", "Rückgängig / wieder tun", nullptr, "editor"},
    {"Ctrl and + / -", "Strg und + / -", "Everything larger / smaller", "Alles größer / kleiner", nullptr, "editor"},
    {"Text fields", "Textfelder", "Take every character you type", "Nehmen jedes getippte Zeichen", nullptr, "editor"},
    {"Esc", "Esc", "Out of a text, then back", "Aus einem Text, dann zurück", nullptr, "editor"},
}};

}  // namespace

std::span<const KeyHelp> editor_key_help(EditorKeys page) noexcept {
    switch (page) {
        case EditorKeys::guide:
            return kGuide;
        case EditorKeys::console:
            return kConsole;
        case EditorKeys::chart:
            return kChart;
        case EditorKeys::check:
            return kCheck;
        case EditorKeys::texts:
            return kTexts;
        case EditorKeys::rules:
            break;
    }
    return kRules;
}

std::span<const KeyHelp> editor_keys_of(const Screen& screen) noexcept {
    if (dynamic_cast<const ChartScreen*>(&screen) != nullptr) {
        return kChart;
    }
    if (dynamic_cast<const MapRulesScreen*>(&screen) != nullptr) {
        return kRules;
    }
    if (dynamic_cast<const CheckScreen*>(&screen) != nullptr) {
        return kCheck;
    }
    if (dynamic_cast<const TextsScreen*>(&screen) != nullptr) {
        return kTexts;
    }
    if (dynamic_cast<const EditorScreen*>(&screen) != nullptr) {  // the large page is the one with a wide canvas
        return editor_key_help(screen.wide() ? EditorKeys::console : EditorKeys::guide);
    }
    return {};
}

}  // namespace openmoo2::ui
