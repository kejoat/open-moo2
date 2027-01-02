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

#include "openmoo2/core/battle_panel.hpp"
#include "openmoo2/core/book_hide.hpp"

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

struct ComfortFeatures {
    // On by default: nothing looks or happens differently until the player presses the key or turns the wheel.
    bool screen_keys = true;      // keys for every main screen, F1 = the list of keys
    bool idle_keys = true;        // jump to the next colony that builds nothing / the next fleet without orders
    bool quick_save = true;       // F5 saves, F9 loads
    bool save_in_battle = true;   // a battle can be saved and left, and goes on there after loading (#439)
    bool wheel_lists = true;      // the mouse wheel scrolls the lists
    bool wheel_settings = false;  // over a value of a settings page it changes that (#2982)
    bool fleet_keys = true;       // mark ships by kind and send them to the last destination (#296)
    bool build_lists = true;      // named build lists for colonies (#295)
    bool find_by_name = true;     // J finds a star, colony, fleet or leader (#298)
    bool map_notes = true;        // the player's own notes on the map (#304)
    bool scouts = true;           // a key lets ships explore by themselves (#301)
    bool design_fill = true;      // F and DEFAULT fill the ship on the design screen, Shift + D the free designs (#700)
    bool battle_forecast = false;  // how a battle would probably end, before the attack (#303)
    bool undo_orders = true;       // U takes back the orders of the turn (#302)
    bool replays = true;           // the game is recorded and can be watched again (#300)
    bool tips = true;              // a tip that comes once, for a key that is switched on (#1053)
    bool tutorial_light = false;   // a guide marks its places with light instead of brackets (#2501)
    bool encyclopedia = true;      // H opens the encyclopedia and the technology tree (#305)
    bool book_still = false;       // the pictures of the encyclopedia stand still (#2471)
    bool tree_round = false;       // the tree goes round its ends and turns by one branch instead of a page (#2412)
    BookHide book_hide = BookHide::future;  // technologies the encyclopedia leaves out (#2418)
    // They show something the player did not ask for, but help everybody: on by default (#433).
    bool turn_warning = true;    // a question before ending a turn with idle colonies or without a research project
    bool tooltips = true;        // a short explanation when the pointer rests on a picture without a text
    bool edge_scroll = false;    // the galaxy map scrolls while the pointer touches the window's edge (#437)
    bool seamless_zoom = false;  // the galaxy map zooms without steps and closer than the original (#600)
    bool map_depth = true;       // with it far stars stay behind and nebulae have veils (#1005, S119)
    // A battle's bottom panel on a wide window (#468, #1015): tiles with tabs instead of the original's parts.
    bool battle_tiles = true;
    bool battle_numbers = true;       // damage, volley and chance to hit beside the weapons
    BattlePanelTiles battle_panel{};  // which tiles, in which order
    bool battle_hide_cloaked = true;  // the pointer does not find a cloaked enemy ship (#470)
    bool battle_wait_all = false;     // Shift + W: all own ships let the enemy's act first (#699); off at first (S132)
    bool battle_follow = true;  // the view goes to the ship whose turn has come if it is not well in sight (#1096)
    // The leaders screen on a wide window (#469).
    bool leader_names = true;  // names of the own colonies and their leaders on its star map
    bool leader_card = true;   // everything about one leader, where the window is very wide
    bool leader_gifts = true;  // the technologies a leader on offer brings along, on the leaders screen (#704, #1009)
    // Figures the original leaves out (S87); on by default.
    bool tax_rate = true;         // the galaxy map shows the tax rate beside the money (#701)
    bool map_buttons = true;      // DESIGN and CODEX in the bar of the map, from 16:9 on (#1892)
    bool campaign_goals = true;   // a campaign's open goals beside the map, and where one is after loading (#2927)
    bool settlers = true;         // the turn summary lists the colonists under way with their arrival (#702)
    bool research_chance = true;  // the research screen shows the chance of a breakthrough beside the points (#703)
    bool own_pictures = true;     // scenes from pictures of the player's own, if there are any (#904)
    bool own_sounds = true;       // music and sounds of mods and of the player's own, if there are any (#1883)
    bool natural_names = true;    // with German data three peoples have more natural German names (#1051)
    bool different_text = false;  // the second lettering on the buttons of the game menu (#2978)
    int autosave_slots = 1;       // how many files "auto-save every turn" keeps (1 = the last turn only)
    // The message log (#293), on by default, and "run turns" (#294), off at first (S132).
    bool message_log = true;  // M opens the log of the last turns; the turns are recorded
    bool run_turns = false;   // Shift + T ends turns one after the other until something wants the player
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
                .wheel_settings = false,
                .fleet_keys = false,
                .build_lists = false,
                .find_by_name = false,
                .map_notes = false,
                .scouts = false,
                .design_fill = false,
                .battle_forecast = false,
                .undo_orders = false,
                .replays = false,
                .tips = false,
                .tutorial_light = false,
                .encyclopedia = false,
                .book_still = false,
                .tree_round = false,
                .book_hide = BookHide::nothing,
                .turn_warning = false,
                .tooltips = false,
                .edge_scroll = false,
                .seamless_zoom = false,
                .map_depth = false,
                .battle_tiles = false,
                .battle_numbers = false,
                .battle_panel = {},
                .battle_hide_cloaked = false,
                .battle_wait_all = false,
                .battle_follow = false,
                .leader_names = false,
                .leader_card = false,
                .leader_gifts = false,
                .tax_rate = false,
                .map_buttons = false,
                .campaign_goals = false,
                .settlers = false,
                .research_chance = false,
                .own_pictures = false,
                .own_sounds = false,
                .natural_names = false,
                .different_text = false,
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

inline constexpr auto kComfortFlags = std::to_array<ComfortFlag>({
    {"keys_screens", &ComfortFeatures::screen_keys, "Keys for every screen", "Tasten für alle Bildschirme",
     "A key for every main screen; {help} shows the list of keys.",
     "Eine Taste für jeden Hauptbildschirm; {help} zeigt die Liste der Tasten."},
    {"keys_idle", &ComfortFeatures::idle_keys, "Keys for idle colonies and fleets",
     "Tasten für Kolonien und Flotten ohne Auftrag",
     "{next_colony}: the next colony that builds nothing. {next_fleet}: the next fleet without orders.",
     "{next_colony}: nächste Kolonie ohne Bauauftrag. {next_fleet}: nächste Flotte ohne Befehl."},
    {"quick_save", &ComfortFeatures::quick_save, "Quick save and quick load", "Schnellspeichern und Schnellladen",
     "{quick_save} saves the game at once, {quick_load} loads that save.",
     "{quick_save} speichert sofort, {quick_load} lädt diesen Spielstand."},
    {"save_in_battle", &ComfortFeatures::save_in_battle, "Save in a battle", "Im Kampf speichern",
     "Esc opens the game menu in a battle, {quick_save} saves in every window of a turn. After loading, the game goes "
     "on "
     "exactly there.",
     "Esc öffnet im Kampf das Spielmenü, {quick_save} speichert in jedem Fenster eines Spielzugs. Nach dem Laden geht "
     "das Spiel genau dort weiter."},
    {"wheel_lists", &ComfortFeatures::wheel_lists, "Mouse wheel scrolls lists", "Mausrad blättert in Listen",
     "The mouse wheel scrolls the lists of the original's screens. The windows OpenMOO2 adds always scroll.",
     "Das Mausrad blättert in den Listen der Bildschirme des Originals. Die Fenster, die OpenMOO2 hinzufügt, blättern "
     "immer."},
    {"wheel_settings", &ComfortFeatures::wheel_settings, "Mouse wheel changes settings", "Mausrad ändert Einstellungen",
     "On these pages the mouse wheel changes a value while you point at it, at the right of its line. Over the text at "
     "the left it scrolls.",
     "Auf diesen Seiten ändert das Mausrad einen Wert, wenn du rechts in der Zeile auf ihn zeigst. Über dem Text links "
     "blättert es."},
    {"keys_fleets", &ComfortFeatures::fleet_keys, "Keys for the ships of a fleet", "Tasten für Schiffe einer Flotte",
     "Fleet panel and fleets screen: {fleet_all} all, {fleet_none} none, {fleet_armed} able to fight, {fleet_class} "
     "one "
     "class, {fleet_again} to the last destination.",
     "Flottenfenster und Flottenbildschirm: {fleet_all} alle, {fleet_none} keine, {fleet_armed} kampffähige, "
     "{fleet_class} eine Klasse, {fleet_again} zum letzten Ziel."},
    {"build_lists", &ComfortFeatures::build_lists, "Build lists", "Bauvorlagen",
     "{build_lists} on a colony, its build screen or the colonies list: your own build lists, also for new colonies.",
     "{build_lists} bei einer Kolonie, ihrer Bauliste oder der Kolonieliste: eigene Bauvorlagen, auch für neue "
     "Kolonien."},
    {"find_by_name", &ComfortFeatures::find_by_name, "Find by name", "Nach Namen suchen",
     "{find} on the galaxy map: type a name of a star, colony, fleet or leader and go there.",
     "{find} auf der Sternenkarte: Namen von Stern, Kolonie, Flotte oder Anführer tippen und hinspringen."},
    {"encyclopedia", &ComfortFeatures::encyclopedia, "Encyclopedia", "Enzyklopädie",
     "{encyclopedia}, CODEX, or a button below a help box: technologies, buildings, ship parts, races, technology "
     "tree. "
     "Off: the information screen has Tech Review and Reference again.",
     "{encyclopedia}, CODEX oder Knopf unter einer Hilfe: Technologien, Gebäude, Schiffsteile, Völker, Forschungsbaum. "
     "Aus: Informationen hat wieder Tech Review und Reference."},
    {"encyclopedia_still", &ComfortFeatures::book_still, "Encyclopedia: still pictures", "Enzyklopädie: Bilder stehen",
     "The pictures of technologies stand still and do not turn. They also stand still while the animations are off or "
     "the "
     "pictures are calm.",
     "Die Bilder der Technologien stehen still und drehen sich nicht. Das tun sie auch, solange die Animationen aus "
     "oder "
     "die Bilder ruhig sind."},
    {"tech_tree_round", &ComfortFeatures::tree_round, "Technology tree goes round", "Forschungsbaum läuft rundum",
     "The arrow keys go from the last branch on to the first, and < and > move by one branch. Off: the arrows stop at "
     "the ends, < and > turn a whole page.",
     "Die Pfeiltasten gehen vom letzten Zweig weiter zum ersten, < und > rücken um einen Zweig. Aus: Die Pfeile halten "
     "an den Enden, < und > blättern eine ganze Seite."},
    {"map_notes", &ComfortFeatures::map_notes, "Notes on the map", "Notizen auf der Karte",
     "Your own sign and text at a star: {notes} in the star's box; {notes} on the map lists them.",
     "Eigenes Zeichen und Text an einem Stern: {notes} im Sternfenster; {notes} auf der Karte zeigt die Liste."},
    {"scouts", &ComfortFeatures::scouts, "Ships explore by themselves", "Schiffe erkunden selbstständig",
     "Fleet panel and fleets screen: {explore} sends the marked warships from star to unexplored star.",
     "Flottenfenster und Flottenbildschirm: {explore} schickt markierte Kriegsschiffe zu unerforschten Sternen."},
    {"design_fill", &ComfortFeatures::design_fill, "Fill ship designs", "Schiffsentwürfe füllen",
     "Ship design: {design_fill} fills this ship, what you chose stays; DEFAULT fills an empty one. Build screen: "
     "{fill_designs} fills the free designs.",
     "Schiffsentwurf: {design_fill} füllt dieses Schiff, deine Wahl bleibt; DEFAULT füllt ein leeres. Bauliste: "
     "{fill_designs} füllt die freien Entwürfe."},
    {"battle_forecast", &ComfortFeatures::battle_forecast, "Battle forecast", "Kampfprognose",
     "Roughly estimates how a battle will end, from what you know: where the attack is chosen, and at the fleet panel "
     "while the pointer is on a star with enemies.",
     "Schätzt grob, wie ein Kampf ausgeht, nach dem, was du weißt: bei der Wahl des Angriffs und im Flottenfenster, "
     "wenn der Zeiger auf einem Stern mit Gegnern steht."},
    {"undo_orders", &ComfortFeatures::undo_orders, "Take back orders", "Befehle zurücknehmen",
     "{undo} takes back the last order of the turn: map, fleet panel, colony, lists of colonies and planets, leaders, "
     "races.",
     "{undo} nimmt den letzten Befehl zurück: Karte, Flottenfenster, Kolonie, Kolonie- und Planetenliste, Anführer, "
     "Völker."},
    {"replays", &ComfortFeatures::replays, "Record the game", "Spiel aufzeichnen",
     "Records the game in its save; {replay} on the map plays it again, only to watch. Off: no new recording begins, "
     "one "
     "already begun goes on.",
     "Zeichnet das Spiel im Spielstand auf; {replay} auf der Karte spielt es zum Zusehen noch einmal ab. Aus: Es "
     "beginnt keine neue Aufzeichnung, eine begonnene läuft weiter."},
    {"show_tips", &ComfortFeatures::tips, "Tips", "Tipps",
     "A tip in a small window, once, where a key that you have switched on would help.",
     "Ein Tipp in einem kleinen Fenster, einmal, wo eine eingeschaltete Taste helfen würde."},
    {"tutorial_light", &ComfortFeatures::tutorial_light, "Tutorial: frames of light", "Einführung: Rahmen aus Licht",
     "The tutorial and the guides of campaigns mark the place to click with light: a ring round a star, a frame with "
     "round corners round everything else. Off: the place glows or stands in white corners.",
     "Einführung und Kampagnen zeigen mit Licht, wohin du klickst: ein Ring um einen Stern, sonst ein Rahmen. Aus: Die "
     "Stelle leuchtet oder steht in weißen Ecken."},
    {"turn_warning", &ComfortFeatures::turn_warning, "Ask before a forgotten order", "Frage bei vergessenem Auftrag",
     "Ask before a turn ends while a colony builds nothing or no research is chosen.",
     "Fragt vor dem Ende eines Spielzugs nach, wenn eine Kolonie nichts baut oder keine Forschung gewählt ist."},
    {"tooltips", &ComfortFeatures::tooltips, "Tooltips", "Kurzhilfen",
     "A short explanation where the pointer rests: the map, a colony, the colonies list, the leaders, a battle, the "
     "message log, the menus and a new game.",
     "Eine kurze Erklärung, wo der Zeiger ruht: Karte, Kolonie, Kolonieliste, Anführer, Kampf, Meldungsprotokoll, "
     "Menüs und neues Spiel."},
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
    {"battle_tiles", &ComfortFeatures::battle_tiles, "Battle panel in tiles", "Kampfleiste in Feldern",
     "Wide window: your ship at the left, the target at the right, in tiles with tabs. Off = the parts of the "
     "original.",
     "Breites Fenster: links dein Schiff, rechts das Ziel, in Feldern mit Reitern. Aus = die Teile des Originals."},
    {"battle_numbers", &ComfortFeatures::battle_numbers, "Weapons with numbers", "Waffen mit Zahlen",
     "Tiles of a battle, with enough room: damage of a shot and of all shots and the chance to hit beside the weapons.",
     "Felder im Kampf, wenn Platz ist: Schaden je Schuss und der Salve und die Trefferchance neben den Waffen."},
    {"battle_wait_all", &ComfortFeatures::battle_wait_all, "Battle: all ships wait", "Kampf: alle Schiffe warten",
     "{battle_wait_all}: your ships that have not acted yet let the enemy's go first. Needs ship initiative.",
     "{battle_wait_all}: deine Schiffe, die noch nicht dran waren, lassen die Gegner vor. Nur mit Schiffsinitiative."},
    {"battle_follow", &ComfortFeatures::battle_follow, "Battle: view follows the turn", "Kampf: Bild folgt dem Zug",
     "The view goes to your ship whose turn has come when it is not well in sight, and only then.",
     "Das Bild geht zu deinem Schiff, das an der Reihe ist, wenn es nicht gut zu sehen ist, und nur dann."},
    {"battle_hide_cloaked", &ComfortFeatures::battle_hide_cloaked, "Fully cloaked ships stay hidden",
     "Voll getarnte Schiffe bleiben verborgen",
     "While a ship with the better cloak is hidden, the pointer finds neither the ship nor its name. A ship with the "
     "ordinary cloak is found.",
     "Solange ein Schiff mit der besseren Tarnung verborgen ist, findet der Zeiger weder das Schiff noch seinen Namen. "
     "Ein Schiff mit der einfachen Tarnung findet er."},
    {"leaders_map_names", &ComfortFeatures::leader_names, "Names on the leaders' map", "Namen auf der Anführerkarte",
     "Leaders screen, wide window: your colonies and their leaders by name on the star map. Also its key N.",
     "Bildschirm der Anführer, breites Fenster: deine Kolonien und ihre Anführer mit Namen auf der Karte. Auch Taste "
     "N."},
    {"leaders_card", &ComfortFeatures::leader_card, "Leader card", "Steckbrief der Anführer",
     "Leaders screen, very wide window: one leader in full, with what every skill does. Also its key K.",
     "Bildschirm der Anführer, sehr breites Fenster: ein Anführer mit der Wirkung aller Fähigkeiten. Auch Taste K."},
    {"leaders_gifts", &ComfortFeatures::leader_gifts, "Technology a leader brings", "Mitgebrachte Technologie",
     "Leaders on offer: \"+ Tech\" on the portrait for a technology that is new to you; rest the pointer there, or "
     "open "
     "the hire box, for the names.",
     "Anführer zum Anheuern: \"+ Tech\" auf dem Bild für eine Technologie, die dir neu ist; die Namen stehen in der "
     "Kurzhilfe dort und im Fenster zum Anheuern."},
    {"map_tax_rate", &ComfortFeatures::tax_rate, "Tax rate", "Steuersatz",
     "Galaxy map: the tax rate stands beside the money of your empire.",
     "Sternenkarte: Der Steuersatz steht beim Geld deines Reichs."},
    {"map_buttons", &ComfortFeatures::map_buttons, "More buttons below the map", "Mehr Knöpfe unter der Karte",
     "Window of 16:9 or wider: DESIGN (ship design) and CODEX (encyclopedia) in the bar of the galaxy map. Needs the "
     "encyclopedia.",
     "Fenster ab 16:9: DESIGN (Schiffsentwurf) und CODEX (Enzyklopädie) in der Leiste der Sternenkarte. Nur mit "
     "Enzyklopädie."},
    {"campaign_goals", &ComfortFeatures::campaign_goals, "Campaign: goals in view", "Kampagne: Ziele im Blick",
     "Window of 16:9 or wider: the open goals of a campaign stand beside the galaxy map. After loading, three lines "
     "say where you are.",
     "Fenster ab 16:9: Die offenen Ziele einer Kampagne stehen neben der Sternenkarte. Nach dem Laden sagen drei "
     "Zeilen, wo du bist."},
    {"summary_settlers", &ComfortFeatures::settlers, "Settlers in the summary", "Siedler in der Übersicht",
     "The turn summary also lists your colonists on their way and the turn they arrive.",
     "Die Übersicht des Spielzugs nennt auch deine Kolonisten unterwegs und den Spielzug ihrer Ankunft."},
    {"research_chance", &ComfortFeatures::research_chance, "Research: chance", "Forschung: Chance",
     "Research screen: the chance that a project is finished with the next turn, beside its points.",
     "Forschungsfenster: die Chance auf den Durchbruch im nächsten Spielzug, neben den Punkten."},
    {"own_pictures", &ComfortFeatures::own_pictures, "Own pictures", "Eigene Bilder",
     "Council, audience, news and invaders in your own pictures (PNG, JPEG, WebP ...), if any are in the folder "
     "'pictures' beside the saves.",
     "Rat, Audienz, Nachrichten und Invasoren in eigenen Bildern (PNG, JPEG, WebP ...), falls im Ordner 'pictures' "
     "neben den Spielständen welche liegen."},
    {"own_sounds", &ComfortFeatures::own_sounds, "Own sounds", "Eigene Töne",
     "WAV, FLAC and OGG files take the place of music and sounds: from mods, and from the folder 'own-sounds' "
     "beside the saves.",
     "WAV-, FLAC- und OGG-Dateien ersetzen Musik und Töne: aus Mods und aus dem Ordner 'own-sounds' neben den "
     "Spielständen."},
    {"different_text", &ComfortFeatures::different_text, "Different text", "Andere Schrift",
     "The words on the buttons of the game menu (GAME on the galaxy map) in another lettering with clearer edges. Off "
     "= "
     "the usual one, like that of the original.",
     "Die Wörter auf den Knöpfen des Spielmenüs (GAME auf der Sternenkarte) in einer anderen Schrift mit klareren "
     "Kanten. Aus = die gewohnte Schrift wie im Original."},
    {"natural_names", &ComfortFeatures::natural_names, "Natural German names", "Natürlichere Namen",
     "With German game data: three races have more natural German names on every screen. Saved games do not change.",
     "Mit deutschen Spieldaten: Drei Völker heißen überall so, wie es auf Deutsch natürlicher klingt. Spielstände "
     "ändern sich nicht."},
    {"message_log", &ComfortFeatures::message_log, "Message log", "Meldungsprotokoll",
     "{messages} opens the messages of the last turns, newest first; a click goes to the place.",
     "{messages} öffnet die Meldungen der letzten Spielzüge, die neuesten zuerst; ein Klick führt zum Ort."},
    {"run_turns", &ComfortFeatures::run_turns, "Run turns", "Spielzüge durchlaufen",
     "{run_turns} ends one turn after the other until something needs your decision; any key or click stops it.",
     "{run_turns} beendet einen Spielzug nach dem anderen, bis etwas deine Entscheidung braucht; jede Taste und jeder "
     "Klick hält an."},
    {"stop_arrivals", &ComfortFeatures::stop_arrivals, "Arrivals", "Ankünfte",
     "The run stops when one of your ships has arrived at a star.",
     "Der Durchlauf hält an, wenn eines deiner Schiffe an einem Stern angekommen ist."},
    {"stop_fleets", &ComfortFeatures::stop_fleets, "Fleets of others", "Fremde Flotten",
     "The run stops when a fleet of another empire flies to a star with your colony, and when it is there.",
     "Der Durchlauf hält an, wenn eine fremde Flotte zu einem Stern mit deiner Kolonie fliegt und wenn sie dort ist."},
    {"stop_battles", &ComfortFeatures::stop_battles, "Battles", "Kämpfe",
     "The run stops after a battle, a lost colony or lost ships.",
     "Der Durchlauf hält nach einem Kampf, einer verlorenen Kolonie oder verlorenen Schiffen an."},
    {"stop_diplomacy", &ComfortFeatures::stop_diplomacy, "Diplomacy", "Diplomatie",
     "The run stops when another empire speaks to you or a treaty changes.",
     "Der Durchlauf hält an, wenn ein anderes Reich zu dir spricht oder sich ein Vertrag ändert."},
    {"stop_leaders", &ComfortFeatures::stop_leaders, "Leaders", "Anführer",
     "The run stops when a leader reaches a new level, is dismissed or joins you.",
     "Der Durchlauf hält an, wenn ein Anführer eine neue Stufe erreicht, entlassen wird oder zu dir stößt."},
    {"stop_spies", &ComfortFeatures::stop_spies, "Spies", "Spione",
     "The run stops when your spies or those of others report something.",
     "Der Durchlauf hält an, wenn deine Spione oder die anderer etwas melden."},
    {"stop_events", &ComfortFeatures::stop_events, "Events", "Ereignisse",
     "The run stops at a random event, a monster or a wave of invaders.",
     "Der Durchlauf hält bei einem Zufallsereignis, einem Monster oder einer Invasionswelle an."},
    {"stop_summary", &ComfortFeatures::stop_summary, "Turn summary", "Übersicht nach dem Spielzug",
     "The run stops when the turn summary would open by itself.",
     "Der Durchlauf hält an, wenn sich die Übersicht des Spielzugs von selbst öffnen würde."},
});

}  // namespace openmoo2
