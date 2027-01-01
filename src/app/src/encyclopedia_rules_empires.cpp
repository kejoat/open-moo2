// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The encyclopedia's pages about other empires, ships and leaders (encyclopedia_rules.hpp). Every sentence rests on
// the code that runs the rule: docs/re/diplomacy.md, espionage.md, council.md, fleet-movement.md, leaders.md.
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

#include "openmoo2/app/net_address.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/rule_numbers.hpp"
#include "openmoo2/ui/info_own_pages.hpp"
#include "rule_writer.hpp"

namespace openmoo2::app {
namespace {

std::string technology_mark(int app) {
    return "{" + num(app) + "}";
}

void contact(RuleWriter& w) {
    w.page("contact", "First contact", "Erster Kontakt", "meet diplomacy know neighbour",
           "treffen Diplomatie Nachbar "
           "kennen")
        .say(
            "Two empires meet when a colony or an outpost of one lies within one and a half times the "
            "<rule:speed|range> (rounded down) of the other's ships. Ships that meet do not count, nor does a colony "
            "when "
            "a black hole lies close to the straight line to it. So better fuel cells and colonies "
            "farther out lead to new contacts.",
            "Zwei Reiche lernen sich kennen, wenn eine Kolonie oder ein Außenposten des einen in der anderthalbfachen, "
            "abgerundeten <rule:speed|Reichweite> der Schiffe des anderen liegt. Schiffe, die sich begegnen, zählen "
            "nicht, ebenso wenig eine Kolonie, zu der die gerade Linie nahe an einem Schwarzen Loch vorbeiführt. "
            "Bessere "
            "Treibstoffzellen und Kolonien weiter draußen führen also zu neuen Kontakten.")
        .say(
            "Without contact there are no talks, no <rule:treaties|treaties> and no <rule:spies|spies>. If neither "
            "reaches the other any more, the contact breaks off: trade and research treaties end, and your spies come "
            "home, as many as find room there.",
            "Ohne Kontakt gibt es keine Gespräche, keine <rule:treaties|Verträge> und keine <rule:spies|Spione>. "
            "Erreicht keiner mehr den anderen, bricht der Kontakt ab: Handels- und Forschungsverträge enden, und deine "
            "Spione kehren heim, so viele dort Platz finden.");
}

void treaties(RuleWriter& w) {
    constexpr int kPeace = 30;  // turns a peace is protected, then it ends (Diplomacy::make_peace)
    w.page("treaties", "Treaties", "Verträge", "peace war pact alliance tribute diplomacy",
           "Frieden Krieg Pakt Nichtangriffspakt Bündnis Tribut Diplomatie")
        .fact("Peace", "Frieden", "%1 turns, longer with a tribute; then no treaty, but no war",
              "%1 Spielzüge, mit Tribut länger; dann kein Vertrag, aber kein Krieg", {num(kPeace)})
        .fact("Pact", "Nichtangriffspakt", "holds until somebody breaks it", "gilt, bis ihn jemand bricht")
        .fact("Alliance", "Bündnis", "the same; you share your range", "ebenso; ihr teilt eure Reichweite")
        .fact("Tribute", "Tribut", "5% or 10% of the income, every turn", "5 % oder 10 % der Einnahmen, jeden Spielzug")
        .say(
            "With a non-aggression pact or an alliance computer empires do not attack you until they have broken it. "
            "While it lasts, the mood between you slowly gets better, fastest in an alliance. In an alliance your "
            "ships also find supply at the colonies of your ally.",
            "Mit einem Nichtangriffspakt oder Bündnis greifen dich Computerreiche nicht an, solange sie ihn nicht "
            "gebrochen haben. Währenddessen bessert sich die Stimmung langsam, am schnellsten in einem Bündnis. In "
            "einem Bündnis finden deine Schiffe außerdem Nachschub bei den Kolonien deines Verbündeten.")
        .say(
            "Peace counts as soon as it is agreed, and so does a war you declare in a talk; a war declared on the "
            "overview of the races begins at the end of the turn. A war ends every agreement between the two at once.",
            "Frieden gilt, sobald er vereinbart ist, ebenso ein Krieg, den du im Gespräch erklärst; ein Krieg aus der "
            "Übersicht der Völker beginnt am Ende des Spielzugs. Ein Krieg beendet sofort alle Abkommen zwischen den "
            "beiden.")
        .say(
            "After a declaration of war an empire does not receive you for some turns. On the two highest "
            "<rule:difficulty|levels> it never offers peace by itself; you have to ask.",
            "Nach einer Kriegserklärung empfängt dich ein Reich einige Spielzüge lang nicht. Auf den zwei höchsten "
            "<rule:difficulty|Stufen> bietet es nie von selbst Frieden an; du musst fragen.")
        .part();
    if (w.on("fix.diplomacy.treaty_end_penalty")) {
        w.say(
            "Whoever breaks a pact or an alliance, or ends trade, research or tribute, is trusted less for the rest "
            "of the game, by the empire that was left and by all others who know one of the two.",
            "Wer einen Pakt oder ein Bündnis bricht oder Handel, Forschung oder Tribut beendet, dem wird für den Rest "
            "des Spiels weniger vertraut: vom verlassenen Reich und von allen anderen, die einen der beiden kennen.");
    } else {
        w.say("Whoever breaks a pact or an alliance falls in the opinion of all empires that know one of the two.",
              "Wer einen Pakt oder ein Bündnis bricht, verliert Ansehen bei allen Reichen, die einen der beiden "
              "kennen.");
    }
    w.say("What the other treaties bring stands on the page <rule:trade>.",
          "Was die anderen Verträge bringen, steht auf der Seite <rule:trade>.");
}

void trade(RuleWriter& w) {
    const sim::TurnSmallRules& s = w.rules().small;
    constexpr int kPeople = 40;  // inhabitants of the smaller empire in the example
    constexpr int kValue = kPeople / 2, kStep = kValue / 5;
    w.page("trade", "Trade and research treaties", "Handels- und Forschungsverträge",
           "treaty income partner profit agreement", "Vertrag Abkommen Einnahmen Partner Gewinn lohnt");
    // Every form of government whose share is not the usual one.
    const auto shares = [&w](std::string_view english, std::string_view german, const auto& percent) {
        for (std::size_t g = 0; g < percent.size(); ++g) {
            if (percent[g] != 100) {
                const std::string form{kForms[g]};
                w.fact(std::string{english} + form, std::string{german} + form, "%1% of the value", "%1 % des Werts",
                       {num(percent[g])});
            }
        }
    };
    shares("Trade, ", "Handel, ", s.treaty_trade_pct);
    w.fact("Trade, {t467}", "Handel, {t467}", "%1 percentage points", "%1 Prozentpunkte",
           {signed_num(s.treaty_trade_famous_pct)});
    shares("Research, ", "Forschung, ", s.treaty_research_pct);
    w.say(
         "Both cost money at first and pay off later. Their value follows from the smaller of the two "
         "empires: it is half the number of its inhabitants, without natives{?a and androids}, and it grows "
         "with them.",
         "Beide kosten zuerst Geld und zahlen sich später aus. Ihr Wert richtet sich nach dem kleineren "
         "der beiden Reiche: Er ist die Hälfte seiner Einwohnerzahl ohne Eingeborene{?a und Androiden} und "
         "wächst mit ihr.")
        .say(
            "Example with a share of 100%: the smaller empire has %1 inhabitants, so the value is %2. A "
            "trade treaty begins at -%2 BC a turn and gets better by %3 every turn. After 5 turns it costs "
            "nothing any more, after 10 it brings its full %2 BC a turn.",
            "Beispiel mit einem Anteil von 100 %: Das kleinere Reich hat %1 Einwohner, der Wert ist also %2. "
            "Ein Handelsvertrag beginnt bei -%2 BC je Spielzug und wird jeden Spielzug um %3 besser. Nach 5 "
            "Spielzügen kostet er nichts mehr, nach 10 bringt er die vollen %2 BC je Spielzug.",
            {num(kPeople), num(kValue), num(kStep)})
        .say("A research treaty goes the same way, but in the end it brings research points.",
             "Ein Forschungsvertrag läuft genauso, bringt am Ende aber Forschungspunkte.")
        .say("{7} count for its value, though.", "{7} zählen für seinen Wert aber mit.")
        .part()
        .say(
            "Each side gets its own share: the table names every <rule:governments|government> that does not "
            "get 100%, and a leader with a gift for trade adds to it.",
            "Jede Seite bekommt ihren eigenen Anteil: Die Tabelle nennt jede "
            "<rule:governments|Regierungsform>, die nicht 100 % bekommt, und ein Anführer mit Talent für den "
            "Handel erhöht ihn.")
        .say(
            "A treaty that ended starts again with its costs, so change partners rarely. Pirates at a colony "
            "of one of you halve the trade.",
            "Wer einen beendeten Vertrag neu schließt, zahlt wieder von vorn, also wechsle selten. Piraten "
            "bei einer Kolonie der einen oder der anderen Seite halbieren den Handel.");
}

void mood(RuleWriter& w) {
    w.page("mood", "What others think of you", "Was andere von dir halten",
           "relations attitude diplomacy like hate friend", "Stimmung Beziehung Verhältnis Diplomatie mögen Freund")
        .say(
            "Every computer empire has a mood towards you. It decides about their answers, their "
            "<rule:votes|votes> and about war.",
            "Jedes Computerreich hat dir gegenüber eine Stimmung. Sie entscheidet über Antworten, "
            "<rule:votes|Stimmen im Rat> und Krieg.")
        .say(
            "It gets better through gifts, treaties and your vote for them in the council. It gets worse when you "
            "break treaties, attack or bomb them, when your spies steal or destroy something, and when a colony of "
            "yours close to theirs grows large.",
            "Sie bessert sich durch Geschenke, Verträge und deine Stimme für sie im Rat. Sie leidet, wenn du "
            "Verträge brichst, angreifst oder bombardierst, wenn deine Spione etwas stehlen oder zerstören und wenn "
            "eine Kolonie von dir in ihrer Nähe groß wird.")
        .part()
        .say(
            "A good deed counts most when they dislike you, a bad one most when they like you. Real friendship needs "
            "an alliance: without one the mood stops before the top.",
            "Eine gute Tat zählt am meisten, wenn sie dich nicht mögen, eine schlechte, wenn sie dich mögen. Echte "
            "Freundschaft braucht ein Bündnis: Ohne eines bleibt die Stimmung vorher stehen.")
        .say(
            "Every request makes them a little more reluctant for a while, also one they accept. So do not ask every "
            "turn.",
            "Jede Bitte macht sie eine Weile etwas unwilliger, auch eine, die sie erfüllen. Frag also nicht jeden "
            "Spielzug.")
        .say(
            "On the two highest <rule:difficulty|levels> empires that have no treaty with you resent every treaty you "
            "have with others.",
            "Auf den zwei höchsten <rule:difficulty|Stufen> nehmen dir Reiche ohne Vertrag mit dir jeden Vertrag "
            "übel, den du mit anderen hast.")
        .part()
        .say(
            "With the trait {r463} good deeds count double and bad ones half. With {r462} they refuse more often, "
            "{r468} helps a little.",
            "Mit der Eigenschaft {r463} zählen gute Taten doppelt und schlechte halb. Mit {r462} lehnen sie öfter ab, "
            "{r468} hilft ein wenig.")
        .say("{200}: they say yes more often.", "{200}: Sie sagen öfter Ja.");
}

void spies(RuleWriter& w) {
    const sim::EspionageRules& e = w.rules().espionage;
    w.page("spies", "Spies", "Spione", "agents espionage sabotage steal technology guard",
           "Agenten Spionage Sabotage stehlen Technologie Abwehr");
    for (const int n : {1, 5, 10, 20}) {
        w.fact(n == 1 ? "%1 spy" : "%1 spies", n == 1 ? "%1 Spion" : "%1 Spione", "%2 points", "%2 Punkte",
               {num(n), num(sim::Espionage::spy_power(n))});
    }
    for (std::size_t k = 0; k < e.bonus_tech.size(); ++k) {
        const std::string label = technology_mark(e.bonus_tech[k]);
        w.fact(label, label, "%1", "%1", {signed_num(e.bonus_value[k])});
    }
    w.say(
         "Spies at home guard your empire. Spies you send to another one steal technologies, destroy buildings or "
         "hide; they do not guard. Each costs 1 BC a turn, and one place holds %1 at most.",
         "Spione zu Hause bewachen dein Reich. Spione, die du zu einem anderen schickst, stehlen Technologien, "
         "zerstören Gebäude oder verstecken sich; sie bewachen nichts. Jeder kostet 1 BC je Spielzug, und an einem "
         "Ort sind höchstens %1.",
         {num(sim::kMaxSpies)})
        .part()
        .say(
            "Every turn both sides throw 1 to 100 and add their points: those of the spies there, of technologies, of "
            "the trait {r451}, 10 for the trait {r468}, and those of leaders; the <rule:governments|government> counts "
            "for the guards. The spies "
            "steal when they are 80 ahead, and destroy a building when they are 70 ahead. A throw of 100 always "
            "succeeds.",
            "In jedem Spielzug würfeln beide Seiten 1 bis 100 und zählen ihre Punkte dazu: die der Spione dort, der "
            "Technologien, der Eigenschaft {r451}, 10 für die Eigenschaft {r468} und die der Anführer; bei den Wachen "
            "zählt auch die "
            "<rule:governments|Regierungsform>. Die Spione stehlen, wenn sie 80 voraus sind, und zerstören ein "
            "Gebäude, wenn sie 70 voraus sind. Ein Wurf von 100 gelingt immer.")
        .say(
            "A second pair of throws, in which the guards get 20 points more, shows who is caught: the side that is "
            "80 behind loses a spy. Here, too, a throw of 100 always succeeds, so even the best spy can be caught. "
            "Hidden "
            "spies are harder to catch.",
            "Ein zweites Paar Würfe, bei dem die Wachen 20 Punkte mehr haben, zeigt, wer erwischt wird: Wer 80 "
            "zurückliegt, verliert einen Spion. Auch hier gelingt ein Wurf von 100 immer, also kann es auch den besten "
            "Spion treffen. Versteckte Spione sind schwerer zu fassen.")
        .part()
        .say(
            "The dearer a technology, the likelier it is stolen; never one from the field you are researching. As the "
            "first spies count most, a few guards at home are worth a lot.",
            "Je teurer eine Technologie, desto eher wird sie gestohlen; nie eine aus dem Gebiet, das du gerade "
            "erforschst. Weil die ersten Spione am meisten zählen, sind schon wenige Wachen zu Hause viel wert.");
}

// When the council meets, with the numbers of the running game (docs/re/council.md section 2, #1430).
void council(RuleWriter& w) {
    const sim::CouncilRules& c = w.rules().council;
    const int stars = w.book().game ? w.book().game->stars : 0;
    const int needed = stars > 0 ? sim::council_stars_needed(stars, w.book().game->size, c.as_early_as_usual) : 0;
    const bool fewer = stars > 0 && needed < stars / 2;
    w.page("council", "When the council meets", "Wann der Rat tagt", "election ruler vote meeting",
           "Wahl Herrscher Abstimmung Treffen Sitzung");
    if (stars > 0) {
        w.fact("Stars it needs", "Nötige Sterne", "%1 of %2", "%1 von %2", {num(needed), num(stars)});
    }
    w.say(
        "The council elects a ruler of the galaxy. It meets in turn %1 at the earliest, at most every %2 turns, and "
        "only while at least %3 empires live.",
        "Der Rat wählt einen Herrscher der Galaxie. Er tagt frühestens in Spielzug %1, höchstens alle %2 Spielzüge "
        "und nur, solange mindestens %3 Reiche leben.",
        {num(ui::shown_turn(c.first_turn)), num(c.interval), num(c.min_empires)});
    if (fewer) {
        w.say(
            "At %1 stars there must be colonies or outposts, of yours or of empires you are in contact with. That is "
            "half of the stars in the original's galaxy of "
            "this size, as the rules of this game say.",
            "An %1 Sternen müssen Kolonien oder Außenposten liegen, von dir oder von Reichen, mit denen du Kontakt "
            "hast. Das ist die Hälfte der Sterne in der gleich "
            "großen Galaxie des Originals, so wollen es die Regeln dieses Spiels.",
            {num(needed)});
    } else {
        w.say(
            "At half of all stars there must be colonies or outposts, of yours or of empires you are in contact with.",
            "An der Hälfte aller Sterne müssen Kolonien oder Außenposten liegen, von dir oder von Reichen, mit denen "
            "du Kontakt hast.");
    }
    w.say("Fleets do not count. With several people at one computer it never meets.",
          "Flotten zählen nicht. Mit mehreren Leuten an einem Computer tagt er nie.")
        .part()
        .say("How the vote goes stands on the page <rule:votes>.",
             "Wie gewählt wird, steht auf der Seite <rule:votes>.");
}

void votes(RuleWriter& w) {
    const sim::CouncilRules& c = w.rules().council;
    constexpr int kAll = 30;  // votes of the example
    const int people = 4 * c.vote_divisor + 1;
    w.page("votes", "Votes in the council", "Stimmen im Rat", "council election elect ruler majority win",
           "Rat Wahl wählen Herrscher Mehrheit Sieg")
        .fact("One vote", "Eine Stimme", "for every %1 inhabitants begun", "je angefangene %1 Einwohner",
              {num(c.vote_divisor)})
        .fact("With %1 people", "Mit %1 Einwohnern", "%2 votes", "%2 Stimmen", {num(people), num(5)})
        .fact("Of %1 votes", "Von %1 Stimmen", "%2 elect a ruler", "%2 wählen einen Herrscher",
              {num(kAll), num((kAll * c.need_mul + c.need_add) / c.need_div)})
        .say(
            "The two empires with the most votes stand for election. Whoever gets enough of all votes is elected; the "
            "table shows how many that are. Abstaining is allowed, but these votes count in the total as well.",
            "Die beiden Reiche mit den meisten Stimmen stehen zur Wahl. Gewählt ist, wer genug von allen Stimmen "
            "bekommt; die Tabelle zeigt, wie viele das sind. Enthaltungen sind erlaubt, zählen in der Gesamtzahl aber "
            "mit.")
        .part()
        .say(
            "Each candidate votes for himself. An empire at war with you never votes for you. An ally does, or votes "
            "for nobody when it leans to the other candidate as well. With all others their "
            "<rule:mood|mood> and a throw of the dice decide. It helps when you have a pact, trade or research with "
            "them, when they voted for you last time, and when they are at war with the other candidate. The trait "
            "{r463} helps, {r462} hurts a lot.",
            "Jeder Kandidat wählt sich selbst. Ein Reich, das mit dir Krieg führt, wählt dich nie. Ein Verbündeter "
            "wählt dich, oder niemanden, wenn er "
            "auch zum anderen Kandidaten neigt. Bei allen "
            "anderen entscheiden ihre <rule:mood|Stimmung> und das Los. Es hilft, wenn ihr einen Pakt, Handel oder "
            "Forschung vereinbart habt, wenn sie dich letztes Mal gewählt haben und wenn sie mit dem anderen "
            "Kandidaten Krieg führen. Die Eigenschaft {r463} hilft, {r462} schadet sehr.")
        .say("{200} helps, too.", "Auch {200} hilft.");
    if (!c.no_orion) {
        w.say("The colony on the planet of Orion helps whoever owns it.",
              "Die Kolonie auf dem Planeten von Orion hilft dem, der sie besitzt.");
    }
    if (w.on("fix.diplomacy.council_memory")) {
        w.say("Gifts and every request you grant them count for you.",
              "Geschenke und jede Bitte, die du ihnen erfüllst, zählen für dich.");
    } else {
        w.say("Curious, but so are the rules of this game: every request you grant them counts against you here.",
              "Seltsam, aber so sind die Regeln dieses Spiels: Jede Bitte, die du ihnen erfüllst, zählt hier gegen "
              "dich.");
    }
    w.part().say(
        "If you are elected and accept, you have won. If somebody else is elected and you accept, you have lost. If "
        "you refuse, all other empires join the one elected, or the other candidate if that was you, and he is at war "
        "with you.",
        "Wirst du gewählt und nimmst an, hast du gewonnen. Wird ein anderer gewählt und du nimmst an, hast du "
        "verloren. Lehnst du ab, schließen sich alle anderen Reiche dem Gewählten an, oder dem anderen Kandidaten, "
        "wenn du das warst, und er führt Krieg gegen dich.");
}

void speed(RuleWriter& w) {
    constexpr int kNoLimit = 255;
    const sim::MovementRules& m = w.rules().movement;
    w.page("speed", "Speed and range", "Geschwindigkeit und Reichweite",
           "drive fuel parsec supply far fast travel navigator",
           "Antrieb Treibstoff Parsec Nachschub weit schnell Tempo Reise Navigator");
    for (std::size_t k = 0; k < m.drive_tech.size(); ++k) {
        const std::string label = technology_mark(m.drive_tech[k]);
        w.fact(label, label, "%1 parsecs a turn", "%1 Parsec je Spielzug", {num(m.drive_parsecs[k])});
    }
    for (std::size_t k = 0; k < m.fuel_tech.size(); ++k) {
        const std::string label = technology_mark(m.fuel_tech[k]);
        if (m.fuel_range[k] >= kNoLimit) {
            w.fact(label, label, "range without limit", "Reichweite ohne Grenze");
        } else {
            w.fact(label, label, "range %1 parsecs", "Reichweite %1 Parsec", {num(m.fuel_range[k])});
        }
    }
    w.say(
         "The best drive you know moves all your ships on the map, also the old ones. The trait {r472} adds %1 parsecs "
         "a turn, and an officer who is a navigator helps his whole fleet.",
         "Der beste Antrieb, den du kennst, bewegt auf der Karte alle deine Schiffe, auch die alten. Die Eigenschaft "
         "{r472} gibt %1 Parsec je Spielzug dazu, und ein Offizier, der navigieren kann, hilft seiner ganzen Flotte.",
         {num(m.fast_ships_bonus)})
        .part()
        .say(
            "A fleet can fly to every star within its range of one of your colonies or outposts, or of those of an "
            "ally.",
            "Eine Flotte kann zu jedem Stern fliegen, der in ihrer Reichweite zu einer deiner Kolonien oder "
            "Außenposten liegt, oder zu denen eines Verbündeten.")
        .say("That does not work when a black hole lies close to the straight line between them.",
             "Das geht nicht, wenn ein Schwarzes Loch nahe der geraden Linie dazwischen liegt.")
        .say("If one end of a wormhole is in range and you have been there, the other end is in range, too.",
             "Liegt ein Ende eines Wurmlochs in Reichweite und warst du schon dort, gilt das auch für das andere Ende.")
        .say("The ship with the shortest range counts for the whole fleet.",
             "Für die ganze Flotte zählt das Schiff mit der kürzesten Reichweite.")
        .say("{63}: half as much range again for the ship that has them.",
             "{63}: anderthalbfache Reichweite für das Schiff, das sie hat.")
        .say(
            "If a star falls out of range, for example because you lose a colony, ships waiting there fly home by "
            "themselves.",
            "Fällt ein Stern aus der Reichweite, etwa weil du eine Kolonie verlierst, fliegen wartende Schiffe von "
            "selbst nach Hause.");
}

void obstacles(RuleWriter& w) {
    std::string gates;  // those the reader knows
    for (const int app : {99, 170}) {
        if (w.shown({app})) {
            gates += (gates.empty() ? "" : ", ") + technology_mark(app);
        }
    }
    constexpr int kUnits = 30;  // of the map in a parsec
    const sim::MovementRules& m = w.rules().movement;
    w.page("obstacles", "Obstacles between the stars", "Hindernisse zwischen den Sternen",
           "nebula black hole wormhole gate flux slow", "Nebel Schwarzes Loch Wurmloch Tor Störung langsam")
        .fact("Nebula", "Nebel", "only 1 parsec a turn inside", "innen nur 1 Parsec je Spielzug")
        .fact("Black hole", "Schwarzes Loch", "no way closer than %1 parsecs", "kein Weg näher als %1 Parsec",
              {decimal(m.black_hole_radius * 10 / kUnits, 10, w.book().language)})
        .fact("Wormhole", "Wurmloch", "1 turn, however far", "1 Spielzug, egal wie weit")
        .fact("{170}", "{170}", "1 turn between your own stars", "1 Spielzug zwischen deinen Sternen")
        .fact("{99}", "{99}", "+3 parsecs between your own stars", "+3 Parsec zwischen deinen Sternen")
        .say(
            "Fleets fly in a straight line. If a nebula lies on it, they crawl through; if a black hole lies too close "
            "to it, they cannot take that way at all and have to go by another star. An officer who is a navigator "
            "leads his fleet through both.",
            "Flotten fliegen geradeaus. Liegt ein Nebel auf dem Weg, kriechen sie hindurch; liegt ein Schwarzes Loch "
            "zu nahe daran, geht dieser Weg gar nicht, und sie müssen über einen anderen Stern. Ein Offizier, der "
            "navigieren kann, führt seine Flotte durch beides.")
        .say("A wormhole leads past a black hole, too.", "Auch ein Wurmloch führt an einem Schwarzen Loch vorbei.");
    if (!gates.empty()) {
        w.say("Between your own stars so does " + gates + ".", "Zwischen deinen Sternen kann das auch " + gates + ".");
    }
    w.say("{197}: fleets of others who fly to this star make only 1 parsec a turn on the last %1 parsecs.",
          "{197}: Flotten anderer, die zu diesem Stern fliegen, schaffen auf den letzten %1 Parsec nur 1 je "
          "Spielzug.",
          {num(sim::int_sqrt(m.zone_radius_sq) / kUnits)})
        .part()
        .say(
            "While hyperspace is disturbed, an <rule:events|event>, no fleet can set out, except with the trait "
            "{r472}. Those under way fly on.",
            "Solange der Hyperraum gestört ist, ein <rule:events|Ereignis>, kann keine Flotte aufbrechen, außer mit "
            "der Eigenschaft {r472}. Wer unterwegs ist, fliegt weiter.")
        .say("Fleets never meet between the stars. Battles take place only at a star.",
             "Zwischen den Sternen begegnen sich Flotten nie. Kämpfe gibt es nur bei einem Stern.");
}

void blockade(RuleWriter& w) {
    w.page("blockade", "Blockade", "Blockade", "siege enemy ships cut off", "Belagerung Feind abgeschnitten Schiffe")
        .say(
            "An enemy warship that stays at a star blockades all colonies there that belong to an empire it is at war "
            "with. Monsters and invaders blockade every colony.",
            "Ein feindliches Kriegsschiff, das bei einem Stern bleibt, blockiert dort alle Kolonien der Reiche, mit "
            "denen es Krieg führt. Monster und Invasoren blockieren jede Kolonie.")
        .part()
        .say(
            "In a colony under blockade farmers and workers lose half of their basis (<rule:jobs>), "
            "<rule:freighters|freighters> bring and fetch "
            "no food, nothing can be <rule:buying|bought>, and colonists can neither leave nor arrive. Scientists "
            "work on as usual.",
            "In einer Kolonie unter Blockade verlieren Farmer und Arbeiter die Hälfte ihrer Grundleistung "
            "(<rule:jobs>), <rule:freighters|Frachter> "
            "bringen und holen keine Nahrung, nichts lässt sich <rule:buying|kaufen>, und Kolonisten können weder "
            "fort noch ankommen. Wissenschaftler arbeiten weiter wie sonst.")
        .part()
        .say(
            "It ends as soon as no such ship is left there. Whoever blockades a computer empire without a colony of "
            "his own at the star annoys it a little more every turn.",
            "Sie endet, sobald dort kein solches Schiff mehr ist. Wer ein Computerreich blockiert, ohne selbst eine "
            "Kolonie bei dem Stern zu haben, verärgert es mit jedem Spielzug etwas mehr.");
}

void crews(RuleWriter& w) {
    const sim::TurnSmallRules& s = w.rules().small;
    w.page("crews", "Crews and repairs", "Mannschaften und Reparatur", "experience training veteran repair ammunition",
           "Erfahrung Ausbildung Veteranen reparieren Munition Besatzung");
    for (std::size_t k = 1; k < s.crew_level_start.size(); ++k) {
        if (s.crew_level_start[k] <= s.crew_xp_cap) {  // no ship learns more in service
            w.fact("From %1 experience", "Ab %1 Erfahrung", "attack %2, defence %3", "Angriff %2, Verteidigung %3",
                   {num(s.crew_level_start[k]), signed_num(w.rules().crew[k][1]), signed_num(w.rules().crew[k][2])});
        }
    }
    // The trait lifts a crew above the last level that service reaches.
    const auto reached = static_cast<std::size_t>(
        std::ranges::count_if(s.crew_level_start, [&s](std::int32_t start) { return start <= s.crew_xp_cap; }));
    const auto& best = w.rules().crew[std::min(reached, w.rules().crew.size() - 1)];
    w.fact("{t473}", "{t473}", "one level higher, up to attack %1, defence %2",
           "eine Stufe höher, bis Angriff %1, Verteidigung %2", {signed_num(best[1]), signed_num(best[2])})
        .say(
            "Every ship in service gains 1 experience a turn, up to %1. A battle you win by hand brings more: half of "
            "the size of all ships the enemy lost, at least 1. Some leaders train all crews of the empire.",
            "Jedes Schiff im Dienst gewinnt je Spielzug 1 Erfahrung, bis %1. Ein Kampf, den du selbst führst und "
            "gewinnst, bringt mehr: die Hälfte der Größe aller Schiffe, die der Feind verloren hat, mindestens 1. "
            "Manche Anführer "
            "schulen alle Mannschaften des Reichs.",
            {num(s.crew_xp_cap)})
        .say("{163}: ships built there begin one level higher, and those in orbit gain 1 experience more a turn.",
             "{163}: Dort gebaute Schiffe beginnen eine Stufe höher, und wer dort im Orbit liegt, gewinnt je Spielzug "
             "1 Erfahrung mehr.")
        .part()
        .say(
            "Every warship in orbit at one of your colonies is repaired completely at the end of the turn and gets new "
            "ammunition. That costs nothing, and every colony can do it, even an outpost.",
            "Jedes Kriegsschiff im Orbit einer deiner Kolonien wird am Ende des Spielzugs vollständig repariert und "
            "bekommt neue Munition. Das kostet nichts, und jede Kolonie kann es, sogar ein Außenposten.")
        .say("{4}: all ships that are left are repaired right after a battle.",
             "{4}: Alle übrigen Schiffe werden gleich nach einem Kampf repariert.")
        .say("{23}: the ship repairs itself during the battle.", "{23}: Das Schiff repariert sich im Kampf.")
        .say(
            "Ships of a race with the trait {r460} repair themselves during and after a battle without any technology. "
            "So does a whole fleet with an officer who is an engineer.",
            "Schiffe eines Volkes mit der Eigenschaft {r460} reparieren sich im Kampf und danach ohne jede "
            "Technologie, ebenso eine ganze Flotte mit einem Offizier, der Ingenieur ist.");
}

void leaders(RuleWriter& w) {
    const sim::LeaderRules& l = w.rules().leaders;
    w.page("leaders", "Leaders", "Anführer", "heroes officers governor hire dismiss level",
           "Helden Offiziere Gouverneur anheuern entlassen Rang Stufe");
    for (std::size_t k = 1; k + 1 < l.level_start.size(); ++k) {
        w.fact("Level %1", "Stufe %1", "from %2 experience", "ab %2 Erfahrung",
               {num(static_cast<std::int64_t>(k) + 1), num(l.level_start[k])});
    }
    const auto last = l.level_start.size() - 1;
    w.fact("Level %1", "Stufe %1", "from %2, only with {t473}", "ab %2, nur mit {t473}",
           {num(static_cast<std::int64_t>(last) + 1), num(l.level_start[last])})
        .say(
            "Leaders offer themselves by chance. The longer the last offer is ago, the likelier the next one; the more "
            "leaders you have, the rarer. You can have %1 ship officers and %1 colony leaders.",
            "Anführer bieten sich zufällig an. Je länger das letzte Angebot her ist, desto eher kommt das nächste; je "
            "mehr Anführer du hast, desto seltener. Du kannst %1 Schiffsoffiziere und %1 Kolonieführer haben.",
            {num(l.max_per_kind)})
        .say(
            "The trait {r463} brings more offers, {r462} fewer. If you say no at first, the offer stays open for %1 "
            "turns.",
            "Die Eigenschaft {r463} bringt mehr Angebote, {r462} weniger. Sagst du zuerst Nein, bleibt das Angebot %1 "
            "Spielzüge offen.",
            {num(l.offer_lifetime + 1)})
        .part()
        .say(
            "An officer serves on one ship; many of his gifts help the whole fleet in battle. A colony leader helps "
            "all your colonies at his star. Both gain 1 experience a turn, officers more in battles you win by hand.",
            "Ein Offizier dient auf einem Schiff; viele seiner Talente helfen im Kampf der ganzen Flotte. Ein "
            "Kolonieführer hilft allen deinen Kolonien bei seinem Stern. Beide gewinnen je Spielzug 1 Erfahrung, "
            "Offiziere in selbst gewonnenen Kämpfen mehr.")
        .say(
            "An officer dies with his ship, a colony leader when you lose the last colony at his star. Whoever you "
            "dismiss may come back one day, one level "
            "higher and dearer.",
            "Ein Offizier stirbt mit seinem Schiff, ein Kolonieführer, wenn du die letzte Kolonie bei seinem Stern "
            "verlierst. Wen du entlässt, der kommt vielleicht eines "
            "Tages wieder, eine Stufe höher und teurer.")
        .say("{179}: an officer survives the loss of his ship if another of your ships comes out of the battle.",
             "{179}: Ein Offizier überlebt den Verlust seines Schiffs, wenn ein anderes deiner Schiffe den Kampf "
             "übersteht.");
    w.page("leader-pay", "Pay of leaders", "Sold der Anführer", "salary wage hire cost upkeep",
           "Gehalt Lohn Kosten Unterhalt anheuern")
        .say(
            "Every turn a leader in service costs a hundredth of what hiring the same leader would cost now, rounded "
            "up and at least 1 BC. So the pay rises with the rank. Some leaders take no pay.",
            "Ein Anführer im Dienst kostet in jedem Spielzug ein Hundertstel dessen, was seine Anheuerung jetzt kosten "
            "würde, aufgerundet und mindestens 1 BC. Der Sold steigt also mit dem Rang. Manche Anführer verlangen "
            "keinen Sold.");
}

// What the hint before the first game over a network says (net_hint.cpp), and the way to such a game (#2595).
void network(RuleWriter& w) {
    w.page("network", "Playing over a network", "Spielen im Netzwerk",
           "multiplayer computers internet address code join host firewall LAN",
           "Mehrspieler Computer Internet Adresse Code beitreten öffnen Firewall LAN")
        .say(
            "Up to eight people can play one game, each at their own computer. One computer opens the game with MULTI "
            "PLAYER, NETWORK, START in the main menu; the others join it with JOIN. They need its address and a code; "
            "both stand in the room that opens. Each code is for one person.",
            "Bis zu acht Personen können ein Spiel spielen, jede an ihrem Computer. Ein Computer öffnet das Spiel im "
            "Hauptmenü mit MEHRSPIELER, NETWORK, START, die anderen treten mit JOIN bei. Sie brauchen seine Adresse "
            "und einen Code; beides steht im Raum, der sich öffnet. Jeder Code ist für eine Person.")
        .say(
            "All need the same version of the game, the same rules and the same mods. Each has their own language and "
            "settings.",
            "Alle brauchen dieselbe Version des Spiels, dieselben Regeln und dieselben Mods. Sprache und Einstellungen "
            "hat jede Person für sich.")
        .part()
        .say(
            "Everything that goes over the line is encrypted. Each of you sees the address of the other in the "
            "network. The computer that opens the game calculates it and can see everything in it, so play with "
            "people you trust.",
            "Alles, was über die Leitung geht, ist verschlüsselt. Ihr seht gegenseitig eure Adressen im Netzwerk. Der "
            "Computer, der das Spiel öffnet, berechnet es und kann alles darin sehen: Spielt mit Leuten, denen ihr "
            "vertraut.")
        .say(
            "Only your home network can join. CHANGE in the room lets people of other homes in; that is off again in "
            "the next game, and your router has to pass on UDP port %1.",
            "Nur dein Heimnetz kann beitreten. ÄNDERN im Raum lässt auch Leute aus anderen Haushalten herein; beim "
            "nächsten Spiel ist das wieder aus, und dein Router muss den UDP-Port %1 weiterleiten.",
            {num(kUsualPort)})
        .say(
            "Windows may ask whether the game may use the network: private networks are enough if it knows your home "
            "network as one.",
            "Windows fragt vielleicht, ob das Spiel das Netzwerk benutzen darf: Private Netzwerke genügen, wenn dein "
            "Heimnetz dort als privat gilt.")
        .part()
        .say(
            "You play one after the other, and your map opens when it is your turn. If the line breaks, your seat "
            "stays yours: JOIN and one click on the game lead back, without a code.",
            "Ihr spielt nacheinander, und deine Karte öffnet sich, wenn du dran bist. Bricht die Verbindung ab, bleibt "
            "dein Platz dir: JOIN und ein Klick auf das Spiel führen ohne Code zurück.");
}

}  // namespace

void empire_pages(RuleWriter& w) {
    w.heading("Other empires", "Andere Reiche");
    contact(w);
    treaties(w);
    trade(w);
    mood(w);
    spies(w);
    council(w);
    votes(w);
    network(w);
}

void travel_pages(RuleWriter& w) {
    w.heading("Ships and leaders", "Schiffe und Anführer");
    speed(w);
    obstacles(w);
    blockade(w);
    crews(w);
    leaders(w);
}

}  // namespace openmoo2::app
