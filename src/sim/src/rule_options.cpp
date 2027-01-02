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
constexpr auto kRegistry = std::to_array<RuleOptionDef>({
    {"fix.ai.better_shield", F, false, true, "An old shield counts less, not a better one",
     "Alter Schild zählt weniger, nicht ein besserer",
     "1.31: a computer player counts a ship as weaker when its shield is better than the owner can build, for "
     "example after a capture. An outdated shield costs nothing. Fix: the other way round. The same count decides "
     "which of your own warships is scrapped first when your money runs out: now those with old shields go earlier.",
     "1.31: Ein Computergegner hält ein Schiff für schwächer, wenn sein Schild besser ist, als der Besitzer ihn "
     "bauen kann, etwa nach einer Eroberung. Ein veralteter Schild kostet nichts. Behoben: umgekehrt. Danach "
     "richtet sich auch, welches deiner Kriegsschiffe bei Geldmangel zuerst verschrottet wird: Die mit altem Schild "
     "gehen nun früher."},
    {"fix.ai.character_picks", F, false, true, "Characters fit the race picks",
     "Charaktere passen zu den Volkseigenschaften",
     "1.31: the goals, ships and weapons a computer player prefers are drawn from its race picks, but better ship "
     "attack, better ship defence and a big food bonus count for nothing, and a small food bonus counts like a big "
     "one. Fix: "
     "every pick counts as it is. Different opponents in every new game.",
     "1.31: Ziele, Schiffe und Waffen, die ein Computergegner bevorzugt, werden aus seinen Volkseigenschaften "
     "ausgelost, "
     "aber besserer Schiffsangriff, bessere Schiffsverteidigung und ein großer Nahrungsbonus zählen nichts, und ein "
     "kleiner Nahrungsbonus zählt wie ein großer. Behoben: Jede Eigenschaft zählt, wie sie ist. Andere Gegner in jedem "
     "neuen Spiel."},
    {"fix.ai.colony_worth_flags", F, false, true, "Computer players rate colonies by their own race",
     "Computergegner bewerten Kolonien nach ihrem Volk",
     "1.31: a computer player rates a colony by the race that lives there instead of its own, and picks defence "
     "buildings by the costs and the danger of another colony. Fix: its own race and the right colony count. Computer "
     "players play differently.",
     "1.31: Ein Computergegner bewertet eine Kolonie nach dem Volk, das dort lebt, statt nach dem eigenen, und wählt "
     "Abwehranlagen nach Kosten und Gefahr einer anderen Kolonie. Behoben: Es zählen das eigene Volk und die richtige "
     "Kolonie. Computergegner spielen dadurch anders."},
    {"fix.ai.design_rival", F, false, true, "Computer players arm against empires they know",
     "Computergegner rüsten gegen die, die sie kennen",
     "1.31: a computer player designs its ships against the first empire of the list, in a game of one person "
     "always against that person, also when they never met. Fix: against an empire it has met, first of all one it "
     "is at war with; as long as it knows nobody, by its own technologies.",
     "1.31: Ein Computergegner entwirft seine Schiffe gegen das erste Reich der Liste, in einer Partie mit einer "
     "Person immer gegen diese, auch ohne Kontakt. Behoben: gegen ein Reich, das er kennt, zuerst eines, mit dem er "
     "Krieg führt; solange er niemanden kennt, nach den eigenen Technologien."},
    {"fix.ai.fighter_space", F, false, true, "Fighters take the space they need", "Jäger brauchen ihren Platz",
     "1.31: when a computer player designs a ship, the two larger kinds of fighters count with the space of the "
     "smallest kind, so the ship carries more weapons than fit. Fix: they count with their real space, as for you. "
     "Such ships of the computer players get weaker.",
     "1.31: Entwirft ein Computergegner ein Schiff, zählen die zwei größeren Arten von Jägern nur mit dem Platz der "
     "kleinsten, und das Schiff trägt mehr Waffen, als hineinpassen. Behoben: Sie zählen mit ihrem wahren Platz, wie "
     "bei "
     "dir. Solche Schiffe der Computergegner werden schwächer."},
    {"fix.ai.heavy_mount", F, false, true, "Heavy mounts only where they are allowed",
     "Schwere Lafette nur, wo sie erlaubt ist",
     "1.31: from the third difficulty level on a computer player puts the heavy mount on a beam weapon that you "
     "cannot have with it. Fix: it chooses among the weapons that take the mount.",
     "1.31: Ab der dritten Schwierigkeitsstufe baut ein Computergegner eine Strahlenwaffe mit schwerer Lafette ein, "
     "die es für dich so nicht gibt. Behoben: Er wählt unter den Waffen, die diese Lafette haben dürfen."},
    {"fix.ai.plan_owner", F, false, true, "No war over a planet you lost", "Kein Krieg um einen verlorenen Planeten",
     "1.31: a computer player can declare war on you when its fleet reaches a planet you no longer own. Fix: it looks "
     "who owns the planet before the fleet leaves and before it declares war. If you have lost it, it drops the plan. "
     "For that every plan notes whom it is against, so later ones can send a fleet, too.",
     "1.31: Ein Computergegner kann dir den Krieg erklären, wenn seine Flotte einen Planeten erreicht, der dir nicht "
     "mehr gehört. Behoben: Vor dem Aufbruch und vor der Kriegserklärung prüft er, wem der Planet gehört. Hast du ihn "
     "verloren, gibt er den Plan auf. Dafür merkt sich jeder Plan, wem er gilt; darum können auch spätere eine Flotte "
     "schicken."},
    {"fix.ai.revenge_plan", F, false, true, "A plan of revenge is not forgotten", "Ein Racheplan wird nicht vergessen",
     "1.31: a computer player whom you anger again and again plans an attack on one of your planets, but forgets it "
     "in the next turn, before a fleet can leave. Fix: a fleet has 20 turns to leave, unless there is war before. "
     "Whoever provokes computer players has to expect more secret attacks. Every plan notes whom it is against, so "
     "later ones can send a fleet, too.",
     "1.31: Ein Computergegner, den du immer wieder verärgerst, plant einen Angriff auf einen deiner Planeten, "
     "vergisst ihn aber im nächsten Spielzug, bevor eine Flotte aufbrechen kann. Behoben: Eine Flotte hat 20 "
     "Spielzüge Zeit zum Aufbruch, wenn nicht vorher Krieg ist. Wer Computergegner reizt, muss "
     "mit mehr geheimen Angriffen rechnen. Jeder Plan merkt sich, wem er gilt; darum können auch spätere eine Flotte "
     "schicken."},
    {"fix.ai.secret_attacks", F, false, true, "Secret attacks also after the first",
     "Geheime Angriffe auch nach dem ersten",
     "1.31: when a computer player plans an attack in secret, only its first plan of the game can send a fleet, and "
     "only against the first player. Later plans come to nothing. Fix: later plans can send a fleet, too, against "
     "the player they were made for. With several people at one computer each of them can be attacked this way. To "
     "have it as in 1.31, also switch off \"No war over a planet you lost\" and \"A plan of revenge is not "
     "forgotten\".",
     "1.31: Plant ein Computergegner heimlich einen Angriff, kann nur sein erster Plan im Spiel eine Flotte schicken, "
     "und nur gegen den ersten Spieler. Spätere Pläne führen zu nichts. Behoben: Auch spätere Pläne können "
     "eine Flotte schicken, gegen den Spieler, dem sie gelten. Bei mehreren Spielern an einem Computer kann es dadurch "
     "jeden treffen. Wie in 1.31 ist es erst, wenn auch \"Kein Krieg um einen verlorenen Planeten\" und "
     "\"Ein Racheplan wird nicht vergessen\" aus sind."},
    {"fix.ai.settlers_when_behind", F, false, true, "Small computer empires go on settling",
     "Kleine Computerreiche siedeln weiter",
     "1.31: the more colonies a computer player is behind the largest empire, the less often it orders a colony "
     "ship; from 50 on it never does again. Fix: a chance of 5 in 100 for each shipyard and turn always remains.",
     "1.31: Je mehr Kolonien einem Computergegner auf das größte Reich fehlen, desto seltener bestellt er ein "
     "Kolonieschiff, ab 50 nie wieder. Behoben: Eine Chance von 5 zu 100 je Werft und Spielzug bleibt immer."},
    {"fix.ai.ships_on_order", F, false, true, "Ships on order count for the plan",
     "Bestellte Schiffe zählen im Plan mit",
     "1.31: a computer player counts the warships in its shipyards with a strength of 0, so one shipyard after the "
     "other gets an order for the same need. Fix: they count from the order on, but only in the plan of their "
     "owner. Not recommended for now: in our test games computer players ended with a third fewer warships.",
     "1.31: Ein Computergegner zählt die Kriegsschiffe in seinen Werften mit der Stärke 0, daher bekommt eine Werft "
     "nach der anderen einen Auftrag für denselben Bedarf. Behoben: Sie zählen ab der Bestellung, aber nur im Plan "
     "ihres Besitzers. Vorerst nicht empfohlen: In unseren Testspielen hatten Computergegner am Ende ein Drittel "
     "weniger Kriegsschiffe."},
    {"fix.ai.shortage_as_wealth", F, false, true, "A shortage does not count as wealth",
     "Mangel zählt nicht als Reichtum",
     "1.31: a colony with less than 15 industry wants the training of ship crews before all other buildings. An "
     "empire that loses 64 BC or more a turn plans like the richest one, as long as it has 1500 BC, and builds more "
     "defences. Both also count for your colonies that build automatically. An empire in debt draws space monsters. "
     "Fix: a shortage counts as nothing.",
     "1.31: Eine Kolonie mit weniger als 15 Industrie will vor allen anderen Gebäuden die Ausbildung der "
     "Schiffsbesatzungen. Ein Reich, das 64 BC oder mehr je Spielzug verliert, plant wie das reichste, solange es "
     "1.500 BC hat, und baut mehr Abwehr. Beides gilt auch für deine Kolonien, die automatisch bauen. Ein Reich mit "
     "Schulden zieht Weltraummonster an. Behoben: Mangel zählt als nichts."},
    {"fix.ai.spy_groups", F, false, true, "No group of spies is lost on the way",
     "Keine Gruppe Spione geht unterwegs verloren",
     "1.31: a computer player with more than 63 spies sends them in groups. A second group to the same empire takes "
     "the place of the first, and up to 63 spies are gone. Fix: an empire that has its 63 gets no further group; "
     "the others go elsewhere or stay home. Only when there are 63 at home and at every empire it can send them to, "
     "the rest is lost.",
     "1.31: Ein Computergegner mit mehr als 63 Spionen schickt sie in Gruppen los. Eine zweite Gruppe an dasselbe "
     "Reich tritt an die Stelle der ersten, und bis zu 63 Spione sind weg. Behoben: Ein Reich mit 63 bekommt keine "
     "weitere Gruppe, die anderen gehen woandershin oder bleiben zu Hause. Nur wenn zu Hause und bei jedem "
     "möglichen Reich schon 63 sind, geht der Rest verloren."},
    {"fix.ai.spy_targets", F, false, true, "Good spy defence does not draw spies",
     "Gute Spionageabwehr lockt keine Spione an",
     "1.31: a computer player sends its spies where much can be stolen and little stands in the way. With a spy "
     "defence above 100 this turns round, and nearly all of its spies go to the best protected empire. Fix: up to 100 "
     "a better defence keeps more spies away, above that it stays so. It only counts with a spy at home.",
     "1.31: Ein Computergegner schickt seine Spione dorthin, wo viel zu stehlen ist und wenig im Weg steht. Ab einer "
     "Spionageabwehr über 100 kehrt sich das um, und fast alle Spione der Computergegner gehen zum am besten "
     "geschützten Reich. Behoben: Bis 100 hält eine bessere Abwehr mehr Spione fern, darüber bleibt es dabei. Sie "
     "zählt nur mit einem Spion zu Hause."},
    {"fix.ai.strong_ships", F, false, true, "Very strong ships count in full", "Sehr starke Schiffe zählen voll",
     "1.31: in the plans of the computer players a ship with a strength above 32,767 counts as below zero. They stop "
     "arming against the strongest ships and send colony ships with far too weak an escort. Fix: every strength "
     "counts as it is.",
     "1.31: In den Plänen der Computergegner zählt ein Schiff mit einer Stärke über 32.767 als weniger als nichts. "
     "Sie rüsten gegen die stärksten Schiffe nicht mehr und schicken Kolonieschiffe mit viel zu schwachem Geleit. "
     "Behoben: Jede Stärke zählt, wie sie ist."},
    {"fix.colony.base_needs_place", F, true, true, "Settlement base only with a free planet",
     "Siedlungsbasis nur mit freiem Planeten",
     "1.31: you can build a settlement base although only another empire's outpost is left at the star; it is then "
     "scrapped. When the star is full, other finished bases vanish without a word, and giving up one gives up all. "
     "Fix: the base needs a free planet or your own outpost, each base asks for itself, and a message tells what was "
     "scrapped.",
     "1.31: Du kannst eine Siedlungsbasis bauen, obwohl beim Stern nur noch ein fremder Außenposten ist; sie wird dann "
     "verschrottet. Ist der Stern voll, verschwinden andere fertige Basen ohne ein Wort, und wer eine aufgibt, "
     "verliert alle. Behoben: Sie braucht einen freien Planeten oder deinen eigenen Außenposten, jede Basis fragt für "
     "sich, und Verschrottetes wird gemeldet."},
    {"fix.colony.bought_item_locked", F, true, true, "Nothing goes before a bought item",
     "Nichts kommt vor einen gekauften Auftrag",
     "1.31: pick up a line of the build queue, buy the first item, then add another one: it goes before the bought "
     "item and gets the production you paid for. Fix: the bought item stays first.",
     "1.31: Nimmst du eine Zeile der Bauliste auf, kaufst den ersten Auftrag und fügst einen weiteren hinzu, steht "
     "dieser vorn und bekommt die bezahlte Produktion. Behoben: Der gekaufte Auftrag bleibt vorn.",
     true},
    {"fix.colony.conquered_purchase", F, false, true, "No bought production for a conqueror",
     "Gekaufte Produktion geht nicht an Eroberer",
     "1.31: production that was bought stays in a colony when the bought item can no longer be built, for example "
     "because its yard was sold. Whoever conquers the colony then gets it for their first item. Fix: it is lost, like "
     "the production of the item in work.",
     "1.31: Gekaufte Produktion bleibt in einer Kolonie liegen, wenn der gekaufte Auftrag wegfällt, etwa weil die "
     "Werft verkauft wurde. Wer die Kolonie dann erobert, bekommt sie für den ersten eigenen Auftrag. Behoben: Sie "
     "verfällt, wie die Produktion des begonnenen Auftrags."},
    {"fix.colony.foreign_outpost_safe", F, false, true, "No settling on a foreign outpost",
     "Kein Siedeln auf fremden Außenposten",
     "1.31: a settlement base or a colony ship may be put on a planet with another empire's outpost; the outpost "
     "becomes your colony, without a fight or a word. Fix: the choice of the planet refuses it, an outpost has to be "
     "conquered. In no recommended set, because it changes the game.",
     "1.31: Eine Siedlungsbasis oder ein Kolonieschiff darf auf einen Planeten mit einem fremden Außenposten gesetzt "
     "werden; der Außenposten wird deine Kolonie, ohne Kampf und ohne ein Wort. Behoben: Die Auswahl des Planeten "
     "lehnt das ab, einen Außenposten muss man erobern. In keiner empfohlenen Auswahl, weil es das Spiel ändert."},
    {"fix.colony.garrison_limit", F, false, true, "Trained troops stay in a full colony",
     "Ausgebildete Truppen bleiben in vollen Kolonien",
     "1.31: a colony with many people trains a ground unit every five turns and disbands it in the next turn, because "
     "two different limits are used. Fix: units stay as long as the population allows them. A few more troops. Not "
     "recommended for now in either mode: in our test games the computer players ended with fewer colonies, about "
     "three on average.",
     "1.31: Eine Kolonie mit vielen Bewohnern bildet alle fünf Spielzüge eine Bodeneinheit aus und löst sie im "
     "nächsten Spielzug wieder auf, weil zwei verschiedene Grenzen gelten. Behoben: Einheiten bleiben, solange die "
     "Bevölkerung sie erlaubt. Etwas mehr Truppen. Vorerst in keinem Modus empfohlen: In unseren Testspielen hatten "
     "die Computergegner am Ende weniger Kolonien, im Mittel etwa drei."},
    {"fix.colony.lost_refit_officer", F, false, true, "Leader of a ship lost with its yard is free",
     "Anführer eines mit der Werft verlorenen Schiffs ist frei",
     "1.31: when a yard goes, a large ship that is being refitted there is lost with it. Its leader stays on the list "
     "as serving on that ship, costs money and helps nobody. In Classic the same happens when you take a refit out of "
     "the build list. Fix: he is free again and can get a new post.",
     "1.31: Geht eine Werft verloren, ist auch ein großes Schiff weg, das dort umgerüstet wird. Sein Anführer steht "
     "weiter auf diesem Schiff in der Liste, kostet Geld und hilft niemandem. In Classic ebenso, wenn du ein Umrüsten "
     "aus der Bauliste nimmst. Behoben: Er ist wieder frei und kann einen neuen Posten bekommen."},
    {"fix.colony.refit_taken_back", F, false, true, "Cancelled refit keeps the ship",
     "Abgebrochenes Umrüsten kostet kein Schiff",
     "1.31: order a refit, then take it out of the queue again or leave the build screen with CANCEL, and the ship is "
     "lost. Fix: until you leave with OK the ship stays as it was, without a question. A refit ordered earlier is "
     "still lost with its ship when you take it out.",
     "1.31: Bestellst du das Umrüsten eines Schiffs und nimmst es gleich wieder aus der Bauliste oder verlässt den "
     "Baubildschirm mit CANCEL, ist das Schiff verloren. Behoben: Bis du mit OK bestätigst, bleibt das Schiff ohne "
     "Frage, wie es war. Nimmst du ein früher bestelltes Umrüsten heraus, ist das Schiff weiter verloren."},
    {"fix.colony.repeat_cancel_after_purchase", F, true, true, "No money from cancelled repeats",
     "Kein Geld aus abgebrochenen Wiederholungen",
     "1.31: buy an item that is set to repeat, cancel the repeat in the same turn, and the money stays as stored "
     "production. Fix: the repeat of a bought item cannot be cancelled in that turn.",
     "1.31: Kaufst du einen Auftrag mit Wiederholung und brichst sie im selben Spielzug ab, bleibt das Geld als "
     "Produktion liegen. Behoben: Die Wiederholung eines gekauften Auftrags lässt sich in diesem Spielzug nicht "
     "abbrechen."},
    {"fix.colony.settler_job_check", F, true, true, "Settlers farm where there are fields",
     "Siedler werden Farmer, wo es Felder gibt",
     "1.31: when you send colonists to the farmers of another colony, the fields of the colony they leave count. So "
     "they are refused although there are fields, or sent to a world without any. Fix: the fields of their new colony "
     "count.",
     "1.31: Schickst du Kolonisten zu den Farmern einer anderen Kolonie, zählen die Felder der Kolonie, die sie "
     "verlassen. So werden sie abgelehnt, obwohl es dort Felder gibt, oder auf eine Welt ohne Felder geschickt. "
     "Behoben: Es zählen die Felder der neuen Kolonie."},
    {"fix.colony.spy_without_room", F, false, true, "Spy without room", "Spion ohne Platz",
     "1.31: when a spy is finished and all 63 places are taken, you get 101 BC for 100 production, twice as much as "
     "for trade goods, and the next item of the build queue is lost. Fix: you get as much as for trade goods, and the "
     "next item stays.",
     "1.31: Wird ein Spion fertig und alle 63 Plätze sind belegt, bekommst du 101 BC für 100 Produktion, doppelt so "
     "viel wie für Handelswaren, und der nächste Auftrag der Bauliste geht verloren. Behoben: Du bekommst so viel wie "
     "für Handelswaren, und der nächste Auftrag bleibt."},
    {"fix.combat.battle_signs", F, true, true, "Signs in battle tell the truth", "Anzeigen im Kampf stimmen",
     "1.31: the word for a ship that cannot move comes and goes a round late; a weapon without ammunition looks the "
     "same switched on and off; missiles point the wrong way after their target jumped, and so do fighters on their "
     "way home; a leader is heard when ships without one explode. Fix: these signs fit what happens. Pictures and "
     "sound only.",
     "1.31: Das Wort für ein unbewegliches Schiff kommt und geht eine Runde zu spät; eine Waffe ohne Munition sieht "
     "an- und abgeschaltet gleich aus; Raketen zeigen nach einem Sprung ihres Ziels in die falsche Richtung, ebenso "
     "Jäger auf dem Heimweg; ein Anführer ist zu hören, wenn Schiffe ohne Anführer explodieren. Behoben: Diese "
     "Anzeigen stimmen. Nur Bild und Ton."},
    {"fix.combat.black_hole_retreat", F, false, true, "No retreat out of a black hole",
     "Kein Rückzug aus einem Schwarzen Loch",
     "1.31: a ship held by an artificial black hole can still leave the battle if it had its order before and the "
     "attacker has no loaded ordinary beam weapon left. Fix: a ship that cannot move at the start of its turn stays. "
     "Changes such battles.",
     "1.31: Ein Schiff in einem künstlichen Schwarzen Loch kann den Kampf noch verlassen, wenn es den Befehl vorher "
     "bekam und der Angreifer keine geladene gewöhnliche Strahlenwaffe mehr hat. Behoben: Ein Schiff, das sich zu "
     "Beginn seines Zuges nicht bewegen kann, bleibt. Ändert solche Kämpfe."},
    {"fix.combat.board_once", F, false, true, "One boarding a turn", "Einmal entern je Runde",
     "1.31: after a boarding, WAIT brings the next ship with BOARD still lit, and WAIT again the first one: it "
     "boards once more, as often as you like. Fix: a ship boards once a turn, as the button says.",
     "1.31: Lässt du ein Schiff nach dem Entern warten und das nächste mit gedrücktem Knopf zum Entern auch, dann "
     "entert das erste noch einmal, so oft du willst. Behoben: Ein Schiff entert einmal je Runde, wie es der Knopf "
     "sagt."},
    {"fix.combat.bombing_loads", F, false, true, "Bombing drops every bomb", "Die Bombardierung wirft jede Bombe ab",
     "1.31, tactical battles on: a bombardment has ten rounds, but each round takes two loads, so bombs fall in five "
     "of them and fighters never fly. The forecast shows just that. Fix: one load a round, and fighters bomb once. "
     "Bombing gets twice as strong, for the computer players too. That is why it is not recommended for now in "
     "either mode.",
     "1.31, mit taktischen Kämpfen: Eine Bombardierung hat zehn Runden, aber jede kostet zwei Ladungen, so fallen "
     "Bomben nur in fünf, und Jäger fliegen nie. Die Vorschau zeigt genau das. Behoben: eine Ladung je Runde, und "
     "Jäger werfen einmal Bomben. Bombardieren wird doppelt so stark, auch für die Computergegner. Darum ist es "
     "vorerst in keinem Modus empfohlen."},
    {"fix.combat.broken_cloak", F, false, true, "A broken cloak hides no ship", "Defekte Tarnung verbirgt kein Schiff",
     "1.31: a ship stays hidden although its hiding device is destroyed. Fix: it is seen at once, until the device is "
     "repaired. Changes battles.",
     "1.31: Ein Schiff bleibt verborgen, obwohl sein Tarngerät zerstört ist. Behoben: Es ist sofort zu sehen, bis das "
     "Gerät repariert ist. Ändert Kämpfe."},
    {"fix.combat.broken_weapon_fires", F, false, true, "Broken weapons do not fire", "Zerstörte Waffen feuern nicht",
     "1.31: weapons that are destroyed after they were loaded for the turn still fire in that turn. Fix: only weapons "
     "that still work fire. Changes battles.",
     "1.31: Waffen, die zerstört werden, nachdem sie für den Zug geladen wurden, feuern in diesem Zug trotzdem. "
     "Behoben: Nur Waffen, die noch arbeiten, feuern. Ändert Kämpfe."},
    {"fix.combat.capture_crew", F, false, true, "Crew experience counts in a capture",
     "Erfahrung der Besatzung zählt beim Entern",
     "1.31: the experience of the crews counts when marines raid a ship, and the computer counts on it when it plans a "
     "boarding, but it has no effect when they try to capture the ship. Fix: it counts there in the same way. Changes "
     "battles.",
     "1.31: Die Erfahrung der Besatzungen zählt bei einem Überfall, und der Computergegner rechnet damit, wenn er das "
     "Entern plant, aber beim Versuch, das Schiff zu kapern, hat sie keine Wirkung. Behoben: Sie zählt dort genauso. "
     "Ändert Kämpfe."},
    {"fix.combat.captured_carrier_fighters", F, false, true, "Fighters of a captured ship stay loyal",
     "Jäger eines gekaperten Schiffs bleiben treu",
     "1.31: fighters whose carrier is captured turn against their own side once they lose their target. Fix: they look "
     "for an enemy of their own side; without one they are gone. Changes battles.",
     "1.31: Jäger, deren Trägerschiff gekapert wird, wenden sich gegen die eigene Seite, sobald sie ihr Ziel "
     "verlieren. Behoben: Sie suchen einen Feind ihrer eigenen Seite; gibt es keinen, sind sie verloren. Ändert "
     "Kämpfe."},
    {"fix.combat.captured_retreat", F, false, true, "A captured ship does not retreat",
     "Ein gekapertes Schiff zieht sich nicht zurück",
     "1.31: when boarding shuttles take a ship while it is turning to leave the battle, it leaves all the same, with "
     "its new owner. Fix: it stays, as if it had been taken a moment earlier. Changes such battles.",
     "1.31: Kapern Entermannschaften aus Shuttles ein Schiff, während es sich zum Verlassen des Kampfes dreht, "
     "verlässt es ihn trotzdem, mit seinem neuen Besitzer. Behoben: Es bleibt, als wäre es einen Augenblick früher "
     "gekapert worden. Ändert solche Kämpfe."},
    {"fix.combat.captured_ship_rests", F, false, true, "A captured ship takes no orders",
     "Ein gekapertes Schiff nimmt keine Befehle an",
     "1.31: without ship initiative you can click a ship you have just captured and fire what it still has loaded "
     "at its former friends, although your people cannot use captured ships. Fix: it stays out of the battle.",
     "1.31: Ohne Schiffsinitiative kannst du ein eben gekapertes Schiff anklicken und mit seinen geladenen Waffen "
     "auf seine früheren Freunde schießen, obwohl dein Volk gekaperte Schiffe nicht einsetzen kann. Behoben: Es "
     "bleibt aus dem Kampf."},
    {"fix.combat.damage_quirks", F, false, true, "Combat damage slips", "Schadensfehler im Kampf",
     "1.31: a ship's evasion device can save a missile, weapons that break structure do their extra damage twice, "
     "faster missiles are no harder to hit, and in computed battles a ship goes on firing at a wreck. Fix: all four "
     "are "
     "right. Changes battles.",
     "1.31: Das Ausweichsystem eines Schiffs kann eine Rakete retten, Waffen gegen die Struktur machen ihren "
     "Zusatzschaden doppelt, schnellere Raketen sind nicht schwerer zu treffen, und in berechneten Kämpfen feuert ein "
     "Schiff weiter auf ein Wrack. Behoben: Alle vier stimmen. Ändert Kämpfe."},
    {"fix.combat.defence_range_at_moment", F, false, true, "Defensive fire at the real distance",
     "Abwehrfeuer auf die wahre Entfernung",
     "1.31: a ship that flies past is shot at as if it still stood where its move began, so it is hardly hit. "
     "Fix: the distance and the side at that moment count. Changes battles.",
     "1.31: Auf ein vorbeifliegendes Schiff wird geschossen, als stünde es noch am Anfang seines Zuges; es wird kaum "
     "getroffen. Behoben: Entfernung und Seite in diesem Augenblick zählen. Ändert Kämpfe."},
    {"fix.combat.explosion_draws", F, false, true, "Combat effects use no random numbers",
     "Kampfeffekte ohne Zufallszahlen",
     "1.31: explosions and some other effects use up random numbers of the battle, so the same battle ends differently "
     "with the combat effects on or off. Fix: pictures and sounds use up none, and an exploding ship is gone before "
     "its blast hits. Changes battle results.",
     "1.31: Explosionen und einige andere Effekte verbrauchen Zufallszahlen des Kampfes, daher endet derselbe Kampf "
     "mit und ohne Kampfeffekte verschieden. Behoben: Bilder und Klänge verbrauchen keine mehr, und ein explodierendes "
     "Schiff ist weg, bevor seine Druckwelle trifft. Ändert Kampfergebnisse."},
    {"fix.combat.fast_ships_without_drive", F, false, true, "Fast ships fight without a drive",
     "Schnelle Schiffe kämpfen ohne Antrieb",
     "1.31: a race with fast ships reaches other stars before it has a drive, but in a battle such a ship stands still "
     "beside the planet and counts as an orbital base. When it is lost or attacks, the colony can lose its real one. "
     "Fix: it is a ship and moves with the bonus of its race. Changes such battles.",
     "1.31: Ein Volk mit schnellen Schiffen erreicht andere Sterne, bevor es einen Antrieb hat. Im Kampf steht ein "
     "solches Schiff aber still neben dem Planeten und zählt als Orbitalbasis. Geht es verloren oder greift es an, "
     "kann die Kolonie ihre echte verlieren. Behoben: Es ist ein Schiff und bewegt sich mit dem Bonus seines Volkes. "
     "Ändert solche Kämpfe."},
    {"fix.combat.fighter_aim_point", F, false, true, "Fighters strike alike from every side",
     "Jäger treffen von jeder Seite gleich",
     "1.31: fighters aim to the right of the target, so from the right they strike at once and from the left "
     "often a turn later. Fix: they aim at its middle. Changes battles.",
     "1.31: Jäger zielen rechts neben das Ziel. Von rechts treffen sie sofort, von links oft erst eine Runde später. "
     "Behoben: Sie zielen auf seine Mitte. Ändert Kämpfe."},
    {"fix.combat.fighter_beam_maximum", F, false, true, "Fighter beams keep their maximum",
     "Jägerstrahlen halten ihr Maximum ein",
     "1.31: a fighter beam that hits fully does one point more than the maximum of its weapon. Fix: the "
     "maximum is the limit. Changes battles.",
     "1.31: Ein voller Treffer eines Jägerstrahls macht einen Punkt mehr als das Maximum seiner Waffe. Behoben: Das "
     "Maximum ist die Grenze. Ändert Kämpfe."},
    {"fix.combat.fighters_own_target", F, false, true, "Fighters stay with their missiles",
     "Jäger bleiben an ihren Raketen",
     "1.31: fighters sent after missiles often follow a ship that has nothing to do with them and strike from far "
     "away, and they start although the ship's beams have just shot the missiles down: then they are lost. Fix: "
     "they follow only their own target and stay aboard when it is gone.",
     "1.31: Jäger, die Raketen abfangen sollen, folgen oft einem Schiff, das nichts damit zu tun hat, und treffen "
     "aus der Ferne, und sie starten, obwohl die Strahlen des Schiffs die Raketen gerade abgeschossen haben: Dann "
     "sind sie verloren. Behoben: Sie folgen nur ihrem Ziel und bleiben an Bord, wenn es weg ist."},
    {"fix.combat.fighters_reload", F, false, true, "Every fighter that comes home counts",
     "Jeder heimkehrende Jäger zählt",
     "1.31: four fighters fill a bay and the rest is lost: when 11 of 12 come home, one of three bays is gone, "
     "also after the battle. Fix: the bays stay, and the fighters that came home start again. Changes battles.",
     "1.31: Vier Jäger füllen einen Hangar, der Rest geht verloren: Kehren 11 von 12 heim, fehlt einer von drei "
     "Hangars, auch nach dem Kampf. Behoben: Die Hangars bleiben, und die heimgekehrten Jäger starten wieder. Ändert "
     "Kämpfe."},
    {"fix.combat.fled_ship_saved", F, false, true, "A ship that got away is not lost",
     "Ein entkommenes Schiff ist nicht verloren",
     "1.31: when enemy fire breaks half of a ship's drive while it leaves a battle, the ship gets away, but it counts "
     "as destroyed when the battle is over. Fix: it comes home with its damage and its leader. Changes such battles.",
     "1.31: Zerstört feindliches Feuer die Hälfte des Antriebs eines Schiffs, während es einen Kampf verlässt, "
     "entkommt das Schiff, zählt nach dem Kampf aber als zerstört. Behoben: Es kommt beschädigt und mit seinem "
     "Anführer davon. Ändert solche Kämpfe.",
     true},
    {"fix.combat.frozen_ship_out", F, false, true, "Frozen ships are out of the battle",
     "Eingefrorene Schiffe sind aus dem Kampf",
     "1.31: a ship in suspended time can be boarded, and its jammer and its block against retreats go on "
     "working. Losing one of two such weapons sets both victims free. Fix: no boarding, those devices rest, "
     "and one lost weapon frees one ship. Changes battles.",
     "1.31: Ein eingefrorenes Schiff kann geentert werden, und sein Störsender und seine Rückzugssperre arbeiten "
     "weiter. Der Verlust einer von zwei Einfrierwaffen befreit beide Opfer. Behoben: Kein Entern, diese Geräte ruhen, "
     "und eine verlorene Waffe befreit ein Schiff. Ändert Kämpfe."},
    {"fix.combat.guardian_must_fall", F, false, true, "The guardian must really fall",
     "Der Wächter muss wirklich fallen",
     "1.31: a battle ends after 50 rounds. If your fleet, or a part of it, still lives then, you get the prize for the "
     "guardian of the special star although it stands there unharmed, for example because a weapon held it still. "
     "Fix: only who destroys or captures it gets the prize, computer players too.",
     "1.31: Ein Kampf endet nach 50 Runden. Lebt deine Flotte dann noch, auch nur ein Teil, bekommst du den Preis für "
     "den Wächter des besonderen Sterns, obwohl er unversehrt dasteht, etwa weil eine Waffe ihn festhielt. Behoben: "
     "Nur wer ihn zerstört oder kapert, bekommt den Preis, auch bei Computergegnern."},
    {"fix.combat.hidden_ship_untouchable", F, false, true, "Fully hidden ships are out of reach",
     "Ganz verborgene Schiffe sind unerreichbar",
     "1.31: a fully hidden ship cannot be shot at, but a player can board it, and area weapons and explosions "
     "hurt it. Fix: neither is possible. Changes battles.",
     "1.31: Auf ein ganz verborgenes Schiff kann niemand schießen, aber ein Spieler kann es entern, und Flächenwaffen "
     "und Explosionen treffen es. Behoben: Beides ist nicht möglich. Ändert Kämpfe."},
    {"fix.combat.immobile_ship_end", F, true, true, "Battle end with a ship that cannot move",
     "Kampfende mit einem unbeweglichen Schiff",
     "1.31: the game hangs at the end of a battle when a ship cannot move, because it has no combat speed or enemy "
     "beams still hold it. Fix: the beams let go, and such a ship keeps its drive as it is.",
     "1.31: Das Spiel hängt am Ende eines Kampfes, wenn sich ein Schiff nicht bewegen kann, weil es keine "
     "Kampfgeschwindigkeit hat oder feindliche Strahlen es noch halten. Behoben: Die Strahlen lassen los, und ein "
     "solches Schiff behält seinen Antrieb, wie er ist."},
    {"fix.combat.initiative_fraction", F, false, true, "Ship initiative counts all of the attack",
     "Schiffsinitiative zählt den ganzen Angriff",
     "1.31: with ship initiative the ships act by speed plus a tenth of their beam attack, and the tenth is "
     "rounded down, so an attack of 59 counts like one of 50. Fix: nothing is rounded. Changes the order in "
     "battles with ship initiative.",
     "1.31: Mit Schiffsinitiative handeln die Schiffe nach Geschwindigkeit plus einem Zehntel des Strahlenangriffs, "
     "und das Zehntel wird abgerundet: 59 zählt wie 50. Behoben: Es wird nichts gerundet. Ändert die Reihenfolge in "
     "Kämpfen mit Schiffsinitiative."},
    {"fix.combat.jump_breaks_beam", F, false, true, "A jump ends a holding beam", "Ein Sprung beendet den Haltestrahl",
     "1.31: a holding beam lets go when one of the two ships flies out of its reach, but not when it jumps away; the "
     "held ship then stays slow or cannot move at any distance. Fix: the beam lets go after a jump, too. Changes "
     "battles.",
     "1.31: Ein Haltestrahl lässt los, wenn eines der beiden Schiffe aus seiner Reichweite fliegt, aber nicht, wenn es "
     "wegspringt; das gehaltene Schiff bleibt dann in jeder Entfernung langsam oder unbeweglich. Behoben: Der Strahl "
     "lässt auch nach einem Sprung los. Ändert Kämpfe."},
    {"fix.combat.jump_reach", F, false, true, "Jump reaches 20 squares", "Sprung reicht 20 Felder",
     "1.31: the device that makes a ship jump reaches 20 squares, but as far as the ship can move when that is more, "
     "so fast ships jump farther. Fix: 20 squares for every ship, as the game's help says; a fast ship can still fly "
     "farther. Changes battles.",
     "1.31: Das Gerät, mit dem ein Schiff springt, reicht 20 Felder, bei schnelleren Schiffen aber so weit, wie das "
     "Schiff fliegen kann. Behoben: 20 Felder für jedes Schiff, wie es die Hilfe des Spiels sagt; ein schnelles Schiff "
     "kann weiterhin weiter fliegen. Ändert Kämpfe."},
    {"fix.combat.keep_target", F, false, true, "Strong ships stay with their target",
     "Starke Schiffe bleiben bei ihrem Ziel",
     "1.31: a computer ship, or yours on AUTO, prefers the target it already shoots at, but the strongest ships do "
     "not: "
     "they change it after every weapon, damage two enemies and destroy none. Fix: they stay with one. Large fleets "
     "full of the best missiles get much stronger on AUTO.",
     "1.31: Ein Computerschiff, oder deines auf AUTO, bleibt lieber bei dem Ziel, auf das es schon schießt, die "
     "stärksten Schiffe aber nicht: Sie wechseln nach jeder Waffe, beschädigen zwei Gegner und zerstören keinen. "
     "Behoben: Sie bleiben bei einem. Große Flotten voller bester Raketen werden auf AUTO viel stärker."},
    {"fix.combat.last_ship_ends_turn", F, false, true, "T ends the last ship's turn, too",
     "T beendet auch den Zug des letzten Schiffs",
     "1.31: with ship initiative, the key T for the last ship that can still act changes nothing, the same ship "
     "asks for orders again. Fix: the turn ends.",
     "1.31: Mit Schiffsinitiative ändert die Taste T beim letzten Schiff, das noch handeln kann, nichts, dasselbe "
     "Schiff wartet wieder auf Befehle. Behoben: Der Zug endet."},
    {"fix.combat.lost_colony_retreat", F, false, true, "Ships leave a colony that is gone",
     "Schiffe verlassen eine zerstörte Kolonie",
     "1.31: when a battle, or the bombs after it, destroy the last colony of a side at a star, its ships that got "
     "away stay there all the same and may attack again in the same turn. Fix: they withdraw to another star. During a "
     "disturbance of hyperspace they "
     "are lost, as after every lost battle.",
     "1.31: Zerstört ein Kampf oder das Bombardement danach die letzte Kolonie einer Seite bei einem Stern, bleiben "
     "ihre entkommenen Schiffe trotzdem dort und können im selben Spielzug noch einmal angreifen. Behoben: Sie ziehen "
     "sich zu einem anderen "
     "Stern zurück. Während einer Störung des Hyperraums gehen sie verloren, wie nach jedem verlorenen Kampf."},
    {"fix.combat.minefield_winner", F, false, true, "Whoever survives a minefield can win",
     "Wer nach dem Minenfeld übrig ist, siegt",
     "1.31, computed battles: attackers who lose a ship to a minefield and then destroy every defender still lose "
     "the battle and must withdraw. Fix: they win. Colonies with a minefield fall more easily.",
     "1.31, berechnete Kämpfe: Angreifer, die ein Schiff an ein Minenfeld verlieren und dann alle Verteidiger "
     "zerstören, verlieren trotzdem und müssen abziehen. Behoben: Sie siegen. Kolonien mit Minenfeld fallen leichter."},
    {"fix.combat.missile_field_share", F, false, true, "The missile field stops half",
     "Das Raketenfeld hält die Hälfte auf",
     "1.31: the field that destroys half of all missiles stops only a third of a large salvo. Fix: it asks "
     "every missile once, half of them are destroyed. Changes battles.",
     "1.31: Das Feld, das die Hälfte aller Raketen zerstören soll, hält von einer großen Salve nur ein Drittel auf. "
     "Behoben: Es prüft jede Rakete einmal, die Hälfte wird zerstört. Ändert Kämpfe."},
    {"fix.combat.modes_hold_fire", F, false, true, "No shot with SCAN or BOARD", "Kein Schuss beim Scannen oder Entern",
     "1.31: with SCAN or BOARD lit, a click on a ship below missiles or fighters fires your weapons at those and "
     "lifts your cloak. Fix: the click means the ship.",
     "1.31: Ist der Knopf zum Scannen oder Entern gedrückt, feuert ein Klick auf ein Schiff unter Raketen oder "
     "Jägern deine Waffen auf diese und hebt deine Tarnung auf. Behoben: Der Klick gilt dem Schiff."},
    {"fix.combat.out_of_range_reads", F, true, true, "Ground battery shots are not lost",
     "Schüsse der Bodenbatterie gehen nicht verloren",
     "1.31: in a computed battle the four shots of the big ground battery are lost when every attacker is already "
     "badly "
     "damaged. Fix: they hit an attacker. Changes such battles.",
     "1.31: In einem berechneten Kampf gehen die vier Schüsse der großen Bodenbatterie verloren, wenn alle "
     "Angreifer schon schwer "
     "beschädigt sind. Behoben: Sie treffen einen Angreifer. Ändert solche Kämpfe."},
    {"fix.combat.planet_range", F, false, true, "Same distance to a planet on all sides",
     "Gleiche Entfernung zum Planeten von allen Seiten",
     "1.31: the distance to a planet is measured to its upper left part. Bombs reach a larger planet from the left and "
     "from above, but not from the right or from below, even from the next square. Fix: it is measured to the planet's "
     "nearest square, for both sides. Changes battles at colonies.",
     "1.31: Die Entfernung zu einem Planeten wird zu seinem oberen linken Teil gemessen. Bomben erreichen einen "
     "größeren Planeten von links und von oben, aber nicht von rechts oder unten, selbst vom Nachbarfeld aus. Behoben: "
     "Gemessen wird zum nächsten Feld des Planeten, für beide Seiten. Ändert Kämpfe an Kolonien."},
    {"fix.combat.point_defence_off", F, false, true, "Point defence can be switched off",
     "Punktabwehr lässt sich abschalten",
     "1.31: a weapon with point defence fires at missiles and fighters even when it is switched off. Fix: the "
     "first click still holds a weapon for one volley, the second one switches it off completely, the third "
     "one on again.",
     "1.31: Eine Waffe mit Punktabwehr feuert auf Raketen und Jäger, auch wenn sie abgeschaltet ist. Behoben: Der "
     "erste Klick setzt eine Waffe weiter für eine Salve aus, der zweite schaltet sie ganz ab, der dritte wieder an."},
    {"fix.combat.raid_last_system", F, false, true, "Raids reach the last system",
     "Überfälle erreichen das letzte System",
     "1.31: a raid never damages the last system that still works on a ship. Fix: it can be hit like every other. "
     "Changes such battles.",
     "1.31: Ein Überfall beschädigt nie das letzte System, das auf einem Schiff noch arbeitet. Behoben: Es kann "
     "getroffen werden wie jedes andere. Ändert solche Kämpfe."},
    {"fix.combat.repaired_parts_work", F, false, true, "Repaired parts work again", "Reparierte Teile arbeiten wieder",
     "1.31: repairs in a battle do not bring back lost weapons, devices or shields, only their hit points; and "
     "the complete repair after a battle forgets lost weapons. Fix: all of them work again. Changes battles.",
     "1.31: Reparaturen im Kampf bringen verlorene Waffen, Geräte und Schilde nicht zurück, nur ihre Trefferpunkte; "
     "und die volle Reparatur nach dem Kampf vergisst verlorene Waffen. Behoben: Alles arbeitet wieder. Ändert "
     "Kämpfe."},
    {"fix.combat.screen_independent_rules", F, false, true, "Combat rules independent of the screen",
     "Kampfregeln unabhängig vom Bildschirm",
     "1.31: with the combat effects off, weapons fire in every direction and beams shoot down no missiles or fighters. "
     "The speed of the animations and moving the view can change a battle, too. Fix: the rules with the effects on and "
     "at normal speed always hold. Ships of the computer and on AUTO always watch for missiles then, also with "
     "your warning off. Changes battle results.",
     "1.31: Sind die Kampfeffekte aus, feuern Waffen in jede Richtung, und Strahlen schießen weder Raketen noch Jäger "
     "ab. Auch das Tempo der Animationen und das Verschieben der Ansicht können einen Kampf ändern. Behoben: Es gelten "
     "immer die Regeln mit Effekten und normalem Tempo. Computergegner und Schiffe auf AUTO achten dann immer auf "
     "Raketen, auch wenn deine Warnung aus ist. Ändert Kampfergebnisse."},
    {"fix.combat.ship_without_shots", F, false, true, "Unarmed ships are not passed over",
     "Unbewaffnete Schiffe werden nicht übergangen",
     "1.31: after its last step a ship without loaded weapons is done at once; with the last ship the whole turn is "
     "over, though it could still retreat, board or destroy itself. Fix: a ship without any usable weapon, or with an "
     "enemy it can board, waits until you say that it is done. Changes no rule.",
     "1.31: Nach seinem letzten Schritt ist ein Schiff ohne geladene Waffen sofort fertig; beim letzten Schiff endet "
     "der ganze Zug, obwohl es sich noch zurückziehen, entern oder selbst zerstören könnte. Behoben: Ein Schiff ganz "
     "ohne brauchbare Waffen oder mit einem Gegner, den es entern kann, wartet, bis du es für fertig erklärst. Ändert "
     "keine Regel."},
    {"fix.combat.ships_on_the_map", F, false, true, "All ships stand on the battlefield",
     "Alle Schiffe stehen auf dem Kampffeld",
     "1.31: with about 77 or more warships at a colony with a large planet, the last ones can stand beyond the edge "
     "of the battlefield: nobody can see or aim at them. Fix: then the ships also use the room above and below the "
     "planet.",
     "1.31: Ab etwa 77 Kriegsschiffen an einer Kolonie mit großem Planeten können die letzten jenseits des Randes "
     "des Kampffelds stehen: Niemand sieht sie oder kann auf sie zielen. Behoben: Dann nutzen die Schiffe auch den "
     "Platz über und unter dem Planeten."},
    {"fix.combat.sphere_reach", F, false, true, "Aim and blast of sphere weapons", "Zielen und Wirkung der Kugelwaffen",
     "1.31: a weapon that strikes all round the ship also hits ships it cannot be aimed at, and the weakest of them "
     "can be fired at a large ship that its blast does not reach. Fix: it can be aimed at exactly the ships its blast "
     "reaches. The blast itself stays as it is. Changes battles.",
     "1.31: Eine Waffe, die rund um das Schiff wirkt, trifft auch Schiffe, auf die sie nicht gerichtet werden kann, "
     "und die schwächste lässt sich auf ein großes Schiff abfeuern, das ihre Wirkung nicht erreicht. Behoben: Sie "
     "lässt sich genau auf die Schiffe richten, die ihre Wirkung erreicht. Die Wirkung selbst bleibt gleich. Ändert "
     "Kämpfe."},
    {"fix.combat.strong_volleys", F, false, true, "Very heavy volleys count in full", "Sehr starke Salven zählen voll",
     "1.31: when a computer player weighs targets, its plan or a retreat, a volley of more than 32,767 damage counts "
     "as "
     "less than none: it does not flee from a ship that would destroy it at once, and AUTO chooses odd targets. Only "
     "the "
     "very largest late ships and fleets get there. Fix: every volley counts in full.",
     "1.31: Wägt ein Computergegner Ziele, Vorgehen oder Rückzug ab, zählt eine Salve über 32.767 Schaden weniger als "
     "gar keine: Er flieht nicht vor einem Schiff, das ihn sofort vernichten würde, und AUTO wählt seltsame Ziele. Nur "
     "die allergrößten späten Schiffe und Flotten kommen dahin. Behoben: Jede Salve zählt voll."},
    {"fix.combat.system_exact_damage", F, false, true, "Devices break at their last point",
     "Geräte gehen beim letzten Punkt kaputt",
     "1.31: when a hit takes exactly the last points of a ship's device, the device goes on working and cannot be hit "
     "any more. Fix: it is destroyed. Changes battles.",
     "1.31: Nimmt ein Treffer einem Gerät genau seine letzten Punkte, arbeitet es weiter und kann nicht mehr getroffen "
     "werden. Behoben: Es ist zerstört. Ändert Kämpfe."},
    {"fix.combat.turn_missile_warning", F, false, true, "Missile warning when turning", "Raketenwarnung beim Drehen",
     "1.31: with the missile warning on, a flight stops before a missile hits, but a turn on the spot does not: "
     "missiles close to the ship hit it without a warning. Fix: the turn stops, too, and the warning comes. Click on "
     "it and turn again to go all the way.",
     "1.31: Ist die Raketenwarnung an, hält ein Flug an, bevor eine Rakete trifft, eine Drehung auf der Stelle aber "
     "nicht: Raketen nahe am Schiff treffen ohne Warnung. Behoben: Auch die Drehung hält an und die Warnung kommt. "
     "Klicke "
     "sie an und drehe noch einmal, dann geht die Drehung zu Ende."},
    {"fix.design.largest_class_simple", F, false, true, "Without tactical battles: the largest ships too",
     "Ohne taktische Kämpfe: auch die größten Schiffe",
     "1.31, without tactical battles: five ship classes get fixed weapons and a fixed price, the largest one gets a "
     "design "
     "meant for tactical battles, with other weapons and a higher price. Fix: all six alike.",
     "1.31, ohne taktische Kämpfe: Fünf Schiffsklassen bekommen feste Waffen und einen festen Preis, die größte einen "
     "Entwurf für taktische Kämpfe mit anderen Waffen und höherem Preis. Behoben: alle sechs gleich."},
    {"fix.design.miniaturization_loop", F, true, true, "No hang while a ship is designed",
     "Kein Hängen beim Entwerfen eines Schiffs",
     "1.31: the game would hang in ship design if the research field that points to itself ever counted as done. No "
     "game does that. Fix: the design goes on.",
     "1.31: Das Spiel würde beim Entwerfen hängen, wenn das Forschungsgebiet, das auf sich selbst verweist, je als "
     "erforscht gälte. Das kommt in keinem Spiel vor. Behoben: Der Entwurf geht weiter."},
    {"fix.design.own_prices", F, false, true, "Computer players design ships at their own prices",
     "Computergegner entwerfen Schiffe zu eigenen Preisen",
     "1.31: when a computer player designs a ship, its weapons cost and need as much room as for the human at the "
     "computer, with several humans for the one who ended the turn last. Fix: as for the computer player itself. "
     "With several humans at one computer your own designs keep your prices, too. Changes its designs.",
     "1.31: Entwirft ein Computergegner ein Schiff, kosten die Waffen so viel und brauchen so viel Platz wie für den "
     "Spieler am Computer, bei mehreren Spielern für den, der den Spielzug zuletzt beendet hat. Behoben: wie für den "
     "Computergegner selbst. Bei mehreren Spielern an einem Computer gelten auch für deine Entwürfe deine eigenen "
     "Preise. Ändert seine Entwürfe."},
    {"fix.design.refit_condition", F, true, true, "Refit as soon as warships can be built",
     "Umrüsten, sobald Kriegsschiffe gebaut werden können",
     "1.31: after an early start you can build warships for some time before you may refit one, because that needs a "
     "second research field that has nothing to do with it. Fix: whoever can build the smallest warship can also "
     "refit.",
     "1.31: Nach einem frühen Start kannst du eine Zeit lang Kriegsschiffe bauen, aber keines umrüsten, weil dafür ein "
     "zweites Forschungsgebiet nötig ist, das nichts damit zu tun hat. Behoben: Wer das kleinste Kriegsschiff bauen "
     "kann, kann auch umrüsten."},
    {"fix.design.refit_value", F, false, true, "Value of a finished refit", "Wert nach dem Umrüsten",
     "1.31: when a refit is finished the cost of the ship is worked out with the technologies of the person at the "
     "computer, also for a ship of somebody else. Only with several people at one computer. Fix: with those of its "
     "owner. The cost decides what scrapping brings and what the next refit costs.",
     "1.31: Ist ein Schiff umgerüstet, werden seine Kosten mit den Technologien dessen berechnet, der am Computer "
     "sitzt, auch wenn es jemand anderem gehört. Nur bei mehreren Spielern an einem Computer. Behoben: mit denen des "
     "Besitzers. Von den Kosten hängt ab, was das Verschrotten bringt und was das nächste Umrüsten kostet.",
     true},
    {"fix.design.research_prices", F, false, true, "New prices of your designs at once",
     "Neue Preise deiner Entwürfe sofort",
     "1.31: your stored designs get a new price only when a technology renews them. Some research makes ships cheaper "
     "without that: a level of a repeatable field, the second feudal government, a few technologies, and a field that "
     "is finished right after a gain. Build list and queue then ask the old price. Fix: the new price counts at once. "
     "Ships already ordered keep theirs; computer players stay as they are.",
     "1.31: Deine gespeicherten Entwürfe bekommen nur dann einen neuen Preis, wenn eine Technologie sie erneuert. "
     "Manche Forschung macht Schiffe ohne das billiger: eine Stufe eines wiederholbaren Gebiets, die zweite "
     "Feudalregierung, einige Technologien und ein Gebiet, das gleich nach einem Zugewinn fertig wird. Bauliste und "
     "Warteschlange verlangen dann den alten Preis. Behoben: Der neue Preis gilt sofort. Schon bestellte Schiffe "
     "behalten ihren; Computergegner bleiben, wie sie sind."},
    {"fix.design.tech_of_player_zero", F, false, true, "Computer players design with their own technologies",
     "Computergegner entwerfen mit eigener Technologie",
     "1.31: in some steps computer players design their ships by the technologies of the first player. Fix: by their "
     "own, or by their rival's where the step is about the rival. Computer players build other ships.",
     "1.31: In einigen Schritten entwerfen Computergegner ihre Schiffe nach den Technologien des ersten Spielers. "
     "Behoben: nach ihren eigenen, oder nach denen des Rivalen, wo es um ihn geht. Computergegner bauen dadurch andere "
     "Schiffe."},
    {"fix.diplomacy.council_memory", F, false, true, "A yes wins votes in the council", "Ein Ja bringt Stimmen im Rat",
     "1.31: a computer player remembers when you say yes to it or give it something. In an exchange of technologies "
     "that helps you, but in the council it makes its vote for you less likely, and a refusal more likely. Probably a "
     "slip; nobody can prove it. Fix: it counts for you in the council, too. Winning by votes gets easier for "
     "whoever is kind to the others.",
     "1.31: Ein Computergegner merkt sich, wenn du ihm Ja sagst oder etwas schenkst. Beim Tausch von Technologien "
     "hilft dir das, im Rat aber stimmt er dann seltener für dich und nach einer Ablehnung eher. Vermutlich ein "
     "Versehen, beweisen lässt es sich nicht. Behoben: Es zählt auch im Rat für dich. Ein Sieg durch Stimmen wird "
     "leichter, wenn du freundlich zu den anderen bist."},
    {"fix.diplomacy.counter_overflow", F, false, true, "Trust and protection stop at their limits",
     "Vertrauen und Schutz enden an ihrer Grenze",
     "1.31: when treaties with some empires add up, their protection jumps to its other end: it is gone, and a truce "
     "never ends. After many broken treaties the others suddenly trust you more than ever. Fix: these numbers stop at "
     "their limits.",
     "1.31: Kommen mit manchen Reichen mehrere Verträge zusammen, springt ihr Schutz ans andere Ende: Er ist weg, und "
     "ein Waffenstillstand endet nie. Nach vielen gebrochenen Verträgen trauen dir die anderen plötzlich mehr als je "
     "zuvor. Behoben: Diese Zahlen bleiben an ihrer Grenze stehen."},
    {"fix.diplomacy.demand_dear_tech", F, false, true, "No valuable technology just for the asking",
     "Wertvolle Technologie nicht auf bloße Forderung",
     "1.31: demand a very valuable technology from a computer player and it may hand it over although it hates you, "
     "because the number for its value is too large and jumps to its other end. A cheaper one means war. Fix: the "
     "number stops at its limit, so it refuses the valuable one, too.",
     "1.31: Forderst du von einem Computergegner eine sehr wertvolle Technologie, gibt er sie dir vielleicht, obwohl "
     "er dich hasst, denn die Zahl für ihren Wert ist zu groß und springt ans andere Ende. Bei einer billigeren ist "
     "Krieg. Behoben: Die Zahl bleibt an ihrer Grenze stehen, und er verweigert auch die wertvolle."},
    {"fix.diplomacy.exchange_demanded_tech", F, false, true, "No exchange for what you already got",
     "Kein Tausch für schon Erhaltenes",
     "1.31: a computer player gives you a technology because you demanded it. In the same audience the list of the "
     "exchange still offers it. If you agree, it takes your technology and you get nothing. Fix: the line is gone.",
     "1.31: Ein Computergegner gibt dir eine Technologie, weil du sie gefordert hast. In derselben Audienz steht sie "
     "noch in der Tauschliste. Stimmst du zu, bekommt er deine Technologie und du nichts. Behoben: Die Zeile ist weg.",
     true},
    {"fix.diplomacy.exchange_is_yes", F, false, true, "An accepted exchange counts as a yes",
     "Ein angenommener Tausch zählt als Ja",
     "1.31: when a computer player asks for a technology and you choose one of its own for it, it remembers a yes "
     "only for the first line of the list. With any other line both technologies change hands, but it remembers a "
     "refusal. Fix: every line is a yes. Your own exchanges with it get cheaper, and in the council it counts like "
     "every other yes.",
     "1.31: Will ein Computergegner eine Technologie und du suchst dir dafür eine von seinen aus, merkt er sich nur "
     "bei der ersten Zeile der Liste ein Ja. Bei jeder anderen wechseln beide Technologien den Besitzer, aber er "
     "merkt sich eine Ablehnung. Behoben: Jede Zeile ist ein Ja. Tauschen mit ihm wird für dich billiger, und im "
     "Rat zählt es wie jedes andere Ja."},
    {"fix.diplomacy.growth_after_350", F, false, true, "Growth is still judged right after 350 turns",
     "Wachstum auch nach 350 Spielzügen richtig",
     "1.31: computer players make demands of a people that grows faster than theirs. After 350 turns they take the "
     "numbers of the buildings for people, later those of the spies. Fix: always the people of the last 40 turns.",
     "1.31: Computergegner stellen einem Volk Forderungen, das schneller wächst als ihres. Nach 350 Spielzügen halten "
     "sie die Zahlen der Gebäude für die der Bewohner, später die der Spione. Behoben: Immer zählen die Bewohner der "
     "letzten 40 Spielzüge."},
    {"fix.diplomacy.human_exchange_list", F, false, true, "Humans may trade every technology",
     "Tausch unter Mitspielern vollständig",
     "1.31: the lists for gifts, demands and exchanges between two humans leave out what a computer player would have "
     "no use "
     "for, for example an older weapon. Fix: between humans every technology the other one can learn is offered.",
     "1.31: In den Listen für Geschenke, Forderungen und Tausch zwischen zwei menschlichen Spielern fehlt, was ein "
     "Computergegner "
     "nicht brauchen könnte, zum Beispiel eine ältere Waffe. Behoben: Zwischen ihnen steht jede Technologie da, die "
     "der andere lernen kann."},
    {"fix.diplomacy.joint_war_price", F, false, true, "Price for a joint war", "Preis für einen gemeinsamen Krieg",
     "1.31: when exactly eight empires play and a computer player wants you in a war, the price it names comes "
     "from a number that has nothing to do with it. Fix: it depends on how strong it is against that enemy.",
     "1.31: Spielen genau acht Reiche und ein Computergegner will dich für einen Krieg gewinnen, kommt der "
     "Preis, den er nennt, aus einer Zahl, die nichts damit zu tun hat. Behoben: Er richtet sich danach, wie "
     "stark er gegen diesen Feind ist."},
    {"fix.diplomacy.only_own_goods", F, false, true, "Demands only for what you have", "Nur fordern, was da ist",
     "1.31: with several people at one computer a computer player can demand of you what only another one has, and "
     "gets it. If you agree to pay more than you have left, it still gets all of it. Fix: everybody is asked for what "
     "they have, and only that changes hands. Nobody is given what they have or cannot have. No tribute is "
     "demanded that you pay already, and none by an empire that pays you.",
     "1.31: Bei mehreren Spielern an einem Computer kann ein Computergegner von dir fordern, was nur ein anderer hat, "
     "und bekommt es. Sagst du mehr zu, als dir geblieben ist, erhält er trotzdem alles. Behoben: Von jedem wird nur "
     "gefordert, was er hat, und nur das wechselt den Besitzer. Niemand bekommt, was er schon hat oder nicht haben "
     "kann. Niemand fordert einen Tribut, den du schon zahlst, und kein Reich fordert einen, das dir selbst zahlt."},
    {"fix.diplomacy.outdated_requests", F, false, true, "Requests that are out of date are dropped",
     "Überholte Anfragen entfallen",
     "1.31: help an ally in a war and then accept the pact that same enemy offered in the same turn: the new war is "
     "over at once. Trade can even be agreed on in the middle of a war. Fix: a request that no longer fits is dropped, "
     "and nobody minds.",
     "1.31: Hilf einem Verbündeten in einem Krieg und nimm dann den Pakt an, den genau dieser Feind im selben Spielzug "
     "angeboten hat: Der neue Krieg ist sofort vorbei. Selbst Handel lässt sich mitten im Krieg vereinbaren. Behoben: "
     "Eine Anfrage, die nicht mehr passt, entfällt, und niemand nimmt es übel."},
    {"fix.diplomacy.person_after_computer", F, false, true, "Treaties count whoever is listed first",
     "Verträge zählen in jeder Reihenfolge",
     "1.31: when the computer plays on for somebody who left, treaties with that empire do not improve its mood if it "
     "stands before you in the list of empires. It can also end your alliance without a word when it is allied with "
     "your enemy, too. Fix: the order does not matter, and the alliance no longer ends without a word.",
     "1.31: Spielt der Computer für jemanden weiter, der gegangen ist, verbessern Verträge mit diesem Reich seine "
     "Stimmung nicht, wenn es in der Liste der Reiche vor dir steht. Auch kann es dein Bündnis wortlos beenden, wenn "
     "es zugleich mit deinem Feind verbündet ist. Behoben: Die Reihenfolge ist gleichgültig, und das Bündnis endet "
     "nicht mehr wortlos."},
    {"fix.diplomacy.promised_war", F, false, true, "A promise of war stands", "Ein Kriegsversprechen gilt",
     "1.31: an empire agrees to declare war on its ally. If it then agrees to end that alliance in the same turn, "
     "it only ends the alliance. Fix: it declares war as promised. That also ends the alliance.",
     "1.31: Ein Reich sagt zu, seinem Verbündeten den Krieg zu erklären. Sagt es im selben Spielzug auch noch zu, "
     "das Bündnis zu lösen, löst es nur das Bündnis. Behoben: Es erklärt wie versprochen Krieg. Damit endet auch "
     "das Bündnis."},
    {"fix.diplomacy.relation_overflow", F, false, true, "Relations stop at their limits",
     "Beziehungen enden an ihrer Grenze",
     "1.31: attack a friendly empire without a declaration of war and destroy many of its ships, and it still stays "
     "friendly, because the number jumps to its other end. After several wars the lasting mood of the two jumps to "
     "friendship the same way. Fix: they stop at their limits, and the victim gets angry.",
     "1.31: Greifst du ein befreundetes Reich ohne Kriegserklärung an und zerstörst viele Schiffe, bleibt es trotzdem "
     "freundlich, denn die Zahl springt ans andere Ende. Nach mehreren Kriegen springt auch die dauerhafte Stimmung "
     "der beiden so zur Freundschaft. Behoben: Sie bleiben an ihrer Grenze stehen, und das Opfer wird wütend."},
    {"fix.diplomacy.right_names", F, false, true, "Ambassadors name the right empire and system",
     "Botschafter nennen das richtige Reich und System",
     "1.31: an empire that joins its ally's war against you may say that it goes to war with somebody else. One that "
     "wants your ships out of a system often names the first system of the map. Fix: the first names you, the second "
     "the system you quarrelled about.",
     "1.31: Ein Reich, das seinem Verbündeten im Krieg gegen dich beisteht, erklärt mitunter, es ziehe gegen jemand "
     "anderen in den Krieg. Eines, das deine Schiffe aus einem System haben will, nennt oft das erste System der "
     "Karte. Behoben: Das eine nennt dich, das andere das System, um das es Streit gab."},
    {"fix.diplomacy.spy_truce_pair", F, true, true, "A promise not to spy goes to the one who asked",
     "Spionageverzicht gilt für den, der fragt",
     "1.31: when a computer player accepts to stop spying, it spares the first player, whoever asked. Fix: it spares "
     "the one who asked. With one human nothing changes.",
     "1.31: Wenn ein Computergegner zustimmt, nicht mehr zu spionieren, verschont er den ersten Spieler, egal wer "
     "gefragt hat. Behoben: Er verschont den, der gefragt hat. Mit nur einem menschlichen Spieler ändert sich nichts."},
    {"fix.diplomacy.surrender_technologies", F, false, true, "All technologies of a surrendered empire",
     "Alle Technologien eines kapitulierenden Reichs",
     "1.31: when an empire surrenders to another one, only 82 of its more than 200 technologies are looked at and "
     "handed over. Fix: all that the new master may have. Mostly a computer player becomes stronger.",
     "1.31: Ergibt sich ein Reich einem anderen, werden nur 82 seiner über 200 Technologien angesehen und übergeben. "
     "Behoben: alle, die der neue Herr haben darf. Meist wird dadurch ein Computergegner stärker."},
    {"fix.diplomacy.treaty_end_penalty", F, false, true, "Breaking agreements costs reputation",
     "Vertragsbruch kostet Ansehen",
     "1.31: the penalty for breaking an alliance has the wrong sign and counts for the wrong side, so it pays off; the "
     "one for ending trade, research or a tribute counts for the wrong side, too. Fix: whoever really ends an "
     "agreement is trusted less by the empire that was left and by the others, for the rest of the game. Nothing "
     "counts against whoever was left.",
     "1.31: Die Strafe für den Bruch eines Bündnisses hat das falsche Vorzeichen und trifft die falsche Seite, er "
     "lohnt "
     "sich also; die für das Ende von Handel, Forschung oder Tribut trifft auch die falsche Seite. Behoben: Wer eine "
     "Abmachung wirklich beendet, dem trauen das verlassene Reich und die anderen weniger, bis zum Ende des Spiels. "
     "Gegen den Verlassenen zählt nichts."},
    {"fix.economy.food_from_production", F, false, true, "No production below zero for food",
     "Keine Produktion unter null für Nahrung",
     "1.31: the building that makes missing food from production counts only a part of what it has spent, so the "
     "production of a colony with few workers falls below zero. Fix: it stops when the production is used up. Less "
     "food in such colonies.",
     "1.31: Das Gebäude, das fehlende Nahrung aus Produktion macht, zählt nur einen Teil dessen, was es ausgegeben "
     "hat; die Produktion einer Kolonie mit wenigen Arbeitern fällt daher unter null. Behoben: Es hört auf, wenn die "
     "Produktion verbraucht ist. Weniger Nahrung in solchen Kolonien."},
    {"fix.economy.job_memory", F, false, true, "Colonies use new values at once",
     "Kolonien rechnen sofort mit neuen Werten",
     "1.31: when something changes in a colony (a building is sold for lack of money, an event changes its minerals), "
     "it sometimes produces once more with the old values. Fix: with the new ones at once.",
     "1.31: Ändert sich in einer Kolonie etwas (ein Gebäude wird aus Geldnot verkauft, ein Ereignis ändert die "
     "Mineralien), erzeugt sie manchmal noch einmal mit den alten Werten. Behoben: sofort mit den neuen."},
    {"fix.economy.scrap_count", F, false, true, "No ship too many scrapped for a debt",
     "Kein Schiff zu viel wegen Schulden verschrottet",
     "1.31: when the money runs out ships are scrapped until it is enough, but the upkeep of the last one still "
     "counts, so now and then one ship more than needed goes. Fix: only as many as needed. Also for the computer "
     "players.",
     "1.31: Geht das Geld aus, werden Schiffe verschrottet, bis es reicht, aber der Unterhalt des letzten zählt noch "
     "mit; ab und zu geht daher ein Schiff mehr als nötig. Behoben: nur so viele wie nötig. Auch bei den "
     "Computergegnern."},
    {"fix.events.arrival_without_zoom", F, false, true, "The map view decides no arrivals",
     "Der Kartenausschnitt entscheidet keine Ankunft",
     "1.31: where wandering monsters and invaders appear, when they arrive and all luck after that depend on how far "
     "you have zoomed the map. Fix: always as on the map of the whole galaxy.",
     "1.31: Wo wandernde Monster und Invasoren auftauchen, wann sie ankommen und alles Glück danach hängen davon "
     "ab, wie weit du in die Karte hineingezoomt hast. Behoben: immer wie auf der Karte der ganzen Galaxie."},
    {"fix.events.diplomatic_events", F, false, true, "Diplomatic events change relations",
     "Diplomatische Ereignisse ändern Beziehungen",
     "1.31: the diplomatic incident and the marriage are always about you and a computer player, and the relation "
     "never changes. Fix: any two empires that know each other, and their relation changes as the news says. An "
     "incident can bring a war. Two people at one computer are never named together.",
     "1.31: Der diplomatische Zwischenfall und die Hochzeit treffen immer dich und einen Computergegner, und die "
     "Beziehung ändert sich nie. Behoben: zwei beliebige Reiche, die sich kennen, und ihre Beziehung ändert sich, wie "
     "die Nachricht es sagt. Ein Zwischenfall kann zum Krieg führen. Zwei Personen an einem Computer trifft es nie "
     "gemeinsam."},
    {"fix.events.finished_stays_finished", F, true, true, "What is over stays over", "Was vorbei ist, bleibt vorbei",
     "1.31: in 5 % of the cases a comet that was destroyed, or a plague that was healed, goes on for one more turn, "
     "and a comet that has hit can hit again. Fix: such an event ends when it is over.",
     "1.31: In 5 % der Fälle geht ein zerstörter Komet oder eine geheilte Seuche einen Spielzug weiter, und ein Komet, "
     "der eingeschlagen ist, kann noch einmal einschlagen. Behoben: Ein solches Ereignis endet, wenn es vorbei ist."},
    {"fix.events.flux_test", F, false, true, "Comets really come", "Kometen kommen wirklich",
     "1.31: comets come only while hyperspace is disturbed, so hardly ever, and early monsters too. Fix: the other "
     "way round. Nothing travels during a disturbance, and at any other time comets come from turn 200 on.",
     "1.31: Kometen kommen nur, während der Hyperraum gestört ist, also fast nie, und frühe Monster auch. Behoben: "
     "umgekehrt. Während der Störung reist nichts, und sonst kommen Kometen ab Spielzug 200."},
    {"fix.events.large_empires", F, false, true, "Large empires are not spared", "Große Reiche werden nicht verschont",
     "1.31: disasters and the invaders are to hit large empires most. But an empire with 256 more people than the "
     "smallest one is never drawn, and with somewhat more it is drawn far too seldom. Good events pass the smallest "
     "empire by in the same way. Fix: the larger the lead, the greater the chance.",
     "1.31: Unglücke und Invasoren sollen vor allem große Reiche treffen. Doch ein Reich mit 256 Einwohnern mehr als "
     "das "
     "kleinste wird nie ausgelost, eines mit etwas mehr viel zu selten. Gute Ereignisse gehen genauso am kleinsten "
     "Reich "
     "vorbei. Behoben: Je größer der Vorsprung, desto größer die Chance."},
    {"fix.events.monster_end_told", F, false, true, "News of the hydra's end", "Meldung vom Ende der Hydra",
     "1.31: five kinds of monsters can roam the galaxy. The news tells when the hydra comes and when it attacks, but "
     "by a slip never that it was destroyed or has left, although the texts are there. Fix: the news tells it.",
     "1.31: Fünf Arten von Monstern können durch die Galaxie ziehen. Die Nachrichten melden, wenn die Hydra kommt und "
     "wenn sie angreift, aber durch ein Versehen nie, dass sie vernichtet wurde oder fort ist, obwohl die Texte da "
     "sind. Behoben: Die Nachrichten melden es.",
     true},
    {"fix.events.monster_leaves_once", F, false, true, "Monsters stay and wander on",
     "Monster bleiben und ziehen weiter",
     "1.31: a wandering monster rolls whether it leaves once after the battles and again for every empire, so it "
     "nearly always vanishes in the turn it arrives. Fix: one roll a turn; if it stays it flies on to the next star. "
     "One kind of monster still always leaves, and another never does. Monsters become much more dangerous. Not "
     "recommended for now in either mode: nobody has tried how dangerous.",
     "1.31: Ein wanderndes Monster würfelt nach den Kämpfen, ob es abzieht, und dann für jedes Reich noch einmal, und "
     "so verschwindet es fast immer im Spielzug seiner Ankunft. Behoben: ein Wurf je Spielzug; bleibt es, fliegt es "
     "zum nächsten Stern weiter. Eine Art Monster zieht weiter immer ab, eine andere nie. Monster werden viel "
     "gefährlicher. Vorerst in keinem Modus empfohlen: Wie gefährlich, "
     "hat noch niemand ausprobiert."},
    {"fix.events.monster_news", F, true, true, "Every deed of a monster is told",
     "Jede Tat eines Monsters wird gemeldet",
     "1.31: attacks and defeats of wandering monsters are often missing in the news, some name no empire, and nothing "
     "is told of a monster that dies together with the last defender. One that is still there after the 50 rounds of a "
     "battle is called beaten. Fix: each attack with the name of the empire, each defeat and departure, and only a "
     "real defeat. One that no empire destroyed is told as gone. The end of the hydra has a switch of its own.",
     "1.31: Angriffe und Niederlagen wandernder Monster fehlen oft in den Nachrichten, manche nennen kein Reich, und "
     "stirbt ein Monster zusammen mit dem letzten Verteidiger, erfährst du es nicht. Eines, das nach den 50 Runden "
     "eines Kampfes noch da ist, gilt als besiegt. Behoben: jeder Angriff mit dem Namen des Reiches, jede Niederlage "
     "und "
     "jeder Abzug, und nur echte Niederlagen. Eines, das kein Reich zerstört hat, wird als verschwunden gemeldet. Für "
     "das "
     "Ende der Hydra gibt es einen eigenen Schalter."},
    {"fix.events.new_owner", F, false, true, "News names a colony's new owner", "Meldungen nennen den neuen Besitzer",
     "1.31: when a colony with a plague, a comet or a population boom is conquered, the news about it goes on naming "
     "the empire that lost it. That empire also draws no other disaster as long. Fix: the event belongs to whoever "
     "owns the colony now, in the news and when the next disaster is drawn.",
     "1.31: Wird eine Kolonie mit einer Seuche, einem Kometen oder einem Bevölkerungsboom erobert, nennen die "
     "Nachrichten darüber weiter das Reich, das sie verloren hat. Dieses Reich trifft so lange auch kein anderes "
     "Unglück. Behoben: Das Ereignis gehört dem, der die Kolonie jetzt besitzt, in den Nachrichten und beim nächsten "
     "Unglück."},
    {"fix.events.no_research_field", F, false, true, "No research event without research",
     "Kein Forschungsereignis ohne Forschung",
     "1.31: a random event can finish or damage your research although you have not chosen a field yet. The news then "
     "names no real field, and points saved up are lost. Fix: these two events only come to somebody who has a field.",
     "1.31: Ein Zufallsereignis kann deine Forschung abschließen oder beschädigen, obwohl du noch kein Gebiet gewählt "
     "hast. Die Nachrichten nennen dann kein richtiges Gebiet, und gesammelte Punkte sind verloren. Behoben: Diese "
     "beiden Ereignisse treffen nur, wer ein Gebiet erforscht."},
    {"fix.events.pirate_loot", F, true, true, "Pirates never bring money", "Piraten bringen kein Geld",
     "1.31: with more than about 65,000 BC the loot of a pirate raid is worked out wrong, and you can even gain money "
     "by it. Fix: always 30 to 50 % of the money, as with less.",
     "1.31: Hast du mehr als etwa 65.000 BC, rechnet das Spiel die Beute eines Piratenüberfalls falsch, und du kannst "
     "dabei sogar Geld gewinnen. Behoben: immer 30 bis 50 % des Geldes, wie bei weniger."},
    {"fix.events.supernova_no_research", F, false, true, "A star does not save itself",
     "Ein Stern rettet sich nicht selbst",
     "1.31: the work to save an exploding star is counted from the research done there. Without any it is 0, and the "
     "danger is over in the next turn. Fix: at least 5 research points for each turn left.",
     "1.31: Die Arbeit zur Rettung eines explodierenden Sterns wird aus der dortigen Forschung berechnet. Ohne "
     "Forschung ist sie 0, und die Gefahr ist im nächsten Spielzug vorbei. Behoben: mindestens 5 Forschungspunkte für "
     "jeden Spielzug, der bleibt."},
    {"fix.events.waste_for_all", F, false, true, "Monsters lay every world waste", "Monster verwüsten jede Welt",
     "1.31: one kind of monster turns the planet of a colony that survives its attack into a dead rock, but only "
     "yours, never that of a computer player. Fix: all alike.",
     "1.31: Eine Art von Monstern macht aus dem Planeten einer Kolonie, die ihren Angriff überlebt, einen toten "
     "Felsen, aber nur aus deinem, nie aus dem eines Computergegners. Behoben: alle gleich."},
    {"fix.fleets.captured_not_relocated", F, false, true, "Captured ships stay where they are",
     "Gekaperte Schiffe bleiben, wo sie sind",
     "1.31: a ship you capture or take over in the turn it was built counts as your new ship. If you have set a "
     "destination for new ships at that star, it leaves by itself, damaged and alone. Fix: it waits for your order.",
     "1.31: Ein Schiff, das du im Spielzug seiner Fertigstellung kaperst oder übernimmst, gilt als dein neues Schiff. "
     "Hast du bei diesem Stern ein Ziel für neue Schiffe gesetzt, fliegt es von selbst ab, beschädigt und allein. "
     "Behoben: Es wartet auf deinen Befehl."},
    {"fix.fleets.chain_bounds", F, true, true, "No crash of the list of fleets", "Kein Absturz der Flottenliste",
     "1.31: the screen with the list of fleets can crash. This cannot happen in OpenMOO2, so the switch changes "
     "nothing.",
     "1.31: Der Bildschirm mit der Flottenliste kann abstürzen. In OpenMOO2 kann das nicht geschehen, der Schalter "
     "ändert nichts."},
    {"fix.fleets.consumed_ship_revive", F, true, true, "Used colony ship cannot fly on",
     "Verbrauchtes Kolonieschiff fliegt nicht weiter",
     "1.31: a colony or outpost ship that has founded a colony can fly on, ready for the next one. This cannot happen "
     "in OpenMOO2, so the switch changes nothing.",
     "1.31: Ein Kolonie- oder Außenpostenschiff, das eine Kolonie gegründet hat, kann weiterfliegen, bereit für die "
     "nächste. In OpenMOO2 kann das nicht geschehen, der Schalter ändert nichts."},
    {"fix.fleets.settlers_together", F, true, true, "Colony and outpost ships do not block each other",
     "Kolonie- und Außenpostenschiffe blockieren sich nicht",
     "1.31: when a colony ship and an outpost ship wait at the same star, only one of them decides whether you may "
     "settle there, so the other one may not land although it has a place. After the first has settled the second has "
     "forgotten which planet you sent it to. Fix: each one lands where it can and still knows its planet.",
     "1.31: Warten ein Kolonieschiff und ein Außenpostenschiff am selben Stern, entscheidet nur eines davon, ob du "
     "dort siedeln darfst; das andere darf nicht landen, obwohl es einen Platz hat. Hat das erste gesiedelt, weiß das "
     "zweite nicht mehr, zu welchem Planeten du es geschickt hast. Behoben: Jedes landet, wo es kann, und kennt seinen "
     "Planeten noch."},
    {"fix.fleets.turns_after_lost_colony", F, false, true, "Right number of turns after a colony is destroyed",
     "Spielzüge stimmen nach der Zerstörung einer Kolonie",
     "1.31: a building of a colony can slow the ships of others near its star. When the colony is destroyed, fleets on "
     "their way there fly at full speed again but still show the old, higher number of turns. Fix: the turns are "
     "counted again at once.",
     "1.31: Ein Gebäude einer Kolonie kann fremde Schiffe nahe bei ihrem Stern bremsen. Wird die Kolonie zerstört, "
     "fliegen Flotten auf dem Weg dorthin wieder mit voller Geschwindigkeit, zeigen aber weiter die alte, höhere Zahl "
     "der Spielzüge. Behoben: Die Spielzüge werden sofort neu gezählt."},
    {"fix.galaxy.generator_quirks", F, false, true, "Faults of the galaxy generator", "Fehler des Galaxiegenerators",
     "1.31: the world that should feed one home can lie near another, full galaxies lose the wrong planet, and "
     "monsters stand closer together on larger maps. Fix: all three are right. There are as many monsters as before, "
     "but as far apart as the map allows; a wide galaxy or one with more stars has more of them. New galaxies become "
     "different.",
     "1.31: Die Welt, die eine Heimat ernähren soll, kann bei einer anderen liegen, volle Galaxien verlieren den "
     "falschen Planeten, und auf größeren Karten stehen Monster dichter. Behoben: Alle drei stimmen. Es gibt so viele "
     "Monster wie sonst, aber so weit auseinander, wie die Karte es zulässt; eine breite Galaxie oder eine mit mehr "
     "Sternen hat mehr davon. Neue Galaxien werden anders."},
    {"fix.galaxy.home_planet_minimum", F, false, true, "Guaranteed planets in home systems",
     "Garantierte Planeten in Heimatsystemen",
     "1.31: the game tries at most three times to add a planet to a home system, so there can be fewer than two. Fix: "
     "it goes on until there are two. Only such galaxies change.",
     "1.31: Das Spiel versucht höchstens dreimal, einem Heimatsystem einen Planeten zu geben, daher können es weniger "
     "als zwei sein. Behoben: Es versucht es weiter, bis es zwei sind. Nur solche Galaxien ändern sich."},
    {"fix.galaxy.lone_wormhole", F, false, true, "No wormhole without a partner", "Kein Wurmloch ohne Gegenstück",
     "1.31: a wormhole that finds no partner star leads one way to the guarded star of the galaxy. This is rare and "
     "happens mostly on small maps. Fix: there is no wormhole at that star. Everything else in the galaxy stays the "
     "same. Counts for new games.",
     "1.31: Ein Wurmloch, das keinen Partnerstern findet, führt in einer Richtung zum bewachten Stern der Galaxie. Das "
     "ist selten und kommt vor allem auf kleinen Karten vor. Behoben: An diesem Stern gibt es kein Wurmloch. Alles "
     "andere in der Galaxie bleibt gleich. Gilt für neue Spiele."},
    {"fix.galaxy.nebula_kind_repeat", F, false, true, "Every nebula looks different", "Jeder Nebel sieht anders aus",
     "1.31: two nebulae of a galaxy can look the same. Fix: each one has its own picture. Such galaxies change.",
     "1.31: Zwei Nebel einer Galaxie können gleich aussehen. Behoben: Jeder hat sein eigenes Bild. Solche Galaxien "
     "ändern sich."},
    {"fix.galaxy.nebula_mark", F, false, true, "Nebulae where you see them", "Nebel dort, wo man sie sieht",
     "1.31: the game looks for a nebula a little to the left of a star or a ship. Stars beside the cloud count as "
     "inside, others in the middle of it do not. Fix: a star is inside when at least half of the space around it is "
     "cloud on the map, and ships are slowed down where the cloud is. It decides where shields fail. Stars get their "
     "marks in new games.",
     "1.31: Das Spiel sucht einen Nebel ein Stück links von einem Stern oder Schiff. Sterne neben der Wolke zählen als "
     "innerhalb, andere mitten darin nicht. Behoben: Ein Stern liegt im Nebel, wenn um ihn herum mindestens die Hälfte "
     "der Karte Wolke ist, und Schiffe werden dort gebremst, wo die Wolke ist. Davon hängt ab, wo Schilde ausfallen. "
     "Die Sterne erhalten ihre Angabe in neuen Spielen."},
    {"fix.galaxy.neighbour_promise", F, false, true, "A planet to settle near every home",
     "Ein besiedelbarer Planet nahe jeder Heimat",
     "1.31: every home world is meant to have a star with a planet nearby, but later steps can put a guard there or "
     "move the star away. Fix: at least one such star is without a guard and can be reached directly. Galaxies in "
     "which "
     "that is so already do not change. Counts for new games.",
     "1.31: Jede Heimatwelt soll in der Nähe einen Stern mit einem Planeten haben, aber spätere Schritte können dort "
     "einen Wächter hinstellen oder den Stern wegrücken. Behoben: Mindestens ein solcher Stern ist unbewacht und "
     "direkt erreichbar. Galaxien, in denen das schon so ist, ändern sich nicht. Gilt für neue Spiele."},
    {"fix.invaders.bomb_arc", F, false, true, "Bombs of the invaders in every direction",
     "Bomben der Invasoren in alle Richtungen",
     "1.31: the two largest ships that the invaders send can drop their bombs only straight ahead, their smaller ships "
     "in every direction. Fix: all of them in every direction. It applies to ships built from then on. Changes such "
     "battles.",
     "1.31: Die zwei größten Schiffe, die die Invasoren schicken, können ihre Bomben nur nach vorn abwerfen, ihre "
     "kleineren in alle Richtungen. Behoben: Alle in alle Richtungen. Gilt für Schiffe, die ab dann gebaut werden. "
     "Ändert solche Kämpfe."},
    {"fix.invaders.counts_less", F, false, true, "Invaders spare those who count less",
     "Invasoren: Wer weniger zählt, kommt seltener dran",
     "1.31: when the invaders choose a victim, your people count only a tenth or a fifth on the two easiest levels, "
     "a lucky empire's a third on all. But whoever then counts less than the smallest empire is chosen more often. "
     "Fix: it is spared while another counts more, computer players too. That makes long games on the two easiest "
     "levels easier for you: in test games, after 300 turns you had 20 % more people, the computer players 7 % fewer.",
     "1.31: Wählen die Invasoren ein Opfer, zählen deine Einwohner auf den zwei leichtesten Stufen nur ein Zehntel "
     "oder ein Fünftel, die eines Reichs mit Glück immer ein Drittel. Wer dann weniger zählt als das kleinste Reich, "
     "wird öfter gewählt. Behoben: Es wird verschont, solange ein anderes mehr zählt, auch Computergegner. So werden "
     "lange Partien auf den zwei leichtesten Stufen leichter: In Testspielen hattest du nach 300 Spielzügen 20 % "
     "mehr Einwohner, die Computer 7 % weniger."},
    {"fix.invaders.home_fighters", F, false, true, "Fighters at the invaders' home",
     "Jäger in der Heimat der Invasoren",
     "1.31: the invaders' medium ships carry fighters when they attack, but none when they defend their home. Fix: "
     "they "
     "carry the same fighters there, besides their bombs. The last battle gets harder: in our close test battles the "
     "attacker won 39 of 100 instead of 46. Computed battles have no fighters. Not recommended for now.",
     "1.31: Die mittleren Schiffe der Invasoren tragen beim Angriff Jäger, bei der Verteidigung ihrer Heimat aber "
     "keine. Behoben: Sie tragen dort dieselben Jäger, zusätzlich zu ihren Bomben. Der letzte Kampf wird schwerer: In "
     "unseren knappen Testkämpfen gewann der Angreifer 39 von 100 statt 46. Berechnete Kämpfe kennen keine Jäger. "
     "Vorerst nicht empfohlen."},
    {"fix.invaders.tables_in_save", F, false, true, "Invaders stay as strong after loading",
     "Invasoren bleiben nach dem Laden gleich stark",
     "1.31: after loading, the invaders pay full prices again and rebuild small ships they had given up. A new game in "
     "the same session starts with their lowered prices. Fix: their prices and limits are saved with the game, and a "
     "new game starts afresh.",
     "1.31: Nach dem Laden zahlen die Invasoren wieder volle Preise und bauen kleine Schiffe nach, die sie schon "
     "aufgegeben hatten. Ein neues Spiel ohne Neustart des Programms beginnt mit ihren gesenkten Preisen. Behoben: "
     "Ihre Preise und Grenzen werden mit dem Spiel gespeichert, und ein neues Spiel beginnt von vorn."},
    {"fix.invaders.waves_go_on", F, false, true, "Invaders never stop attacking", "Invasoren hören nie auf anzugreifen",
     "1.31: the invaders attack only while their fleet is worth a quarter of all they own, points not spent included. "
     "In very long games the fleet has its largest size, the points pile up, and no attack comes for some thousand "
     "turns: from about turn 500 to 1,050 on, earlier on the harder levels. Fix: points for which nothing is left to "
     "buy do not count. Games beyond that turn get harder.",
     "1.31: Die Invasoren greifen nur an, solange ihre Flotte ein Viertel ihres ganzen Besitzes wert ist, nicht "
     "ausgegebene Punkte mitgezählt. In sehr langen Spielen hat die Flotte ihre volle Größe, die Punkte häufen sich, "
     "und einige tausend Spielzüge lang kommt kein Angriff: etwa ab Spielzug 500 bis 1.050, auf schwereren Stufen "
     "früher. Behoben: Punkte, für die es nichts mehr zu kaufen gibt, zählen nicht. Spiele über diesen Spielzug hinaus "
     "werden schwerer."},
    {"fix.leaders.captured_on_the_way", F, true, true, "No leader for a captured ship",
     "Kein Anführer für ein gekapertes Schiff",
     "1.31: a leader still on the way to a ship that the enemy captures travels on, arrives there and serves the "
     "enemy, while you pay. Fix: such a leader comes back, as when the ship is destroyed.",
     "1.31: Ein Anführer, der noch auf dem Weg zu einem Schiff ist, das der Feind kapert, reist weiter, kommt dort an "
     "und dient dem Feind, während du zahlst. Behoben: Er kommt zurück, wie bei der Zerstörung des Schiffs."},
    {"fix.leaders.discovery_first", F, true, true, "A hero found joins before an offer",
     "Ein gefundener Held kommt vor einem Angebot",
     "1.31: the offer of a leader is shown before the discovery at a star. Hired or only put off, he can take the "
     "last place, and the hero found there is lost. Fix: for people the discovery comes first.",
     "1.31: Das Angebot eines Anführers kommt vor der Entdeckung an einem Stern. Angeheuert oder nur vertagt kann er "
     "den letzten Platz nehmen, und der dort gefundene Held ist verloren. Behoben: Bei Personen kommt die Entdeckung "
     "zuerst."},
    {"fix.leaders.gone_stays_gone", F, false, true, "A leader who has left can be hired again",
     "Wer gegangen ist, lässt sich wieder anheuern",
     "1.31: when a ship is lost, its leader comes back into service without a look at whether he still serves anybody. "
     "One who had left before then serves nobody and never offers himself again. Fix: he stays among the free leaders, "
     "and his old ship forgets him.",
     "1.31: Geht ein Schiff verloren, kommt sein Anführer in den Dienst zurück, ohne dass jemand prüft, ob er noch "
     "jemandem dient. Wer vorher schon gegangen war, dient dann niemandem und bietet sich nie wieder an. Behoben: Er "
     "bleibt bei den freien Anführern, und sein altes Schiff vergisst ihn."},
    {"fix.leaders.mind_reader_guard", F, false, true, "Mind readers protect a colony",
     "Gedankenleser schützen eine Kolonie",
     "1.31: a leader who hunts spies keeps a colony from being taken over by mind control, a mind reader does not, "
     "although the message speaks of one. Fix: mind readers protect it, spy hunters do not. Changes which colonies "
     "fall.",
     "1.31: Ein Anführer, der Spione jagt, bewahrt eine Kolonie vor der Übernahme durch Gedankenkontrolle, ein "
     "Gedankenleser nicht, obwohl die Meldung von einem spricht. Behoben: Gedankenleser schützen sie, Spionjäger "
     "nicht. Ändert, welche Kolonien fallen."},
    {"fix.leaders.mind_reader_level", F, false, true, "Mind readers give what the screen says",
     "Gedankenleser geben, was der Bildschirm zeigt",
     "1.31: a mind reader gives the spy defence of one level lower than the leaders screen shows, nothing at all at "
     "the first level. Fix: the number shown. Spy defence rises by 2 or 3.",
     "1.31: Ein Gedankenleser gibt die Spionageabwehr einer Stufe weniger, als der Bildschirm der Anführer zeigt, auf "
     "der ersten Stufe gar nichts. Behoben: die gezeigte Zahl. Die Spionageabwehr steigt um 2 oder 3."},
    {"fix.leaders.navigator_at_once", F, false, true, "A fleet follows its navigator at once",
     "Eine Flotte folgt ihrem Navigator sofort",
     "1.31: a fleet under way keeps the speed it had when it got the order, even when its navigator leaves, "
     "arrives or gets better. Fix: every turn it flies with the navigator it has. Changes arrival times.",
     "1.31: Eine Flotte unterwegs behält das Tempo vom Augenblick des Befehls, auch wenn ihr Navigator geht, ankommt "
     "oder besser wird. Behoben: Sie fliegt in jedem Spielzug mit dem Navigator, den sie hat. Ändert Ankunftszeiten."},
    {"fix.leaders.navigator_text", F, true, true, "A navigator's real speed is shown",
     "Das wahre Tempo eines Navigators",
     "1.31: from the third level on the leaders screen shows more speed for a navigator than the fleet really gets. "
     "Fix: "
     "the number that counts. Display only.",
     "1.31: Ab der dritten Stufe zeigt der Bildschirm der Anführer für einen Navigator mehr Tempo, als seine Flotte "
     "wirklich bekommt. Behoben: die Zahl, die zählt. Nur Anzeige."},
    {"fix.leaders.no_offers_to_fallen", F, false, true, "Beaten empires get no offers of leaders",
     "Keine Angebote an besiegte Reiche",
     "1.31: leaders offer themselves to beaten empires, too, and wait there for up to 30 turns; with a beaten person "
     "they are lost for good. Those on offer die when an empire falls. So leaders become rare. Fix: offers only to "
     "empires in the game; whoever is on offer or was just found is free again.",
     "1.31: Anführer bieten sich auch besiegten Reichen an und warten dort bis zu 30 Spielzüge, bei einem besiegten "
     "Mitspieler für immer. Wer nur angeboten ist, stirbt, wenn ein Reich fällt. So werden Anführer selten. Behoben: "
     "Angebote nur an Reiche im Spiel; wer angeboten oder eben gefunden ist, wird wieder frei."},
    {"fix.leaders.only_serving", F, false, true, "A debt dismisses only leaders in service",
     "Schulden treffen nur Anführer im Dienst",
     "1.31: a debt also dismisses dead leaders, who then come back, and leaders who only wait for an answer. Whoever "
     "gained a level with a computer player reports it when you hire them. Fix: only leaders in service go, and a "
     "new one brings no old news.",
     "1.31: Bei Schulden werden auch tote Anführer entlassen, die dann wiederkommen, und solche, die nur auf "
     "eine Antwort warten. Wer bei einem Computergegner aufgestiegen ist, meldet das nach dem Anheuern bei dir. "
     "Behoben: Nur wer im "
     "Dienst ist, geht, und ein Neuer bringt keine alte Meldung mit."},
    {"fix.leaders.spy_hunter", F, false, true, "Every spy hunter finds spies", "Jeder Spionjäger findet Spione",
     "1.31: only leaders with the better form of the skill against spies ever catch one. Fix: the plain form works "
     "too, with 2 % per level and turn (the better one has 3 %). More spies are lost.",
     "1.31: Nur Anführer mit der besseren Form der Fähigkeit gegen Spione fangen je einen. Behoben: Auch die einfache "
     "Form wirkt, mit 2 % je Stufe und Spielzug (die bessere hat 3 %). Es gehen mehr Spione verloren."},
    {"fix.leaders.traveller_survives", F, false, true, "An officer on his way survives an event",
     "Wer noch unterwegs ist, überlebt ein Ereignis",
     "1.31: when an event destroys a ship, the officer who is still on his way to it dies too, although he was not "
     "on board. In a battle he survives. Fix: he comes back and waits for a new post.",
     "1.31: Zerstört ein Ereignis ein Schiff, stirbt auch der Offizier, der noch auf dem Weg dorthin ist, obwohl er "
     "nicht an Bord war. In einem Kampf überlebt er. Behoben: Er kommt zurück und wartet auf einen neuen Posten."},
    {"fix.newgame.advanced_start_lists", F, false, true, "Fair colonies for an advanced start",
     "Gerechte Kolonien beim fortgeschrittenen Start",
     "1.31: an advanced start can skip good planets near a home, and when one empire finds no further planet the "
     "others may keep a colony more, or lose one. Fix: every empire starts with the same number. Changes advanced "
     "starts.",
     "1.31: Ein fortgeschrittener Start kann gute Planeten nahe der Heimat übergehen, und findet ein Reich keinen "
     "weiteren Planeten, behalten andere eine Kolonie mehr oder verlieren eine. Behoben: Alle Reiche starten mit "
     "gleich vielen. Ändert fortgeschrittene Starts."},
    {"fix.newgame.mutation_choices", F, true, true, "Prices when race picks are chosen again",
     "Preise bei der neuen Wahl der Volkseigenschaften",
     "1.31: when you choose race picks again, a better step of a trait you have can stay closed although your picks "
     "are enough, because the price already paid is read from the wrong line. Fix: the right price counts.",
     "1.31: Wählst du Volkseigenschaften neu, kann die bessere Stufe einer Eigenschaft gesperrt bleiben, obwohl deine "
     "Picks reichen, weil der schon bezahlte Preis in der falschen Zeile gelesen wird. Behoben: Es zählt der richtige "
     "Preis.",
     true},
    {"fix.popup.colony_numbers", F, true, true, "Numbers explained on the colony screen",
     "Erklärte Zahlen auf dem Koloniebildschirm",
     "1.31: the box that explains a colony's research can show too high a total on a planet with a special find, and "
     "small parts lose their zero (0.05 reads .5); a surplus of 129 to 256 food or BC is drawn twice in the colony's "
     "icon rows. Fix: the right total, the right parts and the surplus once. The game itself counts right.",
     "1.31: Das Fenster, das die Forschung einer Kolonie erklärt, kann auf einem Planeten mit besonderem Fund eine zu "
     "hohe Summe zeigen, und kleine Anteile verlieren ihre Null (aus 0,05 wird .5); ein Überschuss von 129 bis 256 "
     "Nahrung oder BC steht in den Symbolzeilen der Kolonie doppelt. Behoben: richtige Summe, richtige Anteile und "
     "der Überschuss einmal. Das Spiel selbst rechnet richtig."},
    {"fix.popup.colony_ship_count", F, true, true, "Colony ship count in the fleet tooltip",
     "Zahl der Kolonieschiffe einer Flotte",
     "1.31: when a fleet has two or more colony ships, its tooltip shows an absurdly high number of them. Fix: the "
     "right number.",
     "1.31: Hat eine Flotte zwei oder mehr Kolonieschiffe, zeigt das Fenster unter der Maus eine unsinnig hohe Zahl. "
     "Behoben: die richtige."},
    {"fix.popup.freighter_box", F, true, true, "Text and keys of the freighter box",
     "Text und Tasten im Frachterfenster",
     "1.31: when every freighter is in use, a click on the freighters shows a notice about something else, and in the "
     "box the plus key takes a freighter away and the minus key adds one. Fix: the right notice, and the keys do what "
     "stands on them.",
     "1.31: Sind alle Frachter im Einsatz, zeigt ein Klick auf die Frachter einen Hinweis über etwas anderes, und im "
     "Frachterfenster nimmt die Plustaste einen Frachter weg und die Minustaste fügt einen hinzu. Behoben: der "
     "richtige Hinweis, und die Tasten tun, was auf ihnen steht."},
    {"fix.research.ai_pick_nothing_finishable", F, true, true, "No hang while a computer player picks research",
     "Kein Hängen bei der Forschung der Computergegner",
     "1.31: when a computer player finds nothing that it could research, the game hangs. Fix: it picks nothing, and "
     "the game goes on.",
     "1.31: Findet ein Computergegner nichts, was er erforschen könnte, hängt das Spiel. Behoben: Er wählt nichts, und "
     "das Spiel geht weiter."},
    {"fix.research.ai_quirks", F, false, true, "Research choice of the computer players",
     "Forschungswahl der Computergegner",
     "1.31: when a computer player tries to catch up in research, it compares numbers that do not belong together and "
     "guesses the time with the first player's research. Fix: it compares technology levels and uses its own research. "
     "This mostly makes long games easier, above all on the hardest level: in our test games, after 300 turns the "
     "computer "
     "players had 6 % fewer people and 9 % less production.",
     "1.31: Will ein Computergegner in der Forschung aufholen, vergleicht er Zahlen, die nicht zusammengehören, und "
     "schätzt die Dauer mit der Forschung des ersten Spielers. Behoben: Er vergleicht Technologiestufen und nutzt die "
     "eigene Forschung. Lange Partien werden dadurch meist leichter, vor allem auf der schwersten Stufe: In unseren "
     "Testspielen hatten die Computergegner nach 300 Spielzügen 6 % weniger Einwohner und 9 % weniger Produktion."},
    {"fix.research.chain_self_loop", F, true, true, "No hang after a lucky research event",
     "Kein Hängen nach einem Glücksfall der Forschung",
     "1.31: when an event completes a research for somebody who has never chosen one, the game hangs at the end of the "
     "turn. Fix: the turn goes on.",
     "1.31: Schließt ein Ereignis eine Forschung für jemanden ab, der noch nie eine gewählt hat, hängt das Spiel am "
     "Ende des Spielzugs. Behoben: Der Spielzug geht weiter."},
    {"fix.research.first_turn_points", F, false, true, "Research of the first turn counts",
     "Forschung des ersten Spielzugs zählt",
     "1.31: a turn without a chosen research field collects nothing. A new game asks for the field only after its "
     "first turn, so the research of that turn is lost. Fix: it is kept for the field you choose. Every start gets a "
     "little faster.",
     "1.31: Ein Spielzug ohne gewähltes Forschungsgebiet sammelt nichts. Ein neues Spiel fragt erst nach dem ersten "
     "Spielzug danach, die Forschung dieses Spielzugs ist also verloren. Behoben: Sie bleibt für das Gebiet, das du "
     "wählst. Jeder Anfang wird etwas schneller."},
    {"fix.research.repair_tech_offer", F, false, true, "No useless repair technology",
     "Keine nutzlose Reparaturtechnologie",
     "1.31: a race is never offered a technology it cannot use, with one exception: a race whose ships repair "
     "themselves after a battle may research the technology that does just that. Fix: it is not offered. The "
     "choice is made before a new game.",
     "1.31: Was ein Volk nicht brauchen kann, wird ihm nicht angeboten, mit einer Ausnahme: Ein Volk, dessen Schiffe "
     "sich nach einem Kampf selbst reparieren, darf die Technologie erforschen, die genau das tut. Behoben: Auch sie "
     "wird nicht angeboten. Gewählt wird vor einem neuen Spiel."},
    {"fix.specials.claimed_system_keeps_planets", F, true, true, "Planets keep their special finds",
     "Planeten behalten ihre besonderen Funde",
     "1.31: when a ship claims the special find of a system, the planets there lose their own finds one turn later. "
     "Fix: they keep them.",
     "1.31: Beansprucht ein Schiff den besonderen Fund eines Systems, verlieren die Planeten dort im nächsten Spielzug "
     "ihre eigenen Funde. Behoben: Sie behalten sie."},
    {"fix.turn.economy_step_first", F, false, true, "Money is booked before the colonies",
     "Geld wird vor den Kolonien gebucht",
     "1.31: a colony that finishes an item and falls back to trade goods earns money with them in the same turn, "
     "although its work went into the item. Fix: money is booked first. New buildings, spies and freighters cost and "
     "bring nothing in their first turn. Long games get easier: in our test games, after 300 turns the computer "
     "players had 5 % fewer people and 11 % less production.",
     "1.31: Eine Kolonie, die einen Auftrag beendet und auf Handelswaren zurückfällt, verdient damit noch im selben "
     "Spielzug, obwohl ihre Arbeit im Auftrag steckt. Behoben: Das Geld wird zuerst gebucht. Neue Gebäude, Spione und "
     "Frachter kosten und bringen im ersten Spielzug nichts. Lange Partien werden leichter: In unseren Testspielen "
     "hatten die Computergegner nach 300 Spielzügen 5 % weniger Einwohner und 11 % weniger Produktion."},
    {"fix.turn.order_of_people", F, false, true, "The order of the players does not count",
     "Die Reihenfolge der Spieler zählt nicht",
     "1.31: with several people at one computer, whether some random events come and which star they hit depends on "
     "what the last one knows who ended the turn or was asked something, and all later luck on who looks at the news "
     "first. Fix: neither matters. No effect with one player.",
     "1.31: Bei mehreren Spielern an einem Computer hängt es davon ab, was der kennt, der zuletzt den Spielzug beendet "
     "hat oder etwas gefragt wurde, ob manche Zufallsereignisse kommen und welchen Stern sie treffen, und alles "
     "spätere "
     "Glück davon, wer zuerst die Nachrichten sieht. Behoben: Beides spielt keine Rolle. Bei einem Spieler ohne "
     "Wirkung."},
    {"fix.ui.artifact_technologies", F, false, true, "Artifacts name every technology",
     "Artefakte nennen jede Technologie",
     "1.31: a find of ancient artifacts can give two technologies. If only one is left for you, you get it, but no "
     "report says so. Fix: the report names it. Display only.",
     "1.31: Ein Fund alter Artefakte kann zwei Technologien bringen. Ist nur noch eine für dich übrig, bekommst du "
     "sie, aber kein Bericht sagt es. Behoben: Der Bericht nennt sie. Nur Anzeige."},
    {"fix.ui.battle_report_names", F, true, true, "Monster names in the battle report", "Monsternamen im Kampfbericht",
     "1.31: the report of a computed battle names monsters and invaders in English in every language. Fix: the names "
     "of the game's language. No effect with English game data.",
     "1.31: Der Bericht eines berechneten Kampfes nennt Monster und Invasoren in jeder Sprache auf Englisch. "
     "Behoben: die Namen in der Sprache des Spiels. Mit englischen Spieldaten ohne Wirkung.",
     true},
    {"fix.ui.build_time", F, false, true, "Build time without the extra turn", "Bauzeit ohne Spielzug zu viel",
     "1.31: the build screen counts one turn too many for an item whose cost divides evenly by the industry, and "
     "forgets the industry that some colonists use up. Fix: the turns the item really takes from nothing, counted as "
     "on the colony screen and in the colonies list. And a project bought at a production blackout no longer reads "
     "1 turn: no turns, as for every other project there. Only the display.",
     "1.31: Der Baubildschirm zählt einen Spielzug zu viel, wenn die Kosten glatt durch die Industrie teilbar sind, "
     "und vergisst die Industrie, die manche Kolonisten verbrauchen. Behoben: die Spielzüge, die der Auftrag von null "
     "an wirklich braucht, gezählt wie auf dem Koloniebildschirm und in der Kolonieliste. Und ein gekaufter Auftrag "
     "liest sich bei einem Produktionsausfall nicht mehr als 1 Spielzug: keine Spielzüge, wie bei jedem anderen "
     "Auftrag dort. Nur die Anzeige."},
    {"fix.ui.captured_label", F, true, true, "The word captured in the ship window",
     "Das Wort gekapert im Schiffsfenster",
     "1.31: after a captured ship was looked at in a battle, the ship window on the map calls every ship captured."
     " Fix: the word stands only where it is true.",
     "1.31: Wurde in einem Kampf ein gekapertes Schiff angesehen, nennt das Schiffsfenster auf der Karte danach jedes "
     "Schiff gekapert. Behoben: Das Wort steht nur da, wo es stimmt.",
     true},
    {"fix.ui.fleet_scroll_bar", F, true, true, "Scroll bar after a change of the fleet",
     "Bildlaufleiste nach einem Wechsel der Flotte",
     "1.31: when the arrows show another fleet, the scroll bar of the fleet and leader screens stands in a wrong "
     "place, or the list stays scrolled. After a click on the leaders' small map the list cannot be scrolled at all. "
     "Fix: every fleet starts at its first row, and the bar is right and easy to see.",
     "1.31: Zeigen die Pfeile eine andere Flotte, steht die Bildlaufleiste auf den Bildschirmen der Flotten und der "
     "Anführer falsch, oder die Liste bleibt verschoben. Nach einem Klick auf die kleine Karte der Anführer lässt sie "
     "sich gar nicht mehr verschieben. Behoben: Jede Flotte beginnt mit ihrer ersten Reihe, und die Leiste stimmt und "
     "ist gut zu sehen.",
     true},
    {"fix.ui.guardian_technologies", F, true, true, "The prize names every technology",
     "Die Beute nennt jede Technologie",
     "1.31: the window after the victory over the guardian lists the technologies found, but not the one its leader "
     "brings. Fix: that one too. Display only.",
     "1.31: Das Fenster nach dem Sieg über den Wächter nennt die gefundenen Technologien, aber nicht die, die sein "
     "Anführer mitbringt. Behoben: auch diese. Nur Anzeige."},
    {"fix.ui.hidden_ship_counts", F, true, true, "Hidden ships in the counts of a fleet",
     "Verborgene Schiffe in der Zählung einer Flotte",
     "1.31: the box of a star and the fleets screen count all ships of a foreign fleet, also those your scanners do"
     " not see. Fix: they count the ships you see.",
     "1.31: Das Fenster eines Sterns und der Flottenbildschirm zählen alle Schiffe einer fremden Flotte, auch die, die "
     "deine Scanner nicht sehen. Behoben: Sie zählen die Schiffe, die du siehst."},
    {"fix.ui.last_race_text", F, true, true, "Values in the text of the last custom race",
     "Werte im Text des letzten eigenen Volkes",
     "1.31: the text beside the button for the last custom race shows half a unit less food as 0 and half a unit "
     "less money as 1, and leaves out a poor home. Fix: it shows -1/2 and names the poor home.",
     "1.31: Der Text zum Knopf für das letzte eigene Volk zeigt eine halbe Einheit weniger Nahrung als 0 und eine "
     "halbe Einheit weniger Geld als 1 und lässt eine arme Heimat weg. Behoben: Er zeigt -1/2 und nennt die arme "
     "Heimat."},
    {"fix.ui.list_put_back", F, true, true, "Colonists put back in the colonies list",
     "Zurückgelegte Kolonisten in der Kolonieliste",
     "1.31: when you leave the colonies list with colonists in hand, they go back to work, but the numbers of their "
     "colony and your empire leave them out until the next calculation. If you end the turn right then, their work is "
     "missing. Fix: the numbers are right at once.",
     "1.31: Verlässt du die Kolonieliste mit Kolonisten in der Hand, arbeiten sie wieder, aber die Zahlen der Kolonie "
     "und deines Reiches zählen sie bis zur nächsten Berechnung nicht mit. Beendest du den Spielzug gleich danach, "
     "fehlt ihre Arbeit. Behoben: Die Zahlen stimmen sofort.",
     true},
    {"fix.ui.load_list_month", F, true, true, "Saves for several players with their month",
     "Spielstände für mehrere Spieler mit Monat",
     "1.31: the list of saves for several players shows dates without the month. Fix: the month is shown. Only in "
     "Classic: the Remake has a list of its own. The list comes before a game, so the choice of your last new Classic "
     "game counts.",
     "1.31: Die Liste der Spielstände für mehrere Spieler zeigt Daten ohne Monat. Behoben: Der Monat steht dabei. Nur "
     "in Classic: Das Remake hat eine eigene Liste. Die Liste kommt vor einem Spiel, daher gilt die Wahl deines "
     "letzten neuen Classic-Spiels."},
    {"fix.ui.load_slot_number", F, true, true, "Right slot number for saves of several players",
     "Richtige Platznummer bei mehreren Spielern",
     "1.31: in the list of saves for several players, the notice for a slot that cannot be opened names a number one "
     "too low. Fix: the right number. Only in Classic: the Remake has a list of its own. The list comes before a game, "
     "so the choice of your last new Classic game counts.",
     "1.31: In der Liste der Spielstände für mehrere Spieler nennt die Meldung zu einem Platz, der sich nicht öffnen "
     "lässt, eine um eins zu kleine Nummer. Behoben: die richtige. Nur in Classic: Das Remake hat eine eigene Liste. "
     "Die Liste kommt vor einem Spiel, daher gilt die Wahl deines letzten neuen Classic-Spiels."},
    {"fix.ui.lone_repeat", F, true, true, "No lone repeat in the build queue",
     "Keine einzelne Wiederholung in der Bauliste",
     "1.31: the button for repeating is on, you choose a special colonist for a full planet and answer the question "
     "with NO: the word for the repeat still goes into the queue and repeats nothing or the wrong item. Fix: NO adds "
     "nothing.",
     "1.31: Der Knopf zum Wiederholen ist an, du wählst einen besonderen Kolonisten für einen vollen Planeten und "
     "beantwortest die Frage mit NO: Das Wort für die Wiederholung kommt trotzdem in die Bauliste und wiederholt "
     "nichts oder den falschen Auftrag. Behoben: NO fügt nichts hinzu.",
     true},
    {"fix.ui.map_stays", F, true, true, "The map stays where you put it",
     "Die Karte bleibt, wo du sie hingeschoben hast",
     "1.31: with the map zoomed in it moves to the star of a window that opens, for example the tax box or the "
     "offer of a leader, and stays there. Fix: it does not move. Only in Classic: in the Remake it never does.",
     "1.31: Bei vergrößerter Karte rückt diese zum Stern eines Fensters, das aufgeht, zum Beispiel beim "
     "Steuersatz oder beim Angebot eines Anführers, und bleibt dort. Behoben: Sie bewegt sich nicht. Nur in "
     "Classic: Im Remake ist das immer so.",
     true},
    {"fix.ui.message_to_colony", F, true, true, "Message of the information screen leads to its colony",
     "Meldung im Informationsfenster führt zur Kolonie",
     "1.31: a click on a message about one of your colonies in the turn summary of the information screen closes the "
     "screen and shows the map. Fix: it opens the colony. The summary that opens by itself after a turn always did.",
     "1.31: Ein Klick auf eine Meldung über eine deiner Kolonien in der Übersicht des Spielzugs, die im "
     "Informationsfenster steht, schließt das Fenster und zeigt die Karte. Behoben: Er öffnet die Kolonie. Die "
     "Übersicht, die nach einem Spielzug von selbst aufgeht, tat das schon immer.",
     true},
    {"fix.ui.modem_info_button_disabled", F, true, true, "Modem info button disabled", "Modem-Knopf gesperrt",
     "1.31: the set-up for several players has a button for modem information. OpenMOO2 has no play by modem and no "
     "such button, so the switch changes nothing.",
     "1.31: In der Einrichtung für mehrere Spieler gibt es einen Knopf für Modem-Informationen. OpenMOO2 hat kein "
     "Spiel per Modem und keinen solchen Knopf, der Schalter ändert nichts."},
    {"fix.ui.no_false_vesa_message", F, true, true, "No false graphics-mode message",
     "Keine falsche Grafikmodus-Meldung",
     "1.31: at the start the game can report a missing graphics driver although the picture works. This cannot happen "
     "in OpenMOO2, so the switch changes nothing.",
     "1.31: Beim Start kann das Spiel einen fehlenden Grafiktreiber melden, obwohl das Bild funktioniert. In OpenMOO2 "
     "kann das nicht geschehen, der Schalter ändert nichts."},
    {"fix.ui.no_last_race_button_multiplayer", F, true, true, "Several players: no button for the last race",
     "Mehrere Spieler: kein Knopf für das letzte Volk",
     "1.31: the button that takes the race of the last game again is offered in games for several players, too. Fix: "
     "not to several people at one computer.",
     "1.31: Der Knopf, der das Volk des letzten Spiels noch einmal nimmt, wird auch in Spielen für mehrere Spieler "
     "angeboten. Behoben: nicht, wenn mehrere an einem Computer spielen."},
    {"fix.ui.no_transport_text", F, true, true, "Message without a marked transport",
     "Meldung ohne markierten Truppentransporter",
     "1.31: when no transport is marked, the button for transports in the fleet panel answers with a text about games "
     "for several players. Fix: the text that says what is missing.",
     "1.31: Ist kein Truppentransporter markiert, antwortet der Knopf dafür im Flottenfenster mit einem Text über "
     "Spiele für mehrere Spieler. Behoben: Es erscheint der Text, der sagt, was fehlt."},
    {"fix.ui.panel_after_order", F, true, true, "Fleet panel after an order", "Flottenfenster nach einem Befehl",
     "1.31: after an order to a part of a fleet the fleet panel often shows the ships that just left. Fix: it shows "
     "the ships that stay.",
     "1.31: Nach einem Befehl an einen Teil einer Flotte zeigt das Flottenfenster oft die Schiffe, die gerade "
     "aufbrechen. Behoben: Es zeigt die Schiffe, die bleiben."},
    {"fix.ui.panel_place", F, true, true, "Fleet panel place", "Platz des Flottenfensters",
     "1.31: on the right side of the map the fleet panel opens 2 pixels further right from the second time on. Fix: "
     "always at the same place.",
     "1.31: Auf der rechten Seite der Karte öffnet sich das Flottenfenster ab dem zweiten Mal 2 Pixel weiter rechts. "
     "Behoben: immer an derselben Stelle.",
     true},
    {"fix.ui.planet_numbers", F, true, true, "Numbers of a planet", "Zahlen eines Planeten",
     "1.31: the facts of a planet cut half a unit of food off, the question before a colony writes it as .1, both "
     "call the upkeep on bad climates free for a tolerant race, and the planets list doubles the penalty of little"
     " gravity for a race from a heavy world. Fix: the values the game uses.",
     "1.31: Die Angaben zu einem Planeten schneiden eine halbe Einheit Nahrung ab, die Frage vor einer Kolonie "
     "schreibt sie als .1, beide zeigen für ein anpassungsfähiges Volk keinen Unterhalt bei schlechtem Klima, und "
     "die Planetenliste verdoppelt den Abzug geringer Schwerkraft für ein Volk von einer schweren Welt. Behoben: die "
     "Werte, mit denen das Spiel rechnet."},
    {"fix.ui.planets_both_ships", F, true, true, "Planets list with both kinds of ships",
     "Planetenliste mit beiden Schiffsarten",
     "1.31: with a colony ship and an outpost ship free at the same time the planets list lights the button for "
     "outpost ships, but it takes no click until a question of the list was closed; on the small map their letters "
     "stand on each other and the line starts at the wrong ship. Fix: button, letters and line are right.",
     "1.31: Sind ein Kolonieschiff und ein Außenpostenschiff zugleich frei, leuchtet in der Planetenliste der Knopf "
     "für Außenpostenschiffe, nimmt aber keinen Klick an, bis eine Frage der Liste geschlossen wurde; auf der kleinen "
     "Karte stehen ihre Buchstaben aufeinander und die Linie beginnt beim falschen Schiff. Behoben: Knopf, Buchstaben "
     "und Linie stimmen.",
     true},
    {"fix.ui.planets_send_choice", F, true, true, "Kind of ship in the planets list",
     "Art des Schiffs in der Planetenliste",
     "1.31: after every order from the planets list the kind of ship is chosen anew. When the last colony ship is "
     "on its way, the next click sends an outpost ship without a question. Fix: your choice stays, and without "
     "such a ship nothing is chosen and its button stays dark.",
     "1.31: Nach jedem Befehl aus der Planetenliste wird die Art des Schiffs neu gewählt. Ist das letzte Kolonieschiff "
     "unterwegs, schickt der nächste Klick ohne Frage ein Außenpostenschiff. Behoben: Deine Wahl bleibt, und ohne so "
     "ein Schiff ist nichts gewählt und sein Knopf bleibt dunkel."},
    {"fix.ui.points_after_landing", F, true, true, "Command points right after a landing",
     "Kommandopunkte nach einer Landung richtig",
     "1.31: after a colony or outpost ship has landed the map still counts the command points of that ship until the "
     "next calculation. Fix: right at once. Only the display.",
     "1.31: Nach der Landung eines Kolonie- oder Außenpostenschiffs zählt die Karte dessen Kommandopunkte noch bis zur "
     "nächsten Berechnung mit. Behoben: sofort richtig. Nur die Anzeige."},
    {"fix.ui.queue_moves", F, true, true, "Moving a repeated item in the build queue",
     "Verschieben eines wiederholten Auftrags in der Bauliste",
     "1.31: when you move a repeated item, the item behind it is lost. An item put onto a repeated one takes over its "
     "repeat. The settlement base stays in the list after the last free planet is taken. YES at the question about "
     "endless items can also delete the one at the end. Fix: item and repeat move together, nothing is lost, and the "
     "list is up to date.",
     "1.31: Verschiebst du einen Auftrag mit Wiederholung, geht der Auftrag dahinter verloren. Ein Auftrag, den du auf "
     "einen wiederholten legst, übernimmt dessen Wiederholung. Die Siedlungsbasis bleibt in der Liste, auch wenn kein "
     "Planet mehr frei ist. YES bei der Frage nach endlosen Aufträgen kann auch den letzten löschen. Behoben: Auftrag "
     "und Wiederholung wandern gemeinsam, nichts geht verloren, und die Liste "
     "ist aktuell.",
     true},
    {"fix.ui.race_selection_custom_button", F, true, true, "Right button for a custom race",
     "Richtiger Knopf für ein eigenes Volk",
     "1.31: after Escape the button for a custom race carries the label of the last race. Fix: it keeps its own. Only "
     "in Classic: in the Remake it always does.",
     "1.31: Nach Escape trägt der Knopf für ein eigenes Volk die Aufschrift des letzten Volkes. Behoben: Er behält "
     "seine "
     "eigene. Nur in Classic: Im Remake ist das immer so."},
    {"fix.ui.race_traits_all", F, true, true, "All traits of a race in the statistics",
     "Alle Eigenschaften eines Volkes in der Statistik",
     "1.31: the race statistics show a government and ten traits at most, further ones are cut off. Fix: a race "
     "with more shows them all, in closer lines or smaller letters.",
     "1.31: Die Statistik der Völker zeigt eine Regierung und höchstens zehn Eigenschaften, weitere sind "
     "abgeschnitten. Behoben: Ein Volk mit mehr zeigt alle, in engeren Zeilen oder kleinerer Schrift."},
    {"fix.ui.redraw_bounds_checks", F, true, true, "No crashes while drawing", "Keine Abstürze beim Zeichnen",
     "1.31: in 14 places the game can draw outside the screen and crash. This cannot happen in OpenMOO2, so the switch "
     "changes nothing.",
     "1.31: An 14 Stellen kann das Spiel über den Bildschirm hinaus zeichnen und abstürzen. In OpenMOO2 kann das nicht "
     "geschehen, der Schalter ändert nichts."},
    {"fix.ui.refused_boarding_list", F, true, true, "Weapon list under a refused boarding",
     "Waffenliste unter einem verweigerten Entern",
     "1.31: while the message about a refused boarding is open, weapons that could fire at the ship under the pointer "
     "light up in the list, though nobody aims. It depends on a few pixels. Fix: the list stays as it was.",
     "1.31: Solange die Meldung über ein verweigertes Entern offen ist, leuchten in der Liste Waffen auf, die auf das "
     "Schiff unter dem Zeiger feuern könnten, obwohl niemand zielt. Es hängt an wenigen Pixeln. Behoben: Die Liste "
     "bleibt, wie sie war.",
     true},
    {"fix.ui.relocate_unexplored", F, true, true, "No relocation to an unexplored star",
     "Keine Verlegung zu einem unerforschten Stern",
     "1.31: F5 on the fleets screen and F4 on the map take an unexplored star as the goal of all new ships and tell "
     "its name, F5 a black hole, too; the normal way refuses them. Fix: refused there, too. Takes away one order.",
     "1.31: F5 auf dem Flottenbildschirm und F4 auf der Karte nehmen einen unerforschten Stern als Ziel aller neuen "
     "Schiffe und nennen den Namen, F5 auch ein Schwarzes Loch; der normale Weg lehnt sie ab. Behoben: Auch dort "
     "abgelehnt. Nimmt einen Befehl weg."},
    {"fix.ui.repeat_cost_shown", F, true, true, "Right cost of repeatable research",
     "Richtige Kosten wiederholbarer Forschung",
     "1.31: the research window shows 10,000 points too many for every research field that can be repeated: 25,000 for "
     "the first level, which needs 15,000. Fix: the window shows what is needed. Only the display.",
     "1.31: Das Forschungsfenster zeigt für jedes wiederholbare Forschungsgebiet 10.000 Punkte zu viel: 25.000 für die "
     "erste Stufe, die 15.000 braucht. Behoben: Das Fenster zeigt, was gebraucht wird. Nur die Anzeige."},
    {"fix.ui.research_turns", F, true, true, "Right number of turns until a breakthrough",
     "Richtige Dauer bis zum Durchbruch",
     "1.31: the map shows a chance of 100 % beside about 2 turns, because the turn in which the points pass the cost "
     "is counted twice. Fix: it is counted once. Only the display.",
     "1.31: Die Karte zeigt eine Chance von 100 % neben etwa 2 Spielzügen, weil der Spielzug, in dem die Punkte die "
     "Kosten übersteigen, doppelt zählt. Behoben: Er zählt einmal. Nur die Anzeige."},
    {"fix.ui.right_button_after_load", F, true, true, "Right button after loading the automatic save",
     "Rechtsklick nach Laden des automatischen Spielstands",
     "1.31: with several people at one computer, a battle right after loading the automatic save ignores the right "
     "mouse button: ships cannot be turned with it. Fix: it works in every battle. Only in Classic: in the Remake it "
     "always works.",
     "1.31: Bei mehreren Spielern an einem Computer reagiert ein Kampf gleich nach dem Laden des automatischen "
     "Spielstands nicht auf die rechte Maustaste: Schiffe lassen sich nicht damit drehen. Behoben: Sie wirkt in jedem "
     "Kampf. Nur in Classic: Im Remake wirkt sie immer.",
     true},
    {"fix.ui.score_icons", F, true, true, "Icon rows of the score screen", "Symbolreihen der Punktetafel",
     "1.31: in the score, an empire with fewer than 16 people fills its row with somebody from another colony, and "
     "fewer than 16 captured colonists show a wrong race. Fix: both rows show only the right ones.",
     "1.31: Auf der Punktetafel füllt ein Reich mit weniger als 16 Einwohnern seine Reihe mit jemandem aus einer "
     "fremden Kolonie, und weniger als 16 gefangene Kolonisten zeigen ein falsches Volk. Behoben: Beide Reihen zeigen "
     "nur die richtigen.",
     true},
    {"fix.ui.scrap_message", F, true, true, "Message after scrapping a captured ship",
     "Meldung nach dem Verschrotten eines gekaperten Schiffs",
     "1.31: scrapping a captured ship can report a new technology without naming one, or name the same one twice. "
     "Fix: each is named once, and without a new one there is no message.",
     "1.31: Das Verschrotten eines gekaperten Schiffs kann eine neue Technologie melden, ohne eine zu nennen, oder "
     "dieselbe zweimal nennen. Behoben: Jede wird einmal genannt, und ohne eine neue kommt keine Meldung.",
     true},
    {"fix.ui.serious_reports", F, true, true, "Forced sales are serious reports", "Notverkäufe sind wichtige Meldungen",
     "1.31: with \"Summary for serious messages only\" the turn summary stays closed when ships, buildings or leaders "
     "had to go for want of money. Fix: it opens for them, also for a settlement base that finds no planet and is "
     "paid back.",
     "1.31: Mit \"Übersicht nur bei Wichtigem\" bleibt die Übersicht des Spielzugs zu, wenn Schiffe, Gebäude oder "
     "Anführer aus Geldmangel gehen mussten. Behoben: Sie öffnet sich dafür, auch für eine Siedlungsbasis, die "
     "keinen Planeten findet und zurückgezahlt wird."},
    {"fix.ui.settlers_lost", F, true, true, "Lost settlers are told as lost", "Verlorene Siedler werden so gemeldet",
     "1.31: settlers who reach a star closed by a space anomaly, or a colony that is no longer yours, are gone, "
     "but the turn summary says that they have arrived. Fix: it says that they are lost, and why.",
     "1.31: Siedler, die einen von einer Raumanomalie verschlossenen Stern oder eine Kolonie erreichen, die dir "
     "nicht mehr gehört, sind weg, aber die Übersicht des Spielzugs meldet, sie seien angekommen. Behoben: Sie "
     "meldet, dass sie verloren sind, und warum."},
    {"fix.ui.ship_numbers", F, true, true, "Numbers of a ship", "Zahlen eines Schiffs",
     "1.31: the design screen counts an engine upgrade twice and leaves a targeting device out, the ship window halves "
     "a race's defence against missiles, leaves out the extra parsecs of a race with fast ships, counts an officer who "
     "is still on the way, shows negative structure with Tactical Combat off, and adds a ship's shield to that of a "
     "planet. Fix: the real values.",
     "1.31: Der Schiffsentwurf zählt eine Triebwerksverbesserung doppelt und lässt ein Zielgerät aus, das "
     "Schiffsfenster halbiert die Abwehr eines Volkes gegen Raketen, lässt die zusätzlichen Parsec eines Volkes mit "
     "schnellen Schiffen weg, zählt einen Offizier mit, der noch unterwegs ist, zeigt ohne taktische Kämpfe negative "
     "Struktur und zählt den Schild eines Schiffs zu dem eines Planeten. Behoben: die wirklichen Werte."},
    {"fix.ui.spy_points", F, true, true, "Spy bonuses in points", "Spionageboni in Punkten",
     "1.31: bonuses of spies have a percent sign, but they are points added to a roll of 1 to 100. Fix: a plus "
     "sign and no percent.",
     "1.31: Die Boni von Spionen haben ein Prozentzeichen, sind aber Punkte, die zu einem Wurf von 1 bis 100 gezählt "
     "werden. Behoben: ein Pluszeichen und kein Prozent."},
    {"fix.ui.star_and_planet_icons", F, true, true, "Marks of brown stars and icons of tiny planets",
     "Zeichen brauner Sterne und winziger Planeten",
     "1.31: on the small maps a brown star never shows its owner, and in the colony's list of planets the smallest "
     "pictures of three climates are swapped; a planet built where an outpost stood keeps the old picture there. Fix: "
     "the owner's colour and the right pictures.",
     "1.31: Auf den kleinen Karten zeigt ein brauner Stern nie seinen Besitzer, und in der Planetenliste der Kolonie "
     "sind die kleinsten Bilder dreier Klimazonen vertauscht, und ein Planet, der dort gebaut wurde, wo ein "
     "Außenposten stand, behält das alte Bild. Behoben: Farbe des Besitzers und richtige Bilder."},
    {"fix.ui.system_question_side", F, true, true, "The right ambassador offers a system",
     "Der richtige Botschafter bietet ein System an",
     "1.31: two people at one computer talk, and one offers the other a star system. The question whether to take it "
     "comes from the second person's own ambassador. Fix: the ambassador of the one who offers it asks. Only the "
     "picture changes.",
     "1.31: Zwei Personen an einem Computer verhandeln, und eine bietet der anderen ein Sternsystem an. Die Frage, "
     "ob "
     "sie es nimmt, stellt ihr eigener Botschafter. Behoben: Es fragt der Botschafter dessen, der es anbietet. Nur das "
     "Bild ändert sich."},
    {"fix.ui.trip_report", F, true, true, "Report about colonists who left", "Bericht über abgereiste Kolonisten",
     "1.31: when only some of the colonists you send can leave, the report says 0 turns and does not tell of a "
     "blockade at the goal. Fix: the report tells both of those who left. Only the display.",
     "1.31: Kann nur ein Teil der geschickten Kolonisten abreisen, nennt der Bericht 0 Spielzüge und verschweigt eine "
     "Blockade am Ziel. Behoben: Der Bericht nennt beides für die, die abgereist sind. Nur die Anzeige."},
    {"fix.ui.troop_numbers", F, true, true, "Numbers of the ground troops", "Zahlen der Bodentruppen",
     "1.31: in the box of an invasion the strength of a computer empire leaves out a bonus that is listed above "
     "it, and the governor who helps the troops is not named; the garrison box leaves his points out; the box after "
     "a raid misses the attackers' strength. Fix: every bonus that counts is listed and counted.",
     "1.31: Im Fenster einer Invasion fehlt der Stärke eines Computerreichs ein Bonus, der darüber steht, und der "
     "Gouverneur, der den Truppen hilft, wird nicht genannt; das Fenster der Garnison lässt seine Punkte weg; dem "
     "Fenster nach einem Überfall fehlt die Stärke der Angreifer. Behoben: Jeder Bonus, der zählt, steht da und ist "
     "mitgezählt.",
     true},
    {"fix.ui.unexplored_star_name", F, true, true, "Name of an unexplored star", "Name eines unerforschten Sterns",
     "1.31: the message after a click on an unexplored star in the planets list tells the star's name, and so do the "
     "small map when a monster demands money and the question about re-routing a ship that flies to such a star. Fix: "
     "none of them tells it. Only the display.",
     "1.31: Die Meldung nach einem Klick auf einen unerforschten Stern in der Planetenliste verrät seinen Namen, "
     "ebenso die kleine Karte, wenn ein Monster Geld verlangt, und die Frage, ob ein Schiff umgeleitet werden soll, "
     "das "
     "zu einem solchen Stern fliegt. Behoben: Keine nennt ihn. Nur die Anzeige."},
    {"fix.ui.unseen_guard", F, true, true, "Guards in the planets list", "Wächter in der Planetenliste",
     "1.31: with a leader who knows the galaxy, the planets list shows worlds of unvisited stars without their guard. "
     "Fix: the guard is named, also in the box of the star, in the questions before a ship is sent and before new "
     "ships are relocated.",
     "1.31: Mit einem Anführer, der die Galaxie kennt, zeigt die Planetenliste Welten unbesuchter Sterne ohne ihren "
     "Wächter. Behoben: Der Wächter wird genannt, auch im Fenster des Sterns, in den Fragen vor dem Losschicken "
     "eines Schiffs und beim Verlegen neuer Schiffe."},
    {"fix.ui.values_in_sentences", F, true, true, "Values in translated sentences", "Werte in übersetzten Sätzen",
     "1.31, Spanish and Italian: some sentences name other things than the English ones but get the same values, so a "
     "ship stands where its officer belongs, turns where settlers belong, and the smallest galaxy is called medium. "
     "Fix: every place gets what it names. Other languages look the same with and without it.",
     "1.31, Spanisch und Italienisch: Manche Sätze nennen anderes als die englischen, bekommen aber dieselben Werte. "
     "So "
     "steht ein Schiff, wo sein Offizier hingehört, Spielzüge stehen, wo Siedler hingehören, und die kleinste Galaxie "
     "heißt mittelgroß. Behoben: Jede Stelle bekommt, was sie nennt. In anderen Sprachen ändert sich nichts."},
    {"opt.colony.repeat_settlement_base", O, true, true, "Repeat goes on for settlement bases",
     "Wiederholung gilt auch für Siedlungsbasen",
     "1.31: a settlement base that is set to repeat is built once, then it leaves the build queue with its repeat, "
     "although the star has more free planets. Option: it goes on until every free planet and every outpost of yours "
     "at the star has its base.",
     "1.31: Eine Siedlungsbasis mit Wiederholung wird einmal gebaut und verlässt dann samt Wiederholung die Bauliste, "
     "obwohl der Stern noch freie Planeten hat. Option: Es geht weiter, bis jeder freie Planet und jeder eigene "
     "Außenposten beim Stern seine Basis hat."},
    {"opt.combat.auto_may_retreat", O, false, true, "Ships on AUTO may retreat", "Schiffe auf AUTO dürfen fliehen",
     "1.31: when AUTO plays your ships, they fight a hopeless battle to the end; those of the computer players "
     "retreat. "
     "Option: yours retreat too, by the same rule, if you own another colony; then also a ship without ammunition. Not "
     "while a "
     "disturbance of hyperspace would destroy them.",
     "1.31: Spielt AUTO deine Schiffe, kämpfen sie einen aussichtslosen Kampf zu Ende; die der Computergegner fliehen. "
     "Option: Deine fliehen nach derselben Regel auch, wenn du eine weitere Kolonie besitzt; ebenso ein Schiff ohne "
     "Munition. Nicht, solange eine Störung des Hyperraums sie zerstören würde."},
    {"opt.combat.black_holes_all_lost", O, false, true, "Black holes: both ships are lost",
     "Schwarze Löcher: beide Schiffe verloren",
     "1.31: when two ships hold each other in black holes and both are due in the same round, the attacker's ship is "
     "lost and the defender's is free. Option: both are lost.",
     "1.31: Halten zwei Schiffe einander in Schwarzen Löchern und sind beide in derselben Runde fällig, geht das "
     "Schiff "
     "des Angreifers verloren und das des Verteidigers ist frei. Option: Beide gehen verloren."},
    {"opt.combat.black_holes_defender_lost", O, false, true, "Black holes: the defender's ship is lost",
     "Schwarze Löcher: Verteidiger verliert",
     "1.31: when two ships hold each other in black holes and both are due in the same round, the attacker's ship is "
     "lost and the defender's is free. Option: the defender's ship is lost and the attacker's is free.",
     "1.31: Halten zwei Schiffe einander in Schwarzen Löchern und sind beide in derselben Runde fällig, geht das "
     "Schiff "
     "des Angreifers verloren und das des Verteidigers ist frei. Option: Das Schiff des Verteidigers geht verloren und "
     "das des Angreifers ist frei."},
    {"opt.combat.computer_destroys_planets", O, false, true, "Computer players destroy planets, too",
     "Auch Computergegner zerstören Planeten",
     "1.31: your weapon that destroys planets leaves an asteroid field. A computer player's weapon only takes the "
     "colony: the planet stays and can be settled again. Option: it leaves an asteroid field, too, and you see it "
     "when the planet was yours. Computer players rarely get that weapon.",
     "1.31: Deine Waffe, die Planeten zerstört, lässt ein Asteroidenfeld übrig. Die eines Computergegners nimmt nur "
     "die Kolonie: Der Planet bleibt und lässt sich neu besiedeln. Option: Auch sie lässt ein Asteroidenfeld übrig, "
     "und du siehst es, wenn der Planet dir gehörte. Computergegner haben diese Waffe selten."},
    {"opt.combat.distance_counts_less", O, false, true, "Distance has less impact", "Entfernung zählt weniger",
     "1.31: a beam loses up to 55 points of its chance to hit with the distance. Option: only two thirds of that. For "
     "both sides. Computed battles know no distance.",
     "1.31: Ein Strahl verliert mit der Entfernung bis zu 55 Punkte seiner Trefferchance. Option: nur zwei Drittel "
     "davon. Gilt für beide Seiten. Berechnete Kämpfe kennen keine Entfernung."},
    {"opt.combat.distance_counts_more", O, false, true, "Distance has more impact", "Entfernung zählt mehr",
     "1.31: a beam attack far above the defence hits at every distance. Option: what is above a sure hit counts only "
     "half against the distance, so from far away strong ships miss, too. Close by nothing changes. For everybody. "
     "Computed battles know no distance.",
     "1.31: Ein Strahlenangriff weit über der Abwehr trifft auf jede Entfernung. Option: Was über einem sicheren "
     "Treffer "
     "liegt, zählt nur halb gegen die Entfernung; aus der Ferne schießen also auch starke Schiffe daneben. In der Nähe "
     "ändert sich nichts. Gilt für alle. Berechnete Kämpfe kennen keine Entfernung."},
    {"opt.combat.distance_counts_much_less", O, false, true, "Distance has little impact", "Entfernung zählt wenig",
     "1.31: a beam loses up to 55 points of its chance to hit with the distance. Option: only one third of that, so "
     "ships hit well from far away. For both sides. Computed battles know no distance.",
     "1.31: Ein Strahl verliert mit der Entfernung bis zu 55 Punkte seiner Trefferchance. Option: nur ein Drittel "
     "davon, Schiffe treffen also auch aus der Ferne gut. Gilt für beide Seiten. Berechnete Kämpfe kennen keine "
     "Entfernung."},
    {"opt.combat.distance_counts_much_more", O, false, true, "Distance has much more impact",
     "Entfernung zählt viel mehr",
     "1.31: a beam attack far above the defence hits at every distance. Option: what is above a sure hit counts only "
     "half against the distance, and the distance costs a quarter more. Far away only a very strong attack hits often. "
     "For both sides. Computed battles know no distance.",
     "1.31: Ein Strahlenangriff weit über der Abwehr trifft auf jede Entfernung. Option: Was über einem sicheren "
     "Treffer "
     "liegt, zählt nur halb gegen die Entfernung, und die Entfernung kostet ein Viertel mehr. Aus der Ferne trifft nur "
     "ein sehr starker Angriff oft. Gilt für beide Seiten. Berechnete Kämpfe kennen keine Entfernung."},
    {"opt.combat.officers_help_fighters", O, false, true, "Officers strengthen fighters", "Offiziere stärken die Jäger",
     "1.31: an officer who raises the damage of the fleet's weapons does nothing for its fighters. Option: their beams "
     "and bombs get the same bonus, as long as his ship is in the battle. For everybody. Computed battles have no "
     "fighters.",
     "1.31: Ein Offizier, der den Schaden der Waffen der Flotte erhöht, bringt ihren Jägern nichts. Option: Ihre "
     "Strahlen und Bomben bekommen denselben Bonus, solange sein Schiff im Kampf ist. Gilt für alle. Berechnete Kämpfe "
     "kennen keine Jäger."},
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
    {"opt.council.as_early_as_usual", O, true, true, "The council meets as early as usual",
     "Der Rat tagt so früh wie sonst",
     "1.31: the council meets when half of all stars are settled. In a galaxy with more stars than the original's that "
     "takes very long. Option: as many are enough as in the original's galaxy of the same size (10, 18, 27 or 35), "
     "however wide it is and however many stars were chosen. With the original's number of stars or fewer nothing "
     "changes.",
     "1.31: Der Rat tagt, wenn die Hälfte aller Sterne besiedelt ist. In einer Galaxie mit mehr Sternen als im "
     "Original "
     "dauert das sehr lange. Option: Es genügen so viele wie in der gleich großen Galaxie des Originals (10, 18, 27 "
     "oder 35), egal wie breit sie ist und wie viele Sterne gewählt wurden. Mit der Sternenzahl des Originals oder "
     "weniger ändert sich nichts."},
    {"opt.diplomacy.small_technologies_less", O, false, true, "Small technologies count less",
     "Kleine Technologien zählen weniger",
     "1.31: a computer player remembers every technology you give as a whole gift, also one it hardly needs. Option: "
     "one worth less to it than a quarter of an ordinary technology it could begin to research now is small. As a "
     "gift it makes up for refusals, but any number of them counts as one gift at most, and in a gift or an exchange "
     "the mood gains a quarter at most, often nothing. What an empire asks for itself counts whole. An empire with "
     "nothing left to research counts every technology whole.",
     "1.31: Ein Computergegner merkt sich jede geschenkte Technologie als ganzes Geschenk, auch eine, die er kaum "
     "braucht. Option: Eine, die ihm weniger wert ist als ein Viertel einer mittleren, die er jetzt erforschen kann, "
     "ist klein. Geschenkt macht sie Ablehnungen wieder gut, aber beliebig viele zählen höchstens wie ein Geschenk, "
     "und bei Geschenk oder Tausch steigt die Stimmung höchstens ein Viertel so stark, oft gar nicht. Worum ein Reich "
     "selbst bittet, zählt ganz. Hat ein Reich nichts mehr zu erforschen, zählt für es jede Technologie ganz."},
    {"opt.events.come_again", O, true, true, "Events can come again", "Ereignisse kommen wieder",
     "1.31: every kind of random event comes at most once in a game. So long games grow quiet, and a lucky race runs "
     "out of gifts. Option: a kind can come again 20 turns after it is over, a kind of monster only when none of it "
     "wanders about any more.",
     "1.31: Jede Art von Zufallsereignis kommt höchstens einmal in einer Partie. Lange Partien werden still, und ein "
     "Volk mit Glück bekommt keine Geschenke mehr. Option: Eine Art kann 20 Spielzüge nach ihrem Ende wiederkommen, "
     "eine Monsterart nur, wenn keines davon mehr umherfliegt."},
    {"opt.galaxy.abundant_planets", O, false, true, "Planets in abundance", "Planeten im Überfluss",
     "1.31: chance decides how many planets a star has. Option: about 80 % more; most stars have four or five.",
     "1.31: Wie viele Planeten ein Stern hat, bestimmt der Zufall. Option: etwa 80 % mehr; die meisten Sterne haben "
     "vier oder fünf."},
    {"opt.galaxy.abundant_space_monsters", O, false, true, "Space monsters in abundance",
     "Weltraummonster im Überfluss",
     "1.31: size and difficulty decide how many space monsters there are. Option: three to four times as many, but "
     "never at more than half of the systems. Every home keeps a neighbour to settle.",
     "1.31: Größe und Schwierigkeit bestimmen, wie viele Weltraummonster es gibt. Option: drei- bis viermal so viele, "
     "aber nie in mehr als der Hälfte der Systeme. Jede Heimat behält einen Nachbarn zum Besiedeln."},
    {"opt.galaxy.abundant_specials", O, false, true, "Special finds in abundance", "Besondere Funde im Überfluss",
     "1.31: about one system in three holds something special. Option: about nine in ten.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa neun von zehn."},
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
     "1.31: the home systems keep a minimum distance. Option: a greater one, as far as the map has room.",
     "1.31: Die Heimatsysteme halten einen Mindestabstand. Option: einen größeren, soweit die Karte Platz hat."},
    {"opt.galaxy.fewer_planets", O, false, true, "Fewer planets", "Weniger Planeten",
     "1.31: chance decides how many planets a star has. Option: about two thirds as many.",
     "1.31: Wie viele Planeten ein Stern hat, bestimmt der Zufall. Option: etwa zwei Drittel davon."},
    {"opt.galaxy.fewer_space_monsters", O, false, true, "Fewer space monsters", "Weniger Weltraummonster",
     "1.31: size and difficulty decide how many space monsters there are. Option: more than half as many. Orion keeps "
     "its guardian.",
     "1.31: Größe und Schwierigkeit bestimmen, wie viele Weltraummonster es gibt. Option: gut halb so viele. Orion "
     "behält seinen Wächter."},
    {"opt.galaxy.fewer_specials", O, false, true, "Fewer special finds", "Weniger besondere Funde",
     "1.31: about one system in three holds something special. Option: about one in six.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa jedes sechste."},
    {"opt.galaxy.five_planet_homes", O, false, true, "Five planets at home", "Fünf Planeten daheim",
     "1.31: a home system can end with only 1 planet. Option: every home system has 5.",
     "1.31: Ein Heimatsystem kann am Ende nur 1 Planeten haben. Option: Jedes Heimatsystem hat 5."},
    {"opt.galaxy.friendlier_climates", O, false, true, "Friendlier climates", "Mildere Klimazonen",
     "1.31: chance decides the climate of a planet. Option: climates with food are more common.",
     "1.31: Das Klima eines Planeten bestimmt der Zufall. Option: Klimazonen mit Nahrung sind häufiger."},
    {"opt.galaxy.half_more_stars", O, false, true, "One and a half times the stars", "Eineinhalbmal so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: half as many again (30, 54, 81, 106) on a map "
     "1.2 times as wide and high. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: um die Hälfte mehr (30, 54, 81, "
     "106) auf einer 1,2-mal so breiten und hohen Karte. Nur Remake-Spielstände."},
    {"opt.galaxy.half_stars", O, false, true, "Half the stars", "Halb so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: half as many (10, 18, 27, 35) on a map of the "
     "same size. Distances are longer, and fewer empires have room.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: halb so viele (10, 18, 27, 35) auf "
     "einer gleich großen Karte. Die Wege sind länger, und weniger Reiche haben Platz."},
    {"opt.galaxy.harsher_climates", O, false, true, "Harsher climates", "Rauere Klimazonen",
     "1.31: chance decides the climate of a planet. Option: climates without food are more common.",
     "1.31: Das Klima eines Planeten bestimmt der Zufall. Option: Klimazonen ohne Nahrung sind häufiger."},
    {"opt.galaxy.larger_planets", O, false, true, "Larger planets", "Größere Planeten",
     "1.31: chance decides how large a planet is. Option: larger on average.",
     "1.31: Wie groß ein Planet ist, bestimmt der Zufall. Option: im Mittel größer."},
    {"opt.galaxy.lots_of_planets", O, false, true, "Lots of planets", "Viele Planeten",
     "1.31: chance decides how many planets a star has. Option: about 60 % more.",
     "1.31: Wie viele Planeten ein Stern hat, bestimmt der Zufall. Option: etwa 60 % mehr."},
    {"opt.galaxy.lots_of_space_monsters", O, false, true, "Lots of space monsters", "Viele Weltraummonster",
     "1.31: size and difficulty decide how many space monsters there are. Option: two and a half times as many.",
     "1.31: Größe und Schwierigkeit bestimmen, wie viele Weltraummonster es gibt. Option: zweieinhalbmal so viele."},
    {"opt.galaxy.lots_of_specials", O, false, true, "Lots of special finds", "Viele besondere Funde",
     "1.31: about one system in three holds something special. Option: about three in four.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa drei von vier."},
    {"opt.galaxy.more_planets", O, false, true, "More planets", "Mehr Planeten",
     "1.31: chance decides how many planets a star has. Option: about a third more.",
     "1.31: Wie viele Planeten ein Stern hat, bestimmt der Zufall. Option: etwa ein Drittel mehr."},
    {"opt.galaxy.more_space_monsters", O, false, true, "More space monsters", "Mehr Weltraummonster",
     "1.31: size and difficulty decide how many space monsters there are. Option: nearly twice as many.",
     "1.31: Größe und Schwierigkeit bestimmen, wie viele Weltraummonster es gibt. Option: knapp doppelt so viele."},
    {"opt.galaxy.more_specials", O, false, true, "More special finds", "Mehr besondere Funde",
     "1.31: about one system in three holds something special. Option: about three in five.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa drei von fünf."},
    {"opt.galaxy.no_black_holes", O, false, true, "No black holes", "Keine Schwarzen Löcher",
     "1.31: some stars are black holes (more in organic rich galaxies). Option: none is.",
     "1.31: Manche Sterne sind Schwarze Löcher (mehr in organisch reichen Galaxien). Option: Keiner ist eines."},
    {"opt.galaxy.no_nebulae", O, false, true, "No nebulae", "Keine Nebel",
     "1.31: a galaxy has up to four nebulae. Option: none.",
     "1.31: Eine Galaxie hat bis zu vier Nebel. Option: keinen."},
    {"opt.galaxy.no_orion", O, false, true, "No Orion system", "Kein Orion-System",
     "1.31: every galaxy has the Orion system with its guardian. Option: it has neither. The Orion bonus in the "
     "council and the points for Orion are gone, too.",
     "1.31: Jede Galaxie hat das Orion-System mit seinem Wächter. Option: Beides gibt es nicht. Auch der Orion-Bonus "
     "im Rat und die Punkte für Orion entfallen."},
    {"opt.galaxy.no_space_monsters", O, false, true, "No space monsters", "Keine Weltraummonster",
     "1.31: depending on the difficulty, some stars have a space monster that guards a planet. Option: there are none, "
     "except the guardian of Orion.",
     "1.31: Je nach Schwierigkeit bewachen Weltraummonster manche Planeten. Option: Es gibt keine, außer dem Wächter "
     "von Orion."},
    {"opt.galaxy.no_splinter_worlds", O, false, true, "No splinter worlds", "Keine Splitterwelten",
     "1.31: some planets start as splinter colonies. Option: there are none.",
     "1.31: Manche Planeten beginnen als Splitterkolonien. Option: Es gibt keine."},
    {"opt.galaxy.no_wormholes", O, false, true, "No wormholes", "Keine Wurmlöcher",
     "1.31: wormholes link two distant stars. Option: there are none.",
     "1.31: Wurmlöcher verbinden zwei ferne Sterne. Option: Es gibt keine."},
    {"opt.galaxy.poorer_minerals", O, false, true, "Poorer minerals", "Ärmere Mineralien",
     "1.31: chance decides how rich in minerals a planet is. Option: poorer on average; gravity follows the minerals.",
     "1.31: Wie mineralreich ein Planet ist, bestimmt der Zufall. Option: im Mittel ärmer; die Schwerkraft folgt den "
     "Mineralien."},
    {"opt.galaxy.quarter_more_stars", O, false, true, "One and a quarter times the stars",
     "Eineinviertelmal so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: a quarter more (25, 45, 67, 88) on a map 1.1 "
     "times as wide and high. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: ein Viertel mehr (25, 45, 67, 88) "
     "auf einer 1,1-mal so breiten und hohen Karte. Nur Remake-Spielstände."},
    {"opt.galaxy.rare_planets", O, false, true, "Few planets", "Wenige Planeten",
     "1.31: chance decides how many planets a star has. Option: about half as many. Every home system has at least "
     "two.",
     "1.31: Wie viele Planeten ein Stern hat, bestimmt der Zufall. Option: etwa halb so viele. Jedes Heimatsystem hat "
     "mindestens zwei."},
    {"opt.galaxy.rare_space_monsters", O, false, true, "Space monsters rare", "Weltraummonster selten",
     "1.31: size and difficulty decide how many space monsters there are. Option: about a third as many. Orion keeps "
     "its guardian.",
     "1.31: Größe und Schwierigkeit bestimmen, wie viele Weltraummonster es gibt. Option: etwa ein Drittel davon. "
     "Orion behält seinen Wächter."},
    {"opt.galaxy.rare_specials", O, false, true, "Special finds rare", "Besondere Funde selten",
     "1.31: about one system in three holds something special. Option: about one in nine.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa jedes neunte."},
    {"opt.galaxy.rich_neighbour_planet", O, false, true, "Stronger neighbour planet", "Stärkerer Nachbarplanet",
     "1.31: a star with a planet lies near each home, but it can be small and poor. Option: its first planet is at "
     "least large and rich in minerals.",
     "1.31: Nahe jedem Heimatsystem liegt ein Stern mit einem Planeten, der klein und arm sein kann. Option: Der erste "
     "Planet dort ist mindestens groß und mineralreich."},
    {"opt.galaxy.richer_home_systems", O, false, true, "Richer home systems", "Reichere Heimatsysteme",
     "1.31: a home system can end with only 1 planet. Option: every home system has at least 4.",
     "1.31: Ein Heimatsystem kann am Ende nur 1 Planeten haben. Option: Jedes Heimatsystem hat mindestens 4."},
    {"opt.galaxy.richer_minerals", O, false, true, "Richer minerals", "Reichere Mineralien",
     "1.31: chance decides how rich in minerals a planet is. Option: richer on average; gravity follows the minerals.",
     "1.31: Wie mineralreich ein Planet ist, bestimmt der Zufall. Option: im Mittel reicher; die Schwerkraft folgt den "
     "Mineralien."},
    {"opt.galaxy.shape_16_9", O, false, true, "Galaxy for 16:9", "Galaxie für 16:9",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: it fills a 16:9 window and is larger, with nearly half "
     "as many stars again (29, 52, 78 or 102), which stand as far apart as before. Remake saves only.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: Sie füllt ein 16:9-Fenster und ist größer, mit "
     "knapp "
     "eineinhalbmal so vielen Sternen (29, 52, 78 oder 102), die so weit auseinander stehen wie sonst. Nur "
     "Remake-Spielstände."},
    {"opt.galaxy.shape_21_9", O, false, true, "Galaxy for 21:9", "Galaxie für 21:9",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: it fills a 21:9 window and is larger, with twice as "
     "many stars (39, 71, 106 or 139), which stand as far apart as before. Turns take longer. Remake saves only.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: Sie füllt ein 21:9-Fenster und ist größer, mit "
     "doppelt so vielen Sternen (39, 71, 106 oder 139), die so weit auseinander stehen wie sonst. Spielzüge dauern "
     "länger. Nur Remake-Spielstände."},
    {"opt.galaxy.shape_32_9", O, false, true, "Galaxy for 32:9", "Galaxie für 32:9",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: it fills a 32:9 window and is larger, with three times "
     "as many stars (61, 110, 165 or 217), which stand as far apart as before. A long galaxy: with few empires many "
     "have only one neighbour. Turns take longer. Remake saves only.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: Sie füllt ein 32:9-Fenster und ist größer, mit "
     "dreimal so vielen Sternen (61, 110, 165 oder 217), die so weit auseinander stehen wie sonst. Eine lange Galaxie: "
     "Bei wenigen Reichen haben viele nur einen Nachbarn. Spielzüge dauern länger. Nur Remake-Spielstände."},
    {"opt.galaxy.smaller_planets", O, false, true, "Smaller planets", "Kleinere Planeten",
     "1.31: chance decides how large a planet is. Option: smaller on average.",
     "1.31: Wie groß ein Planet ist, bestimmt der Zufall. Option: im Mittel kleiner."},
    {"opt.galaxy.star_cluster", O, false, true, "Dense star cluster", "Dichter Sternhaufen",
     "1.31: every galaxy size has its own map. Option: the stars of the chosen size stand closer together, on the map "
     "of the next smaller size. No effect on a small galaxy.",
     "1.31: Jede Galaxiegröße hat ihre eigene Karte. Option: Die Sterne der gewählten Größe stehen dichter, auf der "
     "Karte der nächstkleineren Größe. Keine Wirkung auf eine kleine Galaxie."},
    {"opt.galaxy.three_quarter_stars", O, false, true, "Three quarters of the stars", "Drei Viertel der Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: three quarters of them (15, 27, 40, 53) on a "
     "map of the same size.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: drei Viertel davon (15, 27, 40, 53) "
     "auf einer gleich großen Karte."},
    {"opt.galaxy.three_quarters_more_stars", O, false, true, "One and three quarter times the stars",
     "Eindreiviertelmal so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: three quarters more (35, 63, 94, 124) on a "
     "map 1.3 times as wide and high. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: drei Viertel mehr (35, 63, 94, 124) "
     "auf einer 1,3-mal so breiten und hohen Karte. Nur Remake-Spielstände."},
    {"opt.galaxy.triple_stars", O, false, true, "Three times the stars", "Dreimal so viele Sterne",
     "1.31: a galaxy has 20, 36, 54 or 71 stars (small to huge). Option: three times as many (60, 108, 162, 213) on a "
     "map 1.8 times as wide and high. Turns take longer. Remake saves only.",
     "1.31: Eine Galaxie hat 20, 36, 54 oder 71 Sterne (klein bis riesig). Option: dreimal so viele (60, 108, 162, "
     "213) auf einer 1,8-mal so breiten und hohen Karte. Spielzüge dauern länger. Nur Remake-Spielstände."},
    {"opt.galaxy.very_rare_planets", O, false, true, "Very few planets", "Sehr wenige Planeten",
     "1.31: chance decides how many planets a star has. Option: about 40 % as many. Every home system has at least "
     "two.",
     "1.31: Wie viele Planeten ein Stern hat, bestimmt der Zufall. Option: etwa 40 % davon. Jedes Heimatsystem hat "
     "mindestens zwei."},
    {"opt.galaxy.very_rare_space_monsters", O, false, true, "Space monsters very rare", "Weltraummonster sehr selten",
     "1.31: size and difficulty decide how many space monsters there are. Option: about one of seven. Orion keeps its "
     "guardian.",
     "1.31: Größe und Schwierigkeit bestimmen, wie viele Weltraummonster es gibt. Option: etwa eines von sieben. Orion "
     "behält seinen Wächter."},
    {"opt.galaxy.very_rare_specials", O, false, true, "Special finds very rare", "Besondere Funde sehr selten",
     "1.31: about one system in three holds something special. Option: about one in thirty.",
     "1.31: Etwa jedes dritte System birgt etwas Besonderes. Option: etwa jedes dreißigste."},
    // The wide galaxies as they were made until 2026-12-26 (sim::earlier_shape): in no list, for games and campaigns.
    {"opt.galaxy.wide", O, false, true, "Galaxy for 16:9, few stars", "Galaxie für 16:9, wenige Sterne",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: the wide galaxy of earlier versions, wider and lower "
     "with the original's number of stars. No longer offered; games and campaigns that began with it keep it.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: die breite Galaxie früherer Versionen, breiter "
     "und niedriger mit der Sternenzahl des Originals. Sie steht nicht mehr zur Wahl; Spiele und Kampagnen, die mit "
     "ihr begannen, behalten sie."},
    {"opt.galaxy.wide_21_9", O, false, true, "Galaxy for 21:9, few stars", "Galaxie für 21:9, wenige Sterne",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: the wide galaxy of earlier versions, wider and lower "
     "with the original's number of stars. No longer offered; games and campaigns that began with it keep it.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: die breite Galaxie früherer Versionen, breiter "
     "und niedriger mit der Sternenzahl des Originals. Sie steht nicht mehr zur Wahl; Spiele und Kampagnen, die mit "
     "ihr begannen, behalten sie."},
    {"opt.galaxy.wide_32_9", O, false, true, "Galaxy for 32:9, few stars", "Galaxie für 32:9, wenige Sterne",
     "1.31: every galaxy has the shape of a 4:3 screen. Option: the wide galaxy of earlier versions, wider and lower "
     "with the original's number of stars. No longer offered; games and campaigns that began with it keep it.",
     "1.31: Jede Galaxie hat die Form eines 4:3-Bildschirms. Option: die breite Galaxie früherer Versionen, breiter "
     "und niedriger mit der Sternenzahl des Originals. Sie steht nicht mehr zur Wahl; Spiele und Kampagnen, die mit "
     "ihr begannen, behalten sie."},
    {"opt.newgame.post_warp_start", O, false, true, "Start with more technologies", "Start mit mehr Technologien",
     "1.31: at an average start you know six research fields. Option: every empire then also knows the technologies "
     "that cost up to 250 research points, all but one. The other start levels stay as they are.",
     "1.31: Bei einem durchschnittlichen Start kennst du sechs Forschungsgebiete. Option: Jedes Reich kennt dann auch "
     "die Technologien, die bis zu 250 Forschungspunkte kosten, bis auf eine. Die anderen Startstufen bleiben, "
     "wie sie sind."},
    {"opt.newgame.race_picks_0", O, false, true, "Picks for your own race: 0", "Picks für das eigene Volk: 0",
     "1.31: a race you put together has 10 picks. Option: it has 0. Weak sides still give at most 10 back. The score "
     "counts as with 10 picks: each of them unspent adds 10 %, spending more costs nothing. Ready-made races and "
     "computer players stay as they are. In a campaign its author sets the number.",
     "1.31: Ein selbst zusammengestelltes Volk hat 10 Picks. Option: Es hat 0. Schwächen bringen weiter höchstens "
     "10 zurück. Die Wertung zählt wie mit 10 Picks: Jeder davon, der übrig bleibt, bringt 10 %, mehr ausgeben "
     "kostet nichts. Fertige Völker und Computergegner bleiben, wie sie sind. In einer Kampagne legt ihr Autor die "
     "Zahl fest."},
    {"opt.newgame.race_picks_15", O, false, true, "Picks for your own race: 15", "Picks für das eigene Volk: 15",
     "1.31: a race you put together has 10 picks. Option: it has 15. Weak sides still give at most 10 back. The score "
     "counts as with 10 picks: each of them unspent adds 10 %, spending more costs nothing. Ready-made races and "
     "computer players stay as they are. In a campaign its author sets the number.",
     "1.31: Ein selbst zusammengestelltes Volk hat 10 Picks. Option: Es hat 15. Schwächen bringen weiter höchstens "
     "10 zurück. Die Wertung zählt wie mit 10 Picks: Jeder davon, der übrig bleibt, bringt 10 %, mehr ausgeben "
     "kostet nichts. Fertige Völker und Computergegner bleiben, wie sie sind. In einer Kampagne legt ihr Autor die "
     "Zahl fest."},
    {"opt.newgame.race_picks_20", O, false, true, "Picks for your own race: 20", "Picks für das eigene Volk: 20",
     "1.31: a race you put together has 10 picks. Option: it has 20. Weak sides still give at most 10 back. The score "
     "counts as with 10 picks: each of them unspent adds 10 %, spending more costs nothing. Ready-made races and "
     "computer players stay as they are. In a campaign its author sets the number.",
     "1.31: Ein selbst zusammengestelltes Volk hat 10 Picks. Option: Es hat 20. Schwächen bringen weiter höchstens "
     "10 zurück. Die Wertung zählt wie mit 10 Picks: Jeder davon, der übrig bleibt, bringt 10 %, mehr ausgeben "
     "kostet nichts. Fertige Völker und Computergegner bleiben, wie sie sind. In einer Kampagne legt ihr Autor die "
     "Zahl fest."},
    {"opt.newgame.race_picks_25", O, false, true, "Picks for your own race: 25", "Picks für das eigene Volk: 25",
     "1.31: a race you put together has 10 picks. Option: it has 25. Weak sides still give at most 10 back. The score "
     "counts as with 10 picks: each of them unspent adds 10 %, spending more costs nothing. Ready-made races and "
     "computer players stay as they are. In a campaign its author sets the number.",
     "1.31: Ein selbst zusammengestelltes Volk hat 10 Picks. Option: Es hat 25. Schwächen bringen weiter höchstens "
     "10 zurück. Die Wertung zählt wie mit 10 Picks: Jeder davon, der übrig bleibt, bringt 10 %, mehr ausgeben "
     "kostet nichts. Fertige Völker und Computergegner bleiben, wie sie sind. In einer Kampagne legt ihr Autor die "
     "Zahl fest."},
    {"opt.newgame.race_picks_30", O, false, true, "Picks for your own race: 30", "Picks für das eigene Volk: 30",
     "1.31: a race you put together has 10 picks. Option: it has 30. Weak sides still give at most 10 back. The score "
     "counts as with 10 picks: each of them unspent adds 10 %, spending more costs nothing. Ready-made races and "
     "computer players stay as they are. In a campaign its author sets the number.",
     "1.31: Ein selbst zusammengestelltes Volk hat 10 Picks. Option: Es hat 30. Schwächen bringen weiter höchstens "
     "10 zurück. Die Wertung zählt wie mit 10 Picks: Jeder davon, der übrig bleibt, bringt 10 %, mehr ausgeben "
     "kostet nichts. Fertige Völker und Computergegner bleiben, wie sie sind. In einer Kampagne legt ihr Autor die "
     "Zahl fest."},
    {"opt.newgame.race_picks_5", O, false, true, "Picks for your own race: 5", "Picks für das eigene Volk: 5",
     "1.31: a race you put together has 10 picks. Option: it has 5. Weak sides still give at most 10 back. The score "
     "counts as with 10 picks: each of them unspent adds 10 %, spending more costs nothing. Ready-made races and "
     "computer players stay as they are. In a campaign its author sets the number.",
     "1.31: Ein selbst zusammengestelltes Volk hat 10 Picks. Option: Es hat 5. Schwächen bringen weiter höchstens "
     "10 zurück. Die Wertung zählt wie mit 10 Picks: Jeder davon, der übrig bleibt, bringt 10 %, mehr ausgeben "
     "kostet nichts. Fertige Völker und Computergegner bleiben, wie sie sind. In einer Kampagne legt ihr Autor die "
     "Zahl fest."},
    {"opt.newgame.room_for_ships", O, true, true, "Room for more ships in large games",
     "Platz für mehr Schiffe in großen Spielen",
     "1.31: all empires together have at most 500 ships and 250 colonies, and the last free places go to you first. "
     "Option: a new game with 72 stars or more, more than 256 planets, a wide galaxy or more than 8 empires has room "
     "for 2000 ships and a "
     "colony on every planet, and the last places go to all empires in turn. So have some smaller galaxies with more "
     "stars than the original's (25, 35, 45 or 67). All others stay as they are. Remake saves only.",
     "1.31: Alle Reiche zusammen haben höchstens 500 Schiffe und 250 Kolonien, und die letzten freien Plätze bekommst "
     "zuerst du. Option: Ein neues Spiel ab 72 Sternen, mit mehr als 256 Planeten, mit breiter Galaxie oder mehr als 8 "
     "Reichen hat Platz für "
     "2.000 Schiffe und eine Kolonie auf jedem Planeten, und die letzten Plätze gehen reihum an alle Reiche. So auch "
     "manche kleinere Galaxie mit mehr Sternen als im Original (25, 35, 45 oder 67). Alle anderen bleiben, wie sie "
     "sind. Nur Remake-Spielstände."},
    {"opt.research.dearer_late_fields", O, false, true, "Late technologies cost more", "Teurere späte Technologien",
     "1.31: the last field of a branch can be researched again and again, for 15,000 points and 10,000 more each time. "
     "Option: every level costs 10,000 more, so 25,000 for the first, for every empire. Late games get longer.",
     "1.31: Das letzte Gebiet eines Zweigs lässt sich immer wieder erforschen, für 15.000 Punkte und jedes Mal 10.000 "
     "mehr. Option: Jede Stufe kostet 10.000 mehr, die erste also 25.000, bei jedem Reich. Späte Spiele dauern "
     "länger."},
    {"opt.research.keep_surplus", O, false, true, "Surplus research is kept", "Überschüssige Forschung bleibt",
     "1.31: a breakthrough uses up all collected research points, also those beyond the cost of the field. Option: "
     "these "
     "count for the next field, for every empire. Still at most one breakthrough a turn. Among the fields within "
     "reach, computer players prefer one that is nearly paid.",
     "1.31: Ein Durchbruch verbraucht alle gesammelten Forschungspunkte, auch die über den Kosten des Gebiets. Option: "
     "Diese zählen für das nächste Gebiet, bei jedem Reich. Weiter höchstens ein Durchbruch je Spielzug. Unter den "
     "Gebieten in Reichweite bevorzugen Computergegner eines, das fast bezahlt ist."},
    {"opt.research.repeat_each_tech", O, false, true, "Every technology of a field: full price",
     "Alle Technologien: voller Preis",
     "1.31: a race gets one technology of a field and can no longer research the others. Option: the field stays open "
     "until the race has all of them. Every breakthrough gives one, then you choose anew. Each costs as much as the "
     "whole field. "
     "A race that cannot choose gets the next one at random. Races that get everything at once and the six start "
     "fields "
     "stay as they are.",
     "1.31: Ein Volk bekommt eine Technologie eines Gebiets und kann die anderen nicht mehr erforschen. Option: Das "
     "Gebiet bleibt offen, bis das Volk alle hat. Jeder Durchbruch gibt eine, danach wählst du neu. Jede kostet so "
     "viel wie das ganze Gebiet. "
     "Ein Volk, das nicht wählen kann, bekommt die nächste durch das Los. Völker, die alles auf einmal bekommen, und "
     "die sechs Startgebiete bleiben, wie sie sind."},
    {"opt.research.repeat_each_tech_half", O, false, true, "Every technology of a field: half price",
     "Alle Technologien: halber Preis",
     "1.31: a race gets one technology of a field and can no longer research the others. Option: the field stays open "
     "until the race has all of them. Every breakthrough gives one, then you choose anew. The first costs as much as "
     "the whole field, every further one half of it. "
     "A race that cannot choose gets the next one at random. Races that get everything at once and the six start "
     "fields "
     "stay as they are.",
     "1.31: Ein Volk bekommt eine Technologie eines Gebiets und kann die anderen nicht mehr erforschen. Option: Das "
     "Gebiet bleibt offen, bis das Volk alle hat. Jeder Durchbruch gibt eine, danach wählst du neu. Die erste kostet "
     "so viel wie das ganze Gebiet, jede weitere die Hälfte. "
     "Ein Volk, das nicht wählen kann, bekommt die nächste durch das Los. Völker, die alles auf einmal bekommen, und "
     "die sechs Startgebiete bleiben, wie sie sind."},
    {"opt.tech.cloak_expires_for_all_players", O, false, true, "Cloaking wears off for every player",
     "Tarnung lässt für jeden Spieler nach",
     "1.31: with ship initiative on, a cloak wears off (and comes back) only for the first player. Option: for every "
     "player.",
     "1.31: Mit Schiffsinitiative lässt eine Tarnung nur beim ersten Spieler nach (und kehrt nur bei ihm zurück). "
     "Option: bei jedem Spieler."},
    {"opt.turn.beaten_at_once", O, true, true, "Beaten in the same turn", "Sofort besiegt",
     "1.31: an empire without a colony leaves the game after the battles of a turn. If a star explodes or people rise "
     "later in that turn and it loses its last colony, it stays in for one more turn. Option: it is out at "
     "once, unless a colony ship of its own can settle where it is.",
     "1.31: Ein Reich ohne Kolonie scheidet nach den Kämpfen eines Spielzugs aus. Explodiert danach ein Stern oder "
     "gibt es einen Aufstand und es verliert so die letzte Kolonie, bleibt es noch einen Spielzug dabei. "
     "Option: Es scheidet sofort aus, außer ein eigenes Kolonieschiff kann dort siedeln, wo es ist."},
    {"opt.ui.refit_price_shown", O, true, true, "Refit price in the choice", "Preis des Umrüstens in der Auswahl",
     "1.31: the two windows of a refit show the price of a new ship. What the refit itself costs stands only in the "
     "build queue afterwards. Option: the choice of the design and the design screen of a refit name that price.",
     "1.31: Die zwei Fenster des Umrüstens zeigen den Preis eines neuen Schiffs. Was das Umrüsten selbst kostet, steht "
     "erst danach in der Bauliste. Option: Die Auswahl des Entwurfs und der Entwurfsbildschirm des Umrüstens nennen "
     "diesen Preis."},
    {"opt.view.cloaked_ships_stay_hidden", O, false, true, "Cloaked ships stay hidden on the map",
     "Getarnte Schiffe bleiben auf der Karte verborgen",
     "1.31: cloaked ships can be seen on the galaxy map as if they were not. Option: they stay hidden.",
     "1.31: Getarnte Schiffe können auf der Sternenkarte zu sehen sein, als wären sie es nicht. Option: Sie bleiben "
     "verborgen."},
});

