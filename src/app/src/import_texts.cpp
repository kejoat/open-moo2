// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/import_texts.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/content/paths.hpp"

namespace openmoo2::app {
namespace {

constexpr ImportLabels kEnglish{
    .title = "OpenMOO2 - get your game",
    .intro =
        "OpenMOO2 plays with your own copy of the game. It reads your copy once and keeps its own verified copy of "
        "the data files; your original is never changed. Pick the copy you own below.",
    .list_head = "Copies of the game",
    .add_folder = "Folder...",
    .add_image = "Disc image...",
    .add_drive = "Disc drive",
    .remove = "Remove",
    .import_now = "Import",
    .quit = "Quit",
    .start_game = "Start the game",
    .back = "Back",
    .cancel = "Stop",
    .folder_key = 'f',
    .image_key = 'i',
    .drive_key = 'd',
    .empty_searching = "Looking for installed copies...",
    .empty_none = "No installed copy was found. Add the folder of your installed game, a disc image or the disc.",
    .hint_keys = "Up/Down: choose   Enter: import   Delete: remove   Esc: quit",
    .importing_title = "Importing your copy",
    .done_title = "Your game is ready",
    .failed_title = "The import stopped",
    .dialog_folder_title = "Folder of the game",
    .dialog_image_filter = "Disc images",
};

constexpr ImportLabels kGerman{
    .title = "OpenMOO2 - dein Spiel einrichten",
    .intro =
        "OpenMOO2 spielt mit deiner eigenen Kopie des Spiels. Es liest deine Kopie einmal und legt eine eigene, "
        "geprüfte Kopie der Datendateien an; dein Original wird nie verändert. Wähle unten die Kopie, die du "
        "besitzt.",
    .list_head = "Kopien des Spiels",
    .add_folder = "Ordner...",
    .add_image = "Abbild...",
    .add_drive = "Laufwerk",
    .remove = "Entfernen",
    .import_now = "Importieren",
    .quit = "Beenden",
    .start_game = "Spiel starten",
    .back = "Zurück",
    .cancel = "Stopp",
    .folder_key = 'o',
    .image_key = 'a',
    .drive_key = 'l',
    .empty_searching = "Suche nach installierten Kopien...",
    .empty_none =
        "Es wurde keine installierte Kopie gefunden. Füge den Ordner deines installierten Spiels, ein "
        "Disc-Abbild oder die Disc hinzu.",
    .hint_keys = "Auf/Ab: wählen   Eingabe: importieren   Entf: entfernen   Esc: beenden",
    .importing_title = "Deine Kopie wird importiert",
    .done_title = "Dein Spiel ist bereit",
    .failed_title = "Der Import wurde angehalten",
    .dialog_folder_title = "Ordner des Spiels",
    .dialog_image_filter = "Disc-Abbilder",
};

bool de(Language l) noexcept {
    return l == Language::german;
}

std::string name_of(const std::string& code, Language l) {
    if (code == "en") {
        return de(l) ? "Englisch" : "English";
    }
    if (code == "de") {
        return de(l) ? "Deutsch" : "German";
    }
    if (code == "fr") {
        return de(l) ? "Französisch" : "French";
    }
    if (code == "es") {
        return de(l) ? "Spanisch" : "Spanish";
    }
    return code;
}

std::string size_text(std::uint64_t bytes) {
    const std::uint64_t mb = (bytes + 524288) / 1048576;
    return std::format("{} MB", mb);
}

std::string file_list(const std::vector<std::string>& names, std::size_t most, Language l) {
    std::string out;
    for (std::size_t i = 0; i < names.size() && i < most; ++i) {
        out += (i == 0 ? "" : ", ") + names[i];
    }
    if (names.size() > most) {
        out += de(l) ? std::format(" und {} weitere", names.size() - most)
                     : std::format(" and {} more", names.size() - most);
    }
    return out;
}

}  // namespace

const ImportLabels& import_labels(Language language) noexcept {
    return de(language) ? kGerman : kEnglish;
}

std::string language_names(const std::vector<std::string>& codes, Language language) {
    std::string out;
    for (const std::string& c : codes) {
        out += (out.empty() ? "" : ", ") + name_of(c, language);
    }
    return out;
}

Tone entry_tone(const content::SourceCheck& check) noexcept {
    if (!check.readable) {
        return Tone::bad;
    }
    if (check.importable()) {
        return check.detection.match == content::Match::exact ? Tone::good : Tone::caution;
    }
    return check.detection.match == content::Match::incomplete ? Tone::caution : Tone::bad;
}

std::string entry_status(const content::SourceCheck& check, Language l) {
    if (!check.readable) {
        return de(l) ? "nicht lesbar" : "cannot be read";
    }
    switch (check.detection.match) {
        case content::Match::exact:
            return de(l) ? "bereit" : "ready";
        case content::Match::close:
            return de(l) ? "bereit, mit Abweichungen" : "ready, with differences";
        case content::Match::incomplete:
            return de(l) ? "unvollständig" : "incomplete";
        case content::Match::unknown:
            if (check.source.kind == content::SourceKind::patch_archive) {
                return de(l) ? "Patch" : "patch";
            }
            return de(l) ? "nicht erkannt" : "not recognised";
    }
    return {};
}

std::string describe_entry(const content::SourceCheck& check, Language l) {
    const std::string where = check.label;
    if (!check.readable) {
        return de(l) ? std::format(
                           "Das konnte nicht gelesen werden.\n{}\nDas Programm hat nichts verändert. Prüfe, ob "
                           "der Ordner oder die Datei existiert und ob ein Disc-Abbild vollständig ist, oder "
                           "wähle eine andere Kopie.",
                           check.error)
                     : std::format(
                           "This could not be read.\n{}\nNothing was changed. Check that the folder or file "
                           "exists and that a disc image is complete, or choose another copy.",
                           check.error);
    }
    const content::Detection& d = check.detection;
    const std::string files = std::to_string(d.files.size());
    const std::string size = size_text(d.total_bytes);
    std::string out;
    switch (d.match) {
        case content::Match::exact:
            out = de(l) ? std::format(
                              "Gefunden: {}. Alle Dateien sind vorhanden und unverändert ({} Dateien, {}). "
                              "Sprachen der Texte: {}. Diese Kopie ist bereit zum Import.",
                              d.edition_label, files, size, language_names(d.languages, l))
                        : std::format(
                              "Found: {}. All files are there and unchanged ({} files, {}). Languages of the "
                              "texts: {}. This copy is ready to import.",
                              d.edition_label, files, size, language_names(d.languages, l));
            break;
        case content::Match::close: {
            const std::size_t differ = d.scores.empty() ? 0 : d.scores.front().different + d.scores.front().extra;
            out = de(l) ? std::format(
                              "Gefunden: {}, mit Abweichungen: {} Datei(en) weichen ab oder kommen dazu, "
                              "zum Beispiel durch einen Patch oder eine Veränderung. Sprachen der Texte: {}. "
                              "Der Import geht trotzdem; das Spiel nimmt, was passt.",
                              d.edition_label, differ, language_names(d.languages, l))
                        : std::format(
                              "Found: {}, with differences: {} file(s) differ or are extra, for example from a "
                              "patch or a modification. Languages of the texts: {}. The import still works; "
                              "the game takes what fits.",
                              d.edition_label, differ, language_names(d.languages, l));
            break;
        }
        case content::Match::incomplete:
            out = de(l) ? std::format(
                              "Das sieht nach {} aus, aber {} Datei(en) fehlen: {}. Ohne sie läuft das Spiel "
                              "nicht. Füge eine weitere Quelle hinzu, die sie hat (zum Beispiel die Disc), "
                              "oder wähle eine andere Kopie.",
                              d.edition_label, check.missing.size(), file_list(check.missing, 4, l))
                        : std::format(
                              "This looks like {}, but {} file(s) are missing: {}. The game cannot run "
                              "without them. Add another source that has them (for example the disc), or "
                              "choose another copy.",
                              d.edition_label, check.missing.size(), file_list(check.missing, 4, l));
            break;
        case content::Match::unknown:
            if (check.source.kind == content::SourceKind::patch_archive) {
                out = de(l) ? "Ein offizieller Patch. Er ist kein Spiel, liefert aber die genauen Texte der Version "
                              "1.31. Wähle zusätzlich eine Kopie des Spiels."
                            : "An official patch. It is not a game, but it supplies the exact texts of version 1.31. "
                              "Also choose a copy of the game.";
            } else {
                out = de(l) ? std::format(
                                  "Das ist keine bekannte Ausgabe des Spiels: von {} Dateien passt keine "
                                  "genug. Das Programm kann sie nicht importieren. Wähle den Ordner des "
                                  "installierten Spiels, die Disc oder ein Abbild der Disc.",
                                  files)
                            : std::format(
                                  "This is not a known edition of the game: of {} files, none match well "
                                  "enough. The program cannot import it. Choose the folder of the installed "
                                  "game, the disc or an image of the disc.",
                                  files);
            }
            break;
    }
    if (d.pre_131 && d.match != content::Match::unknown) {
        out += de(l) ? " Diese Kopie ist älter als Version 1.31. Der Remake-Modus läuft damit; der Classic-Modus ist "
                       "auf 1.31 ausgelegt. Für die genauen 1.31-Texte füge den offiziellen Patch 1.31 als weitere "
                       "Quelle hinzu."
                     : " This copy is older than version 1.31. Remake mode runs with it; Classic mode is built for "
                       "1.31. For the exact 1.31 texts, add the official 1.31 patch as another source.";
    }
    if (!d.community_patch.empty()) {
        out += de(l) ? std::format(" Daneben liegt der Community-Patch {}; er wird für den Import nicht gebraucht.",
                                   d.community_patch)
                     : std::format(" The community patch {} lies next to it; the import does not need it.",
                                   d.community_patch);
    }
    out += "\n" + where;
    return out;
}

std::string describe_notice(FlowNotice notice, Language l) {
    switch (notice) {
        case FlowNotice::none:
            return {};
        case FlowNotice::no_drive:
            return de(l) ? "Kein Laufwerk mit einer Disc des Spiels gefunden. Lege die Disc ein oder binde das "
                           "Abbild ein und versuche es noch einmal, oder wähle einen Ordner oder ein Abbild."
                         : "No drive with a disc of the game was found. Insert the disc or mount the image and try "
                           "again, or choose a folder or an image.";
        case FlowNotice::already_listed:
            return de(l) ? "Das ist schon in der Liste." : "That is in the list already.";
        case FlowNotice::nothing_to_import:
            return de(l) ? "Wähle zuerst eine Kopie, die bereit ist." : "Choose a copy that is ready first.";
        case FlowNotice::cancelled:
            return de(l) ? "Der Import wurde angehalten. Was schon kopiert ist, bleibt; ein neuer Import macht dort "
                           "weiter."
                         : "The import was stopped. What was copied stays; a new import carries on from there.";
    }
    return {};
}

std::string describe_progress(const FlowSnapshot& s, Language l) {
    std::string what;
    if (s.stage == "extract") {
        what = de(l) ? "Das Disc-Abbild wird gelesen" : "Reading the disc image";
    } else if (s.stage == "hash") {
        what = de(l) ? "Die Dateien werden geprüft" : "Checking the files";
    } else if (s.stage == "copy") {
        what = de(l) ? "Die Dateien werden kopiert und geprüft" : "Copying and verifying the files";
    } else {
        what = de(l) ? "Es geht los" : "Starting";
    }
    if (s.total > 0) {
        what += std::format(" ({} / {})", s.done, s.total);
    }
    what += de(l) ? ". Das dauert einen Moment; deine Kopie wird nur gelesen."
                  : ". This takes a moment; your copy is only read.";
    return what;
}

std::string describe_result(const FlowSnapshot& s, Language l) {
    if (!s.result) {
        return {};
    }
    const content::ImportResult& r = *s.result;
    std::string out =
        de(l) ? std::format("Importiert: {} ({} Dateien, {} neu kopiert, {} schon vorhanden). Sprachen der Texte: {}.",
                            r.detection.edition_label, r.files, r.copied, r.skipped,
                            language_names(r.detection.languages, l))
              : std::format("Imported: {} ({} files, {} newly copied, {} already there). Languages of the texts: {}.",
                            r.detection.edition_label, r.files, r.copied, r.skipped,
                            language_names(r.detection.languages, l));
    for (const std::string& note : r.notes) {
        out += "\n" + note;
    }
    if (!s.classic_warning.empty()) {
        out += "\n" + s.classic_warning;
    }
    out += de(l) ? "\nDeine Kopie wurde nur gelesen. Die Daten liegen hier:\n"
                 : "\nYour copy was only read. The data is kept here:\n";
    out += content::to_utf8(r.data_dir);
    return out;
}

std::string describe_failure(const FlowSnapshot& s, Language l) {
    std::string out = de(l) ? "Der Import konnte nicht abgeschlossen werden:\n" : "The import could not be finished:\n";
    out += s.error;
    out += de(l) ? "\nDeine Kopie wurde nicht verändert. Was schon kopiert ist, bleibt; ein neuer Import macht dort "
                   "weiter. Prüfe den freien Platz und ob die Kopie vollständig ist, oder wähle eine andere."
                 : "\nYour copy was not changed. What was copied stays; a new import carries on from there. Check the "
                   "free space and that the copy is complete, or choose another one.";
    return out;
}

}  // namespace openmoo2::app
