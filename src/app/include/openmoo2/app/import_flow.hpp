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
    nothing_to_import,  // the import button without a usable source
    cancelled,          // the import was stopped by the player
};

struct FlowConfig {
    std::filesystem::path data_dir{};     // where the import goes
    std::filesystem::path scratch_dir{};  // disc images are extracted here (empty = the importer's default)
    Language language = Language::english;
    const content::EditionTable* table = nullptr;  // null = the table of the program
    // The copies the program finds by itself; null = the importer's own detection of GOG, Steam, Heroic, Lutris, Wine
    // prefixes and the discs in drives. Tests give their own list.
    std::function<std::vector<content::Candidate>()> finder{};
    // The discs in drives for the drive button; null = content::discover_drives().
    std::function<std::vector<content::Candidate>()> drives{};
};

struct FlowSnapshot {
    FlowPhase phase = FlowPhase::choose;
    bool searching = true;  // the first search for installed copies has not ended yet
    std::vector<content::SourceCheck> entries{};
    std::size_t selected = 0;                       // index into entries (the main source of the import)
    std::string busy{};                             // what the worker checks right now (empty = idle)
    std::string stage{};                            // importing: "extract", "hash" or "copy"
    std::size_t done = 0;                           // importing: files done in this stage ...
    std::size_t total = 0;                          // ... of this many
    std::optional<content::ImportResult> result{};  // phase done
    std::string classic_warning{};  // phase done: the one-time text about 1.30 English texts, else empty
    std::string error_code{};       // phase failed
    std::string error{};            // phase failed: the importer's message (names the file and the reason)
    FlowNotice notice = FlowNotice::none;
};

class ImportFlow {
public:
    explicit ImportFlow(FlowConfig config);
    ImportFlow(const ImportFlow&) = delete;
    ImportFlow& operator=(const ImportFlow&) = delete;
    ~ImportFlow();  // stops a running import (the files copied so far stay, the next import continues)

    // Looks for installed copies and discs by itself (once; later calls add what is not in the list yet).
    void search();
    // Checks a folder, a disc image or an official patch archive and adds it to the list.
    void add_source(const std::filesystem::path& path);
    // Adds the discs in drives that hold game files (notice no_drive if there is none).
    void add_drives();
    void remove(std::size_t index);
    void select(std::size_t index);
    // Imports the selected source; the others in the list that can be imported supply the English 1.31 texts.
    void start_import();
    // Stops a running import at the next file; the phase goes back to choose.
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
    void post(std::function<void()> task);
    void worker_loop();
    void add_checked(content::SourceCheck check);
    void run_import();

    FlowConfig config_;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_;
    mutable std::condition_variable idle_;
    std::deque<std::function<void()>> tasks_{};
    bool stop_ = false;
    bool running_ = false;  // a task is being executed
    std::atomic<bool> cancel_{false};
    FlowSnapshot state_{};
    std::thread worker_;
};

}  // namespace openmoo2::app
