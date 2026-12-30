// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sentences about files of the player that another program holds (file_notices.hpp).
#include "openmoo2/app/file_notices.hpp"

#include <format>
#include <string_view>
#include <utility>

#include "fleet_handlers.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

void FileNotices::add(FileNotice::Kind kind, const std::filesystem::path& file, formats::PictureFault fault) {
    // The page is empty each time the player opens it, and the folder is looked at each time he picks his pointers.
    const bool again = kind == FileNotice::Kind::hall_unread || kind == FileNotice::Kind::pointer_refused;
    if (told_.insert(kind).second || again) {
        waiting_.push_back({.kind = kind, .file = file, .fault = fault});
    }
}

void FileNotices::add_sound(const std::filesystem::path& file, formats::SoundFault fault) {
    if (told_.insert(FileNotice::Kind::sound_refused).second) {
        waiting_.push_back({.kind = FileNotice::Kind::sound_refused, .file = file, .sound_fault = fault});
    }
}

std::optional<FileNotice> FileNotices::take() {
    if (waiting_.empty()) {
        return std::nullopt;
    }
    FileNotice next = std::move(waiting_.front());
    waiting_.erase(waiting_.begin());
    return next;
}

// Why an own picture cannot be used, and what helps.
static std::string_view picture_fault_text(formats::PictureFault fault, bool de) {
    switch (fault) {
        case formats::PictureFault::unknown_kind:
            return de ? "Die Datei ist kein Bild, das OpenMOO2 kennt: PNG, JPEG, WebP, BMP, TGA oder GIF."
                      : "The file is no picture that OpenMOO2 knows: PNG, JPEG, WebP, BMP, TGA or GIF.";
        case formats::PictureFault::too_large:
            return de ? "Es ist zu groß. Erlaubt sind 20 Millionen Bildpunkte, 8192 auf einer Seite und 64 MB."
                      : "It is too large. The limits are 20 million pixels, 8192 on a side and 64 MB.";
        case formats::PictureFault::unsupported:
            return de ? "Es ist in einer seltenen Form gespeichert. Speichere es mit einem Bildprogramm neu, als "
                        "gewöhnliches JPEG oder PNG in RGB-Farben."
                      : "It is saved in a rare form. Save it again with a picture program, as an ordinary JPEG or "
                        "PNG in RGB colours.";
        case formats::PictureFault::cut_off:
        case formats::PictureFault::damaged:
            break;
    }
    return de ? "Die Datei ist beschädigt oder unvollständig. Kopiere oder speichere sie noch einmal."
              : "The file is damaged or incomplete. Copy or save it again.";
}

// Why a file cannot take the place of a sound, and what helps.
static std::string_view sound_fault_text(formats::SoundFault fault, bool de) {
    switch (fault) {
        case formats::SoundFault::unknown_name:
            return de ? "Das Spiel hat keinen Ton mit diesem Namen. Die Anleitung für Mods nennt alle Namen."
                      : "The game has no sound of this name. The guide for mods lists all names.";
        case formats::SoundFault::other_kind:
        case formats::SoundFault::not_a_sound:
            return de ? "OpenMOO2 spielt WAV, FLAC und OGG Vorbis. Speichere den Ton mit einem Tonprogramm so."
                      : "OpenMOO2 plays WAV, FLAC and OGG Vorbis. Save the sound like that with a sound program.";
        case formats::SoundFault::unsupported:
            return de ? "Speichere sie als WAV oder FLAC mit 16 Bit oder als OGG, Mono oder Stereo, höchstens 48000 Hz."
                      : "Save it as WAV or FLAC with 16 bit or as OGG, mono or stereo, at most 48000 Hz.";
        case formats::SoundFault::too_long:
            return de ? "Sie ist zu lang: Musik darf 10 Minuten dauern, ein Ton 15 Sekunden."
                      : "It is too long: music may last 10 minutes, a sound 15 seconds.";
        case formats::SoundFault::too_short:
            return de ? "Sie ist leer oder zu kurz: Musik muss mindestens eine Sekunde dauern."
                      : "It is empty or too short: music must last at least one second.";
        case formats::SoundFault::cut_off:
        case formats::SoundFault::unreadable:
            break;
    }
    return de ? "Sie ist beschädigt oder unvollständig. Kopiere oder speichere sie noch einmal."
              : "It is damaged or incomplete. Copy or save it again.";
}

