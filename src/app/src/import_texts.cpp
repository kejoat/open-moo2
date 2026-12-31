// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The wording of the import screen in English and German; the program's own texts.
#include "openmoo2/app/import_texts.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/content/message_text.hpp"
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
    .add_patch = "Patch 1.31...",
    .texts = "Texts of the game (T)",
    .remove = "Remove",
    .import_now = "Import",
    .quit = "Quit",
    .start_game = "Start the game",
    .back = "Back",
    .cancel = "Stop",
    .stop_check = "Stop checking",
    .cancel_screen = "Cancel",
    .restart_game = "Restart",
    .restart_note = "The program restarts now with the new data and opens the main menu.",
    .saved_note = "Your running game was saved to slot 10 (auto-save).",
    .hint_keys_back = "Up/Down: choose   Enter: import   Delete: remove   Esc: stop / cancel",
    .folder_key = 'f',
    .image_key = 'i',
    .drive_key = 'd',
    .patch_key = 'p',
    .texts_key = 't',
    .empty_searching = "Looking for installed copies...",
    .empty_stopped = "The search was stopped. Add the folder of your installed game, a disc image or the disc.",
    .empty_none = "No installed copy was found. Add the folder of your installed game, a disc image or the disc.",
    .hint_keys = "Up/Down: choose   Enter: import   Delete: remove   Esc: stop / quit",
    .importing_title = "Importing your copy",
    .done_title = "Your game is ready",
    .unplayable_title = "Imported, the patch is missing",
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
    .add_patch = "Patch 1.31...",
    .texts = "Texte des Spiels (T)",
    .remove = "Entfernen",
    .import_now = "Importieren",
    .quit = "Beenden",
    .start_game = "Spiel starten",
    .back = "Zurück",
    .cancel = "Stopp",
    .stop_check = "Prüfung stoppen",
    .cancel_screen = "Abbrechen",
    .restart_game = "Neu starten",
    .restart_note = "Das Programm startet jetzt mit den neuen Daten neu und öffnet das Hauptmenü.",
    .saved_note = "Dein laufendes Spiel wurde auf Platz 10 gespeichert (automatischer Spielstand).",
    .hint_keys_back = "Auf/Ab: wählen   Enter: importieren   Entf: entfernen   Esc: stoppen / abbrechen",
    .folder_key = 'o',
    .image_key = 'a',
    .drive_key = 'l',
    .patch_key = 'p',
    .texts_key = 't',
    .empty_searching = "Suche nach installierten Kopien...",
    .empty_stopped =
        "Die Suche wurde gestoppt. Füge den Ordner deines installierten Spiels, ein Disc-Abbild oder "
        "die Disc hinzu.",
    .empty_none =
        "Es wurde keine installierte Kopie gefunden. Füge den Ordner deines installierten Spiels, ein "
        "Disc-Abbild oder die Disc hinzu.",
    .hint_keys = "Auf/Ab: wählen   Enter: importieren   Entf: entfernen   Esc: stoppen / beenden",
    .importing_title = "Deine Kopie wird importiert",
    .done_title = "Dein Spiel ist bereit",
    .unplayable_title = "Importiert, der Patch fehlt",
    .failed_title = "Der Import wurde angehalten",
    .dialog_folder_title = "Ordner des Spiels",
    .dialog_image_filter = "Disc-Abbilder",
};

bool de(Language l) noexcept {
    return l == Language::german;
}

// A language code of the game data, spelled out.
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
    if (code == "it") {
        return de(l) ? "Italienisch" : "Italian";
    }
    return code;
}

content::UiLanguage ui(Language l) noexcept {
    return de(l) ? content::UiLanguage::de : content::UiLanguage::en;
}

// Bytes as whole megabytes.
std::string size_text(std::uint64_t bytes) {
    const std::uint64_t mb = (bytes + 524288) / 1048576;
    return std::format("{} MB", mb);
}

// The first `most` names and how many more there are.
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

std::string needed_files_text(const std::vector<std::string>& missing, Language l, bool here) {
    const std::string names = file_list(missing, 3, l);
    if (here) {
        return de(l) ? std::format(
                           "In deinem importierten Spiel fehlen Dateien, ohne die es nicht läuft: {}. "
                           "Importiere es noch einmal aus einer Kopie, die sie hat. Deine Spielstände bleiben.",
                           names)
                     : std::format(
                           "Files are missing in your imported game, and it does not run without them: {}. "
                           "Import it once more from a copy that has them. Your saved games stay.",
                           names);
    }
    return de(l) ? std::format(
                       "Das Spiel kann nicht starten. Im Ordner mit den Spieldaten fehlen Dateien, ohne die "
                       "es nicht läuft: {}.\n\nImportiere dein Spiel noch einmal aus einer Kopie, die sie "
                       "hat: Starte das Programm mit --import-screen. Deine Spielstände bleiben.",
                       names)
                 : std::format(
                       "The game cannot start. Files are missing in the folder with the game data, and it "
                       "does not run without them: {}.\n\nImport your game once more from a copy that has "
                       "them: start the program with --import-screen. Your saved games stay.",
                       names);
}

