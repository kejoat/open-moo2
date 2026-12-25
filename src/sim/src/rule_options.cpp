// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The registry of the rule options and the checks on a chosen set.
#include "openmoo2/sim/rule_options.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"

namespace openmoo2::sim {
namespace {

// Short names for the two kinds in the table below.
constexpr auto F = RuleOptionKind::fix;
constexpr auto O = RuleOptionKind::opt;

// Sorted by id. An entry is a stub (implemented = false) until the Classic behaviour it changes is verified in the
// running original and the rule is written (ADR 0006). Source of the list: open-decisions 0.1 (owner, 2026-12-15).
constexpr std::array<RuleOptionDef, 174> kRegistry{{
    {"fix.ai.character_picks", F, false, true, "Characters fit the race picks",
     "Charaktere passen zu den Volkseigenschaften",
     "1.31: the goals, ships and weapons a computer player prefers are drawn from its race picks, but better ship "
     "attack, better ship defence and much food count for nothing. Fix: every pick counts. Different opponents in "
     "every new game.",
     "1.31: Ziele, Schiffe und Waffen, die ein Computergegner bevorzugt, werden aus seinen Volkseigenschaften gelost, "
     "aber besserer Schiffsangriff, bessere Schiffsverteidigung und viel Nahrung zählen nichts. Fix: Jede Eigenschaft "
     "zählt. Andere Gegner in jedem neuen Spiel."},
    {"fix.ai.colony_worth_flags", F, false, true, "AI rates colonies with its own traits",
     "KI bewertet Kolonien mit eigenen Merkmalen",
     "1.31: an AI rates a colony with the food, water and gravity traits of the colonists, not its own, and picks "
     "defence buildings with the costs and the danger mark of another colony. Fix: its own traits and the right "
     "colony. Changes AI play.",
     "1.31: Die KI bewertet eine Kolonie mit den Nahrungs-, Wasser- und Schwerkraft-Merkmalen der Kolonisten "
     "statt den eigenen und wählt Abwehranlagen mit Kosten und Gefahrenmarke einer anderen Kolonie. Fix: eigene "
     "Merkmale, richtige Kolonie. Ändert das KI-Spiel."},
    {"fix.ai.fighter_space", F, false, true, "Fighters take the space they need", "Jäger brauchen ihren Platz",
     "1.31: when a computer player designs a ship, the two larger kinds of fighters count with the space of the "
     "smallest kind, so the ship carries more weapons than fit. Fix: they count with their real space, as for you. "
     "Such ships of the computer players get weaker.",
     "1.31: Entwirft ein Computergegner ein Schiff, zählen die zwei größeren Arten von Jägern nur mit dem Platz der "
     "kleinsten, und das Schiff trägt mehr Waffen, als hineinpassen. Fix: Sie zählen mit ihrem wahren Platz, wie bei "
     "dir. Solche Schiffe der Computergegner werden schwächer."},
    {"fix.colony.base_needs_place", F, true, true, "Settlement base only with a free planet",
     "Siedlungsbasis nur mit freiem Planeten",
     "1.31: the base that settles a planet of the same star is offered although only another empire's outpost is left "
     "there, and is scrapped when it is finished. When the star is full, other finished bases vanish without a word, "
     "and giving up one gives up all. Fix: it needs a free planet or an own outpost, a message tells what is scrapped, "
     "and one YES gives up one base.",
     "1.31: Die Basis, die einen Planeten desselben Sterns besiedelt, wird angeboten, obwohl dort nur noch ein fremder "
     "Außenposten ist, und nach dem Bau verschrottet. Ist der Stern voll, verschwinden andere fertige Basen ohne ein "
     "Wort, und wer eine aufgibt, verliert alle. Fix: Sie braucht einen freien Planeten oder eigenen Außenposten, eine "
     "Meldung nennt das Verschrottete, und ein JA gibt eine Basis auf."},
    {"fix.colony.bought_item_locked", F, true, true, "Nothing goes before a bought item",
     "Nichts kommt vor einen gekauften Auftrag",
     "1.31: a line of the build queue picked up before the purchase stays picked, so the next item goes before the "
     "bought one and gets the production that was paid for. Fix: the bought item stays first.",
     "1.31: Eine vor dem Kauf aufgenommene Zeile der Bauliste bleibt aufgenommen, der nächste Auftrag kommt daher vor "
     "den gekauften und bekommt die bezahlte Produktion. Fix: Der gekaufte Auftrag bleibt vorn.",
     true},
    {"fix.colony.foreign_outpost_safe", F, false, true, "No settling on a foreign outpost",
     "Kein Siedeln auf fremden Außenposten",
     "1.31: a settlement base or a colony ship may be put on a planet with another empire's outpost; the outpost "
     "becomes your colony, without a fight or a word. Fix: the choice of the planet refuses it, an outpost has to be "
     "conquered. In no recommended set, because it changes the game.",
     "1.31: Eine Siedlungsbasis oder ein Kolonieschiff darf auf einen Planeten mit einem fremden Außenposten gesetzt "
     "werden; der Außenposten wird deine Kolonie, ohne Kampf und ohne ein Wort. Fix: Die Auswahl des Planeten lehnt "
     "das ab, einen Außenposten muss man erobern. In keiner empfohlenen Auswahl, weil es das Spiel ändert."},
    {"fix.colony.garrison_limit", F, false, true, "Trained troops stay in a full colony",
     "Ausgebildete Truppen bleiben in vollen Kolonien",
     "1.31: a colony with many people trains a ground unit every five turns and disbands it in the next turn, because "
     "two different limits are used. Fix: units stay as long as the population allows them. A few more troops. Not "
     "recommended for now, in neither mode: in our test games the computer players ended with fewer colonies, about "
     "three on average.",
     "1.31: Eine Kolonie mit vielen Bewohnern bildet alle fünf Züge eine Bodeneinheit aus und löst sie im nächsten Zug "
     "wieder auf, weil zwei verschiedene Grenzen gelten. Fix: Einheiten bleiben, solange die Bevölkerung sie erlaubt. "
     "Etwas mehr Truppen. Vorerst in keinem Modus empfohlen: In unseren Testspielen hatten die Computergegner am Ende "
     "weniger Kolonien, im Mittel etwa drei."},
    {"fix.colony.refit_taken_back", F, false, true, "Cancelled refit keeps the ship",
     "Abgebrochener Umbau behält das Schiff",
     "1.31: a refit that was just ordered costs the ship when it is taken out of the queue again or the build screen "
     "is "
     "left with CANCEL. Fix: until the build screen is left with OK, the ship stays as it was, without a question. A "
     "refit ordered before is still lost with its ship when it is taken out.",
     "1.31: Ein eben bestellter Umbau kostet das Schiff, wenn man ihn wieder aus der Bauliste nimmt oder den "
     "Bauschirm mit CANCEL verlässt. Fix: Bis man den Bauschirm mit OK verlässt, bleibt das Schiff, wie es war, ohne "
     "Frage. Ein früher bestellter Umbau geht weiter mit dem Schiff verloren, wenn man ihn herausnimmt."},
    {"fix.colony.repeat_cancel_after_purchase", F, true, true, "No money from cancelled repeat builds",
     "Kein Geld aus abgebrochenen Wiederholungsbauten",
     "1.31: cancelling the repeat of an item bought this turn keeps the money as stored production. Fix: no production "
     "from it. The order for such a queue is refused.",
     "1.31: Wird die Wiederholung eines in diesem Zug gekauften Postens abgebrochen, bleibt das Geld als Produktion. "
     "Fix: keine Produktion daraus. Der Befehl für eine solche Warteschlange wird abgelehnt."},
    {"fix.colony.settler_job_check", F, true, true, "Farmers sent by the fields of their new home",
     "Siedler als Bauern nach den Feldern am Ziel",
     "1.31: colonists put down on the farmers of another colony are checked against the fields of the colony they "
     "leave. From a world without fields they are refused, and to one they are accepted. Fix: the fields of their new "
     "colony count.",
     "1.31: Kolonisten, die man auf die Bauern einer anderen Kolonie setzt, werden nach den Feldern der Kolonie "
     "geprüft, die sie verlassen. Von einer Welt ohne Felder werden sie abgelehnt, zu einer solchen angenommen. Fix: "
     "Die Felder am Ziel zählen."},
    {"fix.colony.spy_without_room", F, false, true, "Spy without room", "Spion ohne Platz",
     "1.31: a spy that finds no room (63) brings 101 BC for 100 production, twice as much as trade goods, and the item "
     "behind the spies is lost from the build queue. Fix: it brings as much as trade goods, and the next item stays.",
     "1.31: Ein Spion, der keinen Platz mehr findet (63), bringt 101 BC für 100 Produktion, doppelt so viel wie "
     "Handelsgüter, und der Auftrag hinter den Spionen fällt aus der Bauliste. Fix: Er bringt so viel wie "
     "Handelsgüter, und der nächste Auftrag bleibt."},
    {"fix.combat.battle_signs", F, true, true, "Signs in battle tell the truth", "Anzeigen im Kampf stimmen",
     "1.31: the word for a ship that cannot move comes and goes a round late; a weapon without ammunition looks the "
     "same switched on and off; missiles point the wrong way after their target jumped, and so do fighters on their "
     "way home; a leader is heard when ships without one explode. Fix: these signs fit what happens. Pictures and "
     "sound only.",
     "1.31: Das Wort für ein unbewegliches Schiff kommt und geht eine Runde zu spät; eine Waffe ohne Munition sieht "
     "an- und abgeschaltet gleich aus; Raketen zeigen nach einem Sprung ihres Ziels in die falsche Richtung, ebenso "
     "Jäger auf dem Heimweg; ein Offizier ist zu hören, wenn Schiffe ohne Offizier explodieren. Fix: Diese Anzeigen "
     "stimmen. Nur Bild und Ton."},
    {"fix.combat.black_hole_retreat", F, false, true, "No retreat out of a black hole",
     "Kein Rückzug aus einem Schwarzen Loch",
     "1.31: a ship held by an artificial black hole can still leave the battle if it had its order before and the "
     "attacker has no loaded ordinary beam weapon left. Fix: a ship that cannot move at the start of its turn stays. "
     "Changes such battles.",
     "1.31: Ein Schiff in einem künstlichen Schwarzen Loch kann den Kampf noch verlassen, wenn es den Befehl vorher "
     "bekam und der Angreifer keine geladene gewöhnliche Strahlenwaffe mehr hat. Fix: Ein Schiff, das sich zu Beginn "
     "seines Zuges nicht bewegen kann, bleibt. Ändert solche Kämpfe."},
    {"fix.combat.bombing_loads", F, false, true, "Bombing drops every bomb", "Die Bombardierung wirft jede Bombe ab",
     "1.31, tactical battles on: a bombardment has ten rounds, but each round takes two loads, so bombs fall in five "
     "of them and fighters never fly. The forecast shows just that. Fix: one load a round, and fighters bomb once. "
     "Bombing gets twice as strong, for the computer players too. That is why it is not recommended for now, in "
     "neither mode.",
     "1.31, mit taktischen Kämpfen: Eine Bombardierung hat zehn Runden, aber jede kostet zwei Ladungen, so fallen "
     "Bomben nur in fünf, und Jäger fliegen nie. Die Vorschau zeigt genau das. Fix: eine Ladung je Runde, und Jäger "
     "werfen einmal Bomben. Bombardieren wird doppelt so stark, auch für die Computergegner. Darum ist es vorerst in "
     "keinem Modus empfohlen."},
    {"fix.combat.broken_cloak", F, false, true, "A broken cloak hides no ship", "Defekte Tarnung verbirgt kein Schiff",
     "1.31: a ship stays hidden when its hiding device is destroyed, and it hides again after a shot. Fix: it "
     "is seen at once and stays so until the device is repaired. Changes battles.",
     "1.31: Ein Schiff bleibt verborgen, wenn sein Tarngerät zerstört ist, und verbirgt sich auch nach einem "
     "Schuss wieder. Fix: Es ist sofort zu sehen, bis das Gerät repariert ist. Ändert Kämpfe."},
    {"fix.combat.broken_weapon_fires", F, false, true, "Broken weapons do not fire", "Zerstörte Waffen feuern nicht",
     "1.31: weapons that are destroyed after they were loaded for the turn still fire in that turn. Fix: only weapons "
     "that still work fire. Changes battles.",
     "1.31: Waffen, die zerstört werden, nachdem sie für den Zug geladen wurden, feuern in diesem Zug trotzdem. Fix: "
     "Nur Waffen, die noch arbeiten, feuern. Ändert Kämpfe."},
    {"fix.combat.capture_crew", F, false, true, "Crew experience counts in a capture",
     "Erfahrung der Besatzung zählt beim Entern",
     "1.31: the experience of the crews counts when marines raid a ship, and the computer counts on it when it plans a "
     "boarding, but it has no effect when they try to capture the ship. Fix: it counts there in the same way. Changes "
     "battles.",
     "1.31: Die Erfahrung der Besatzungen zählt bei einem Überfall, und der Computer rechnet damit, wenn er das Entern "
     "plant, aber beim Versuch, das Schiff zu erobern, hat sie keine Wirkung. Fix: Sie zählt dort genauso. Ändert "
     "Kämpfe."},
    {"fix.combat.captured_carrier_fighters", F, false, true, "Fighters of a taken ship stay loyal",
     "Jäger eines geenterten Schiffs bleiben treu",
     "1.31: fighters whose carrier is taken by the enemy turn against their own side once they lose their "
     "target. Fix: they look for an enemy of their own side; without one they are gone. Changes battles.",
     "1.31: Jäger, deren Trägerschiff der Feind entert, wenden sich gegen die eigene Seite, sobald sie ihr "
     "Ziel verlieren. Fix: Sie suchen einen Feind ihrer eigenen Seite; gibt es keinen, sind sie verloren. "
     "Ändert Kämpfe."},
    {"fix.combat.captured_retreat", F, false, true, "A captured ship does not retreat",
     "Ein gekapertes Schiff zieht sich nicht zurück",
     "1.31: when boarding shuttles take a ship while it is turning to leave the battle, it leaves all the same, with "
     "its new owner. Fix: it stays, as a ship does that is taken a moment earlier. Changes such battles.",
     "1.31: Erobern Entermannschaften aus Shuttles ein Schiff, während es sich zum Verlassen des Kampfes dreht, "
     "verlässt "
     "es ihn trotzdem, mit seinem neuen Besitzer. Fix: Es bleibt, wie ein Schiff, das einen Augenblick früher erobert "
     "wird. Ändert solche Kämpfe."},
    {"fix.combat.damage_quirks", F, false, true, "Combat damage slips", "Schadensfehler im Kampf",
     "1.31: a ship's evasion special can save a missile, structure-breaking weapons do their extra damage twice, "
     "faster missiles are no harder to hit, and in quick battles a ship goes on firing at a destroyed target. "
     "Fix: none of this. Changes battles.",
     "1.31: Das Ausweich-Extra eines Schiffs kann eine Rakete retten, strukturbrechende Waffen machen ihren "
     "Zusatzschaden doppelt, schnellere Raketen sind nicht schwerer zu treffen, und in Schnellkämpfen feuert ein "
     "Schiff weiter auf ein zerstörtes Ziel. Fix: nichts davon. Ändert Kämpfe."},
    {"fix.combat.defence_range_at_moment", F, false, true, "Defensive fire at the real distance",
     "Abwehrfeuer auf die wahre Entfernung",
     "1.31: a ship that flies past is shot at as if it still stood where its move began, so it is hardly hit. "
     "Fix: the distance and the side at that moment count. Changes battles.",
     "1.31: Auf ein vorbeifliegendes Schiff wird geschossen, als stünde es noch am Anfang seines Zuges; es "
     "wird kaum getroffen. Fix: Entfernung und Seite in diesem Augenblick zählen. Ändert Kämpfe."},
    {"fix.combat.explosion_draws", F, false, true, "Explosions without random draws",
     "Explosionen ohne Zufallsziehungen",
     "1.31: with the combat effects on, the explosion of a ship shakes the ships near it with draws from the game's "
     "random numbers, so a battle plays differently with effects on or off and with other explosion pictures. Fix: no "
     "draws; the exploding ship is gone before its blast hits. Changes battle results.",
     "1.31: Bei eingeschalteten Kampfeffekten schüttelt die Explosion eines Schiffs die Schiffe in der Nähe mit "
     "Ziehungen aus den Zufallszahlen des Spiels, daher verläuft ein Kampf mit und ohne Effekte und mit anderen "
     "Explosionsbildern verschieden. Fix: keine Ziehungen; das explodierende Schiff ist weg, bevor seine Druckwelle "
     "trifft. Ändert Kampfergebnisse."},
    {"fix.combat.fast_ships_without_drive", F, false, true, "Fast ships fight without a drive",
     "Schnelle Schiffe kämpfen ohne Antrieb",
     "1.31: a race with fast ships reaches other stars before it has a drive, but in a battle such a ship stands still "
     "and counts as an orbital base: it is placed beside the planet and turns on the spot, and when it is lost or "
     "attacks, the colony can lose its orbital base. Fix: it is a ship and moves with the bonus of its race. Changes "
     "such battles.",
     "1.31: Eine Rasse mit schnellen Schiffen erreicht andere Sterne, bevor sie einen Antrieb hat, aber im Kampf steht "
     "ein solches Schiff still und zählt als Orbitalbasis: Es steht neben dem Planeten und dreht sich auf der Stelle, "
     "und geht es verloren oder greift es an, kann die Kolonie ihre Orbitalbasis verlieren. Fix: Es ist ein Schiff und "
     "bewegt sich mit dem Bonus seiner Rasse. Ändert solche Kämpfe."},
    {"fix.combat.fighter_aim_point", F, false, true, "Fighters strike alike from every side",
     "Jäger treffen von jeder Seite gleich",
     "1.31: fighters aim to the right of the target, so from the right they strike at once and from the left "
     "often a turn later. Fix: they aim at its middle. Changes battles.",
     "1.31: Jäger zielen rechts neben das Ziel. Von rechts treffen sie sofort, von links oft erst eine Runde "
     "später. Fix: Sie zielen auf seine Mitte. Ändert Kämpfe."},
    {"fix.combat.fighter_beam_maximum", F, false, true, "Fighter beams keep their maximum",
     "Jägerstrahlen halten ihr Maximum ein",
     "1.31: a fighter beam that hits fully does one point more than the maximum of its weapon. Fix: the "
     "maximum is the limit. Changes battles.",
     "1.31: Ein voller Treffer eines Jägerstrahls macht einen Punkt mehr als das Maximum seiner Waffe. Fix: "
     "Das Maximum ist die Grenze. Ändert Kämpfe."},
    {"fix.combat.fighters_reload", F, false, true, "Every fighter that comes home counts",
     "Jeder heimkehrende Jäger zählt",
     "1.31: four fighters fill a bay and the rest is lost: when 11 of 12 come home, one of three bays is gone, "
     "also after the battle. Fix: the bays stay, and the fighters that came home start again. Changes battles.",
     "1.31: Vier Jäger füllen einen Hangar, der Rest geht verloren: Kehren 11 von 12 heim, fehlt einer von "
     "drei Hangars, auch nach dem Kampf. Fix: Die Hangars bleiben, und die heimgekehrten Jäger starten wieder. "
     "Ändert Kämpfe."},
    {"fix.combat.fled_ship_saved", F, false, true, "A ship that got away is not lost",
     "Ein entkommenes Schiff ist nicht verloren",
     "1.31: when enemy fire breaks half of a ship's drive while it leaves a battle, the ship gets away, but it counts "
     "as destroyed when the battle is over. Fix: it comes home with its damage and its officer. Changes such battles.",
     "1.31: Zerstört feindliches Feuer die Hälfte des Antriebs eines Schiffs, während es einen Kampf verlässt, "
     "entkommt das Schiff, zählt nach dem Kampf aber als zerstört. Fix: Es kommt beschädigt und mit seinem Offizier "
     "davon. Ändert solche Kämpfe.",
     true},
    {"fix.combat.frozen_ship_out", F, false, true, "Frozen ships are out of the battle",
     "Eingefrorene Schiffe sind aus dem Kampf",
     "1.31: a ship in suspended time can be boarded, and its jammer and its block against retreats go on "
     "working. Losing one of two such weapons sets both victims free. Fix: no boarding, those devices rest, "
     "and one lost weapon frees one ship. Changes battles.",
     "1.31: Ein eingefrorenes Schiff kann geentert werden, und sein Störsender und seine Rückzugssperre "
     "arbeiten weiter. Der Verlust einer von zwei Einfrierwaffen befreit beide Opfer. Fix: Kein Entern, diese "
     "Geräte ruhen, und eine verlorene Waffe befreit ein Schiff. Ändert Kämpfe."},
    {"fix.combat.hidden_ship_untouchable", F, false, true, "Fully hidden ships are out of reach",
     "Ganz verborgene Schiffe sind unerreichbar",
     "1.31: a fully hidden ship cannot be shot at, but a player can board it, and area weapons and explosions "
     "hurt it. Fix: neither is possible. Changes battles.",
     "1.31: Auf ein ganz verborgenes Schiff kann niemand schießen, aber ein Spieler kann es entern, und "
     "Flächenwaffen und Explosionen treffen es. Fix: Beides ist nicht möglich. Ändert Kämpfe."},
    {"fix.combat.immobile_ship_end", F, true, true, "Battle end with a ship that cannot move",
     "Kampfende mit einem Schiff ohne Geschwindigkeit",
     "1.31: at the end of a battle the drive of every ship is repaired until it can move; for a ship without combat "
     "speed, or one still held by enemy beams, the game hangs. Fix: the beams let go and such a ship keeps its drive "
     "as it is.",
     "1.31: Am Ende eines Kampfes wird der Antrieb jedes Schiffs repariert, bis es sich bewegen kann; bei einem Schiff "
     "ohne Kampfgeschwindigkeit oder einem, das noch von feindlichen Strahlen gehalten wird, hängt das Spiel. Fix: Die "
     "Strahlen lassen los, und ein solches Schiff behält seinen Antrieb, wie er ist."},
    {"fix.combat.initiative_fraction", F, false, true, "Ship initiative counts all of the attack",
     "Schiffsinitiative zählt den ganzen Angriff",
     "1.31: with ship initiative the ships act by speed plus a tenth of their beam attack, and the tenth is "
     "rounded down, so an attack of 59 counts like one of 50. Fix: nothing is rounded. Changes the order in "
     "battles with ship initiative.",
     "1.31: Mit Schiffsinitiative handeln die Schiffe nach Geschwindigkeit plus einem Zehntel des "
     "Strahlenangriffs, und das Zehntel wird abgerundet: 59 zählt wie 50. Fix: Es wird nichts gerundet. Ändert "
     "die Reihenfolge in Kämpfen mit Schiffsinitiative."},
    {"fix.combat.jump_breaks_beam", F, false, true, "A jump ends a holding beam", "Ein Sprung beendet den Haltestrahl",
     "1.31: a holding beam lets go when one of the two ships flies out of its reach, but not when it jumps away; the "
     "held ship then stays slow or cannot move at any distance. Fix: the beam lets go after a jump, too. Changes "
     "battles.",
     "1.31: Ein Haltestrahl lässt los, wenn eines der beiden Schiffe aus seiner Reichweite fliegt, aber nicht, wenn es "
     "wegspringt; das gehaltene Schiff bleibt dann in jeder Entfernung langsam oder unbeweglich. Fix: Der Strahl lässt "
     "auch nach einem Sprung los. Ändert Kämpfe."},
    {"fix.combat.jump_reach", F, false, true, "Jump reaches 20 squares", "Sprung reicht 20 Felder",
     "1.31: the device that makes a ship jump reaches 20 squares, but as far as the ship can move when that is more, "
     "so fast ships jump farther. Fix: 20 squares for every ship, as the game's help says; a fast ship can still fly "
     "farther. Changes battles.",
     "1.31: Das Gerät, mit dem ein Schiff springt, reicht 20 Felder, bei schnelleren Schiffen aber so weit, wie das "
     "Schiff fliegen kann. Fix: 20 Felder für jedes Schiff, wie es die Hilfe des Spiels sagt; ein schnelles Schiff "
     "kann weiterhin weiter fliegen. Ändert Kämpfe."},
    {"fix.combat.minefield_winner", F, false, true, "Who is left after a minefield wins",
     "Wer nach dem Minenfeld übrig ist, siegt",
     "1.31, automatic battles: attackers who lose a ship to a minefield and then destroy every defender still lose "
     "the battle and must withdraw. Fix: they win. Colonies with a minefield fall more easily.",
     "1.31, automatische Kämpfe: Angreifer, die ein Schiff an ein Minenfeld verlieren und dann alle Verteidiger "
     "zerstören, verlieren trotzdem und müssen abziehen. Fix: Sie siegen. Kolonien mit Minenfeld fallen leichter."},
    {"fix.combat.missile_field_share", F, false, true, "The missile field stops half",
     "Das Raketenfeld hält die Hälfte auf",
     "1.31: the field that destroys half of all missiles stops only a third of a large salvo. Fix: it asks "
     "every missile once, half of them are destroyed. Changes battles.",
     "1.31: Das Feld, das die Hälfte aller Raketen zerstören soll, hält von einer großen Salve nur ein Drittel "
     "auf. Fix: Es prüft jede Rakete einmal, die Hälfte wird zerstört. Ändert Kämpfe."},
    {"fix.combat.out_of_range_reads", F, true, true, "Ground battery shots are not lost",
     "Schüsse der Bodenbatterie gehen nicht verloren",
     "1.31: in a quick battle the big ground battery finds no target when every attacker is already too badly "
     "damaged; its four shots are lost. Fix: they hit an attacker. Changes such battles.",
     "1.31: Im Schnellkampf findet die große Bodenbatterie kein Ziel, wenn alle Angreifer schon zu stark "
     "beschädigt sind; ihre vier Schüsse gehen verloren. Fix: Sie treffen einen Angreifer. Ändert solche Kämpfe."},
    {"fix.combat.planet_range", F, false, true, "Same distance to a planet on all sides",
     "Gleiche Entfernung zum Planeten von allen Seiten",
     "1.31: the distance to a planet is measured to its upper left part. Bombs reach a larger planet from the left and "
     "from above, but not from the right or from below, even from the next square. Fix: it is measured to the planet's "
     "nearest square, for both sides. Changes battles at colonies.",
     "1.31: Die Entfernung zu einem Planeten wird zu seinem oberen linken Teil gemessen. Bomben erreichen einen "
     "größeren Planeten von links und von oben, aber nicht von rechts oder unten, selbst vom Nachbarfeld aus. Fix: "
     "Gemessen wird zum nächsten Feld des Planeten, für beide Seiten. Ändert Kämpfe an Kolonien."},
    {"fix.combat.point_defence_off", F, false, true, "Point defence can be switched off",
     "Punktabwehr lässt sich abschalten",
     "1.31: a weapon with point defence fires at missiles and fighters even when it is switched off. Fix: the "
     "first click still holds a weapon for one volley, the second one switches it off completely, the third "
     "one on again.",
     "1.31: Eine Waffe mit Punktabwehr feuert auf Raketen und Jäger, auch wenn sie abgeschaltet ist. Fix: Der "
     "erste Klick setzt eine Waffe weiter für eine Salve aus, der zweite schaltet sie ganz ab, der dritte "
     "wieder an."},
    {"fix.combat.raid_last_system", F, false, true, "Raids reach the last system",
     "Überfälle erreichen das letzte System",
     "1.31: raiders never damage the last working system of a ship, because its chance to be picked is 0. Fix: they "
     "do. Changes such battles.",
     "1.31: Ein Überfall beschädigt nie das letzte arbeitende System eines Schiffs, weil seine Chance, ausgewählt zu "
     "werden, 0 ist. Fix: Er tut es. Ändert solche Kämpfe."},
    {"fix.combat.repaired_parts_work", F, false, true, "Repaired parts work again", "Reparierte Teile arbeiten wieder",
     "1.31: repairs in a battle do not bring back lost weapons, devices or shields, only their hit points; and "
     "the complete repair after a battle forgets lost weapons. Fix: all of them work again. Changes battles.",
     "1.31: Reparaturen im Kampf bringen verlorene Waffen, Geräte und Schilde nicht zurück, nur ihre "
     "Trefferpunkte; und die volle Reparatur nach dem Kampf vergisst verlorene Waffen. Fix: Alles arbeitet "
     "wieder. Ändert Kämpfe."},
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
    {"fix.combat.ship_without_shots", F, false, true, "Unarmed ships are not passed over",
     "Unbewaffnete Schiffe werden nicht übergangen",
     "1.31: after its last step a ship without loaded weapons is done at once; with the last ship the whole turn is "
     "over, though it could still retreat, board or destroy itself. Fix: a ship without any usable weapon, or with an "
     "enemy it can board, waits until you say that it is done. Changes no rule.",
     "1.31: Nach seinem letzten Schritt ist ein Schiff ohne geladene Waffen sofort fertig; beim letzten Schiff endet "
     "der ganze Zug, obwohl es sich noch zurückziehen, entern oder selbst zerstören könnte. Fix: Ein Schiff ganz ohne "
     "brauchbare Waffen oder mit einem Gegner, den es entern kann, wartet, bis du es für fertig erklärst. Ändert keine "
     "Regel."},
    {"fix.combat.sphere_reach", F, false, true, "Aim and blast of sphere weapons", "Zielen und Wirkung der Kugelwaffen",
     "1.31: a weapon that strikes all round the ship also hits ships it cannot be aimed at, and the weakest of them "
     "can be fired at a large ship that its blast does not reach. Fix: it can be aimed at exactly the ships its blast "
     "reaches. The blast itself stays as it is. Changes battles.",
     "1.31: Eine Waffe, die rund um das Schiff wirkt, trifft auch Schiffe, auf die sie nicht gerichtet werden kann, "
     "und die schwächste lässt sich auf ein großes Schiff abfeuern, das ihre Wirkung nicht erreicht. Fix: Sie lässt "
     "sich genau auf die Schiffe richten, die ihre Wirkung erreicht. Die Wirkung selbst bleibt gleich. Ändert Kämpfe."},
    {"fix.combat.system_exact_damage", F, false, true, "Devices break at their last point",
     "Geräte gehen beim letzten Punkt kaputt",
     "1.31: a ship's device whose last points are taken by a hit of exactly that strength goes on working, and nothing "
     "can hit it any more. Fix: it is destroyed when no points are left. Changes battles.",
     "1.31: Ein Gerät eines Schiffs, dessen letzte Punkte ein Treffer von genau dieser Stärke nimmt, arbeitet weiter "
     "und kann nicht mehr getroffen werden. Fix: Es ist zerstört, wenn keine Punkte übrig sind. Ändert Kämpfe."},
    {"fix.combat.turn_missile_warning", F, false, true, "Missile warning when turning", "Raketenwarnung beim Drehen",
     "1.31: with the missile warning on, a flight stops before a missile hits, but a turn on the spot does not: "
     "missiles close to the ship hit it without a warning. Fix: the turn stops, too, and the warning comes. Click on "
     "it to turn all the way.",
     "1.31: Ist die Raketenwarnung an, hält ein Flug an, bevor eine Rakete trifft, eine Drehung auf der Stelle aber "
     "nicht: Raketen nahe am Schiff treffen ohne Warnung. Fix: Auch die Drehung hält an und die Warnung kommt. Ein "
     "Klick darauf lässt die Drehung zu Ende gehen."},
    {"fix.design.largest_class_simple", F, false, true, "Simple battles: the largest ships too",
     "Einfache Kämpfe: auch die größten Schiffe",
     "1.31, simple battles: five ship classes get fixed weapons and a fixed price, the largest one gets a design "
     "meant for tactical battles, with other weapons and a higher price. Fix: all six alike.",
     "1.31, einfache Kämpfe: Fünf Schiffsklassen bekommen feste Waffen und einen festen Preis, die größte einen "
     "Entwurf für taktische Kämpfe mit anderen Waffen und höherem Preis. Fix: alle sechs gleich."},
    {"fix.design.miniaturization_loop", F, true, true, "Miniaturization chain loop",
     "Schleife der Miniaturisierungskette",
     "1.31: a ship design that asks for the self-linked research field never leaves the miniaturization chain. Fix: "
     "the chain ends.",
     "1.31: Ein Schiffsentwurf, der das auf sich selbst verweisende Forschungsfeld verlangt, verlässt die "
     "Miniaturisierungskette nie. Fix: Die Kette endet."},
    {"fix.design.own_prices", F, false, true, "AI ship design pays its own prices",
     "KI-Schiffsentwurf mit eigenen Preisen",
     "1.31: when the AI designs a ship, its weapons cost and need as much room as for the human at the computer, with "
     "several humans for the one who ended the turn last. Fix: as for the AI itself. Changes AI designs.",
     "1.31: Entwirft die KI ein Schiff, kosten die Waffen so viel und brauchen so viel Platz wie für den Spieler am "
     "Rechner, bei mehreren Spielern für den, der den Zug zuletzt beendet hat. Fix: wie für die KI selbst. Ändert "
     "KI-Entwürfe."},
    {"fix.design.refit_condition", F, true, true, "Refit as soon as warships can be built",
     "Umrüsten, sobald Kriegsschiffe gebaut werden können",
     "1.31: after an early start you can build warships for some time before you may refit one, because that needs a "
     "second research field that has nothing to do with it. Fix: whoever can build the smallest warship can also "
     "refit.",
     "1.31: Nach einem frühen Start kannst du eine Zeit lang Kriegsschiffe bauen, aber keines umrüsten, weil dafür ein "
     "zweites Forschungsgebiet nötig ist, das nichts damit zu tun hat. Fix: Wer das kleinste Kriegsschiff bauen kann, "
     "kann auch umrüsten."},
    {"fix.design.refit_value", F, false, true, "Value of a finished refit", "Wert eines fertigen Umbaus",
     "1.31: when a refit is finished the cost of the ship is worked out with the technologies of the person at the "
     "computer, also for a ship of somebody else. Only with several people at one computer. Fix: with those of its "
     "owner. The cost decides what scrapping brings and what the next refit costs.",
     "1.31: Ist ein Umbau fertig, werden die Kosten des Schiffs mit den Technologien dessen berechnet, der am Computer "
     "sitzt, auch wenn das Schiff jemand anderem gehört. Nur bei mehreren Spielern an einem Computer. Fix: mit denen "
     "des Besitzers. Von den Kosten hängt ab, was das Verschrotten bringt und was der nächste Umbau kostet.",
     true},
    {"fix.design.tech_of_player_zero", F, false, true, "AI ship design uses the right technologies",
     "KI-Schiffsentwurf mit den richtigen Technologien",
     "1.31: some steps of the AI's ship design always look at the first player's technologies. Fix: at the AI's "
     "own, or at its rival's where the step is about the rival. Changes AI designs.",
     "1.31: Einige Schritte des KI-Schiffsentwurfs sehen immer auf die Technologien des ersten Spielers. Fix: auf "
     "die eigenen der KI, oder auf die des Rivalen, wo es um ihn geht. Ändert KI-Entwürfe."},
    {"fix.diplomacy.human_exchange_list", F, false, true, "Humans may trade every technology",
     "Tausch unter Mitspielern vollständig",
     "1.31: the lists for gifts and exchanges between two humans leave out what a computer player would have no use "
     "for, for example an older weapon. Fix: between humans every technology the other one can learn is offered.",
     "1.31: In den Listen für Geschenke und Tausch zwischen zwei menschlichen Spielern fehlt, was ein Computergegner "
     "nicht brauchen könnte, zum Beispiel eine ältere Waffe. Fix: Zwischen ihnen steht jede Technologie da, die der "
     "andere lernen kann."},
    {"fix.diplomacy.relation_overflow", F, false, true, "Relations stop at their limits",
     "Beziehungen enden an ihrer Grenze",
     "1.31: attack a friendly empire without a declaration of war and destroy many of its ships, and it still stays "
     "friendly, because the number jumps to its other end. Fix: it stops at its limit, and the victim gets angry.",
     "1.31: Greifst du ein befreundetes Reich ohne Kriegserklärung an und zerstörst viele Schiffe, bleibt es trotzdem "
     "freundlich, denn die Zahl springt ans andere Ende. Fix: Sie bleibt an ihrer Grenze stehen, und das Opfer wird "
     "wütend."},
    {"fix.diplomacy.spy_truce_pair", F, true, true, "A promise not to spy goes to who asked",
     "Spionageverzicht gilt für den, der fragt",
     "1.31: when a computer player accepts to stop spying, it spares the first player, whoever asked. Fix: it spares "
     "the one who asked. With one human nothing changes.",
     "1.31: Wenn ein Computergegner zustimmt, nicht mehr zu spionieren, verschont er den ersten Spieler, egal wer "
     "gefragt hat. Fix: Er verschont den, der gefragt hat. Mit nur einem menschlichen Spieler ändert sich nichts."},
    {"fix.diplomacy.surrender_technologies", F, false, true, "All technologies of a surrendered empire",
     "Alle Technologien eines kapitulierenden Reichs",
     "1.31: when an empire surrenders to another one, only 82 of its more than 200 technologies are looked at and "
     "handed over. Fix: all that the new master may have. Mostly a computer player becomes stronger.",
     "1.31: Ergibt sich ein Reich einem anderen, werden nur 82 seiner über 200 Technologien angesehen und übergeben. "
     "Fix: alle, die der neue Herr haben darf. Meist wird dadurch ein Computergegner stärker."},
    {"fix.economy.food_from_production", F, false, true, "No production below zero for food",
     "Keine Produktion unter null für Nahrung",
     "1.31: the building that makes missing food from production counts only a part of what it has spent, so the "
     "production of a colony with few workers falls below zero. Fix: it stops when the production is used up. Less "
     "food in such colonies.",
     "1.31: Das Gebäude, das fehlende Nahrung aus Produktion macht, zählt nur einen Teil dessen, was es ausgegeben "
     "hat; die Produktion einer Kolonie mit wenigen Arbeitern fällt daher unter null. Fix: Es hört auf, wenn die "
     "Produktion verbraucht ist. Weniger Nahrung in solchen Kolonien."},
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
    {"fix.economy.scrap_count", F, false, true, "No ship too many scrapped for a debt",
     "Kein Schiff zu viel wegen Schulden verschrottet",
     "1.31: when the money runs out ships are scrapped until it is enough, but the upkeep of the last one still "
     "counts, so now and then one ship more than needed goes. Fix: only as many as needed. Also for the computer "
     "players.",
     "1.31: Geht das Geld aus, werden Schiffe verschrottet, bis es reicht, aber der Unterhalt des letzten zählt noch "
     "mit; ab und zu geht daher ein Schiff mehr als nötig. Fix: nur so viele wie nötig. Auch bei den Computergegnern."},
    {"fix.events.diplomatic_events", F, false, true, "Diplomatic events change relations",
     "Diplomatische Ereignisse ändern Beziehungen",
     "1.31: the diplomatic incident and the marriage are always about you and a computer player, and the relation "
     "never changes. Fix: any two empires that know each other, and their relation changes as the news say. An "
     "incident can bring a war.",
     "1.31: Der diplomatische Zwischenfall und die Hochzeit treffen immer dich und einen Computergegner, und die "
     "Beziehung ändert sich nie. Fix: zwei beliebige Reiche, die sich kennen, und ihre Beziehung ändert sich, wie die "
     "Nachricht es sagt. Ein Zwischenfall kann zum Krieg führen."},
    {"fix.events.finished_stays_finished", F, true, true, "What is over stays over", "Was vorbei ist, bleibt vorbei",
     "1.31: in 5 % of the cases a comet that was destroyed, or a plague that was healed, goes on for one more turn, "
     "and a comet that has hit can hit again. Fix: such an event ends when it is over.",
     "1.31: In 5 % der Fälle geht ein zerstörter Komet oder eine geheilte Seuche einen Zug weiter, und ein Komet, der "
     "eingeschlagen ist, kann noch einmal einschlagen. Fix: Ein solches Ereignis endet, wenn es vorbei ist."},
    {"fix.events.flux_test", F, false, true, "Comets really come", "Kometen kommen wirklich",
     "1.31: comets come only while hyperspace is disturbed, so hardly ever, and early monsters too. Fix: the other "
     "way round. Nothing travels during a disturbance, and at any other time comets come from turn 200 on.",
     "1.31: Kometen kommen nur, während der Hyperraum gestört ist, also fast nie, und frühe Monster auch. Fix: "
     "umgekehrt. Während der Störung reist nichts, und sonst kommen Kometen ab Zug 200."},
    {"fix.events.monster_end_told", F, false, true, "News of the hydra's end", "Meldung vom Ende der Hydra",
     "1.31: five kinds of monsters can roam the galaxy. The news tells when the hydra comes and when it attacks, but "
     "by a slip never that it was destroyed or has left, although the texts are there. Fix: the news tells it.",
     "1.31: Fünf Arten von Monstern können durch die Galaxie ziehen. Die Nachrichten melden, wenn die Hydra kommt und "
     "wenn sie angreift, aber durch ein Versehen nie, dass sie vernichtet wurde oder fort ist, obwohl die Texte da "
     "sind. Fix: Die Nachrichten melden es.",
     true},
    {"fix.events.monster_leaves_once", F, false, true, "Monsters stay and wander on",
     "Monster bleiben und ziehen weiter",
     "1.31: a wandering monster rolls whether it leaves once after the battles and again for every empire, so it "
     "nearly always vanishes in the turn it arrives. Fix: one roll a turn; if it stays it flies on to the next star. "
     "Monsters become much more dangerous. Not recommended for now, in neither mode: nobody has tried how dangerous.",
     "1.31: Ein wanderndes Monster würfelt nach den Kämpfen, ob es abzieht, und dann für jedes Reich noch einmal, und "
     "so verschwindet es fast immer im Zug seiner Ankunft. Fix: ein Wurf je Zug; bleibt es, fliegt es zum nächsten "
     "Stern weiter. Monster werden viel gefährlicher. Vorerst in keinem Modus empfohlen: Wie gefährlich, hat noch "
     "niemand ausprobiert."},
    {"fix.events.monster_news", F, true, true, "Every deed of a monster is told",
     "Jede Tat eines Monsters wird gemeldet",
     "1.31: attacks and defeats of wandering monsters are often missing in the news, some name no empire, and a "
     "monster that dies together with the last defender never comes again. Fix: each attack with the name of the "
     "empire, each defeat and departure. The end of the hydra has a switch of its own.",
     "1.31: Angriffe und Niederlagen wandernder Monster fehlen oft in den Nachrichten, manche nennen kein Reich, und "
     "ein Monster, das zusammen mit dem letzten Verteidiger stirbt, kommt nie wieder. Fix: jeder Angriff mit dem "
     "Namen des Reiches, jede Niederlage und jeder Abzug. Für das Ende der Hydra gibt es einen eigenen Schalter."},
    {"fix.events.pirate_loot", F, true, true, "Pirates never bring money", "Piraten bringen kein Geld",
     "1.31: with more than about 65,000 BC the loot of a pirate raid is worked out wrong, and you can even gain money "
     "by it. Fix: always 30 to 50 % of the money, as with less.",
     "1.31: Hast du mehr als etwa 65.000 BC, rechnet das Spiel die Beute eines Piratenüberfalls falsch, und du kannst "
     "dabei sogar Geld gewinnen. Fix: immer 30 bis 50 % des Geldes, wie bei weniger."},
    {"fix.events.supernova_no_research", F, false, true, "A star does not save itself",
     "Ein Stern rettet sich nicht selbst",
     "1.31: the work to save an exploding star is counted from the research done there. Without any it is 0, and the "
     "danger is over in the next turn. Fix: at least 5 research points for each turn left.",
     "1.31: Die Arbeit zur Rettung eines explodierenden Sterns wird aus der dortigen Forschung berechnet. Ohne "
     "Forschung ist sie 0, und die Gefahr ist im nächsten Zug vorbei. Fix: mindestens 5 Forschungspunkte für jeden "
     "Zug, der bleibt."},
    {"fix.events.waste_for_all", F, false, true, "Monsters lay every world waste", "Monster verwüsten jede Welt",
     "1.31: one kind of monster turns the planet of a colony that survives its attack into a dead rock, but only "
     "yours, never that of a computer player. Fix: all alike.",
     "1.31: Eine Art von Monstern macht aus dem Planeten einer Kolonie, die ihren Angriff überlebt, einen toten "
     "Felsen, aber nur aus deinem, nie aus dem eines Computergegners. Fix: alle gleich."},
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
    {"fix.fleets.settlers_together", F, true, true, "Colony and outpost ships do not block each other",
     "Kolonie- und Außenpostenschiffe blockieren sich nicht",
     "1.31: when a colony ship and an outpost ship wait at the same star, only one of them decides whether you may "
     "settle there, so the other one may not land although it has a place. Fix: each one lands where it can.",
     "1.31: Warten ein Kolonieschiff und ein Außenpostenschiff am selben Stern, entscheidet nur eines davon, ob du "
     "dort siedeln darfst; das andere darf nicht landen, obwohl es einen Platz hat. Fix: Jedes landet, wo es kann."},
    {"fix.galaxy.generator_quirks", F, false, true, "Galaxy generator slips", "Fehler des Galaxiegenerators",
     "1.31: the world that gets food for one home can lie near another home, the planet limit of full galaxies "
     "looks at the wrong planet, and monsters stand closer together on larger maps. Fix: all three. Changes "
     "galaxies.",
     "1.31: Die Nahrungswelt einer Heimat kann bei einer anderen Heimat liegen, die Planetengrenze voller "
     "Galaxien prüft den falschen Planeten, und auf größeren Karten stehen Monster dichter. Fix: alle drei. "
     "Ändert Galaxien."},
    {"fix.galaxy.home_planet_minimum", F, false, true, "Guaranteed planets in home systems",
     "Garantierte Planeten in Heimatsystemen",
     "1.31: a home system gets planets in at most 3 attempts, so it can end up with fewer than 2. Fix: attempts go on "
     "after the "
     "third until there are at least 2. Changes only galaxies where 1.31 stays below 2.",
     "1.31: Ein Heimatsystem bekommt Planeten in höchstens 3 Versuchen und kann weniger als 2 haben. Fix: Die Versuche "
     "gehen nach "
     "dem dritten weiter, bis es mindestens 2 sind. Ändert nur Galaxien, in denen 1.31 unter 2 bleibt."},
    {"fix.galaxy.lone_wormhole", F, false, true, "No wormhole without a partner", "Kein Wurmloch ohne Gegenstück",
     "1.31: a wormhole that finds no partner star leads one way to the guarded star of the galaxy. This is rare and "
     "happens mostly on small maps. Fix: there is no wormhole at that star. Everything else in the galaxy stays the "
     "same. Counts for new games.",
     "1.31: Ein Wurmloch, das keinen Partnerstern findet, führt in einer Richtung zum bewachten Stern der Galaxie. Das "
     "ist selten und kommt vor allem auf kleinen Karten vor. Fix: An diesem Stern gibt es kein Wurmloch. Alles andere "
     "in der Galaxie bleibt gleich. Gilt für neue Spiele."},
    {"fix.galaxy.nebula_kind_repeat", F, false, true, "Every nebula looks different", "Jeder Nebel sieht anders aus",
     "1.31: two nebulae of a galaxy can have the same picture, the check against it never works. Fix: it works. "
     "Changes galaxies.",
     "1.31: Zwei Nebel einer Galaxie können dasselbe Bild haben, die Prüfung dagegen greift nie. Fix: Sie greift. "
     "Ändert Galaxien."},
    {"fix.galaxy.nebula_mark", F, false, true, "Nebulae where you see them", "Nebel dort, wo man sie sieht",
     "1.31: the game looks for a nebula a little to the left of a star or a ship. Stars beside the cloud count as "
     "inside, others in the middle of it do not. Fix: a star is inside when at least half of the space around it is "
     "cloud on the map, and ships are slowed down where the cloud is. It decides where shields fail. Stars get their "
     "marks in new games.",
     "1.31: Das Spiel sucht einen Nebel ein Stück links von einem Stern oder Schiff. Sterne neben der Wolke zählen als "
     "innerhalb, andere mitten darin nicht. Fix: Ein Stern liegt im Nebel, wenn um ihn herum mindestens die Hälfte der "
     "Karte Wolke ist, und Schiffe werden dort gebremst, wo die Wolke ist. Davon hängt ab, wo Schilde ausfallen. Die "
     "Sterne erhalten ihre Angabe in neuen Spielen."},
    {"fix.galaxy.neighbour_promise", F, false, true, "A planet to settle near every home",
     "Ein besiedelbarer Planet nahe jeder Heimat",
     "1.31: every home world is meant to have a star with a planet nearby, but later steps can put a guard there or "
     "move the star away. Fix: at least one such star is without a guard and can be reached directly. Galaxies in "
     "which "
     "that is so already do not change. Counts for new games.",
     "1.31: Jede Heimatwelt soll in der Nähe einen Stern mit einem Planeten haben, aber spätere Schritte können dort "
     "einen Wächter hinstellen oder den Stern wegrücken. Fix: Mindestens ein solcher Stern ist unbewacht und direkt "
     "erreichbar. Galaxien, in denen das schon so ist, ändern sich nicht. Gilt für neue Spiele."},
    {"fix.invaders.bomb_arc", F, false, true, "Bombs of the invaders in every direction",
     "Bomben der Invasoren in alle Richtungen",
     "1.31: the two largest ships that the invaders send can drop their bombs only straight ahead, their smaller ships "
     "in every direction. Fix: all of them in every direction. It counts for ships built from then on. Changes such "
     "battles.",
     "1.31: Die zwei größten Schiffe, die die Invasoren schicken, können ihre Bomben nur nach vorn abwerfen, ihre "
     "kleineren in alle Richtungen. Fix: Alle in alle Richtungen. Gilt für Schiffe, die ab dann gebaut werden. Ändert "
     "solche Kämpfe."},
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
    {"fix.leaders.captured_on_the_way", F, true, true, "No leader for a ship that was taken",
     "Kein Anführer für ein erobertes Schiff",
     "1.31: a leader still on the way to a ship that the enemy captures travels on, arrives there and serves the "
     "enemy, while you pay. Fix: such a leader comes back, as when the ship is destroyed.",
     "1.31: Ein Anführer, der noch auf dem Weg zu einem Schiff ist, das der Feind erobert, reist weiter, kommt dort "
     "an und dient dem Feind, während du zahlst. Fix: Er kommt zurück, wie bei der Zerstörung des Schiffs."},
    {"fix.leaders.discovery_first", F, true, true, "A hero found joins before an offer",
     "Ein gefundener Held kommt vor einem Angebot",
     "1.31: the offer of a leader is shown before the discovery at a star. Hired or only put off, he can take the "
     "last place, and the hero found there is lost. Fix: the discovery comes first.",
     "1.31: Das Angebot eines Anführers kommt vor der Entdeckung an einem Stern. Eingestellt oder nur vertagt kann er "
     "den letzten Platz nehmen, und der dort gefundene Held ist verloren. Fix: Die Entdeckung kommt zuerst."},
    {"fix.leaders.mind_reader_guard", F, false, true, "Mind readers protect a colony",
     "Gedankenleser schützen eine Kolonie",
     "1.31: a leader who hunts spies keeps a colony from being taken over by mind control, a mind reader does not, "
     "although the message speaks of one. Fix: mind readers protect it, spy hunters do not. Changes which colonies "
     "fall.",
     "1.31: Ein Anführer, der Spione jagt, bewahrt eine Kolonie vor der Übernahme durch Gedankenkontrolle, ein "
     "Gedankenleser nicht, obwohl die Meldung von einem spricht. Fix: Gedankenleser schützen sie, Spionjäger nicht. "
     "Ändert, welche Kolonien fallen."},
    {"fix.leaders.mind_reader_level", F, false, true, "Mind readers give what the screen says",
     "Gedankenleser geben, was der Schirm zeigt",
     "1.31: a mind reader gives the spy defence of one level lower than the leaders screen shows, nothing at all at "
     "the first level. Fix: the number shown. Spy defence rises by 2 or 3.",
     "1.31: Ein Gedankenleser gibt die Spionageabwehr einer Stufe weniger, als der Anführer-Schirm zeigt, auf der "
     "ersten Stufe gar nichts. Fix: die gezeigte Zahl. Die Spionageabwehr steigt um 2 oder 3."},
    {"fix.leaders.navigator_at_once", F, false, true, "A fleet follows its pilot at once",
     "Eine Flotte folgt ihrem Navigator sofort",
     "1.31: a fleet under way keeps the speed it had when it got the order, also when its pilot leaves, arrives or "
     "gets better. Fix: every turn it flies with the pilot it has. Changes arrival times.",
     "1.31: Eine Flotte unterwegs behält das Tempo vom Augenblick des Befehls, auch wenn ihr Navigator geht, ankommt "
     "oder besser wird. Fix: Sie fliegt in jedem Zug mit dem Navigator, den sie hat. Ändert Ankunftszeiten."},
    {"fix.leaders.navigator_text", F, true, true, "A pilot's real speed is shown", "Das wahre Tempo eines Navigators",
     "1.31: from the third level on the leaders screen shows more speed for a pilot than his fleet really gets. Fix: "
     "the number that counts. Display only.",
     "1.31: Ab der dritten Stufe zeigt der Anführer-Schirm für einen Navigator mehr Tempo, als seine Flotte wirklich "
     "bekommt. Fix: die Zahl, die zählt. Nur Anzeige."},
    {"fix.leaders.spy_hunter", F, false, true, "Every spy hunter finds spies", "Jeder Spionjäger findet Spione",
     "1.31: only leaders with the better form of the skill against spies ever catch one. Fix: the plain form works "
     "too, with 2 % per level and turn (the better one has 3 %). More spies are lost.",
     "1.31: Nur Anführer mit der besseren Form der Fähigkeit gegen Spione fangen je einen. Fix: Auch die einfache "
     "Form wirkt, mit 2 % je Stufe und Zug (die bessere hat 3 %). Es gehen mehr Spione verloren."},
    {"fix.newgame.advanced_start_lists", F, false, true, "Fair colonies for an advanced start",
     "Gerechte Kolonien beim fortgeschrittenen Start",
     "1.31: an advanced start can skip good planets near a home, and when one empire finds no further planet the "
     "others may keep a colony more, or lose one. Fix: every empire starts with the same number. Changes advanced "
     "starts.",
     "1.31: Ein fortgeschrittener Start kann gute Planeten nahe der Heimat übergehen, und findet ein Reich keinen "
     "weiteren Planeten, behalten andere eine Kolonie mehr oder verlieren eine. Fix: Alle Reiche starten mit "
     "gleich vielen. Ändert fortgeschrittene Starts."},
    {"fix.newgame.mutation_choices", F, true, true, "Prices when race picks are chosen again",
     "Preise bei der neuen Wahl der Volkseigenschaften",
     "1.31: when race picks may be chosen again, the price already paid for a step is looked up in the line of "
     "another trait. Steps that would fit stay closed. Fix: the price of the trait's own step counts. Changes only"
     " this choice.",
     "1.31: Dürfen Volkseigenschaften neu gewählt werden, wird der schon bezahlte Preis einer Stufe in der Zeile "
     "einer anderen Eigenschaft nachgesehen. Stufen, die passen würden, bleiben zu. Fix: Es zählt der Preis der "
     "eigenen Stufe. Ändert nur diese Wahl.",
     true},
    {"fix.popup.colony_numbers", F, true, true, "Numbers explained on the colony screen",
     "Erklärte Zahlen im Kolonieschirm",
     "1.31: the box that explains a colony's research can show a total that is too high on a planet with a special, "
     "and "
     "the boxes print small parts without their zeros (0.05 as .5). Fix: the right total and the right parts. The game "
     "itself counts right.",
     "1.31: Die Box, die die Forschung einer Kolonie erklärt, kann auf einem Planeten mit Besonderheit eine zu hohe "
     "Summe zeigen, und die Boxen drucken kleine Anteile ohne ihre Nullen (0,05 als .5). Fix: richtige Summe und "
     "richtige Anteile. Das Spiel selbst rechnet richtig."},
    {"fix.popup.colony_ship_count", F, true, true, "Colony ship count in the fleet tooltip",
     "Kolonieschiffzahl im Flotten-Tooltip",
     "1.31: the plural colony ship line of the fleet tooltip prints a leftover number from the text buffer instead of "
     "the count. Fix: it prints the real count.",
     "1.31: Die Kolonieschiff-Mehrzahlzeile des Flotten-Tooltips zeigt eine Restzahl aus dem Textpuffer statt der "
     "Anzahl. Fix: Sie zeigt die echte Anzahl."},
    {"fix.popup.freighter_box", F, true, true, "Text and keys of the freighter box", "Text und Tasten der Frachterbox",
     "1.31: when every freighter is in use, a click on the freighters shows the notice of another box, and in the box "
     "the plus key takes a freighter away and the minus key adds one. Fix: the notice about the freighters in use, and "
     "the keys do what they say.",
     "1.31: Sind alle Frachter im Einsatz, zeigt ein Klick auf die Frachter den Hinweis einer anderen Box, und in der "
     "Box nimmt die Plustaste einen Frachter weg und die Minustaste fügt einen hinzu. Fix: der Hinweis über die "
     "Frachter im Einsatz, und die Tasten tun, was sie sagen."},
    {"fix.research.ai_pick_nothing_finishable", F, true, true, "AI research pick with nothing finishable",
     "KI-Forschungswahl ohne Abschließbares",
     "1.31: with no finishable technology at any limit the AI pick widens its limit for ever. Fix: it picks nothing.",
     "1.31: Gibt es keine abschließbare Technologie, weitet die KI-Wahl ihre Grenze endlos aus. Fix: Sie wählt "
     "nichts."},
    {"fix.research.ai_quirks", F, false, true, "AI research choice", "Forschungswahl der KI",
     "1.31: when an AI tries to catch up in research it compares unrelated numbers, and it guesses the time with "
     "the first player's research. Fix: it compares technology levels and uses its own research. Changes AI "
     "research.",
     "1.31: Will eine KI in der Forschung aufholen, vergleicht sie unpassende Zahlen, und sie schätzt die Dauer "
     "mit der Forschung des ersten Spielers. Fix: Sie vergleicht Technologiestufen und nutzt die eigene "
     "Forschung. Ändert die KI-Forschung."},
    {"fix.research.chain_self_loop", F, true, true, "Research chain self loop", "Selbstschleife der Forschungskette",
     "1.31: a research chain through the self-linked field (or field 0) loops for ever. Fix: the walk stops.",
     "1.31: Eine Forschungskette über das auf sich selbst verweisende Feld (oder Feld 0) läuft endlos. Fix: Der Lauf "
     "stoppt."},
    {"fix.research.first_turn_points", F, false, true, "Research of the first turn counts",
     "Forschung der ersten Runde zählt",
     "1.31: a turn without a chosen research field collects nothing. A new game asks for the field only after its "
     "first turn, so the research of that turn is lost. Fix: it is kept for the field you choose. Every start gets a "
     "little faster.",
     "1.31: Ein Zug ohne gewähltes Forschungsgebiet sammelt nichts. Ein neues Spiel fragt erst nach dem ersten Zug "
     "danach, die Forschung dieses Zugs ist also verloren. Fix: Sie bleibt für das Gebiet, das du wählst. Jeder Anfang "
     "wird etwas schneller."},
    {"fix.research.repair_tech_offer", F, false, true, "No useless repair technology",
     "Keine nutzlose Reparaturtechnik",
     "1.31: races never get technologies offered that they cannot use, but one was forgotten: a race whose ships "
     "repair themselves after a battle may research the technology that does just that. Fix: it is not offered. New "
     "games only.",
     "1.31: Rassen bekommen nie Technologien angeboten, die sie nicht brauchen können, aber eine wurde vergessen: Eine "
     "Rasse, deren Schiffe sich nach einem Kampf selbst reparieren, darf die Technologie erforschen, die genau das "
     "tut. Fix: Sie wird nicht angeboten. Nur in neuen Spielen."},
    {"fix.specials.claimed_system_keeps_planets", F, true, true, "Claiming a special keeps planet specials",
     "Beanspruchte Besonderheit lässt Planetenbesonderheiten",
     "1.31: the turn after a ship claims a system special, the reset wipes the specials of that system's planets. Fix: "
     "they stay.",
     "1.31: Im Zug nach der Beanspruchung einer Systembesonderheit löscht das Zurücksetzen die Besonderheiten der "
     "Planeten des Systems. Fix: Sie bleiben."},
    {"fix.turn.economy_step_first", F, false, true, "Empire economy before colonies",
     "Imperiumswirtschaft vor den Kolonien",
     "1.31: money is booked after the colonies are calculated: a finished build that leaves trade goods behind earns "
     "them in the same turn, and new upkeep is not paid yet. Fix: money is booked first (as 1.40b23 does): no such "
     "trade goods, and new buildings, spies and freighters cost and bring nothing in their first turn. Changes the "
     "turn results of every game.",
     "1.31: Das Geld wird nach den Kolonien gebucht: Fällt eine Kolonie nach einem Bau auf Handelswaren, bringen diese "
     "schon im selben Zug Geld, und neuer Unterhalt wird noch nicht gezahlt. Fix: Das Geld wird zuerst gebucht (wie "
     "1.40b23): keine solchen Handelswaren, und neue Gebäude, Spione und Frachter kosten und bringen im ersten Zug "
     "nichts. Ändert die Zugergebnisse jedes Spiels."},
    {"fix.ui.battle_report_names", F, true, true, "Monster names in the battle report",
     "Monsternamen im Gefechtsbericht",
     "1.31: the report of an automatic battle names monsters and invaders in English in every language. Fix: the names "
     "of the game's language. No effect with English game data.",
     "1.31: Der Bericht eines automatischen Gefechts nennt Monster und Invasoren in jeder Sprache auf Englisch. Fix: "
     "die Namen in der Sprache des Spiels. Mit englischen Spieldaten ohne Wirkung.",
     true},
    {"fix.ui.captured_label", F, true, true, "The word captured in the ship window",
     "Das Wort gekapert im Schiffsfenster",
     "1.31: after a captured ship was looked at in a battle, the ship window on the map calls every ship captured."
     " Fix: the word stands only where it is true.",
     "1.31: Wurde in einer Schlacht ein gekapertes Schiff angesehen, nennt das Schiffsfenster auf der Karte danach"
     " jedes Schiff gekapert. Fix: Das Wort steht nur da, wo es stimmt.",
     true},
    {"fix.ui.fleet_scroll_bar", F, true, true, "Scroll bar after a change of the fleet",
     "Bildlaufleiste nach einem Wechsel der Flotte",
     "1.31: after the arrows showed another fleet, the scroll bar of the fleet and officer screens stands in a "
     "wrong place, or the list stays scrolled; after a click on the officers' small map the list cannot be "
     "scrolled at all. Fix: another fleet starts at its first row, and the bar is right and easy to see.",
     "1.31: Nach dem Wechsel der Flotte mit den Pfeilen steht die Bildlaufleiste der Flotten- und der "
     "Offizierstafel falsch, oder die Liste bleibt gerollt; nach einem Klick auf die kleine Karte der Offiziere "
     "lässt sich die Liste gar nicht mehr rollen. Fix: Eine andere Flotte beginnt mit ihrer ersten Reihe, und die "
     "Leiste stimmt und ist gut zu sehen.",
     true},
    {"fix.ui.guardian_technologies", F, true, true, "The prize names every technology",
     "Die Beute nennt jede Technologie",
     "1.31: the window after the victory over the guardian lists the technologies found, but not the one its leader "
     "brings. Fix: that one too. Display only.",
     "1.31: Das Fenster nach dem Sieg über den Wächter nennt die gefundenen Technologien, aber nicht die, die sein "
     "Anführer mitbringt. Fix: auch diese. Nur Anzeige."},
    {"fix.ui.hidden_ship_counts", F, true, true, "Hidden ships in the counts of a fleet",
     "Verborgene Schiffe in der Zählung einer Flotte",
     "1.31: the box of a star and the fleet screen count all ships of a foreign fleet, also those your scanners do"
     " not see. Fix: they count the ships you see.",
     "1.31: Das Fenster eines Sterns und die Flottentafel zählen alle Schiffe einer fremden Flotte, auch die, die "
     "deine Scanner nicht sehen. Fix: Sie zählen die Schiffe, die du siehst."},
    {"fix.ui.last_race_text", F, true, true, "Values in the text of the last custom race",
     "Werte im Text des letzten eigenen Volkes",
     "1.31: the text beside the button for the last custom race shows half a unit less food as 0 and half a unit "
     "less money as 1, and leaves out a poor home. Fix: it shows -1/2 and names the poor home.",
     "1.31: Der Text zum Knopf für das letzte eigene Volk zeigt eine halbe Einheit weniger Nahrung als 0 und eine "
     "halbe Einheit weniger Geld als 1 und lässt eine arme Heimat weg. Fix: Er zeigt -1/2 und nennt die arme "
     "Heimat."},
    {"fix.ui.list_put_back", F, true, true, "Colonists put back in the colonies list",
     "Zurückgelegte Kolonisten in der Kolonieliste",
     "1.31: leaving the colonies list with colonists in hand leaves the numbers of their colony and empire without "
     "their work until the next calculation. Fix: the numbers are calculated at once. Without it a turn ended right "
     "then counts their work as missing.",
     "1.31: Wer die Kolonieliste mit Kolonisten in der Hand verlässt, sieht bis zur nächsten Berechnung die Zahlen der "
     "Kolonie und des Reiches ohne deren Arbeit. Fix: Die Zahlen werden sofort neu berechnet. Ohne ihn fehlt "
     "ihre Arbeit auch der Runde, die gleich danach beendet wird.",
     true},
    {"fix.ui.load_list_month", F, true, true, "Month in the list of saves for several",
     "Monat in der Liste für mehrere Spieler",
     "1.31: LOAD for several players lists the saves with dates that have no month. Fix: the month is shown. The list "
     "stands before a game: the choice of your last new Classic game counts.",
     "1.31: LADEN für mehrere Spieler zeigt die Spielstände mit Daten ohne Monat. Fix: Der Monat steht dabei. Die "
     "Liste steht vor einem Spiel: Es gilt die Wahl deines letzten neuen Classic-Spiels."},
    {"fix.ui.load_slot_number", F, true, true, "Slot number in the refusal for several",
     "Nummer des Platzes in der Absage",
     "1.31: in that list, the notice for a slot that cannot be opened names the number one lower. Fix: the slot's own "
     "number. The choice of your last new Classic game counts.",
     "1.31: In dieser Liste nennt die Meldung zu einem Platz, der sich nicht öffnen lässt, eine um eins kleinere "
     "Nummer. Fix: die eigene Nummer. Es gilt die Wahl deines letzten neuen Classic-Spiels."},
    {"fix.ui.lone_repeat", F, true, true, "No lone repeat in the build queue",
     "Keine einzelne Wiederholung in der Bauliste",
     "1.31: with the button for repeating on and NO to the question whether a special colonist should be built on a "
     "full planet, the queue still gets the word for the repeat, which then repeats nothing or the wrong item. Fix: NO "
     "adds nothing.",
     "1.31: Ist der Knopf zum Wiederholen an und lautet die Antwort auf die Frage nach einem besonderen Kolonisten auf "
     "einem vollen Planeten NEIN, kommt trotzdem das Wort für die Wiederholung in die Bauliste; es wiederholt dann "
     "nichts oder den falschen Auftrag. Fix: NEIN fügt nichts hinzu.",
     true},
    {"fix.ui.message_to_colony", F, true, true, "Message of the information screen leads to its colony",
     "Meldung im Informationsfenster führt zur Kolonie",
     "1.31: a click on a message about one of your colonies in the turn summary of the information screen closes the "
     "screen and shows the map. Fix: it opens the colony. The summary that opens by itself after a turn always did.",
     "1.31: Ein Klick auf eine Meldung über eine deiner Kolonien in der Rundenübersicht des Informationsfensters "
     "schließt das Fenster und zeigt die Karte. Fix: Er öffnet die Kolonie. Die Übersicht, die nach einer Runde von "
     "selbst aufgeht, tat das schon immer.",
     true},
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
     "1.31: the last-race button is offered in multiplayer games. Fix: it is not offered to several "
     "people at one computer.",
     "1.31: Der Knopf für das zuletzt gespielte Volk wird im Mehrspielerspiel angeboten. Fix: nicht für "
     "mehrere Leute an einem Computer."},
    {"fix.ui.no_transport_text", F, true, true, "Message without a marked transport",
     "Meldung ohne markierten Truppentransporter",
     "1.31: the transport button of the fleet panel without a marked transport prints a text about multi-player games. "
     "Fix: it prints the text that says what is missing.",
     "1.31: Die Transport-Schaltfläche des Flottenfensters zeigt ohne markiertes Transportschiff einen Text über "
     "Mehrspielerpartien. Fix: Es erscheint der Text, der sagt, was fehlt."},
    {"fix.ui.panel_after_order", F, true, true, "Fleet panel after an order", "Flottenfenster nach einem Befehl",
     "1.31: after an order to a part of a fleet the fleet panel often shows the ships that just left. Fix: it shows "
     "the ships that stay.",
     "1.31: Nach einem Befehl an einen Teil einer Flotte zeigt das Flottenfenster oft die Schiffe, die gerade "
     "aufbrechen. Fix: Es zeigt die Schiffe, die bleiben."},
    {"fix.ui.panel_place", F, true, true, "Fleet panel place", "Platz des Flottenfensters",
     "1.31: on the right side of the map the fleet panel stands where the width of the panel shown before puts it: "
     "2 pixels further right from the second opening on. Fix: always the place of the first one.",
     "1.31: Auf der rechten Kartenseite steht das Flottenfenster dort, wo die Breite des zuvor gezeigten Fensters es "
     "hinsetzt: ab dem zweiten Öffnen 2 Pixel weiter rechts. Fix: immer der Platz des ersten.",
     true},
    {"fix.ui.planet_numbers", F, true, true, "Numbers of a planet", "Zahlen eines Planeten",
     "1.31: the facts of a planet cut half a unit of food off, the question before a colony writes it as .1, both "
     "call the upkeep on bad climates free for a tolerant race, and the planets list doubles the penalty of little"
     " gravity for a race from a heavy world. Fix: the values the game uses.",
     "1.31: Die Angaben zu einem Planeten schneiden eine halbe Einheit Nahrung ab, die Frage vor einer Kolonie "
     "schreibt sie als .1, beide nennen den Unterhalt bei schlechtem Klima für ein anpassungsfähiges Volk frei, "
     "und die Planetenliste verdoppelt den Abzug geringer Schwerkraft für ein Volk von einer schweren Welt. Fix: "
     "die Werte, mit denen das Spiel rechnet."},
    {"fix.ui.planets_both_ships", F, true, true, "Planets list with both kinds of ships",
     "Planetenliste mit beiden Schiffsarten",
     "1.31: with a colony ship and an outpost ship free at the same time the planets list lights the button for "
     "outpost ships, but it takes no click until a question of the list was closed; on the small map their letters "
     "stand on each other and the line starts at the wrong ship. Fix: button, letters and line are right.",
     "1.31: Sind ein Kolonieschiff und ein Außenpostenschiff zugleich frei, leuchtet in der Planetenliste der Knopf "
     "für Außenpostenschiffe, nimmt aber keinen Klick an, bis eine Frage der Liste geschlossen wurde; auf der kleinen "
     "Karte stehen ihre Buchstaben aufeinander und die Linie beginnt beim falschen Schiff. Fix: Knopf, Buchstaben und "
     "Linie stimmen.",
     true},
    {"fix.ui.planets_send_choice", F, true, true, "Kind of ship in the planets list",
     "Art des Schiffs in der Planetenliste",
     "1.31: after every order from the planets list the kind of ship is chosen anew. When the last colony ship is "
     "on its way, the next click sends an outpost ship without a question. Fix: your choice stays, and without "
     "such a ship nothing is chosen.",
     "1.31: Nach jedem Befehl aus der Planetenliste wird die Art des Schiffs neu gewählt. Ist das letzte "
     "Kolonieschiff unterwegs, schickt der nächste Klick ohne Frage ein Außenpostenschiff. Fix: Deine Wahl bleibt,"
     " und ohne so ein Schiff ist nichts gewählt."},
    {"fix.ui.points_after_landing", F, true, true, "Command points right after a landing",
     "Kommandopunkte nach einer Landung richtig",
     "1.31: after a colony or outpost ship has landed the map still counts the command points of that ship until the "
     "next calculation. Fix: right at once. Only the display.",
     "1.31: Nach der Landung eines Kolonie- oder Außenpostenschiffs zählt die Karte dessen Kommandopunkte noch bis zur "
     "nächsten Berechnung mit. Fix: sofort richtig. Nur die Anzeige."},
    {"fix.ui.queue_moves", F, true, true, "Moving a repeated item in the build queue",
     "Verschieben eines wiederholten Auftrags in der Bauliste",
     "1.31: moving an item that has a repeat marker deletes the item behind the pair, an item moved onto a repeated "
     "one takes the marker over, and the item that settles a planet of the same star stays in the list after the last "
     "free planet is taken: a click on it adds the next entry. Fix: the item and its marker move together, nothing is "
     "lost, and the list follows the queue.",
     "1.31: Wer einen Auftrag mit Wiederholung verschiebt, verliert den Auftrag dahinter, ein auf einen wiederholten "
     "Auftrag verschobener übernimmt dessen Wiederholung, und der Auftrag, der einen Planeten desselben Sterns "
     "besiedelt, bleibt nach dem letzten freien Planeten in der Liste: ein Klick darauf nimmt den nächsten Eintrag. "
     "Fix: Auftrag und Wiederholung wandern "
     "gemeinsam, "
     "nichts geht verloren.",
     true},
    {"fix.ui.race_selection_custom_button", F, true, true, "Custom race button and picture",
     "Eigenes-Volk-Knopf und -Bild",
     "1.31: the custom race button and picture choice slip (the wrong picture after Escape). Fix: the button keeps "
     "its picture. The Remake always keeps it: no effect.",
     "1.31: Knopf und Bildwahl des eigenen Volkes rutschen (falsches Bild nach Escape). Fix: Der Knopf "
     "behält sein Bild. Im Remake ist das immer so: keine Wirkung."},
    {"fix.ui.race_traits_all", F, true, true, "All traits of a race in the statistics",
     "Alle Eigenschaften eines Volkes in der Statistik",
     "1.31: the race statistics show a government and ten traits at most, further ones are cut off. Fix: a race "
     "with more shows them all, in closer lines or smaller letters.",
     "1.31: Die Statistik der Völker zeigt eine Regierung und höchstens zehn Eigenschaften, weitere sind "
     "abgeschnitten. Fix: Ein Volk mit mehr zeigt alle, in engeren Zeilen oder kleinerer Schrift."},
    {"fix.ui.redraw_bounds_checks", F, true, true, "Redraw bounds checks", "Grenzprüfungen beim Neuzeichnen",
     "1.31: 14 redraw routines do not check their bounds and can draw outside the screen. Fix: they are checked. The "
     "remake clips every drawing: no effect beyond the menu.",
     "1.31: 14 Zeichenroutinen prüfen ihre Grenzen nicht und können außerhalb des Bildschirms zeichnen. Fix: Sie "
     "werden geprüft. Der Nachbau beschneidet jedes Zeichnen: keine Wirkung über das Menü hinaus."},
    {"fix.ui.refused_boarding_list", F, true, true, "Weapon list under a refused boarding",
     "Waffenliste unter einem verweigerten Entern",
     "1.31: while the message about a refused boarding is open, weapons that could fire at the ship under the pointer "
     "light up in the list, though nobody aims. It depends on a few pixels. Fix: the list stays as it was.",
     "1.31: Solange die Meldung über ein verweigertes Entern offen ist, leuchten in der Liste Waffen auf, die auf das "
     "Schiff unter dem Zeiger feuern könnten, obwohl niemand zielt. Es hängt an wenigen Pixeln. Fix: Die Liste "
     "bleibt, wie sie war.",
     true},
    {"fix.ui.relocate_unexplored", F, true, true, "All relocations to an unexplored star",
     "Alle Verlegungen zu einem unerforschten Stern",
     "1.31: F5 on the fleet screen and F4 on the map take an unexplored star as the goal of all new ships and tell "
     "its name, F5 a black hole, too; the normal way refuses them. Fix: refused there, too. Takes away one order.",
     "1.31: F5 auf der Flottentafel und F4 auf der Karte nehmen einen unerforschten Stern als Ziel aller neuen "
     "Schiffe und nennen den Namen, F5 auch ein schwarzes Loch; der normale Weg lehnt sie ab. Fix: Auch dort "
     "abgelehnt. Nimmt einen Befehl weg."},
    {"fix.ui.repeat_cost_shown", F, true, true, "Right cost of repeatable research",
     "Richtige Kosten wiederholbarer Forschung",
     "1.31: the research window shows 10000 points too many for every research field that can be repeated: 25000 for "
     "the first level, which needs 15000. Fix: the window shows what is needed. Only the display.",
     "1.31: Das Forschungsfenster zeigt für jedes wiederholbare Forschungsgebiet 10000 Punkte zu viel: 25000 für die "
     "erste Stufe, die 15000 braucht. Fix: Das Fenster zeigt, was gebraucht wird. Nur die Anzeige."},
    {"fix.ui.research_turns", F, true, true, "Right number of turns until a breakthrough",
     "Richtige Rundenzahl bis zum Durchbruch",
     "1.31: the map shows a chance of 100 % beside about 2 turns, because the turn in which the points pass the cost "
     "is counted twice. Fix: it is counted once. Only the display.",
     "1.31: Die Karte zeigt eine Chance von 100 % neben etwa 2 Runden, weil die Runde, in der die Punkte die Kosten "
     "übersteigen, doppelt zählt. Fix: Sie zählt einmal. Nur die Anzeige."},
    {"fix.ui.right_button_after_load", F, true, true, "Right button after loading the automatic save",
     "Rechte Maustaste nach automatischer Sicherung",
     "1.31: with several people at one computer, a battle right after loading the automatic save ignores the right"
     " mouse button: ships cannot be turned with it. Fix: it works in every battle.",
     "1.31: Bei mehreren Leuten an einem Computer reagiert eine Schlacht gleich nach dem Laden der automatischen "
     "Sicherung nicht auf die rechte Maustaste: Schiffe lassen sich nicht damit drehen. Fix: Sie wirkt in jeder "
     "Schlacht.",
     true},
    {"fix.ui.score_icons", F, true, true, "Icon rows of the score screen", "Symbolreihen der Punktetafel",
     "1.31: an empire with fewer than 16 inhabitants shows one of another colony in the rest of its row, and fewer "
     "than 16 captured colonists show a wrong race. Fix: both rows show only the right ones.",
     "1.31: Ein Reich mit weniger als 16 Einwohnern zeigt im Rest der Reihe einen aus einer fremden Kolonie, und "
     "weniger als 16 gefangene Kolonisten zeigen ein falsches Volk. Fix: Beide Reihen zeigen nur die richtigen.",
     true},
    {"fix.ui.scrap_message", F, true, true, "Message after scrapping a captured ship",
     "Meldung nach dem Verschrotten eines erbeuteten Schiffs",
     "1.31: scrapping a captured ship can report a new technology without naming one, or name the same one twice. "
     "Fix: each is named once, and without a new one there is no message.",
     "1.31: Das Verschrotten eines erbeuteten Schiffs kann eine neue Technologie melden, ohne eine zu nennen, oder"
     " dieselbe zweimal nennen. Fix: Jede wird einmal genannt, und ohne eine neue kommt keine Meldung.",
     true},
    {"fix.ui.serious_reports", F, true, true, "Forced sales are serious reports", "Notverkäufe sind wichtige Meldungen",
     "1.31: with \"only serious reports\" the summary of the turn stays closed when ships, buildings or leaders had "
     "to go for want of money. Fix: it opens for them.",
     "1.31: Mit „nur Wichtiges“ bleibt die Übersicht der Runde zu, wenn Schiffe, Gebäude oder Anführer aus "
     "Geldmangel gehen mussten. Fix: Sie öffnet sich dafür."},
    {"fix.ui.ship_numbers", F, true, true, "Numbers of a ship", "Zahlen eines Schiffs",
     "1.31: the design screen counts an engine upgrade twice and leaves a targeting device out, the ship window "
     "halves a race's defense against missiles, shows negative structure with Tactical Combat off, and adds a "
     "ship's shield to that of a planet. Fix: the values of the battle.",
     "1.31: Der Schiffsentwurf zählt eine Triebwerksverbesserung doppelt und lässt ein Zielgerät aus, das "
     "Schiffsfenster halbiert die Abwehr eines Volkes gegen Raketen, zeigt ohne taktischen Kampf negative Struktur"
     " und zählt den Schild eines Schiffs zu dem eines Planeten. Fix: die Werte der Schlacht."},
    {"fix.ui.spy_points", F, true, true, "Spy bonuses in points", "Spionageboni in Punkten",
     "1.31: bonuses of spies have a percent sign, but they are points added to a roll of 1 to 100. Fix: a plus "
     "sign and no percent.",
     "1.31: Die Boni von Spionen haben ein Prozentzeichen, sind aber Punkte, die zu einem Wurf von 1 bis 100 "
     "gezählt werden. Fix: ein Pluszeichen und kein Prozent."},
    {"fix.ui.star_and_planet_icons", F, true, true, "Marks of brown stars and icons of tiny planets",
     "Zeichen brauner Sterne und winziger Planeten",
     "1.31: on the small maps a brown star never shows its owner, and in the colony's list of planets the smallest"
     " pictures of three climates are swapped. Fix: owner's color and right pictures.",
     "1.31: Auf den kleinen Karten zeigt ein brauner Stern nie seinen Besitzer, und in der Planetenliste der "
     "Kolonie sind die kleinsten Bilder dreier Klimata vertauscht. Fix: Farbe des Besitzers und richtige Bilder."},
    {"fix.ui.troop_numbers", F, true, true, "Numbers of the ground troops", "Zahlen der Bodentruppen",
     "1.31: in the box of an invasion the strength of a computer empire leaves out a bonus that is listed above "
     "it, and the governor who helps the troops is not named; the garrison box leaves his points out; the box after "
     "a raid misses the attackers' strength. Fix: every bonus that counts is listed and counted.",
     "1.31: Im Kasten einer Invasion fehlt der Stärke eines Computerreichs ein Bonus, der darüber steht, und der "
     "Gouverneur, der den Truppen hilft, wird nicht genannt; der Kasten der Garnison lässt seine Punkte weg; dem "
     "Kasten nach einem Überfall fehlt die Stärke der Angreifer. Fix: Jeder Bonus, der zählt, steht da und ist "
     "mitgezählt.",
     true},
    {"fix.ui.unseen_guard", F, true, true, "Guards in the planets list", "Wächter in der Planetenliste",
     "1.31: with an officer who knows the galaxy, the planets list shows worlds of unvisited stars without their "
     "guard. Fix: the guard is named, and the question before sending a ship tells of him.",
     "1.31: Mit einem Offizier, der die Galaxie kennt, zeigt die Planetenliste Welten unbesuchter Sterne ohne "
     "ihren Wächter. Fix: Der Wächter wird genannt, und die Frage vor dem Losschicken eines Schiffs weist auf ihn "
     "hin."},
    {"opt.combat.auto_may_retreat", O, false, true, "Ships on AUTO may retreat", "Schiffe auf AUTO dürfen fliehen",
     "1.31: when AUTO plays your ships, they fight a hopeless battle to the end; those of the computer players "
     "retreat. "
     "Option: yours retreat too, by the same rule, if you own another colony.",
     "1.31: Spielt AUTO deine Schiffe, kämpfen sie eine aussichtslose Schlacht zu Ende; die der Computerspieler "
     "fliehen. Option: Deine fliehen nach derselben Regel auch, wenn du eine weitere Kolonie besitzt."},
    {"opt.combat.one_shot_each", O, false, true, "One shot for each special weapon", "Ein Schuss je Spezialwaffe",
     "1.31: several trap weapons or planet breakers in one slot all go off at one target. Option: each shot "
     "uses one of them; the others can take another target. Changes battles.",
     "1.31: Mehrere Fallenwaffen oder Planetenbrecher auf einem Platz gehen alle auf ein Ziel los. Option: "
     "Jeder Schuss verbraucht eine; die anderen können ein anderes Ziel nehmen. Ändert Kämpfe."},
    {"opt.combat.ship_initiative", O, false, true, "Ship initiative", "Schiffsinitiative",
     "1.31: a setting of the player, kept in no save. Option: the ships of both sides act in one turn of a tactical "
     "battle, those with the highest initiative first; off: one side after the other. The save keeps it.",
     "1.31: eine Einstellung des Spielers, die in keinem Spielstand steht. Option: Die Schiffe beider Seiten handeln "
     "in einer Runde des taktischen Kampfes, die mit der höchsten Initiative zuerst; aus: eine Seite nach der anderen. "
     "Der Spielstand behält sie."},
    {"opt.combat.special_destroys_with_initiative", O, true, true, "Destroying specials with ship initiative",
     "Zerstörende Spezialwaffen mit Schiffsinitiative",
     "1.31: with ship initiative on, a ship-destroying special weapon only holds the target. Option: it destroys it "
     "on the third turn, as without ship initiative.",
     "1.31: Mit Schiffsinitiative hält eine schiffszerstörende Spezialwaffe das Ziel nur fest. Option: Sie zerstört "
     "es in der dritten Runde, wie ohne Schiffsinitiative."},
    {"opt.galaxy.closer_homes", O, false, true, "Closer home systems", "Heimatsysteme näher beieinander",
     "1.31: the home systems keep a minimum distance. Option: about 70 % of it, so the empires meet "
     "sooner.",
     "1.31: Die Heimatsysteme halten einen Mindestabstand. Option: etwa 70 % davon, die Reiche treffen "
     "sich früher."},
    {"opt.galaxy.double_stars", O, false, true, "Twice the stars", "Doppelt so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: twice as many (40, 72, 108, 142) on a map "
     "1.4 times as wide and high; the map shows the whole galaxy smaller. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: doppelt so viele (40, 72, 108, "
     "142) auf einer 1,4-mal so breiten und hohen Karte; die Karte zeigt die ganze Galaxie kleiner. Nur "
     "Remake-Spielstände."},
    {"opt.galaxy.farther_homes", O, false, true, "Home systems farther apart", "Heimatsysteme weiter auseinander",
     "1.31: the home systems keep a minimum distance. Option: up to about 120 % of it, where the map has "
     "room.",
     "1.31: Die Heimatsysteme halten einen Mindestabstand. Option: bis zu etwa 120 % davon, soweit die "
     "Karte Platz hat."},
    {"opt.galaxy.fewer_planets", O, false, true, "Fewer planets", "Weniger Planeten",
     "1.31: a table gives how many bodies a star gets. Option: the table is read three rows lower, so "
     "stars have fewer.",
     "1.31: Eine Tabelle legt fest, wie viele Himmelskörper ein Stern bekommt. Option: drei Zeilen tiefer "
     "gelesen, also weniger."},
    {"opt.galaxy.fewer_specials", O, false, true, "Fewer special finds", "Weniger besondere Funde",
     "1.31: about one system in three holds something special. Option: about one in six.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa jedes sechste."},
    {"opt.galaxy.fit_window", O, false, true, "Galaxy fits my window", "Galaxie passend zum Fenster",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: it gets the shape next to that of your window when the "
     "game starts: 16:9 from 4 empires on, 21:9 from 5, 32:9 from 8 in a large or huge galaxy; else, and with a random "
     "number of empires, 1.31's. The game keeps that shape.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: Sie bekommt die Form, die beim Start des Spiels "
     "deinem Fenster am nächsten ist: 16:9 ab 4 Reichen, 21:9 ab 5, 32:9 ab 8 in einer großen oder riesigen; sonst und "
     "bei zufälliger Zahl der Reiche die von 1.31. Das Spiel behält diese Form."},
    {"opt.galaxy.five_planet_homes", O, false, true, "Five planets at home", "Fünf Planeten daheim",
     "1.31: a home system can end with only 2 planets. Option: every home system has 5.",
     "1.31: Ein Heimatsystem kann bei nur 2 Planeten enden. Option: Jedes Heimatsystem hat 5."},
    {"opt.galaxy.friendlier_climates", O, false, true, "Friendlier climates", "Mildere Klimazonen",
     "1.31: the climate is drawn by weights. Option: climates that give food count twice.",
     "1.31: Das Klima wird nach Gewichten gezogen. Option: Klimazonen mit Nahrung zählen doppelt."},
    {"opt.galaxy.half_more_stars", O, false, true, "One and a half times the stars", "Eineinhalbmal so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: half as many again (30, 54, 81, 106) on a map "
     "1.2 times as wide and high. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: um die Hälfte mehr (30, 54, 81, "
     "106) auf einer 1,2-mal so breiten und hohen Karte. Nur Remake-Spielstände."},
    {"opt.galaxy.harsher_climates", O, false, true, "Harsher climates", "Rauere Klimazonen",
     "1.31: the climate is drawn by weights. Option: climates that give no food count twice.",
     "1.31: Das Klima wird nach Gewichten gezogen. Option: Klimazonen ohne Nahrung zählen doppelt."},
    {"opt.galaxy.larger_planets", O, false, true, "Larger planets", "Größere Planeten",
     "1.31: a planet's size is rolled from tiny to huge. Option: the roll is moved two steps up.",
     "1.31: Die Größe eines Planeten wird von winzig bis riesig gewürfelt. Option: Der Wurf steigt um zwei "
     "Stufen."},
    {"opt.galaxy.more_planets", O, false, true, "More planets", "Mehr Planeten",
     "1.31: a table gives how many bodies a star gets. Option: the table is read three rows higher, so "
     "stars have more.",
     "1.31: Eine Tabelle legt fest, wie viele Himmelskörper ein Stern bekommt. Option: drei Zeilen höher "
     "gelesen, also mehr."},
    {"opt.galaxy.more_space_monsters", O, false, true, "More space monsters", "Mehr Weltraummonster",
     "1.31: the difficulty gives the chance of a space monster at a system. Option: three times that "
     "chance.",
     "1.31: Die Schwierigkeit bestimmt die Chance auf ein Weltraummonster je System. Option: die dreifache "
     "Chance."},
    {"opt.galaxy.more_specials", O, false, true, "More special finds", "Mehr besondere Funde",
     "1.31: about one system in three holds something special. Option: about three in five.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa drei von fünf."},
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
    {"opt.galaxy.poorer_minerals", O, false, true, "Poorer minerals", "Ärmere Mineralien",
     "1.31: a table gives the minerals of a planet. Option: it is read three rows lower; gravity follows.",
     "1.31: Eine Tabelle legt die Mineralien eines Planeten fest. Option: drei Zeilen tiefer gelesen; die "
     "Schwerkraft folgt."},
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
    {"opt.galaxy.richer_minerals", O, false, true, "Richer minerals", "Reichere Mineralien",
     "1.31: a table gives the minerals of a planet. Option: it is read three rows higher; gravity follows.",
     "1.31: Eine Tabelle legt die Mineralien eines Planeten fest. Option: drei Zeilen höher gelesen; die "
     "Schwerkraft folgt."},
    {"opt.galaxy.smaller_planets", O, false, true, "Smaller planets", "Kleinere Planeten",
     "1.31: a planet's size is rolled from tiny to huge. Option: the roll is moved two steps down.",
     "1.31: Die Größe eines Planeten wird von winzig bis riesig gewürfelt. Option: Der Wurf sinkt um zwei "
     "Stufen."},
    {"opt.galaxy.star_cluster", O, false, true, "Dense star cluster", "Dichter Sternhaufen",
     "1.31: every galaxy size has its own map. Option: the stars of the chosen size stand closer together, on the map "
     "of the next smaller size. No effect on a small galaxy.",
     "1.31: Jede Galaxiegröße hat ihre eigene Karte. Option: Die Sterne der gewählten Größe stehen dichter, auf der "
     "Karte der nächstkleineren Größe. Keine Wirkung auf eine kleine Galaxie."},
    {"opt.galaxy.triple_stars", O, false, true, "Three times the stars", "Dreimal so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: three times as many (60, 108, 162, 213) on a "
     "map 1.8 times as wide and high. Turns take longer. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: dreimal so viele (60, 108, 162, "
     "213) auf einer 1,8-mal so breiten und hohen Karte. Spielzüge dauern länger. Nur Remake-Spielstände."},
    {"opt.galaxy.wide", O, false, true, "Galaxy for 16:9", "Galaxie für 16:9",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: it is a fifth wider and a sixth lower, so the whole "
     "map "
     "fills a wide window. Number and distances of the stars stay. Remake saves only.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: Sie ist ein Fünftel breiter und ein Sechstel "
     "niedriger, die ganze Karte füllt so ein breites Fenster. Zahl und Abstände der Sterne bleiben. Nur "
     "Remake-Spielstände."},
    {"opt.galaxy.wide_21_9", O, false, true, "Galaxy for 21:9", "Galaxie für 21:9",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: it is 1.4 times as wide and as much lower, so the "
     "whole "
     "map fills a 21:9 window. The stars stand as close as before, the longest ways are a quarter longer. Remake saves "
     "only.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: Sie ist 1,4-mal so breit und ebenso viel "
     "niedriger, die ganze Karte füllt so ein 21:9-Fenster. Die Sterne stehen so dicht wie sonst, die längsten Wege "
     "sind ein Viertel länger. Nur Remake-Spielstände."},
    {"opt.galaxy.wide_32_9", O, false, true, "Galaxy for 32:9", "Galaxie für 32:9",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: it is 1.75 times as wide and as much lower, for a 32:9 "
     "window. A long, narrow galaxy: the longest ways are half as long again, and with few empires many have only one "
     "neighbour. Remake saves only.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: Sie ist 1,75-mal so breit und ebenso viel "
     "niedriger, für ein 32:9-Fenster. Eine lange, schmale Galaxie: Die längsten Wege sind um die Hälfte länger, und "
     "bei wenigen Reichen haben viele nur einen Nachbarn. Nur Remake-Spielstände."},
    {"opt.newgame.post_warp_start", O, false, true, "Post-warp start", "Start nach dem Warp-Zeitalter",
     "1.31: an average start knows six research fields. Option: at an average start every empire also knows the "
     "technologies that cost up to 250 research points. No effect on the other start levels.",
     "1.31: Ein durchschnittlicher Start kennt sechs Forschungsfelder. Option: Beim durchschnittlichen Start kennt "
     "jedes Reich auch die Technologien bis 250 Forschungspunkte. Keine Wirkung auf die anderen Startstufen."},
    {"opt.research.keep_surplus", O, false, true, "Surplus research is kept", "Überschüssige Forschung bleibt",
     "1.31: a breakthrough uses up all collected research points, also those beyond the cost of the field. Option: "
     "these "
     "count for the next field, for every empire. Still at most one breakthrough a turn.",
     "1.31: Ein Durchbruch verbraucht alle gesammelten Forschungspunkte, auch die über die Kosten des Feldes hinaus. "
     "Option: Diese zählen für das nächste Feld, bei jedem Reich. Weiter höchstens ein Durchbruch je Spielzug."},
    {"opt.tech.cloak_expires_for_all_players", O, false, true, "Cloaking wears off for every player",
     "Tarnung lässt für jeden Spieler nach",
     "1.31: with ship initiative on, a cloaking technology wears off (and cloaks come back) only for player 0. "
     "Option: for every player.",
     "1.31: Mit Schiffsinitiative lässt eine Tarntechnologie nur für Spieler 0 nach (und nur dessen Tarnung kehrt "
     "zurück). Option: für jeden Spieler."},
    {"opt.ui.refit_price_shown", O, true, true, "Refit price in the choice", "Preis des Umrüstens in der Auswahl",
     "1.31: the two windows of a refit show the price of a new ship; what the refit itself costs stands only in the "
     "build list afterwards. Changed: the choice of the design names the price of the refit.",
     "1.31: Die zwei Fenster des Umrüstens zeigen den Preis eines neuen Schiffs; was das Umrüsten selbst kostet, steht "
     "erst danach in der Bauliste. Geändert: Die Auswahl des Entwurfs nennt den Preis des Umrüstens."},
    {"opt.view.cloaked_ships_stay_hidden", O, false, true, "Cloaked ships stay hidden on the map",
     "Getarnte Schiffe bleiben auf der Karte verborgen",
     "1.31: cloaked, stealthy or phased ships can show on the galaxy map. Option: they stay hidden.",
     "1.31: Getarnte, unauffällige oder phasenverschobene Schiffe können auf der Galaxiekarte erscheinen. Option: Sie "
     "bleiben verborgen."},
}};

// Fixes that are not in the Remake's "Recommended" for now, each with its reason. The register's check reads this list
// too (scripts/ci/check_fix_register.py).
constexpr std::array<std::string_view, 4> kHeldBack{
    "fix.colony.foreign_outpost_safe",  // it changes the game: the owner's decision (#1062)
    "fix.colony.garrison_limit",        // the computer players ended with fewer colonies in our test games (#773)
    "fix.combat.bombing_loads",         // bombing gets twice as strong for everybody (#835)
    "fix.events.monster_leaves_once",   // monsters become far more dangerous, and nobody has tried how much (#826)
};

// The ids a preset switches on, sorted.
std::vector<std::string> collect(std::span<const RuleOptionDef> registry, RuleMode mode, bool recommended_only) {
    std::vector<std::string> out;
    for (const RuleOptionDef& d : registry) {
        if (!selectable_in(d, mode)) {
            continue;
        }
        // Classic Recommended needs the flag; Remake Recommended = every fix that is not held back and every option
        // with the flag (map generator and other game-setup switches are not flagged: they stay off).
        if (recommended_only && !d.recommended && (mode == RuleMode::classic || d.kind == RuleOptionKind::opt)) {
            continue;
        }
        if (recommended_only && held_back(d.id)) {
            continue;
        }
        out.emplace_back(d.id);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Syntax of an option id.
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

// The registry and the look-up by id.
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

// Offered once, and without an effect in any game: the map of this program shows no zoom to the rules (#1150).
bool retired_rule_option(std::string_view id) noexcept {
    return id == "fix.events.arrival_without_zoom";
}

// Which options a mode offers, and which of those can be switched on.
bool available_in(const RuleOptionDef& def, RuleMode mode) noexcept {
    return def.kind == RuleOptionKind::fix || mode == RuleMode::remake;
}

bool held_back(std::string_view id) noexcept {
    return std::find(kHeldBack.begin(), kHeldBack.end(), id) != kHeldBack.end();
}

bool selectable_in(const RuleOptionDef& def, RuleMode mode) noexcept {
    return def.implemented && available_in(def, mode);
}

// Presets: their names, their sets, and which preset a set equals.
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
    // Every id once, known, offered in the mode and implemented; galaxy switches of one setting exclude each other.
    std::erase_if(enabled, retired_rule_option);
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
        if (const GalaxySetting* setting = galaxy_setting_of(id)) {
            for (std::size_t j = 0; j < i; ++j) {
                if (galaxy_setting_of(enabled[j]) == setting) {
                    return Unexpected<std::string>{
                        std::format("rule options \"{}\" and \"{}\" exclude each other", enabled[j], id)};
                }
            }
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "rule options: {} accepted in {} mode", enabled.size(), mode_name);
    return enabled;
}

std::vector<std::string> sanitize_rule_options(std::span<const RuleOptionDef> registry, RuleMode mode,
                                               std::vector<std::string> remembered, std::size_t* dropped) {
    // What cannot be switched on any more is dropped and counted; what never did anything goes without a word.
    std::erase_if(remembered, retired_rule_option);
    std::sort(remembered.begin(), remembered.end());
    remembered.erase(std::unique(remembered.begin(), remembered.end()), remembered.end());
    std::vector<std::string> kept;
    std::size_t gone = 0;
    for (std::string& id : remembered) {
        const RuleOptionDef* d = find_rule_option(registry, id);
        const GalaxySetting* setting = galaxy_setting_of(id);
        const bool taken = setting != nullptr && std::any_of(kept.begin(), kept.end(), [&](const std::string& other) {
                               return galaxy_setting_of(other) == setting;
                           });
        if (d != nullptr && selectable_in(*d, mode) && !taken) {
            kept.push_back(std::move(id));
        } else {
            ++gone;
        }
    }
    if (dropped != nullptr) {
        *dropped = gone;
    }
    OPENMOO2_LOG_DEBUG("sim", "rule options: {} of the remembered ones kept, {} dropped", kept.size(), gone);
    return kept;
}

// First fault of a registry: syntax, order, missing texts.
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
