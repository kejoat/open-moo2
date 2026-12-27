// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's page LOAD (#1800, docs/design/load-page.md): connects ui::LoadScreen with the saves of save_shelf.hpp.
// Everything here only reads; a chosen save goes the way of every load (load_chosen).
#include "openmoo2/app/load_page.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <string_view>
#include <utility>
#include <vector>

#include "load_saved.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/content/computer_places.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "shown_names.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

// So long a page may wait before it opens: nobody sees it, and a small folder is there at once.
constexpr std::chrono::milliseconds kFirstWait{120};

// The word for a file the program has written by itself, "" for every other name.
std::string known_name(const fs::path& file, bool german) {
    const std::string stem = content::to_upper_ascii(content::to_utf8(file.stem()));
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
        const bool more = now != shelf_seen_ || folder_now != folder_seen_;
        shelf_seen_ = now;
        folder_seen_ = folder_now;
        return more;
    }

    [[nodiscard]] ui::LoadLines saves() override {
        take_saves();
        ui::LoadLines out;
        out.title = place_name(place_);
        out.lines = lines_;
        if (const auto bright = bright_line()) {
            out.lines[*bright].bright = true;
        }
        out.note = saves_note();
        return out;
    }

    [[nodiscard]] ui::Transition load(std::size_t line) override {
        if (line >= found_.size()) {
            return ui::Transition::stay();
        }
        const SaveSlot slot = found_[line].slot;
        ui::Transition next = load_chosen(options_, session_, slot, found_[line].kind == SaveListKind::own, several_);
        if (next.kind == ui::Transition::Kind::push) {
            read_saves();  // the running game may have been saved before
        }
        return over_menu_ ? into_game(std::move(next)) : std::move(next);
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
        if (place < places_.size() && !places_[place]) {
            const fs::path last = content::from_utf8(session_.options.load_folder);
            std::error_code ec;
            look_into(last.empty() ? fs::absolute(session_.save_dir, ec) : last, true);
            return ui::LoadPage::folders;
        }
        if (place < places_.size()) {
            place_ = *places_[place];
            chosen_ = content::from_utf8(session_.options.load_folder);
            read_saves();
        }
        return ui::LoadPage::saves;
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
            out.can_take = done && c.trouble == Shelf::Trouble::none;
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
        const fs::path above = browsed_.parent_path();
        look_into(above == browsed_ ? fs::path{} : above, false);
    }

    void take_folder() override {
        place_ = SavePlace::folder;
        chosen_ = browsed_;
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

    // ---- the saves ----

    void read_saves() {
        found_.clear();
        lines_.clear();
        shelf_ = read_shelf(place_,
                            {.own = session_.save_dir,
                             .automatic = session_.auto_save_dir,
                             .original = session_.original_save_dirs,
                             .chosen = chosen_},
                            session_.save_heads);
        settle(shelf_);
        shelf_seen_ = shelf_.steps();
        take_saves();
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
            files_ = s.files;
            left_out_ = s.left_out;
            trouble_ = s.trouble;
            done_ = done;
        });
        while (lines_.size() < found_.size()) {
            lines_.push_back(line_of(found_[lines_.size()]));
        }
    }

    [[nodiscard]] ui::LoadLine line_of(const ReadSave& save) const {
        ui::LoadLine out;
        SaveSlot slot = save.slot;
        const std::string& map = save.map_words.at(static_cast<std::size_t>(session_.language));
        // The name of a kept file says nothing: whose game it is, or which map of a campaign.
        if (save.kind == SaveListKind::kept && slot.state != SlotState::damaged) {
            slot.name = map.empty() ? shown_text(session_, slot.owner, false) : render::utf8_to_font_text(map);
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
    [[nodiscard]] bool opens(std::size_t line) const {
        return lines_[line].row.state == ui::SaveRow::State::ready && (!several_ || found_[line].slot.game_mode != 0);
    }

    // The slot used last, else the save written last. While the list is read only the first one can be told.
    [[nodiscard]] std::optional<std::size_t> bright_line() const {
        std::optional<std::size_t> newest;
        const auto newer = [this](std::size_t a, std::size_t b) {
            const auto key = [this](std::size_t i) {
                const SaveTime t = found_[i].slot.time.value_or(SaveTime{});
                return std::array{t.year, t.month, t.day, t.hour, t.minute};
            };
            return key(a) > key(b);
        };
        for (std::size_t i = 0; i < found_.size(); ++i) {
            if (!opens(i)) {
                continue;
            }
            if (found_[i].kind == SaveListKind::own && found_[i].slot.number == session_.options.last_slot) {
                return i;
            }
            if (!newest || newer(i, *newest)) {
                newest = i;
            }
        }
        return done_ ? newest : std::nullopt;
    }

    [[nodiscard]] std::string saves_note() const {
        if (trouble_ != Shelf::Trouble::none) {
            return trouble_note(trouble_);
        }
        if (!done_) {
            return std::format("{} {} / {}", words("Reading the saved games:", "Spielstände werden gelesen:"),
                               found_.size(), files_);
        }
        if (found_.empty()) {
            return words("There are no saved games here. FOLDER leads to other places.",
                         "Hier sind keine Spielstände. ORDNER führt zu anderen Orten.");
        }
        if (left_out_ > 0) {
            return german() ? std::format("Die neuesten {} von {} Spielständen dieses Ordners.", found_.size(),
                                          found_.size() + left_out_)
                            : std::format("The newest {} of {} saved games of this folder.", found_.size(),
                                          found_.size() + left_out_);
        }
        return place_ == SavePlace::folder ? content::to_utf8(chosen_) : std::string{};
    }

    // ---- folders ----

    void look_into(const fs::path& folder, bool nearest) {
        browsed_ = folder;
        folder_errand_ = folder.empty() ? Errand<FolderContent>{} : read_folder(folder, nearest);
        settle(folder_errand_);
        folder_seen_ = folder_errand_.steps();
    }

    [[nodiscard]] std::string trouble_note(Shelf::Trouble trouble) const {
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
    bool several_;
    bool over_menu_;
    bool at_once_;
    SavePlace place_ = SavePlace::current;
    fs::path chosen_{};
    std::vector<std::optional<SavePlace>> places_{};  // of the page with the places; none = choose a folder
    Errand<Shelf> shelf_{};
    std::uint32_t shelf_seen_ = 0;
    std::vector<ReadSave> found_{};
    std::vector<ui::LoadLine> lines_{};  // the same, as they are shown
    std::size_t files_ = 0, left_out_ = 0;
    Shelf::Trouble trouble_ = Shelf::Trouble::none;
    bool done_ = false;
    fs::path browsed_{};  // the folder that is looked at; empty = the computer
    Errand<FolderContent> folder_errand_{};
    std::uint32_t folder_seen_ = 0;
    std::vector<fs::path> inside_{};  // what the lines of the folder's page stand for
};

}  // namespace

std::unique_ptr<ui::LoadHost> make_load_host(const Options& options, Session& session, bool several, bool over_menu) {
    if (!session.save_heads) {
        session.save_heads = std::make_shared<SaveHeads>();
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
