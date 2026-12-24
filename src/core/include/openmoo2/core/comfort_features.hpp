// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The comforts of a modern remake (#234, docs/design/comfort-features.md): keys, jumps, quick save, warnings, wheel,
// tooltips. They never change a rule, a random draw or what a save holds. Modern only; Classic switches all off.
// The tables below are the one list of the switches: the settings file and the settings page are built from them.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace openmoo2 {

inline constexpr int kAutosaveSlotsMin = 1;
inline constexpr int kAutosaveSlotsMax = 10;
// Run turns (#294): how many turns one run may take at most; message log (#293): how many messages it keeps.
inline constexpr int kRunLimitMin = 1;
inline constexpr int kRunLimitMax = 100;
inline constexpr int kRunLimitDefault = 20;
inline constexpr int kLogKeepMin = 50;
inline constexpr int kLogKeepMax = 2000;
inline constexpr int kLogKeepDefault = 500;

// The windows of a battle's panel (#468) as numbers: the order of kBattleWindows below.
inline constexpr std::size_t kBattleWindowCount = 7;
using BattleWindowOrder = std::array<std::uint8_t, kBattleWindowCount>;
inline constexpr BattleWindowOrder kBattleWindowOrder{0, 1, 2, 3, 4, 5, 6};

struct ComfortFeatures {
    // On by default: nothing looks or happens differently until the player presses the key or turns the wheel.
    bool screen_keys = true;       // keys for every main screen, F1 = the list of keys
    bool idle_keys = true;         // jump to the next colony that builds nothing / the next fleet without orders
    bool quick_save = true;        // F5 saves, F9 loads
    bool save_in_battle = true;    // a battle can be saved and left, and goes on there after loading (#439)
    bool wheel_lists = true;       // the mouse wheel scrolls the lists
    bool fleet_keys = true;        // mark ships by kind and send them to the last destination (#296)
    bool build_lists = true;       // named build lists for colonies (#295)
    bool find_by_name = true;      // J finds a star, colony, fleet or leader (#298)
    bool map_notes = true;         // the player's own notes on the map (#304)
    bool scouts = true;            // a key lets ships explore by themselves (#301)
    bool design_fill = true;       // F on the ship design screen fills the free design slots (#700)
    bool battle_forecast = false;  // how a battle would probably end, before the attack (#303)
    bool undo_orders = true;       // U takes back the orders of the turn (#302)
    bool replays = true;           // the game is recorded and can be watched again (#300)
    bool encyclopedia = true;      // H opens the encyclopedia and the technology tree (#305)
    // They show something the player did not ask for, but help everybody: on by default (#433).
    bool turn_warning = true;    // a question before ending a turn with idle colonies or without a research project
    bool tooltips = true;        // a short explanation when the pointer rests on a picture without a text
    bool tutorial = false;       // the guided first game (#306); off until asked for
    bool edge_scroll = false;    // the galaxy map scrolls while the pointer touches the window's edge (#437)
    bool seamless_zoom = false;  // the galaxy map zooms without steps and closer than the original (#600)
    bool map_depth = true;       // with it far stars stay behind and nebulae have veils (#1005, S119)
    // Windows in the free metal of a battle's panel on a wide window (#468); those that fit, in the order below.
    bool battle_numbers = true;         // damage, volley and chance to hit beside the weapons
    bool battle_specials = true;        // the special systems beside the weapons
    bool battle_crew = true;            // attack, defence, evasion, marines
    bool battle_ships_to_move = true;   // the ships that still have their turn
    bool battle_target_systems = true;  // the ship under the pointer: shields, armour, structure, distance
    bool battle_target_weapons = true;
    bool battle_target_crew = true;
    // Who gets room first (#891): the window the player switched on last. At first the most important one.
    BattleWindowOrder battle_window_order = kBattleWindowOrder;
    bool battle_hide_cloaked = true;  // the pointer does not find a cloaked enemy ship (#470)
    bool battle_wait_all = true;      // Shift + W: all own ships let the enemy's act first (#699)
    // The leaders screen on a wide window (#469).
    bool leader_names = true;  // names of the own colonies and their leaders on its star map
    bool leader_card = true;   // everything about one leader, where the window is very wide
    bool leader_gifts = true;  // the technologies a leader on offer brings along, on the leaders screen (#704, #1009)
    // Figures the original leaves out (S87); on by default.
    bool tax_rate = true;         // the galaxy map shows the tax rate beside the money (#701)
    bool settlers = true;         // the turn summary lists the colonists under way with their arrival (#702)
    bool research_chance = true;  // the research screen shows the chance of a breakthrough beside the points (#703)
    bool own_pictures = true;     // scenes from pictures of the player's own, if there are any (#904)
    int autosave_slots = 1;       // how many files "auto-save every turn" keeps (1 = the last turn only)
    // The message log (#293) and "run turns" (#294). A key and a window that wait for the player: on by default.
    bool message_log = true;  // M opens the log of the last turns; the turns are recorded
    bool run_turns = true;    // Shift + T ends turns one after the other until something wants the player
    int log_keep = kLogKeepDefault;
    int run_limit = kRunLimitDefault;
    // What stops a run, besides every question (a research choice, an empty build list, a colonise question, an offer
    // or a request of an empire, conquered people, a tactical battle, the end of the game), which always stops it.
    bool stop_arrivals = true;   // a ship of the empire arrived at a star
    bool stop_fleets = true;     // a fleet of another empire is new at a star with a colony of the empire
    bool stop_battles = true;    // a battle was fought, a colony or ships were lost
    bool stop_diplomacy = true;  // an empire says something, a treaty changes
    bool stop_leaders = true;    // a leader reached a new level, was dismissed or joins
    bool stop_spies = true;      // a report of the spies
    bool stop_events = true;     // a random event, a monster, a wave of invaders
    bool stop_summary = true;    // the turn summary opens (the player's own switches of the original decide that)

