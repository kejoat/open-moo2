// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's page LOAD (#1800, #1802, docs/design/load-page.md): connects ui::LoadScreen with the saves of
// save_shelf.hpp. A chosen save goes the way of every load (load_chosen). Saves change only by a YES of the player:
// deleting (deleted_saves.hpp), in his own folder alone. The name he gives a playthrough stands in no save
// (playthrough_names.hpp).
#include "openmoo2/app/load_page.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "load_saved.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/playthrough_names.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/content/computer_places.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/render/text.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

// So long a page may wait before it opens: nobody sees it, and a small folder is there at once.
constexpr std::chrono::milliseconds kFirstWait{120};

// The word for a file the program has written by itself, "" for every other name; also for its name in another letter
// case, so that two on one disk have two names (#2237).
std::string known_name(const fs::path& file, bool german) {
    const std::string stem = content::to_utf8(file.stem());
    if (stem == "QUICKSAVE") {
        return german ? "Schnell" : "Quick";
    }
    if (stem == kClosedSaveName) {
        return german ? "Geschlossen" : "Closed";
    }
    if (stem == kErrorSaveName) {
        return german ? "Nach Fehler" : "After an error";
    }
    constexpr std::string_view kTurnSave = "AUTOSAVE";
    if (stem.starts_with(kTurnSave) && stem.find_first_not_of("0123456789", kTurnSave.size()) == std::string::npos) {
        const std::string number = stem.substr(kTurnSave.size());
        return (german ? "Automatisch" : "Automatic") + (number.empty() ? "" : " " + number);
    }
    return {};
}

class ShelfHost final : public ui::LoadHost {
public:
    ShelfHost(const Options& options, Session& session, bool several, bool over_menu)
        : options_(options),
          session_(session),
          several_(several),
          over_menu_(over_menu),
          at_once_(run_by_machine(options)) {
        read_saves();
    }

    [[nodiscard]] bool changed() override {
        const std::uint32_t now = shelf_.steps(), folder_now = folder_errand_.steps();
        bool more = std::exchange(renewed_, false) || now != shelf_seen_ || folder_now != folder_seen_;
        shelf_seen_ = now;
        folder_seen_ = folder_now;
        if (spoken_ != session_.language) {  // chosen with F10 over this page (#2240)
            spoken_ = session_.language;
            for (std::size_t i = 0; i < lines_.size(); ++i) {
                lines_[i] = line_of(found_[i]);
            }
            more = true;
        }
        return more;
    }

    [[nodiscard]] ui::LoadPage first_page() override {
        take_saves();
        return !done_ || games_.size() > 1 ? ui::LoadPage::games : ui::LoadPage::saves;
    }

    [[nodiscard]] ui::LoadGames games() override {
        take_saves();
        ui::LoadGames out;
        for (const Playthrough& game : games_) {
            out.games.push_back(game_entry(game));
            out.games.back().can_go = may_change();
            out.games.back().name = data_name(session_, out.games.back().title);
            if (const auto typed = names_.find(game_mark(game.game)); typed != names_.end()) {
                out.games.back().name = typed->second;
            }
        }
        if (done_ && !others_.empty()) {  // last, and not before the last game has its place
            ui::LoadGame& rest = out.games.emplace_back();
            rest.title = codes(words("Other files", "Andere Dateien"));
            rest.lines = {codes(words("Damaged, held by another program,", "Beschädigt, gerade in Gebrauch")),
                          codes(words("or of another version.", "oder von einer anderen Version.")),
                          codes(count_words(others_.size()))};
            rest.saves = others_.size();
        }
        if (going_) {
            out.note = words("Looking for its backups ...", "Die Sicherungen dazu werden gesucht ...");
            return out;
        }
        out.note = !done_ || trouble_ != Shelf::Trouble::none || too_long_ != 0 || out.games.empty() ? saves_note()
                   : games_.empty() ? words("No playthrough found", "Keine Partie gefunden")
                   : games_.size() == 1
                       ? words("1 playthrough found", "1 Partie gefunden")
                       : std::format("{} {}", games_.size(), words("playthroughs found", "Partien gefunden"));
        return out;
    }

    [[nodiscard]] ui::Transition delete_game(std::size_t game) override {
        if (game >= games_.size() || !may_change()) {
            return ui::Transition::stay();
        }
        if (trouble_ != Shelf::Trouble::none) {  // some of its saves may be missing here
            return save_notice(session_, codes(words("The folder of the saved games cannot be read to its end, so "
                                                     "nothing is deleted.",
                                                     "Der Ordner der Spielstände lässt sich nicht ganz lesen. Deshalb "
                                                     "wird nichts gelöscht.")));
        }
        going_ = games_[game].game;
        backups_ = shelf_of(SavePlace::backups);
        settle(backups_);
        renewed_ = true;  // the line below the list
        return due();
    }

