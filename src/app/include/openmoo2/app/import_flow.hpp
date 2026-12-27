// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The logic behind the import screen of the first start (issue #292, ADR 0010): finds installed copies of the game
// with the importer's own detection, checks what the player adds (a folder, a disc image, a drive), runs the import and
// keeps what a screen shows. Everything slow (hashing, extracting a disc image, copying) runs on one worker thread; the
// screen asks for a snapshot once per frame. The player's copy is only read.
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "openmoo2/content/edition.hpp"
#include "openmoo2/content/first_start.hpp"
#include "openmoo2/content/importer.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/comfort_settings.hpp"

namespace openmoo2::app {

// The page the flow is on.
enum class FlowPhase : std::uint8_t {
    choose,     // the list of sources; the player adds, removes, selects and starts the import
    importing,  // copying and verifying
    done,       // the data folder holds the game
    failed,     // the import stopped with an error
};

// Short messages of the flow that the texts module turns into words.
enum class FlowNotice : std::uint8_t {
    none,
    no_drive,           // the drive button found no disc with game files
    already_listed,     // the source is in the list already
    dialog_failed,      // the system has no file dialog to show
    nothing_to_import,  // the import button without a usable source
    cancelled,          // the import was stopped by the player
    check_stopped,      // the check of a copy was stopped by the player
};

// What a damaged copy can be repaired with (issue #292): the other copies in the list that have a good file for every
// damaged one.
struct EntryRepair {
    bool complete = false;            // every damaged file has a good copy elsewhere in the list
    std::vector<std::string> from{};  // labels of the entries that supply them
};

// The official 1.31 patches for a copy that is older than 1.31 (issue #584), by the language of their texts.
struct EntryUpgrade {
    std::vector<std::string> given{};  // in the list: the import lays them over this copy
    std::vector<std::string> open{};   // would help too, but not in the list yet
};

// The languages of an imported game (#1565).
struct ImportedLanguages {
    std::vector<DataLanguage> there{};               // the player can choose among them
    DataLanguage starts_in = DataLanguage::english;  // without a choice of the player's
    bool known = true;  // false: nobody can tell what the original of this copy starts in, so the player is asked
    // The language chosen before, when the copy has only a part of its files: the choice cannot stay.
    std::optional<DataLanguage> in_part{};
    bool polish = false;  // a computer in Polish and a copy with a Polish file, which holds English sentences
};

// What the flow is given; the functions are hooks for tests.
struct FlowConfig {
    std::filesystem::path data_dir{};     // where the import goes
    std::filesystem::path scratch_dir{};  // disc images are extracted here (empty = the importer's default)
    Language language = Language::english;
    DataLanguage data_language = DataLanguage::automatic;  // chosen before for the texts of the game
    const content::EditionTable* table = nullptr;          // null = the table of the program
    // The copies the program finds by itself; null = the importer's own detection of GOG, Steam, Heroic, Lutris, Wine
    // prefixes and the discs in drives. Tests give their own list.
    std::function<std::vector<content::Candidate>()> finder{};
    // The discs in drives for the drive button; null = content::discover_drives().
    std::function<std::vector<content::Candidate>()> drives{};
    // Tests: called with the name of every file a check or the import starts on, before the stop button is looked at
    // (a test can hold the worker here and press stop).
    std::function<void(std::string_view)> on_file_hook{};
    // Tests: pretend the drive of the data folder has this much free space (a full disk without a full disk).
    std::optional<std::uint64_t> simulated_free_bytes{};
};

// A copy of the flow's state for the screen to draw.
struct FlowSnapshot {
    FlowPhase phase = FlowPhase::choose;
    bool searching = true;  // the program looks for copies: the first search, or in the drives
    std::vector<content::SourceCheck> entries{};
    std::size_t selected = 0;                       // index into entries (the main source of the import)
    std::string busy{};                             // what the worker checks right now (empty = idle)
    std::string stage{};                            // importing or checking: "extract", "hash" or "copy"
    std::size_t done = 0;                           // files done in this stage ...
    std::size_t total = 0;                          // ... of this many
    std::string file{};                             // the file the worker is on ("" = none yet)
    std::vector<EntryRepair> repair{};              // per entry (a snapshot fills it)
    std::vector<EntryUpgrade> upgrade{};            // per entry (a snapshot fills it)
    bool earlier_whole = false;                     // stopped or failed: the game imported earlier is still complete
    std::optional<content::ImportResult> result{};  // phase done
    ImportedLanguages languages{};                  // phase done
    std::string classic_warning{};     // phase done: the one-time text about 1.30 English texts, else empty
    std::string error_code{};          // phase failed
    std::string error{};               // phase failed: the importer's message (names the file and the reason)
    content::Message error_message{};  // the same with key and values (the screen's language)
    FlowNotice notice = FlowNotice::none;

