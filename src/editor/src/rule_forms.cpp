// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of rule_forms.hpp. The limits are those of the game's reader (campaign/src/reader.cpp); the test "every
// form at its limits" holds both together.
#include "openmoo2/editor/rule_forms.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/sim/mission.hpp"

namespace openmoo2::editor {
namespace {

constexpr std::int64_t kFar = 1'000'000'000, kMostPoints = 1'000'000;

// ---- fields that many parts have ----
Slot who(Said ask = {"Which empire?", "Welches Reich?"}) {
    return {.member = "who", .kind = SlotKind::empire, .ask = ask};
}
Slot whom() {
    return {.member = "whom", .kind = SlotKind::empire, .ask = {"Which other empire?", "Welches andere Reich?"}};
}
Slot against(Said add) {
    Slot out = whom();
    out.optional = true;
    out.add = add;
    return out;
}
Slot place(Said ask = {"Where? Click a star on the map.", "Wo? Klicke einen Stern auf der Karte an."}) {
    return {.member = "place", .kind = SlotKind::place, .ask = ask};
}
Slot maybe_place() {
    Slot out = place();
    out.optional = true;
    out.add = {"where", "wo"};
    return out;
}
Slot amount(std::string_view member, Said one, Said many, std::int64_t usual = 1,
            Said ask = {"How many, at least?", "Wie viele mindestens?"}) {
    return {.member = member, .kind = SlotKind::amount, .ask = ask, .usual = usual, .one = one, .many = many};
}
// One that counts as 1 when the file leaves it out.
Slot count(Said one, Said many) {
    Slot out = amount("count", one, many);
    out.optional = true;
    out.simple = true;
    out.add = {"how many", "wie viele"};
    return out;
}
Slot hull(bool simple = false) {
    return {.member = "hull",
            .kind = SlotKind::word,
            .ask = {"Warships of which size, at least?", "Kriegsschiffe welcher Größe mindestens?"},
            .optional = true,
            .add = {"what size", "wie groß"},
            .simple = simple,
            .words = {{"0", {"class 1 or larger", "ab Klasse 1"}},
                      {"1", {"class 2 or larger", "ab Klasse 2"}},
                      {"2", {"class 3 or larger", "ab Klasse 3"}},
                      {"3", {"class 4 or larger", "ab Klasse 4"}},
                      {"4", {"class 5 or larger", "ab Klasse 5"}},
                      {"5", {"class 6", "Klasse 6"}}},
            .numbered = true};
}
Slot orbit() {
    return {.member = "orbit",
            .kind = SlotKind::word,
            .ask = {"Which orbit, from the inside? Empty ones count, too.",
                    "Welche Umlaufbahn, von innen? Auch leere zählen mit."},
            .optional = true,
            .add = {"which orbit", "welche Umlaufbahn"},
            .words = {{"0", {"orbit 1", "Umlaufbahn 1"}},  // a star has five; one of them may be empty (#2726)
                      {"1", {"orbit 2", "Umlaufbahn 2"}},
                      {"2", {"orbit 3", "Umlaufbahn 3"}},
                      {"3", {"orbit 4", "Umlaufbahn 4"}},
                      {"4", {"orbit 5", "Umlaufbahn 5"}}},
            .numbered = true};
}
Slot group(Said ask = {"Which ships?", "Welche Schiffe?"}) {
    return {.member = "group", .kind = SlotKind::group, .ask = ask};
}
std::vector<SlotWord> treaties(bool none) {
    std::vector<SlotWord> out{{"non_aggression", {"a non-aggression pact", "einen Nichtangriffspakt"}},
                              {"alliance", {"an alliance", "ein Bündnis"}},
                              {"trade", {"a trade treaty", "einen Handelsvertrag"}},
                              {"research", {"a research treaty", "einen Forschungsvertrag"}}};
    if (none) {
        out.push_back({"none", {"no treaty", "keinen Vertrag"}});
    }
    return out;
}
Slot treaty(bool none) {
    return {.member = "treaty",
            .kind = SlotKind::word,
            .ask = {"Which treaty?", "Welcher Vertrag?"},
            .words = treaties(none)};
}

constexpr Said kShip{"ship", "Schiff"}, kShips{"ships", "Schiffe"};
constexpr Said kTurn{"turn", "Spielzug"}, kTurns{"turns", "Spielzüge"};
constexpr Said kColony{"colony", "Kolonie"}, kColonies{"colonies", "Kolonien"};
constexpr Said kBattle{"battle", "Schlacht"}, kBattles{"battles", "Schlachten"};
constexpr Said kSpy{"spy", "Spion"}, kSpies{"spies", "Spione"};

Slot share(Slot slot) {
    slot.share = true;
    return slot;
}
Slot at_least(Slot slot, std::int64_t least, std::int64_t step) {
    slot.least = least;
    slot.step = step;
    return slot;
}
// What belongs to a count itself (#2927): its name for the player, its largest number, and whether a bar shows it.
Slot count_shown() {
    return {.member = "show",
            .kind = SlotKind::text,
            .ask = {"What is the count called for the player?", "Wie heißt die Zahl für den Spieler?"},
            .optional = true,
            .add = {"the player sees the count", "der Spieler sieht die Zahl"},
            .of_count = true};
}
Slot count_most() {
    return {.member = "max",
            .kind = SlotKind::whole,
            .ask = {"How large can it get at most?", "Wie groß kann sie höchstens werden?"},
            .optional = true,
            .add = {"a largest number", "eine höchste Zahl"},
            .usual = 10,
            .of_count = true};
}
Slot count_bar() {
    return {.member = "bar",
            .kind = SlotKind::truth,
            .ask = {"With a bar beside the number?", "Mit einem Balken neben der Zahl?"},
            .optional = true,
            .add = {"with a bar", "mit einem Balken"},
            .words = {{"true", {"with a bar", "mit einem Balken"}}, {"false", {"as a number", "als Zahl"}}},
            .of_count = true};
}

std::vector<Form> make_conditions() {
    std::vector<Form> out;
    const auto add = [&out](Form form) { out.push_back(std::move(form)); };
    using enum FormGroup;
    add({.name = "turn_reached",
         .group = time,
         .title = {"A turn is reached", "Ein Spielzug ist erreicht"},
         .sentence = {"turn {turn} is reached", "Spielzug {turn} ist erreicht"},
         .slots = {amount("turn", {}, {}, 20, {"Which turn?", "Welcher Spielzug?"})},
         .simple = true});
    add({.name = "after",
         .group = time,
         .title = {"Some turns after something", "Einige Spielzüge nach etwas"},
         .sentence = {"{turns} or more since {event}", "{turns} oder mehr seit: {event}"},
         .slots = {at_least(amount("turns", kTurn, kTurns, 5,
                                   {"How many turns later, at least?", "Wie viele Spielzüge später mindestens?"}),
                            0, 1),
                   {.member = "event", .kind = SlotKind::past, .ask = {"After what?", "Wonach?"}}},
         .simple = true});
    add({.name = "owns_star",
         .group = places,
         .title = {"Somebody holds a place", "Jemand hält einen Ort"},
         .sentence = {"{who} holds {place}", "{who} hält {place}"},
         .slots = {who(), place()},
         .simple = true});
    add({.name = "owns_systems",
         .group = places,
         .title = {"Somebody holds systems", "Jemand hält Systeme"},
         .sentence = {"{who} holds {count}", "{who} hält {count}"},
         .slots = {who(), share(amount("count", {"system", "System"}, {"systems", "Systeme"}, 3))},
         .simple = true});
    add({.name = "colonies",
         .group = places,
         .title = {"Somebody has colonies", "Jemand hat Kolonien"},
         .sentence = {"{who} has {count}[ at {place}]", "{who} hat {count}[ bei {place}]"},
         .slots = {who(), share(amount("count", kColony, kColonies, 3)), maybe_place()}});
    add({.name = "population",
         .group = places,
         .title = {"Somebody has people", "Jemand hat Einwohner"},
         .sentence = {"{who} has a population of {at_least}[ at {place}]",
                      "{who} hat eine Bevölkerung von {at_least}[ bei {place}]"},
         .slots = {who(), share(at_least(amount("at_least", {}, {}, 20), -kFar, 1)), maybe_place()}});
    add({.name = "building",
         .group = places,
         .title = {"Somebody has a building", "Jemand hat ein Gebäude"},
         .sentence = {"{who} has {number}[ at {place}][ in {count}]", "{who} hat {number}[ bei {place}][ in {count}]"},
         .slots = {who(),
                   {.member = "number",
                    .kind = SlotKind::building,
                    .ask = {"Which building?", "Welches Gebäude?"},
                    .least = 1,
                    .most = kMostBuilding,
                    .usual = 1},
                   maybe_place(),
                   [] {
                       Slot s = count(kColony, kColonies);
                       s.simple = false;
                       return s;
                   }()}});
    add({.name = "treasury",
         .group = empires,
         .title = {"Somebody has money", "Jemand hat Geld"},
         .sentence = {"{who} has {at_least}", "{who} hat {at_least}"},
         .slots = {who(), at_least(amount("at_least", {"BC", "BC"}, {"BC", "BC"}, 500), -kFar, 50)},
         .simple = true});
    add({.name = "income",
         .group = empires,
         .title = {"Somebody earns money", "Jemand verdient Geld"},
         .sentence = {"{who} earns {at_least} each turn", "{who} verdient {at_least} je Spielzug"},
         .slots = {who(), at_least(amount("at_least", {"BC", "BC"}, {"BC", "BC"}, 50), -kFar, 5)}});
    add({.name = "contact",
         .group = empires,
         .title = {"Two empires know each other", "Zwei Reiche kennen sich"},
         .sentence = {"{who} has met {whom}", "{who} kennt dieses Reich: {whom:a}"},
         .slots = {who(), whom()}});
    const auto side = [](Slot slot, About only) {
        slot.only = only;
        return slot;
    };
    add({.name = "asked_for",
         .group = empires,
         .title = {"The player opens a talk", "Der Spieler beginnt ein Gespräch"},
         .sentence = {"{who} has opened a talk with {whom} in this turn",
                      "{who} hat in diesem Spielzug ein Gespräch mit {whom:d} begonnen"},
         .slots = {side(who(), About::player), side(whom(), About::rival)}});
    add({.name = "treaty",
         .group = empires,
         .title = {"Two empires have a treaty", "Zwei Reiche haben einen Vertrag"},
         .sentence = {"{who} has {treaty} with {whom}", "{who} hat {treaty} mit {whom:d}"},
         .slots = {who(), treaty(false), whom()},
         .simple = true});
    add({.name = "war",
         .group = empires,
         .title = {"Two empires are at war", "Zwei Reiche führen Krieg"},
         .sentence = {"{who} is at war with {whom}", "{who} führt Krieg gegen {whom:a}"},
         .slots = {who(), whom()},
         .simple = true});
    add({.name = "eliminated",
         .group = empires,
         .title = {"An empire is destroyed", "Ein Reich ist vernichtet"},
         .sentence = {"{who} is destroyed", "{who} ist vernichtet"},
         .slots = {who()},
         .about = About::rival,
         .simple = true});
    add({.name = "won_council",
         .group = empires,
         .title = {"Somebody wins the vote", "Jemand gewinnt die Wahl"},
         .sentence = {"{who} has won the vote of the council", "{who} hat die Wahl im Rat gewonnen"},
         .slots = {who()}});
    add({.name = "hungry_turns",
         .group = empires,
         .title = {"Somebody goes hungry", "Jemand hungert"},
         .sentence = {"{who} had a hungry colony[ for {count}]", "{who} hatte eine hungernde Kolonie[, {count} lang]"},
         .slots = {who(), count(kTurn, kTurns)}});
    add({.name = "self_fed",
         .group = empires,
         .title = {"All colonies feed themselves", "Alle Kolonien ernähren sich"},
         .sentence = {"{who} grows its own food in all colonies", "{who} erzeugt in allen Kolonien genug Nahrung"},
         .slots = {who()}});
    add({.name = "colonies_lost",
         .group = empires,
         .title = {"Somebody loses colonies", "Jemand verliert Kolonien"},
         .sentence = {"{who} has lost {count}", "{who} hat verloren: {count}"},
         .slots = {who(), count(kColony, kColonies)}});
    add({.name = "ships_at",
         .group = ships,
         .title = {"Ships at a place", "Schiffe an einem Ort"},
         .sentence = {"{who} has {count} at {place}[, {hull}]", "{who} hat {count} bei {place}[, {hull}]"},
         .slots = {who(), count(kShip, kShips), place(), hull()},
         .simple = true});
    add({.name = "ships",
         .group = ships,
         .title = {"Ships anywhere", "Schiffe irgendwo"},
         .sentence = {"{who} has {count}[, {hull}]", "{who} hat {count}[, {hull}]"},
         .slots = {who(), count(kShip, kShips), hull()}});
    add({.name = "ships_moving",
         .group = ships,
         .title = {"Ships under way", "Schiffe unterwegs"},
         .sentence = {"{who} has {count} under way", "{who} hat {count} unterwegs"},
         .slots = {who(), count(kShip, kShips)}});
    add({.name = "troops_at",
         .group = ships,
         .title = {"Troops on the ground", "Truppen am Boden"},
         .sentence = {"{who} has {count}[ at {place}]", "{who} hat {count}[ bei {place}]"},
         .slots = {who(), count({"unit of troops", "Truppeneinheit"}, {"units of troops", "Truppeneinheiten"}),
                   maybe_place()}});
    add({.name = "group_alive",
         .group = ships,
         .title = {"Ships of a group are left", "Schiffe einer Gruppe leben"},
         .sentence = {"of {group} {count} are left", "von {group} gibt es noch {count}"},
         .slots = {group(), count(kShip, kShips)}});
    add({.name = "group_lost",
         .group = ships,
         .title = {"A group of ships is lost", "Eine Gruppe ist verloren"},
         .sentence = {"{group}: all of them are lost", "{group}: alle sind verloren"},
         .slots = {group()},
         .simple = true});
    add({.name = "group_at",
         .group = ships,
         .title = {"A group reaches a place", "Eine Gruppe erreicht einen Ort"},
         .sentence = {"{group}: {count} at {place}", "{group}: {count} bei {place}"},
         .slots = {group(), count(kShip, kShips), place()},
         .simple = true});
    add({.name = "explored",
         .group = places,
         .title = {"Somebody has seen a place", "Jemand hat einen Ort gesehen"},
         .sentence = {"{who} has explored {place}", "{who} hat erkundet: {place}"},
         .slots = {who(), place()},
         .simple = true});
    add({.name = "guard_gone",
         .group = places,
         .title = {"No monster at a place", "Kein Monster an einem Ort"},
         .sentence = {"no monster guards {place} any more", "kein Monster bewacht mehr {place}"},
         .slots = {place()},
         .simple = true});
    const auto battle = [&](std::string_view name, Said title, Said sentence) {
        add({.name = name,
             .group = battles,
             .title = title,
             .sentence = sentence,
             .slots = {who(), count(kBattle, kBattles), against({"against whom", "gegen wen"}), maybe_place()}});
    };
    battle("battle_won", {"Somebody wins battles", "Jemand gewinnt Schlachten"},
           {"{who} has won {count}[ against {whom}][ at {place}]",
            "{who} hat gewonnen: {count}[, Gegner: {whom}][ bei {place}]"});
    battle("battle_lost", {"Somebody loses battles", "Jemand verliert Schlachten"},
           {"{who} has lost {count}[ against {whom}][ at {place}]",
            "{who} hat verloren: {count}[, Gegner: {whom}][ bei {place}]"});
    battle("battle_fought", {"Somebody fights battles", "Jemand schlägt Schlachten"},
           {"{who} has fought {count}[ against {whom}][ at {place}]",
            "{who} hat geschlagen: {count}[, Gegner: {whom}][ bei {place}]"});
    add({.name = "ships_lost",
         .group = battles,
         .title = {"Somebody loses ships", "Jemand verliert Schiffe"},
         .sentence = {"{who} has lost {count}[ to {whom}][, {hull}]",
                      "{who} hat verloren: {count}[, an {whom:d}][, {hull}]"},
         .slots = {who(), count(kShip, kShips), against({"to whom", "an wen"}), hull()}});
    add({.name = "ships_destroyed",
         .group = battles,
         .title = {"Somebody destroys ships", "Jemand zerstört Schiffe"},
         .sentence = {"{who} has destroyed {count}[ of {whom}][, {hull}]",
                      "{who} hat zerstört: {count}[, von {whom:d}][, {hull}]"},
         .slots = {who(), count(kShip, kShips), against({"whose", "wessen"}), hull()}});
    add({.name = "beat_guardian",
         .group = battles,
         .title = {"The guardian is defeated", "Der Wächter ist besiegt"},
         .sentence = {"{who} has defeated the guardian", "{who} hat den Wächter besiegt"},
         .slots = {who()}});
    add({.name = "beat_invaders",
         .group = battles,
         .title = {"The invaders are defeated", "Die Invasoren sind besiegt"},
         .sentence = {"{who} has taken the home of the invaders", "{who} hat die Heimat der Invasoren erobert"},
         .slots = {who()}});
    add({.name = "technology",
         .group = science,
         .title = {"Somebody knows a technology", "Jemand kennt eine Technologie"},
         .sentence = {"{who} knows {number}", "{who} kennt {number}"},
         .slots = {who(),
                   {.member = "number",
                    .kind = SlotKind::technology,
                    .ask = {"Which technology?", "Welche Technologie?"},
                    .least = 0,
                    .most = kMostTechnology,
                    .usual = 100}},
         .simple = true});
    add({.name = "technologies",
         .group = science,
         .title = {"Somebody knows many of them", "Jemand kennt viele davon"},
         .sentence = {"{who} knows {count}[, {since}]", "{who} kennt {count}[, {since}]"},
         .slots = {who(),
                   amount("count", {"technology", "Technologie"}, {"technologies", "Technologien"}, 10),
                   {.member = "since",
                    .kind = SlotKind::word,
                    .ask = {"Counted from when on?", "Ab wann gezählt?"},
                    .optional = true,
                    .add = {"only new ones", "nur neue"},
                    .words = {{"start", {"new ones on this map", "neue auf dieser Karte"}}}}}});
    add({.name = "leader",
         .group = science,
         .title = {"A leader is employed", "Ein Anführer ist im Dienst"},
         .sentence = {"{who} employs {number}", "{who} beschäftigt {number}"},
         .slots = {who(),
                   {.member = "number",
                    .kind = SlotKind::leader,
                    .ask = {"Which leader?", "Welcher Anführer?"},
                    .least = 0,
                    .most = kMostLeader,
                    .usual = 0}}});
    const auto spying = [&](std::string_view name, Said title, Said sentence, Said one, Said many, bool other) {
        Form form{
            .name = name, .group = science, .title = title, .sentence = sentence, .slots = {who(), count(one, many)}};
        if (other) {
            form.slots.push_back(against({"from whom", "von wem"}));
        }
        add(std::move(form));
    };
    spying("thefts", {"Somebody steals knowledge", "Jemand stiehlt Wissen"},
           {"{who} has stolen {count}[ from {whom}]", "{who} hat gestohlen: {count}[, von {whom:d}]"},
           {"technology", "Technologie"}, {"technologies", "Technologien"}, true);
    spying("spies_lost", {"Somebody loses spies", "Jemand verliert Spione"},
           {"{who} has lost {count}", "{who} hat verloren: {count}"}, kSpy, kSpies, false);
    spying("spies_caught", {"Somebody catches spies", "Jemand fängt Spione"},
           {"{who} has caught {count}", "{who} hat gefasst: {count}"}, kSpy, kSpies, false);
    add({.name = "flag",
         .group = story,
         .title = {"The story remembers it", "Die Geschichte weiß es"},
         .sentence = {"the story remembers: {variable}", "die Geschichte weiß: {variable}"},
         .slots = {{.member = "variable",
                    .kind = SlotKind::flag,
                    .ask = {"What does the story remember?", "Was weiß die Geschichte?"}}}});
    add({.name = "counter",
         .group = story,
         .title = {"A count of the story", "Eine Zahl der Geschichte"},
         .sentence = {"{variable} is {at_least} or more[, at most {max}][, shown as {show}][ {bar}]",
                      "{variable} ist {at_least} oder mehr[, höchstens {max}][, zu sehen als {show}][ {bar}]"},
         .slots = {{.member = "variable", .kind = SlotKind::counter, .ask = {"Which count?", "Welche Zahl?"}},
                   at_least(amount("at_least", {}, {}, 3), -kFar, 1),
                   count_shown(),
                   count_most(),
                   count_bar()}});
    add({.name = "goal",
         .group = story,
         .title = {"A goal is reached", "Ein Ziel ist erreicht"},
         .sentence = {"this goal is {state}: {goal}", "dieses Ziel ist {state}: {goal}"},
         .slots = {{.member = "goal", .kind = SlotKind::goal, .ask = {"Which goal?", "Welches Ziel?"}},
                   {.member = "state",
                    .kind = SlotKind::word,
                    .ask = {"In which state?", "In welchem Zustand?"},
                    .optional = true,
                    .words = {{"reached", {"reached", "erreicht"}},
                              {"failed", {"failed", "verfehlt"}},
                              {"open", {"still open", "noch offen"}}}}},
         .simple = true});
    add({.name = "difficulty",
         .group = story,
         .title = {"How hard the game is", "Wie schwer das Spiel ist"},
         .sentence = {"the game is {level}", "das Spiel ist {level}"},
         .slots = {
             {.member = "level",
              .kind = SlotKind::word,
              .ask = {"On which level?", "Auf welcher Stufe?"},
              .words = {
                  {"easy", {"easy", "leicht"}}, {"normal", {"normal", "normal"}}, {"hard", {"hard", "schwer"}}}}}});
    return out;
}

std::vector<Form> make_effects() {
    std::vector<Form> out;
    const auto add = [&out](Form form) { out.push_back(std::move(form)); };
    using enum FormGroup;
    const Slot variable{.member = "variable",
                        .kind = SlotKind::flag,
                        .ask = {"What does the story remember?", "Was weiß die Geschichte?"}};
    add({.name = "message",
         .group = story,
         .title = {"The player reads something", "Der Spieler liest etwas"},
         .sentence = {"the player reads[, from {from}]: {text}", "der Spieler liest[, von {from:d}]: {text}"},
         .slots = {{.member = "from",
                    .kind = SlotKind::empire,
                    .ask = {"Who writes it?", "Wer schreibt es?"},
                    .optional = true,
                    .add = {"who writes", "wer schreibt"},
                    .simple = true},
                   {.member = "text",
                    .kind = SlotKind::text,
                    .ask = {"What does the player read?", "Was liest der Spieler?"}}},
         .simple = true});
    add({.name = "scene",
         .group = story,
         .title = {"Somebody speaks (a scene)", "Jemand spricht (eine Szene)"},
         .sentence = {"this scene is shown: {scene}", "diese Szene wird gezeigt: {scene}"},
         .slots = {{.member = "scene", .kind = SlotKind::scene, .ask = {"Which scene?", "Welche Szene?"}}}});
    add({.name = "show_goal",
         .group = story,
         .title = {"A hidden goal appears", "Ein verborgenes Ziel erscheint"},
         .sentence = {"this goal appears: {goal}", "dieses Ziel erscheint: {goal}"},
         .slots = {{.member = "goal", .kind = SlotKind::goal, .ask = {"Which goal?", "Welches Ziel?"}}},
         .simple = true});
    add({.name = "end_goal",
         .group = story,
         .title = {"A goal is over", "Ein Ziel ist zu Ende"},
         .sentence = {"this goal counts as {state}: {goal}", "dieses Ziel gilt als {state}: {goal}"},
         .slots = {{.member = "goal", .kind = SlotKind::goal, .ask = {"Which goal?", "Welches Ziel?"}},
                   {.member = "state",
                    .kind = SlotKind::word,
                    .ask = {"How does it end?", "Wie endet es?"},
                    .words = {{"reached", {"reached", "erreicht"}}, {"failed", {"failed", "verfehlt"}}}}}});
    add({.name = "end_map",
         .group = story,
         .title = {"The map ends", "Die Karte endet"},
         .sentence = {"the map ends with {outcome}", "die Karte endet mit {outcome}"},
         .slots = {{.member = "outcome", .kind = SlotKind::result, .ask = {"How does it end?", "Wie endet sie?"}}},
         .simple = true});
    add({.name = "set_flag",
         .group = story,
         .title = {"The story remembers", "Die Geschichte merkt sich"},
         .sentence = {"the story {value}: {variable}", "die Geschichte {value}: {variable}"},
         .slots = {variable,
                   {.member = "value",
                    .kind = SlotKind::truth,
                    .ask = {"Remember it or forget it?", "Merken oder vergessen?"},
                    .words = {{"true", {"remembers", "merkt sich"}}, {"false", {"forgets", "vergisst"}}}}}});
    add({.name = "add",
         .group = story,
         .title = {"The story counts", "Die Geschichte zählt"},
         .sentence = {"{variable} changes by {value}[, at most {max}][, shown as {show}][ {bar}]",
                      "{variable} ändert sich um {value}[, höchstens {max}][, zu sehen als {show}][ {bar}]"},
         .slots = {{.member = "variable", .kind = SlotKind::counter, .ask = {"Which count?", "Welche Zahl?"}},
                   {.member = "value",
                    .kind = SlotKind::whole,
                    .ask = {"By how much? Less than 0 takes away.", "Um wie viel? Unter 0 nimmt weg."},
                    .least = -kFar},
                   count_shown(),
                   count_most(),
                   count_bar()}});
    add({.name = "give_money",
         .group = empires,
         .title = {"Somebody gets money", "Jemand bekommt Geld"},
         .sentence = {"{who} gets {amount}", "{who} bekommt {amount}"},
         .slots = {who(), at_least(amount("amount", {"BC", "BC"}, {"BC", "BC"}, 200,
                                          {"How much? Less than 0 takes away.", "Wie viel? Unter 0 nimmt weg."}),
                                   -kFar, 50)},
         .simple = true});
    const Slot leader{.member = "number",
                      .kind = SlotKind::leader,
                      .ask = {"Which leader?", "Welcher Anführer?"},
                      .least = 0,
                      .most = kMostLeader};
    const Slot kind{.member = "kind",
                    .kind = SlotKind::word,
                    .ask = {"What is reserved?", "Was ist gesperrt?"},
                    .words = {{"leader", {"leader", "Anführer"}}}};
    add({.name = "give_leader",
         .group = science,
         .title = {"A leader joins an empire", "Ein Anführer tritt in Dienst"},
         .sentence = {"{who} hires {number} for free", "{who} stellt {number} kostenlos ein"},
         .slots = {who(), leader},
         .simple = true});
    add({.name = "allow",
         .group = science,
         .title = {"Release a reserved leader", "Einen gesperrten Anführer freigeben"},
         .sentence = {"release {kind} {number} for all empires", "{kind} {number} für alle Reiche freigeben"},
         .slots = {kind, leader}});
    add({.name = "forbid",
         .group = science,
         .title = {"Reserve a leader", "Einen Anführer sperren"},
         .sentence = {"reserve {kind} {number} for the story", "{kind} {number} für die Geschichte sperren"},
         .slots = {kind, leader}});
    add({.name = "give_technology",
         .group = science,
         .title = {"Somebody learns something", "Jemand lernt etwas"},
         .sentence = {"{who} learns {number}", "{who} lernt {number}"},
         .slots = {who(),
                   {.member = "number",
                    .kind = SlotKind::technology,
                    .ask = {"Which technology?", "Welche Technologie?"},
                    .least = 0,
                    .most = kMostTechnology,
                    .usual = 100}},
         .simple = true});
    add({.name = "give_building",
         .group = places,
         .title = {"Somebody gets a building", "Jemand bekommt ein Gebäude"},
         .sentence = {"{who} gets {number} at {place}[, {orbit}]", "{who} bekommt {number} bei {place}[, {orbit}]"},
         .slots = {who(),
                   {.member = "number",
                    .kind = SlotKind::building,
                    .ask = {"Which building?", "Welches Gebäude?"},
                    .least = 1,
                    .most = kMostBuilding,
                    .usual = 1},
                   place(),
                   orbit()}});
    add({.name = "create_colony",
         .group = places,
         .title = {"Somebody gets a colony", "Jemand bekommt eine Kolonie"},
         .sentence = {"{who} gets a colony at {place}[ with a population of {count}][, {orbit}]",
                      "{who} bekommt eine Kolonie bei {place}[ mit einer Bevölkerung von {count}][, {orbit}]"},
         .slots = {who(),
                   place(),
                   {.member = "count",
                    .kind = SlotKind::amount,
                    .ask = {"How many people?", "Wie viele Einwohner?"},
                    .optional = true,
                    .add = {"how many people", "wie viele Einwohner"},
                    .most = sim::kMissionPeople,
                    .usual = 3},
                   orbit()}});
    Slot which = orbit();
    which.optional = false;
    add({.name = "change_planet",
         .group = places,
         .title = {"A planet is another one", "Ein Planet wird anders"},
         .sentence = {"the planet in {orbit} at {place} is now {climate}, with {minerals}[, {size}]",
                      "der Planet in {orbit} bei {place} ist jetzt {climate}, mit {minerals}[, {size}]"},
         .slots = {which,
                   place(),
                   {.member = "climate",
                    .kind = SlotKind::word,
                    .ask = {"What is it like there? From hostile to rich in life.",
                            "Wie ist es dort? Von feindlich bis voller Leben."},
                    .words = {{"0", {"poisonous", "giftig"}},
                              {"1", {"full of radiation", "verstrahlt"}},
                              {"2", {"bare rock", "nackter Fels"}},
                              {"3", {"a desert", "eine Wüste"}},
                              {"4", {"icy", "eisig"}},
                              {"5", {"covered with water", "voller Wasser"}},
                              {"6", {"a marsh", "ein Sumpf"}},
                              {"7", {"dry", "trocken"}},
                              {"8", {"like the Earth", "wie die Erde"}},
                              {"9", {"a paradise", "ein Paradies"}}},
                    .numbered = true},
                   {.member = "minerals",
                    .kind = SlotKind::word,
                    .ask = {"How much is in the ground?", "Wie viel liegt im Boden?"},
                    .words = {{"0", {"hardly any minerals", "kaum Bodenschätzen"}},
                              {"1", {"few minerals", "wenigen Bodenschätzen"}},
                              {"2", {"the usual minerals", "normalen Bodenschätzen"}},
                              {"3", {"many minerals", "vielen Bodenschätzen"}},
                              {"4", {"very many minerals", "sehr vielen Bodenschätzen"}}},
                    .numbered = true},
                   {.member = "size",
                    .kind = SlotKind::word,
                    .ask = {"How large is it?", "Wie groß ist er?"},
                    .optional = true,
                    .add = {"another size", "eine andere Größe"},
                    .words = {{"0", {"as small as a moon", "klein wie ein Mond"}},
                              {"1", {"smaller than most", "kleiner als die meisten"}},
                              {"2", {"of the usual size", "normal groß"}},
                              {"3", {"larger than most", "größer als die meisten"}},
                              {"4", {"a giant", "ein Riese"}}},
                    .numbered = true}}});
    add({.name = "reveal_star",
         .group = places,
         .title = {"Somebody sees a place", "Jemand sieht einen Ort"},
         .sentence = {"{who} sees {place}", "{who} sieht {place}"},
         .slots = {who(), place()},
         .simple = true});
    Slot getter = who({"Whose ships are they?", "Wessen Schiffe sind das?"});
    getter.raiders = true;
    add({.name = "create_ships",
         .group = ships,
         .title = {"Ships appear", "Schiffe erscheinen"},
         .sentence = {"{who} gets {count} {design} at {place}[, called {group}][, {hold}]",
                      "{who} bekommt {count} {design} bei {place}[, genannt {group}][, {hold}]"},
         .raid = {"a raid of {who} at {place}: {count} {design}[, called {group}][, {hold}]",
                  "ein Überfall von {who:d} bei {place}: {count} {design}[, genannt {group}][, {hold}]"},
         .slots = {getter,
                   {.member = "count",
                    .kind = SlotKind::amount,
                    .ask = {"How many ships?", "Wie viele Schiffe?"},
                    .optional = true,
                    .add = {"how many", "wie viele"},
                    .simple = true,
                    .most = sim::kMissionShipsPerOrder,
                    .usual = 2,
                    .one = {"x", "x"},
                    .many = {"x", "x"}},
                   {.member = "design", .kind = SlotKind::design, .ask = {"Which ships?", "Welche Schiffe?"}},
                   place(),
                   {.member = "group",
                    .kind = SlotKind::group,
                    .ask = {"What are these ships called?", "Wie heißen diese Schiffe?"},
                    .optional = true,
                    .add = {"a name for them", "ein Name für sie"}},
                   {.member = "hold",
                    .kind = SlotKind::truth,
                    .ask = {"Do they stay where they are? Otherwise a raid leaves after one attack.",
                            "Bleiben sie, wo sie sind? Ein Überfall geht sonst nach einem Angriff."},
                    .optional = true,
                    .add = {"they stay there", "sie bleiben dort"},
                    .words = {{"true", {"they stay there", "sie bleiben dort"}},
                              {"false", {"they may leave", "sie dürfen weg"}}}}},
         .simple = true});
    add({.name = "remove_group",
         .group = ships,
         .title = {"A group of ships leaves", "Eine Gruppe verschwindet"},
         .sentence = {"these ships disappear: {group}", "diese Schiffe verschwinden: {group}"},
         .slots = {group()}});
    add({.name = "remove_ships",
         .group = ships,
         .title = {"All ships of an empire leave", "Alle Schiffe eines Reiches weg"},
         .sentence = {"{who} loses all ships without a name", "{who} verliert alle Schiffe ohne Namen"},
         .slots = {who()},
         .about = About::rival});
    add({.name = "order",
         .group = ships,
         .title = {"Ships stay or are free", "Schiffe bleiben oder sind frei"},
         .sentence = {"{group}: {order}", "{group}: {order}"},
         .slots = {group(),
                   {.member = "order",
                    .kind = SlotKind::word,
                    .ask = {"What do they do?", "Was tun sie?"},
                    .words = {{"stay", {"they stay where they are", "sie bleiben, wo sie sind"}},
                              {"free", {"they are free again", "sie sind wieder frei"}}}}}});
    add({.name = "game_event",
         .group = places,
         .title = {"The roads between the stars close", "Die Wege im All sind zu"},
         .sentence = {"for {turns} {event}", "{turns} lang {event}"},
         .slots = {{.member = "event",
                    .kind = SlotKind::word,
                    .ask = {"What happens?", "Was geschieht?"},
                    .words = {{"closed_road",
                               {"no ship leaves for another star", "fliegt kein Schiff zu einem anderen Stern"}}}},
                   {.member = "turns",
                    .kind = SlotKind::amount,
                    .ask = {"For how long?", "Wie lange?"},
                    .most = sim::kMissionClosedTurns,
                    .usual = 5,
                    .one = kTurn,
                    .many = kTurns}}});
    add({.name = "set_treaty",
         .group = empires,
         .title = {"Two empires sign a treaty", "Zwei Reiche schließen einen Vertrag"},
         .sentence = {"{who} has {treaty} with {whom} from now on", "{who} hat ab jetzt {treaty} mit {whom:d}"},
         .slots = {who(), treaty(true), whom()},
         .simple = true});
    add({.name = "declare_war",
         .group = empires,
         .title = {"Somebody declares war", "Jemand erklärt Krieg"},
         .sentence = {"{who} declares war on {whom}", "{who} erklärt {whom:d} den Krieg"},
         .slots = {who(), whom()},
         .about = About::rival,
         .simple = true});
    add({.name = "lock_treaty",
         .group = empires,
         .title = {"War or peace stays", "Krieg oder Frieden bleibt"},
         .sentence = {"between {who} and {whom} nothing changes for {turns}",
                      "zwischen {who:d} und {whom:d} ändert sich nichts, {turns} lang"},
         .slots = {who(), whom(), amount("turns", kTurn, kTurns, 20, {"For how long?", "Wie lange?"})}});
    add({.name = "change_relation",
         .group = empires,
         .title = {"Two empires like each other", "Zwei Reiche mögen sich"},
         .sentence = {"{who} and {whom} think better of each other by {amount}",
                      "{who} und {whom} denken besser voneinander, um {amount}"},
         .slots = {who(),
                   whom(),
                   {.member = "amount",
                    .kind = SlotKind::amount,
                    .ask = {"By how much? Less than 0 is worse.", "Um wie viel? Unter 0 ist schlechter."},
                    .least = -200,
                    .most = 200,
                    .usual = 20,
                    .step = 5}}});
    return out;
}

Slot in_a_row() {
    return {.member = "hold_turns",
            .kind = SlotKind::amount,
            .ask = {"For how many turns in a row?", "Wie viele Spielzüge hintereinander?"},
            .optional = true,
            .add = {"for some turns", "einige Spielzüge lang"},
            .simple = true,
            .usual = 5,
            .one = kTurn,
            .many = kTurns};
}
Slot own_words() {
    return {.member = "text",
            .kind = SlotKind::text,
            .ask = {"In your own words:", "In eigenen Worten:"},
            .optional = true,
            .add = {"own words", "eigene Worte"}};
}

}  // namespace

const Slot* Form::slot(std::string_view member) const noexcept {
    const auto at = std::ranges::find(slots, member, &Slot::member);
    return at != slots.end() ? &*at : nullptr;
}

const std::vector<Form>& condition_forms() {
    static const std::vector<Form> forms = make_conditions();
    return forms;
}
const std::vector<Form>& effect_forms() {
    static const std::vector<Form> forms = make_effects();
    return forms;
}

const Form& goal_form() {
    static const Form form{
        .name = "goal",
        .sentence =
            {"[for {hold_turns}, ][until turn {until_turn}, ][{points}, ][{hidden}, ][the player reads: {text}]",
             "[{hold_turns} lang, ][bis Spielzug {until_turn}, ][{points}, ][{hidden}, ][der Spieler liest: "
             "{text}]"},
        .slots = {{.member = "need",
                   .kind = SlotKind::word,
                   .ask = {"Must the player reach this?", "Muss der Spieler das schaffen?"},
                   .words = {{"required", {"must", "muss"}}, {"optional", {"may", "kann"}}}},
                  in_a_row(),
                  {.member = "until_turn",
                   .kind = SlotKind::amount,
                   .ask = {"What is the last turn for it?", "Welcher Spielzug ist der letzte dafür?"},
                   .optional = true,
                   .add = {"until a turn", "bis zu einem Spielzug"},
                   .simple = true,
                   .usual = 80},
                  {.member = "points",
                   .kind = SlotKind::amount,
                   .ask = {"How many points is it worth?", "Wie viele Punkte ist es wert?"},
                   .optional = true,
                   .add = {"points", "Punkte"},
                   .least = 0,
                   .most = kMostPoints,
                   .usual = 100,
                   .step = 10,
                   .one = {"point", "Punkt"},
                   .many = {"points", "Punkte"}},
                  {.member = "hidden",
                   .kind = SlotKind::truth,
                   .ask = {"Does the player see it from the start?", "Sieht der Spieler es von Anfang an?"},
                   .optional = true,
                   .add = {"hidden at first", "erst verborgen"},
                   .words = {{"true", {"hidden until an event shows it", "verborgen, bis ein Ereignis es zeigt"}},
                             {"false", {"seen from the start", "von Anfang an zu sehen"}}}},
                  own_words()}};
    return form;
}
const Form& defeat_form() {
    static const Form form{.name = "defeat",
                           .sentence = {"[for {hold_turns}, ][the player reads: {text}]",
                                        "[{hold_turns} lang, ][der Spieler liest: {text}]"},
                           .slots = {in_a_row(), own_words()}};
    return form;
}
const Form& event_form() {
    static const Form form{
        .name = "event",
        .sentence = {"[again every {repeat_every}, ][note: {note}]", "[wieder alle {repeat_every}, ][Notiz: {note}]"},
        .slots = {{.member = "repeat_every",
                   .kind = SlotKind::amount,
                   .ask = {"After how many turns may it happen again?",
                           "Nach wie vielen Spielzügen darf es wieder geschehen?"},
                   .optional = true,
                   .add = {"again and again", "immer wieder"},
                   .usual = 10,
                   .one = kTurn,
                   .many = kTurns},
                  {.member = "note",
                   .kind = SlotKind::note,
                   .ask = {"A note for yourself; the player never sees it.",
                           "Eine Notiz für dich; der Spieler sieht sie nie."},
                   .optional = true,
                   .add = {"a note", "eine Notiz"},
                   .most = 500}}};
    return form;
}

const Form* condition_form(std::string_view name) {
    const auto at = std::ranges::find(condition_forms(), name, &Form::name);
    return at != condition_forms().end() ? &*at : nullptr;
}
const Form* effect_form(std::string_view name) {
    const auto at = std::ranges::find(effect_forms(), name, &Form::name);
    return at != effect_forms().end() ? &*at : nullptr;
}

const std::vector<ReadyShip>& ready_ships() {
    static const std::vector<ReadyShip> ships{
        {"warship_1", {}, 0, 1, {"warships of class 1", "Kriegsschiffe der Klasse 1"}},
        {"warship_2", {}, 1, 3, {"warships of class 2", "Kriegsschiffe der Klasse 2"}},
        {"warship_3", {}, 2, 6, {"warships of class 3", "Kriegsschiffe der Klasse 3"}},
        {"warship_4", {}, 3, 15, {"warships of class 4", "Kriegsschiffe der Klasse 4"}},
        {"warship_5", {}, 4, 30, {"warships of class 5", "Kriegsschiffe der Klasse 5"}},
        {"warship_6", {}, 5, 70, {"warships of class 6", "Kriegsschiffe der Klasse 6"}},
        {"colony_ship", "colony_ship", -1, 0, {"colony ships", "Kolonieschiffe"}},
        {"outpost_ship", "outpost_ship", -1, 0, {"outpost ships", "Außenpostenschiffe"}},
        {"transport", "transport", -1, 0, {"troop transports", "Truppentransporter"}},
        {"invader_1", "invader", -1, 0, {"invaders of class 1", "Invasoren der Klasse 1"}, 0},
        {"invader_2", "invader", -1, 0, {"invaders of class 2", "Invasoren der Klasse 2"}, 1},
        {"invader_3", "invader", -1, 0, {"invaders of class 3", "Invasoren der Klasse 3"}, 2},
        {"invader_4", "invader", -1, 0, {"invaders of class 4", "Invasoren der Klasse 4"}, 3},
        {"invader_5", "invader", -1, 0, {"invaders of class 5", "Invasoren der Klasse 5"}, 4},
        {"monster_1", "monster", -1, 0, {"monsters that lay worlds waste", "Monster, die Welten veröden"}, 0},
        {"monster_2", "monster", -1, 0, {"monsters that take over ships", "Monster, die Schiffe übernehmen"}, 1},
        {"monster_3", "monster", -1, 0, {"monsters of the strongest kind", "Monster der stärksten Art"}, 2},
        {"monster_4", "monster", -1, 0, {"monsters that never attack", "Monster, die nie angreifen"}, 3},
        {"monster_5", "monster", -1, 0, {"monsters with many heads", "Monster mit vielen Köpfen"}, 4},
    };
    return ships;
}

}  // namespace openmoo2::editor