    [[nodiscard]] ui::Transition rename_game(std::size_t game, const std::string& name) override {
        if (game >= games_.size() || !may_change()) {
            return ui::Transition::stay();
        }
        const GameIdentity& of = games_[game].game;
        const auto problem = name_playthrough(session_.save_dir, of, name);
        names_ = read_playthrough_names(session_.save_dir);  // another program may have named others
        if (!problem) {
            return ui::Transition::stay();
        }
        return save_notice(
            session_,
            codes(
                *problem == FileProblem::held
                    ? words(
                          "The name could not be kept: another program has the file with the names open. Try again in "
                          "a moment.",
                          "Der Name konnte nicht gespeichert werden: Ein anderes Programm hat die Datei mit den "
                          "Namen offen. Versuche es gleich noch einmal.")
                    : words("The name could not be kept. Perhaps the disk is full or write-protected.",
                            "Der Name konnte nicht gespeichert werden. Vielleicht ist der Datenträger voll oder "
                            "schreibgeschützt.")));
    }

    // The question about a playthrough, as soon as its backups are known.
    [[nodiscard]] ui::Transition due() override {
        if (!going_) {
            return ui::Transition::stay();
        }
        std::vector<ReadSave> kept;
        bool done = false, whole = true;
        backups_.look([&](const Shelf& s, bool all) {
            done = all;
            if (all) {
                kept = s.saves;
                whole = s.trouble == Shelf::Trouble::none;
            }
        });
        const auto game = std::ranges::find(games_, *going_, &Playthrough::game);
        if (!done && game != games_.end()) {
            return ui::Transition::stay();
        }
        going_.reset();
        renewed_ = true;
        if (game == games_.end() || !may_change()) {
            return ui::Transition::stay();
        }
        if (!whole) {
            return save_notice(session_, codes(words("The folder of the backups cannot be read to its end, so nothing "
                                                     "is deleted.",
                                                     "Der Ordner der Sicherungen lässt sich nicht ganz lesen. Deshalb "
                                                     "wird nichts gelöscht.")));
        }
        return ask_about_game(*game, kept);
    }

    void take_game(std::size_t game) override {
        going_.reset();
        filter_ = game < games_.size() ? Filter::game : Filter::others;
        chosen_game_ = game < games_.size() ? games_[game].game : GameIdentity{};
        pick_lines();
    }

    [[nodiscard]] std::optional<std::size_t> taken_game() const override {
        if (filter_ == Filter::others) {
            return games_.size();
        }
        const auto at = std::ranges::find(games_, chosen_game_, &Playthrough::game);
        return filter_ == Filter::game && at != games_.end()
                   ? std::optional{static_cast<std::size_t>(at - games_.begin())}
                   : std::nullopt;
    }

    [[nodiscard]] ui::LoadLines saves() override {
        take_saves();
        pick_lines();
        ui::LoadLines out;
        out.title = place_name(place_);
        for (const std::size_t i : shown_) {
            out.lines.push_back(lines_[i]);
            out.lines.back().can_go = may_change();
        }
        if (const auto bright = bright_line()) {
            out.lines[*bright].bright = true;
        }
        out.note = saves_note();
        if (out.note.empty() && place_ == SavePlace::folder && filter_ != Filter::game) {
            out.path = content::to_utf8(chosen_);
        }
        // The chosen playthrough has no save left: gone or damaged since the list was opened (#2095).
        out.gone = done_ && trouble_ == Shelf::Trouble::none && filter_ != Filter::none && shown_.empty();
        return out;
    }

    [[nodiscard]] ui::Transition load(std::size_t line) override {
        if (line >= shown_.size()) {
            return ui::Transition::stay();
        }
        const ReadSave& save = found_[shown_[line]];
        const SaveSlot slot = save.slot;
        ui::Transition next = load_chosen(options_, session_, slot, save.kind == SaveListKind::own, several_);
        if (next.kind == ui::Transition::Kind::push || next.kind == ui::Transition::Kind::stay) {
            read_saves();  // the running game may have been saved before
        }
        return over_menu_ ? into_game(std::move(next)) : std::move(next);
    }