    // Every comfort off: what Classic uses.
    [[nodiscard]] static constexpr ComfortFeatures none() noexcept {
        return {.screen_keys = false,
                .idle_keys = false,
                .quick_save = false,
                .save_in_battle = false,
                .wheel_lists = false,
                .fleet_keys = false,
                .build_lists = false,
                .find_by_name = false,
                .map_notes = false,
                .scouts = false,
                .design_fill = false,
                .battle_forecast = false,
                .undo_orders = false,
                .replays = false,
                .encyclopedia = false,
                .turn_warning = false,
                .tooltips = false,
                .tutorial = false,
                .edge_scroll = false,
                .seamless_zoom = false,
                .map_depth = false,
                .battle_numbers = false,
                .battle_specials = false,
                .battle_crew = false,
                .battle_ships_to_move = false,
                .battle_target_systems = false,
                .battle_target_weapons = false,
                .battle_target_crew = false,
                .battle_window_order = kBattleWindowOrder,
                .battle_hide_cloaked = false,
                .battle_wait_all = false,
                .leader_names = false,
                .leader_card = false,
                .leader_gifts = false,
                .tax_rate = false,
                .settlers = false,
                .research_chance = false,
                .own_pictures = false,
                .autosave_slots = kAutosaveSlotsMin,
                .message_log = false,
                .run_turns = false,
                .log_keep = kLogKeepDefault,
                .run_limit = kRunLimitDefault,
                .stop_arrivals = false,
                .stop_fleets = false,
                .stop_battles = false,
                .stop_diplomacy = false,
                .stop_leaders = false,
                .stop_spies = false,
                .stop_events = false,
                .stop_summary = false};
    }
    friend bool operator==(const ComfortFeatures&, const ComfortFeatures&) = default;
};

// The switches of the battle's windows, each with its word in the settings file's `battle_window_order`.
struct BattleWindowSwitch {
    std::string_view word;
    bool ComfortFeatures::* on;
};
inline constexpr std::array<BattleWindowSwitch, kBattleWindowCount> kBattleWindows{{
    {"numbers", &ComfortFeatures::battle_numbers},
    {"specials", &ComfortFeatures::battle_specials},
    {"crew", &ComfortFeatures::battle_crew},
    {"ships_to_move", &ComfortFeatures::battle_ships_to_move},
    {"target_systems", &ComfortFeatures::battle_target_systems},
    {"target_weapons", &ComfortFeatures::battle_target_weapons},
    {"target_crew", &ComfortFeatures::battle_target_crew},
}};