// Fixes that are not in the Remake's "Recommended" for now, each with its reason. The register's check reads this list
// too (scripts/ci/check_fix_register.py).
constexpr std::array<std::string_view, 6> kHeldBack{
    "fix.ai.ships_on_order",            // the computer players end with a third fewer warships (#1737)
    "fix.colony.foreign_outpost_safe",  // it changes the game: the owner's decision (#1062)
    "fix.colony.garrison_limit",        // the computer players ended with fewer colonies in our test games (#773)
    "fix.combat.bombing_loads",         // bombing gets twice as strong for everybody (#835)
    "fix.events.monster_leaves_once",   // monsters become far more dangerous, and nobody has tried how much (#826)
    "fix.invaders.home_fighters",       // the last battle gets harder: the owner's decision (#739)
};

// Repairs of what only Classic does; the Remake has nothing to repair there. The register's check reads this list too.
constexpr std::array<std::string_view, 1> kClassicOnly{
    "fix.events.arrival_without_zoom",  // the zoom of the Remake's map never reaches the rules (#1150, #1233)
};

// The rules with more than two ways.
constexpr std::array<RuleChoice::Way, 3> kBlackHoleWays{
    {{"", "original", "Original"},
     {"opt.combat.black_holes_all_lost", "both", "beide"},
     {"opt.combat.black_holes_defender_lost", "defender", "Verteidiger"}}};