    [[nodiscard]] ui::Transition delete_save(std::size_t line) override {
        if (line >= shown_.size() || !may_change()) {
            return ui::Transition::stay();
        }
        const std::size_t i = shown_[line];
        const ReadSave& save = found_[i];
        const ui::SaveRow& row = lines_[i].row;
        const bool known = row.state != ui::SaveRow::State::damaged;
        // Name and star date stand in the codes of the fonts already, the other words do not.
        std::string text = codes(words("Delete this saved game?", "Diesen Spielstand löschen?")) + " ";
        text += known ? std::format("{} ({}, {})", row.name, codes(lines_[i].tag), row.stardate) : codes(lines_[i].tag);
        text += ". " + codes(where_they_go());
        const bool older = std::ranges::any_of(found_, [&save](const ReadSave& other) {
            return save.kind == SaveListKind::own && other.kind == SaveListKind::own_second &&
                   other.slot.number == save.slot.number;
        });
        if (older) {
            text +=
                " " + codes(words("The older file of this slot stays.", "Die ältere Datei dieses Platzes bleibt."));
        }
        return ask_before_deleting(
            session_, std::move(text),
            [this, goes = std::vector<SaveToDelete>{{save.slot.file, save.stamp}}] { return delete_now(goes); });
    }

    [[nodiscard]] std::vector<ui::LoadPlace> places() override {
        std::vector<ui::LoadPlace> out;
        places_.clear();
        const auto add = [&](SavePlace place, std::string about) {
            places_.push_back(place);
            out.push_back({place_name(place), std::move(about)});
        };
        add(SavePlace::current, words("The slots, quick saves and automatic saves of your own folder.",
                                      "Die Plätze, schnelle und automatische Spielstände deines eigenen Ordners."));
        add(SavePlace::backups, words("What the program kept for you before it wrote over a game.",
                                      "Was das Programm für dich aufgehoben hat, bevor es ein Spiel überschrieb."));
        if (!session_.original_save_dirs.empty()) {
            add(SavePlace::original, words("The saves of the game your data came from.",
                                           "Die Spielstände des Spiels, aus dem deine Daten stammen."));
        }
        if (!session_.options.load_folder.empty()) {
            add(SavePlace::folder, session_.options.load_folder);
            out.back().title = words("Last Folder", "Letzter Ordner");
        }
        places_.push_back(std::nullopt);
        out.push_back(
            {words("Choose Folder", "Ordner wählen"), words("Look for saved games anywhere on this computer.",
                                                            "Suche Spielstände irgendwo auf diesem Computer.")});
        return out;
    }

    [[nodiscard]] ui::LoadPage take_place(std::size_t place) override {
        going_.reset();
        if (place < places_.size() && !places_[place]) {
            const fs::path last = content::from_utf8(session_.options.load_folder);
            std::error_code ec;
            look_into(last.empty() ? fs::absolute(session_.save_dir, ec) : last, true);
            return ui::LoadPage::folders;
        }
        if (place < places_.size()) {
            place_ = *places_[place];
            chosen_ = content::from_utf8(session_.options.load_folder);
            filter_ = Filter::none;
            read_saves();
        }
        return first_page();
    }

    [[nodiscard]] ui::FolderLines folder() override {
        ui::FolderLines out;
        inside_.clear();
        const auto add = [&](const fs::path& path, ui::FolderLine::Kind kind, std::string name) {
            inside_.push_back(path);
            out.lines.push_back({kind, std::move(name)});
        };
        if (browsed_.empty()) {
            for (const content::ComputerPlace& place : content::computer_places()) {
                add(place.path, ui::FolderLine::Kind::folder, computer_place_name(place));
            }
            out.note = words("Choose a drive or a place.", "Wähle ein Laufwerk oder einen Ort.");
            return out;
        }
        folder_errand_.look([&](const FolderContent& c, bool done) {
            if (done) {
                browsed_ = c.path;
            }
            for (const fs::path& f : c.folders) {
                add(f, ui::FolderLine::Kind::folder, content::to_utf8(f.filename()));
            }
            for (const fs::path& f : c.saves) {
                add(f, ui::FolderLine::Kind::save, content::to_utf8(f.filename()));
            }
            out.note = folder_note(c, done);
            out.can_take = done && (c.trouble == Shelf::Trouble::none || !c.saves.empty());
        });
        out.path = content::to_utf8(browsed_);
        out.has_parent = true;
        return out;
    }

    void enter_folder(std::size_t line) override {
        if (line < inside_.size()) {
            look_into(inside_[line], false);
        }
    }

    void leave_folder() override {
        // ".." is not worked out as long as the folder is read.
        const bool raw = std::ranges::find(browsed_, fs::path{".."}) != browsed_.end();
        const fs::path above = raw ? browsed_ / ".." : browsed_.parent_path();
        look_into(above == browsed_ ? fs::path{} : above, false);
    }

    void take_folder() override {
        place_ = SavePlace::folder;
        chosen_ = browsed_;
        filter_ = Filter::none;
        std::string name = content::to_utf8(browsed_);
        // A name with a line break or a blank at its end would come back from the settings as another one.
        const bool plain = std::ranges::none_of(name, [](char c) { return static_cast<unsigned char>(c) < ' '; }) &&
                           !name.starts_with(' ') && !name.ends_with(' ');
        if (plain && session_.options.load_folder != name) {
            session_.options.load_folder = std::move(name);
            if (session_.remember_options) {
                session_.remember_options(session_.options);
            }
        }
        read_saves();
    }

private:
    // A game with all its saves of this place, the newest first (places in found_).
    struct Playthrough {
        GameIdentity game{};
        std::vector<std::size_t> saves{};
    };
    enum class Filter : std::uint8_t { none, game, others };

