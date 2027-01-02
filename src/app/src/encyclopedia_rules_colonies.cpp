// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The encyclopedia's pages about colonies, money and research (encyclopedia_rules.hpp). Every sentence rests on the
// code that runs the rule: docs/re/economy.md, research.md, build-queue.md, colony-jobs.md.
#include <algorithm>
#include <array>
#include <cstddef>
#include <numeric>
#include <string>

#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/command_summary.hpp"
#include "openmoo2/sim/rule_numbers.hpp"
#include "openmoo2/ui/planet_words.hpp"
#include "rule_writer.hpp"

namespace openmoo2::app {
namespace {

constexpr int kMoraleStep = 5;     // percent of one step of morale
constexpr int kAssimilated = 240;  // the progress that makes one inhabitant loyal (Economy::apply_integration)
constexpr int kMediumPlanet = 2;   // planet size of the examples

std::string percent_of(int steps) {
    return signed_num(steps * kMoraleStep);
}

// The number of a data word as the mark that names it.
std::string word_mark(std::size_t word) {
    return "{w" + num(static_cast<std::int64_t>(word)) + "}";
}

// The technology that brings a building, as the mark that names it: its page has the number of its help record.
std::string building_mark(std::size_t building) {
    return "{" + num(sim::kBuildingHelpRecord.at(building)) + "}";
}

// Calls `line(mark, value)` for every building that gives a colony something by this row of the rules, in order of its
// number.
template <class Line>
void each_building(const sim::BuildingRow& row, Line line) {
    for (std::size_t b = 0; b < row.size(); ++b) {
        if (row[b] != 0 && sim::stays_in_colony(static_cast<int>(b))) {
            line(building_mark(b), row[b]);
        }
    }
}

void food(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    constexpr int kStarvation = 20;  // turns in which one missing food costs an inhabitant: 1000 / (2 x 25)
    w.page("food", "Food and hunger", "Nahrung und Hunger", "eat starve starvation famine farmer harvest",
           "essen hungern verhungern Hungersnot Farmer Ernte Lebensmittel")
        .say(
            "Everybody eats 1 food a turn, natives too. With the trait {r460} people eat half of it and use half a "
            "point of industry instead, with {r461} they eat nothing.",
            "Jeder isst 1 Nahrung je Spielzug, auch Eingeborene. Mit der Eigenschaft {r460} isst man nur die Hälfte "
            "und verbraucht dafür einen halben Punkt Industrie, mit {r461} gar nichts.");
    if (w.androids()) {
        w.say("Androids eat nothing, but each needs 1 industry. If it is missing, they die at once.",
              "Androiden essen nichts, brauchen aber je 1 Industrie. Fehlt sie, sterben sie sofort.");
    }
    w.say("What a farmer harvests depends on the <r339|climate>; <rule:jobs|other things> change it.",
          "Was ein Farmer erntet, hängt vom <r339|Klima> ab; <rule:jobs|anderes> verändert es noch.")
        .part()
        .say(
            "If a colony has too little, <rule:freighters|freighters> bring what others have to spare. If something "
            "is still missing, people starve: 1 missing food costs an inhabitant about every %1 turns, 4 missing food "
            "one about every %2 turns. Births go on meanwhile and can make up for it. Farmers die last, and the last "
            "one of your own people never starves.",
            "Hat eine Kolonie zu wenig, bringen <rule:freighters|Frachter>, was andere übrig haben. Fehlt dann noch "
            "etwas, verhungern Leute: 1 fehlende Nahrung kostet etwa alle %1 Spielzüge einen Einwohner, 4 fehlende "
            "etwa alle %2 Spielzüge. Geburten gehen dabei weiter und können das ausgleichen. Farmer sterben zuletzt, "
            "und der Letzte deines Volkes verhungert nie.",
            {num(kStarvation), num(kStarvation / 4)})
        .say("Food cannot be stored. What is left over is sold: 2 food give 1 BC, with the trait {r467} 1 food does.",
             "Nahrung lässt sich nicht lagern. Was übrig bleibt, wird verkauft: 2 Nahrung geben 1 BC, mit der "
             "Eigenschaft {r467} schon 1 Nahrung.")
        .part();
    each_building(e.building_food, [&w](const std::string& mark, std::int32_t value) {
        w.say(mark + ": %1 food a turn without a single farmer, on every planet.",
              mark + ": %1 Nahrung je Spielzug ganz ohne Farmer, auf jedem Planeten.", {num(value)});
    });
    if (e.tech_barren_food != 0) {
        w.say("{29}: farmers harvest %1 food where nothing grew before.",
              "{29}: Farmer ernten %1 Nahrung, wo vorher nichts wuchs.",
              {decimal(std::int64_t{e.tech_barren_food} * 5, 10, w.book().language)});
    }
    w.say("{68}: missing food is made of industry, 1 food for %1 points and %2 BC.",
          "{68}: Fehlende Nahrung entsteht aus Industrie, 1 Nahrung für %1 Punkte und %2 BC.",
          {num(e.replicator_industry), num(e.replicator_money)});
}

void freighters(RuleWriter& w) {
    w.page("freighters", "Freighters", "Frachter", "transport carry food colonists cargo",
           "Transport Nahrung Kolonisten befördern Fracht")
        .fact("For 1 food", "Je Nahrung", "1 freighter", "1 Frachter")
        .fact("For 1 colonist", "Je Kolonist", "5 freighters", "5 Frachter")
        .fact("Upkeep", "Unterhalt", "1 BC a turn for 2 in use", "1 BC je Spielzug für 2 im Einsatz")
        .say(
            "Freighters bring food to colonies that have too little and <rule:settling|colonists> to another star. "
            "They belong to the whole empire, work by themselves and are never seen on the map. Those that carry "
            "nothing cost nothing.",
            "Frachter bringen Nahrung in Kolonien, die zu wenig haben, und <rule:settling|Kolonisten> zu einem "
            "anderen Stern. Sie gehören dem ganzen Reich, arbeiten von selbst und sind nie auf der Karte zu sehen. "
            "Wer nichts trägt, kostet nichts.")
        .say("Food needs freighters also within a star system, colonists do not.",
             "Nahrung braucht auch innerhalb eines Sternsystems Frachter, Kolonisten nicht.")
        .part()
        .say(
            "If there are too few, the food is shared out and somebody <rule:food|starves> although you have enough. "
            "One order in a build list gives 5 more.",
            "Sind es zu wenige, wird die Nahrung aufgeteilt, und jemand <rule:food|hungert>, obwohl du genug hast. "
            "Ein Auftrag in einer Bauliste gibt 5 weitere.")
        .say("Freighters get neither into nor out of a colony under a <rule:blockade|blockade>.",
             "In eine Kolonie unter <rule:blockade|Blockade> kommen Frachter weder hinein noch heraus.");
}

void growth(RuleWriter& w) {
    constexpr int kRoom = 16;
    w.page("growth", "Population growth", "Bevölkerungswachstum", "grow births housing inhabitants people",
           "wachsen Geburten Wohnraum Einwohner Leute vermehren");
    for (const int people : {2, kRoom / 2, kRoom - 2}) {
        const int thousandths = sim::natural_growth(kRoom, people, people);
        w.fact("%1 people, room for %2", "%1 Einwohner, Platz für %2", "1 more in %3 turns", "1 mehr in %3 Spielzügen",
               {num(people), num(kRoom), num((1000 + thousandths - 1) / std::max(thousandths, 1))});
    }
    w.say(
         "A colony grows fastest when it is half full. One that is nearly empty or nearly full grows slowly, a full "
         "one not at all. How many fit in stands on the page <rule:population>.",
         "Eine Kolonie wächst am schnellsten, wenn sie halb voll ist. Ist sie fast leer oder fast voll, wächst sie "
         "langsam, ganz voll gar nicht. Wie viele hineinpassen, steht auf der Seite <rule:population>.")
        .part()
        .say(
            "Percentages are added to that: those of the trait {r443}, of a leader who cares for it, and of housing. A "
            "colony that builds housing puts all its spare industry into growth. 10 points for 10 inhabitants give "
            "+40%, 10 points for 20 give +20%.",
            "Dazu kommen Prozente: die der Eigenschaft {r443}, eines Anführers, der sich darum kümmert, und des "
            "Wohnungsbaus. Eine Kolonie, die Wohnungen baut, steckt ihre ganze freie Industrie ins Wachstum. 10 "
            "Punkte bei 10 Einwohnern geben +40 %, 10 Punkte bei 20 geben +20 %.")
        .say("{107}: +25%.", "{107}: +25 %.")
        .say("{193}: +50%, in place of any smaller bonus of this kind.",
             "{193}: +50 %, anstelle eines kleineren Bonus dieser Art.")
        .say("{39}: one inhabitant more every 10 turns besides, as long as there is room.",
             "{39}: außerdem alle 10 Spielzüge ein Einwohner mehr, solange Platz ist.")
        .part()
        .say("When people <rule:food|starve>, that is taken off the growth. Natives{?a and androids} never multiply.",
             "Wenn Leute <rule:food|hungern>, geht das vom Wachstum ab. Eingeborene{?a und Androiden} vermehren sich "
             "nie.");
}

void population(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    constexpr std::size_t kClimate = 7;  // of the example
    const int base = e.size_pop_base[kMediumPlanet];
    const int percent = e.climate_pop_percent[kClimate];
    w.page("population", "Largest population", "Größte Bevölkerung", "maximum limit room full inhabitants people",
           "Obergrenze Höchstzahl Platz voll Einwohner")
        .say(
            "The largest population of a planet is the base of its <r342|size> times the percentage of its "
            "<r339|climate>. Some abilities, buildings and technologies add to it.",
            "Die größte Bevölkerung eines Planeten ist die Grundzahl seiner <r342|Größe> mal dem Prozentsatz seines "
            "<r339|Klimas>. Manche Eigenschaften, Gebäude und Technologien erhöhen sie.")
        .say(std::string{"Example: size "} + word_mark(ui::kPlanetSizeWords[kMediumPlanet]) + " (%1), climate " +
                 word_mark(ui::kPlanetClimateWords[kClimate]) + " (%2%): room for %3.",
             std::string{"Beispiel: Größe "} + word_mark(ui::kPlanetSizeWords[kMediumPlanet]) + " (%1), Klima " +
                 word_mark(ui::kPlanetClimateWords[kClimate]) + " (%2 %): Platz für %3.",
             {num(base), num(percent), num(std::min((percent * base + 50) / 100, sim::kMostPeople))})
        .part()
        .say(
            "Each race has its own limit. With {r455} it is 2 to 10 higher, the more the larger the planet. With "
            "{r466} the climate counts 25 percentage points more, up to 100. For people with {r454} wet worlds are "
            "better than they look. More than %1 never fit on a planet.",
            "Jedes Volk hat seine eigene Grenze. Mit {r455} liegt sie um 2 bis 10 höher, je größer der Planet, desto "
            "mehr. Mit {r466} zählt das Klima 25 Prozentpunkte mehr, höchstens 100. Für Leute mit {r454} sind nasse "
            "Welten besser, als sie aussehen. Mehr als %1 passen auf keinen Planeten.",
            {num(sim::kMostPeople)})
        .say("{3}: +5 in every colony.", "{3}: +5 in jeder Kolonie.")
        .say("{61}: +2 in the colony.", "{61}: +2 in der Kolonie.")
        .say("{183}: the climate gets milder step by step.", "{183}: Das Klima wird Schritt für Schritt milder.")
        .part()
        .say("If the limit falls, for example because a building is gone, the people above it are lost.",
             "Sinkt die Grenze, etwa weil ein Gebäude weg ist, gehen die Einwohner darüber verloren.");
}

void jobs(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    std::int32_t least = 0;  // what a government takes off and adds, in steps of morale
    std::int32_t most = 0;
    for (const auto* row : {&e.government_food, &e.government_industry, &e.government_research}) {
        least = std::min(least, std::ranges::min(*row));
        most = std::max(most, std::ranges::max(*row));
    }
    w.page("jobs", "What a colonist makes", "Was ein Kolonist leistet",
           "output production farmer worker scientist bonus penalty percent",
           "Ertrag Produktion Leistung Farmer Arbeiter Wissenschaftler Bonus Abzug Prozent")
        .say(
            "First comes the basis: for a farmer that of the <r339|climate>, for a worker that of the "
            "<r341|minerals>, for a scientist %1 points. Traits of the race, some buildings and a few technologies add "
            "a fixed amount to it or take some off. It never falls below 1, for farmers never below 1/2, except where "
            "nothing grows.",
            "Zuerst kommt die Grundleistung: beim Farmer die des <r339|Klimas>, beim Arbeiter die der "
            "<r341|Mineralien>, beim Wissenschaftler %1 Punkte. Eigenschaften des Volkes, manche Gebäude und einige "
            "Technologien geben einen festen Betrag dazu oder ziehen etwas ab. Unter 1 fällt sie nie, bei Farmern nie "
            "unter 1/2, außer wo nichts wächst.",
            {num(e.scientist_research)})
        .part()
        .say(
            "Then the percentages of the table come on top, all counted from the basis. They are added up, never "
            "multiplied.",
            "Dann kommen die Prozente aus der Tabelle dazu, alle von der Grundleistung gerechnet. Sie werden "
            "zusammengezählt, nie multipliziert.")
        .say(
            "Example: a worker with basis 4, morale +20% and wrong gravity -25% makes 95% of 4, so 3.8. The colony "
            "adds up all its people and rounds only then.",
            "Beispiel: Ein Arbeiter mit Grundleistung 4, Moral +20 % und falscher Schwerkraft -25 % leistet 95 % von "
            "4, also 3,8. Die Kolonie zählt alle Leute zusammen und rundet erst dann.")
        .part()
        .say("What a building makes by itself comes on top of that, and no percentage changes it.",
             "Was ein Gebäude selbst erzeugt, kommt obendrauf, und kein Prozentsatz ändert es.")
        .fact("{t340}", "{t340}", "%1% or %2%", "%1 % oder %2 %",
              {num((sim::gravity_quarters(0, false, false) - 4) * 25),
               num((sim::gravity_quarters(2, false, false) - 4) * 25)})
        .fact("Morale", "Moral", "its percentage", "ihr Prozentsatz")
        .fact("Government", "Regierungsform", "%1% to %2%", "%1 % bis %2 %", {percent_of(least), percent_of(most)})
        .fact("Leader", "Anführer", "+10% or +15% for each level", "+10 % oder +15 % je Stufe")
        .fact("Conquered", "Erobert", "-25% until assimilated", "-25 % bis zur Eingliederung")
        .fact("Blockade", "Blockade", "-50%, not for scientists", "-50 %, nicht für Wissenschaftler")
        .say("More on that: <rule:morale>, <rule:governments>, <rule:conquered>, <rule:blockade>.",
             "Mehr dazu: <rule:morale>, <rule:governments>, <rule:conquered>, <rule:blockade>.");
}

void morale(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    w.page("morale", "Morale", "Moral", "happiness mood unrest barracks capital",
           "Stimmung Zufriedenheit Unruhe Kaserne Hauptstadt");
    bool barracks = false;                 // help under one of the governments
    for (std::size_t g = 0; g < 6; ++g) {  // the last two have no morale
        const RuleWriter::Values values{percent_of(e.government_morale[g]), percent_of(e.barracks_morale[g])};
        if (e.barracks_morale[g] != 0) {
            barracks = true;
            w.fact(kForms[g], kForms[g], "%1%, barracks %2%", "%1 %, Kaserne %2 %", values);
        } else if (e.government_morale[g] != 0) {
            w.fact(kForms[g], kForms[g], "%1%", "%1 %", values);
        }
    }
    if (e.mixed_races_morale != 0) {
        w.fact("Several races", "Mehrere Völker", "%1%", "%1 %", {percent_of(e.mixed_races_morale)});
    }
    each_building(e.building_morale, [&w](const std::string& mark, std::int32_t steps) {
        w.fact(mark, mark, "%1%", "%1 %", {percent_of(steps)});
    });
    if (e.tech_morale != 0) {
        w.fact("{195}", "{195}", "%1% everywhere", "%1 % überall", {percent_of(e.tech_morale)});
    }
    w.fact("Capital lost", "Hauptstadt verloren", "%1% to %2%", "%1 % bis %2 %",
           {percent_of(
                std::ranges::max(e.no_capital_morale[0], std::max(e.no_capital_morale[1], e.no_capital_morale[2]))),
            percent_of(
                std::ranges::min(e.no_capital_morale[0], std::min(e.no_capital_morale[1], e.no_capital_morale[2])))})
        .say(
            "Morale changes what farmers, workers and scientists make and the taxes the inhabitants pay: +20% morale "
            "adds 20% of the basis, -20% takes 20% off.",
            "Die Moral verändert, was Farmer, Arbeiter und Wissenschaftler leisten und was die Einwohner an Steuern "
            "zahlen: +20 % Moral geben 20 % der Grundleistung dazu, -20 % ziehen 20 % ab.")
        .part();
    if (barracks) {
        w.say(
            "Where it begins depends on your <rule:governments|government>, see the table. So does what a barracks for "
            "infantry or tanks adds; both together do not count twice.",
            "Wo sie beginnt, hängt von deiner <rule:governments|Regierungsform> ab, siehe Tabelle, ebenso, was eine "
            "Kaserne für Infanterie oder Panzer dazugibt; beide zusammen zählen nicht doppelt.");
    }
    if (e.mixed_races_morale != 0) {
        w.say("If people of several races live in a colony, morale falls; natives{?a and androids} do not count.",
              "Leben Leute mehrerer Völker in einer Kolonie, sinkt die Moral; Eingeborene{?a und Androiden} zählen "
              "nicht.")
            .say("{5}: this penalty is gone.", "{5}: Dieser Abzug entfällt.");
    }
    if (e.tech_low_government_morale != 0) {
        w.say("{147}: %1% under {r474} and {r475}, also in their better forms.",
              "{147}: %1 % unter {r474} und {r475}, auch in deren besserer Form.",
              {percent_of(e.tech_low_government_morale)});
    }
    w.say("A leader with a gift for it adds to the morale of all your colonies at the star.",
          "Ein Anführer mit Talent dafür hebt die Moral aller deiner Kolonien bei dem Stern.")
        .say("If the capital is lost, morale falls everywhere until another colony has a new {32}.",
             "Geht die Hauptstadt verloren, sinkt die Moral überall, bis eine andere Kolonie ein neues Gebäude {32} "
             "hat.")
        .part()
        .say("Under {r477} there is no morale: nothing raises it, nothing lowers it.",
             "Unter {r477} gibt es keine Moral: Nichts hebt sie, nichts senkt sie.");
}

void pollution(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    w.page("pollution", "Pollution", "Verschmutzung", "waste dirt industry loss clean environment",
           "Schmutz Umwelt Abfall Industrie Verlust sauber");
    for (std::size_t s = 0; s < e.pollution_tolerance.size(); ++s) {
        const std::string label = word_mark(ui::kPlanetSizeWords[s]);
        w.fact(label, label, "%1 without harm", "%1 ohne Schaden", {num(e.pollution_tolerance[s])});
    }
    const int clean = e.pollution_tolerance[kMediumPlanet];
    const int made = clean + 20;
    constexpr int kHalf = 50, kAll = 100;  // percent
    const bool half = e.pollution_loss_percent == kHalf;
    const int lost = ((made - clean) * e.pollution_loss_percent + kHalf) / kAll;
    const std::string rest = num(e.pollution_loss_percent);
    w.say(
         "What workers make pollutes the planet. It bears a fixed amount of it without harm, the more the larger it "
         "is.",
         "Was Arbeiter leisten, verschmutzt den Planeten. Eine feste Menge davon verträgt er ohne Schaden, je größer "
         "er ist, desto mehr.")
        .say(half ? "Of all that goes beyond, half is lost." : "Of all that goes beyond, %1% is lost.",
             half ? "Von allem, was darüber liegt, geht die Hälfte verloren."
                  : "Von allem, was darüber liegt, gehen %1 % verloren.",
             {rest})
        .say(std::string{"Example: on a planet of size "} + word_mark(ui::kPlanetSizeWords[kMediumPlanet]) +
                 " the workers make %1. %2 does no harm, " + (half ? "half" : "%4%") +
                 " of the rest is lost: %3 are left.",
             std::string{"Beispiel: Auf einem Planeten der Größe "} + word_mark(ui::kPlanetSizeWords[kMediumPlanet]) +
                 " leisten die Arbeiter %1. %2 schaden nicht, vom Rest " + (half ? "geht die Hälfte" : "gehen %4 %") +
                 " verloren: Es bleiben %3.",
             {num(made), num(clean), num(made - lost), rest})
        .part()
        .say("What most buildings make by themselves does not pollute.",
             "Was die meisten Gebäude selbst erzeugen, verschmutzt nicht.")
        .say("The only exception is {154}.", "Einzige Ausnahme ist {154}.")
        .say(
            "People with the trait {r466} do not pollute{?a, neither do androids}: the more of them live there, the "
            "less "
            "is lost.",
            "Leute mit der Eigenschaft {r466} verschmutzen nichts{?a, Androiden auch nicht}: Je mehr von ihnen dort "
            "leben, desto weniger geht verloren.")
        .part();
    int cleaners = 0;  // that the reader may see and that leave something
    each_building(e.building_clean_percent, [&](const std::string& mark, std::int32_t percent) {
        if (percent == kAll) {
            w.say(mark + ": no loss at all.", mark + ": gar kein Verlust mehr.");
        } else {
            w.say(mark + ": takes %1% of the pollution away.", mark + ": nimmt %1 % der Verschmutzung weg.",
                  {num(percent)});
            cleaners += w.shown({std::stoi(mark.substr(1))}) ? 1 : 0;
        }
    });
    if (cleaners > 1) {
        w.say("If a colony has several of them, each takes its share of what the others leave.",
              "Hat eine Kolonie mehrere davon, nimmt jedes seinen Anteil von dem, was die anderen übrig lassen.");
    }
    if (e.tech_tolerance_percent == kAll) {
        w.say("{113}: every planet bears twice as much.", "{113}: Jeder Planet verträgt doppelt so viel.");
    } else if (e.tech_tolerance_percent != 0) {
        w.say("{113}: every planet bears %1% more.", "{113}: Jeder Planet verträgt %1 % mehr.",
              {num(e.tech_tolerance_percent)});
    }
    w.say("A leader with a gift for it lowers pollution in all your colonies at the star.",
          "Ein Anführer mit Talent dafür senkt die Verschmutzung in allen deinen Kolonien bei dem Stern.");
}

// How fast conquered people are assimilated, in English and German, for the number behind it per turn.
std::array<std::string, 2> assimilation_speed(std::int32_t rate) {
    if (rate <= 0) {
        return {"never", "nie"};
    }
    if (rate >= 2 * kAssimilated) {
        const std::string each = num(rate / kAssimilated);
        return {each + " every turn", each + " in jedem Spielzug"};
    }
    if (rate >= kAssimilated) {
        return {"one every turn", "einer in jedem Spielzug"};
    }
    const std::string turns = num((kAssimilated + rate - 1) / rate);
    return {"one in " + turns + " turns", "einer in " + turns + " Spielzügen"};
}

void conquered(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    w.page("conquered", "Conquered people", "Eroberte Einwohner",
           "assimilation assimilate integrate rebellion revolt uprising foreign",
           "Assimilation Eingliederung eingliedern Aufstand Rebellion erheben fremd");
    for (std::size_t g = 0; g < kForms.size(); ++g) {
        const auto [english, german] = assimilation_speed(e.integration_rate[g]);
        w.fact(kForms[g], kForms[g], english, german);
    }
    w.say(
        "People of another race whose colony you conquer work 25% less until they are assimilated, one after the "
        "other. How long one takes depends on your form of government.",
        "Leute eines anderen Volkes, deren Kolonie du eroberst, leisten 25 % weniger, bis sie eingegliedert sind, "
        "einer nach dem anderen. Wie lange einer braucht, hängt von deiner Regierungsform ab.");
    const auto [with_building, mit_gebaeude] = assimilation_speed(e.building_integration);
    w.say("{5}: " + with_building + ", whatever the government.",
          "{5}: " + mit_gebaeude + ", egal bei welcher Regierung.");
    w.say(
         "The trait {r463} halves the time, {r462} doubles it. Your own people belong to you at once, and so do "
         "natives{?a and androids}; with {r468} everybody does.",
         "Die Eigenschaft {r463} halbiert die Zeit, {r462} verdoppelt sie. Leute deines eigenen Volkes gehören "
         "sofort dazu, ebenso Eingeborene{?a und Androiden}; mit {r468} sogar alle.")
        .part()
        .say(
            "Until then they can rise for their old empire, as long as it exists: each of them adds about 1% to the "
            "chance in every turn. If they beat your troops, the colony is theirs again.",
            "Bis dahin können sie sich für ihr altes Reich erheben, solange es das noch gibt: Jeder von ihnen bringt "
            "je Spielzug etwa 1 % Risiko. Schlagen sie deine Truppen, gehört die Kolonie wieder ihnen.")
        .say("{5}: the danger is only half as large.", "{5}: Die Gefahr ist nur halb so groß.")
        .say(
            "You can also have them killed, one a turn, but then the danger is twice as large. {r476} never allows "
            "that, not even in its better form.",
            "Du kannst sie auch töten lassen, einen je Spielzug, aber dann ist die Gefahr doppelt so groß. {r476} "
            "erlaubt das nie, auch nicht in besserer Form.")
        .say("Conquered people cannot be moved to another colony before they are assimilated.",
             "Eroberte lassen sich erst nach der Eingliederung in eine andere Kolonie bringen.");
}

void settling(RuleWriter& w) {
    w.page("settling", "Settling and moving people", "Siedeln und umziehen",
           "colony ship outpost base colonist transport found settle",
           "Kolonieschiff Außenposten Koloniebasis Kolonist gründen besiedeln umsiedeln")
        .say("{41}: founds a colony on a planet of any star you can reach, with 1 inhabitant.",
             "{41}: gründet eine Kolonie auf einem Planeten jedes Sterns, den du erreichst, mit 1 Einwohner.")
        .say("{40}: a colony builds it for another planet of its own star.",
             "{40}: Eine Kolonie baut sie für einen anderen Planeten ihres eigenen Sterns.")
        .say(
            "{109}: founds an outpost, also on asteroids and gas giants. Nobody lives there, but it "
            "<rule:speed|extends "
            "the range> of your ships like a colony. If it stands on a planet, a colony ship can later turn it into a "
            "real one.",
            "{109}: gründet einen Außenposten, auch auf Asteroiden und Gasriesen. Dort lebt niemand, aber er "
            "<rule:speed|vergrößert die Reichweite> deiner Schiffe wie eine Kolonie. Steht er auf einem Planeten, kann "
            "ein Kolonieschiff später eine echte daraus machen.")
        .part()
        .say(
            "You can also move colonists from one colony to another. At the same star that happens at once. To "
            "another star each one takes 5 <rule:freighters|freighters> until he arrives.",
            "Du kannst Kolonisten auch von einer Kolonie in eine andere bringen. Beim selben Stern geht das sofort. "
            "Zu einem anderen Stern bindet jeder 5 <rule:freighters|Frachter>, bis er ankommt.")
        .say(
            "Whoever finds no room at the end, or a <rule:blockade|blockade>, is lost. The last inhabitant cannot "
            "leave a colony.",
            "Wer am Ziel keinen Platz findet oder auf eine <rule:blockade|Blockade> trifft, ist verloren. Der letzte "
            "Einwohner kann eine Kolonie nicht verlassen.");
}

// What one government gives: "research and taxes +50%, spy defence +10", in one language.
std::string government_gives(const PlayRules& rules, std::size_t g, bool german) {
    constexpr std::size_t kCommand = 3;     // the one with more command points (Economy::player_upkeep)
    constexpr std::size_t kFirstGuard = 2;  // from here on the spy defence is always named
    constexpr int kWhole = 12;              // twelfths of a price
    const sim::EconomyRules& e = rules.economy;
    std::string out;
    const auto add = [&](const std::string& english, const std::string& of_german) {
        out += (out.empty() ? "" : ", ") + (german ? of_german : english);
    };
    const auto share = [&](const std::string& english, const std::string& of_german, int percent) {
        if (percent != 0) {
            add(english + " " + signed_num(percent) + "%", of_german + " " + signed_num(percent) + " %");
        }
    };
    const int food = e.government_food[g] * kMoraleStep;
    const int industry = e.government_industry[g] * kMoraleStep;
    if (food == industry) {
        share("food and industry", "Nahrung und Industrie", food);
    } else {
        share("food", "Nahrung", food);
        share("industry", "Industrie", industry);
    }
    const int research = e.government_research[g] * kMoraleStep;
    const int taxes = e.government_money_percent[g];
    if (research == taxes) {
        share("research and taxes", "Forschung und Steuern", research);
    } else {
        share("research", "Forschung", research);
        share("taxes", "Steuern", taxes);
    }
    if (g == kCommand) {
        share("command points", "Kommandopunkte", 50);
    }
    if (const int price = e.government_ship_price[g]; price != kWhole) {
        const int by = std::gcd(price, kWhole);
        const std::string part = num(price / by) + (by == kWhole ? "" : "/" + num(kWhole / by));
        add(by == kWhole ? "ships at " + part + " times the price" : "ships at " + part + " of the price",
            by == kWhole ? "Schiffe zum " + part + "-fachen Preis" : "Schiffe zu " + part + " des Preises");
    }
    if (const int guard = rules.espionage.gov_defence[g]; guard != 0 || g >= kFirstGuard) {
        add("spy defence " + signed_num(guard), "Spionageabwehr " + signed_num(guard));
    }
    return out;
}

void governments(RuleWriter& w) {
    w.page("governments", "Governments", "Regierungsformen", "form of government feudal democracy bonus",
           "Regierung Feudal Demokratie Diktatur Vereinigung Bonus");
    for (std::size_t g = 0; g < kForms.size(); ++g) {
        const std::string english = government_gives(w.rules(), g, false);
        if (!english.empty()) {
            w.fact(kForms[g], kForms[g], english, government_gives(w.rules(), g, true));
        }
    }
    w.say(
         "The form of government belongs to your race. You can never change to another one, but one technology "
         "improves each of them, and that counts as soon as you have it.",
         "Die Regierungsform gehört zu deinem Volk. Eine andere kannst du nie wählen, aber je eine Technologie "
         "verbessert sie, und das gilt, sobald du sie hast.")
        .say("The percentages count for what people make and pay, not for what buildings make by themselves.",
             "Die Prozente zählen für das, was Leute leisten und zahlen, nicht für das, was Gebäude selbst erzeugen.")
        .part()
        .say(
            "The government also decides about <rule:morale|morale>, about how fast <rule:conquered|conquered people> "
            "are assimilated and how much <rule:trade|treaties> bring.",
            "Die Regierung entscheidet auch über die <rule:morale|Moral>, wie schnell <rule:conquered|Eroberte> "
            "eingegliedert werden und wie viel <rule:trade|Verträge> bringen.");
}

void income(RuleWriter& w) {
    constexpr std::size_t kGold = 4, kGems = 5;  // planet specials
    const sim::EconomyRules& e = w.rules().economy;
    w.page("income", "Income and expenses", "Einnahmen und Ausgaben",
           "money tax taxes treasury upkeep maintenance credits BC", "Geld Steuer Steuern Kasse Unterhalt Kosten MC BC")
        .fact("Inhabitant", "Einwohner", "%1 BC", "%1 BC",
              {decimal(std::int64_t{e.head_tax} * 25, 100, w.book().language)})
        .fact("Gold, gems", "Gold, Edelsteine", "%1 BC, %2 BC", "%1 BC, %2 BC",
              {num(e.special_money[kGold]), num(e.special_money[kGems])});
    each_building(e.building_money_percent, [&w](const std::string& mark, std::int32_t percent) {
        w.fact(mark, mark, "%1% of that", "%1 % davon", {signed_num(percent)});
    });
    if (e.tech_money_percent != 0) {
        w.fact("{75}", "{75}", "%1% of that, everywhere", "%1 % davon, überall", {signed_num(e.tech_money_percent)});
    }
    w.fact("Industry taxed", "Besteuerte Industrie", "1 BC a point", "1 BC je Punkt")
        .fact("Spy", "Spion", "-1 BC", "-1 BC")
        .say(
            "Every inhabitant pays taxes each turn; the trait {r447} changes how much. Natives{?a and androids} pay "
            "nothing. <rule:morale|Morale> and buildings raise it, and so do some <rule:governments|governments>. "
            "These percentages are added up, never multiplied.",
            "Jeder Einwohner zahlt in jedem Spielzug Steuern; die Eigenschaft {r447} ändert, wie viel. "
            "Eingeborene{?a und Androiden} zahlen nichts. <rule:morale|Moral> und Gebäude erhöhen die Summe, ebenso "
            "manche "
            "<rule:governments|Regierungsformen>. Diese Prozente werden zusammengezählt, nie multipliziert.")
        .say(
            "The tax rate is something else: it turns 0 to 50% of the industry that the people do not need themselves "
            "into money, in all colonies. That much less is built.",
            "Der Steuersatz ist etwas anderes: Er macht in allen Kolonien 0 bis 50 % der Industrie, die die Leute "
            "nicht selbst brauchen, zu Geld. Um so viel weniger wird gebaut.")
        .part()
        .say(
            "More comes from <rule:trade-goods|trade goods>, from food that is left over and from "
            "<rule:trade|treaties>.",
            "Mehr bringen <rule:trade-goods|Handelswaren>, übrige Nahrung und <rule:trade|Verträge>.")
        .say(
            "Every turn you pay for buildings, <rule:leader-pay|leaders>, spies, <rule:freighters|freighters> in use, "
            "ships beyond your <rule:command|command points> and tribute. If that is more than you have, read "
            "<rule:deficit>.",
            "In jedem Spielzug zahlst du für Gebäude, <rule:leader-pay|Anführer>, Spione, "
            "<rule:freighters|Frachter> im Einsatz, Schiffe über deine <rule:command|Kommandopunkte> hinaus und "
            "Tribut. Ist das mehr, als du hast, hilft die Seite <rule:deficit>.");
}

void buying(RuleWriter& w) {
    const sim::EconomyRules& e = w.rules().economy;
    constexpr int kPrice = 100;
    const auto price = [&e](int done) { return num(sim::price_to_buy(e, kPrice, done)); };
    w.page("buying", "Buying production", "Produktion kaufen", "buy price cost rush hurry",
           "kaufen Kauf Preis Kosten sofort fertig")
        .fact("Second half", "Zweite Hälfte", "%1 BC a point", "%1 BC je Punkt", {num(e.buy_rate[0])})
        .fact("From 1/10 to 1/2", "Von 1/10 bis 1/2", "%1 BC a point", "%1 BC je Punkt", {num(e.buy_rate[1])})
        .fact("First tenth", "Erstes Zehntel", "%1 BC a point", "%1 BC je Punkt", {num(e.buy_rate[2])})
        .say(
            "BUY pays for all that is missing of the first item in the build list. It is ready at the end of the turn.",
            "Ein Kauf bezahlt alles, was am ersten Eintrag der Bauliste noch fehlt. Er ist am Ende des Spielzugs "
            "fertig.");
    if (e.buy_rate[0] < e.buy_rate[1] && e.buy_rate[1] <= e.buy_rate[2]) {
        w.say(
            "The less is done, the dearer is each point, so it pays to wait until half of it is there.",
            "Je weniger getan ist, desto teurer ist jeder Punkt. Es lohnt sich also zu warten, bis die Hälfte da ist.");
    }
    w.say(
         "Example: something for %1 industry costs %2 BC when nothing is done yet, %3 BC when a tenth is done, and "
         "%4 BC when half is done.",
         "Beispiel: Etwas für %1 Industrie kostet %2 BC, wenn noch nichts getan ist, %3 BC, wenn ein Zehntel getan "
         "ist, und %4 BC, wenn die Hälfte getan ist.",
         {num(kPrice), price(0), price(kPrice / 10), price(kPrice / 2)})
        .part()
        .say(
            "What the colony makes in that turn is not lost, it counts for the next item. You can buy once a turn in "
            "each colony, but not under a <rule:blockade|blockade>, and never trade goods or housing.",
            "Was die Kolonie in diesem Spielzug noch leistet, geht nicht verloren, es zählt für den nächsten Eintrag. "
            "Kaufen kannst du in jeder Kolonie einmal je Spielzug, aber nicht unter <rule:blockade|Blockade> und nie "
            "Handelswaren oder Wohnungen.")
        .say("A building you sell gives half of its price back; that, too, goes once a turn in each colony.",
             "Verkaufst du ein Gebäude, bekommst du die Hälfte seines Preises zurück; auch das geht je Kolonie einmal "
             "je Spielzug.");
}

void command(RuleWriter& w) {
    constexpr int kRate = 10;  // BC for each missing point, for people (Economy::player_upkeep)
    w.page("command", "Command points", "Kommandopunkte", "limit fleet ships support base",
           "Flotte Schiffe Grenze Unterhalt Basis")
        .fact("Every empire", "Jedes Reich", "%1", "%1", {num(sim::CommandSummary::kStart)})
        .fact("{168}", "{168}", "+1", "+1")
        .fact("{27}", "{27}", "+2", "+2")
        .fact("{169}", "{169}", "+3", "+3")
        .fact("{180}", "{180}", "+1 for each base", "+1 je Basis")
        .fact("{176}", "{176}", "+2 for each base", "+2 je Basis")
        .fact("{91}", "{91}", "+3 for each base", "+3 je Basis")
        .fact("{t473}", "{t473}", "+2 for each colony", "+2 je Kolonie")
        .fact("{92}", "{92}", "+50% of all", "+50 % auf alles")
        .say(
            "Your ships need command points: 1 for the smallest class, 2 for the next and so on up to 6. Colony "
            "ships, outpost ships and troop ships need 1 each. A new ship counts from the turn after it is built.",
            "Deine Schiffe brauchen Kommandopunkte: 1 in der kleinsten Klasse, 2 in der nächsten und so weiter bis "
            "6. Kolonie-, Außenposten- und Truppenschiffe brauchen je 1. Ein neues Schiff zählt ab dem Spielzug, "
            "nachdem es gebaut ist.")
        .say("If you have too few, nothing happens to the ships, but each missing point costs %1 BC a turn.",
             "Hast du zu wenige, passiert den Schiffen nichts, aber jeder fehlende Punkt kostet %1 BC je Spielzug.",
             {num(kRate)})
        .part()
        .say(
            "Most points come from orbital bases; each colony can have one. Better communication raises the "
            "points of all bases, and only the best technology of that kind counts. Some leaders bring points, too; "
            "only the best of them counts.",
            "Die meisten Punkte kommen von Orbitalbasen, einer je Kolonie. Bessere Nachrichtentechnik erhöht die "
            "Punkte aller "
            "Basen, dabei zählt nur die beste Technologie dieser Art. Auch manche Anführer bringen Punkte; nur der "
            "beste von ihnen zählt.");
}

void deficit(RuleWriter& w) {
    w.page("deficit", "When the money runs out", "Wenn das Geld ausgeht", "debt bankrupt deficit sell scrap broke",
           "Schulden Bankrott Pleite Verkauf verschrotten Minus")
        .fact("1.", "1.", "most buildings with upkeep", "die meisten Gebäude mit Unterhalt")
        .fact("2.", "2.", "outpost ships, then troop ships and warships",
              "Außenposten-, dann Truppen- und Kriegsschiffe")
        .fact("3.", "3.", "buildings for industry and money", "Gebäude für Industrie und Geld")
        .fact("4.", "4.", "colony ships", "Kolonieschiffe")
        .fact("5.", "5.", "spies", "Spione")
        .fact("6.", "6.", "leaders who want pay", "Anführer, die Sold verlangen")
        .fact("7.", "7.", "every building but the capital", "jedes Gebäude außer der Hauptstadt")
        .say(
            "At the end of the turn the game looks at your money together with the income of the turn. If "
            "that is below zero, your empire gives things up, one after the other, in the order of the "
            "table, until it is enough.",
            "Am Ende des Spielzugs zählt das Spiel dein Geld und die Einnahmen des Spielzugs zusammen. Liegt "
            "das unter null, gibt dein Reich eins nach dem anderen her, in der Reihenfolge der Tabelle, bis "
            "es reicht.")
        .part()
        .say(
            "The cheapest building and the weakest warship go first; some important buildings are kept longer. A "
            "building brings half of its price. A ship brings a quarter, but only at one of your colonies, so ships "
            "there go before those elsewhere.",
            "Das billigste Gebäude und das schwächste Kriegsschiff sind zuerst dran; einige wichtige Gebäude bleiben "
            "länger. Ein Gebäude bringt die Hälfte seines Preises. Ein Schiff bringt ein Viertel, aber nur bei einer "
            "deiner Kolonien; darum gehen Schiffe dort vor denen anderswo.")
        .say(
            "If you use more than a third above your <rule:command|command points>, ships go before "
            "everything else.",
            "Brauchst du mehr als ein Drittel über deine <rule:command|Kommandopunkte> hinaus, gehen Schiffe "
            "vor allem anderen.");
}

}  // namespace

void colony_pages(RuleWriter& w) {
    w.heading("Colonies", "Kolonien");
    food(w);
    freighters(w);
    growth(w);
    population(w);
    jobs(w);
    morale(w);
    pollution(w);
    conquered(w);
    settling(w);
    governments(w);
}

void money_pages(RuleWriter& w) {
    w.heading("Money and production", "Geld und Produktion");
    income(w);
    buying(w);
    w.page("trade-goods", "Trade goods", "Handelswaren", "money idle industry sell",
           "Geld ungenutzte Industrie verkaufen");
    const sim::EconomyRules& e = w.rules().economy;
    if (e.trade_goods_percent == std::array<std::int32_t, 2>{50, 100}) {
        w.say(
            "A colony that builds trade goods, or nothing, turns the industry it does not need into money: two points "
            "give 1 BC. With the trait {r467} every point gives 1 BC.",
            "Eine Kolonie, die Handelswaren oder nichts baut, macht aus der nicht benötigten Industrie Geld: Zwei "
            "Punkte geben 1 BC. Mit der Eigenschaft {r467} gibt jeder Punkt 1 BC.");
    } else {
        w.say(
            "A colony that builds trade goods, or nothing, turns the industry it does not need into money: 100 points "
            "give %1 BC. With the trait {r467} they give %2 BC.",
            "Eine Kolonie, die Handelswaren oder nichts baut, macht aus der nicht benötigten Industrie Geld: 100 "
            "Punkte geben %1 BC. Mit der Eigenschaft {r467} geben sie %2 BC.",
            {num(e.trade_goods_percent[0]), num(e.trade_goods_percent[1])});
    }
    command(w);
    deficit(w);
    w.page("climate-upkeep", "Upkeep in harsh climates", "Unterhalt in rauen Klimazonen",
           "building cost maintenance toxic radiated desert", "Gebäude Kosten giftig verstrahlt Wüste");
    for (std::size_t c = 0; c < e.maintenance_percent.size(); ++c) {
        if (e.maintenance_percent[c] != 0) {
            const std::string label = word_mark(ui::kPlanetClimateWords[c]);
            w.fact(label, label, "+%1%", "+%1 %", {num(e.maintenance_percent[c])});
        }
    }
    w.say("Buildings cost more upkeep every turn in these climates.",
          "Gebäude kosten in diesen Klimazonen in jedem Spielzug mehr Unterhalt.")
        .say(std::string{"Under a planetary shield the climate "} + word_mark(ui::kPlanetClimateWords[1]) +
                 " counts as " + word_mark(ui::kPlanetClimateWords[2]) + ".",
             std::string{"Unter einem Planetenschild zählt das Klima "} + word_mark(ui::kPlanetClimateWords[1]) +
                 " als " + word_mark(ui::kPlanetClimateWords[2]) + ".");
}

void research_pages(RuleWriter& w) {
    w.heading("Research", "Forschung");
    // What a breakthrough takes depends on the rules of the game (#706).
    w.page("breakthrough", "Research breakthrough", "Durchbruch in der Forschung",
           "technology chance points surplus finished", "Technologie Chance Punkte Überschuss fertig")
        .say(
            "When the collected points reach the cost of a field, it is not finished yet. Only points above the cost "
            "give a chance, anew in every turn: at least 1%, with a tenth more than the cost 10%, with twice the cost "
            "100%.",
            "Erreichen die gesammelten Punkte die Kosten eines Gebiets, ist es noch nicht fertig. Erst Punkte über den "
            "Kosten geben eine Chance, in jedem Spielzug neu: mindestens 1 %, bei einem Zehntel mehr als den Kosten 10 "
            "%, beim Doppelten 100 %.");
    if (w.on("opt.research.keep_surplus")) {
        w.say(
            "When it succeeds, only the cost is used up: the points above it count for the next field, as the rules "
            "of this game say.",
            "Gelingt es, sind nur die Kosten verbraucht: Die Punkte darüber zählen für das nächste Gebiet, so wollen "
            "es die Regeln dieses Spiels.");
    } else {
        w.say("When it succeeds, the points are used up, also those above the cost.",
              "Gelingt es, sind die Punkte verbraucht, auch die überzähligen.");
    }
    w.say("A new target keeps the points collected so far.",
          "Bei einem neuen Ziel bleiben die bisher gesammelten Punkte erhalten.");

    // Whether the other technologies are lost depends on the rules of the game, too (#1692).
    const bool half = w.on("opt.research.repeat_each_tech_half");
    const bool all = half || w.on("opt.research.repeat_each_tech");
    w.page("one-technology", all ? "Every technology of a field" : "One technology of a field",
           all ? "Alle Technologien" : "Eine Technologie je Gebiet", "research choose lost others",
           "Forschung wählen verloren andere");
    if (all) {
        w.say("In this game a field stays open until you have all its technologies, as its rules say.",
              "In diesem Spiel bleibt ein Gebiet offen, bis du alle seine Technologien hast, so wollen es die Regeln.");
        if (half) {
            w.say("The first one costs the whole price of the field, every further one half of it.",
                  "Die erste kostet den ganzen Preis des Gebiets, jede weitere die Hälfte.");
        } else {
            w.say("Each one costs as much as the whole field.", "Jede kostet so viel wie das ganze Gebiet.");
        }
        w.say(
            "After every breakthrough you choose anew: the same field or another one. With the trait {r464} you get "
            "the next one at random, with {r465} all of them at once.",
            "Nach jedem Durchbruch wählst du neu: dasselbe Gebiet oder ein anderes. Mit der Eigenschaft {r464} "
            "bekommst du die nächste durch das Los, mit {r465} alle auf einmal.");
    } else {
        w.say(
            "A finished field normally gives only the technology that was chosen. The others can then no longer be "
            "researched: they come only from trade, spies, conquest, captured ships you scrap, leaders, events or "
            "finds at stars. With the trait {r465} you "
            "get all of them, with {r464} you cannot choose.",
            "Ein fertiges Gebiet gibt gewöhnlich nur die gewählte Technologie. Die anderen lassen sich dann nicht "
            "mehr erforschen: Sie kommen nur durch Handel, Spione, Eroberung, verschrottete erbeutete Schiffe, "
            "Anführer, Ereignisse oder Funde bei Sternen. Mit der "
            "Eigenschaft {r465} erhältst du alle, mit {r464} kannst du nicht wählen.");
    }
    w.say("The last field of each branch can be researched again and again, each time at a higher cost.",
          "Das letzte Gebiet jedes Zweigs lässt sich immer wieder erforschen, jedes Mal teurer.");
}

}  // namespace openmoo2::app