// A click goes from the original to the stronger ones and through the weaker ones back.
constexpr std::array<RuleChoice::Way, 5> kDistanceWays{
    {{"", "normal", "normal"},
     {"opt.combat.distance_counts_more", "strong", "stark"},
     {"opt.combat.distance_counts_much_more", "very strong", "sehr stark"},
     {"opt.combat.distance_counts_much_less", "very weak", "sehr schwach"},
     {"opt.combat.distance_counts_less", "weak", "schwach"}}};
constexpr std::array<RuleChoice::Way, 3> kEachTechWays{
    {{"", "off", "aus"},
     {"opt.research.repeat_each_tech", "full price", "voller Preis"},
     {"opt.research.repeat_each_tech_half", "half price", "halber Preis"}}};
// A click goes from the original's 10 up to 30, then to the small budgets.
constexpr std::array<RuleChoice::Way, 7> kRacePickWays{{{"", "10", "10"},
                                                        {"opt.newgame.race_picks_15", "15", "15"},
                                                        {"opt.newgame.race_picks_20", "20", "20"},
                                                        {"opt.newgame.race_picks_25", "25", "25"},
                                                        {"opt.newgame.race_picks_30", "30", "30"},
                                                        {"opt.newgame.race_picks_0", "0", "0"},
                                                        {"opt.newgame.race_picks_5", "5", "5"}}};