    [[nodiscard]] bool german() const { return session_.language == Language::german; }
    [[nodiscard]] std::string words(std::string_view en, std::string_view de) const {
        return std::string{german() ? de : en};
    }

    [[nodiscard]] std::string place_name(SavePlace place) const {
        switch (place) {
            case SavePlace::current:
                return words("Current Saves", "Aktuelle Spielstände");
            case SavePlace::backups:
                return words("Backups", "Sicherungen");
            case SavePlace::original:
                return words("Original Game", "Originalspiel");
            case SavePlace::folder:
                return words("Chosen Folder", "Gewählter Ordner");
        }
        return {};
    }

    [[nodiscard]] std::string computer_place_name(const content::ComputerPlace& place) const {
        using Kind = content::ComputerPlace::Kind;
        const std::string path = content::to_utf8(place.path);
        switch (place.kind) {
            case Kind::own_folder:
                return std::format("{} ({})", words("Your folder", "Dein Ordner"), path);
            case Kind::removable:
                return std::format("{} ({})", path, words("sticks and cards", "Sticks und Karten"));
            case Kind::network:
                return std::format("{} ({})", path, words("network", "Netzwerk"));
            case Kind::disc:
                return std::format("{} ({})", path, words("disc", "CD, DVD"));
            case Kind::drive:
                break;
        }
        return path;
    }

    // ---- deleting ----

    // Only in the player's own folder, and not before all of it is known.
    [[nodiscard]] bool may_change() const { return place_ == SavePlace::current && done_; }

    [[nodiscard]] std::string where_they_go() const {
        return german() ? std::format(
                              "Gelöschtes liegt im Ordner \"{}\" bei deinen Spielständen und lässt sich von dort "
                              "noch laden.",
                              kDeletedFolder)
                        : std::format(
                              "What is deleted goes to the folder \"{}\" beside your saved games and can still "
                              "be loaded from there.",
                              kDeletedFolder);
    }

    // The question about a playthrough: all its saves of this folder, and of its backups those that hold this very
    // game. A file another program holds belongs to it when it was read before; then nothing can go, and the player is
    // told.
    [[nodiscard]] ui::Transition ask_about_game(const Playthrough& game, const std::vector<ReadSave>& kept) {
        std::vector<SaveToDelete> goes;
        std::size_t backups = 0, unknown = 0;
        const auto take = [&](const ReadSave& save, bool backup) {
            const bool held = save.slot.state == SlotState::damaged && save.slot.trouble == SaveTrouble::held;
            const auto before = known_games_.find(save.slot.file);
            if (save.head.game == game.game || (held && before != known_games_.end() && before->second == game.game)) {
                goes.push_back({save.slot.file, save.stamp});
                backups += backup ? 1U : 0U;
            } else if (held && before == known_games_.end()) {
                ++unknown;
            }
        };
        for (const ReadSave& save : found_) {
            take(save, false);
        }
        for (const ReadSave& save : kept) {
            take(save, true);
        }
        if (goes.empty()) {
            return ui::Transition::stay();
        }
        const std::size_t saves = goes.size() - backups;
        std::string text = codes(words("Delete this playthrough?", "Diese Partie löschen?")) + " ";
        text += game_entry(game).title + codes(": " + count_words(saves));
        if (backups == 1) {
            text += codes(words(" and 1 backup", " und 1 Sicherung"));
        } else if (backups > 1) {
            text += codes(std::format(" {} {} {}", words("and", "und"), backups, words("backups", "Sicherungen")));
        }
        text += ". " + codes(where_they_go());
        if (session_.in_game && session_.save && game_of(session_, *session_.save) == game.game) {
            text += " " + codes(words("You are playing it just now: it goes on, and leaving it saves it again.",
                                      "Du spielst sie gerade: Sie geht weiter, und beim Verlassen wird sie wieder "
                                      "gespeichert."));
        }
        if (unknown > 0) {
            text += " " + codes(words("Files that another program has open now stay.",
                                      "Dateien, die ein anderes Programm gerade offen hat, bleiben."));
        }
        return ask_before_deleting(session_, std::move(text),
                                   [this, goes = std::move(goes)] { return delete_now(goes); });
    }