std::string outdated_data_text(Language l, bool here, OldData whose, std::string_view folder) {
    // Versions 1.1 and 1.2 have English texts only, so only the English patch can be laid over them.
    if (whose != OldData::imported) {
        if (here) {
            return de(l) ? "Der Ordner mit den Spieldaten ist ein installiertes Spiel der Version 1.1 oder 1.2; in ihn "
                           "lässt sich nichts importieren. Beende, nenne einen leeren Ordner als Datenordner und "
                           "importiere dieses Spiel mit dem englischen offiziellen Patch 1.31."
                         : "The data folder is an installed game of version 1.1 or 1.2; nothing can be imported into "
                           "it. Quit, name an empty folder as data folder and import this game together with the "
                           "English official patch 1.31.";
        }
        const bool settings = whose == OldData::settings_folder;
        if (de(l)) {
            return std::format(
                "Das Spiel kann nicht starten. {} ist ein installiertes Spiel der Version 1.1 oder 1.2, und OpenMOO2 "
                "kann es noch nicht spielen.\n\nEs hilft der englische offizielle Patch 1.31: {} und importiere dieses "
                "Spiel zusammen mit dem Patch.",
                folder,
                settings ? "Trage in der Konfigurationsdatei bei data_dir einen leeren Ordner ein, starte neu"
                         : "Starte das Programm mit --import-screen und --data mit einem leeren Ordner");
        }
        return std::format(
            "The game cannot start. {} is an installed game of version 1.1 or 1.2, and OpenMOO2 cannot play it "
            "yet.\n\nWhat helps is the English official patch 1.31: {} and import this game together with the patch.",
            folder,
            settings ? "set data_dir in the configuration file to an empty folder, start again"
                     : "start the program with --import-screen and --data with an empty folder");
    }
    if (here) {
        return de(l)
                   ? "Dein importiertes Spiel ist Version 1.1 oder 1.2: Kein Spiel lässt sich beginnen oder laden. Es "
                     "hilft der englische offizielle Patch 1.31: Füge ihn hinzu (\"Ordner...\" oder \"Abbild...\"), "
                     "wähle dein importiertes Spiel und importiere."
                   : "Your imported game is version 1.1 or 1.2: no game can be started or loaded. What helps is the "
                     "English official patch 1.31: add it (\"Folder...\" or \"Disc image...\"), pick your imported "
                     "game and import.";
    }
    return de(l)
               ? "Das Spiel kann nicht starten. Die Spieldaten sind Version 1.1 oder 1.2, und OpenMOO2 kann sie noch "
                 "nicht spielen: Dateien fehlen, die erst mit späteren Versionen kamen.\n\nEs hilft der englische "
                 "offizielle Patch 1.31: Starte das Programm noch einmal und zusätzlich mit --import-screen, füge den "
                 "Patch hinzu, wähle dein importiertes Spiel und importiere. Deine Spielstände bleiben."
               : "The game cannot start. The game data are version 1.1 or 1.2, and OpenMOO2 cannot play them yet: "
                 "files that came with later versions are missing.\n\nWhat helps is the English official patch "
                 "1.31: start the program again with --import-screen added, add the patch, pick your imported game and "
                 "import. Your saved games stay.";
}

std::string folder_files_text(const std::vector<std::string>& missing, Language l) {
    const std::string names = file_list(missing, 3, l);
    return de(l)
               ? std::format("Im Ordner mit den Spieldaten fehlen Dateien: {}. Teile des Spiels werden nicht gehen.",
                             names)
               : std::format("Files are missing in the folder with the game data: {}. Parts of the game will not work.",
                             names);
}