constexpr std::array<RuleChoice, 4> kChoices{{
    {"Two ships in each other's black hole", "Zwei Schiffe im Schwarzen Loch des anderen",
     "Two ships hold each other in black holes, and both are due in the same round. Original: the attacker's ship is "
     "lost and the defender's is free (at the invaders' home the other way round). Both: both are lost. Defender: his "
     "ship is lost and the attacker's is free. Not in computed battles. Click for the next way.",
     "Zwei Schiffe halten einander in Schwarzen Löchern, und beide sind in derselben Runde fällig. Original: Der "
     "Angreifer verliert sein Schiff, das des Verteidigers ist frei (in der Heimat der Invasoren umgekehrt). Beide: "
     "Beide gehen verloren. Verteidiger: Er verliert sein Schiff, das des Angreifers ist frei. Nicht in berechneten "
     "Kämpfen. Ein Klick wählt die nächste Möglichkeit.",
     kBlackHoleWays},
    {"Effect of distance in battles", "Einfluss der Entfernung im Kampf",
     "How much the distance lowers the chance of beams to hit in a battle on the battle screen, for both sides. "
     "Normal: "
     "as in the original. Weak and very weak: two thirds or one third of that. Strong: an attack far above the defence "
     "can miss from far away, too. Very strong: every step away costs a quarter more on top. Close by nothing changes, "
     "5 of 100 shots always hit. Computed battles know no distance: there it does nothing. Click for the next step.",
     "Wie stark die Entfernung im Kampf auf dem Kampfbildschirm die Trefferchance von Strahlen senkt, für beide "
     "Seiten. "
     "Normal: wie im Original. Schwach und sehr schwach: zwei oder ein Drittel davon. Stark: Aus der Ferne kann auch "
     "ein weit überlegener Angriff danebengehen. Sehr stark: Jeder Schritt weg kostet noch ein Viertel mehr. Aus der "
     "Nähe bleibt alles gleich, 5 von 100 Schüssen treffen immer. Berechnete Kämpfe kennen keine Entfernung, dort "
     "wirkt es nicht. Ein Klick wählt die nächste Stufe.",
     kDistanceWays},
    {"Every technology of a field", "Alle Technologien eines Gebiets",
     "Off, as in the original: a race gets one technology of a field and can no longer research the others. Full "
     "price or half price: "
     "the field stays open until the race has all of them. Every breakthrough gives one, then you choose anew. The "
     "first "
     "costs as much as the whole field, every further one the same or half of it. A race that cannot choose gets the "
     "next one at random. Races that get everything at once stay as they are. Click for the next way.",
     "Aus, wie im Original: Ein Volk bekommt eine Technologie eines Gebiets und kann die anderen nicht mehr "
     "erforschen. Voller "
     "oder "
     "halber Preis: Das Gebiet bleibt offen, bis das Volk alle hat. Jeder Durchbruch gibt eine, danach wählst du neu. "
     "Die erste kostet so viel wie das ganze Gebiet, jede weitere gleich viel oder die Hälfte. Ein Volk, das nicht "
     "wählen kann, bekommt die nächste durch das Los. Völker, die alles auf einmal bekommen, bleiben, wie sie sind. "
     "Ein Klick wählt die nächste Möglichkeit.",
     kEachTechWays},
    {"Picks for your own race", "Picks für das eigene Volk",
     "How many picks you have when you put your own race together. Original: 10. With another number the score counts "
     "as with 10: each of those 10 picks left over adds 10 %, spending more costs nothing. Weak sides still give at "
     "most 10 back. Ready-made races and computer players stay as they are; in a campaign its author sets the number. "
     "Click for the next number.",
     "Wie viele Picks du hast, wenn du dein eigenes Volk zusammenstellst. Original: 10. Mit einer anderen Zahl zählt "
     "die Wertung wie mit 10: Jeder dieser 10 Picks, der übrig bleibt, bringt 10 %, mehr ausgeben kostet nichts. "
     "Schwächen bringen weiter höchstens 10 zurück. Fertige Völker und Computergegner bleiben, wie sie sind. In "
     "einer Kampagne legt ihr Autor die Zahl fest. Ein Klick wählt die nächste Zahl.",
     kRacePickWays},
}};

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

