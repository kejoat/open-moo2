// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// German sentences for the importer's messages, and the reason text of a damaged file.
#include "openmoo2/content/message_text.hpp"

#include <array>
#include <cstddef>
#include <utility>

#include "openmoo2/content/edition.hpp"

namespace openmoo2::content {
namespace {

struct Template {
    std::string_view key;
    std::string_view german;
};

// {0}, {1} ... are the values of the message, then its inner sentences.
constexpr std::array kGerman{
    Template{"open-read", "{0} kann nicht zum Lesen geöffnet werden."},
    Template{"read-error", "Lesefehler in {0} nach {1} Bytes."},
    Template{"folder-unreadable", "Der Ordner {0} kann nicht gelesen werden: {1}"},
    Template{"size-unknown", "Die Größe von {0} ist nicht zu ermitteln: {1}"},
    Template{"case-clash", "Zwei Dateien unterscheiden sich nur in Groß- und Kleinschreibung: {0} und {1}."},
    Template{"no-lbx-in", "In {0} liegen keine *.LBX-Dateien."},
    Template{"cannot-write", "{0} kann nicht geschrieben werden."},
    Template{"cannot-remove", "{0} kann nicht gelöscht werden: {1}"},
    Template{"cannot-rename", "{0} kann nicht in {1} umbenannt werden: {2}"},
    Template{"cannot-create", "{0} kann nicht angelegt werden."},
    Template{"write-error", "Schreibfehler in {0} nach {1} Bytes (Datenträger voll?)."},
    Template{"write-error-short", "Schreibfehler in {0} (Datenträger voll?)."},
    Template{"no-manifest", "{0} fehlt: im Datenordner {1} wurde noch nichts importiert."},
    Template{"manifest-held",
             "{0} lässt sich gerade nicht lesen; vielleicht hat ein anderes Programm die Datei offen."},
    Template{"data-folder-busy",
             "Ein anderes OpenMOO2 ändert gerade den Datenordner {0}. Warte, bis es fertig ist, oder schließe es."},
    Template{"bad-manifest-entry", "{0}: ein Eintrag der Importliste ist nicht lesbar: {1}"},
    Template{"bad-manifest", "{0} ist keine Importliste von OpenMOO2 (Format 1)."},
    Template{"unknown-edition",
             "{0} ist keine bekannte Ausgabe des Spiels. Am ähnlichsten ist {1}: {2} Dateien passen, {3} weichen ab, "
             "{4} fehlen, {5} sind zusätzlich (Urteil: {6})."},
    Template{"patch-only-source",
             "{0} ist {1}: ein Patch enthält nur einen Teil der Dateien und ist kein Spiel. Wähle zuerst das Spiel "
             "(Disc, Installation, GOG oder Steam) und den Patch als weitere Quelle."},
    Template{"target-inside-source", "Der Datenordner {0} und die Quelle {1} dürfen sich nicht enthalten."},
    Template{"target-not-ours",
             "Im Datenordner {0} liegen Dateien, die kein Import von OpenMOO2 angelegt hat (zum Beispiel {1}), "
             "vielleicht ein installiertes Spiel. Es wurde nichts geschrieben. Nenne einen leeren oder neuen Ordner: "
             "data_dir in openmoo2.ini, --data oder OPENMOO2_DATA_DIR."},
    Template{"cannot-create-data", "Der Datenordner {0} kann nicht angelegt werden: {1}"},
    Template{"imported-file-damaged", "Die importierte Datei {0} ist beschädigt."},
    Template{"copy-differs",
             "Die Kopie {0} stimmt nicht mit der Quelle {1} überein (die Quelle hat sich geändert oder das Schreiben "
             "ist fehlgeschlagen): erwartet {2}, zurückgelesen {3}."},
    Template{"not-enough-space",
             "Nicht genug freier Platz, um {0} und die Dateien danach zu kopieren: {1} MB werden gebraucht, {2} MB "
             "sind dort frei, wo {3} liegt."},
    Template{"no-appdata",
             "Der Datenordner ist nicht zu finden: die Umgebungsvariable APPDATA fehlt (nutze --data-dir oder "
             "OPENMOO2_DATA_DIR)."},
    Template{"no-home",
             "Der Datenordner ist nicht zu finden: weder XDG_DATA_HOME noch HOME ist gesetzt (nutze --data-dir oder "
             "OPENMOO2_DATA_DIR)."},
    Template{"source-is-file",
             "{0} ist eine Datei; gib den Spielordner (den mit den *.LBX-Dateien) oder ein Disc-Abbild (ISO, "
             "BIN/CUE, IMG/CCD, MDS/MDF) an."},
    Template{"folder-missing", "Der Quellordner {0} existiert nicht."},
    Template{"no-lbx-found", "In {0} und seinen Unterordnern (3 Ebenen) wurden keine *.LBX-Spieldateien gefunden."},
    Template{"disc-error", "Das Disc-Abbild lässt sich nicht lesen oder ist beschädigt ({1}): {0}"},
    Template{"archive-error", "Das Archiv lässt sich nicht lesen oder ist beschädigt ({1}): {0}"},
    Template{"archive-bad-name", "{0}: der Eintrag {1} hat einen unsicheren oder doppelten Dateinamen."},
    Template{"archive-nothing-needed", "Das Archiv {0} enthält keine der noch gebrauchten Dateien."},
    Template{"archive-no-lbx", "Im Archiv {0} gibt es keine *.LBX-Spieldateien ({1} Einträge)."},
    Template{"unpack-too-large",
             "{0} würde {1} Dateien mit {2} MiB ergeben, weit mehr als das Spiel hat. Es wird nichts "
             "entpackt."},
    Template{"unpack-no-room", "Zum Entpacken von {0} sind {1} MiB im Ordner {2} nötig, frei sind {3} MiB."},
    Template{"cannot-create-scratch", "Der Arbeitsordner {0} kann nicht angelegt werden: {1}"},
    Template{"image-nothing-needed", "Das Disc-Abbild {0} enthält keine der noch gebrauchten Dateien."},
    Template{"image-no-lbx",
             "Auf dem Disc-Abbild {0} gibt es keine *.LBX-Spieldateien (Name des Datenträgers {1}, {2} Dateien)."},
    Template{"image-bad-name", "{0}: der Name {1} einer Datei auf der Disc ist kein sicherer Dateiname."},
    Template{"cancelled", "Der Import wurde angehalten."},
    Template{"damaged-files",
             "{0}: {1} Dateien sind beschädigt ({2}) und keine andere Quelle hat sie heil. Füge eine zweite Quelle "
             "hinzu, die diese Dateien unbeschädigt hat (zum Beispiel die Disc oder eine andere Installation); sie "
             "werden dann von dort genommen."},
    Template{"damaged-files-one",
             "{0}: Eine Datei ist beschädigt ({2}) und keine andere Quelle hat sie heil. Füge eine zweite Quelle "
             "hinzu, die diese Datei unbeschädigt hat (zum Beispiel die Disc oder eine andere Installation); sie "
             "wird dann von dort genommen."},
    Template{"needed-files-missing-one",
             "{0}: Eine Datei fehlt, ohne die das Spiel nicht läuft ({2}), und keine andere Quelle hat sie. Füge "
             "eine zweite Quelle hinzu, die sie hat (zum Beispiel die Disc oder eine andere Installation); sie wird "
             "dann von dort genommen."},
    Template{
        "needed-files-missing",
        "{0}: {1} Dateien fehlen, ohne die das Spiel nicht läuft ({2}), und keine andere Quelle hat sie. Füge eine "
        "zweite Quelle hinzu, die sie hat (zum Beispiel die Disc oder eine andere Installation); sie werden dann "
        "von dort genommen."},
    // Notes of a finished import.
    Template{"note-source-no-texts",
             "{0} enthält keine der noch fehlenden Textdateien ({1}); sie sind in dieser Quelle nicht vorhanden und "
             "brauchen eine andere."},
    Template{"note-source-unusable", "{0} konnte für die englischen Texte nicht benutzt werden: {1}"},
    Template{"note-german-old",
             "Die deutschen Texte sind älter als die offiziellen von 1.31 ({0}); füge den offiziellen deutschen "
             "1.31-Patch als weitere Quelle hinzu, um die genauen 1.31-Texte zu bekommen."},
    Template{
        "note-pre131",
        "Deine Kopie ist: {0}. Sie ist älter als das offizielle 1.31, für das dieses Programm gemacht ist, geht aber "
        "auch. Hast du den offiziellen 1.31-Patch, füge ihn jetzt oder später als weitere Quelle hinzu, dann wird "
        "dein Spiel Version 1.31 ({1} Dateien weichen von 1.31 ab, und {2} Dateien eines englischen 1.31-Spiels "
        "fehlen)."},
    Template{
        "note-pre131-eg",
        "Deine Kopie ist: {0}. Sie ist älter als das offizielle 1.31, für das dieses Programm gemacht ist, geht aber "
        "auch. Hast du den offiziellen 1.31-Patch, füge ihn jetzt oder später als weitere Quelle hinzu, dann wird "
        "dein Spiel Version 1.31 ({1} Dateien weichen von 1.31 ab, zum Beispiel {3}, und {2} Dateien eines "
        "englischen 1.31-Spiels fehlen)."},
    // Version 1.1 and 1.2 without the patch (issue #1799).
    Template{
        "note-unplayable",
        "Deine Kopie ist: {0}. OpenMOO2 kann sie noch nicht spielen: Kein Spiel lässt sich beginnen oder laden, "
        "weil Dateien fehlen, die erst mit späteren Versionen kamen. Es hilft der englische offizielle Patch 1.31: "
        "Gib ihn dem Import mit dieser Kopie oder später allein, dann wird dein Spiel Version 1.31."},
    // The official patch over an older copy (issue #584).
    Template{"note-patched",
             "Deine Kopie war: {0}. Darüber wurde gelegt: {1} ({2} Dateien ersetzt oder ergänzt). Dein Spiel ist jetzt "
             "Version 1.31; deine Kopie selbst wurde nicht verändert."},
    Template{"note-patched-other-texts",
             "Den offiziellen Patch gibt es nur für die englischen und die deutschen Texte; die französischen, "
             "italienischen und spanischen Texte bleiben die deiner Kopie."},
    Template{"note-patched-english-old",
             "Die englischen Texte sind noch die deiner Kopie; der offizielle englische 1.31-Patch bringt auch sie auf "
             "1.31, jetzt oder später."},
    Template{"note-patch-changed",
             "{0} sieht aus wie: {1}. Diese Dateien fehlen aber oder sind nicht die offiziellen: {2}. Der Patch wurde "
             "nicht über deine Kopie gelegt."},
    Template{"note-patch-unknown",
             "{0} ist keiner der offiziellen 1.31-Patches, die dieses Programm an ihren Dateien erkennt; das Archiv "
             "wurde nicht über deine Kopie gelegt."},
    Template{"note-patch-unfit",
             "{0} passt nicht zu: {1} (zum Beispiel weil der Kopie die Sprache des Patches fehlt); der Patch wurde "
             "nicht über deine Kopie gelegt."},
    Template{"note-missing-taken", "{0} fehlte in {1} und wurde aus {2} genommen."},
    Template{"note-damaged-taken", "{0} war in {1} beschädigt und wurde aus {2} genommen."},
    Template{"note-files-missing",
             "In deiner Kopie fehlen {0} Dateien des Spiels: {1}. Was darin ist (Bilder, Töne oder Texte), fehlt auch "
             "im Spiel."},
    Template{"note-files-missing-one",
             "In deiner Kopie fehlt eine Datei des Spiels: {1}. Was darin ist (Bilder, Töne oder Texte), fehlt auch "
             "im Spiel."},
    Template{"note-leftover-stays",
             "{0} stammt aus einer anderen Kopie des Spiels und konnte nicht gelöscht werden. Schließe die Programme, "
             "die die Datei benutzen, und importiere noch einmal."},
    Template{"note-damaged-skipped", "{0} ist beschädigt und für dieses Spiel nicht nötig; sie wurde nicht kopiert."},
    Template{"note-damaged-kept",
             "{0} ist beschädigt und wurde trotzdem übernommen, weil du es erlaubt hast; das Spiel kann damit nicht "
             "laufen."},
    Template{"en-texts-ok", "Die englischen Texte sind die offiziellen von 1.31."},
    Template{"en-texts-ok-from",
             "Die englischen Texte sind die offiziellen von 1.31; {0} Dateien wurden aus {1} genommen, weil die "
             "Hauptquelle ältere hat."},
    Template{"en-texts-ok-from-one",
             "Die englischen Texte sind die offiziellen von 1.31; eine Datei wurde aus {1} genommen, weil die "
             "Hauptquelle eine ältere hat."},
    Template{"en-texts-missing-patch",
             "Die englischen Texte sind die von {0}, nicht die offiziellen von 1.31; diese Dateien sind in keiner der "
             "angegebenen Quellen ({1}); füge eine englische Installation (oder GOG-/Steam-Daten) als weitere Quelle "
             "hinzu."},
    Template{"en-texts-missing",
             "Die englischen Texte sind die von {0}, nicht die offiziellen von 1.31 ({1}); füge eine englische "
             "1.31-Quelle (GOG, Steam, eine englische Installation oder den offiziellen englischen 1.31-Patch) als "
             "weitere Quelle hinzu, um die genauen 1.31-Texte zu bekommen."},
};

// The known editions (edition_table.inc) in German.
struct NameRow {
    std::string_view english;
    std::string_view german;
};
constexpr std::array kGermanEditions{
    NameRow{"Retail CD content 1.1", "CD aus dem Handel, 1.1"},
    NameRow{"Retail CD content 1.30 (German box, all text sets)",
            "CD aus dem Handel, 1.30 (deutsche Box, alle Textsprachen)"},
    NameRow{"Retail CD content 1.31 (French box, all text sets)",
            "CD aus dem Handel, 1.31 (französische Box, alle Textsprachen)"},
    NameRow{"English 1.31 install (also with the community 1.50 patch)",
            "Installation 1.31, Englisch (auch mit dem Community-Patch 1.50)"},
    NameRow{"GOG/Steam digital, English (1.31 data with 1.40b-era revisions)",
            "GOG/Steam, Englisch (Daten 1.31 mit Änderungen aus der Zeit von 1.40b)"},
    NameRow{"GOG/Steam digital, German (official 1.31)", "GOG/Steam, Deutsch (offizielle Version 1.31)"},
    NameRow{"English 1.2 install (single-language, before the multilingual 1.3x data)",
            "Installation 1.2, Englisch (nur eine Sprache, vor den mehrsprachigen Daten von 1.3x)"},
    NameRow{"Official 1.31 patch, English (LBX files)", "Offizieller Patch 1.31, Englisch (LBX-Dateien)"},
    NameRow{"Official 1.31 patch, German (LBX files)", "Offizieller Patch 1.31, Deutsch (LBX-Dateien)"},
    NameRow{"Retail CD 1.1 with the official 1.31 patch (English)",
            "CD aus dem Handel, 1.1 mit dem offiziellen Patch 1.31 (Englisch)"},
    NameRow{"Retail CD 1.30 with the official 1.31 patch (English)",
            "CD aus dem Handel, 1.30 mit dem offiziellen Patch 1.31 (Englisch)"},
    NameRow{"Retail CD 1.30 with the official 1.31 patch (German)",
            "CD aus dem Handel, 1.30 mit dem offiziellen Patch 1.31 (Deutsch)"},
    NameRow{"Retail CD 1.30 with the official 1.31 patches (English and German)",
            "CD aus dem Handel, 1.30 mit den offiziellen Patches 1.31 (Englisch und Deutsch)"},
    NameRow{"English 1.2 install with the official 1.31 patch (English)",
            "Installation 1.2, Englisch, mit dem offiziellen Patch 1.31 (Englisch)"},
};

// Short names of those that are too long for a line also without their brackets.
struct ShortRow {
    std::string_view label;
    std::string_view english;
    std::string_view german;
};
constexpr std::array kShortEditions{
    ShortRow{"Retail CD 1.1 with the official 1.31 patch (English)", "CD 1.1 with patch 1.31", "CD 1.1 mit Patch 1.31"},
    ShortRow{"Retail CD 1.30 with the official 1.31 patch (English)", "CD 1.30 with patch 1.31 (English)",
             "CD 1.30 mit Patch 1.31 (Englisch)"},
    ShortRow{"Retail CD 1.30 with the official 1.31 patch (German)", "CD 1.30 with patch 1.31 (German)",
             "CD 1.30 mit Patch 1.31 (Deutsch)"},
    ShortRow{"Retail CD 1.30 with the official 1.31 patches (English and German)", "CD 1.30 with both patches 1.31",
             "CD 1.30 mit beiden Patches 1.31"},
    ShortRow{"English 1.2 install with the official 1.31 patch (English)", "English 1.2 install, patch 1.31",
             "Installation 1.2, Patch 1.31"},
};

// Replaces {0}..{9} by the values.
std::string fill(std::string_view text, const std::vector<std::string>& values) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '{' && i + 2 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '9' && text[i + 2] == '}') {
            const auto n = static_cast<std::size_t>(text[i + 1] - '0');
            if (n < values.size()) {
                out += values[n];
            }
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

// The importer's own sentences name the switch of the command line; a page has none (#2605).
std::string without_switch(std::string text) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 3> kWords{
        {{" with another --source", " as another source"}, {" with --source", ""}, {" --source", " source"}}};
    for (const auto& [from, to] : kWords) {
        for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
            text.replace(at, from.size(), to);
        }
    }
    return text;
}

}  // namespace

