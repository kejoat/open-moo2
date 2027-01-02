// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of own files in the game (own_files_list.hpp).
#include "openmoo2/app/own_files_list.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "campaign_boxes.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/file_notices.hpp"
#include "openmoo2/app/settings_host.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/ui/own_hall.hpp"
#include "openmoo2/ui/pointer_set.hpp"

namespace openmoo2::app {
namespace {

namespace fs = std::filesystem;
using Kind = ui::OwnFileRow::Kind;
using ui::Bilingual;

// Words in the language of the window.
struct Words {
    bool de = false;
    [[nodiscard]] std::string operator()(std::string_view en, std::string_view german) const {
        return std::string{de ? german : en};
    }
};

// A sentence of a finder ("the file ends too early") as one of a text.
std::string sentence(std::string text) {
    if (text.empty()) {
        return text;
    }
    if (text.front() >= 'a' && text.front() <= 'z') {
        text.front() = static_cast<char>(text.front() - 'a' + 'A');
    }
    return text + ". ";
}

std::string file_name(const fs::path& file) {
    return path_to_text(file.filename());
}

// "Folder: C:/.../pictures", with a word when the player has still to make it.
std::string folder_line(const fs::path& folder, const Words& w) {
    if (folder.empty()) {
        return w("There is no folder for files of yours in this run.",
                 "In diesem Lauf gibt es keinen Ordner für eigene Dateien.");
    }
    std::error_code ec;
    return w("Folder: ", "Ordner: ") + path_to_text(folder) +
           (fs::is_directory(folder, ec) ? std::string{} : w(" (not there yet)", " (noch nicht da)"));
}

// The groups of a list in their order, each with its heading, the empty ones left out.
struct Group {
    std::string title{}, side{};
    std::vector<ui::OwnFileRow> rows{};
};
std::vector<ui::OwnFileRow> in_groups(std::vector<Group> groups) {
    std::vector<ui::OwnFileRow> out;
    for (Group& g : groups) {
        if (g.rows.empty()) {
            continue;
        }
        out.push_back({.kind = Kind::heading, .title = std::move(g.title), .side = std::move(g.side)});
        std::ranges::move(g.rows, std::back_inserter(out));
    }
    return out;
}

// ---- sounds ----

// Two or three words on why a file is not used; the whole reason stands below the list.
std::string short_fault(formats::SoundFault fault, const Words& w) {
    switch (fault) {
        case formats::SoundFault::unknown_name:
            return w("unknown name", "unbekannter Name");
        case formats::SoundFault::other_kind:
        case formats::SoundFault::not_a_sound:
            return w("another kind of file", "andere Dateiart");
        case formats::SoundFault::unsupported:
            return w("another form", "andere Form");
        case formats::SoundFault::too_short:
            return w("too short", "zu kurz");
        case formats::SoundFault::too_long:
            return w("too long", "zu lang");
        case formats::SoundFault::cut_off:
            return w("damaged", "beschädigt");
        case formats::SoundFault::unreadable:
            break;
    }
    return w("cannot be read now", "gerade nicht lesbar");
}

std::string place_title(const formats::SoundPlace& place, const Words& w) {
    std::string title = w(place.en, place.de);
    if (!title.empty() && title.front() >= 'a' && title.front() <= 'z') {
        title.front() = static_cast<char>(title.front() - 'a' + 'A');
    }
    return title;
}

// "battle-1.flac", or "battle-1.flac of the mod X".
std::string whole_name(const SoundFile& f, const Words& w) {
    const std::string name = f.inside.empty() ? file_name(f.file) : f.inside;
    return f.mod.en.empty() ? name
                            : std::format("{}{}", name, w(" of the mod ", " aus dem Mod ") + w(f.mod.en, f.mod.de));
}

// The line of a file that is not used.
ui::OwnFileRow unused_sound(const SoundFile& f, std::span<const SoundFile> all,
                            const std::optional<formats::SoundProblem>& later, const Words& w) {
    const bool whole_mod = f.place == nullptr && !f.mod.en.empty();
    ui::OwnFileRow row{.kind = Kind::unused, .title = whole_mod ? "Mod " + w(f.mod.en, f.mod.de) : whole_name(f, w)};
    const std::string meant =
        f.place != nullptr ? w("For: ", "Für: ") + place_title(*f.place, w) + ". " : std::string{};
    if (whole_mod) {
        row.side = w("does not count", "zählt nicht");
        row.text = sentence(w(f.why.en, f.why.de)) +
                   w("Its sounds are not used. The window Mods in the main menu says more.",
                     "Seine Töne werden nicht verwendet. Mehr sagt das Fenster Mods im Hauptmenü.");
        return row;
    }
    if (later) {
        row.side = short_fault(later->fault, w);
        row.text = meant +
                   w("It was found, but turned out to be unusable when it was read to its end. ",
                     "Die Datei wurde gefunden, erwies sich aber beim Lesen bis zum Ende als unbrauchbar. ") +
                   sentence(w(later->en, later->de)) + std::string{sound_fault_text(later->fault, w.de)};
        return row;
    }
    switch (f.state) {
        case SoundFile::State::covered: {
            // The file that took its place may have lost it to a third one.
            const SoundFile* last = &all[f.by];
            while (last->state == SoundFile::State::covered) {
                last = &all[last->by];
            }
            const SoundFile& by = *last;
            row.side = w("another file counts", "andere Datei zählt");
            const bool same_folder = f.mod.en.empty() && by.mod.en.empty();
            row.text = meant + w("Instead counts: ", "Stattdessen zählt: ") + whole_name(by, w) + ". " +
                       (same_folder         ? w("Of files with the same name FLAC goes before OGG and OGG before WAV.",
                                                "Von Dateien mit demselben Namen geht FLAC vor OGG und OGG vor WAV.")
                        : by.mod.en.empty() ? w("Files in your own folder go before those of mods.",
                                                "Dateien in deinem eigenen Ordner gehen denen der Mods vor.")
                                            : w("Of two mods the one lower in the list counts.",
                                                "Von zwei Mods zählt der, der in der Liste tiefer steht."));
            break;
        }
        case SoundFile::State::held:
            row.side = short_fault(formats::SoundFault::unreadable, w);
            row.text = meant +
                       w("Another program has the file open, or it is still being written. The game tries again by "
                         "itself.",
                         "Ein anderes Programm hat die Datei offen, oder sie wird noch geschrieben. Das Spiel versucht "
                         "es von selbst wieder.");
            break;
        default:
            row.side = short_fault(f.why.fault, w);
            row.text = meant + sentence(w(f.why.en, f.why.de)) + std::string{sound_fault_text(f.why.fault, w.de)};
    }
    return row;
}

}  // namespace

ui::OwnFileList own_sound_list(const FoundSounds& found, const fs::path& folder, Language language) {
    const Words w{language == Language::german};
    Group used{.title = w("In use", "Im Einsatz")}, unused{.title = w("Not used", "Nicht verwendet")};
    Group game{.title = w("The game's own", "Vom Spiel"),
               .side = w("name for a file of yours", "Name für deine Datei")};
    std::vector<std::pair<const formats::SoundPlace*, const SoundFile*>> counting;
    for (const SoundFile& f : found.files) {
        const auto later = f.state == SoundFile::State::counts ? found_wrong(f.file, f.inside)
                                                               : std::optional<formats::SoundProblem>{};
        if (f.state == SoundFile::State::counts && !later) {
            counting.emplace_back(f.place, &f);
        } else {
            unused.rows.push_back(unused_sound(f, found.files, later, w));
        }
    }
    std::array<std::size_t, 2> mine{}, all{};  // sounds, music
    for (const formats::SoundPlace& place : formats::sound_places()) {
        ++all.at(place.music ? 1 : 0);
        const auto at =
            std::ranges::find(counting, &place, &std::pair<const formats::SoundPlace*, const SoundFile*>::first);
        if (at == counting.end()) {
            game.rows.push_back(
                {.kind = Kind::game,
                 .title = place_title(place, w),
                 .side = std::string{place.name},
                 .text = w.de ? std::format("Hier erklingt der Ton des Spiels. Eine Datei {0}.wav, {0}.flac oder "
                                            "{0}.ogg im Unterordner {1} ersetzt ihn.",
                                            place.name, place.music ? "music" : "sounds")
                              : std::format("The game's own sound is heard here. A file {0}.wav, {0}.flac or {0}.ogg "
                                            "in the folder {1} takes its place.",
                                            place.name, place.music ? "music" : "sounds")});
            continue;
        }
        ++mine.at(place.music ? 1 : 0);
        const SoundFile& f = *at->second;
        used.rows.push_back({.kind = Kind::used,
                             .title = place_title(place, w),
                             .side = f.mod.en.empty() ? file_name(f.file) : "Mod " + w(f.mod.en, f.mod.de),
                             .text = w("In its place: ", "An seiner Stelle: ") + whole_name(f, w) + ". " +
                                     w("Its beginning is in order. The game reads it to its end when it is played for "
                                       "the first time; what is wrong there stands here afterwards.",
                                       "Der Anfang der Datei ist in Ordnung. Bis zum Ende liest das Spiel sie erst, "
                                       "wenn sie zum ersten Mal erklingt; was dort falsch ist, steht danach hier.")});
    }
    ui::OwnFileList out{.folder = folder_line(folder, w)};
    out.sum = !found.looked ? w("\"Own sounds\" is off: no file of yours and no mod replaces anything.",
                                "\"Eigene Töne\" ist aus: Keine deiner Dateien und kein Mod ersetzt etwas.")
              : w.de ? std::format("Ersetzt: {} von {} Musikstücken, {} von {} Tönen. Nicht verwendet: {}.", mine[1],
                                   all[1], mine[0], all[0], unused.rows.size())
                     : std::format("Replaced: {} of {} pieces of music, {} of {} sounds. Not used: {}.", mine[1],
                                   all[1], mine[0], all[0], unused.rows.size());
    out.rows = in_groups({std::move(used), std::move(unused), std::move(game)});
    return out;
}

// ---- pictures ----

namespace {

struct Scene {
    Bilingual title{}, about{};
    std::string_view folder{};
};
constexpr std::array<Scene, kOwnPictureKinds> kScenes{{
    {{"Council", "Rat"}, {"when the council meets", "wenn der Rat zusammentritt"}, "council"},
    {{"Audience", "Audienz"}, {"in talks with other empires", "in Gesprächen mit anderen Reichen"}, "audience"},
    {{"News", "Nachrichten"}, {"in the news", "in den Nachrichten"}, "news"},
    {{"Invaders", "Invasoren"}, {"when the invaders speak", "wenn die Invasoren sprechen"}, "invaders"},
    {{"Cave of the invaders", "Höhle der Invasoren"},
     {"at the beginning of that scene", "am Beginn dieser Szene"},
     "invaders-cave"},
}};

// Which picture of a folder a window of this shape gets, as the scenes choose it.
struct Choice {
    std::optional<std::size_t> hall{};
    bool few_seats = false;  // a council's: too few of its windows are seen, so the game's own hall is shown
};
Choice choice_of(const OwnPictureFolder& folder, OwnPicture what, render::Size window) {
    if (!folder.halls || window.w <= 0 || window.h <= 0) {
        return {};
    }
    std::vector<std::size_t> unusable;  // known to be damaged
    for (const PictureFile& f : folder.files) {
        if (f.state == PictureFile::State::usable && found_wrong_picture(f.file)) {
            unusable.push_back(f.hall);
        }
    }
    Choice out{.hall = ui::choose_hall(*folder.halls, window, unusable)};
    if (out.hall && what == OwnPicture::council) {
        const ui::OwnHalls::Hall& hall = folder.halls->halls[*out.hall];
        out.few_seats =
            ui::seen_windows(hall.windows, ui::place_hall(hall.size, window), window).size() < ui::kFewestHallSeats;
    }
    return out;
}

std::string short_fault(const PictureFile& f, const std::optional<formats::PictureFault>& fault, const Words& w) {
    if (f.state == PictureFile::State::refused && !fault) {
        return w("text file missing or wrong", "Textdatei fehlt oder ist falsch");
    }
    switch (fault.value_or(formats::PictureFault::damaged)) {
        case formats::PictureFault::unknown_kind:
            return w("another kind of file", "andere Dateiart");
        case formats::PictureFault::too_large:
            return w("too large", "zu groß");
        case formats::PictureFault::unsupported:
            return w("another form", "andere Form");
        default:
            return w("damaged", "beschädigt");
    }
}

// The line of one picture of a scene.
ui::OwnFileRow picture_row(const PictureFile& f, const Scene& scene, const Choice& choice, render::Size window,
                           const Words& w) {
    ui::OwnFileRow row{.kind = Kind::unused, .title = file_name(f.file)};
    const auto later =
        f.state == PictureFile::State::usable ? found_wrong_picture(f.file) : std::optional<formats::PictureFault>{};
    if (f.state == PictureFile::State::refused || later) {
        const auto fault = later ? later : f.fault;
        row.side = short_fault(f, fault, w);
        row.text = fault ? std::string{picture_fault_text(*fault, w.de)}
                         : std::format("{} {}", path_to_text(f.file.stem()) + ".txt",
                                       w("has to stand beside the picture and say where at least six windows of the "
                                         "hall are. openmoo2-tool picture windows makes it.",
                                         "muss neben dem Bild liegen und sagen, wo mindestens sechs Fenster des Saals "
                                         "sind. openmoo2-tool picture windows erzeugt sie."));
        return row;
    }
    const std::string size = std::format("{}x{}", f.size.w, f.size.h);
    switch (f.state) {
        case PictureFile::State::covered:
            row.side = w("another file counts", "andere Datei zählt");
            row.text = std::format("{} {} {}", file_name(f.by),
                                   w("has the same name and counts.", "hat denselben Namen und zählt."),
                                   w("The order is PNG, JPEG, WebP, BMP, TGA, GIF.",
                                     "Die Reihenfolge ist PNG, JPEG, WebP, BMP, TGA, GIF."));
            return row;
        case PictureFile::State::too_many:
            row.side = w("too many pictures", "zu viele Bilder");
            row.text = w.de ? std::format("Nur {} Bilder eines Ordners werden angesehen.", kMostOwnPictures)
                            : std::format("Only {} pictures of a folder are looked at.", kMostOwnPictures);
            return row;
        case PictureFile::State::held:
            row.side = w("cannot be read now", "gerade nicht lesbar");
            row.text =
                w("Another program has the file open, or it is still being written. The game tries again when "
                  "the scene comes.",
                  "Ein anderes Programm hat die Datei offen, oder sie wird noch geschrieben. Das Spiel versucht "
                  "es wieder, wenn die Szene kommt.");
            return row;
        default:
            break;
    }
    if (window.w <= 0 || window.h <= 0) {
        row.side = w("Widescreen is off", "Breitbild ist aus");
        row.text = size + w(" pixels. Own pictures of the scenes need the setting \"Widescreen\" on the page Graphics.",
                            " Bildpunkte. Eigene Bilder der Szenen brauchen die Einstellung \"Breitbild\" auf der "
                            "Seite Grafik.");
        return row;
    }
    const std::string shape = std::format("{}x{}", window.w, window.h);
    if (choice.hall != f.hall) {
        row.side = w("for another window shape", "für andere Fensterform");
        row.text =
            w.de ? std::format(
                       "{} Bildpunkte. Zu deinem Fenster ({}) passt ein anderes Bild dieses Ordners "
                       "besser.",
                       size, shape)
                 : std::format("{} pixels. Another picture of this folder fits your window ({}) better.", size, shape);
        return row;
    }
    if (choice.few_seats) {
        row.side = w("too few windows seen", "zu wenige Fenster zu sehen");
        row.text = w.de ? std::format(
                              "{} Bildpunkte. In deinem Fenster ({}) sind weniger als sechs Fenster des Saals "
                              "zu sehen, deshalb kommt der Saal des Spiels.",
                              size, shape)
                        : std::format(
                              "{} pixels. In your window ({}) fewer than six windows of the hall are seen, so "
                              "the game's own hall comes.",
                              size, shape);
        return row;
    }
    row.kind = Kind::used;
    row.side = w("in use", "im Einsatz");
    row.text = w.de ? std::format(
                          "{} Bildpunkte. Du siehst es {}, es passt am besten zu deinem Fenster ({}). Ganz "
                          "gelesen wird es erst dann; was falsch ist, steht danach hier.",
                          size, scene.about.de, shape)
                    : std::format(
                          "{} pixels. You see it {}, it fits your window ({}) best. It is read to its end only "
                          "then; what is wrong stands here afterwards.",
                          size, scene.about.en, shape);
    return row;
}

// How a picture gets into a scene that has none.
std::string how_to(const Scene& scene, bool council, const Words& w) {
    return w.de ? std::format(
                      "Du siehst das Bild des Spiels. Ein Bild von dir (PNG, JPEG, WebP, BMP, TGA oder GIF) "
                      "gehört in den Unterordner {}{}.",
                      scene.folder,
                      council ? ", daneben eine Textdatei mit demselben Namen, die sagt, wo die Fenster des "
                                "Saals sind"
                              : "")
                : std::format(
                      "You see the game's own picture. One of yours (PNG, JPEG, WebP, BMP, TGA or GIF) belongs "
                      "into the folder {}{}.",
                      scene.folder,
                      council ? ", beside it a text file of the same name that says where the windows of the "
                                "hall are"
                              : "");
}

ui::OwnFileRow pointer_row(const PointerFile& f, bool on, const Words& w) {
    ui::OwnFileRow row{.kind = Kind::unused, .title = file_name(f.file)};
    switch (f.state) {
        case PointerFile::State::usable:
            row.kind = on ? Kind::used : Kind::unused;
            row.side = on ? w("in use", "im Einsatz") : w("another pointer is chosen", "anderer Zeiger gewählt");
            row.text = on ? w("This pointer stands in place of the game's own.",
                              "Dieser Zeiger steht an der Stelle des Zeigers des Spiels.")
                          : w("The file is good. It counts once \"Mouse pointer\" on the page Controls says \"Own "
                              "pictures\".",
                              "Die Datei ist in Ordnung. Sie zählt, sobald bei \"Mauszeiger\" auf der Seite Steuerung "
                              "\"Eigene Bilder\" gewählt ist.");
            break;
        case PointerFile::State::other_name: {
            row.side = w("unknown name", "unbekannter Name");
            row.text =
                w("There is no pointer of this name. The names are: ", "Diesen Zeiger gibt es nicht. Die Namen sind: ");
            for (std::size_t s = 0; s < ui::kPointerShapes; ++s) {
                row.text += std::format("{}{}", s == 0 ? "" : ", ", ui::pointer_shape_name(s));
            }
            row.text += ".";
            break;
        }
        case PointerFile::State::covered:
            row.side = w("another file counts", "andere Datei zählt");
            row.text = w("Another file has the same name in other large and small letters.",
                         "Eine andere Datei hat denselben Namen in anderer Groß- und Kleinschreibung.");
            break;
        case PointerFile::State::held:
            row.side = w("cannot be read now", "gerade nicht lesbar");
            row.text = w("Another program has the file open, or it is still being written. Look again in a moment.",
                         "Ein anderes Programm hat die Datei offen, oder sie wird noch geschrieben. Suche gleich "
                         "noch einmal.");
            break;
        case PointerFile::State::refused:
            row.side = w("cannot be used", "nicht verwendbar");
            row.text =
                w("It has to be an ordinary PNG, as wide as high, with 16 to 256 pixels on each side and at "
                  "most 1 MB.",
                  "Es muss ein gewöhnliches PNG sein, so breit wie hoch, mit 16 bis 256 Bildpunkten auf jeder "
                  "Seite und höchstens 1 MB.");
            break;
    }
    return row;
}

}  // namespace

OwnPicturesSeen look_at_all_pictures(const Session& session, const SettingsHost& host) {
    OwnPicturesSeen out;
    const fs::path one = own_pictures_folder(session.save_dir, OwnPicture::council);
    out.folder = one.empty() ? one : one.parent_path();
    out.on = session.program_is_remake() && session.comforts.own_pictures;
    out.window = host.scene_window ? host.scene_window() : render::Size{};
    out.pointers_on = host.pointer.get && host.pointer.get() == static_cast<int>(PointerStyle::own_files);
    for (std::size_t i = 0; out.on && i < kOwnPictureKinds; ++i) {
        const auto what = static_cast<OwnPicture>(i);
        out.scenes.at(i) = look_at_own_pictures(own_pictures_folder(session.save_dir, what), what);
    }
    if (session.program_is_remake()) {  // the pointers have a choice of their own, which the switch leaves alone
        out.pointers =
            host.look_at_pointers ? host.look_at_pointers() : read_own_pointers(own_pointers_folder(session.save_dir));
    }
    return out;
}

ui::OwnFileList own_picture_list(const OwnPicturesSeen& seen, Language language) {
    const Words w{language == Language::german};
    std::vector<Group> groups;
    std::size_t scenes_used = 0, pointers_used = 0, bad = 0;
    for (std::size_t i = 0; i < kOwnPictureKinds; ++i) {
        const Scene& scene = kScenes.at(i);
        const OwnPictureFolder& folder = seen.scenes.at(i);
        const auto what = static_cast<OwnPicture>(i);
        const Choice choice = choice_of(folder, what, seen.window);
        Group group{.title = w(scene.title.en, scene.title.de)};
        for (const PictureFile& f : folder.files) {
            group.rows.push_back(picture_row(f, scene, choice, seen.window, w));
            bad += f.state != PictureFile::State::usable || found_wrong_picture(f.file) ? 1U : 0U;
        }
        // The one in use first, then the others by name.
        std::ranges::stable_sort(group.rows, [](const ui::OwnFileRow& a, const ui::OwnFileRow& b) {
            return (a.kind == Kind::used) != (b.kind == Kind::used) ? a.kind == Kind::used : a.title < b.title;
        });
        if (!group.rows.empty() && group.rows.front().kind == Kind::used) {
            ++scenes_used;
        } else {
            group.rows.insert(group.rows.begin(), {.kind = Kind::game,
                                                   .title = w("The game's own picture", "Das Bild des Spiels"),
                                                   .text = how_to(scene, what == OwnPicture::council, w)});
        }
        groups.push_back(std::move(group));
    }
    Group pointers{.title = w("Mouse pointers", "Mauszeiger")};
    for (const PointerFile& f : seen.pointers.files) {
        pointers.rows.push_back(pointer_row(f, seen.pointers_on, w));
        pointers_used += pointers.rows.back().kind == Kind::used ? 1U : 0U;
        bad += f.state != PointerFile::State::usable ? 1U : 0U;
    }
    if (pointers_used == 0) {
        pointers.rows.insert(
            pointers.rows.begin(),
            {.kind = Kind::game,
             .title = w("No pointer of yours", "Kein Zeiger von dir"),
             .text = w("PNG files for it belong into the folder pointers, normal.png for the usual one. They count "
                       "while \"Mouse pointer\" on the page Controls says \"Own pictures\".",
                       "PNG-Dateien dafür gehören in den Unterordner pointers, normal.png für den gewöhnlichen. Sie "
                       "zählen, solange bei \"Mauszeiger\" auf der Seite Steuerung \"Eigene Bilder\" gewählt ist.")});
    }
    groups.push_back(std::move(pointers));
    ui::OwnFileList out{.folder = folder_line(seen.folder, w)};
    out.sum = !seen.on ? w("\"Own pictures\" is off: no scene shows a picture of yours.",
                           "\"Eigene Bilder\" ist aus: Keine Szene zeigt ein Bild von dir.")
              : w.de ? std::format("Dein Bild: {} von {} Szenen, {} von {} Mauszeigern. Unbrauchbar: {}.", scenes_used,
                                   kOwnPictureKinds, pointers_used, ui::kPointerShapes, bad)
                     : std::format("With a picture of yours: {} of {} scenes, {} of {} mouse pointers. Unusable: {}.",
                                   scenes_used, kOwnPictureKinds, pointers_used, ui::kPointerShapes, bad);
    out.rows = in_groups(std::move(groups));
    return out;
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_own_files(Session& session, const SettingsHost& host,
                                                                  ui::OwnFilesPage page) {
    if (!session.program_is_remake()) {  // no page leads here in Classic, and it looks into no folder
        return Unexpected<std::string>{"Classic has no files of the player's own"};
    }
    if (!session.assets) {
        return Unexpected<std::string>{"the list of own files needs the game's pictures: no data folder is open"};
    }
    auto art = ui::load_metal_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    // What was found at the last look, for another language.
    struct Seen {
        FoundSounds sounds{};
        OwnPicturesSeen pictures{};
    };
    const auto seen = std::make_shared<Seen>();
    auto screen = std::make_unique<ui::OwnFilesScreen>(
        std::move(*art), page, session.language, [&session, &host, seen](ui::OwnFilesPage which, bool again) {
            if (which == ui::OwnFilesPage::pictures) {
                if (again) {
                    seen->pictures = look_at_all_pictures(session, host);
                    static_cast<void>(take_refused_picture());  // the list says it, no box over it
                }
                return own_picture_list(seen->pictures, session.language);
            }
            if (again) {
                seen->sounds = host.look_at_sounds ? host.look_at_sounds() : FoundSounds{};
                static_cast<void>(take_refused_sound());
            }
            const fs::path music = own_sounds_folder(session.save_dir, true);
            return own_sound_list(seen->sounds, music.empty() ? music : music.parent_path(), session.language);
        });
    screen->offer_read([&session](const std::string& title, const std::string& text) {
        return show_campaign_boxes(session, {{title, text}}, {});
    });
    return std::unique_ptr<ui::Screen>{std::move(screen)};
}

}  // namespace openmoo2::app