std::span<const std::string_view> network_needs() noexcept {
    static constexpr std::array<std::string_view, 7> kNeeded{
        "fix.combat.explosion_draws", "fix.combat.screen_independent_rules",
        "fix.design.own_prices",      "fix.design.refit_value",
        "fix.economy.job_memory",     "fix.invaders.tables_in_save",
        "fix.turn.order_of_people",
    };
    return kNeeded;
}

bool classic_only(std::string_view id) noexcept {
    return std::ranges::find(kClassicOnly, id) != kClassicOnly.end();
}

// Rules with more than two ways.
std::span<const RuleChoice> rule_choices() noexcept {
    return kChoices;
}

const RuleChoice* rule_choice_of(std::string_view id) noexcept {
    for (const RuleChoice& c : kChoices) {
        if (!id.empty() && std::ranges::find(c.ways, id, &RuleChoice::Way::id) != c.ways.end()) {
            return &c;
        }
    }
    return nullptr;
}

bool has_rule_line(const RuleOptionDef& def) noexcept {
    if (const GalaxySetting* const setting = galaxy_setting_of(def.id)) {
        return setting->steps[setting->original() == 0 ? 1 : 0].id == def.id;
    }
    const RuleChoice* const choice = rule_choice_of(def.id);
    return choice == nullptr || choice->ways[1].id == def.id;
}