    // After the YES: the list is read anew in any case, for something has changed or stands in the way.
    [[nodiscard]] ui::Transition delete_now(const std::vector<SaveToDelete>& saves) {
        const Deletion deletion = delete_saves(saves);
        if (deletion.result == Deletion::Result::done) {
            for (const SaveToDelete& save : saves) {
                session_.own_files->files.erase(save.file);
            }
        }
        read_saves();
        renewed_ = true;
        return deletion.result == Deletion::Result::done ? ui::Transition::pop()
                                                         : save_notice(session_, codes(not_deleted(deletion)));
    }

    [[nodiscard]] std::string not_deleted(const Deletion& deletion) const {
        using Result = Deletion::Result;
        const std::string name = content::to_utf8(deletion.file.filename());
        std::string why;
        switch (deletion.result) {
            case Result::done:
                return {};
            case Result::changed:
                why = german() ? std::format("{} ist inzwischen anders oder nicht mehr da.", name)
                               : std::format("{} has changed meanwhile or is gone.", name);
                break;
            case Result::held:
                why = german() ? std::format("{} ist gerade in einem anderen Programm geöffnet.", name)
                               : std::format("{} is open in another program just now.", name);
                break;
            case Result::busy:
                why = words("Another OpenMOO2 is working with these saved games just now.",
                            "Ein anderes OpenMOO2 arbeitet gerade mit diesen Spielständen.");
                break;
            case Result::no_folder:
                why = german() ? std::format(
                                     "Der Ordner \"{}\" lässt sich nicht beschreiben. Vielleicht ist der "
                                     "Datenträger voll oder schreibgeschützt.",
                                     kDeletedFolder)
                               : std::format(
                                     "The folder \"{}\" cannot be written to. Perhaps the disk is full or "
                                     "write-protected.",
                                     kDeletedFolder);
                break;
            case Result::torn:
                return german() ? std::format(
                                      "{} ist in einem anderen Programm geöffnet, mitten im Löschen. Ein Teil "
                                      "der Dateien liegt noch im Ordner \"{}\". OpenMOO2 holt sie zurück, sobald "
                                      "du diese Liste wieder öffnest.",
                                      name, kDeletedFolder)
                                : std::format(
                                      "{} is open in another program, in the middle of the deletion. Some files "
                                      "are still in the folder \"{}\". OpenMOO2 brings them back when you open "
                                      "this list again.",
                                      name, kDeletedFolder);
        }
        return why + " " + words("Nothing was deleted.", "Es wurde nichts gelöscht.");
    }

    // ---- the saves ----

    void read_saves() {
        found_.clear();
        lines_.clear();
        games_.clear();
        others_.clear();
        shown_.clear();
        shelf_ = shelf_of(place_);
        settle(shelf_);
        shelf_seen_ = shelf_.steps();
        take_saves();
        pick_lines();
    }

    [[nodiscard]] Errand<Shelf> shelf_of(SavePlace place) const {
        return read_shelf(place,
                          {.own = session_.save_dir,
                           .automatic = session_.auto_save_dir,
                           .original = session_.original_save_dirs,
                           .chosen = chosen_},
                          session_.save_heads);
    }

    // A run by a machine has no hurry and must come out the same every time.
    template <class Result>
    void settle(const Errand<Result>& errand) const {
        if (at_once_) {
            errand.wait();
        } else {
            errand.wait_for(kFirstWait);
        }
    }

    // What was read since the last time.
    void take_saves() {
        shelf_.look([this](const Shelf& s, bool done) {
            for (std::size_t i = found_.size(); i < s.saves.size(); ++i) {
                found_.push_back(s.saves[i]);
            }
            names_ = s.names;
            files_ = s.files;
            left_out_ = s.left_out;
            too_long_ = s.too_long;
            trouble_ = s.trouble;
            done_ = done;
        });
        while (lines_.size() < found_.size()) {
            const std::size_t i = lines_.size();
            lines_.push_back(line_of(found_[i]));
            const GameIdentity& game = found_[i].head.game;
            if (game != GameIdentity{}) {
                known_games_[found_[i].slot.file] = game;
            }
            if (game == GameIdentity{}) {
                others_.push_back(i);
                continue;
            }
            auto known = std::ranges::find(games_, game, &Playthrough::game);
            if (known == games_.end()) {
                known = games_.insert(games_.end(), Playthrough{.game = game});
            }
            known->saves.push_back(i);
        }
    }

    // The saves of the list: those of the chosen game, or all; the one written last first.
    void pick_lines() {
        shown_.clear();
        for (std::size_t i = 0; i < found_.size(); ++i) {
            const GameIdentity& game = found_[i].head.game;
            if (filter_ == Filter::none || (filter_ == Filter::game && (game == chosen_game_ || held_of_chosen(i))) ||
                (filter_ == Filter::others && game == GameIdentity{})) {
                shown_.push_back(i);
            }
        }
    }