// Switches a window (a number of kBattleWindows). One that comes on gets room before all others.
constexpr void switch_battle_window(ComfortFeatures& f, std::size_t window, bool on) noexcept {
    bool& now = f.*kBattleWindows[window].on;
    if (on && !now) {
        std::uint8_t before = static_cast<std::uint8_t>(window);
        for (std::uint8_t& place : f.battle_window_order) {
            const std::uint8_t here = place;
            place = before;
            if (here == window) {
                break;
            }
            before = here;
        }
    }
    now = on;
}

// One switch: its key in the settings file, the value it stands for and its texts (UTF-8). A key the player can change
// is named by its action, "{quick_save}" (key_texts.hpp).
struct ComfortFlag {
    std::string_view key;
    bool ComfortFeatures::* member;
    std::string_view english;
    std::string_view german;
    std::string_view help_english;  // one sentence for the settings page; also the comment in the settings file
    std::string_view help_german;
};

inline constexpr std::array<ComfortFlag, 47> kComfortFlags{{
    {"keys_screens", &ComfortFeatures::screen_keys, "Keys for every screen", "Tasten für alle Schirme",
     "A key for every main screen; {help} shows the list of keys.",
     "Eine Taste für jeden Hauptschirm; {help} zeigt die Liste der Tasten."},
    {"keys_idle", &ComfortFeatures::idle_keys, "Keys for idle colonies and fleets",
     "Tasten für Kolonien und Flotten ohne Auftrag",
     "{next_colony}: the next colony that builds nothing. {next_fleet}: the next fleet without orders.",
     "{next_colony}: nächste Kolonie ohne Bauauftrag. {next_fleet}: nächste Flotte ohne Befehl."},
    {"quick_save", &ComfortFeatures::quick_save, "Quick save and quick load", "Sofort speichern und laden",
     "{quick_save} saves the game at once, {quick_load} loads that save.",
     "{quick_save} speichert sofort, {quick_load} lädt diesen Spielstand."},
    {"save_in_battle", &ComfortFeatures::save_in_battle, "Save in a battle", "Im Kampf speichern",
     "Esc opens the game menu and {quick_save} saves during a battle; the save goes on exactly there.",
     "Esc öffnet im Kampf das Spielmenü, {quick_save} speichert; der Spielstand geht genau dort weiter."},
    {"wheel_lists", &ComfortFeatures::wheel_lists, "Mouse wheel scrolls lists", "Mausrad blättert in Listen",
     "The mouse wheel scrolls the lists of the original's screens. The windows OpenMOO2 adds always scroll.",
     "Das Mausrad blättert in den Listen der Originalschirme. Die Fenster, die OpenMOO2 hinzufügt, blättern immer."},
    {"keys_fleets", &ComfortFeatures::fleet_keys, "Keys for the ships of a fleet", "Tasten für Schiffe einer Flotte",
     "Fleet panel and fleets screen: {fleet_all} all, {fleet_none} none, {fleet_armed} able to fight, {fleet_class} "
     "one "
     "class, {fleet_again} to the last destination.",
     "Flottenfenster und Flottenschirm: {fleet_all} alle, {fleet_none} keine, {fleet_armed} kampffähige, {fleet_class} "
     "eine Klasse, {fleet_again} zum letzten Ziel."},
    {"build_lists", &ComfortFeatures::build_lists, "Build lists", "Baulisten",
     "{build_lists} on a colony, its build screen or the colonies list: your own build lists, also for new colonies.",
     "{build_lists} bei einer Kolonie, ihrer Bauliste oder der Kolonieliste: eigene Baulisten, auch für neue "
     "Kolonien."},
    {"find_by_name", &ComfortFeatures::find_by_name, "Find by name", "Nach Namen suchen",
     "{find} on the galaxy map: type a name of a star, colony, fleet or leader and go there.",
     "{find} auf der Sternenkarte: Namen von Stern, Kolonie, Flotte oder Anführer tippen und hinspringen."},
    {"encyclopedia", &ComfortFeatures::encyclopedia, "Encyclopedia", "Enzyklopädie",
     "{encyclopedia}, or a button below a help box: technologies, buildings, ship parts, races and a technology tree.",
     "{encyclopedia} oder ein Knopf unter einem Hilfefenster: Technologien, Gebäude, Schiffsteile, Völker, "
     "Forschungsbaum."},
    {"map_notes", &ComfortFeatures::map_notes, "Notes on the map", "Notizen auf der Karte",
     "Your own sign and text at a star: {notes} in the star's box; {notes} on the map lists them.",
     "Eigenes Zeichen und Text an einem Stern: {notes} im Sternfenster; {notes} auf der Karte zeigt die Liste."},
    {"scouts", &ComfortFeatures::scouts, "Ships explore by themselves", "Schiffe erkunden selbstständig",
     "Fleet panel and fleets screen: {explore} sends the marked warships from star to unexplored star.",
     "Flottenfenster und Flottenschirm: {explore} schickt markierte Kriegsschiffe zu unerforschten Sternen."},
    {"design_fill", &ComfortFeatures::design_fill, "Fill free ship designs", "Freie Schiffsentwürfe füllen",
     "Ship design screen: {design_fill} puts sensible ships into the free slots; your own designs stay as they are.",
     "Schiffsentwurf: {design_fill} füllt freie Entwürfe mit sinnvollen Schiffen; deine eigenen bleiben."},
    {"battle_forecast", &ComfortFeatures::battle_forecast, "Battle forecast", "Kampfprognose",
     "A rough estimate of a battle from what you know: where the attack is chosen, and at the fleet panel while the "
     "pointer is on a star with enemies.",
     "Grobe Schätzung eines Kampfes aus deinem Wissen: bei der Angriffswahl und am Flottenfenster, solange der Zeiger "
     "auf einem Stern mit Gegnern steht."},
    {"undo_orders", &ComfortFeatures::undo_orders, "Take back orders", "Befehle zurücknehmen",
     "{undo} on the map, a colony or the colonies list takes back the last order of the turn.",
     "{undo} auf der Karte, bei einer Kolonie oder in der Kolonieliste nimmt den letzten Befehl zurück."},
    {"replays", &ComfortFeatures::replays, "Record the game", "Spiel aufzeichnen",
     "Records the game in its save; {replay} on the map plays it again, only to watch.",
     "Zeichnet das Spiel im Spielstand auf; {replay} auf der Karte spielt es zum Zusehen noch einmal ab."},
    {"turn_warning", &ComfortFeatures::turn_warning, "Ask before a forgotten order", "Frage bei vergessenem Auftrag",
     "Ask before a turn ends while a colony builds nothing or no research is chosen.",
     "Fragt vor dem Ende des Spielzugs nach, wenn eine Kolonie nichts baut oder nichts erforscht wird."},
    {"tooltips", &ComfortFeatures::tooltips, "Tooltips", "Kurzhilfen",
     "A short explanation where the pointer rests: fleets and figures of the map, a colony, the colonies list, the "
     "message log and the menus.",
     "Eine kurze Erklärung, wo der Zeiger ruht: Flotten und Werte der Karte, eine Kolonie, die Kolonieliste, das "
     "Meldungsprotokoll und die Menüs."},
    {"tutorial", &ComfortFeatures::tutorial, "Tutorial", "Einführung",
     "A short guided game, one step at a time; switching it on starts at the first step.",
     "Ein kurzes geführtes Spiel, Schritt für Schritt; beim Einschalten beginnt es von vorn."},
    {"edge_scroll", &ComfortFeatures::edge_scroll, "Scroll the map at the edge", "Karte am Rand verschieben",
     "The zoomed galaxy map scrolls while the pointer touches the edge of the window.",
     "Die vergrößerte Sternenkarte verschiebt sich, solange der Zeiger den Fensterrand berührt."},
    {"seamless_zoom", &ComfortFeatures::seamless_zoom, "Seamless map zoom", "Karte stufenlos vergrößern",
     "The wheel zooms the galaxy map smoothly to the pointer, without steps and closer than before.",
     "Das Mausrad vergrößert die Sternenkarte fließend zum Zeiger, ohne Stufen und näher als bisher."},
    {"map_depth", &ComfortFeatures::map_depth, "Map with depth", "Karte mit Tiefe",
     "With the seamless map zoom: far stars stay behind and nebulae have a faint veil, so the map looks deep.",
     "Mit der stufenlosen Karte: Ferne Sterne bleiben zurück, Nebel haben einen zarten Schleier; die Karte wirkt "
     "tief."},
    {"battle_numbers", &ComfortFeatures::battle_numbers, "Weapons with numbers", "Waffen mit Zahlen",
     "Wide window: damage of all shots and the chance to hit beside the weapons; with more room also of one shot.",
     "Breites Fenster: Schaden der Salve und Trefferchance neben den Waffen; bei mehr Platz auch je Schuss."},
    {"battle_specials", &ComfortFeatures::battle_specials, "Special systems", "Spezialsysteme",
     "Wide window: the special systems of your ship stand beside its weapons.",
     "Breites Fenster: die Spezialsysteme deines Schiffs stehen neben seinen Waffen."},
    {"battle_crew", &ComfortFeatures::battle_crew, "Crew", "Besatzung",
     "Wide window: attack, defense, evasion and marines of your ship.",
     "Breites Fenster: Angriff, Abwehr, Ausweichen und Soldaten deines Schiffs."},
    {"battle_ships_to_move", &ComfortFeatures::battle_ships_to_move, "Ships still to move", "Schiffe noch am Zug",
     "Wide window: your ships that still have their turn; a click chooses one.",
     "Breites Fenster: deine Schiffe, die noch am Zug sind; ein Klick wählt eines aus."},
    {"battle_target_systems", &ComfortFeatures::battle_target_systems, "Systems of the target", "Systeme des Ziels",
     "Wide window: shields, armor, structure and distance of the ship under the pointer.",
     "Breites Fenster: Schilde, Panzerung, Struktur und Entfernung des Schiffs unter dem Zeiger."},
    {"battle_target_weapons", &ComfortFeatures::battle_target_weapons, "Weapons of the target", "Waffen des Ziels",
     "Wide window: the weapons of the ship under the pointer.",
     "Breites Fenster: die Waffen des Schiffs unter dem Zeiger."},
    {"battle_target_crew", &ComfortFeatures::battle_target_crew, "Crew of the target", "Besatzung des Ziels",
     "Wide window: attack, defense, evasion and marines of the ship under the pointer.",
     "Breites Fenster: Angriff, Abwehr, Ausweichen und Soldaten des Schiffs unter dem Zeiger."},
    {"battle_wait_all", &ComfortFeatures::battle_wait_all, "Battle: all ships wait", "Kampf: alle Schiffe warten",
     "{battle_wait_all}: your ships that have not acted yet let the enemy's go first. Needs ship initiative.",
     "{battle_wait_all}: deine Schiffe, die noch nicht dran waren, lassen die Gegner vor. Nur mit Schiffsinitiative."},
    {"battle_hide_cloaked", &ComfortFeatures::battle_hide_cloaked, "Fully cloaked ships stay hidden",
     "Voll getarnte Schiffe bleiben verborgen",
     "The better of the two cloaks: while it hides an enemy ship, the pointer does not find it or its name. A ship "
     "with the ordinary cloak is found.",
     "Die bessere der beiden Tarnungen: Solange sie ein Schiff verbirgt, findet der Zeiger es und seinen Namen nicht. "
     "Mit der einfachen findet er es."},
    {"leaders_map_names", &ComfortFeatures::leader_names, "Names on the leaders' map", "Namen auf der Anführerkarte",
     "Leaders screen, wide window: your colonies and their leaders by name on the star map. Also its key N.",
     "Anführerschirm, breites Fenster: deine Kolonien und ihre Anführer mit Namen auf der Karte. Auch Taste N."},
    {"leaders_card", &ComfortFeatures::leader_card, "Leader card", "Steckbrief der Anführer",
     "Leaders screen, very wide window: one leader in full, with what every skill does. Also its key K.",
     "Anführerschirm, sehr breites Fenster: ein Anführer mit der Wirkung aller Fähigkeiten. Auch Taste K."},
    {"leaders_gifts", &ComfortFeatures::leader_gifts, "Technology a leader brings", "Mitgebrachte Technologie",
     "Leaders on offer: \"+ Tech\" on the portrait for a technology that is new to you; rest the pointer there, or "
     "open "
     "the hire box, for the names.",
     "Anführer zum Anheuern: \"+ Tech\" auf dem Bild für eine Technologie, die dir neu ist; die Namen stehen in der "
     "Kurzhilfe dort und im Fenster zum Anheuern."},
    {"map_tax_rate", &ComfortFeatures::tax_rate, "Tax rate", "Steuersatz",
     "Galaxy map: the tax rate stands beside the money of your empire.",
     "Sternenkarte: Der Steuersatz steht beim Geld deines Reichs."},
    {"summary_settlers", &ComfortFeatures::settlers, "Settlers in the summary", "Siedler in der Übersicht",
     "The turn summary also lists your colonists on their way and the turn they arrive.",
     "Die Übersicht des Spielzugs nennt auch deine Kolonisten unterwegs und den Spielzug ihrer Ankunft."},
    {"research_chance", &ComfortFeatures::research_chance, "Research: chance", "Forschung: Chance",
     "Research screen: the chance that a project is finished with the next turn, beside its points.",
     "Forschungsfenster: die Chance auf den Durchbruch im nächsten Spielzug, neben den Punkten."},
    {"own_pictures", &ComfortFeatures::own_pictures, "Own pictures", "Eigene Bilder",
     "Council: a hall from your own pictures in the folder pictures/council beside the saves, if there are any.",
     "Rat: eine Halle aus eigenen Bildern im Ordner pictures/council neben den Spielständen, falls vorhanden."},
    {"message_log", &ComfortFeatures::message_log, "Message log", "Meldungsprotokoll",
     "{messages} opens the messages of the last turns, newest first; a click goes to the place.",
     "{messages} öffnet die Meldungen der letzten Spielzüge, die neuesten zuerst; ein Klick führt zum Ort."},
    {"run_turns", &ComfortFeatures::run_turns, "Run turns", "Spielzüge durchlaufen",
     "{run_turns} ends turns one after the other until something wants you; any key or click stops it.",
     "{run_turns} beendet Spielzüge nacheinander, bis etwas dich braucht; jede Taste oder Klick hält es an."},
    {"stop_arrivals", &ComfortFeatures::stop_arrivals, "Arrivals", "Ankünfte",
     "Running turns stops when one of your ships has arrived at a star.",
     "Der Durchlauf hält an, wenn eines deiner Schiffe an einem Stern angekommen ist."},
    {"stop_fleets", &ComfortFeatures::stop_fleets, "Fleets of others", "Fremde Flotten",
     "Running turns stops when a fleet of another empire is new at a star with your colony.",
     "Der Durchlauf hält an, wenn eine fremde Flotte neu an einem Stern mit deiner Kolonie steht."},
    {"stop_battles", &ComfortFeatures::stop_battles, "Battles", "Kämpfe",
     "Running turns stops after a battle, a lost colony or lost ships.",
     "Der Durchlauf hält nach einem Kampf, einer verlorenen Kolonie oder verlorenen Schiffen an."},
    {"stop_diplomacy", &ComfortFeatures::stop_diplomacy, "Diplomacy", "Diplomatie",
     "Running turns stops when another empire speaks to you or a treaty changes.",
     "Der Durchlauf hält an, wenn ein anderes Reich zu dir spricht oder sich ein Vertrag ändert."},
    {"stop_leaders", &ComfortFeatures::stop_leaders, "Leaders", "Anführer",
     "Running turns stops when a leader reaches a new level, is dismissed or joins you.",
     "Der Durchlauf hält an, wenn ein Anführer eine neue Stufe erreicht, entlassen wird oder zu dir stößt."},
    {"stop_spies", &ComfortFeatures::stop_spies, "Spies", "Spione",
     "Running turns stops when your spies or those of others report something.",
     "Der Durchlauf hält an, wenn deine Spione oder die anderer etwas melden."},
    {"stop_events", &ComfortFeatures::stop_events, "Events", "Ereignisse",
     "Running turns stops at a random event, a monster or a wave of invaders.",
     "Der Durchlauf hält bei einem Zufallsereignis, einem Monster oder einer Invasionswelle an."},
    {"stop_summary", &ComfortFeatures::stop_summary, "Turn summary", "Übersicht nach dem Spielzug",
     "Running turns stops when the turn summary would open by itself.",
     "Der Durchlauf hält an, wenn sich die Übersicht des Spielzugs von selbst öffnen würde."},
}};

}  // namespace openmoo2
