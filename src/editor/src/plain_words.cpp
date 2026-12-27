// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The editor's own sentences for the mistakes of campaign/fault.hpp (plain_words.hpp).
#include "openmoo2/editor/plain_words.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string_view>

#include "openmoo2/core/log.hpp"
#include "openmoo2/editor/ids.hpp"

namespace openmoo2::editor {
namespace {

using campaign::Fault;

// "%1" is the first of Problem::values, "%s" the station; both are shown with spaces for the underscores.
struct Words {
    Fault fault;
    std::string_view en, de;
};
constexpr std::array kWords{
    Words{Fault::no_such_station, "The way leads to \"%1\", which is not there any more. Choose where it goes.",
          "Der Weg führt zu \"%1\", und das gibt es nicht mehr. Wähle, wohin er führt."},
    Words{Fault::circle, "The way back to \"%1\" makes a circle: the campaign would never end.",
          "Der Weg zurück zu \"%1\" ist ein Kreis: Die Kampagne hätte kein Ende."},
    Words{Fault::never_reached, "Nobody ever gets to \"%1\": no way leads there.",
          "Zu \"%1\" kommt niemand: Kein Weg führt dorthin."},
    Words{Fault::nothing_wins, "The map \"%s\" cannot be won: it needs a goal that must be reached.",
          "Die Karte \"%s\" ist nicht zu gewinnen: Sie braucht ein Ziel, das erreicht werden muss."},
    Words{Fault::victory_leads_nowhere, "After a victory on \"%s\" the story stops: it needs a way or an ending.",
          "Nach einem Sieg auf \"%s\" hört die Geschichte auf: Sie braucht einen Weg oder ein Ende."},
    Words{Fault::result_leads_nowhere, "When \"%s\" ends with \"%1\", the story stops: that needs a way, too.",
          "Endet \"%s\" mit \"%1\", hört die Geschichte auf: Auch das braucht einen Weg."},
    Words{Fault::no_such_result, "A way waits for the result \"%1\", but nothing on \"%s\" gives it.",
          "Ein Weg wartet auf das Ergebnis \"%1\", aber nichts auf \"%s\" führt dazu."},
    Words{Fault::no_such_empire, "There is no empire \"%1\" on this map.",
          "Auf dieser Karte gibt es kein Reich \"%1\"."},
    Words{Fault::no_such_place, "There is no place \"%1\" on this map.", "Auf dieser Karte gibt es keinen Ort \"%1\"."},
    Words{Fault::no_such_goal, "There is no goal \"%1\" on this map.", "Auf dieser Karte gibt es kein Ziel \"%1\"."},
    Words{Fault::no_such_variable, "The campaign remembers nothing with the name \"%1\".",
          "Die Kampagne merkt sich nichts mit dem Namen \"%1\"."},
    Words{Fault::no_such_group, "No event of this map brings the ships \"%1\".",
          "Kein Ereignis dieser Karte bringt die Schiffe \"%1\"."},
    Words{Fault::no_such_design, "There is no ship \"%1\" on this map.",
          "Auf dieser Karte gibt es kein Schiff \"%1\"."},
    Words{Fault::same_empire_twice, "\"%1\" stands on both sides. Choose another empire for one of them.",
          "\"%1\" steht auf beiden Seiten. Wähle für eine davon ein anderes Reich."},
    Words{Fault::race_taken, "The race of \"%2\" is on this map already. Each one can be there once.",
          "Das Volk von \"%2\" ist schon auf dieser Karte. Jedes kann nur einmal da sein."},
    Words{Fault::banner_taken, "The banner of \"%2\" is taken by another empire of this map.",
          "Das Banner von \"%2\" hat schon ein anderes Reich dieser Karte."},
    Words{Fault::star_taken, "\"%1\" and \"%3\" are the same star. A star can have one name only.",
          "\"%1\" und \"%3\" sind derselbe Stern. Ein Stern kann nur einen Namen haben."},
    Words{Fault::place_without_galaxy, "A place names a star, but every run has another galaxy. Keep this galaxy.",
          "Ein Ort nennt einen Stern, aber jedes Mal gibt es eine andere Galaxie. Behalte diese Galaxie."},
    Words{Fault::ends_at_once, "The map \"%s\" is over before it has begun.",
          "Die Karte \"%s\" ist zu Ende, bevor sie begonnen hat."},
    Words{Fault::hold_of_human, "Only the ships of a computer player can be told to stay.",
          "Nur den Schiffen eines Computerspielers kann man befehlen zu bleiben."},
    Words{Fault::text_missing, "A text is missing: \"%k1\" (%2).", "Ein Text fehlt: \"%k1\" (%2)."},
    Words{Fault::translation_missing, "\"%k1\" is not translated yet (%2). The other language is shown.",
          "\"%k1\" ist noch nicht übersetzt (%2). Gezeigt wird die andere Sprache."},
    Words{
        Fault::star_name,
        "The star cannot be called \"%k1\": a name has at most %3 letters, digits and simple signs, no blank at an end "
        "and "
        "none of ][{}$#|.",
        "So kann der Stern nicht heißen: \"%k1\". Ein Name hat höchstens %3 Buchstaben, Ziffern und einfache Zeichen, "
        "kein Leerzeichen am Rand und keines von ][{}$#|."},
    Words{Fault::name_cut, "The name \"%k1\" is too long: only the first %3 letters are shown.",
          "Der Name \"%k1\" ist zu lang: Nur die ersten %3 Buchstaben sind zu sehen."},
    Words{Fault::unknown_placeholder, "The text \"%k1\" names something that is not there: the player would see {%k2}.",
          "Der Text \"%k1\" nennt etwas, das es nicht gibt: Zu lesen wäre {%k2}."},
    Words{Fault::text_too_long, "The text \"%k1\" is too long: at most %2 letters.",
          "Der Text \"%k1\" ist zu lang: höchstens %2 Buchstaben."},
    Words{Fault::not_in_languages, "The campaign has texts in the language %1, but does not offer it.",
          "Die Kampagne hat Texte in der Sprache %1, bietet sie aber nicht an."},
    Words{Fault::no_default_language, "The main language is %1, but the campaign does not offer it.",
          "Die Hauptsprache ist %1, aber die Kampagne bietet sie nicht an."},
    Words{Fault::number_out_of_range, "%4 does not fit here (%1): it can be %2 to %3.",
          "%4 passt hier nicht (%1): Möglich ist %2 bis %3."},
    Words{Fault::text_length, "Something must be written here (%1), at most %2 letters.",
          "Hier muss etwas stehen (%1), höchstens %2 Buchstaben."},
    Words{Fault::list_length, "There are %2 of them (%1); it can be %3 to %4.",
          "Es sind %2 davon (%1); möglich sind %3 bis %4."},
    Words{Fault::file_too_large, "The campaign has become too large: %1 bytes in one file, at most %2 are possible.",
          "Die Kampagne ist zu groß geworden: %1 Bytes in einer Datei, höchstens %2 sind möglich."},
    Words{Fault::newer_format,
          "A newer version of the program made this campaign (%1). What this one does not know is kept as it is.",
          "Eine neuere Version des Programms hat diese Kampagne gemacht (%1). Was diese nicht kennt, bleibt, wie es "
          "ist."},
    Words{Fault::other_format, "This campaign needs another version of the program (%1). It was not touched.",
          "Diese Kampagne braucht eine andere Version des Programms (%1). Sie wurde nicht angerührt."},
    Words{Fault::not_playable_yet, "This version of the game cannot play that yet: %1.",
          "Das kann diese Version des Spiels noch nicht spielen: %1."},
};

// A value for a line of the screen; a text comes from a stranger's file.
std::string shown(std::string_view value) {
    return log::untrusted(value, 60);
}

}  // namespace

std::string plain_words(const campaign::Problem& problem, bool german) {
    if (problem.fault == Fault::cannot_open) {
        return german ? problem.text_de : problem.text;
    }
    const auto found = std::ranges::find(kWords, problem.fault, &Words::fault);
    if (problem.fault == Fault::none || found == kWords.end()) {
        const std::string& own = german && !problem.text_de.empty() ? problem.text_de : problem.text;
        return own + (german ? " (Dieser Teil wurde nicht mit dem Editor gemacht.)"
                             : " (This part was not made with the editor.)");
    }
    const std::string_view words = german ? found->de : found->en;
    std::string out;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] != '%' || i + 1 == words.size()) {
            out += words[i];
            continue;
        }
        ++i;
        if (words[i] == 's') {
            out += shown(shown_id(problem.station));
            continue;
        }
        const bool as_it_is = words[i] == 'k';  // a key, a name: no id
        i += as_it_is ? std::size_t{1} : std::size_t{0};
        const auto number = static_cast<std::size_t>(words[i] - '1');
        const std::string value = number < problem.values.size() ? problem.values[number] : std::string{"?"};
        out += shown(as_it_is ? value : shown_id(value));
    }
    return out;
}

}  // namespace openmoo2::editor
