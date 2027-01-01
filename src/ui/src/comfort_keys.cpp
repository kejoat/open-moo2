// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/comfort_keys.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/mod_panels.hpp"

namespace openmoo2::ui {
namespace {

// Which screens the extra keys work on.
constexpr std::string_view kMap = "galaxy-map";

constexpr std::array<std::string_view, 11> kMainScreens{
    "galaxy-map",  "colonies-list", "planets-list",      "fleets", "leaders", "races", "colony",
    "fleet-panel", "research-box",  "star-system-popup", "info"};

// Screens where F1 has no effect: the list itself, the settings, their help boxes and what plays by itself.
constexpr std::array<std::string_view, 9> kNoHelp{"video",        "event-clip", "settings",    "help-box", "key-help",
                                                  "turn-battles", "run-turns",  "message-log", "key-page"};

// Screens where F5 stays an ordinary key: a film, which every key skips, turns that follow each other, which every key
// stops, the page that asks for a key, the menu without a game, and the campaign editor, where it plays (#2446).
constexpr std::array<std::string_view, 7> kNoSave{"video",    "event-clip", "run-turns", "turn-note",
                                                  "key-page", "main-menu",  kEditorName};

// The original has no wheel: with the switch off, and so in Classic, it does nothing on any of its screens.
// Not the fleet panel: beside it the wheel zooms the map, so it asks the switch itself (FleetPanelHooks, #1584).
constexpr std::array<std::string_view, 12> kWheelLists{
    "colonies-list", "planets-list", "fleets", "refit-ships",     "info",         "ship-design",
    "tactical",      "leaders",      "report", "colony-send-box", "turn-summary", "races"};

// A letter and what it does.
struct LetterKey {
    char letter;
    ComfortAction action;
};
// The first letters of the map's own buttons; S (science) opens the research box, which is a picture without a letter.
constexpr std::array<LetterKey, 8> kMapLetters{{{'c', ComfortAction::colonies},
                                                {'p', ComfortAction::planets},
                                                {'f', ComfortAction::fleets},
                                                {'l', ComfortAction::leaders},
                                                {'r', ComfortAction::races},
                                                {'i', ComfortAction::info},
                                                {'s', ComfortAction::research},
                                                {'t', ComfortAction::end_turn}}};

// The ships of a fleet, on the fleet panel and the fleets screen, whose own keys come first (A marks all there too).
constexpr std::string_view kFleetPanel = "fleet-panel", kFleets = "fleets";
constexpr std::array<LetterKey, 5> kFleetLetters{{{'a', ComfortAction::mark_all},
                                                  {'n', ComfortAction::mark_none},
                                                  {'w', ComfortAction::mark_armed},
                                                  {'k', ComfortAction::mark_class},
                                                  {'o', ComfortAction::same_destination}}};

// The list behind F1.
constexpr std::array<KeyHelp, 64> kHelp{{
    {"F1", "F1", "This list", "Diese Liste", &ComfortFeatures::screen_keys},
    {"Right click", "Rechtsklick", "Explains almost everything", "Erklärt fast alles", nullptr},
    {"C  or  F2", "C  oder  F2", "Colonies", "Kolonien", &ComfortFeatures::screen_keys},
    {"P  or  F3", "P  oder  F3", "Planets", "Planeten", &ComfortFeatures::screen_keys},
    {"F  or  F4", "F  oder  F4", "Fleets", "Flotten", &ComfortFeatures::screen_keys},
    {"L  or  F6", "L  oder  F6", "Leaders", "Anführer", &ComfortFeatures::screen_keys},
    {"R  or  F7", "R  oder  F7", "Races", "Völker", &ComfortFeatures::screen_keys},
    {"I", "I", "Information", "Informationen", &ComfortFeatures::screen_keys},
    {"S  or  F8", "S  oder  F8", "Research", "Forschung", &ComfortFeatures::screen_keys},
    {"D", "D", "Ship design", "Schiffsentwurf", nullptr},
    {"T", "T", "End the turn", "Spielzug beenden", &ComfortFeatures::screen_keys},
    {"M", "M", "Message log", "Meldungsprotokoll", &ComfortFeatures::message_log},
    {"Shift + T", "Umschalt + T", "Run turns", "Spielzüge durchlaufen", &ComfortFeatures::run_turns},
    {"J", "J", "Find by name", "Nach Namen suchen", &ComfortFeatures::find_by_name},
    {"B", "B", "Your notes; in a star box, its note", "Notizen; im Sternfenster die des Sterns",
     &ComfortFeatures::map_notes},
    {"U", "U", "Take back the last order", "Letzten Befehl zurücknehmen", &ComfortFeatures::undo_orders},
    {"V", "V", "Watch the game again and go back", "Spiel noch einmal ansehen und zurück", &ComfortFeatures::replays},
    {"H", "H", "Encyclopedia", "Enzyklopädie", &ComfortFeatures::encyclopedia},
    {"X", "X", "Pages of the mods in this game", "Seiten der Mods in diesem Spiel", &ComfortFeatures::screen_keys,
     kModPagesKeyLine},
    {"Shift + X", "Umschalt + X", "Panels of the mods beside the screen", "Tafeln der Mods neben dem Bildschirm",
     &ComfortFeatures::screen_keys, kModPanelsKeyLine},
    {"G", "G", "Save, load, settings, quit", "Speichern, laden, Einstellungen, Ende", nullptr},
    {"N", "N", "Next colony that builds nothing", "Nächste Kolonie ohne Bauauftrag", &ComfortFeatures::idle_keys,
     "next_colony"},
    {"Shift + N", "Umschalt + N", "Next fleet without orders", "Nächste Flotte ohne Befehl",
     &ComfortFeatures::idle_keys, "next_fleet"},
    {"A / N", "A / N", "Fleet: mark all / none", "Flotte: alle / keine", &ComfortFeatures::fleet_keys},
    {"W / K", "W / K", "Fleet: armed / one class", "Flotte: kampffähige / eine Klasse", &ComfortFeatures::fleet_keys},
    {"O", "O", "Fleet: to the last destination", "Flotte: zum letzten Ziel", &ComfortFeatures::fleet_keys},
    {"E", "E", "Fleet: explore by itself", "Flotte: selbst erkunden", &ComfortFeatures::scouts},
    {"F", "F", "Ship design: fill this ship", "Schiffsentwurf: dieses Schiff füllen", &ComfortFeatures::design_fill,
     "design_fill"},
    {"1 to 5", "1 bis 5", "Ship design: show this design", "Schiffsentwurf: diesen Entwurf zeigen", nullptr,
     "design_slots"},  // keys nobody can change, as those of the campaign's goals
    {"Shift + D", "Umschalt + D", "Build screen: fill free designs", "Bauliste: freie Entwürfe füllen",
     &ComfortFeatures::design_fill, "fill_designs"},
    {"O", "O", "Campaign: the goals again", "Kampagne: die Ziele noch einmal", nullptr, kCampaignKeyLine},
    {"Shift + X", "Umschalt + X", "Campaign, wide: goals beside the map", "Kampagne, breit: Ziele neben der Karte",
     &ComfortFeatures::campaign_goals, kModPanelsKeyLine},  // the key of the panels, which a campaign has not
    {"M G D V", "M G D V", "List: morale, growth, distance, race", "Liste: Moral, Wachstum, Entfernung, Volk",
     &ComfortFeatures::screen_keys},
    {"N / K", "N / K", "Leaders, wide: names / card", "Anführer, breit: Namen / Steckbrief",
     &ComfortFeatures::screen_keys, "leaders_page"},  // keys of that screen alone, not the fleet's N and K
    {"< / >", "< / >", "Colony, building: next / previous", "Kolonie, Bauen: nächste / vorige", nullptr},
    {"Q", "Q", "Colony, list: build lists", "Kolonie, Liste: Bauvorlagen", &ComfortFeatures::build_lists},
    {"Click, wheel", "Klick, Mausrad", "Battle, wide: ships to move", "Kampf, breit: Schiffe am Zug",
     &ComfortFeatures::battle_tiles},
    {"N", "N", "Battle, wide: tabs of your ship", "Kampf, breit: Reiter eigenes Schiff", &ComfortFeatures::battle_tiles,
     "battle_tab_own"},
    {"Shift + N", "Umschalt + N", "Battle, wide: tabs of the target", "Kampf, breit: Reiter des Ziels",
     &ComfortFeatures::battle_tiles, "battle_tab_target"},
    {"Shift + W", "Umschalt + W", "Battle: all ships wait", "Kampf: alle Schiffe warten",
     &ComfortFeatures::battle_wait_all},
    {"Arrows, Enter", "Pfeile, Enter", "Battle: fly there, fire", "Kampf: hinfliegen, feuern", nullptr,
     "battle_light"},  // no action either (tactical_light.cpp)
    {"Page Down", "Bild ab", "Battle: to the next enemy", "Kampf: zum nächsten Gegner", nullptr, "battle_light"},
    {"Home", "Pos1", "Battle: back to your ship", "Kampf: zurück zum eigenen Schiff", nullptr, "battle_light"},
    {"Shift + Enter", "Umschalt + Enter", "Battle: turn the ship there", "Kampf: Schiff dorthin drehen", nullptr,
     "battle_light"},
    {"Tab", "Tab", "Battle: field, weapons, buttons", "Kampf: Feld, Waffen, Knöpfe", nullptr, "battle_light"},
    {"Esc", "Esc", "Battle: game menu", "Kampf: Spielmenü", &ComfortFeatures::save_in_battle},
    {"Letters", "Buchstaben", "On the map and over its boxes", "Auf der Karte und über ihren Fenstern",
     &ComfortFeatures::screen_keys},
    {"Wheel, + and -", "Mausrad, + und -", "Zoom the map", "Karte vergrößern", nullptr},
    {"Tab", "Tab", "Map: menu, stars, numbers, bar, turn", "Karte: Menü, Sterne, Zahlen, Knöpfe", nullptr,
     "map_areas"},  // no action, as the window's own below
    {"Arrow keys", "Pfeiltasten", "Map: from your home star on", "Karte: vom Heimatstern aus weiter", nullptr,
     "map_areas"},
    {"Shift + arrows", "Umschalt + Pfeile", "Scroll the zoomed map", "Vergrößerte Karte verschieben", nullptr,
     "map_areas"},
    {"Arrows, Enter", "Pfeile, Enter", "In windows: mark and press", "In Fenstern: markieren, drücken", nullptr,
     "window_mark"},  // no action: these keys cannot be changed (field_mark.hpp)
    {"Tab", "Tab", "In windows: to the next part", "In Fenstern: zum nächsten Teil", nullptr, "window_mark"},
    {"Shift + Enter", "Umschalt + Enter", "In windows: explain the mark", "In Fenstern: Markiertes erklären", nullptr,
     "window_mark"},
    {"Number pad", "Ziffernblock", "Digits; without Num Lock arrows", "Ziffern; ohne Num Lock Pfeile", nullptr},
    {"Text fields", "Textfelder", "Take every character you type", "Nehmen jedes getippte Zeichen", nullptr},
    {"F5 / F9", "F5 / F9", "Quick save / quick load", "Schnellspeichern / Schnellladen", &ComfortFeatures::quick_save},
    {"G U P C I A", "G U P C I A", "Menus: pages of the settings", "Menüs: Seiten der Einstellungen", nullptr},
    {"O / A / D", "O / A / D", "Main menu: options, campaigns, mods", "Hauptmenü: Optionen, Kampagnen, Mods", nullptr},
    {"F10 / F11", "F10 / F11", "Settings / full screen (Alt + Enter)", "Einstellungen / Vollbild (Alt + Enter)",
     nullptr},
    {"F12", "F12", "Save a picture, with the pointer", "Bild speichern, mit Mauszeiger", nullptr},
    {"Ctrl + click", "Strg + Klick", "The same as a right click", "Dasselbe wie ein Rechtsklick", nullptr,
     "ctrl_click"},
    {"Shift + M", "Umschalt + M", "Next piece of music", "Nächstes Musikstück", &ComfortFeatures::screen_keys},
    {"Esc", "Esc", "Back, game menu", "Zurück, Spielmenü", nullptr},
}};

}  // namespace

// Screen groups for the extra keys and the wheel.
bool is_main_screen(std::string_view screen) noexcept {
    return std::ranges::find(kMainScreens, screen) != kMainScreens.end();
}

bool is_map_box(std::string_view screen) noexcept {
    return screen == "star-system-popup" || screen == kFleetPanel;
}

bool is_battle_screen(std::string_view screen) noexcept {
    return screen == "tactical" || screen == "ground-combat";
}

bool is_save_screen(std::string_view screen) noexcept {
    return std::ranges::find(kNoSave, screen) == kNoSave.end();
}

bool is_book_screen(std::string_view screen) noexcept {
    return (is_main_screen(screen) && screen != "leaders") || screen == "help-box" || screen == "research-help";
}

bool is_order_screen(std::string_view screen) noexcept {
    constexpr std::array<std::string_view, 7> kOrderScreens{
        // not the fleets screen: U is the original's filter there
        "galaxy-map", "fleet-panel", "colony", "colonies-list", "planets-list", "leaders", "races"};
    return std::ranges::find(kOrderScreens, screen) != kOrderScreens.end();
}

bool is_wheel_list(std::string_view screen) noexcept {
    return std::ranges::find(kWheelLists, screen) != kWheelLists.end();
}

// The screen a key's action opens, empty if it opens none.
std::string_view screen_of(ComfortAction action) noexcept {
    switch (action) {
        case ComfortAction::colonies:
            return "colonies-list";
        case ComfortAction::planets:
            return "planets-list";
        case ComfortAction::fleets:
            return "fleets";
        case ComfortAction::leaders:
            return "leaders";
        case ComfortAction::races:
            return "races";
        case ComfortAction::info:
            return "info";
        case ComfortAction::research:
            return "research-box";
        default:
            return {};
    }
}

// The Remake's action for a key on a screen, if the feature is on.
std::optional<ComfortAction> comfort_action(std::string_view screen, const InputEvent& event,
                                            const ComfortFeatures& on) noexcept {
    if (event.type != InputEvent::Type::key_down || event.ctrl || event.alt) {
        return std::nullopt;
    }
    if (event.key == Key::function) {
        if (on.screen_keys && event.number == 1 && std::ranges::find(kNoHelp, screen) == kNoHelp.end()) {
            return ComfortAction::help;
        }
        const bool main = is_main_screen(screen);
        const bool battle = on.save_in_battle && is_battle_screen(screen);
        if (on.quick_save && event.number == 5 && is_save_screen(screen)) {
            return ComfortAction::quick_save;
        }
        if (on.quick_save && event.number == 9 && (main || battle || screen == "main-menu")) {
            return ComfortAction::quick_load;
        }
        if (!on.screen_keys || !main) {
            return std::nullopt;
        }
        switch (event.number) {
            case 2:
                return ComfortAction::colonies;
            case 3:
                return ComfortAction::planets;
            case 4:
                return ComfortAction::fleets;
            case 6:
                return ComfortAction::leaders;
            case 7:
                return ComfortAction::races;
            case 8:
                return ComfortAction::research;
            default:
                return std::nullopt;
        }
    }
    if (event.key == Key::character && event.character == 'n' && on.battle_tiles && screen == "tactical") {
        return event.shift ? ComfortAction::battle_tab_target : ComfortAction::battle_tab_own;
    }
    if (event.key == Key::character && event.character == 'n' && on.idle_keys) {  // Tab goes through the map's areas
        if (event.shift && (screen == kMap || screen == "fleet-panel")) {
            return ComfortAction::next_fleet;
        }
        if (!event.shift && screen == kMap) {
            return ComfortAction::next_colony;
        }
    }
    if (event.key == Key::character && on.screen_keys && event.shift && event.character == 'm' &&
        (is_main_screen(screen) || screen == "tactical")) {
        return ComfortAction::next_track;
    }
    if (event.key == Key::character && on.battle_wait_all && event.shift && event.character == 'w' &&
        screen == "tactical") {
        return ComfortAction::battle_wait_all;
    }
    if (event.key == Key::character && on.undo_orders && !event.shift && event.character == 'u' &&
        is_order_screen(screen)) {
        return ComfortAction::undo;
    }
    if (event.key == Key::character && on.screen_keys && event.shift && !event.repeat && event.character == 'x' &&
        mod_panel_screen(screen)) {
        return ComfortAction::mod_panels;
    }
    if (event.key == Key::character && screen == kMap) {
        if (on.screen_keys && !event.shift && !event.repeat && event.character == 'x') {
            return ComfortAction::mod_pages;
        }
        if (on.run_turns && event.shift && event.character == 't') {
            return ComfortAction::run_turns;
        }
        if (on.message_log && !event.shift && event.character == 'm') {
            return ComfortAction::message_log;
        }
        if (on.find_by_name && !event.shift && event.character == 'j') {
            return ComfortAction::find;
        }
        if (on.map_notes && !event.shift && event.character == 'b') {
            return ComfortAction::notes;
        }
        if (on.replays && !event.shift && !event.repeat && event.character == 'v') {  // held, it has just closed it
            return ComfortAction::replay;
        }
    }
    if (event.key == Key::character && on.map_notes && !event.shift && event.character == 'b' &&
        screen == "star-system-popup") {
        return ComfortAction::star_note;
    }
    if (event.key == Key::character && on.encyclopedia && !event.shift && event.character == 'h' &&
        is_book_screen(screen)) {
        return ComfortAction::encyclopedia;
    }
    if (event.key == Key::character && event.character == 'q' && on.build_lists &&
        (screen == "build" || screen == "colony" || screen == "colonies-list")) {
        return ComfortAction::build_lists;
    }
    if (event.key == Key::character && on.design_fill && !event.shift && event.character == 'f' &&
        screen == "ship-design") {
        return ComfortAction::design_fill;
    }
    if (event.key == Key::character && on.design_fill && event.shift && event.character == 'd' && screen == "build") {
        return ComfortAction::fill_designs;
    }
    if (event.key == Key::character && on.scouts && !event.shift && event.character == 'e' &&
        (screen == kFleetPanel || screen == kFleets)) {
        return ComfortAction::explore;
    }
    if (event.key == Key::character && on.fleet_keys && !event.shift && (screen == kFleetPanel || screen == kFleets)) {
        const auto found = std::ranges::find(kFleetLetters, event.character, &LetterKey::letter);
        if (found != kFleetLetters.end() && (screen == kFleetPanel || found->action != ComfortAction::mark_all)) {
            return found->action;
        }
        return std::nullopt;
    }
    // Shift + T is the run of turns: with that switched off it must not end the turn.
    const bool run_key = event.shift && event.character == 't';
    if (event.key == Key::character && on.screen_keys && screen == kMap && !run_key) {
        const auto found = std::ranges::find(kMapLetters, event.character, &LetterKey::letter);
        if (found != kMapLetters.end()) {
            return found->action;
        }
    }
    return std::nullopt;
}

// The lines of the key list.
std::span<const KeyHelp> key_help() noexcept {
    return kHelp;
}

}  // namespace openmoo2::ui