    // A save of the chosen playthrough that another program holds now keeps its line there: it is tried again with a
    // click (#2095). Its game is known from before it was held.
    [[nodiscard]] bool held_of_chosen(std::size_t i) const {
        const SaveSlot& slot = found_[i].slot;
        if (slot.state != SlotState::damaged || slot.trouble != SaveTrouble::held) {
            return false;
        }
        const auto known = known_games_.find(slot.file);
        return known != known_games_.end() && known->second == chosen_game_;
    }

    [[nodiscard]] static std::string codes(const std::string& utf8) { return render::utf8_to_font_text(utf8); }

    [[nodiscard]] std::string count_words(std::size_t saves) const {
        return saves == 1 ? words("1 saved game", "1 Spielstand")
                          : std::format("{} {}", saves, words("saved games", "Spielstände"));
    }

    // The words of the player's data for the level of a game, in the codes of its fonts.
    [[nodiscard]] std::string level_word(std::uint8_t difficulty) const {
        constexpr std::array<std::size_t, 5> kWords{545, 280, 190, 318, 328};  // as on the page of a new game
        if (difficulty < kWords.size() && session_.assets) {
            if (const auto strings = session_.assets->e_strings()) {
                if (const auto word = (*strings)->at(kWords.at(difficulty))) {
                    return std::string{*word};
                }
            }
        }
        return {};
    }

    // What a playthrough looks like, as its newest save tells it. Of a game of several people nothing that one of them
    // must not know about another (#572), and never how many empires there are: that may be a secret (#705).
    [[nodiscard]] ui::LoadGame game_entry(const Playthrough& game) const {
        const std::size_t newest = game.saves.front();
        const ReadSave& save = found_[newest];
        const GameHead& head = save.head;
        const ui::SaveRow& row = lines_[newest].row;
        const auto language = static_cast<std::size_t>(session_.language);
        const bool several = of_several(save);
        ui::LoadGame out;
        out.saves = game.saves.size();
        const auto typed = names_.find(game_mark(game.game));
        const bool named = typed != names_.end();
        const std::string stars = std::format("{} {}", head.stars.size(), words("stars", "Sterne"));
        std::string date = row.stardate;
        if (save.slot.campaign) {
            std::string campaign = head.campaign.at(language);
            if (campaign.empty()) {
                campaign = words("Campaign", "Kampagne");
            }
            out.title = codes(campaign);
            // With a name of its own the title of the campaign stands in the line below.
            out.lines = {codes((named ? campaign : words("Campaign", "Kampagne")) + ", " + save.map_words.at(language)),
                         several ? people_words(save) : shown_owner(session_, save.slot)};
        } else if (several) {
            out.title = people_words(save);
            out.lines = {codes(save.slot.game_mode > 1 ? words("Over a network", "Über ein Netzwerk")
                                                       : words("At one computer", "An einem Computer")),
                         codes(stars)};
            if (named) {
                out.lines[0] += codes(", ") + people_words(save);
            }
        } else {
            out.title = save.slot.ruler;
            const std::string met = head.met == 0
                                        ? words("no empire met yet", "noch kein Reich getroffen")
                                        : std::format("{} {}", head.met,
                                                      head.met == 1 ? words("empire met", "Reich getroffen")
                                                                    : words("empires met", "Reiche getroffen"));
            out.lines = {codes(words("Single game", "Einzelspiel") + ", " + stars),
                         shown_people_of(session_, save.slot) + codes(", " + met)};
        }
        if (named) {
            out.title = codes(typed->second);
        }
        if (const std::string level = level_word(head.difficulty); !save.slot.campaign && !level.empty()) {
            date += ", " + level;
        }
        out.lines.push_back(std::move(date));
        out.lines.push_back(row.date + codes(" (" + lines_[newest].tag + ")"));
        std::string last = count_words(game.saves.size());
        if (!several) {
            last =
                std::format("{} {}, {} {}", head.colonies,
                            head.colonies == 1 ? words("colony", "Kolonie") : words("colonies", "Kolonien"),
                            head.systems, head.systems == 1 ? words("system", "System") : words("systems", "Systeme")) +
                ", " + last;
        }
        out.lines.push_back(codes(last));
        for (const GameHead::Star& star : head.stars) {
            out.stars.push_back({.x = star.x, .y = star.y, .colour = star.colour, .own = star.own});
        }
        return out;
    }

    // Everybody at this computer reads the page: it names none of them (#572).
    [[nodiscard]] static bool of_several(const ReadSave& save) {
        return save.head.people > 1 || save.slot.game_mode != 0;
    }
    [[nodiscard]] std::string people_words(const ReadSave& save) const {
        return codes(std::format("{} {}", save.head.people,
                                 save.head.people == 1 ? words("person", "Person") : words("people", "Personen")));
    }

