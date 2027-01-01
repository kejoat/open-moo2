// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The player's own keys (#299, docs/design/key-bindings.md): every action the Remake reaches with a key, its default
// keys and the keys the player chose. Pure data; which screen a key works on is decided in ui/key_map.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace openmoo2 {

struct KeyChord {
    enum class Kind : std::uint8_t { none, character, function, tab, space };
    Kind kind = Kind::none;
    char code = 0;  // the character ('a'..'z' lower case), or the function key's number
    bool shift = false;
    bool operator==(const KeyChord&) const = default;
    [[nodiscard]] constexpr bool none() const noexcept { return kind == Kind::none; }
};

[[nodiscard]] constexpr KeyChord key_of(char c, bool shift = false) noexcept {
    return {KeyChord::Kind::character, c, shift};
}
[[nodiscard]] constexpr KeyChord key_f(int number) noexcept {
    return {KeyChord::Kind::function, static_cast<char>(number), false};
}
inline constexpr KeyChord kTabKey{KeyChord::Kind::tab, 0, false};
inline constexpr KeyChord kShiftTabKey{KeyChord::Kind::tab, 0, true};

// Where a key of an action works.
enum class KeyScope : std::uint8_t {
    help,         // every screen with a list of keys
    map,          // the galaxy map
    map_star,     // the map and the box of a star
    main,         // the map and the screens that close with Escape (lists, boxes over the map)
    save,         // every screen of a running game but films (quick save); a letter on the main screens only
    load,         // the main screens, a battle and the start menu (quick load)
    map_fleet,    // the map and the fleet panel
    fleet_panel,  // the fleet panel
    fleets,       // the fleet panel and the fleets screen
    lists,        // a colony, its build screen, the colonies list
    orders,       // the map and every screen where orders are given
    book,         // the main screens and the help boxes over them
    battle,       // a tactical battle
    design,       // the ship design screen
    build,        // the build screen of a colony
    music,        // the main screens and a tactical battle
    panels,       // the screens that a panel of a mod can stand beside
};

struct KeyAction {
    std::string_view id;  // "key_<id>" in the settings file
    std::string_view english;
    std::string_view german;
    std::array<KeyChord, 2> keys;
    std::array<KeyScope, 2> scope;
};