std::string late_files_text(const std::vector<content::LateFile>& missing, Language l) {
    if (missing.empty()) {
        return {};
    }
    std::vector<std::string> names;
    for (const content::LateFile& f : missing) {
        names.emplace_back(f.name);
    }
    std::string fails;
    for (const content::LateUse use : {content::LateUse::research, content::LateUse::audience, content::LateUse::battle,
                                       content::LateUse::design, content::LateUse::council}) {
        if (std::ranges::find(missing, use, &content::LateFile::use) == missing.end()) {
            continue;
        }
        fails += fails.empty() ? "" : "; ";
        switch (use) {
            case content::LateUse::research:
                fails += de(l) ? "bei manchen Völkern die Bilder zur Forschung (in Classic öffnet sich dann auch die "
                                 "Wahl eines Forschungsgebiets nicht von selbst)"
                               : "the pictures of research for some races (in Classic the choice of a research field "
                                 "then does not open by itself either)";
                break;
            case content::LateUse::audience:
                fails += de(l) ? "Gespräche mit anderen Reichen" : "talks with other empires";
                break;
            case content::LateUse::battle:
                fails += de(l) ? "selbst geführte Kämpfe (der Spielzug geht dann nicht weiter)"
                               : "battles fought by hand (the turn then does not go on)";
                break;
            case content::LateUse::design:
                fails += de(l) ? "der Entwurf von Schiffen" : "the design of ships";
                break;
            case content::LateUse::council:
                fails += de(l) ? "der Rat (der Spielzug, in dem er tagt, geht nicht weiter)"
                               : "the council (the turn in which it meets does not go on)";
                break;
        }
    }
    return de(l) ? std::format("Das Spiel geht, aber es fehlen Dateien: {}. Das wird nicht gehen: {}.",
                               file_list(names, 3, l), fails)
                 : std::format("The game works, but files are missing: {}. This will not work: {}.",
                               file_list(names, 3, l), fails);
}

// The fixed labels of the screen.
const ImportLabels& import_labels(Language language) noexcept {
    return de(language) ? kGerman : kEnglish;
}

std::string language_names(const std::vector<std::string>& codes, Language language) {
    std::string out;
    for (const std::string& c : codes) {
        out += (out.empty() ? "" : ", ") + name_of(c, language);
    }
    if (out.empty()) {  // versions before 1.30 have no language files: their only texts are English
        out = name_of("en", language);
    }
    return out;
}

std::string say(const content::Message& message, Language language) {
    return content::localized_text(message, ui(language));
}

namespace {
// A patch is recognised by its files; an archive the table does not know is taken for one too.
bool is_patch_entry(const content::SourceCheck& check) noexcept {
    return check.readable && (check.detection.is_patch() || !check.patches.empty() ||
                              (check.source.kind == content::SourceKind::patch_archive &&
                               check.detection.match == content::Match::unknown));
}

// "English and German" for {"en", "de"}.
std::string patch_languages(const std::vector<std::string>& codes, Language l) {
    std::string out;
    for (std::size_t i = 0; i < codes.size(); ++i) {
        out += (i == 0 ? "" : i + 1 == codes.size() ? (de(l) ? " und " : " and ") : ", ") + name_of(codes[i], l);
    }
    return out;
}

// About a copy older than 1.31, or one that only a part of the official patches was laid over (issue #584).
std::string describe_upgrade(const content::Detection& d, const EntryUpgrade& up, bool imported, Language l) {
    const std::string open = up.open.empty() ? std::string{} : " (" + patch_languages(up.open, l) + ")";
    if (!up.given.empty()) {
        std::string out = de(l) ? " Der offizielle Patch 1.31 (" + patch_languages(up.given, l) +
                                      ") ist in der Liste: Der Import legt ihn über diese Kopie, und dein Spiel wird "
                                      "Version 1.31."
                                : " The official 1.31 patch (" + patch_languages(up.given, l) +
                                      ") is in the list: the import lays it over this copy, and your game becomes "
                                      "version 1.31.";
        if (!up.open.empty()) {
            out += de(l)
                       ? std::format(
                             " Für die übrigen Texte{} gibt es einen eigenen Patch; hast du ihn, füge ihn auch "
                             "hinzu.",
                             open)
                       : std::format(" The other texts{} have a patch of their own; if you have it, add it too.", open);
        }
        return out;
    }
    if (content::unplayable_version(d)) {
        return de(l)
                   ? std::format(
                         " Diese Kopie ist Version {}: Daraus lässt sich kein Spiel beginnen oder laden. Es hilft der "
                         "englische offizielle Patch 1.31: mit \"Patch 1.31...\" oder \"Ordner...\" hinzufügen.",
                         d.english_texts)
                   : std::format(
                         " This copy is version {}: no game can be started or loaded from it. What helps is the "
                         "English official patch 1.31: add it with \"Patch 1.31...\" or \"Folder...\".",
                         d.english_texts);
    }
    if (d.pre_131) {
        const std::string version = d.english_texts.empty() ? std::string{} : " (" + d.english_texts + ")";
        std::string out =
            de(l) ? std::format(
                        " Diese Kopie ist älter{} als Version 1.31, für die dieses Programm gemacht ist. Hast "
                        "du den offiziellen Patch 1.31{}, füge ihn hier hinzu: mit \"Patch 1.31...\" als "
                        "Archiv, mit \"Ordner...\" entpackt.",
                        version, open)
                  : std::format(
                        " This copy is older{} than version 1.31, the one this program is made for. If you "
                        "have the official 1.31 patch{}, add it here: with \"Patch 1.31...\" as an archive, "
                        "with \"Folder...\" when it is unpacked.",
                        version, open);
        if (imported) {
            out += de(l) ? " Dann wird dein Spiel Version 1.31; die Disc oder das Abbild brauchst du dafür nicht mehr."
                         : " Your game then becomes version 1.31; the disc or image is not needed again.";
        } else {
            out += de(l) ? " Ohne ihn geht der Import auch, und du kannst ihn später nachholen."
                         : " The import works without it too, and you can add it later.";
        }
        return out;
    }
    if (!up.open.empty()) {
        return de(l) ? std::format(
                           " Für weitere Texte{} gibt es einen eigenen offiziellen Patch 1.31; hast du ihn, füge "
                           "ihn hinzu.",
                           open)
                     : std::format(" More texts{} have an official 1.31 patch of their own; if you have it, add it.",
                                   open);
    }
    return {};
}

// What the list says about an entry that a patch is wanted for ("" = nothing special).
std::string upgrade_status(const content::SourceCheck& check, const EntryUpgrade& up, Language l) {
    if (!up.given.empty()) {
        return de(l) ? "bereit, wird Version 1.31" : "ready, becomes version 1.31";
    }
    if (content::unplayable_version(check.detection)) {
        return de(l) ? "braucht den Patch 1.31" : "needs the 1.31 patch";
    }
    if (check.source.kind == content::SourceKind::imported) {
        return de(l) ? "importiert, Patch 1.31 fehlt" : "imported, 1.31 patch missing";
    }
    if (check.detection.pre_131) {
        return de(l) ? "bereit, älter als 1.31" : "ready, older than 1.31";
    }
    return {};
}
}  // namespace