std::string file_notice_text(const FileNotice& notice, Language language) {
    const bool de = language == Language::german;
    const std::string name = path_to_text(notice.file.filename());
    // Nobody knows for sure why a file cannot be written.
    const auto not_written = [&](std::string_view what) {
        return de ? std::format(
                        "{} Vielleicht ist der Datenträger voll, oder {} ist schreibgeschützt oder in einem anderen "
                        "Programm geöffnet.",
                        what, name)
                  : std::format("{} Perhaps the disk is full, or {} is write-protected or open in another program.",
                                what, name);
    };
    switch (notice.kind) {
        case FileNotice::Kind::settings_unread:
            return de ? std::format(
                            "{} lässt sich gerade nicht lesen. Vielleicht hat ein anderes Programm die Datei geöffnet. "
                            "Bis zum nächsten Start gelten die Standardwerte und der übliche Ordner für "
                            "Spielstände. Deine Datei bleibt, wie sie ist.",
                            name)
                      : std::format(
                            "{} cannot be read now. Perhaps another program has the file open. The default settings "
                            "and the usual folder of the saves apply until the next start. Your file stays as it is.",
                            name);
        case FileNotice::Kind::settings_not_saved:
            return not_written(de ? "Deine Einstellungen konnten nicht gespeichert werden."
                                  : "Your settings could not be saved.") +
                   (de ? " Beim Beenden versucht OpenMOO2 es noch einmal."
                       : " OpenMOO2 tries it again when you leave.");
        case FileNotice::Kind::hall_unread:
            return de ? std::format(
                            "Die Ruhmeshalle lässt sich gerade nicht lesen. Vielleicht hat ein anderes Programm {} "
                            "geöffnet. Versuche es gleich noch einmal.",
                            name)
                      : std::format(
                            "The hall of fame cannot be read now. Perhaps another program has {} open. Try again in a "
                            "moment.",
                            name);
        case FileNotice::Kind::picture_refused: {
            constexpr std::size_t kMostLetters = 40;  // any name fits the box
            const std::string picture = shortened(name, kMostLetters);
            return de ? std::format("Dein Bild {} lässt sich nicht zeigen. {} Bis dahin siehst du ein anderes Bild.",
                                    picture, picture_fault_text(notice.fault, true))
                      : std::format("Your picture {} cannot be shown. {} Until then you see another picture.", picture,
                                    picture_fault_text(notice.fault, false));
        }
        case FileNotice::Kind::pointer_refused: {
            constexpr std::size_t kMostLetters = 40;
            const std::string picture = shortened(name, kMostLetters);
            return de ? std::format(
                            "Dein Mauszeiger {} lässt sich nicht verwenden. Es muss ein gewöhnliches PNG sein, so "
                            "breit "
                            "wie hoch, mit 16 bis 256 Bildpunkten auf jeder Seite und höchstens 1 MB. Bis dahin siehst "
                            "du an seiner Stelle den des Originals.",
                            picture)
                      : std::format(
                            "Your mouse pointer {} cannot be used. It has to be an ordinary PNG, as wide as high, with "
                            "16 to 256 pixels on each side and at most 1 MB. Until then you see the original's in its "
                            "place.",
                            picture);
        }
        case FileNotice::Kind::sound_refused: {
            constexpr std::size_t kMostLetters = 40;
            const std::string sound = shortened(name, kMostLetters);
            return de ? std::format(
                            "Deine Datei {} lässt sich nicht abspielen. {} Bis dahin hörst du den Ton des Spiels.",
                            sound, sound_fault_text(notice.sound_fault, true))
                      : std::format("Your file {} cannot be played. {} Until then you hear the sound of the game.",
                                    sound, sound_fault_text(notice.sound_fault, false));
        }
        case FileNotice::Kind::places_refused: {
            constexpr std::size_t kMostLetters = 40;
            const std::string picture = shortened(name, kMostLetters);
            const std::string beside = shortened(path_to_text(notice.file.stem()) + ".txt", kMostLetters);
            return de ? std::format(
                            "Dein Bild {} lässt sich nicht zeigen: Die Textdatei {} daneben fehlt oder sagt nicht, wo "
                            "die Fenster des Saals sind. Bis dahin siehst du ein anderes Bild.",
                            picture, beside)
                      : std::format(
                            "Your picture {} cannot be shown: the text file {} beside it is missing or does not say "
                            "where the windows of the hall are. Until then you see another picture.",
                            picture, beside);
        }
        case FileNotice::Kind::settings_refused:
            return de ? std::format(
                            "{} ist leer, beschädigt oder keine Textdatei. Deshalb gelten die Standardwerte und der "
                            "übliche Ordner für Spielstände. Eine beschädigte Datei überschreibt OpenMOO2 nie, ohne "
                            "sie mit dem Zusatz -old aufzuheben. Ändere eine Einstellung, dann schreibt es eine neue.",
                            name)
                      : std::format(
                            "{} is empty, damaged or no text file. So the default settings and the usual folder of "
                            "the saves apply. OpenMOO2 never writes over a damaged file without keeping it, with -old "
                            "in its name. Change any setting, and it writes a new one.",
                            name);
        case FileNotice::Kind::hall_damaged:
            return de ? std::format(
                            "{} ist beschädigt. Deshalb fehlen in der Ruhmeshalle die Einträge von früher. OpenMOO2 "
                            "hebt die beschädigte Datei auf.",
                            name)
                      : std::format(
                            "{} is damaged. So the entries of before are missing in the hall of fame. OpenMOO2 keeps "
                            "the damaged file.",
                            name);
        case FileNotice::Kind::race_unread:
        case FileNotice::Kind::race_damaged: {
            const bool held = notice.kind == FileNotice::Kind::race_unread;
            return de ? std::format("Dein zuletzt gespieltes eigenes Volk steht nicht zur Wahl: {} {}", name,
                                    held ? "lässt sich gerade nicht lesen. Vielleicht hat ein anderes Programm die "
                                           "Datei geöffnet."
                                         : "ist beschädigt.")
                      : std::format(
                            "The custom race you played last cannot be chosen: {} {}", name,
                            held ? "cannot be read now. Perhaps another program has the file open." : "is damaged.");
        }
        case FileNotice::Kind::hall_not_saved:
            break;
    }
    return not_written(de ? "Das Ergebnis konnte nicht in die Ruhmeshalle eingetragen werden."
                          : "The score could not be entered in the hall of fame.");
}

