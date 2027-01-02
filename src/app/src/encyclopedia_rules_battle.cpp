// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The encyclopedia's pages about battles, events and the end of the game (encyclopedia_rules.hpp). Every sentence
// rests on the code that runs the rule: docs/re/combat.md, tactical-ai.md, events.md, council.md section 9.
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/rule_numbers.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/ui/info_own_pages.hpp"
#include "openmoo2/ui/score_screen.hpp"
#include "rule_writer.hpp"

namespace openmoo2::app {
namespace {

std::string technology_mark(int app) {
    return "{" + num(app) + "}";
}

// A page about what a person does in a battle, in a game that works out all of them (#2817).
void only_by_hand(RuleWriter& w) {
    if (w.book().game && !w.book().game->tactical) {
        w.say(
             "In this game all battles are <rule:computed|worked out at once>; this page is about those fought by "
             "hand.",
             "In diesem Spiel werden alle Kämpfe <rule:computed|sofort berechnet>; diese Seite gilt für Kämpfe von "
             "Hand.")
            .part();
    }
}

void hitting(RuleWriter& w) {
    const sim::CombatRules& c = w.rules().combat;
    w.page("hitting", "Hit or miss", "Treffer oder nicht", "beam weapon attack defence chance distance range accuracy",
           "Strahlenwaffe Angriff Verteidigung Chance Entfernung treffen Genauigkeit");
    constexpr int kSquares = 3;  // in a range band
    const auto reach = static_cast<std::size_t>(c.reach[0]);
    const auto last_band = c.range_to_hit.size() - 1;
    for (std::size_t band = 1; band <= std::min(reach, last_band); ++band) {
        const int first = static_cast<int>(band - 1) * kSquares + 1;
        const int end = static_cast<int>(band == last_band ? reach : band) * kSquares;
        const bool open_ended = band == last_band && reach == battle_rule_defaults::reach.values[0];
        const std::string chance = num(sim::beam_chance(c.distance, 0, c.range_to_hit[band]));
        const std::string damage = num(100 + c.range_damage[band]);
        w.fact(open_ended ? "From %1 squares" : "%1 to %2 squares", open_ended ? "Ab %1 Feldern" : "%1 bis %2 Felder",
               "%3% hit, damage %4%", "%3 % treffen, Schaden %4 %", {num(first), num(end), chance, damage});
    }
    only_by_hand(w);
    w.say(
        "A beam weapon hits by its attack and the defence of its target. The table shows how many of 100 shots hit "
        "when both are equal. Each point the attack is higher makes one hit more, each point it is lower one hit less, "
        "down to 5 of 100.",
        "Bei Strahlenwaffen entscheiden der Angriff des Schützen und die Verteidigung des Ziels. Die Tabelle zeigt, "
        "wie viele von 100 Schüssen treffen, wenn beide gleich sind. Jeder Punkt, den der Angriff höher ist, bringt "
        "einen Treffer mehr, jeder Punkt weniger einen weniger, bis hinunter zu 5 von 100.");
    if (c.distance == sim::DistanceWeight::strong || c.distance == sim::DistanceWeight::very_strong) {
        w.say("In this game even the best attack makes up for the distance only by half, as its rules say.",
              "In diesem Spiel macht auch der beste Angriff die Entfernung nur zur Hälfte wett, so wollen es die "
              "Regeln.");
    }
    w.say("The better the aim, the more of its possible damage a shot does.",
          "Je besser gezielt wird, desto mehr von seinem möglichen Schaden richtet ein Schuss an.")
        .part()
        .say(
            "Attack comes from the computer, the crew, the trait {r449} and officers. Defence is 5 points for each "
            "point of speed, and crew, the trait {r448}, officers and devices add to it. A ship that cannot move any "
            "more is 20 points easier to hit; one that only stands still is not.",
            "Angriff bringen der Computer, die Mannschaft, die Eigenschaft {r449} und Offiziere. Verteidigung sind 5 "
            "Punkte je Punkt Tempo, dazu Mannschaft, die Eigenschaft {r448}, Offiziere und Geräte. Ein Schiff, das "
            "sich nicht mehr bewegen kann, ist um 20 Punkte leichter zu treffen; bloßes Stehenbleiben schadet nicht.")
        .say("{26} adds 50 points to the attack.", "{26} bringt 50 Punkte Angriff.")
        .say("{53}: of 100 shots that would hit, about 30 miss all the same.",
             "{53}: Von 100 Schüssen, die treffen würden, gehen etwa 30 trotzdem daneben.")
        .part()
        .say("{m1}: only half of the distance counts, and the damage in the table is 50 higher.",
             "{m1}: Nur die halbe Entfernung zählt, und der Schaden in der Tabelle ist um 50 höher.")
        .say(
            "{m2}: 25 points easier to hit, but twice the distance counts, and the damage in the table is 50 lower. So "
            "it does next to nothing far away.",
            "{m2}: trifft um 25 Punkte leichter, aber die Entfernung zählt doppelt, und der Schaden in der Tabelle ist "
            "um 50 niedriger. In der Ferne richtet sie also fast nichts aus.")
        .say("{m7}: three shots, each 20 points harder to hit.",
             "{m7}: drei Schüsse, jeder trifft um 20 Punkte "
             "schwerer.");
}

void damage(RuleWriter& w) {
    const sim::CombatRules& c = w.rules().combat;
    w.page("damage", "Damage, shields and armour", "Schaden, Schilde, Panzerung",
           "shield armor armour structure destroyed hit points", "Schild Panzer Struktur zerstört Trefferpunkte");
    for (std::size_t k = 1; k < c.shield_level.size(); ++k) {
        const std::string label = technology_mark(w.rules().tactical.shield_tech[k]);
        w.fact(label, label, "takes %1 off every hit", "nimmt jedem Treffer %1", {num(c.shield_level[k])});
    }
    only_by_hand(w);
    w.say(
         "A shield works twice. First it takes a fixed amount off every single hit; many weak shots can fail at that "
         "completely. What is left uses up the points of the side that was hit. Only when these are gone does the "
         "rest reach the armour, and behind it the structure, weapons and devices.",
         "Ein Schild wirkt doppelt. Zuerst nimmt er jedem einzelnen Treffer einen festen Betrag; viele schwache "
         "Schüsse scheitern schon daran ganz. Was übrig ist, verbraucht die Punkte der getroffenen Seite. Erst wenn "
         "die weg sind, trifft der Rest die Panzerung und dahinter Struktur, Waffen und Geräte.")
        .part()
        .say(
            "Each of the four sides has its own points, more on larger ships and with better shields. After every "
            "round as many points come back as 30% of one full side, shared among all damaged sides. So keep hitting "
            "the same side, and turn a fresh one to the enemy.",
            "Jede der vier Seiten hat eigene Punkte, mehr auf größeren Schiffen und mit besseren Schilden. Nach jeder "
            "Runde kommen so viele Punkte zurück, wie 30 % einer vollen Seite sind, verteilt auf alle beschädigten "
            "Seiten. Triff also immer dieselbe Seite, und dreh dem Feind eine frische zu.")
        .say("{161}: as many as a whole side has.", "{161}: so viele, wie eine ganze Seite hat.")
        .say("In a nebula shields do not work.", "In einem Nebel wirken Schilde nicht.")
        .say("{81}: this one does.", "{81}: Dieser schon.")
        .part()
        .say(
            "A damaged drive makes the ship slower, until it stands still. When the structure or the whole drive is "
            "gone, the ship is lost.",
            "Ein beschädigter Antrieb macht das Schiff langsamer, bis es steht. Ist die Struktur oder der ganze "
            "Antrieb zerstört, ist das Schiff verloren.");
}

void missiles(RuleWriter& w) {
    w.page("missiles", "Missiles and fighters", "Raketen und Jäger",
           "torpedo evade jammer point defence bay interceptor bomber",
           "Torpedo ausweichen Störsender Abwehr Hangar "
           "Bomber")
        .fact("{57}", "{57}", "+70 against missiles", "+70 gegen Raketen")
        .fact("{111}", "{111}", "+100 against missiles", "+100 gegen Raketen")
        .fact("{199}", "{199}", "+130 against missiles, the rest of the fleet +70",
              "+130 gegen Raketen, die übrige Flotte +70")
        .fact("{181}", "{181}", "20 points less for targets of your missiles",
              "20 Punkte weniger für Ziele deiner Raketen")
        .fact("{116}", "{116}", "40 points less for targets of your missiles",
              "40 Punkte weniger für Ziele deiner Raketen")
        .fact("{160}", "{160}", "70 points less for targets of your missiles",
              "70 Punkte weniger für Ziele deiner Raketen");
    only_by_hand(w);
    w.say(
         "Missiles{?t and torpedoes} need no aim: distance and attack do not count. They miss as often as the target "
         "evades: 70 points of evasion are 70 of 100 missiles. Crews, officers and devices give such points.",
         "Raketen{?t und Torpedos} brauchen kein Zielen: Entfernung und Angriff zählen nicht. Sie verfehlen so oft, "
         "wie "
         "das Ziel ausweicht: 70 Punkte Ausweichen sind 70 von 100 Raketen. Solche Punkte geben Mannschaft, "
         "Offiziere und Geräte.")
        .part()
        .say(
            "They take time to arrive. Missiles and fighters can be shot down on their way{?t, torpedoes cannot}. "
            "Weapons "
            "with {m2} fire at them by "
            "themselves when they reach the ship.",
            "Sie brauchen Zeit bis zum Ziel. Raketen und Jäger lassen sich unterwegs abschießen{?t, Torpedos nicht}. "
            "Waffen mit {m2} schießen von selbst "
            "auf sie, wenn sie das Schiff erreichen.")
        .say("{13}: every shot can stop one missile.", "{13}: Jeder Schuss kann eine Rakete aufhalten.")
        .say("{53}: of 100 missiles that would hit, about 30 miss all the same.",
             "{53}: Von 100 Raketen, die treffen würden, gehen etwa 30 trotzdem daneben.")
        .part()
        .say(
            "Fighters fly to the target, attack, come home for new ammunition and start again. If their ship is lost "
            "by then, so are they.",
            "Jäger fliegen zum Ziel, greifen an, kehren für neue Munition zurück und starten wieder. Ist ihr Schiff "
            "bis dahin verloren, sind sie es auch.");
    const sim::CombatRules& combat = w.rules().combat;
    if (combat.speed_bonus[0] == battle_rule_defaults::speed_bonus.values[0]) {
        w.say("Every better drive makes missiles and fighters faster{?t, but not torpedoes}.",
              "Jeder bessere Antrieb macht Raketen und Jäger schneller{?t, Torpedos nicht}.");
    } else if (combat.speed_bonus[0] > 0) {
        w.say("Each drive level adds %1 to missile and fighter speed{?t, with torpedoes keeping their own speed}.",
              "Jede Antriebsstufe erhöht das Tempo von Raketen und Jägern um %1{?t, Torpedos behalten ihr Tempo}.",
              {num(combat.speed_bonus[0])});
    }
}

// How many weapons of a kind (1 missiles, 2 torpedoes) take a modification, and how many there are: what the design
// screen allows a kind, and the weapon's own list (DesignEditor::allowed_mods asks for both).
struct Takers {
    int some = 0, all = 0;
};
Takers takers(const sim::DesignRules& rules, int kind, int modification) {
    sim::DesignState none;
    const sim::ShipDesign design(rules, none);
    Takers out;
    for (int weapon = 1; weapon < sim::kDesignWeapons; ++weapon) {
        const auto row = static_cast<std::size_t>(weapon);
        if (rules.weapon[row][0] > 0 && rules.weapon[row][1] == kind) {
            ++out.all;
            const bool own = ((rules.weapon_flags[row][2] >> modification) & 1) != 0;
            out.some += own && design.mod_bit_allowed(weapon, modification) ? 1 : 0;
        }
    }
    return out;
}

// What a modification of missiles and torpedoes does, with its price in the rules of the game. The data has no help
// record for most of them, so the names in its texts lead here (#2816).
void missile_modifications(RuleWriter& w) {
    constexpr int kMissiles = 1, kTorpedoes = 2;
    constexpr int kFast = 12, kGuidance = 13, kGuidanceTech = 59;  // guidance needs a technology of its own
    struct Row {
        int number;
        std::string_view english, german;
    };
    constexpr std::array<Row, 8> kRows{
        {{9, "4 warheads, each with its own damage", "4 Sprengköpfe, jeder mit eigenem Schaden"},
         {10, "the target evades only half as often", "das Ziel weicht nur halb so oft aus"},
         {11, "stands twice as many hits on its way", "hält unterwegs doppelt so viel aus"},
         {kFast, {}, {}},
         {13, "strikes the drive, past the armour", "trifft den Antrieb, an der Panzerung vorbei"},
         {14, "damage +50%", "Schaden +50 %"},
         {8, "strikes all four shield sides", "trifft alle vier Schildseiten"},
         {5, "loses no damage on its way", "verliert unterwegs keinen Schaden"}}};
    w.page("missile-modifications", "Modifications of missiles", "Umbauten von Raketen",
           "torpedo warheads armoured faster rebuild", "Torpedo Sprengköpfe Modifikation gepanzert schneller");
    const bool same_name = w.book().modification(kGuidance) == w.book().technology(kGuidanceTech);  // in German
    std::string missiles, torpedoes, single;  // the names of those each kind takes
    const auto add = [](std::string& list, int number) { list += (list.empty() ? "{m" : ", {m") + num(number) + "}"; };
    for (const Row& row : kRows) {
        const Takers by_missiles = takers(w.rules().design, kMissiles, row.number);
        const Takers by_torpedoes =
            w.torpedoes() ? takers(w.rules().design, kTorpedoes, row.number) : Takers{};  // unknown: none is named
        if (row.number == kGuidance && !w.shown({kGuidanceTech})) {
            continue;
        }
        if (by_missiles.some + by_torpedoes.some == 0) {
            continue;
        }
        if (by_missiles.some > 0) {
            add(missiles, row.number);
        }
        if (by_torpedoes.some > 0) {
            add(by_torpedoes.some == by_torpedoes.all ? torpedoes : single, row.number);
        }
        const auto& price = w.rules().design.weapon_mod[static_cast<std::size_t>(row.number)];  // cost and space
        const std::string label = "{m" + num(row.number) + "}";
        const std::string speed = num(w.rules().combat.missile_speed[3]);
        const std::string english = row.number == kFast ? speed + " squares faster" : std::string{row.english};
        const std::string german = row.number == kFast ? speed + " Felder schneller" : std::string{row.german};
        w.found_by_modification(row.number);
        if (price[1] == price[2]) {
            w.fact(label, label, english + "; cost and space %1%", german + "; Kosten und Platz %1 %",
                   {signed_num(price[1])});
        } else {
            w.fact(label, label, english + "; cost %1%, space %2%", german + "; Kosten %1 %, Platz %2 %",
                   {signed_num(price[1]), signed_num(price[2])});
        }
    }
    if (w.book().game && !w.book().game->tactical) {
        w.say("In this game ships are designed by themselves, without modifications of yours.",
              "In diesem Spiel werden Schiffe von selbst entworfen, ohne Umbauten von dir.")
            .part();
    }
    w.say(
        "On the design screen missiles{?t and torpedoes} can be modified. The table shows what each "
        "modification does, and by how much it makes the weapon dearer and larger. Several can be "
        "combined.",
        "Auf dem Entwurfsbildschirm lassen sich Raketen{?t und Torpedos} umbauen. Die Tabelle zeigt, was "
        "jeder Umbau tut und um wie viel er die Waffe teurer und größer macht. Mehrere lassen sich "
        "verbinden.");
    if (!missiles.empty()) {
        w.say("Missiles take " + missiles + ".", "Raketen nehmen " + missiles + ".");
    }
    if (!torpedoes.empty()) {
        w.say("Torpedoes take " + torpedoes + ".", "Torpedos nehmen " + torpedoes + ".");
    }
    if (!single.empty()) {
        w.say("Only some torpedoes take " + single + ".", "Nur manche Torpedos nehmen " + single + ".");
    }
    w.part()
        .say(
            "Most are offered only when you have researched one or two fields further in the branch of the "
            "weapon. So older missiles have more of them than new ones.",
            "Die meisten gibt es erst, wenn du im Zweig der Waffe ein oder zwei Gebiete weiter geforscht "
            "hast. Ältere Raketen haben daher mehr davon als neue.")
        .say(same_name ? "{m13} needs a technology of its own, which has the same name."
                       : "{m13} needs the technology {59}.",
             same_name ? "{m13} braucht eine eigene Technologie, die genauso heißt."
                       : "{m13} braucht die Technologie {59}.")
        .part()
        .say(
            "The warheads separate only at the target: shot down on the way, all four are lost with one "
            "missile. How missiles work at all stands on the page <rule:missiles>.",
            "Die Sprengköpfe trennen sich erst am Ziel: Wird die Rakete unterwegs abgeschossen, sind alle "
            "vier verloren. Wie Raketen überhaupt wirken, steht auf der Seite <rule:missiles>.");
}

void retreat(RuleWriter& w) {
    w.page("retreat", "Order of a battle and retreat", "Ablauf und Rückzug", "flee initiative turn withdraw rounds end",
           "Flucht fliehen Initiative Reihenfolge zurückziehen Runden Ende Kampf");
    only_by_hand(w);
    if (w.on(sim::kShipInitiativeRule)) {
        w.say(
            "In every round the ships of both sides act one after the other, by their initiative: speed plus a tenth "
            "of the attack.",
            "In jeder Runde handeln die Schiffe beider Seiten nacheinander, nach ihrer Initiative: Tempo plus ein "
            "Zehntel des Angriffs.");
    } else {
        w.say("In every round first all ships of the attacker act, then all ships of the defender.",
              "In jeder Runde handeln zuerst alle Schiffe des Angreifers, dann alle des Verteidigers.");
    }
    w.say("If nobody has won after 50 rounds, the attacker has to withdraw.",
          "Hat nach 50 Runden niemand gewonnen, muss sich der Angreifer zurückziehen.")
        .part()
        .say(
            "A ship ordered to retreat leaves at the beginning of its next turn. Until then it can still be hit. A "
            "ship that cannot move cannot get away.",
            "Ein Schiff, das sich zurückziehen soll, verschwindet zu Beginn seines nächsten Zugs. Bis dahin kann es "
            "noch getroffen werden. Ein Schiff, das sich nicht bewegen kann, entkommt nicht.")
        .say("{196}: as long as an enemy has it in the battle, your ships cannot retreat.",
             "{196}: Solange ein Feind sie im Kampf hat, können sich deine Schiffe nicht zurückziehen.")
        .part()
        .say(
            "After the battle the losers fly to the nearest colony of their empire. Those who cannot reach one are "
            "lost. While hyperspace is disturbed, all who withdraw are lost, except with the trait {r472}.",
            "Nach dem Kampf fliegen die Verlierer zur nächsten Kolonie ihres Reichs. Wer keine erreicht, ist "
            "verloren. Ist der Hyperraum gestört, ist jeder verloren, der sich zurückzieht, außer mit der "
            "Eigenschaft {r472}.")
        .say(
            "Colony ships, outpost ships and troop ships without a warship cannot flee: they are all destroyed, unless "
            "the battle was about a colony that still stands.",
            "Kolonie-, Außenposten- und Truppenschiffe ohne Kriegsschiff können nicht fliehen: Sie werden alle "
            "zerstört, außer wenn es um eine Kolonie ging, die noch steht.")
        .say("Beaten ships may stay only if their empire has a colony or an outpost at the star that was not attacked.",
             "Geschlagene Schiffe bleiben nur, wenn ihr Reich bei dem Stern eine Kolonie oder einen Außenposten hat, "
             "um den nicht gekämpft wurde.");
    if (!w.on("fix.combat.lost_colony_retreat")) {
        w.say("In this game one that the battle destroyed still counts for that.",
              "In diesem Spiel zählt dafür auch eine, die der Kampf zerstört hat.");
    }
}

void boarding(RuleWriter& w) {
    w.page("boarding", "Boarding a ship", "Ein Schiff entern", "marines capture raid board take",
           "Marines Soldaten erobern kapern überfallen entern");
    only_by_hand(w);
    w.say(
         "With BOARD a ship sends up to half of its marines to an enemy ship that is at most 3 squares away and cannot "
         "move any more. That works once a turn.",
         "Beim Entern schickt ein Schiff bis zur Hälfte seiner Marines auf ein feindliches Schiff, das höchstens 3 "
         "Felder entfernt ist und sich nicht mehr bewegen kann. Das geht einmal je Zug.")
        .say(
            "{190}: 12 squares are near enough, and the target may move, but then its shield on that side must be "
            "down.",
            "{190}: 12 Felder sind nah genug, und das Ziel darf sich bewegen, aber dann muss sein Schild auf dieser "
            "Seite weg sein.")
        .say("{45} on the target: only a third of the marines arrive that way.",
             "{45} auf dem Ziel: So kommt nur ein Drittel der Marines an.")
        .say("{81} on the target: nobody arrives that way.", "{81} auf dem Ziel: So kommt niemand an.")
        .part()
        .say(
            "You choose what they do. A raid destroys devices and weapons; most of the marines come back. A capture is "
            "a fight to the end: in each round both sides throw 1 to 100 and add their strength, and the lower one "
            "is hit, on a tie both. If yours are left, the ship is yours, provided you win the battle.",
            "Du wählst, was sie tun. Ein Überfall zerstört Geräte und Waffen; die meisten Marines kommen zurück. Eine "
            "Eroberung geht bis zum Ende: In jeder Runde würfeln beide Seiten 1 bis 100 und zählen ihre Stärke dazu, "
            "und wer weniger hat, wird getroffen, bei Gleichstand beide. Bleiben deine übrig, gehört das Schiff "
            "dir, wenn du den Kampf gewinnst.")
        .say("{150} on the target: in half of the cases it blows itself up instead.",
             "{150} auf dem Ziel: In der Hälfte der Fälle sprengt es sich stattdessen selbst.")
        .say("The strength is that of <rule:ground|ground troops>.",
             "Die Stärke ist die von "
             "<rule:ground|Bodentruppen>.");
    const std::string crew = signed_num(w.rules().crew.back()[3]);  // of the best crew
    if (w.on("fix.combat.capture_crew")) {
        w.say("<rule:crews|Experienced crews> add up to %1.", "<rule:crews|Erfahrene Mannschaften> bringen bis zu %1.",
              {crew});
    } else {
        w.say("In a raid <rule:crews|experienced crews> add up to %1, in a capture nothing.",
              "Bei einem Überfall bringen <rule:crews|erfahrene Mannschaften> bis zu %1, bei einer Eroberung nichts.",
              {crew});
    }
    w.say("{159}: the defenders get +20.", "{159}: Die Verteidiger bekommen +20.");
    if (w.on("fix.combat.captured_ship_rests") || w.on(sim::kShipInitiativeRule)) {
        w.say("A captured ship rests until the battle is over; only with the trait {r468} can you use it at once.",
              "Ein erobertes Schiff ruht, bis der Kampf vorbei ist; nur mit der Eigenschaft {r468} kannst du es sofort "
              "einsetzen.");
    }
    w.part().say("Scrap a captured ship at one of your colonies: it can teach you technologies you do not have.",
                 "Verschrotte ein erobertes Schiff bei einer deiner Kolonien: Es kann dir Technologien bringen, die du "
                 "nicht hast.");
}

void bombing(RuleWriter& w) {
    // The planetary shields in the order of the table: buildings 28, 23, 24.
    constexpr std::array<int, 3> kShields{134, 129, 130};
    w.page("bombing", "Bombing a colony", "Eine Kolonie bombardieren", "bomb bombard planet shield biological outpost",
           "Bombe Bomben Planet Schild biologisch Außenposten");
    for (std::size_t k = 0; k < kShields.size(); ++k) {
        const std::string label = technology_mark(kShields[k]);
        w.fact(label, label, "takes %1 off every hit", "nimmt jedem Treffer %1",
               {num(w.rules().tactical.planet_shield[k])});
    }
    w.say(
         "Whoever wins the battle at a colony may bomb it in every turn he stays. The defence buildings that still "
         "stand "
         "are hit first. After that chance decides what a hit destroys: a building, a ground unit, the production in "
         "work or an inhabitant.",
         "Wer den Kampf bei einer Kolonie gewinnt, darf sie in jedem Spielzug bombardieren, den er bleibt. Zuerst "
         "werden die Abwehranlagen getroffen, die noch stehen. Danach entscheidet der Zufall, was ein Treffer "
         "zerstört: ein Gebäude, eine Bodentruppe, die laufende Produktion oder einen Einwohner.")
        .say(
            "Bombs kill the last inhabitant only when nothing else is left. Then the colony is gone, and the planet is "
            "free.",
            "Bomben töten den letzten Einwohner erst, wenn nichts anderes mehr da ist. Dann ist die Kolonie weg und "
            "der "
            "Planet frei.")
        .say("An outpost is destroyed at once when the battle for it is lost.",
             "Ein Außenposten ist sofort zerstört, wenn der Kampf um ihn verloren ist.")
        .part();
    if (w.shown({134, 129, 130})) {
        w.say("Planetary shields weaken hits only while tactical combat is on.",
              "Planetenschilde schwächen Treffer nur, wenn taktische Kämpfe an sind.");
    }
    if (w.shown({48, 28})) {
        w.say(
             "Biological weapons kill only inhabitants and troops, no buildings{?a and no androids}. They can leave a "
             "colony with buildings and nobody in it. Computer empires "
             "resent it, also those you do not attack.",
             "Biologische Waffen töten nur Einwohner und Truppen, keine Gebäude{?a und keine Androiden}. Es kann eine "
             "Kolonie zurückbleiben, in der Gebäude stehen, aber niemand mehr lebt. Computerreiche "
             "nehmen das übel, auch die, die du nicht angreifst.")
            .say("Without tactical combat these weapons do nothing.",
                 "Ohne taktische Kämpfe wirken diese Waffen nicht.");
    }
    w.say("{107}: biological weapons work only half as often.", "{107}: Biologische Waffen wirken nur halb so oft.");
    if (w.shown({107})) {
        w.say("{193}: only a quarter as often, but not together with {107}; then it stays at a half.",
              "{193}: nur ein Viertel so oft, aber nicht zusammen mit {107}; dann bleibt es bei der Hälfte.");
    } else {
        w.say("{193}: biological weapons work only a quarter as often.",
              "{193}: Biologische Waffen wirken nur ein Viertel so oft.");
    }
    w.say("{129} stops biological weapons completely.", "{129} hält biologische Waffen ganz ab.");
}

void ground(RuleWriter& w) {
    const sim::CombatRules& c = w.rules().combat;
    w.page("ground", "Landing troops", "Truppen landen", "invasion invade ground combat marines infantry tank militia",
           "Invasion Bodenkampf Infanterie Panzer Miliz erobern Soldaten");
    const auto best = [&w](const auto& table) {
        for (const auto& row : table) {
            if (row[0] > 0 && row[2] != 0) {
                const std::string label = technology_mark(row[0]);
                w.fact(label, label, "%1", "%1", {signed_num(row[2])});
            }
        }
    };
    best(c.ground_armour);
    best(c.ground_rifle);
    best(c.ground_shield);
    w.fact("{9}", "{9}", "+10", "+10")
        .fact("{144}", "{144}", "infantry +10, bears 1 hit more", "Infanterie +10, hält 1 Treffer mehr aus")
        .fact("{24}", "{24}", "tanks +10, bear 1 hit more", "Panzer +10, halten 1 Treffer mehr aus")
        .fact("{t455}", "{t455}", "+10 on their own planets", "+10 auf eigenen Planeten")
        .fact("{t453}", "{t453}", "bear 1 hit more", "halten 1 Treffer mehr aus")
        .fact("{t452}", "{t452}", "-10", "-10")
        .say(
            "After a won battle you can land. Every troop ship brings 4 units. The colony puts its tanks in front, "
            "then its infantry, then a militia: one for every 5 inhabitants, without natives{?a, androids} and "
            "conquered ones.",
            "Nach einem gewonnenen Kampf kannst du landen. Jedes Truppenschiff bringt 4 Einheiten. Die Kolonie stellt "
            "ihre Panzer nach vorn, dann die Infanterie, dann eine Miliz: je einen auf 5 Einwohner, ohne "
            "Eingeborene{?a, Androiden} und Eroberte.")
        .say(
            "In every round the two units in front throw 1 to 100 and add their strength. The lower one is hit, on a "
            "tie both. Infantry falls at the first hit, a tank at the second. Tanks are 10 stronger than infantry, "
            "militia is 10 weaker.",
            "In jeder Runde würfeln die beiden vorderen Einheiten 1 bis 100 und zählen ihre Stärke dazu. Wer weniger "
            "hat, wird getroffen, bei Gleichstand beide. Infanterie fällt beim ersten Treffer, ein Panzer beim "
            "zweiten. Panzer sind um 10 stärker als Infanterie, Miliz um 10 schwächer.")
        .say(
            "The strength comes from the best armour, rifle and shield you know, from the trait {r450} and from "
            "officers; the table shows what each adds.",
            "Die Stärke kommt von der besten Panzerung, dem besten Gewehr und dem Schild, die du kennst, von der "
            "Eigenschaft {r450} und von Offizieren; die Tabelle zeigt, was jedes bringt.")
        .part()
        .say(
            "If the landing fails, all troop ships are lost. If it succeeds, the colony is yours with its people and "
            "most of its buildings, and you may capture up to 4 technologies: the more buildings and inhabitants, the "
            "likelier. The <rule:conquered|conquered people> need time to get used to you.",
            "Misslingt die Landung, sind alle Truppenschiffe verloren. Gelingt sie, gehört die Kolonie dir, mit ihren "
            "Leuten und den meisten Gebäuden, und du kannst bis zu 4 Technologien erbeuten: je mehr Gebäude und "
            "Einwohner, desto eher. Die <rule:conquered|Eroberten> brauchen Zeit, sich an dich zu gewöhnen.")
        .say(
            "With the trait {r468} a colony can be taken without landing after the battle is won, if a ship of the "
            "third class or larger is there. It does not work against an enemy with the same trait.",
            "Mit der Eigenschaft {r468} lässt sich eine Kolonie nach gewonnenem Kampf ohne Landung übernehmen, wenn "
            "ein Schiff der dritten Klasse oder ein größeres dort ist. Gegen einen Feind mit derselben Eigenschaft "
            "geht das nicht.");
    if (w.on("fix.leaders.mind_reader_guard")) {
        w.say("A leader who reads minds and serves at the star prevents it, too.",
              "Auch ein Anführer, der Gedanken liest und bei dem Stern dient, verhindert es.");
    } else {
        w.say("A leader who hunts spies and serves at the star prevents it, too.",
              "Auch ein Anführer, der Spione jagt und bei dem Stern dient, verhindert es.");
    }
}

void computed(RuleWriter& w) {
    w.page("computed", "Battles without you", "Kämpfe ohne dich",
           "computed automatic auto strategic combat tactical off", "berechnet automatisch strategisch taktisch aus")
        .say(
            "Battles between computer empires are always worked out at once. If tactical combat is off in your game, "
            "so "
            "are yours.",
            "Kämpfe zwischen Computerreichen werden immer sofort berechnet. Sind taktische Kämpfe in deinem Spiel aus, "
            "gilt das auch für deine.")
        .part()
        .say(
            "Then the design of a ship hardly counts. Each fights with the best weapons, shields, computer and armour "
            "its empire knows, and its size decides how many shots it has and how much it bears. There is no "
            "distance, no shield side, no boarding and no retreat.",
            "Dann zählt der Entwurf eines Schiffs kaum. Jedes kämpft mit den besten Waffen, Schilden, Computern und "
            "Panzerungen, die sein Reich kennt, und seine Größe entscheidet, wie viele Schüsse es hat und wie viel es "
            "aushält. Es gibt keine Entfernung, keine Schildseiten, kein Entern und keinen Rückzug.")
        .say(
            "In the first 3 rounds missiles fly, from the third on beams fire, too, and from the fourth on the "
            "attacker bombs the colony. The defences of a planet fire in every round. After 50 rounds the attacker "
            "withdraws if a defender is left.",
            "In den ersten 3 Runden fliegen Raketen, ab der dritten feuern auch Strahlenwaffen, und ab der vierten "
            "bombardiert der Angreifer die Kolonie. Die Abwehr eines Planeten feuert in jeder Runde. Nach 50 Runden "
            "zieht sich der Angreifer zurück, wenn noch ein "
            "Verteidiger da ist.")
        .say("Nobody gains <rule:crews|experience> in such a battle.",
             "In einem solchen Kampf gewinnt niemand <rule:crews|Erfahrung>.");
}

void events(RuleWriter& w) {
    const sim::EventRules& e = w.rules().events;
    w.page("events", "Events", "Ereignisse", "random disaster plague comet pirates monster supernova luck news",
           "Zufall Katastrophe Seuche Komet Piraten Monster Supernova Glück Nachrichten");
    if (w.book().game && !w.book().game->events) {
        w.say("In this game they are switched off.", "In diesem Spiel sind sie ausgeschaltet.").part();
    }
    w.say(
         "Random events begin in turn %1 at the earliest. The longer nothing has happened, the likelier the next "
         "one, and higher "
         "<rule:difficulty|levels> bring more of them.",
         "Zufällige Ereignisse beginnen frühestens in Spielzug %1. Je länger nichts geschehen ist, desto eher kommt "
         "das "
         "nächste, und höhere <rule:difficulty|Stufen> bringen mehr davon.",
         {num(ui::shown_turn(e.first_turn))})
        .say("Exploding stars come from turn %1 on.", "Explodierende Sterne kommen ab Spielzug %1.",
             {num(ui::shown_turn(e.late_turn))});
    if (w.on("fix.events.flux_test")) {
        w.say("The same goes for comets. Wandering monsters come from turn %1 on.",
              "Das gilt auch für Kometen. Wandernde Monster kommen ab Spielzug %1.",
              {num(ui::shown_turn(std::ranges::min(e.star_kind_turn)))});
    }
    if (w.on("opt.events.come_again")) {
        w.say("After its end each kind has a rest of %1 turns before it can come again.",
              "Nach ihrem Ende macht jede Art %1 Spielzüge Pause, bevor sie wiederkommen kann.",
              {num(sim::kComeAgainAfter)});
    } else {
        w.say("Each kind comes at most once in a game, so long games grow quiet.",
              "Jede Art kommt in einem Spiel höchstens einmal, lange Spiele werden also ruhig.");
    }
    w.part()
        .say(
            "Bad events look for large empires; the smallest one is spared. Good ones look for small empires; the "
            "largest one never gets any. On the easiest level nothing bad happens at all.",
            "Schlechte Ereignisse suchen sich große Reiche; das kleinste bleibt verschont. Gute suchen sich kleine; "
            "das größte bekommt nie eines. Auf der leichtesten Stufe geschieht gar nichts Schlechtes.")
        .say("Only an exploding star can strike anybody.", "Nur ein explodierender Stern kann jeden treffen.")
        .say(
            "The trait {r469} keeps nearly all bad ones away and brings good ones of its own, even when random events "
            "are "
            "switched off.",
            "Die Eigenschaft {r469} hält fast alle schlechten fern und bringt eigene gute, auch wenn zufällige "
            "Ereignisse "
            "ausgeschaltet sind.")
        .part()
        .say("Against some of them you can do something: see {r220}, {r221}, {r222} and {r223}.",
             "Gegen manche kannst du etwas tun: siehe {r220}, {r221}, {r222} und {r223}.");
}

void invaders(RuleWriter& w) {
    const sim::InvaderRules& r = w.rules().small.invaders;
    const auto& game = w.book().game;
    w.page("invaders", "Attacks of the invaders", "Angriffe der Invasoren", "antares dimension raid attack fleet",
           "Antares Dimension Überfall Angriff Flotte");
    if (game && !game->invaders) {
        w.say("In this game they are switched off.", "In diesem Spiel sind sie ausgeschaltet.").part();
    }
    if (game) {
        const int delay = r.delay[static_cast<std::size_t>(std::clamp(game->civilization, 0, 2))];
        w.fact("Their first means", "Ihre ersten Mittel", "in turn %1", "in Spielzug %1",
               {num(ui::shown_turn(delay + r.period))});
    } else {
        constexpr std::array<std::string_view, 3> kStart{"Start without a drive", "Average start", "Advanced start"};
        constexpr std::array<std::string_view, 3> kBeginn{"Start ohne Antrieb", "Normaler Start",
                                                          "Fortgeschrittener Start"};
        for (std::size_t k = 0; k < r.delay.size(); ++k) {
            w.fact(kStart[k], kBeginn[k], "first means in turn %1", "erste Mittel in Spielzug %1",
                   {num(ui::shown_turn(r.delay[k] + r.period))});
        }
    }
    w.say(
         "From another dimension the invaders attack all empires. Every %1 turns they get means for new ships, each "
         "time more, so their attacks grow stronger. The first ship comes some time after the first means, and when "
         "they attack is a matter of chance.",
         "Aus einer anderen Dimension greifen die Invasoren alle Reiche an. Alle %1 Spielzüge bekommen sie Mittel für "
         "neue Schiffe, jedes Mal mehr, ihre Angriffe werden also stärker. Das erste Schiff kommt einige Zeit nach den "
         "ersten Mitteln, und wann sie angreifen, ist Zufall.",
         {num(r.period)})
        .say(
            "Up to %1 ships come to a star of one empire, bomb its colonies and are gone again. They never conquer "
            "anything.",
            "Bis zu %1 Schiffe kommen zu einem Stern eines Reichs, bombardieren seine Kolonien und sind wieder weg. "
            "Sie erobern nie etwas.",
            {num(r.wave_ships)})
        .part()
        .say(
            "They prefer large empires; the smallest one is usually spared. How much your inhabitants count depends on "
            "the "
            "<rule:difficulty|level>: on the easiest %1%, on the middle one %2%, on the hardest %3%.",
            "Am liebsten nehmen sie große Reiche; das kleinste bleibt meist verschont. Wie sehr deine Einwohner "
            "zählen, "
            "hängt von der <rule:difficulty|Stufe> ab: auf der leichtesten %1 %, auf der mittleren %2 %, auf der "
            "schwersten %3 %.",
            {num(r.human_weight_pct[0]), num(r.human_weight_pct[2]), num(r.human_weight_pct[4])});
    if (r.lucky_divisor > 1) {
        w.say("With the trait {r469} that is divided by %1.", "Mit der Eigenschaft {r469} wird das durch %1 geteilt.",
              {num(r.lucky_divisor)});
    }
    w.say(
        "{52}: with it your fleet can attack their home. Whoever destroys the defenders there has "
        "<rule:ending|won the game>.",
        "{52}: Damit kann deine Flotte ihre Heimat angreifen. Wer dort die Verteidiger zerstört, hat "
        "<rule:ending|das Spiel gewonnen>.");
}

void difficulty(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    w.page("difficulty", "Difficulty levels", "Schwierigkeitsgrade",
           "hard easy impossible computer players bonus cheat", "schwer leicht Stufe unmöglich Computergegner Bonus");
    for (std::size_t k = 0; k < e.ai_production_bonus.size(); ++k) {
        const std::string label = "{w" + num(static_cast<std::int64_t>(ui::kDifficultyStrings[k])) + "}";
        const int bonus = e.ai_production_bonus[k] * 5;  // from twentieths to hundredths of a point
        w.fact(label, label, "%1 industry or research each", "je %1 Industrie oder Forschung",
               {(bonus > 0 ? "+" : "") + decimal(bonus, 100, w.book().language)});
    }
    w.say(
         "The level changes nothing about your output, ships and prices. It changes what computer empires get: the "
         "table shows what each of their workers and scientists makes more than yours; farmers get half of that in "
         "food.",
         "Die Stufe ändert nichts an deinen Erträgen, Schiffen und Preisen. Sie ändert, was Computerreiche bekommen: "
         "Die Tabelle zeigt, wie viel jeder ihrer Arbeiter und Wissenschaftler mehr leistet als deine; Farmer "
         "bekommen die Hälfte davon als Nahrung.")
        .say(
            "On higher levels they also take more taxes, pay less for ships beyond their <rule:command|command "
            "points>, spy better on you, and vote for you less often.",
            "Auf höheren Stufen nehmen sie außerdem mehr Steuern ein, zahlen weniger für Schiffe über ihre "
            "<rule:command|Kommandopunkte> hinaus, spionieren dich besser aus und stimmen seltener für dich.")
        .part()
        .say("<rule:events|Events> and <rule:invaders|invaders> become harder, too.",
             "Auch <rule:events|Ereignisse> und <rule:invaders|Invasoren> werden härter.")
        .say("<rule:conquered|Conquered people> of computer empires rise a little more often.",
             "<rule:conquered|Eroberte> aus Computerreichen erheben sich etwas öfter.");
}

// Whether the council can ever meet: one person at the computer, and enough empires.
bool council_possible(const RuleWriter& w) {
    const auto& game = w.book().game;
    return !game || (!game->several_people && game->empires >= w.rules().council.min_empires);
}

void ending(RuleWriter& w) {
    w.page("ending", "Ways to win and to lose", "Sieg und Niederlage", "victory win lose defeat end goal",
           "gewinnen verlieren Ende Ziel Sieger");
    const auto& game = w.book().game;
    w.say("You win when no other empire is left.", "Du gewinnst, wenn kein anderes Reich mehr übrig ist.");
    if (council_possible(w)) {
        w.say("You also win when the <rule:votes|council> elects you and you accept.",
              "Du gewinnst auch, wenn der <rule:votes|Rat> dich wählt und du annimmst.");
    }
    if (!game || game->invaders) {
        w.say("You also win when you destroy the defenders of the <rule:invaders|invaders'> home.",
              "Du gewinnst auch, wenn du die Verteidiger der Heimat der <rule:invaders|Invasoren> zerstörst.");
    }
    w.part().say(
        "You lose with your last colony; ships and outposts do not count. Only if it is lost after the battles of "
        "a turn, for example in a rising, can a colony ship save you that settles at once.",
        "Du verlierst mit deiner letzten Kolonie; Schiffe und Außenposten zählen nicht. Nur wenn sie nach den "
        "Kämpfen eines Spielzugs verloren geht, etwa durch einen Aufstand, kann dich ein Kolonieschiff retten, das "
        "sofort siedelt.");
    if (council_possible(w)) {
        w.say("You also lose when somebody else is elected and you accept it.",
              "Du verlierst auch, wenn ein anderer gewählt wird und du es annimmst.");
    }
    w.say("A campaign can set goals of its own.", "Eine Kampagne kann eigene Ziele haben.")
        .part()
        .say("What your reign was worth stands on the page <rule:score>.",
             "Was deine Herrschaft wert war, steht auf der Seite <rule:score>.");
}

void score(RuleWriter& w) {
    const sim::EndgameRules& e = w.rules().endgame;
    const auto& game = w.book().game;
    w.page("score", "Score", "Punkte am Ende", "points hall of fame ranking result",
           "Punktzahl Ruhmeshalle Ergebnis "
           "Wertung");
    const int size = game ? game->size : 2;  // the medium galaxy with five empires is the example
    const int empires = game ? game->empires : 5;
    const int time = ((size + 1) * e.time_per_size + e.time_base) * empires;
    w.fact("Inhabitant", "Einwohner", "1", "1")
        .fact("Field of research", "Forschungsgebiet", "%1", "%1", {num(e.area_points)})
        .fact("Empire you beat", "Besiegtes Reich", "%1", "%1", {num(e.conquest_points)});
    if (council_possible(w)) {
        w.fact("Elected ruler", "Zum Herrscher gewählt", "%1", "%1", {num(e.council_points)});
    }
    if (!e.no_orion) {
        w.fact("Guardian of Orion beaten", "Wächter von Orion besiegt", "%1", "%1", {num(e.orion_points)});
    }
    if (!game || game->invaders) {
        w.fact("Invaders' home beaten", "Heimat der Invasoren besiegt", "%1", "%1", {num(e.antares_points)});
    }
    if (game) {
        w.say(
            "A quick end brings points: in this game you begin with %1 and lose one every turn. In a very long game "
            "that goes below zero. Whoever has no colony left gets nothing for it.",
            "Ein schnelles Ende bringt Punkte: In diesem Spiel beginnst du mit %1 und verlierst in jedem Spielzug "
            "einen. In einem sehr langen Spiel geht das unter null. Wer keine Kolonie mehr hat, bekommt dafür nichts.",
            {num(time)});
    } else {
        w.say(
            "A quick end brings points: with five empires in a galaxy of the third size you begin with %1 and lose one "
            "every turn. Larger galaxies and more empires give more.",
            "Ein schnelles Ende bringt Punkte: Mit fünf Reichen in einer Galaxie der dritten Größe beginnst du mit "
            "%1 und verlierst in jedem Spielzug einen. Größere Galaxien und mehr Reiche geben mehr.",
            {num(time)});
    }
    w.say(
         "People you conquered count as well, in small galaxies more than in large ones, and so do the last fields of "
         "research, which can be repeated: %1 more for each you have finished once.",
         "Auch eroberte Einwohner zählen, in kleinen Galaxien mehr als in großen, ebenso die letzten "
         "Forschungsgebiete, die sich wiederholen lassen: %1 mehr für jedes, das du einmal fertig hast.",
         {num(e.flag_points)})
        .part()
        .say(
            "At the end there is a bonus on everything: %1% for each point you did not spend on your race. The level "
            "of "
            "difficulty does not count.",
            "Am Ende gibt es einen Zuschlag auf alles: %1 % für jeden Punkt, den du nicht für dein Volk ausgegeben "
            "hast. Der Schwierigkeitsgrad zählt nicht.",
            {num(e.pick_unit)});
    if (e.pick_flat != 100) {
        w.say("In this game the sum counts as %1% before that.", "In diesem Spiel zählt die Summe davor als %1 %.",
              {num(e.pick_flat)});
    }
}

}  // namespace

void battle_pages(RuleWriter& w) {
    w.heading("Battle", "Kampf");
    hitting(w);
    damage(w);
    missiles(w);
    missile_modifications(w);
    retreat(w);
    boarding(w);
    bombing(w);
    ground(w);
    computed(w);
}

void galaxy_pages(RuleWriter& w) {
    w.heading("Galaxy and end of the game", "Galaxie und Spielende");
    events(w);
    invaders(w);
    difficulty(w);
    ending(w);
    score(w);
}

}  // namespace openmoo2::app
