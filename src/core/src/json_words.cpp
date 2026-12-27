// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sentences of json_words.hpp.
#include "openmoo2/core/json_words.hpp"

#include <format>
#include <string_view>
#include <utility>

namespace openmoo2 {
namespace {

// The bracket that closes this one.
std::string_view closing(std::string_view open) {
    return open == "[" ? "]" : "}";
}

}  // namespace

JsonWords json_words(const JsonParseResult& refused) {
    const std::uint32_t here = refused.error_line, other = refused.other_line;
    const std::string& found = refused.found;
    switch (refused.fault) {
        case JsonFault::empty_file:
            return {here, "the file is empty", "die Datei ist leer"};
        case JsonFault::utf16:
            return {here, "the file is saved as \"Unicode\" (UTF-16): save it again with the encoding UTF-8",
                    "die Datei ist als \"Unicode\" (UTF-16) gespeichert: Speichere sie noch einmal mit der Codierung "
                    "UTF-8"};
        case JsonFault::not_utf8:
            return {here,
                    "a letter such as \u00E4 is not saved as UTF-8: save the file again with the encoding UTF-8 (not "
                    "ANSI)",
                    "ein Buchstabe wie \u00E4 ist nicht als UTF-8 gespeichert: Speichere die Datei noch einmal mit der "
                    "Codierung UTF-8 (nicht ANSI)"};
        case JsonFault::comma_missing:
            return {other, "a comma is missing at the end of this line, or a bracket is closed too late",
                    "am Ende dieser Zeile fehlt ein Komma, oder eine Klammer schlie\u00DFt zu sp\u00E4t"};
        case JsonFault::comma_too_many:
            return {other, std::format("the last comma before {} is one too many: take it away", found),
                    std::format("das letzte Komma vor {} ist zu viel: Nimm es weg", found)};
        case JsonFault::value_missing:
            return {here,
                    std::format("before the {} something is missing (sign {} of the line)", found, refused.column),
                    std::format("vor dem {} fehlt etwas (Zeichen {} der Zeile)", found, refused.column)};
        case JsonFault::text_after_value:
            return {here,
                    std::format("from sign {} on something follows that does not belong there: a comma is missing "
                                "before it, or a quotation mark inside of a text must be written \\\"",
                                refused.column),
                    std::format("ab Zeichen {} folgt etwas, das nicht dorthin geh\u00F6rt: Davor fehlt ein Komma, oder "
                                "ein Anf\u00FChrungszeichen mitten im Text muss \\\" hei\u00DFen",
                                refused.column)};
        case JsonFault::wrong_bracket: {
            const std::string_view open = found == "]" ? "{" : "[";
            return {here,
                    std::format("here stands {}, but the {} of line {} is still open: {} must come first", found, open,
                                other, closing(open)),
                    std::format("hier steht {}, aber die Klammer {} aus Zeile {} ist noch offen: Zuerst muss {} kommen",
                                found, open, other, closing(open))};
        }
        case JsonFault::bracket_open:
            return {
                here,
                std::format("something new begins here, but the {} of line {} is still open: a {} is missing before "
                            "it",
                            found, other, closing(found)),
                std::format("hier beginnt etwas Neues, aber die Klammer {} aus Zeile {} ist noch offen: Davor fehlt "
                            "{}",
                            found, other, closing(found))};
        case JsonFault::never_closed:
            if (other == 0) {
                return {here, "the file ends in the middle: something is missing behind the last sign",
                        "die Datei h\u00F6rt mittendrin auf: Hinter dem letzten Zeichen fehlt etwas"};
            }
            return {here,
                    std::format("the file ends, but the {} of line {} is still open: a {} is missing", found, other,
                                closing(found)),
                    std::format("die Datei ist zu Ende, aber die Klammer {} aus Zeile {} ist noch offen: Es fehlt {}",
                                found, other, closing(found))};
        case JsonFault::behind_the_end:
            return {here, "the first bracket is closed already, but something follows: a } above is one too many",
                    "die erste Klammer ist schon geschlossen, aber es folgt noch etwas: Weiter oben ist eine } zu "
                    "viel"};
        case JsonFault::colon_missing:
            return {
                here, std::format("before sign {} a colon is missing behind the name: \"name\": value", refused.column),
                std::format("vor Zeichen {} fehlt hinter dem Namen ein Doppelpunkt: \"name\": Wert", refused.column)};
        case JsonFault::wrong_quotes:
            return {here, std::format("sign {}: only the straight quotation mark \" counts here", refused.column),
                    std::format("Zeichen {}: Hier gilt nur das gerade Anf\u00FChrungszeichen \"", refused.column)};
        case JsonFault::no_quotes:
            return {here,
                    std::format("sign {}: a word stands between \"quotation marks\"; only true and false have none, "
                                "and they have small letters",
                                refused.column),
                    std::format("Zeichen {}: Ein Wort steht zwischen \"Anf\u00FChrungszeichen\"; nur true und false "
                                "haben keine, und sie sind kleingeschrieben",
                                refused.column)};
        case JsonFault::remark:
            return {here, "a remark (//, /* or #) is not possible in this kind of file: take it away",
                    "Bemerkungen (//, /* oder #) gibt es in so einer Datei nicht: Nimm sie weg"};
        case JsonFault::odd_blank:
            return {here,
                    std::format("sign {} looks like a blank but is none (from a web page?): type a blank instead",
                                refused.column),
                    std::format("Zeichen {} sieht aus wie ein Leerzeichen, ist aber keines (von einer Webseite?): "
                                "Tippe dort ein Leerzeichen",
                                refused.column)};
        case JsonFault::text_not_closed:
            return {here,
                    "a text is still open at the end of this line: a quotation mark \" is missing. A new line inside "
                    "of a text is written \\n",
                    "am Ende dieser Zeile ist ein Text noch offen: Es fehlt ein Anf\u00FChrungszeichen \". Eine neue "
                    "Zeile mitten im Text hei\u00DFt \\n"};
        case JsonFault::tab_in_text:
            return {here, std::format("sign {} is a tab inside of a text: type blanks instead", refused.column),
                    std::format("Zeichen {} ist ein Tabulator mitten im Text: Nimm Leerzeichen", refused.column)};
        case JsonFault::backslash:
            return {here, std::format("near sign {}: a backslash is written twice, \\\\", refused.column),
                    std::format("bei Zeichen {}: Ein umgekehrter Schr\u00E4gstrich wird doppelt geschrieben, \\\\",
                                refused.column)};
        case JsonFault::name_twice:
            return {here, std::format("the name {} stands here for the second time", found),
                    std::format("der Name {} steht hier zum zweiten Mal", found)};
        case JsonFault::none:
            break;
    }
    // Rare ones (a number like 1.e5, thousands of brackets). Their words come from the reader, without its line.
    std::string words = refused.error;
    if (const std::string line = std::format("line {}, ", here); words.starts_with(line)) {
        words.erase(0, line.size());
    }
    return {here, std::format("this is no valid JSON ({})", words),
            std::format("das ist kein g\u00FCltiges JSON (Zeichen {})", refused.column)};
}

}  // namespace openmoo2