std::string localized_text(const Message& message, UiLanguage language) {
    if (language != UiLanguage::de || message.key.empty()) {
        return without_switch(message.text);
    }
    for (const Template& t : kGerman) {
        if (t.key == message.key) {
            std::vector<std::string> values = message.args;
            for (std::string& value : values) {
                value = edition_name(value, language);  // a value may be the name of an edition
            }
            for (const Message& m : message.inner) {
                values.push_back(localized_text(m, language));
            }
            return fill(t.german, values);
        }
    }
    return without_switch(message.text);
}

std::string edition_name(std::string_view label, UiLanguage language) {
    if (language == UiLanguage::de) {
        for (const NameRow& row : kGermanEditions) {
            if (row.english == label) {
                return std::string{row.german};
            }
        }
    }
    return std::string{label};
}

std::string short_edition_name(std::string_view label, UiLanguage language) {
    for (const ShortRow& row : kShortEditions) {
        if (row.label == label) {
            return std::string{language == UiLanguage::de ? row.german : row.english};
        }
    }
    std::string name = edition_name(label, language);
    if (const std::size_t bracket = name.rfind(" ("); bracket != std::string::npos && name.ends_with(')')) {
        name.resize(bracket);
    }
    return name;
}

std::string damage_reason(std::string_view code, UiLanguage language) {
    const bool de = language == UiLanguage::de;
    if (code == "offset-beyond-file" || code == "table-truncated") {
        return de ? "die Datei ist abgeschnitten: sie endet vor dem Ende, das ihr Inhaltsverzeichnis nennt"
                  : "the file is cut off: it ends before the end its own table gives";
    }
    if (code == "too-short" || code == "truncated-video") {
        return de ? "die Datei ist viel zu kurz" : "the file is far too short";
    }
    if (code == "bad-magic") {
        return de ? "das ist kein Archiv des Spiels" : "this is not an archive of the game";
    }
    if (code == "first-offset-in-table" || code == "offsets-out-of-order") {
        return de ? "das Inhaltsverzeichnis der Datei ist fehlerhaft" : "the file's table of contents is faulty";
    }
    if (code == kFileMissing) {
        return de ? "die Datei fehlt" : "the file is missing";
    }
    return de ? "die Datei lässt sich nicht öffnen" : "the file cannot be opened";
}

}  // namespace openmoo2::content