std::size_t rule_choice_way(const RuleChoice& choice, const std::vector<std::string>& enabled) noexcept {
    for (std::size_t i = 1; i < choice.ways.size(); ++i) {
        if (std::ranges::find(enabled, choice.ways[i].id) != enabled.end()) {
            return i;
        }
    }
    return 0;
}

void set_rule_choice(std::vector<std::string>& enabled, const RuleChoice& choice, std::size_t way) {
    std::erase_if(enabled, [&](const std::string& id) { return rule_choice_of(id) == &choice; });
    if (way > 0 && way < choice.ways.size()) {
        enabled.emplace_back(choice.ways[way].id);
        std::ranges::sort(enabled);
    }
    OPENMOO2_LOG_DEBUG("sim", "rule options: way {} of a choice taken, {} ids enabled", way, enabled.size());
}

bool exclude_each_other(std::string_view a, std::string_view b) noexcept {
    const GalaxySetting* setting = galaxy_setting_of(a);
    const RuleChoice* choice = rule_choice_of(a);
    return a != b && ((setting != nullptr && setting == galaxy_setting_of(b)) ||
                      (choice != nullptr && choice == rule_choice_of(b)));
}

// Which options a mode offers, and which of those can be switched on.
bool available_in(const RuleOptionDef& def, RuleMode mode) noexcept {
    return mode == RuleMode::remake ? !classic_only(def.id) : def.kind == RuleOptionKind::fix;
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
    // Every id once, known, offered in the mode and implemented; the ways of one choice exclude each other.
    if (mode == RuleMode::remake) {
        std::erase_if(enabled, classic_only);
    }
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
        for (std::size_t j = 0; j < i; ++j) {
            if (exclude_each_other(enabled[j], id)) {
                return Unexpected<std::string>{
                    std::format("rule options \"{}\" and \"{}\" exclude each other", enabled[j], id)};
            }
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "rule options: {} accepted in {} mode", enabled.size(), mode_name);
    return enabled;
}

std::vector<std::string> sanitize_rule_options(std::span<const RuleOptionDef> registry, RuleMode mode,
                                               std::vector<std::string> remembered, std::size_t* dropped) {
    // What cannot be switched on any more is dropped and counted; what is for Classic only goes without a word.
    if (mode == RuleMode::remake) {
        std::erase_if(remembered, classic_only);
    }
    std::sort(remembered.begin(), remembered.end());
    remembered.erase(std::unique(remembered.begin(), remembered.end()), remembered.end());
    std::vector<std::string> kept;
    std::size_t gone = 0;
    for (std::string& id : remembered) {
        const RuleOptionDef* d = find_rule_option(registry, id);
        const bool taken = std::ranges::any_of(kept, [&](const std::string& o) { return exclude_each_other(o, id); });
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
