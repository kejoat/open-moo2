// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The table of fault_words.hpp.
#include "openmoo2/campaign/fault_words.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/core/log.hpp"

namespace openmoo2::campaign {
namespace {

// "%1" is the first of the values and "%s" the station, both ids; "%k1" is a value that is none (a key, a name).
// `file_*`: what somebody who writes the file by hand needs beside it, in brackets; empty = nothing.
struct Words {
    Fault fault;
    std::string_view en, de;
    std::string_view file_en{}, file_de{};
};
constexpr std::array kWords{
    Words{Fault::no_such_station, "The way leads to \"%1\", and there is no such station. Choose where it goes.",
          "Der Weg führt zu \"%1\", und diese Station gibt es nicht. Wähle, wohin er führt.",
          "\"start\" and \"to\" name the \"id\" of a station", "\"start\" und \"to\" nennen die \"id\" einer Station"},
    Words{Fault::circle, "The way back to \"%1\" makes a circle: the campaign would never end.",
          "Der Weg zurück zu \"%1\" ist ein Kreis: Die Kampagne hätte kein Ende."},
    Words{Fault::never_reached, "Nobody ever gets to \"%1\": no way leads there.",
          "Zu \"%1\" kommt niemand: Kein Weg führt dorthin.", "no \"to\" and no \"start\" names it",
          "kein \"to\" und kein \"start\" nennt sie"},
    Words{Fault::link_never_taken,
          "The way to \"%1\" is never taken: the way to \"%2\" stands before it and fits first.",
          "Den Weg zu \"%1\" geht niemand: Der Weg zu \"%2\" steht davor und passt schon.",
          "the first of the \"links\" that fits counts; one without \"on\" fits every result but \"lost\", so it "
          "belongs at the end",
          "von den \"links\" zählt der erste, der passt; einer ohne \"on\" passt zu jedem Ergebnis außer \"lost\" und "
          "gehört darum ans Ende"},
    Words{Fault::nothing_wins, "The map \"%s\" cannot be won: it needs a goal that must be reached.",
          "Die Karte \"%s\" ist nicht zu gewinnen: Sie braucht ein Ziel, das erreicht werden muss.",
          "a goal with \"need\": \"required\", or \"usual_victory\": \"wins_map\", or the effect \"end_map\"",
          "ein Ziel mit \"need\": \"required\", oder \"usual_victory\": \"wins_map\", oder die Wirkung \"end_map\""},
    Words{Fault::victory_leads_nowhere, "After a victory on \"%s\" the story stops: it needs a way or an ending.",
          "Nach einem Sieg auf \"%s\" hört die Geschichte auf: Sie braucht einen Weg oder ein Ende.",
          "in \"links\": { \"on\": \"won\", \"to\": ... }", "in \"links\": { \"on\": \"won\", \"to\": ... }"},
    Words{Fault::result_leads_nowhere, "When \"%s\" ends with \"%1\", the story stops: that needs a way, too.",
          "Endet \"%s\" mit \"%1\", hört die Geschichte auf: Auch das braucht einen Weg.",
          "in \"links\": { \"on\": \"%1\", \"to\": ... }", "in \"links\": { \"on\": \"%1\", \"to\": ... }"},
    Words{Fault::no_way_fits,
          "When no condition on the ways of \"%s\" is true, the story stops: a last way without one is missing.",
          "Trifft an den Wegen von \"%s\" keine Bedingung zu, hört die Geschichte auf: Es fehlt ein letzter Weg ohne.",
          "a last one of the \"links\" without \"when\"", "ein letzter der \"links\" ohne \"when\""},
    Words{
        Fault::nothing_to_bring, "Nothing can come along to \"%s\": no map comes before it.",
        "Zu \"%s\" kann nichts mitkommen: Vor dieser Karte kommt keine andere.",
        "\"bring\" takes what the player had at the end of an earlier map; \"at_start\" gives something on any map",
        "\"bring\" nimmt, was der Spieler am Ende einer früheren Karte hatte; \"at_start\" gibt auf jeder Karte etwas"},
    Words{Fault::no_reserve, "On Hard, the fleet coming to \"%s\" can be empty. Check that the map can still be won.",
          "Auf Schwer kann die Flotte für \"%s\" leer sein. Prüfe, ob die Karte dann noch zu gewinnen ist.",
          "set at_least and reserve in bring.ships", "setze at_least und reserve in bring.ships"},
    Words{Fault::officers_stay,
          "A ship with an officer aboard cannot come to \"%s\": neither this map nor a later one takes leaders.",
          "Ein Schiff mit Offizier an Bord kann nicht zu \"%s\" mitkommen: Weder diese Karte noch eine spätere nimmt "
          "Anführer mit.",
          "\"leaders\": {} in \"bring\"", "\"leaders\": {} in \"bring\""},
    Words{Fault::leader_earlier, "Leader %1 is part of the story on \"%s\" but could already join an empire on \"%2\".",
          "Anführer %1 gehört auf \"%s\" zur Geschichte, kann aber schon auf \"%2\" in Dienst treten.",
          "reserve the leader on earlier maps with \"reserved_leaders\"",
          "sperre den Anführer auf früheren Karten mit \"reserved_leaders\""},
    Words{Fault::leader_brought,
          "Leader %1 could come along to \"%s\". A reservation keeps the leader waiting, a gift needs a free leader.",
          "Anführer %1 könnte nach \"%s\" mitkommen. Bei einer Sperre wartet er, als Geschenk muss er frei sein.",
          "check \"bring\" and \"reserved_leaders\" together", "prüfe \"bring\" und \"reserved_leaders\" zusammen"},
    Words{Fault::no_such_result, "A way waits for the result \"%1\", but nothing on \"%s\" gives it.",
          "Ein Weg wartet auf das Ergebnis \"%1\", aber nichts auf \"%s\" führt dazu.",
          "won and lost are always there; others come from { \"do\": \"end_map\", \"outcome\": \"%1\" }",
          "won und lost gibt es immer; andere kommen von { \"do\": \"end_map\", \"outcome\": \"%1\" }"},
    Words{Fault::line_without_result,
          "A line of the page after \"%s\" waits for the result \"%1\", but nothing on the map gives it.",
          "Eine Zeile der Seite nach \"%s\" wartet auf das Ergebnis \"%1\", aber nichts auf der Karte führt dazu.",
          "\"result_lines\"; won and lost are always there", "\"result_lines\"; won und lost gibt es immer"},
    Words{Fault::no_such_empire, "There is no empire \"%1\" on this map.",
          "Auf dieser Karte gibt es kein Reich \"%1\".", "the ids in \"empires\"", "die ids in \"empires\""},
    Words{Fault::no_such_place, "There is no place \"%1\" on this map.", "Auf dieser Karte gibt es keinen Ort \"%1\".",
          "the ids in \"places\"", "die ids in \"places\""},
    Words{Fault::no_such_goal, "There is no goal \"%1\" on this map.", "Auf dieser Karte gibt es kein Ziel \"%1\".",
          "the ids in \"goals\"", "die ids in \"goals\""},
    Words{Fault::no_such_event, "There is no event \"%1\" on this map.",
          "Auf dieser Karte gibt es kein Ereignis \"%1\".", "the ids in \"triggers\"", "die ids in \"triggers\""},
    Words{Fault::no_such_variable, "The campaign remembers nothing with the name \"%1\".",
          "Die Kampagne merkt sich nichts mit dem Namen \"%1\".", "the ids in \"variables\", at the top of the file",
          "die ids in \"variables\", oben in der Datei"},
    Words{
        Fault::no_such_group, "No event of this map brings the ships \"%1\".",
        "Kein Ereignis dieser Karte bringt die Schiffe \"%1\".",
        "the effect \"create_ships\" with \"group\": \"%1\" makes them, or \"ships\" in \"bring\" with this group",
        "die Wirkung \"create_ships\" mit \"group\": \"%1\" macht sie, oder \"ships\" in \"bring\" mit dieser Gruppe"},
    Words{Fault::no_such_design, "There is no ship \"%1\" on this map.", "Auf dieser Karte gibt es kein Schiff \"%1\".",
          "the ids in \"designs\"", "die ids in \"designs\""},
    Words{Fault::no_such_scene, "There is no scene \"%1\".", "Es gibt keine Szene \"%1\".", "the ids in \"scenes\"",
          "die ids in \"scenes\""},
    Words{Fault::same_empire_twice, "\"%1\" stands on both sides. Choose another empire for one of them.",
          "\"%1\" steht auf beiden Seiten. Wähle für eine davon ein anderes Reich.", "\"who\" and \"whom\"",
          "\"who\" und \"whom\""},
    Words{Fault::race_taken, "The race of \"%2\" is on this map already. Each one can be there once.",
          "Das Volk von \"%2\" ist schon auf dieser Karte. Jedes kann nur einmal da sein.", "\"race\": %1",
          "\"race\": %1"},
    Words{Fault::banner_taken, "The banner of \"%2\" is taken by another empire of this map.",
          "Das Banner von \"%2\" hat schon ein anderes Reich dieser Karte.", "\"banner\": %1", "\"banner\": %1"},
    Words{Fault::star_taken, "\"%1\" and \"%3\" are the same star. A star can have one name only.",
          "\"%1\" und \"%3\" sind derselbe Stern. Ein Stern kann nur einen Namen haben.", "\"star\": %2",
          "\"star\": %2"},
    Words{Fault::place_without_galaxy, "A place names a star, but every run has another galaxy. Keep this galaxy.",
          "Ein Ort nennt einen Stern, aber jedes Mal gibt es eine andere Galaxie. Behalte diese Galaxie.",
          "\"seed\" is a number then, not \"random\"", "\"seed\" ist dann eine Zahl, nicht \"random\""},
    Words{Fault::ends_at_once, "The map \"%s\" is over before it has begun.",
          "Die Karte \"%s\" ist zu Ende, bevor sie beginnt.", "\"at_start\" ends it; an event can do that after a turn",
          "\"at_start\" beendet sie; ein Ereignis kann das nach einem Spielzug"},
    Words{Fault::hold_of_human, "Only the ships of a computer player can be told to stay.",
          "Nur den Schiffen eines Computergegners kann man befehlen zu bleiben.", "\"hold\": true", "\"hold\": true"},
    Words{Fault::raid_side, "The ships \"%1\" do not belong to those who get them here.",
          "Die Schiffe \"%1\" gehören nicht zu denen, die sie hier bekommen.",
          "\"kind\": \"invader\" goes with \"who\": \"invaders\", \"monster\" with \"monsters\", every other ship with "
          "an empire",
          "\"kind\": \"invader\" passt zu \"who\": \"invaders\", \"monster\" zu \"monsters\", jedes andere Schiff zu "
          "einem "
          "Reich"},
    Words{Fault::empire_word, "An empire cannot be called \"%1\". Give it another name.",
          "Ein Reich kann nicht \"%1\" heißen. Gib ihm einen anderen Namen.",
          "\"invaders\" and \"monsters\" are those who send a raid",
          "\"invaders\" und \"monsters\" sind die, von denen ein Überfall kommt"},
    Words{Fault::true_at_once, "\"%1\" comes true after the first turn already: nothing has been counted by then.",
          "\"%1\" ist schon nach dem ersten Spielzug erfüllt: Bis dahin ist noch nichts gezählt.",
          "with \"hold_turns\": 40 it must stay so for 40 turns",
          "mit \"hold_turns\": 40 muss es 40 Spielzüge lang so bleiben"},
    Words{Fault::start_is_enough,
          "\"%1\" comes true after the first turn already: it asks for no more than the start has.",
          "\"%1\" ist schon nach dem ersten Spielzug erfüllt: Verlangt wird nicht mehr, als am Anfang da ist.",
          "\"of_start\": 150 is half as much again; or a \"hold_turns\"",
          "\"of_start\": 150 ist um die Hälfte mehr; oder ein \"hold_turns\""},
    Words{Fault::goal_too_late, "\"%1\" cannot be reached before its last turn is over (%k2).",
          "\"%1\" ist bis zu seinem letzten Spielzug nicht zu erreichen (%k3).", "\"until_turn\" is too early",
          "\"until_turn\" ist zu früh"},
    Words{Fault::goal_too_high, "\"%1\" asks for more than what is counted for it can ever be (%k2).",
          "\"%1\" verlangt mehr, als dafür je gezählt werden kann (%k3).", "the \"max\" of its counter",
          "das \"max\" seines Zählers"},
    Words{Fault::goal_lost_before, "The map is lost before \"%1\" can be reached (%k2).",
          "Die Karte ist verloren, bevor \"%1\" erreicht werden kann (%k3).",
          "a defeat or an event that ends the map comes in an earlier turn, or in the same one",
          "eine Niederlage oder ein Ereignis, das die Karte beendet, kommt in einem früheren oder demselben Spielzug"},
    Words{
        Fault::never_again,
        "Once it has gone wrong, \"%1\" can never be reached any more, but the map goes on. Let the map be lost then.",
        "Ist es einmal schiefgegangen, ist \"%1\" nie mehr zu erreichen, aber die Karte geht weiter. Lass sie dann "
        "verloren sein.",
        "in \"failures\" the same condition without \"not\", or an \"until_turn\"",
        "in \"failures\" dieselbe Bedingung ohne \"not\", oder ein \"until_turn\""},
    Words{Fault::scene_never_shown, "Nobody ever hears the scene \"%1\": nothing shows it.",
          "Die Szene \"%1\" hört niemand: Nichts zeigt sie.",
          "an effect { \"do\": \"scene\" } of a map or a step { \"show\": \"scene\" } of a sequence names it",
          "eine Wirkung { \"do\": \"scene\" } einer Karte oder ein Schritt { \"show\": \"scene\" } einer Folge nennt "
          "sie"},
    Words{
        Fault::speaker_between_maps,
        "In the scene \"%2\" the empire \"%1\" speaks, but it is shown between two maps, and there is no empire then.",
        "In der Szene \"%2\" spricht das Reich \"%1\", aber sie wird zwischen zwei Karten gezeigt, und dort gibt es "
        "keines.",
        "\"by\": { \"name\": \"a.text\" } or { \"leader\": 12 }",
        "\"by\": { \"name\": \"ein.text\" } oder { \"leader\": 12 }"},
    Words{Fault::speaker_not_on_map, "In the scene \"%2\" the empire \"%1\" speaks, and it is not on this map.",
          "In der Szene \"%2\" spricht das Reich \"%1\", und auf dieser Karte gibt es das nicht.",
          "the ids in \"empires\"", "die ids in \"empires\""},
    Words{Fault::answer_goes_back,
          "An answer in the scene \"%1\" leads to \"%2\", which does not stand behind it. A talk only goes on, so that "
          "it ends.",
          "Eine Antwort in der Szene \"%1\" führt zu \"%2\", und die steht nicht dahinter. Ein Gespräch geht nur "
          "weiter, damit es endet.",
          "\"to\" and the effect \"scene\" of an answer name a scene later in \"scenes\"; \"again\": true asks once "
          "more",
          "\"to\" und die Wirkung \"scene\" einer Antwort nennen eine spätere Szene in \"scenes\"; \"again\": true "
          "fragt noch einmal"},
    Words{
        Fault::answer_between_maps,
        "The scene \"%1\" is shown between two maps, and an answer in it needs a map. There it can only change what "
        "the campaign remembers.",
        "Die Szene \"%1\" wird zwischen zwei Karten gezeigt, und eine Antwort darin braucht eine Karte. Dort kann sie "
        "nur ändern, was die Kampagne sich merkt.",
        "\"then\": \"set_flag\" and \"add\"; \"needs\": \"flag\", \"counter\", \"difficulty\", \"chosen\" and "
        "\"race_pick\"",
        "\"then\": \"set_flag\" und \"add\"; \"needs\": \"flag\", \"counter\", \"difficulty\", \"chosen\" und "
        "\"race_pick\""},
    Words{
        Fault::no_last_answer,
        "The question in the scene \"%1\" may have no end: one answer must always be possible and end it.",
        "Die Frage in der Szene \"%1\" hat vielleicht kein Ende: Eine Antwort muss immer möglich sein und sie beenden.",
        "one answer without \"needs\" and without \"again\"", "eine Antwort ohne \"needs\" und ohne \"again\""},
    Words{Fault::no_own_words, "Give \"%1\" own words: the game has none.",
          "Gib \"%1\" eigene Worte: Das Spiel hat keine.",
          "it has no \"text\": for a part of it the player reads \"A condition of the story\"",
          "es hat keinen \"text\": Für einen Teil davon ist \"Eine Bedingung der Geschichte\" zu lesen"},
    Words{Fault::waits_in_circle, "\"%1\" never comes: it waits in a circle.", "\"%1\" kommt nie: Es wartet im Kreis.",
          "what its \"when\" waits for waits for it, too", "worauf sein \"when\" wartet, das wartet auch darauf"},
    Words{Fault::waits_for_victory, "Only a player who plays on after the victory sees this.",
          "Das sieht nur, wer nach dem Sieg weiterspielt.",
          "the condition \"after\" waits for the only \"required\" goal, and with it the map is won",
          "die Bedingung \"after\" wartet auf das einzige Ziel mit \"required\", und mit ihm ist die Karte gewonnen"},
    Words{Fault::scene_not_here, "This map never shows the scene \"%1\".", "Diese Karte zeigt die Szene \"%1\" nie.",
          "the condition \"after\" waits for it", "die Bedingung \"after\" wartet darauf"},
    Words{Fault::defeat_untold, "\"%1\" ends the map as a defeat, and the page behind it does not say why.",
          "\"%1\" beendet die Karte als Niederlage, und die Seite danach sagt nicht, warum.",
          "a line for it: \"result_lines\": [{ \"on\": \"lost\", \"text\": ... }]",
          "eine Zeile dafür: \"result_lines\": [{ \"on\": \"lost\", \"text\": ... }]"},
    Words{Fault::asked_for_alone, "Only a player who talks to that empire will ever see this.",
          "Das sieht nur, wer mit diesem Reich spricht.",
          "\"any\": [ { \"is\": \"asked_for\" ... }, { \"is\": \"turn_reached\", \"turn\": 20 } ]",
          "\"any\": [ { \"is\": \"asked_for\" ... }, { \"is\": \"turn_reached\", \"turn\": 20 } ]"},
    Words{Fault::text_missing, "A text is missing: \"%k1\" (%2).", "Ein Text fehlt: \"%k1\" (%2)."},
    Words{Fault::text_misspelt,
          "A text is missing: \"%k1\" (%2). There is one with the name \"%k3\", which nothing uses.",
          "Ein Text fehlt: \"%k1\" (%2). Es gibt einen mit dem Namen \"%k3\", den nichts benutzt."},
    Words{Fault::translation_missing, "\"%k1\" is not translated yet (%2). The other language is shown.",
          "\"%k1\" ist noch nicht übersetzt (%2). Gezeigt wird die andere Sprache."},
    Words{Fault::language_missing, "There are no texts in the language %k1 at all.",
          "In der Sprache %k1 gibt es noch gar keine Texte.",
          "the file %k2 is not there; it must have exactly this name",
          "die Datei %k2 ist nicht da; sie muss genau so heißen"},
    Words{Fault::file_passed_over, "The file %k1 is not used.", "Die Datei %k1 wird nicht benutzt.",
          "files of texts are called like text/en.json or text/pt-BR.json, a script is script/main.lua; Windows may "
          "hide a second ending such as .txt",
          "Dateien mit Texten heißen wie text/de.json oder text/pt-BR.json, ein Skript ist script/main.lua; Windows "
          "versteckt eine zweite Endung wie .txt vielleicht"},
    Words{Fault::star_name,
          "The star cannot be called \"%k1\": a name has at most %3 letters, digits and simple signs, no blank at an "
          "end and none of ][{}$#|&<=>`.",
          "So kann der Stern nicht heißen: \"%k1\". Ein Name hat höchstens %3 Buchstaben, Ziffern und einfache "
          "Zeichen, kein Leerzeichen am Rand und keines von ][{}$#|&<=>`.",
          "the place %2", "der Ort %2"},
    Words{Fault::name_cut, "The name \"%k1\" is too long: only the first %3 letters are shown.",
          "Der Name \"%k1\" ist zu lang: Nur die ersten %3 Buchstaben sind zu sehen."},
    Words{Fault::title_long,
          "The title \"%k1\" should be one line of at most %2 characters: a longer one is shown with \"...\".",
          "Der Titel \"%k1\" sollte eine Zeile mit höchstens %2 Zeichen sein: Ein längerer wird mit \"...\" gezeigt."},
    Words{Fault::text_empty, "The text \"%k1\" is empty: the player sees a page, a line or a heading without words.",
          "Der Text \"%k1\" ist leer: Zu sehen ist eine Seite, Zeile oder Überschrift ohne Worte."},
    Words{Fault::summary_long,
          "The text \"%k1\" has %2 letters: the list of campaigns shows about %3 of them at once, and the player must "
          "open a box for the rest.",
          "Der Text \"%k1\" hat %2 Zeichen: Die Liste der Kampagnen zeigt davon etwa %3 auf einmal, für den Rest muss "
          "man ein Fenster öffnen."},
    Words{Fault::unknown_placeholder, "The text \"%k1\" names something that is not there: the player would see {%k2}.",
          "Der Text \"%k1\" nennt etwas, das es nicht gibt: Zu lesen wäre {%k2}."},
    Words{Fault::letters_not_shown,
          "The text \"%k1\" has signs that the letters of the game do not have: %k2. The player sees a question mark, "
          "or a letter without its accent.",
          "Der Text \"%k1\" enthält Zeichen, die es in der Schrift des Spiels nicht gibt: %k2. Zu lesen ist dort ein "
          "Fragezeichen oder der Buchstabe ohne Akzent."},
    Words{Fault::signs_of_german_letters,
          "The text \"%k1\" has %k2. With the German game such a sign looks like an umlaut.",
          "Der Text \"%k1\" enthält %k2. Mit dem deutschen Spiel sieht so ein Zeichen wie ein Umlaut aus."},
    Words{Fault::text_too_long, "The text \"%k1\" is too long: at most %2 letters.",
          "Der Text \"%k1\" ist zu lang: höchstens %2 Buchstaben."},
    Words{Fault::not_in_languages, "The campaign has texts in the language %1, but does not offer it.",
          "Die Kampagne hat Texte in der Sprache %1, bietet sie aber nicht an.",
          "it is missing in \"languages\", so the file is not used",
          "sie fehlt in \"languages\", darum wird die Datei nicht benutzt"},
    Words{Fault::no_default_language, "The main language is %1, but the campaign does not offer it.",
          "Die Hauptsprache ist %1, aber die Kampagne bietet sie nicht an.",
          "\"default_language\" must be one of \"languages\"", "\"default_language\" muss eine von \"languages\" sein"},
    Words{Fault::number_out_of_range, "%k4 does not fit here (%1): it is a whole number from %2 to %3.",
          "%k4 passt hier nicht (%1): Möglich ist eine ganze Zahl von %2 bis %3."},
    Words{Fault::text_length, "Something must be written here (%1), at most %2 letters.",
          "Hier muss etwas stehen (%1), höchstens %2 Buchstaben."},
    Words{Fault::list_length, "There are %2 of them (%1); it can be %3 to %4.",
          "Es sind %2 davon (%1); möglich sind %3 bis %4.", "a list [ ], with commas between its entries",
          "eine Liste [ ], mit Kommas zwischen den Einträgen"},
    Words{Fault::file_too_large, "The campaign has become too large: %1 bytes in one file, at most %2 are possible.",
          "Die Kampagne ist zu groß geworden: %1 Bytes in einer Datei, höchstens %2 sind möglich."},
    Words{Fault::newer_format,
          "A newer version of the program made this campaign (format %1). What this one does not know is kept in the "
          "file and "
          "does nothing in the game.",
          "Eine neuere Version des Programms hat diese Kampagne gemacht (Format %1). Was diese nicht kennt, bleibt in "
          "der Datei "
          "und tut im Spiel nichts."},
    Words{
        Fault::other_format,
        "This campaign has the format %1, which this version of the program cannot read. A newer OpenMOO2 may be able "
        "to. It was not touched.",
        "Diese Kampagne hat das Format %1, das diese Version des Programms nicht lesen kann. Ein neueres OpenMOO2 kann "
        "es vielleicht. Sie wurde nicht angerührt."},
};

// A value for a line of the screen; a text comes from a stranger's file.
std::string shown(std::string_view value) {
    return log::untrusted(value, 60);
}

}  // namespace

Said fault_words(Fault fault, const std::vector<std::string>& values, std::string_view station,
                 std::string (*shown_id)(std::string_view)) {
    const auto value = [&](std::size_t i) { return i < values.size() ? values[i] : std::string{"?"}; };
    if (fault == Fault::not_playable_yet) {  // the only one whose value is a piece of a sentence itself
        return {"This version of the game cannot play that yet: " + shown(value(0)) + ".",
                "Das kann diese Version des Spiels noch nicht spielen: " + shown(value(1)) + "."};
    }
    const auto found = std::ranges::find(kWords, fault, &Words::fault);
    if (found == kWords.end()) {
        return {};
    }
    const auto id = [&](std::string_view text) { return shown(shown_id != nullptr ? shown_id(text) : text); };
    const auto filled = [&](std::string_view words) {
        std::string out;
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (words[i] != '%' || i + 1 == words.size()) {
                out += words[i];
                continue;
            }
            ++i;
            if (words[i] == 's') {
                out += id(station);
                continue;
            }
            const bool as_it_is = words[i] == 'k';
            i += as_it_is ? std::size_t{1} : std::size_t{0};
            const std::string text = value(static_cast<std::size_t>(words[i] - '1'));
            out += as_it_is ? shown(text) : id(text);
        }
        return out;
    };
    Said out{filled(found->en), filled(found->de)};
    if (shown_id == nullptr && !found->file_en.empty()) {
        out.en += " (" + filled(found->file_en) + ")";
        out.de += " (" + filled(found->file_de) + ")";
    }
    return out;
}

}  // namespace openmoo2::campaign