inline constexpr auto kKeyActions = std::to_array<KeyAction>({
    {"help", "List of keys", "Liste der Tasten", {key_f(1), {}}, {KeyScope::help, KeyScope::help}},
    {"colonies", "Colonies", "Kolonien", {key_of('c'), key_f(2)}, {KeyScope::map, KeyScope::main}},
    {"planets", "Planets", "Planeten", {key_of('p'), key_f(3)}, {KeyScope::map, KeyScope::main}},
    {"fleets", "Fleets", "Flotten", {key_of('f'), key_f(4)}, {KeyScope::map, KeyScope::main}},
    {"leaders", "Leaders", "Anführer", {key_of('l'), key_f(6)}, {KeyScope::map, KeyScope::main}},
    {"races", "Races", "Völker", {key_of('r'), key_f(7)}, {KeyScope::map, KeyScope::main}},
    {"info", "Information", "Informationen", {key_of('i'), {}}, {KeyScope::map, KeyScope::map}},
    {"research", "Research", "Forschung", {key_of('s'), key_f(8)}, {KeyScope::map, KeyScope::main}},
    {"design", "Ship design", "Schiffsentwurf", {key_of('d'), {}}, {KeyScope::map, KeyScope::map}},
    {"end_turn", "End the turn", "Spielzug beenden", {key_of('t'), {}}, {KeyScope::map, KeyScope::map}},
    {"run_turns", "Run turns", "Spielzüge durchlaufen", {key_of('t', true), {}}, {KeyScope::map, KeyScope::map}},
    {"messages", "Message log", "Meldungsprotokoll", {key_of('m'), {}}, {KeyScope::map, KeyScope::map}},
    {"find", "Find by name", "Nach Namen suchen", {key_of('j'), {}}, {KeyScope::map, KeyScope::map}},
    {"notes", "Notes on the map", "Notizen auf der Karte", {key_of('b'), {}}, {KeyScope::map_star, KeyScope::map_star}},
    {"game_menu", "Save, load, quit", "Speichern, laden, beenden", {key_of('g'), {}}, {KeyScope::map, KeyScope::map}},
    {"next_colony",
     "Next colony without work",
     "Nächste Kolonie ohne Auftrag",
     {key_of('n'), {}},
     {KeyScope::map, KeyScope::map}},
    {"next_fleet",
     "Next fleet without orders",
     "Nächste Flotte ohne Befehl",
     {key_of('n', true), {}},
     {KeyScope::map_fleet, KeyScope::map_fleet}},
    {"map_closer", "Zoom in", "Karte vergrößern", {key_of('+'), {}}, {KeyScope::map, KeyScope::map}},
    {"map_farther", "Zoom out", "Karte verkleinern", {key_of('-'), {}}, {KeyScope::map, KeyScope::map}},
    {"quick_save", "Quick save", "Schnellspeichern", {key_f(5), {}}, {KeyScope::save, KeyScope::save}},
    {"quick_load", "Quick load", "Schnellladen", {key_f(9), {}}, {KeyScope::load, KeyScope::load}},
    {"fleet_all",
     "Fleet: mark all",
     "Flotte: alle markieren",
     {key_of('a'), {}},
     {KeyScope::fleet_panel, KeyScope::fleet_panel}},
    {"fleet_none",
     "Fleet: mark none",
     "Flotte: keine markieren",
     {key_of('n'), {}},
     {KeyScope::fleets, KeyScope::fleets}},
    {"fleet_armed",
     "Fleet: armed ships",
     "Flotte: kampffähige Schiffe",
     {key_of('w'), {}},
     {KeyScope::fleets, KeyScope::fleets}},
    {"fleet_class", "Fleet: one class", "Flotte: eine Klasse", {key_of('k'), {}}, {KeyScope::fleets, KeyScope::fleets}},
    {"fleet_again",
     "Fleet: last destination",
     "Flotte: letztes Ziel",
     {key_of('o'), {}},
     {KeyScope::fleets, KeyScope::fleets}},
    {"explore",
     "Fleet: explore by itself",
     "Flotte: selbst erkunden",
     {key_of('e'), {}},
     {KeyScope::fleets, KeyScope::fleets}},
    {"build_lists", "Build lists", "Bauvorlagen", {key_of('q'), {}}, {KeyScope::lists, KeyScope::lists}},
    {"design_fill",
     "Fill this ship design",
     "Diesen Entwurf füllen",
     {key_of('f'), {}},
     {KeyScope::design, KeyScope::design}},
    {"fill_designs",
     "Fill free designs",
     "Freie Entwürfe füllen",
     {key_of('d', true), {}},
     {KeyScope::build, KeyScope::build}},
    {"undo", "Take back an order", "Befehl zurücknehmen", {key_of('u'), {}}, {KeyScope::orders, KeyScope::orders}},
    {"replay", "Watch the game again", "Spiel noch einmal ansehen", {key_of('v'), {}}, {KeyScope::map, KeyScope::map}},
    {"mod_pages", "Pages of the mods", "Seiten der Mods", {key_of('x'), {}}, {KeyScope::map, KeyScope::map}},
    {"mod_panels",
     "Panels of the mods",
     "Tafeln der Mods",
     {key_of('x', true), {}},
     {KeyScope::panels, KeyScope::panels}},
    {"encyclopedia", "Encyclopedia", "Enzyklopädie", {key_of('h'), {}}, {KeyScope::book, KeyScope::book}},
    {"next_track",
     "Next piece of music",
     "Nächstes Musikstück",
     {key_of('m', true), {}},
     {KeyScope::music, KeyScope::music}},
    {"battle_wait_all",
     "Battle: all ships wait",
     "Kampf: alle warten",
     {key_of('w', true), {}},
     {KeyScope::battle, KeyScope::battle}},
    {"battle_tab_own",
     "Battle: next tab, own ship",
     "Kampf: Reiter, eigenes Schiff",
     {key_of('n'), {}},
     {KeyScope::battle, KeyScope::battle}},
    {"battle_tab_target",
     "Battle: next tab, target",
     "Kampf: Reiter, Ziel",
     {key_of('n', true), {}},
     {KeyScope::battle, KeyScope::battle}},
});

// The player's keys of every action, two per action; the default is the program's own.
struct KeyBindings {
    std::array<std::array<KeyChord, 2>, kKeyActions.size()> keys = defaults();
    bool operator==(const KeyBindings&) const = default;
    [[nodiscard]] static constexpr std::array<std::array<KeyChord, 2>, kKeyActions.size()> defaults() noexcept {
        std::array<std::array<KeyChord, 2>, kKeyActions.size()> out{};
        for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
            out[i] = kKeyActions[i].keys;
        }
        return out;
    }
};

// "C", "Shift+T", "F2", "Tab", "Shift+Tab", "Space", "+"; "-" alone means minus, "none" no key.
[[nodiscard]] std::string key_chord_name(const KeyChord& chord);
// The reverse, upper or lower case; nullopt for anything else (and for keys that cannot be chosen: F10 to F12).
[[nodiscard]] std::optional<KeyChord> parse_key_chord(std::string_view text);

// One settings line "key_<id> = <key>[, <key>]". False when the key of the line is not "key_<id>"; `error` is set when
// the value cannot be read (the action keeps its keys). The first two keys count; `beyond` gets what stands after them.
bool parse_key_line(std::string_view name, std::string_view value, KeyBindings& into, std::string& error,
                    std::string* beyond = nullptr);
// The lines of the actions whose keys differ from the default, each ending in '\n'.
[[nodiscard]] std::string format_key_lines(const KeyBindings& bindings);

}  // namespace openmoo2