    // The entry can be imported: a known edition, and every damaged file (if any) has a good copy in the list.
    [[nodiscard]] bool ready(std::size_t index) const {
        if (index >= entries.size()) {
            return false;
        }
        // The game imported earlier is there already: only a patch gives it something new.
        if (entries[index].source.kind == content::SourceKind::imported) {
            return entries[index].importable() && index < upgrade.size() && !upgrade[index].given.empty();
        }
        return entries[index].importable() ||
               (entries[index].damaged() && index < repair.size() && repair[index].complete);
    }
};

// Finds copies of the game, checks and imports them on a worker thread.
class ImportFlow {
public:
    explicit ImportFlow(FlowConfig config);
    ImportFlow(const ImportFlow&) = delete;
    ImportFlow& operator=(const ImportFlow&) = delete;
    ~ImportFlow();  // stops a running import (the files copied so far stay, the next import continues)

    // Looks for installed copies and discs by itself (once; later calls add what is not in the list yet). First in the
    // list is the game imported earlier, when a patch could still bring it to 1.31.
    void search();
    // Checks a folder, a disc image or an official patch archive and adds it to the list. One that stands there already
    // takes the place of the old entry when something about it is new.
    void add_source(const std::filesystem::path& path);
    // Adds the discs in drives that hold game files (notice no_drive if there is none).
    void add_drives();
    // Shows a notice that comes from outside the flow (a file dialog that did not open).
    void tell(FlowNotice notice);
    void remove(std::size_t index);
    void select(std::size_t index);
    // Imports the selected source; the others in the list that can be imported supply the English 1.31 texts.
    void start_import();
    // Stops a running import at the next file (the phase goes back to choose), or the check that runs now, and drops
    // what is queued behind it.
    void cancel();
    // After `failed`: back to the list.
    void back_to_list();

    [[nodiscard]] FlowSnapshot snapshot() const;
    // True when the selected entry can be imported and nothing runs.
    [[nodiscard]] bool can_import() const;
    // Waits until the worker has nothing left to do (tests).
    void wait_idle() const;
    // Replaces what the screen sees (tests and pictures of states that pass too fast to catch, e.g. importing).
    void set_state_for_test(FlowSnapshot state);

private:
    // Work runs on the worker thread, one task after the other.
    void post(std::function<void()> task);
    void worker_loop();
    void add_checked(content::SourceCheck check);
    // After a patch was added: selects a copy it is for, when the selected one has no use for it.
    void select_for_patch(const content::SourceCheck& patch);
    [[nodiscard]] bool earlier_import_whole() const;
    void run_import();
    // The options of a check: the scratch folder, the progress shown on the screen, and the stop button.
    // It ends when stops_ is no longer `stops`.
    [[nodiscard]] content::PrepareOptions check_options(unsigned stops);
    void check_all(const std::vector<content::Candidate>& places, unsigned stops);
    [[nodiscard]] bool stopped(unsigned stops) const;
    [[nodiscard]] bool ready_locked(std::size_t index) const;

    FlowConfig config_;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_;
    mutable std::condition_variable idle_;
    std::deque<std::function<void()>> tasks_{};
    bool stop_ = false;
    bool running_ = false;  // a task is being executed
    std::atomic<bool> cancel_{false};
    std::atomic<unsigned> stops_{0};  // counts the calls of cancel()
    FlowSnapshot state_{};
    std::thread worker_;
};

}  // namespace openmoo2::app
