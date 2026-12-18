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

// Sorted by id. An entry is a stub (implemented = false) until the Classic behaviour it changes is verified in the
// running original and the rule is written (ADR 0006). Source of the list: open-decisions 0.1 (owner, 2026-12-15).
constexpr std::array<RuleOptionDef, 51> kRegistry{{
    {"fix.ai.colony_job_loop", F, true, false, "AI colony job loop limit", "Begrenzung der KI-Kolonie-Schleife",
     "1.31: five loops that move population between farming, work and science have no iteration limit and can hang. "
     "Fix: they end after a limit.",
     "1.31: Fünf Schleifen, die Bevölkerung zwischen Landwirtschaft, Arbeit und Forschung verschieben, haben keine "
     "Grenze und können hängen. Fix: Sie enden nach einer Grenze."},
    {"fix.ai.colony_worth_flags", F, false, false, "AI colony worth uses the asked empire",
     "KI-Kolonie-Bewertung des gefragten Imperiums",
     "1.31: some flags of the AI colony worth are read from the colony's dominant race, not the empire asked. Fix: the "
     "asked empire is used. Changes AI choices.",
     "1.31: Manche Flags der KI-Kolonie-Bewertung werden von der Hauptrasse der Kolonie gelesen, nicht vom gefragten "
     "Imperium. Fix: das gefragte Imperium. Ändert KI-Entscheidungen."},
    {"fix.colony.repeat_cancel_after_purchase", F, true, true, "No money from cancelled repeat builds",
     "Kein Geld aus abgebrochenen Wiederholungsbauten",
     "1.31: cancelling the repeat of an item bought this turn keeps the money as stored production. Fix: no production "
     "from it. The order for such a queue is refused.",
     "1.31: Wird die Wiederholung eines in diesem Zug gekauften Postens abgebrochen, bleibt das Geld als Produktion. "
     "Fix: keine Produktion daraus. Der Befehl für eine solche Warteschlange wird abgelehnt."},
    {"fix.combat.damage_quirks", F, false, false, "Combat damage quirks", "Kampfschaden-Eigenheiten",
     "1.31: several combat rules misbehave (a special tested on the wrong record, extra structure damage applied "
     "twice, a dropped defence bonus and others). Fix: they follow the intended rules. Changes battle results.",
     "1.31: Mehrere Kampfregeln verhalten sich falsch (eine Spezialfähigkeit am falschen Datensatz geprüft, doppelter "
     "Strukturschaden, ein verworfener Verteidigungsbonus u. a.). Fix: Sie folgen den beabsichtigten Regeln. Ändert "
     "Kampfergebnisse."},
    {"fix.combat.explosion_draws", F, false, true, "Explosions without random draws",
     "Explosionen ohne Zufallsziehungen",
     "1.31: with the combat effects on, the explosion of a ship shakes the ships near it with draws from the game's "
     "random numbers, so a battle plays differently with effects on or off and with other explosion pictures. Fix: no "
     "draws; the exploding ship is gone before its blast hits. Changes battle results.",
     "1.31: Bei eingeschalteten Kampfeffekten schüttelt die Explosion eines Schiffs die Schiffe in der Nähe mit "
     "Ziehungen aus den Zufallszahlen des Spiels, daher verläuft ein Kampf mit und ohne Effekte und mit anderen "
     "Explosionsbildern verschieden. Fix: keine Ziehungen; das explodierende Schiff ist weg, bevor seine Druckwelle "
     "trifft. Ändert Kampfergebnisse."},
    {"fix.combat.immobile_ship_end", F, true, true, "Battle end with a ship that cannot move",
     "Kampfende mit einem Schiff ohne Geschwindigkeit",
     "1.31: at the end of a battle the drive of every ship is repaired until it can move; for a ship without combat "
     "speed, or one still held by enemy beams, the game hangs. Fix: the beams let go and such a ship keeps its drive "
     "as it is.",
     "1.31: Am Ende eines Kampfes wird der Antrieb jedes Schiffs repariert, bis es sich bewegen kann; bei einem Schiff "
     "ohne Kampfgeschwindigkeit oder einem, das noch von feindlichen Strahlen gehalten wird, hängt das Spiel. Fix: Die "
     "Strahlen lassen los, und ein solches Schiff behält seinen Antrieb, wie er ist."},
    {"fix.combat.no_weapon_result", F, true, false, "Defined result when no weapon fires",
     "Definiertes Ergebnis ohne feuernde Waffe",
     "1.31: the ship fire loop returns an unset value when no weapon slot held a weapon. Fix: a defined result "
     "(nothing fired).",
     "1.31: Die Schiffs-Feuerschleife liefert einen ungesetzten Wert, wenn kein Waffenplatz eine Waffe hielt. Fix: ein "
     "definiertes Ergebnis (nichts gefeuert)."},
    {"fix.combat.out_of_range_reads", F, true, false, "No out-of-range combat reads",
     "Keine Lesezugriffe außerhalb des Bereichs im Kampf",
     "1.31: combat reads the record just before a table when an owner is -1 or 255. Fix: such reads are skipped.",
     "1.31: Der Kampf liest den Datensatz vor einer Tabelle, wenn ein Besitzer -1 oder 255 ist. Fix: Solche "
     "Lesezugriffe entfallen."},
    {"fix.combat.screen_independent_rules", F, false, true, "Combat rules independent of the screen",
     "Kampfregeln unabhängig vom Bildschirm",
     "1.31: weapon arcs, explosions, the retreat flight and the losses of missiles and fighters to beams apply only "
     "with the combat effects on, and moving the view frees the cells of a destroyed ship for the computer player's "
     "next move. Fix: the rules are those of the effects "
     "on in any case, and the cells are freed after every destroyed ship. Changes battle results.",
     "1.31: Feuerwinkel, Explosionen, der Rückzugsflug und die Verluste von Raketen und Jägern durch Strahlen gelten "
     "nur mit eingeschalteten Kampfeffekten, und erst das "
     "Verschieben der Ansicht gibt die Felder eines zerstörten Schiffs für den nächsten Zug des Computerspielers frei. "
     "Fix: Es gelten immer die Regeln mit Effekten, und die Felder werden nach jedem zerstörten Schiff frei. Ändert "
     "Kampfergebnisse."},
    {"fix.combat.self_following_stack", F, true, false, "Stack that follows itself", "Stapel, der sich selbst folgt",
     "1.31: a combat stack whose target is itself never returns from the move routine. Fix: it is given a sensible "
     "move.",
     "1.31: Ein Kampfstapel, dessen Ziel er selbst ist, verlässt die Bewegungsroutine nie. Fix: Er bekommt eine "
     "sinnvolle Bewegung."},
    {"fix.combat.unreachable_faults", F, true, false, "Guard unreachable combat faults",
     "Absicherung unerreichbarer Kampffehler",
     "1.31: a few combat divides and table reads fail with unusual data (crew level above 4, zero divisors). Fix: they "
     "are guarded. No effect on valid games.",
     "1.31: Einige Kampfdivisionen und Tabellenzugriffe schlagen bei ungewöhnlichen Daten fehl (Besatzungsstufe über "
     "4, Nullteiler). Fix: Sie sind abgesichert. Keine Wirkung in gültigen Spielen."},
    {"fix.combat.zero_hp_stack", F, true, false, "Stack with 0 hit points", "Stapel mit 0 Trefferpunkten",
     "1.31: a stack whose unit has 0 hit points never leaves the damage loop. Fix: the loop ends.",
     "1.31: Ein Stapel, dessen Einheit 0 Trefferpunkte hat, verlässt die Schadensschleife nie. Fix: Die Schleife "
     "endet."},
    {"fix.council.candidate_unset", F, true, false, "Defined council candidate", "Definierter Ratskandidat",
     "1.31: the second council candidate keeps an old (at the first meeting unset) value when nobody qualifies. Fix: a "
     "defined value.",
     "1.31: Der zweite Ratskandidat behält einen alten (beim ersten Treffen ungesetzten) Wert, wenn sich niemand "
     "qualifiziert. Fix: ein definierter Wert."},
    {"fix.design.miniaturization_loop", F, true, true, "Miniaturization chain loop",
     "Schleife der Miniaturisierungskette",
     "1.31: a ship design that asks for the self-linked research field never leaves the miniaturization chain. Fix: "
     "the chain ends.",
     "1.31: Ein Schiffsentwurf, der das auf sich selbst verweisende Forschungsfeld verlangt, verlässt die "
     "Miniaturisierungskette nie. Fix: Die Kette endet."},
    {"fix.design.tech_of_player_zero", F, false, false, "Ship design uses the right empire",
     "Schiffsentwurf nutzt das richtige Imperium",
     "1.31: ship design always uses the technologies of empire 0. Fix: the given empire's. Changes AI designs.",
     "1.31: Der Schiffsentwurf nutzt immer die Technologien von Imperium 0. Fix: die des angegebenen Imperiums. Ändert "
     "KI-Entwürfe."},
    {"fix.economy.job_memory", F, false, true, "Colony output without remembered job values",
     "Kolonieertrag ohne gemerkte Arbeitswerte",
     "1.31: the job values per race of the last calculated colony are remembered until another colony comes, so a "
     "colony recalculated right after its values changed (a building sold in the deficit sale, minerals changed by an "
     "event) still produces with the old ones. Fix: every calculation uses the current values. Changes colony output "
     "in those turns.",
     "1.31: Die Arbeitswerte je Rasse der zuletzt berechneten Kolonie bleiben gemerkt, bis eine andere Kolonie kommt; "
     "eine Kolonie, die gleich nach einer Änderung neu berechnet wird (Gebäudeverkauf bei Defizit, Ereignis ändert "
     "Mineralien), erzeugt daher noch mit den alten Werten. Fix: Jede Berechnung nutzt die aktuellen Werte. Ändert "
     "den Kolonieertrag in diesen Zügen."},
    {"fix.events.victim_none", F, true, false, "Random event without victim", "Zufallsereignis ohne Opfer",
     "1.31: the victim picker removes a stale entry when no empire is in the population range. Fix: no event happens.",
     "1.31: Die Opferwahl entfernt einen veralteten Eintrag, wenn kein Imperium im Bevölkerungsbereich liegt. Fix: Es "
     "findet kein Ereignis statt."},
    {"fix.fleets.chain_bounds", F, true, true, "Fleet icon chain bounds", "Grenzen der Flottensymbolkette",
     "1.31: the fleet icon chain walk can run past a garbage head and crash the fleet screen. Fix: the walk is "
     "bounds-checked. Every list walk of the remake is bounds-checked anyway: no effect beyond the menu.",
     "1.31: Die Flottensymbolkette kann über einen ungültigen Kopf hinauslaufen und das Flottenbild abstürzen lassen. "
     "Fix: Die Kette wird geprüft. Jeder Listenlauf des Nachbaus wird ohnehin geprüft: keine Wirkung über das Menü "
     "hinaus."},
    {"fix.fleets.consumed_ship_revive", F, true, true, "Used colony ship cannot fly on",
     "Verbrauchtes Kolonieschiff fliegt nicht weiter",
     "1.31: a stale fleet list lets a colony or outpost ship that founded a colony fly on. Fix: it is used up. The "
     "remake reads the real ship state for every move order, so a used ship is always "
     "refused: no effect beyond the menu.",
     "1.31: Eine veraltete Flottenliste lässt ein Kolonie- oder Außenpostenschiff, das eine Kolonie gegründet hat, "
     "weiterfliegen. Fix: Es ist verbraucht. Der Nachbau liest für jeden Bewegungsbefehl den echten Schiffszustand, "
     "ein "
     "verbrauchtes Schiff wird daher immer abgelehnt: keine Wirkung über das Menü hinaus."},
    {"fix.galaxy.endless_loops", F, true, false, "Galaxy generator endless loops",
     "Endlosschleifen des Galaxiegenerators",
     "1.31: two stars at the same spot, or a star that cannot move closer to its home star, make the generator loop "
     "for ever. Fix: the star position is re-rolled.",
     "1.31: Zwei Sterne am selben Ort oder ein Stern, der sich seinem Heimatstern nicht nähern kann, lassen den "
     "Generator endlos laufen. Fix: Die Sternposition wird neu gewürfelt."},
    {"fix.galaxy.generator_quirks", F, false, false, "Galaxy generator quirks", "Eigenheiten des Galaxiegenerators",
     "1.31: the generator shares one non-food list between players, uses the body index as orbit slot and compares "
     "squared units with squared pixels. Fix: intended behaviour. Changes galaxies.",
     "1.31: Der Generator teilt eine Nicht-Nahrungs-Liste zwischen Spielern, nutzt den Körperindex als Bahnplatz und "
     "vergleicht Quadrateinheiten mit Quadratpixeln. Fix: beabsichtigtes Verhalten. Ändert Galaxien."},
    {"fix.galaxy.home_planet_minimum", F, false, true, "Guaranteed planets in home systems",
     "Garantierte Planeten in Heimatsystemen",
     "1.31: a home system gets planets in at most 3 attempts, so it can end up with fewer than 2. Fix: attempts go on "
     "after the "
     "third until there are at least 2. Changes only galaxies where 1.31 stays below 2.",
     "1.31: Ein Heimatsystem bekommt Planeten in höchstens 3 Versuchen und kann weniger als 2 haben. Fix: Die Versuche "
     "gehen nach "
     "dem dritten weiter, bis es mindestens 2 sind. Ändert nur Galaxien, in denen 1.31 unter 2 bleibt."},
    {"fix.galaxy.nebula_kind_repeat", F, false, false, "Nebula kinds do not repeat",
     "Nebelarten wiederholen sich nicht",
     "1.31: the check that nebula kinds do not repeat reads an uninitialised array and never rejects. Fix: it works. "
     "Changes maps.",
     "1.31: Die Prüfung gegen wiederholte Nebelarten liest ein nicht initialisiertes Feld und weist nie ab. Fix: Sie "
     "funktioniert. Ändert Karten."},
    {"fix.invaders.tables_in_save", F, false, true, "Invaders' tables in the save",
     "Tabellen der Invasoren im Spielstand",
     "1.31: the invaders' cost cut and cleared ship maxima change program data that no save holds: after loading they "
     "pay the full costs and build lost small ships again, and a new game in the same session keeps the cut costs. "
     "Fix: the tables go into the game's settings (sidecar or Remake save) and come back on load; a new game starts "
     "with the rule tables. No effect on a game that is not loaded.",
     "1.31: Kostensenkung und gelöschte Schiffsmaxima der Invasoren ändern Programmdaten, die kein Spielstand enthält: "
     "nach dem Laden zahlen sie wieder volle Kosten und bauen verlorene kleine Schiffe erneut, ein neues Spiel in "
     "derselben Sitzung behält die gesenkten Kosten. Fix: Die Tabellen werden in den Einstellungen des Spiels "
     "(Sidecar oder Remake-Spielstand) gespeichert und beim Laden wiederhergestellt; ein neues Spiel beginnt mit den "
     "Regeltabellen. Keine Wirkung auf ein Spiel, das nicht geladen wird."},
    {"fix.movement.endless_trip", F, true, false, "Endless trip planner", "Endlose Reiseplanung",
     "1.31: the trip planner never ends if a step cannot get closer to the destination. Fix: such a trip counts as "
     "impossible.",
     "1.31: Die Reiseplanung endet nie, wenn ein Schritt dem Ziel nicht näherkommt. Fix: Eine solche Reise gilt als "
     "unmöglich."},
    {"fix.newgame.advanced_start_lists", F, false, false, "Advanced start list quirks",
     "Eigenheiten der Erweiterten-Start-Listen",
     "1.31: advanced start sorts stale records, reads a table at index -1 and keeps a variable between empires. Fix: "
     "intended behaviour. Changes start choices.",
     "1.31: Der erweiterte Start sortiert veraltete Datensätze, liest eine Tabelle an Index -1 und behält eine "
     "Variable zwischen Imperien. Fix: beabsichtigtes Verhalten. Ändert Startwahlen."},
    {"fix.popup.colony_ship_count", F, true, true, "Colony ship count in the fleet tooltip",
     "Kolonieschiffzahl im Flotten-Tooltip",
     "1.31: the plural colony ship line of the fleet tooltip prints a leftover number from the text buffer instead of "
     "the count. Fix: it prints the real count.",
     "1.31: Die Kolonieschiff-Mehrzahlzeile des Flotten-Tooltips zeigt eine Restzahl aus dem Textpuffer statt der "
     "Anzahl. Fix: Sie zeigt die echte Anzahl."},
    {"fix.research.ai_pick_nothing_finishable", F, true, true, "AI research pick with nothing finishable",
     "KI-Forschungswahl ohne Abschließbares",
     "1.31: with no finishable technology at any limit the AI pick widens its limit for ever. Fix: it picks nothing.",
     "1.31: Gibt es keine abschließbare Technologie, weitet die KI-Wahl ihre Grenze endlos aus. Fix: Sie wählt "
     "nichts."},
    {"fix.research.ai_quirks", F, false, false, "AI research quirks", "Eigenheiten der KI-Forschung",
     "1.31: the AI compares the tier weight with the rival tier and uses player 0's research total for every AI. Fix: "
     "intended behaviour. Changes AI research.",
     "1.31: Die KI vergleicht das Stufengewicht mit der Rivalenstufe und nutzt die Forschungssumme von Spieler 0 für "
     "jede KI. Fix: beabsichtigtes Verhalten. Ändert die KI-Forschung."},
    {"fix.research.chain_self_loop", F, true, true, "Research chain self loop", "Selbstschleife der Forschungskette",
     "1.31: a research chain through the self-linked field (or field 0) loops for ever. Fix: the walk stops.",
     "1.31: Eine Forschungskette über das auf sich selbst verweisende Feld (oder Feld 0) läuft endlos. Fix: Der Lauf "
     "stoppt."},
    {"fix.specials.claimed_system_keeps_planets", F, true, true, "Claiming a special keeps planet specials",
     "Beanspruchte Besonderheit lässt Planetenbesonderheiten",
     "1.31: the turn after a ship claims a system special, the reset wipes the specials of that system's planets. Fix: "
     "they stay.",
     "1.31: Im Zug nach der Beanspruchung einer Systembesonderheit löscht das Zurücksetzen die Besonderheiten der "
     "Planeten des Systems. Fix: Sie bleiben."},
    {"fix.turn.economy_step_first", F, false, true, "Empire economy before colonies",
     "Imperiumswirtschaft vor den Kolonien",
     "1.31: each empire's money is booked after its colonies are calculated, so new costs are free in their first "
     "turn. Fix: the economy step runs first (as 1.40b23 does). Changes the turn results of every game.",
     "1.31: Das Geld jedes Imperiums wird nach der Berechnung der Kolonien gebucht, neue Kosten fallen im ersten Zug "
     "nicht an. Fix: Der Wirtschaftsschritt läuft zuerst. Ändert die Zugergebnisse jedes Spiels."},
    {"fix.ui.colony_text_double_count", F, true, false, "Colony screen text double count",
     "Doppelzählung im Kolonie-Text",
     "1.31: the colony screen food text adds replicated food again and the research breakdown counts a special bonus "
     "twice (text only). Fix: the texts are right.",
     "1.31: Der Nahrungstext des Koloniebilds addiert replizierte Nahrung erneut, die Forschungsaufschlüsselung zählt "
     "einen Spezialbonus doppelt (nur Text). Fix: Die Texte stimmen."},
    {"fix.ui.modem_info_button_disabled", F, true, true, "Modem info button disabled",
     "Modem-Info-Schaltfläche gesperrt",
     "1.31: the modem info button is active although modem play does not exist in the remake. Fix: disabled. The "
     "remake has no modem play and no such button: no effect beyond the menu.",
     "1.31: Die Modem-Info-Schaltfläche ist aktiv, obwohl es Modemspiel nicht gibt. Fix: gesperrt. Der Nachbau hat "
     "kein Modemspiel und keinen solchen Knopf: keine Wirkung über das Menü hinaus."},
    {"fix.ui.no_false_vesa_message", F, true, true, "No false graphics-mode message",
     "Keine falsche Grafikmodus-Meldung",
     "1.31: a graphics-mode warning can appear although the mode works. Fix: the warning is only shown when needed. "
     "The remake has no such warning: no effect beyond the menu.",
     "1.31: Eine Grafikmodus-Warnung kann erscheinen, obwohl der Modus funktioniert. Fix: Sie erscheint nur, wenn "
     "nötig. Der Nachbau hat keine solche Warnung: keine Wirkung über das Menü hinaus."},
    {"fix.ui.no_last_race_button_multiplayer", F, true, true, "No last-race button in multiplayer",
     "Kein Letztes-Volk-Knopf im Mehrspieler",
     "1.31: the last-race button is offered in multiplayer games. Fix: it is not offered there. The remake has no such "
     "button: no effect beyond the menu.",
     "1.31: Der Knopf für das zuletzt gespielte Volk wird im Mehrspielerspiel angeboten. Fix: nicht dort. Der Nachbau "
     "hat keinen solchen Knopf: keine Wirkung über das Menü hinaus."},
    {"fix.ui.race_selection_custom_button", F, true, true, "Custom race button and picture",
     "Eigenes-Volk-Knopf und -Bild",
     "1.31: the custom race button and picture choice slip (the wrong picture after Escape). Fix: the chosen picture "
     "stays. The remake passes the chosen picture on directly: no effect beyond the menu.",
     "1.31: Knopf und Bildwahl des eigenen Volkes rutschen (falsches Bild nach Escape). Fix: Das gewählte Bild "
     "bleibt. Der Nachbau reicht das gewählte Bild direkt weiter: keine Wirkung über das Menü hinaus."},
    {"fix.ui.redraw_bounds_checks", F, true, true, "Redraw bounds checks", "Grenzprüfungen beim Neuzeichnen",
     "1.31: 14 redraw routines do not check their bounds and can draw outside the screen. Fix: they are checked. The "
     "remake clips every drawing: no effect beyond the menu.",
     "1.31: 14 Zeichenroutinen prüfen ihre Grenzen nicht und können außerhalb des Bildschirms zeichnen. Fix: Sie "
     "werden geprüft. Der Nachbau beschneidet jedes Zeichnen: keine Wirkung über das Menü hinaus."},
    {"opt.combat.special_destroys_with_initiative", O, true, true, "Destroying specials with ship initiative",
     "Zerstörende Spezialwaffen mit Schiffsinitiative",
     "1.31: with ship initiative on, a ship-destroying special weapon only holds the target. Option: it destroys it "
     "on the third turn, as without ship initiative.",
     "1.31: Mit Schiffsinitiative hält eine schiffszerstörende Spezialwaffe das Ziel nur fest. Option: Sie zerstört "
     "es in der dritten Runde, wie ohne Schiffsinitiative."},
    {"opt.galaxy.double_stars", O, false, true, "Twice the stars", "Doppelt so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: twice as many (40, 72, 108, 142) on a map "
     "1.4 times as wide and high; the map shows the whole galaxy smaller. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: doppelt so viele (40, 72, 108, "
     "142) auf einer 1,4-mal so breiten und hohen Karte; die Karte zeigt die ganze Galaxie kleiner. Nur "
     "Remake-Spielstände."},
    {"opt.galaxy.no_black_holes", O, false, true, "No black holes", "Keine Schwarzen Löcher",
     "1.31: some stars are black holes (more in organic rich galaxies). Option: no star is a black hole; the weight "
     "goes to no other class, so the galaxy differs from the same seed without it.",
     "1.31: Manche Sterne sind Schwarze Löcher (mehr in organisch reichen Galaxien). Option: Kein Stern ist ein "
     "Schwarzes Loch; die Galaxie weicht von der ohne Option mit gleichem Startwert ab."},
    {"opt.galaxy.no_nebulae", O, false, true, "No nebulae", "Keine Nebel",
     "1.31: a galaxy has up to four nebulae. Option: none. Changes the galaxy of a seed.",
     "1.31: Eine Galaxie hat bis zu vier Nebel. Option: keine. Ändert die Galaxie eines Startwerts."},
    {"opt.galaxy.no_orion", O, false, true, "No Orion system", "Kein Orion-System",
     "1.31: star 0 is always the Orion system with its guardian. Option: there is no Orion system and no guardian; "
     "star 0 is an ordinary star. The Orion bonus of the council and the Orion score do not apply.",
     "1.31: Stern 0 ist immer das Orion-System mit Wächter. Option: Es gibt kein Orion-System und keinen Wächter; "
     "Stern 0 ist ein gewöhnlicher Stern. Orion-Bonus im Rat und Orion-Punkte entfallen."},
    {"opt.galaxy.no_space_monsters", O, false, true, "No space monsters", "Keine Weltraummonster",
     "1.31: the difficulty gives some stars a space monster that guards a planet. Option: none are placed.",
     "1.31: Je nach Schwierigkeit bewacht ein Weltraummonster einen Planeten. Option: Es werden keine platziert."},
    {"opt.galaxy.no_splinter_worlds", O, false, true, "No splinter worlds", "Keine Splitterwelten",
     "1.31: some planets start as splinter colonies. Option: none are generated.",
     "1.31: Manche Planeten beginnen als Splitterkolonien. Option: Es werden keine erzeugt."},
    {"opt.galaxy.no_wormholes", O, false, true, "No wormholes", "Keine Wurmlöcher",
     "1.31: stars get wormholes that link two distant systems. Option: none are generated.",
     "1.31: Sterne bekommen Wurmlöcher, die zwei ferne Systeme verbinden. Option: Es werden keine erzeugt."},
    {"opt.galaxy.rich_neighbour_planet", O, false, true, "Stronger neighbour planet", "Stärkerer Nachbarplanet",
     "1.31: a star with a planet lies near each home, but it can be small and poor. Option: its first planet is made "
     "at least large and mineral rich (no extra random draws).",
     "1.31: Nahe jedem Heimatsystem liegt ein Stern mit Planet, der klein und arm sein kann. Option: Sein erster "
     "Planet wird mindestens groß und mineralreich (ohne zusätzliche Zufallszahlen)."},
    {"opt.galaxy.richer_home_systems", O, false, true, "Richer home systems", "Reichere Heimatsysteme",
     "1.31: a home system gets planets in at most 3 attempts, so it can end with only 2. Option: attempts go on until "
     "the home system has 4 planets.",
     "1.31: Ein Heimatsystem bekommt Planeten in höchstens 3 Versuchen und kann bei 2 enden. Option: Die Versuche "
     "laufen, bis das Heimatsystem 4 Planeten hat."},
    {"opt.newgame.extra_tech_age_and_cluster_size", O, true, false, "Extra start tech age and galaxy size",
     "Zusätzliches Starttechzeitalter und Galaxiegröße",
     "1.31 has the start tech ages and galaxy sizes of the original list. Option: one more tech age and one more "
     "(cluster) galaxy size on the new game screen.",
     "1.31 kennt die Starttechzeitalter und Galaxiegrößen der Originalliste. Option: ein weiteres Zeitalter und eine "
     "weitere (Haufen-)Galaxiegröße im Neues-Spiel-Bild."},
    {"opt.tech.cloak_expires_for_all_players", O, false, true, "Cloaking wears off for every player",
     "Tarnung lässt für jeden Spieler nach",
     "1.31: with ship initiative on, a cloaking technology wears off (and cloaks come back) only for player 0. "
     "Option: for every player.",
     "1.31: Mit Schiffsinitiative lässt eine Tarntechnologie nur für Spieler 0 nach (und nur dessen Tarnung kehrt "
     "zurück). Option: für jeden Spieler."},
    {"opt.view.cloaked_ships_stay_hidden", O, false, true, "Cloaked ships stay hidden on the map",
     "Getarnte Schiffe bleiben auf der Karte verborgen",
     "1.31: cloaked, stealthy or phased ships can show on the galaxy map. Option: they stay hidden.",
     "1.31: Getarnte, unauffällige oder phasenverschobene Schiffe können auf der Galaxiekarte erscheinen. Option: Sie "
     "bleiben verborgen."},
}};