std::string settings_unread_import_text(const std::filesystem::path& file, Language language) {
    const std::string name = path_to_text(file.filename());
    return language == Language::german
               ? std::format(
                     "{} lässt sich gerade nicht lesen, vielleicht hat ein anderes Programm die Datei offen. Steht "
                     "darin "
                     "der Ordner deiner Spieldaten, dann beende und starte neu: Du brauchst keinen Import.",
                     name)
               : std::format(
                     "{} cannot be read now, perhaps another program has it open. If the folder of your game data "
                     "stands "
                     "in it, quit and start again: you need no import.",
                     name);
}

std::string settings_refused_import_text(const std::filesystem::path& file, Language language) {
    const std::string name = path_to_text(file.filename());
    return language == Language::german
               ? std::format(
                     "{} ist leer, beschädigt oder keine Textdatei. Stand darin der Ordner deiner Spieldaten, dann "
                     "trage ihn wieder ein und starte neu, oder importiere das Spiel hier noch einmal.",
                     name)
               : std::format(
                     "{} is empty, damaged or no text file. If the folder of your game data stood in it, write it in "
                     "again and start anew, or import the game here once more.",
                     name);
}

Language language_without_data(std::optional<Language> chosen) {
    if (chosen) {
        return *chosen;
    }
    return content::ui_language_from_environment() == content::UiLanguage::de ? Language::german : Language::english;
}

// A folder's name for a text of few lines: a very long one keeps its end, at most `kMost` bytes of it.
static std::string folder_in_a_sentence(const std::filesystem::path& folder, std::size_t kMost = 140) {
    std::string text = path_to_text(folder);
    if (text.size() > kMost) {
        std::size_t from = text.size() - kMost;
        while (from < text.size() && (static_cast<unsigned char>(text[from]) & 0xC0U) == 0x80U) {
            ++from;  // not in the middle of a letter
        }
        text = "..." + text.substr(from);
    }
    return text;
}

