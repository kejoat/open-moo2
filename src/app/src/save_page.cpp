// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's window SAVE (save_page.hpp), and the boxes about deleting saves that it shares with the page LOAD.
#include "openmoo2/app/save_page.hpp"

#include <algorithm>
#include <format>
#include <utility>
#include <vector>

#include "load_saved.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/app/save_shelf.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/delete_box.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

std::string words(const Session& session, std::string_view en, std::string_view de) {
    return std::string{session.language == Language::german ? de : en};
}

std::string codes(const std::string& utf8) {
    return render::utf8_to_font_text(utf8);
}

class SlotHost final : public ui::SaveHost {
public:
    SlotHost(Session& session, std::shared_ptr<const ui::LoadArt> art, std::function<void()> written)
        : session_(session), art_(std::move(art)), written_(std::move(written)) {
        read();
    }

    [[nodiscard]] std::vector<ui::LoadLine> slots() override {
        std::vector<ui::LoadLine> out;
        for (const ReadSave& save : slots_) {
            ui::LoadLine& line = out.emplace_back();
            SaveSlot slot = save.slot;
            if (save.head.named_after_one) {  // nobody at this computer reads here whose it is (#572)
                slot.name = people_text(session_, save);
            } else if (slot.state == SlotState::ready || slot.state == SlotState::network) {
                line.name = save_row(session_, slot).name;
            }
            line.row = save_row(session_, slot);
            cut_to_row(session_, line.row.name);
            line.tag = std::format("{} {}", words(session_, "Slot", "Platz"), slot.number);
            line.bright = slot.number == session_.options.last_slot;
            line.can_go = slot.state != SlotState::empty;
        }
        return out;
    }

    [[nodiscard]] bool changed() override {
        const bool other_words = std::exchange(spoken_, session_.language) != session_.language;
        return std::exchange(renewed_, false) || other_words;
    }

    [[nodiscard]] ui::Transition save(std::size_t slot, const std::string& name) override {
        const int number = static_cast<int>(slot) + 1;
        const std::string err = save_to_slot(session_, number, name);
        read();
        if (err.empty()) {
            written_();
            return ui::Transition::pop();
        }
        return save_failed(session_, number, name, err, [this] {
            later_ = true;
            return ui::Transition::pop();
        });
    }

    [[nodiscard]] bool saved() override {
        if (!std::exchange(later_, false)) {
            return false;
        }
        written_();
        return true;
    }

    [[nodiscard]] ui::Transition delete_slot(std::size_t slot) override {
        if (slot >= slots_.size() || slots_[slot].slot.state == SlotState::empty) {
            return ui::Transition::stay();
        }
        const fs::path file = slots_[slot].slot.file;
        const int number = slots_[slot].slot.number;
        return ask_about_save(session_, art_, slots()[slot], number, has_another(number),
                              [this, goes = SaveToDelete{file, slots_[slot].stamp}] {
                                  const Deletion deletion = delete_saves(session_.save_dir, std::vector{goes});
                                  read();
                                  renewed_ = true;
                                  if (deletion.result != Deletion::Result::done) {
                                      return save_notice(session_, codes(not_deleted_text(session_, deletion)));
                                  }
                                  session_.own_files->files.erase(goes.file);
                                  return ui::Transition::pop();
                              });
    }

private:
    void read() {
        undo_half_deletions(session_.save_dir);
        slots_.clear();
        for (const SaveSlot& slot : slots_for_saving(session_)) {
            ReadSave& save = slots_.emplace_back();
            if (slot.state != SlotState::empty) {
                save = session_.save_heads->read(slot.file);  // also whether it is called after one of several people
            }
            save.slot.number = slot.number;
        }
    }

    // Whether the slot has a file in the other format, too.
    [[nodiscard]] bool has_another(int number) const {
        if (number <= kSaveSlots) {
            return !slot_files(session_.save_dir, false)[static_cast<std::size_t>(number) - 1].second.empty();
        }
        const auto more = more_slot_files(session_.save_dir);
        const auto at = std::ranges::find(more, number, &SlotFiles::number);
        return at != more.end() && !at->second.empty();
    }

    Session& session_;
    std::shared_ptr<const ui::LoadArt> art_;
    std::function<void()> written_;
    Language spoken_ = session_.language;
    std::vector<ReadSave> slots_{};
    bool renewed_ = false;  // read anew while a box stood over the window
    bool later_ = false;    // such a box has written the game after all
};

}  // namespace

std::unique_ptr<ui::SaveHost> make_save_host(Session& session, std::function<void()> written,
                                             std::shared_ptr<const ui::LoadArt> art) {
    if (!session.save_heads) {
        session.save_heads = std::make_shared<SaveHeads>(names_shown(session));
    }
    return std::make_unique<SlotHost>(session, std::move(art), std::move(written));
}