// The colour class of a list entry.
Tone entry_tone(const content::SourceCheck& check, const EntryRepair& repair, const EntryUpgrade& upgrade) noexcept {
    if (!check.readable) {
        return Tone::bad;
    }
    if (is_patch_entry(check)) {
        return Tone::caution;  // of use beside a game, not alone
    }
    if (check.damaged()) {
        return repair.complete ? Tone::caution : Tone::bad;
    }
    if (check.importable()) {
        if (check.detection.pre_131 || !upgrade.given.empty()) {
            return upgrade.given.empty() ? Tone::caution : Tone::good;
        }
        return check.detection.match == content::Match::exact ? Tone::good : Tone::caution;
    }
    return check.detection.match == content::Match::incomplete ? Tone::caution : Tone::bad;
}

// Nothing is broken, but files are not there that nobody can play without (#1442).
bool only_missing(const content::SourceCheck& check) {
    return std::ranges::all_of(check.detection.damaged,
                               [](const content::DamagedFile& f) { return f.code == content::kFileMissing; });
}

// The short state shown beside an entry.
std::string entry_status(const content::SourceCheck& check, Language l, const EntryRepair& repair,
                         const EntryUpgrade& upgrade) {
    if (!check.readable) {
        return de(l) ? "nicht lesbar" : "cannot be read";
    }
    if (check.damaged() && only_missing(check)) {
        if (repair.complete) {
            return de(l) ? "bereit, wird ergänzt" : "ready, will be completed";
        }
        return de(l) ? "nötige Dateien fehlen" : "needed files are missing";
    }
    if (check.damaged()) {
        if (repair.complete) {
            return de(l) ? "bereit, wird repariert" : "ready, will be repaired";
        }
        return de(l) ? "beschädigt" : "damaged";
    }
    if (is_patch_entry(check)) {
        return de(l) ? "Patch" : "patch";
    }
    if (check.importable()) {
        if (std::string status = upgrade_status(check, upgrade, l); !status.empty()) {
            return status;
        }
    }
    switch (check.detection.match) {
        case content::Match::exact:
            return de(l) ? "bereit" : "ready";
        case content::Match::close:
            return de(l) ? "bereit, mit Abweichungen" : "ready, with differences";
        case content::Match::incomplete:
            return de(l) ? "unvollständig" : "incomplete";
        case content::Match::unknown:
            return de(l) ? "nicht erkannt" : "not recognised";
    }
    return {};
}