    [[nodiscard]] ui::LoadLine line_of(const ReadSave& save) const {
        ui::LoadLine out;
        SaveSlot slot = save.slot;
        const std::string& map = save.map_words.at(static_cast<std::size_t>(session_.language));
        // The name of a kept file says nothing: whose game it is, or which map of a campaign.
        if (save.kind == SaveListKind::kept && slot.state != SlotState::damaged) {
            slot.name = !map.empty() ? codes(map) : of_several(save) ? people_words(save) : shown_owner(session_, slot);
        } else if (save.head.named_after_one) {
            slot.name = people_words(save);
        }
        out.row = save_row(session_, slot);
        if (several_ && out.row.state == ui::SaveRow::State::network) {
            out.row.state = ui::SaveRow::State::ready;  // it goes on with everybody at this computer
        }
        cut_to_row(session_, out.row.name);
        out.tag = tag_of(save);
        return out;
    }

    [[nodiscard]] std::string tag_of(const ReadSave& save) const {
        const std::string file = content::to_utf8(save.slot.file.filename());
        switch (save.kind) {
            case SaveListKind::own:
            case SaveListKind::original:
                return std::format("{} {}", words("Slot", "Platz"), save.slot.number);
            case SaveListKind::own_second:
                return std::format("{} {}, {}", words("Slot", "Platz"), save.slot.number, words("older", "älter"));
            case SaveListKind::others:
                if (const std::string name = known_name(save.slot.file, german());
                    place_ == SavePlace::current && !name.empty()) {
                    return name;
                }
                return file;
            case SaveListKind::kept:
                return is_kept_game(save.slot.file) ? content::to_utf8(save.slot.file.stem())
                                                    : words("Backup", "Sicherung");
        }
        return file;
    }

    // Whether LOAD could open this one here.
    [[nodiscard]] bool opens(std::size_t i) const {
        return lines_[i].row.state == ui::SaveRow::State::ready && (!several_ || found_[i].slot.game_mode != 0);
    }

    // The slot used last when it is in the list, else the save written last, once all of them are known.
    [[nodiscard]] std::optional<std::size_t> bright_line() const {
        std::optional<std::size_t> newest;  // the first one that opens
        for (std::size_t line = 0; line < shown_.size(); ++line) {
            const std::size_t i = shown_[line];
            if (!opens(i)) {
                continue;
            }
            if (found_[i].kind == SaveListKind::own && found_[i].slot.number == session_.options.last_slot) {
                return line;
            }
            newest = newest.value_or(line);
        }
        return done_ ? newest : std::nullopt;
    }

    [[nodiscard]] std::string saves_note() const {
        // Over lines only a short sentence has room: the folder of one of the two places is too long, not all of them.
        if (trouble_ != Shelf::Trouble::none && files_ > 0) {
            return trouble_ == Shelf::Trouble::too_long
                       ? words("Not all saves are shown: a path is too long.",
                               "Nicht alle Spielstände sind da: Ein Pfad ist zu lang.")
                       : words("Not all saves are shown: a folder cannot be opened.",
                               "Nicht alle Spielstände sind da: Ein Ordner lässt sich nicht öffnen.");
        }
        if (trouble_ != Shelf::Trouble::none) {
            return trouble_note(trouble_);
        }
        if (!done_) {
            return std::format("{} {} / {}", words("Reading the saved games:", "Spielstände werden gelesen:"),
                               found_.size(), files_);
        }
        if (too_long_ == 1) {
            return words("1 save is not shown: its path is too long.",
                         "1 Spielstand fehlt hier: Sein Pfad ist zu lang.");
        }
        if (too_long_ > 1) {
            return german() ? std::format("{} Spielstände fehlen hier: Ihr Pfad ist zu lang.", too_long_)
                            : std::format("{} saves are not shown: their path is too long.", too_long_);
        }
        if (shown_.empty() && games_.empty()) {
            return words("There are no saved games here. FOLDER leads to other places.",
                         "Hier sind keine Spielstände. ORDNER führt zu anderen Orten.");
        }
        if (left_out_ > 0) {
            return german() ? std::format("Die neuesten {} von {} Spielständen dieses Ordners.", found_.size(),
                                          found_.size() + left_out_)
                            : std::format("The newest {} of {} saved games of this folder.", found_.size(),
                                          found_.size() + left_out_);
        }
        if (filter_ == Filter::game && !shown_.empty()) {  // whose saves these are
            const auto game = std::ranges::find(games_, chosen_game_, &Playthrough::game);
            return game == games_.end() ? std::string{} : data_name(session_, game_entry(*game).title);
        }
        return {};
    }

    // ---- folders ----