std::vector<std::string> collect(std::span<const RuleOptionDef> registry, RuleMode mode, bool recommended_only) {
    std::vector<std::string> out;
    for (const RuleOptionDef& d : registry) {
        if (!selectable_in(d, mode)) {
            continue;
        }
        // Classic Recommended needs the flag; Remake Recommended = every fix and every option with the flag (the
        // owner has removed none; map generator and other game-setup switches are not flagged: they stay off).
        if (recommended_only && !d.recommended && (mode == RuleMode::classic || d.kind == RuleOptionKind::opt)) {
            continue;
        }
        out.emplace_back(d.id);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool word_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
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

std::vector<std::string> sanitize_rule_options(std::span<const RuleOptionDef> registry, RuleMode mode,
                                               std::vector<std::string> remembered, std::size_t* dropped) {
    std::sort(remembered.begin(), remembered.end());
    remembered.erase(std::unique(remembered.begin(), remembered.end()), remembered.end());
    std::vector<std::string> kept;
    std::size_t gone = 0;
    for (std::string& id : remembered) {
        const RuleOptionDef* d = find_rule_option(registry, id);
        if (d != nullptr && selectable_in(*d, mode)) {
            kept.push_back(std::move(id));
        } else {
            ++gone;
        }
    }
    if (dropped != nullptr) {
        *dropped = gone;
    }
    return kept;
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