// The explanation of the chosen entry: what was found and what to do.
std::string describe_entry(const content::SourceCheck& check, Language l, const EntryRepair& repair,
                           const EntryUpgrade& upgrade) {
    const std::string where = check.label;
    if (check.damaged()) {
        const content::Detection& d = check.detection;
        std::vector<std::string> names;
        std::string reasons;
        for (const content::DamagedFile& f : d.damaged) {
            names.push_back(f.name);
            if (names.size() <= 3) {
                reasons += (reasons.empty() ? "" : "; ") + f.name + ": " + content::damage_reason(f.code, ui(l));
            }
        }
        const bool missing = only_missing(check);
        const bool one = names.size() == 1;
        const std::string listed = file_list(names, 4, l);
        std::string out;
        if (missing && one) {
            out = de(l) ? std::format("Gefunden: {}, aber eine Datei fehlt, ohne die das Spiel nicht läuft: {}. ",
                                      content::edition_name(d.edition_label, ui(l)), listed)
                        : std::format("Found: {}, but one file is missing without which the game does not run: {}. ",
                                      content::edition_name(d.edition_label, ui(l)), listed);
        } else if (missing) {
            out = de(l) ? std::format("Gefunden: {}, aber {} Dateien fehlen, ohne die das Spiel nicht läuft: {}. ",
                                      content::edition_name(d.edition_label, ui(l)), names.size(), listed)
                        : std::format("Found: {}, but {} files are missing without which the game does not run: {}. ",
                                      content::edition_name(d.edition_label, ui(l)), names.size(), listed);
        } else {
            const std::string what = one     ? std::string{de(l) ? "eine Datei ist beschädigt" : "one file is damaged"}
                                     : de(l) ? std::format("{} Dateien sind beschädigt", names.size())
                                             : std::format("{} files are damaged", names.size());
            out = de(l) ? std::format(
                              "Gefunden: {}, aber {}: {}. Das heißt: {}. Diese Kopie ist keine andere Version, "
                              "sondern kaputt (zum Beispiel ein abgebrochener Download oder eine beschädigte "
                              "Datei). ",
                              content::edition_name(d.edition_label, ui(l)), what, listed, reasons)
                        : std::format(
                              "Found: {}, but {}: {}. That means: {}. This copy is not another version, it is broken "
                              "(for example an interrupted download or a damaged file). ",
                              content::edition_name(d.edition_label, ui(l)), what, listed, reasons);
        }
        if (repair.complete) {
            std::string from;
            for (const std::string& f : repair.from) {
                from += (from.empty() ? "" : "; ") + f;
            }
            if (missing) {
                const std::string_view words =
                    one ? (de(l) ? "Sie liegt in einer anderen Kopie der Liste ({}); der Import nimmt sie von dort."
                                 : "It is in another copy of the list ({}); the import takes it from there.")
                        : (de(l) ? "Jede davon liegt in einer anderen Kopie der Liste ({}); der Import nimmt sie von "
                                   "dort."
                                 : "Each of them is in another copy of the list ({}); the import takes them from "
                                   "there.");
                out += std::vformat(words, std::make_format_args(from));
            } else {
                const std::string_view words =
                    one ? (de(l) ? "Eine heile Kopie dieser Datei liegt in der Liste ({}); der Import nimmt sie von "
                                   "dort. Die beschädigte Datei wird nicht kopiert."
                                 : "A good copy of this file is in the list ({}); the import takes it from there. The "
                                   "damaged file is not copied.")
                        : (de(l) ? "Eine heile Kopie jeder dieser Dateien liegt in der Liste ({}); der Import nimmt "
                                   "sie von dort. Die beschädigten Dateien werden nicht kopiert."
                                 : "A good copy of each of these files is in the list ({}); the import takes them from "
                                   "there. The damaged files are not copied.");
                out += std::vformat(words, std::make_format_args(from));
            }
        } else if (one) {
            out += de(l) ? "Diese Kopie allein lässt sich nicht importieren. Füge eine zweite Quelle hinzu, die diese "
                           "Datei heil hat (zum Beispiel die Disc oder eine andere Installation); sie wird dann von "
                           "dort genommen."
                         : "This copy cannot be imported on its own. Add a second source that has this file in good "
                           "order (for example the disc or another install); it is then taken from there.";
        } else {
            out += de(l) ? "Diese Kopie allein lässt sich nicht importieren. Füge eine zweite Quelle hinzu, die diese "
                           "Dateien heil hat (zum Beispiel die Disc oder eine andere Installation); sie werden dann "
                           "von dort genommen."
                         : "This copy cannot be imported on its own. Add a second source that has these files in "
                           "good order (for example the disc or another install); they are then taken from there.";
        }
        return out + "\n" + where;
    }
    if (!check.readable) {
        return de(l) ? std::format(
                           "Das konnte nicht gelesen werden.\n{}\nDas Programm hat nichts verändert. Prüfe, ob "
                           "der Ordner oder die Datei existiert und ob ein Disc-Abbild vollständig ist, oder "
                           "wähle eine andere Kopie.",
                           say(check.error_message, l))
                     : std::format(
                           "This could not be read.\n{}\nNothing was changed. Check that the folder or file "
                           "exists and that a disc image is complete, or choose another copy.",
                           say(check.error_message, l));
    }
    const content::Detection& d = check.detection;
    const std::string files = std::to_string(d.files.size());
    const std::string size = size_text(d.total_bytes);
    std::string out;
    if (is_patch_entry(check)) {
        if (std::ranges::any_of(check.patches, [](const content::PatchCheck& p) { return p.complete(); })) {
            out = de(l) ? "Der offizielle Patch 1.31, vollständig und unverändert. Er ist kein Spiel, macht aber aus "
                          "einer älteren Kopie die Version 1.31. Wähle dazu eine Kopie des Spiels; der Import benutzt "
                          "den Patch von selbst."
                        : "The official 1.31 patch, complete and unchanged. It is not a game, but it turns an older "
                          "copy into version 1.31. Also choose a copy of the game; the import uses the patch by "
                          "itself.";
        } else if (!check.patches.empty()) {
            const std::vector<std::string>& wrong = check.patches.front().wrong;
            const std::string what =
                wrong.size() == 1 ? std::string{de(l) ? "eine Datei fehlt oder ist nicht die offizielle"
                                                      : "one file is missing or is not the official one"}
                : de(l)           ? std::format("{} Dateien fehlen oder sind nicht die offiziellen", wrong.size())
                                  : std::format("{} files are missing or are not the official ones", wrong.size());
            out = de(l) ? std::format(
                              "Das sieht aus wie ein offizieller Patch 1.31, aber {}: {}. Er ist kein Spiel, und der "
                              "Import legt ihn nicht über deine Kopie. Nimm einen unveränderten Patch.",
                              what, file_list(wrong, 6, l))
                        : std::format(
                              "This looks like an official 1.31 patch, but {}: {}. It is not a game, and the import "
                              "does not lay it over your copy. Use an unchanged patch.",
                              what, file_list(wrong, 6, l));
        } else {
            out = de(l) ? "Dieses Archiv ist kein Spiel und keiner der offiziellen Patches 1.31, die das Programm an "
                          "ihren Dateien erkennt. Der Import legt es nicht über deine Kopie."
                        : "This archive is not a game and none of the official 1.31 patches that the program knows by "
                          "their files. The import does not lay it over your copy.";
        }
        return out + "\n" + where;
    }
    switch (d.match) {
        case content::Match::exact:
            out = de(l)
                      ? std::format(
                            "Gefunden: {}. Alle Dateien sind vorhanden und unverändert ({} Dateien, {}). "
                            "Sprachen der Texte: {}. Diese Kopie ist bereit zum Import.",
                            content::edition_name(d.edition_label, ui(l)), files, size, language_names(d.languages, l))
                      : std::format(
                            "Found: {}. All files are there and unchanged ({} files, {}). Languages of the "
                            "texts: {}. This copy is ready to import.",
                            content::edition_name(d.edition_label, ui(l)), files, size, language_names(d.languages, l));
            break;
        case content::Match::close: {
            const std::size_t differ = d.scores.empty() ? 0 : d.scores.front().different + d.scores.front().extra;
            // Missing files take the place of the example: the box has room for ten lines.
            const std::string missing = std::to_string(check.missing.size());
            const std::string names = file_list(check.missing, 2, l);
            const std::string more =
                check.missing.empty()
                    ? (de(l) ? ", zum Beispiel durch einen Patch oder eine Veränderung."
                             : ", for example from a patch or a modification.")
                    : (de(l) ? ". Fehlende Dateien: " : ". Missing files: ") + missing + " (" + names + ").";
            const std::string what = differ == 1 ? std::string{de(l) ? "Eine Datei weicht ab oder kommt dazu"
                                                                     : "one file differs or is extra"}
                                     : de(l)     ? std::format("{} Dateien weichen ab oder kommen dazu", differ)
                                                 : std::format("{} files differ or are extra", differ);
            out = de(l)
                      ? std::format(
                            "Gefunden: {}, mit Abweichungen: {}{} Sprachen der Texte: {}. Der Import geht trotzdem; "
                            "das Spiel nimmt, was passt.",
                            content::edition_name(d.edition_label, ui(l)), what, more, language_names(d.languages, l))
                      : std::format(
                            "Found: {}, with differences: {}{} Languages of the texts: {}. The import still works; "
                            "the game takes what fits.",
                            content::edition_name(d.edition_label, ui(l)), what, more, language_names(d.languages, l));
            break;
        }
        case content::Match::incomplete:
            if (check.missing.size() == 1) {
                out = de(l) ? std::format(
                                  "Das sieht nach {} aus, aber eine Datei fehlt: {}. Ohne sie läuft das Spiel nicht. "
                                  "Füge eine weitere Quelle hinzu, die sie hat (zum Beispiel die Disc), oder wähle "
                                  "eine andere Kopie.",
                                  content::edition_name(d.edition_label, ui(l)), file_list(check.missing, 4, l))
                            : std::format(
                                  "This looks like {}, but one file is missing: {}. The game cannot run without it. "
                                  "Add another source that has it (for example the disc), or choose another copy.",
                                  content::edition_name(d.edition_label, ui(l)), file_list(check.missing, 4, l));
            } else {
                out = de(l) ? std::format(
                                  "Das sieht nach {} aus, aber {} Dateien fehlen: {}. Ohne sie läuft das Spiel "
                                  "nicht. Füge eine weitere Quelle hinzu, die sie hat (zum Beispiel die Disc), "
                                  "oder wähle eine andere Kopie.",
                                  content::edition_name(d.edition_label, ui(l)), check.missing.size(),
                                  file_list(check.missing, 4, l))
                            : std::format(
                                  "This looks like {}, but {} files are missing: {}. The game cannot run without "
                                  "them. Add another source that has them (for example the disc), or choose another "
                                  "copy.",
                                  content::edition_name(d.edition_label, ui(l)), check.missing.size(),
                                  file_list(check.missing, 4, l));
            }
            break;
        case content::Match::unknown:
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
            break;
    }
    if (check.source.kind == content::SourceKind::imported) {
        out = de(l) ? std::format("Dieses Spiel hast du früher importiert: {}.",
                                  content::edition_name(d.edition_label, ui(l)))
                    : std::format("This is the game you imported earlier: {}.",
                                  content::edition_name(d.edition_label, ui(l)));
    }
    if (d.match != content::Match::unknown) {
        out += describe_upgrade(d, upgrade, check.source.kind == content::SourceKind::imported, l);
    }
    if (d.match == content::Match::close) {
        const auto there = [&d](std::string_view name) {
            return std::ranges::find(d.files, name, &content::SourceFile::name) != d.files.end();
        };
        const DataLanguage texts =
            content::language_of_data(there, DataLanguage::automatic, content::original_language_of(d),
                                      content::computer_language())
                .language;
        const auto late = content::late_files_missing(there, texts);
        if (const std::string text = late_files_text(late, l); !text.empty() && late.size() < content::kLateFileCount) {
            out += " " + text;
        }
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

// The line after an action that did not go through.
std::string describe_notice(FlowNotice notice, Language l, bool earlier_whole) {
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
        case FlowNotice::dialog_failed:
            return de(l) ? "Der Dateidialog des Systems ließ sich nicht öffnen (unter Linux braucht er "
                           "xdg-desktop-portal oder zenity). Du kannst die Kopie auch beim Start nennen: "
                           "--import-screen --import-source PFAD"
                         : "The system's file dialog could not be opened (on Linux it needs xdg-desktop-portal or "
                           "zenity). You can also name your copy at the start: --import-screen --import-source PATH";
        case FlowNotice::nothing_to_import:
            return de(l) ? "Wähle zuerst eine Kopie, die bereit ist." : "Choose a copy that is ready first.";
        case FlowNotice::check_stopped:
            return de(l) ? "Die Prüfung wurde angehalten; die Liste bleibt, wie sie war."
                         : "The check was stopped; the list stays as it was.";
        case FlowNotice::cancelled:
            if (earlier_whole) {
                return de(l) ? "Der Import wurde angehalten. Das früher importierte Spiel ist unverändert."
                             : "The import was stopped. The game imported earlier is unchanged.";
            }
            return de(l) ? "Der Import wurde angehalten. Was schon kopiert ist, bleibt; ein neuer Import macht dort "
                           "weiter."
                         : "The import was stopped. What was copied stays; a new import carries on from there.";
    }
    return {};
}

// Progress of a running import.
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
    if (!s.file.empty()) {
        what += ": " + s.file;
    }
    what += de(l) ? ". Das dauert einen Moment; deine Kopie wird nur gelesen."
                  : ". This takes a moment; your copy is only read.";
    return what;
}