// The sentence for a data folder whose path is only too long (#2150); else empty.
static std::string long_data_folder_text(const std::filesystem::path& folder, bool named, Language language) {
    const bool de = language == Language::german;
    // Windows calls such a folder "not there".
    std::error_code length;
    (void)std::filesystem::is_directory(folder, length);
    if (folder.empty() || !path_too_long(folder, kShortFolderPath, length)) {
        return {};
    }
    const std::string_view system = kNamesAreText ? (de ? "Windows" : "this Windows") : (de ? "System" : "this system");
    // A folder nobody has named may never have held data: nothing is said about an import not needed.
    if (!named) {
        return std::format("{} {}",
                           de ? std::format("Der Pfad des Ordners für die Spieldaten ist zu lang für dieses {}, "
                                            "dorthin lässt sich nichts importieren.",
                                            system)
                              : std::format("The path of the folder for the game data is too long for {}, nothing "
                                            "can be imported there.",
                                            system),
                           long_path_advice(language));
    }
    return std::format("{} {} {}",
                       de ? std::format("Der Pfad deiner Spieldaten ist zu lang für dieses {}.", system)
                          : std::format("The path of your game data is too long for {}.", system),
                       long_path_advice(language),
                       de ? "Starte dann neu: Du brauchst keinen Import." : "Then start again: you need no import.");
}

std::optional<std::string> no_data_screen_text(const Options& options, Language language) {
    if (run_by_machine(options)) {
        return std::nullopt;
    }
    std::string folder = "?";
    try {
        const std::filesystem::path dir = data_folder(options);
        folder = folder_in_a_sentence(dir, 100);  // the hint below stays free
        // Classic keeps its sentence, as on the import screen.
        if (const std::string too_long = options.presentation != Presentation::classic
                                             ? long_data_folder_text(dir, !options.data_dir.empty(), language)
                                             : std::string{};
            !too_long.empty()) {
            return std::format(
                "{}\n\n{}\n\n{}",
                language == Language::german ? "Das Spiel kann nicht starten." : "The game cannot start.", too_long,
                folder);
        }
    } catch (const content::ImportError& e) {
        OPENMOO2_LOG_DEBUG("app", "no data folder to name: {}", e.what());
    }
    return language == Language::german
               ? std::format(
                     "Das Spiel kann nicht starten. In diesem Ordner sind keine Spieldaten, oder er ist gerade nicht "
                     "da oder lässt sich nicht öffnen: {}\n\nLiegt er auf einem Stick oder Netzlaufwerk, verbinde es "
                     "und starte neu. Sonst starte "
                     "das Programm zusätzlich mit --import-screen und importiere dein Spiel.",
                     folder)
               : std::format(
                     "The game cannot start. There are no game data in this folder, or it is not there or cannot be "
                     "opened now: {}\n\n"
                     "If it is on a stick or a network drive, connect it and start again. Else start the program with "
                     "--import-screen added and import your game.",
                     folder);
}

std::string data_folder_import_text(const std::filesystem::path& folder, bool named, Language language,
                                    bool tells_length) {
    const bool de = language == Language::german;
    if (std::string text = tells_length ? long_data_folder_text(folder, named, language) : std::string{};
        !text.empty()) {
        return text;
    }
    std::error_code ec;
    const bool there = std::filesystem::status(folder, ec).type() != std::filesystem::file_type::not_found;
    if (!there) {
        return !named ? std::string{}
               : de   ? std::format(
                          "Der Ordner deiner Spieldaten ist nicht da: {}. Liegt er auf einem Stick oder "
                            "Netzlaufwerk, verbinde es und starte neu: Dann brauchst du keinen Import.",
                          folder_in_a_sentence(folder))
                    : std::format(
                          "The folder of your game data is not there: {}. If it is on a stick or a network drive, "
                          "connect it and start again: then you need no import.",
                          folder_in_a_sentence(folder));
    }
    ec.clear();
    const std::filesystem::directory_iterator look(folder, ec);
    if (!ec) {
        return {};
    }
    return de ? std::format(
                    "Der Ordner deiner Spieldaten lässt sich nicht lesen: {}. Prüfe, ob du ihn öffnen darfst, und "
                    "starte neu: Dann brauchst du keinen Import.",
                    folder_in_a_sentence(folder))
              : std::format(
                    "The folder of your game data cannot be read: {}. Check that you may open it, and start again: "
                    "then you need no import.",
                    folder_in_a_sentence(folder));
}

void show_file_notice(Session& session, ui::ScreenStack& stack, bool tells) {
    if (session.file_notices.empty()) {
        return;
    }
    if (!tells) {
        while (session.file_notices.take()) {  // the log has it
        }
        return;
    }
    if (session.assets == nullptr || stack.empty() || stack.fading() || ui::is_film(stack.top()->name())) {
        return;
    }
    if (const auto notice = session.file_notices.take()) {
        const std::string text = render::utf8_to_font_text(file_notice_text(*notice, session.language));
        if (auto box = note_box(session, text); box.next) {
            stack.push(std::move(box.next));
        }
    }
}

}  // namespace openmoo2::app