Expected<std::unique_ptr<ui::Screen>, std::string> open_save_page(Session& session, std::function<void()> written) {
    if (!session.assets) {
        return Unexpected<std::string>{"save window: the data is not open"};
    }
    auto art = ui::load_load_art(*session.assets);
    if (!art) {
        return Unexpected<std::string>{art.error()};
    }
    return std::unique_ptr<ui::Screen>{
        std::make_unique<ui::SaveScreen>(*art, make_save_host(session, std::move(written), *art), session.language)};
}

// ---- boxes about deleting -----------------------------------------------------------------------------------------

std::string people_text(const Session& session, const ReadSave& save) {
    return codes(
        std::format("{} {}", save.head.people,
                    save.head.people == 1 ? words(session, "person", "Person") : words(session, "people", "Personen")));
}

std::string where_deleted_text(const Session& session, std::size_t files) {
    if (session.language == Language::german) {
        return files == 1
                   ? std::format("Er kommt in den Ordner \"{}\". LADEN kann ihn von dort öffnen.", kDeletedFolder)
                   : std::format("Alles kommt in den Ordner \"{}\". LADEN kann es von dort öffnen.", kDeletedFolder);
    }
    return files == 1
               ? std::format("It goes to the folder \"{}\". LOAD can open it from there.", kDeletedFolder)
               : std::format("All of it goes to the folder \"{}\". LOAD can open it from there.", kDeletedFolder);
}

std::string not_deleted_text(const Session& session, const Deletion& deletion) {
    using Result = Deletion::Result;
    const bool de = session.language == Language::german;
    const std::string name = content::to_utf8(deletion.file.filename());
    std::string why;
    switch (deletion.result) {
        case Result::done:
        case Result::stopped:
            return {};
        case Result::changed:
            why = de ? std::format("{} ist inzwischen anders oder nicht mehr da.", name)
                     : std::format("{} has changed meanwhile or is gone.", name);
            break;
        case Result::held:
            why = de ? std::format("{} ist gerade in einem anderen Programm geöffnet.", name)
                     : std::format("{} is open in another program just now.", name);
            break;
        case Result::busy:
            why = de ? "Ein anderes OpenMOO2 arbeitet gerade mit diesen Spielständen."
                     : "Another OpenMOO2 is working with these saved games just now.";
            break;
        case Result::no_folder:
            why = de ? std::format(
                           "Der Ordner \"{}\" lässt sich nicht beschreiben. Vielleicht ist der Datenträger voll "
                           "oder schreibgeschützt.",
                           kDeletedFolder)
                     : std::format(
                           "The folder \"{}\" cannot be written to. Perhaps the disk is full or "
                           "write-protected.",
                           kDeletedFolder);
            break;
        case Result::torn:
            return de ? std::format(
                            "{} ist in einem anderen Programm geöffnet, mitten im Löschen. Ein Teil der Dateien "
                            "liegt noch im Ordner \"{}\". OpenMOO2 holt sie zurück, sobald du diese Liste wieder "
                            "öffnest.",
                            name, kDeletedFolder)
                      : std::format(
                            "{} is open in another program, in the middle of the deletion. Some files are still "
                            "in the folder \"{}\". OpenMOO2 brings them back when you open this list again.",
                            name, kDeletedFolder);
    }
    return why + (de ? " Es wurde nichts gelöscht." : " Nothing was deleted.");
}

ui::Transition ask_about_save(Session& session, const std::shared_ptr<const ui::LoadArt>& art, const ui::LoadLine& line,
                              int slot, bool another, std::function<ui::Transition()> yes) {
    const bool known = line.row.state != ui::SaveRow::State::damaged;
    ui::DeleteQuestion asked;
    if (slot > 0) {
        asked.question = session.language == Language::german ? std::format("Spielstand auf Platz {} löschen?", slot)
                                                              : std::format("Delete the save in slot {}?", slot);
    } else {
        asked.question = words(session, "Delete this save?", "Diesen Spielstand löschen?");
    }
    // A file that is no save has no name: then the question says which file it is.
    asked.name = known ? line.row.name : codes(line.tag);
    asked.lines = {known ? line.row.stardate + "   " + line.row.date : line.row.date};
    if (slot == 0 && known) {
        asked.lines.push_back(codes(line.tag));
    }
    asked.note = where_deleted_text(session, 1);
    if (another) {
        asked.note +=
            " " + words(session, "The other file of this slot stays.", "Die andere Datei dieses Platzes bleibt.");
    }
    return ui::Transition::push(
        std::make_unique<ui::DeleteBoxScreen>(art, std::move(asked), std::move(yes), session.language));
}

}  // namespace openmoo2::app