// Progress of checking a source.
std::string describe_checking(const FlowSnapshot& s, Language l) {
    std::string out = (de(l) ? "Prüfe: " : "Checking: ") + s.busy;
    std::string step;
    if (s.stage == "extract") {
        step = de(l) ? "Das Disc-Abbild wird gelesen" : "Reading the disc image";
    } else if (s.stage == "hash") {
        step = de(l) ? "Die Dateien werden geprüft" : "Checking the files";
    } else {
        step = de(l) ? "Es geht los" : "Starting";
    }
    if (s.total > 0) {
        step += std::format(" ({} / {})", s.done, s.total);
    }
    if (!s.file.empty()) {
        step += ": " + s.file;
    }
    return out + "\n" + step;
}

namespace {

// About the language of a game that has several (#1565): one sentence, the button under it changes it.
std::string texts_sentence(const ImportedLanguages& languages, DataLanguage texts, bool untouched, Language l) {
    if (languages.in_part && untouched) {
        const DataLanguageWord& part = data_language_word(*languages.in_part);
        const DataLanguageWord& now = data_language_word(languages.starts_in);
        return de(l) ? std::format("Diese Kopie hat die Texte auf {} nur zum Teil, darum zeigt das Spiel sie auf {}.",
                                   part.german, now.german)
                     : std::format("This copy has only a part of the texts in {}, so the game shows them in {}.",
                                   part.english, now.english);
    }
    if (languages.polish && untouched) {
        return de(l) ? "Das Original gab es nie auf Polnisch. Wähle eine andere Sprache mit dem Knopf unten."
                     : "The original was never translated into Polish. Choose another language with the button below.";
    }
    if (!languages.known && untouched) {
        return de(l) ? "In welcher Sprache deine Kopie startet, ist nicht zu erkennen. Wähle sie mit dem Knopf unten."
                     : "Nobody can tell in which language your copy starts. Choose it with the button below.";
    }
    const DataLanguageWord& word = data_language_word(texts);
    if (texts == languages.starts_in && untouched) {
        return de(l) ? std::format(
                           "Wie das Original deiner Kopie zeigt das Spiel seine Texte auf {}; der Knopf unten "
                           "ändert das.",
                           word.german)
                     : std::format(
                           "Like the original of your copy, the game shows its texts in {}; the button below "
                           "changes that.",
                           word.english);
    }
    return de(l) ? std::format("Das Spiel zeigt seine Texte auf {}.", word.german)
                 : std::format("The game shows its texts in {}.", word.english);
}

}  // namespace