    void look_into(const fs::path& folder, bool nearest) {
        // Without a point or a stroke at its end, else the folder above it would be itself (#2243); a drive keeps it.
        browsed_ = std::ranges::find(folder, fs::path{".."}) == folder.end() ? folder.lexically_normal() : folder;
        if (!browsed_.has_filename() && browsed_.has_relative_path()) {
            browsed_ = browsed_.parent_path();
        }
        folder_errand_ = browsed_.empty() ? Errand<FolderContent>{} : read_folder(browsed_, nearest);
        settle(folder_errand_);
        folder_seen_ = folder_errand_.steps();
    }

    [[nodiscard]] std::string trouble_note(Shelf::Trouble trouble) const {
        if (trouble == Shelf::Trouble::too_long) {
            return kNamesAreText ? words(
                                       "This folder's path is too long for this Windows. Move the folder higher up, "
                                       "or switch on long paths in Windows.",
                                       "Der Pfad dieses Ordners ist zu lang für dieses Windows. Verschiebe den "
                                       "Ordner weiter nach oben oder schalte in Windows lange Pfade ein.")
                                 : words("The path of this folder is too long for this system.",
                                         "Der Pfad dieses Ordners ist für dieses System zu lang.");
        }
        return trouble == Shelf::Trouble::missing
                   ? words("This folder is not there. If it is on a stick or a network drive, connect it.",
                           "Diesen Ordner gibt es nicht. Liegt er auf einem Stick oder Netzlaufwerk, verbinde es.")
                   : words("This folder cannot be opened.", "Dieser Ordner lässt sich nicht öffnen.");
    }

    [[nodiscard]] std::string folder_note(const FolderContent& c, bool done) const {
        if (!done) {
            return c.seen == 0 ? words("Reading the folder ...", "Der Ordner wird gelesen ...")
                               : std::format("{} {}", words("Reading the folder:", "Der Ordner wird gelesen:"), c.seen);
        }
        if (c.trouble != Shelf::Trouble::none && (!c.folders.empty() || !c.saves.empty())) {
            return words("Not everything is listed: the folder broke off.", "Nicht alles ist da: Der Ordner brach ab.");
        }
        if (c.trouble != Shelf::Trouble::none) {
            return trouble_note(c.trouble);
        }
        std::string out = c.saves.empty() ? words("No saved games here", "Keine Spielstände hier")
                          : c.saves.size() == 1
                              ? words("1 saved game here", "1 Spielstand hier")
                              : std::format("{} {}", c.saves.size(), words("saved games here", "Spielstände hier"));
        return c.left_out ? out + words(", not everything is listed", ", nicht alles ist aufgeführt") : out;
    }

    const Options& options_;
    Session& session_;
    Language spoken_ = session_.language;  // of lines_
    bool several_;
    bool over_menu_;
    bool at_once_;
    SavePlace place_ = SavePlace::current;
    fs::path chosen_{};
    std::vector<std::optional<SavePlace>> places_{};  // of the page with the places; none = choose a folder
    Errand<Shelf> shelf_{};
    std::uint32_t shelf_seen_ = 0;
    std::vector<ReadSave> found_{};      // the newest first
    std::vector<ui::LoadLine> lines_{};  // the same, as they are shown
    std::vector<Playthrough> games_{};
    PlaythroughNames names_{};           // given by the player
    std::vector<std::size_t> others_{};  // no game: damaged, held, of another version
    Filter filter_ = Filter::none;       // which of them the list shows
    GameIdentity chosen_game_{};
    std::vector<std::size_t> shown_{};     // the lines of the list, places in found_
    std::optional<GameIdentity> going_{};  // the playthrough whose question waits for its backups
    Errand<Shelf> backups_{};
    std::map<fs::path, GameIdentity> known_games_{};  // of every file that was a game once while the page is open
    std::size_t files_ = 0, left_out_ = 0, too_long_ = 0;
    Shelf::Trouble trouble_ = Shelf::Trouble::none;
    bool done_ = false;
    bool renewed_ = false;  // the saves were read anew while a box stood over the page
    fs::path browsed_{};    // the folder that is looked at; empty = the computer
    Errand<FolderContent> folder_errand_{};
    std::uint32_t folder_seen_ = 0;
    std::vector<fs::path> inside_{};  // what the lines of the folder's page stand for
};

}  // namespace

std::unique_ptr<ui::LoadHost> make_load_host(const Options& options, Session& session, bool several, bool over_menu) {
    if (!session.save_heads) {
        session.save_heads = std::make_shared<SaveHeads>(names_shown(session));
    }
    return std::make_unique<ShelfHost>(options, session, several, over_menu);
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_load_page(const Options& options, Session& session,
                                                                  bool several, bool over_menu) {
    if (!session.assets) {
        return Unexpected<std::string>{"load page: the data is not open"};
    }
    auto art = ui::load_load_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{std::make_unique<ui::LoadScreen>(
        std::move(*art), make_load_host(options, session, several, over_menu), session.language)};
}

}  // namespace openmoo2::app