// The text after a finished import.
std::string describe_result(const FlowSnapshot& s, Language l, DataLanguage texts, bool untouched) {
    if (!s.result) {
        return {};
    }
    const content::ImportResult& r = *s.result;
    std::string out =
        de(l) ? std::format("Importiert: {} ({} Dateien, {} neu kopiert, {} schon vorhanden). Sprachen der Texte: {}.",
                            content::edition_name(r.detection.edition_label, ui(l)), r.files, r.copied, r.skipped,
                            language_names(r.detection.languages, l))
              : std::format("Imported: {} ({} files, {} newly copied, {} already there). Languages of the texts: {}.",
                            content::edition_name(r.detection.edition_label, ui(l)), r.files, r.copied, r.skipped,
                            language_names(r.detection.languages, l));
    if (texts != DataLanguage::automatic && (s.languages.there.size() > 1 || s.languages.in_part)) {
        out += "\n" + texts_sentence(s.languages, texts, untouched, l);
    }
    for (const content::Message& note : r.note_messages) {
        out += "\n" + say(note, l);
    }
    if (r.detection.pre_131 && !content::unplayable_version(r.detection)) {
        out += de(l) ? "\nSpäter geht das im Remake so: Einstellungen (F10), Seite \"Anzeige\", \"Andere Kopie des "
                       "Spiels...\"."
                     : "\nTo do that later, in the Remake: settings (F10), page \"Interface\", \"Other copy of the "
                       "game...\".";
    }
    // About an older copy the notes say it all, and the first start has room for 13 lines only.
    if (!s.classic_warning.empty() && !r.detection.pre_131) {
        out += "\n" + s.classic_warning;
    }
    out += de(l) ? "\nDeine Kopie wurde nur gelesen. Die Daten liegen hier:\n"
                 : "\nYour copy was only read. The data is kept here:\n";
    out += content::to_utf8(r.data_dir);
    return out;
}

// The text after a failed import.
std::string describe_failure(const FlowSnapshot& s, Language l) {
    std::string out = de(l) ? "Der Import konnte nicht abgeschlossen werden:\n" : "The import could not be finished:\n";
    out += s.error_message.text.empty() ? s.error : say(s.error_message, l);
    if (s.earlier_whole) {
        out += de(l) ? "\nDas früher importierte Spiel ist unverändert und läuft weiter."
                     : "\nThe game imported earlier is unchanged and still works.";
    } else if (s.earlier_mixed) {
        out += de(l) ? "\nDas früher importierte Spiel ist gerade nicht vollständig: Ein anderes Programm hält Dateien "
                       "davon fest. Starte das Programm neu, dann legt es sie zurück."
                     : "\nThe game imported earlier is not complete at the moment: another program holds some of its "
                       "files. Start the program again, it then puts them back.";
    }
    out += de(l) ? "\nDeine Kopie wurde nicht verändert. Was schon kopiert ist, bleibt; ein neuer Import macht dort "
                   "weiter. Prüfe den freien Platz und ob die Kopie vollständig ist, oder wähle eine andere."
                 : "\nYour copy was not changed. What was copied stays; a new import carries on from there. Check the "
                   "free space and that the copy is complete, or choose another one.";
    return out;
}

}  // namespace openmoo2::app
