// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The import screen's model (import_flow.hpp): a worker thread finds, checks and imports the player's copies.
#include "openmoo2/app/import_flow.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/data_language.hpp"
#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;

namespace {

// Installed copies and discs of this computer.
std::vector<content::Candidate> default_finder() {
    std::vector<content::Candidate> found;
    try {
        found = content::discover_sources(content::system_locations());
    } catch (const std::exception& e) {
        OPENMOO2_LOG_WARN("app", "search for installed copies failed: {}", e.what());
    }
    for (content::Candidate& drive : content::discover_drives()) {
        found.push_back(std::move(drive));
    }
    return found;
}

// Whether two paths name the same place.
bool same_place(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::equivalent(a, b, ec) && !ec) {
        return true;
    }
    return a.lexically_normal() == b.lexically_normal();
}

// Whether two checks of one place found the same: the files, their damage, the reason it cannot be read.
bool same_outcome(const content::SourceCheck& a, const content::SourceCheck& b) {
    return a.readable == b.readable && a.error == b.error &&
           std::ranges::equal(
               a.detection.files, b.detection.files, [](const content::SourceFile& x, const content::SourceFile& y) {
                   return x.name == y.name && x.size == y.size && x.sha256 == y.sha256 && x.damage == y.damage;
               });
}

// Which other entries of the list have a good file for every damaged file of entry `index`.
EntryRepair repair_for(const std::vector<content::SourceCheck>& entries, std::size_t index) {
    EntryRepair out;
    const content::SourceCheck& check = entries[index];
    if (!check.damaged()) {
        return out;
    }
    out.complete = true;
    for (const content::DamagedFile& bad : check.detection.damaged) {
        bool found = false;
        for (std::size_t j = 0; j < entries.size(); ++j) {
            if (j == index || !entries[j].readable) {
                continue;
            }
            for (const content::SourceFile& f : entries[j].detection.files) {
                if (f.name == bad.name && f.damage.empty() && f.known) {
                    found = true;
                    if (std::ranges::find(out.from, entries[j].label) == out.from.end()) {
                        out.from.push_back(entries[j].label);
                    }
                    break;
                }
            }
        }
        out.complete = out.complete && found;
    }
    return out;
}

// Which official patches the list has for entry `index`, and which would still help.
EntryUpgrade upgrade_for(const std::vector<content::SourceCheck>& entries, std::size_t index) {
    EntryUpgrade out;
    for (const std::string& language : entries[index].wanted_patches) {
        const bool given =
            std::ranges::any_of(entries, [&](const content::SourceCheck& c) { return c.has_patch(language); });
        (given ? out.given : out.open).push_back(language);
    }
    return out;
}

// Which languages the imported game has, and whether it is known in which one the original starts.
ImportedLanguages languages_of(const content::DataFiles& files, const content::EditionTable& table,
                               const content::Detection& detection) {
    ImportedLanguages out;
    out.there = files.languages();
    out.starts_in = files.language();
    out.known = out.there.size() < 2 || (files.language_reason() == content::LanguageReason::original &&
                                         content::original_language_known(table, detection));
    out.polish =
        out.there.size() > 1 && content::computer_language() == "pl" &&
        content::has_polish_file([&files](std::string_view name) { return files.file_path(name).has_value(); });
    OPENMOO2_LOG_DEBUG("app", "import: {} languages, the game starts in '{}', known {}", out.there.size(),
                       data_language_word(out.starts_in).code, out.known);
    return out;
}

// What kind of source a path the player chose is.
content::Candidate given_candidate(const fs::path& p) {
    const content::SourceKind kind = content::is_disc_image_path(p)      ? content::SourceKind::disc_image
                                     : content::is_patch_archive_path(p) ? content::SourceKind::patch_archive
                                                                         : content::SourceKind::folder;
    return {kind, p, "chosen by the player"};
}

}  // namespace

// Starts the worker thread; the destructor cancels and joins it.
ImportFlow::ImportFlow(FlowConfig config) : config_(std::move(config)) {
    if (config_.table == nullptr) {
        config_.table = &content::builtin_edition_table();
    }
    if (!config_.finder) {
        config_.finder = default_finder;
    }
    if (!config_.drives) {
        config_.drives = [] { return content::discover_drives(); };
    }
    state_.searching = false;
    worker_ = std::thread([this] { worker_loop(); });
}

ImportFlow::~ImportFlow() {
    cancel_ = true;
    ++stops_;  // a task that begins just now takes cancel_ back
    {
        const std::scoped_lock lock(mutex_);
        stop_ = true;
        tasks_.clear();
    }
    wake_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

// Hands a task to the worker.
void ImportFlow::post(std::function<void()> task) {
    {
        const std::scoped_lock lock(mutex_);
        tasks_.push_back(std::move(task));
    }
    wake_.notify_all();
}

void ImportFlow::worker_loop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
            if (stop_) {
                return;
            }
            task = std::move(tasks_.front());
            tasks_.pop_front();
            running_ = true;
        }
        try {
            task();
        } catch (const std::exception& e) {
            OPENMOO2_LOG_ERROR("app", "import screen task failed: {}", e.what());
        }
        {
            const std::scoped_lock lock(mutex_);
            running_ = false;
            if (tasks_.empty()) {
                state_.searching = false;  // also when the task has failed
            }
            state_.busy.clear();
            if (state_.phase == FlowPhase::choose) {
                state_.stage.clear();
                state_.file.clear();
                state_.done = 0;
                state_.total = 0;
            }
        }
        idle_.notify_all();
    }
}

// For tests and the headless import: until the queue is empty.
void ImportFlow::wait_idle() const {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return (tasks_.empty() && !running_) || stop_; });
}

// Whether somebody has stopped the check that began when stops_ was `stops`. An import that was ordered since takes
// cancel_ back, but not this.
bool ImportFlow::stopped(unsigned stops) const {
    return cancel_ || stops != stops_;
}

// Checks the places one after the other and lists what they hold, until somebody stops it.
void ImportFlow::check_all(const std::vector<content::Candidate>& places, unsigned stops) {
    for (const content::Candidate& c : places) {
        if (stopped(stops)) {
            OPENMOO2_LOG_DEBUG("app", "import: the check of {} places was stopped", places.size());
            return;
        }
        {
            const std::scoped_lock lock(mutex_);
            state_.busy = content::to_utf8(c.root);
        }
        add_checked(content::check_source(c, *config_.table, check_options(stops)));
    }
}

// Progress and cancel callbacks of a check or an import; cancel works by an exception.
content::PrepareOptions ImportFlow::check_options(unsigned stops) {
    content::PrepareOptions po;
    po.scratch_dir = config_.scratch_dir;
    po.progress = [this, stops](std::string_view stage, std::size_t done, std::size_t total) {
        if (stopped(stops)) {
            throw content::ImportError("cancelled", "the check was stopped", "cancelled");
        }
        const std::scoped_lock lock(mutex_);
        state_.stage = std::string{stage};
        state_.done = done;
        state_.total = total;
    };
    po.on_file = [this, stops](std::string_view name) {
        if (config_.on_file_hook) {
            config_.on_file_hook(name);
        }
        if (stopped(stops)) {
            throw content::ImportError("cancelled", "the check was stopped", "cancelled");
        }
        const std::scoped_lock lock(mutex_);
        constexpr std::size_t kMostLetters = 100;  // about one line of the window
        state_.file = shortened(name, kMostLetters);
    };
    return po;
}

// Whether the entry can be imported, alone or with files of other entries.
bool ImportFlow::ready_locked(std::size_t index) const {
    if (index >= state_.entries.size()) {
        return false;
    }
    const content::SourceCheck& c = state_.entries[index];
    if (c.source.kind == content::SourceKind::imported) {
        return c.importable() && !upgrade_for(state_.entries, index).given.empty();
    }
    return c.importable() || (c.damaged() && repair_for(state_.entries, index).complete);
}

// Takes a checked copy into the list and selects the first usable one.
void ImportFlow::add_checked(content::SourceCheck check) {
    const std::scoped_lock lock(mutex_);
    if (check.error_code == "cancelled") {
        state_.notice = FlowNotice::check_stopped;
        OPENMOO2_LOG_DEBUG("app", "import: check of {} stopped", log::path_str(check.source.root));
        return;
    }
    auto at = std::ranges::find_if(state_.entries, [&check](const content::SourceCheck& have) {
        return same_place(have.source.root, check.source.root);
    });
    if (at != state_.entries.end() && same_outcome(*at, check)) {
        state_.notice = FlowNotice::already_listed;
        OPENMOO2_LOG_DEBUG("app", "import: {} is already listed", log::path_str(check.source.root));
        return;
    }
    const bool usable = check.importable() && check.source.kind != content::SourceKind::imported;
    const bool patch = !check.patches.empty();
    OPENMOO2_LOG_INFO("app", "import: checked {}, edition '{}', importable={}, damaged={}",
                      log::path_str(check.source.root), check.detection.edition_id, usable, check.damaged());
    if (at != state_.entries.end()) {  // the player has repaired it, or another disc lies in the drive
        check.source = at->source;
        *at = std::move(check);
    } else {
        state_.entries.push_back(std::move(check));
        at = std::prev(state_.entries.end());
    }
    const auto index = static_cast<std::size_t>(at - state_.entries.begin());
    const bool selected_usable = state_.selected != index && ready_locked(state_.selected);
    if (usable && !selected_usable) {
        state_.selected = index;
    }
    if (patch) {
        select_for_patch(state_.entries[index]);
    }
}

// The patch brings the selected copy nothing: another one in the list that wants it is selected.
void ImportFlow::select_for_patch(const content::SourceCheck& patch) {
    const auto wants = [&patch](const content::SourceCheck& c) {
        return std::ranges::any_of(c.wanted_patches, [&](const std::string& l) { return patch.has_patch(l); });
    };
    const auto has_all = [&patch](const content::SourceCheck& c) {
        return std::ranges::all_of(patch.detection.files, [&](const content::SourceFile& f) {
            return std::ranges::any_of(c.detection.files, [&](const content::SourceFile& g) {
                return f.name == g.name && f.sha256 == g.sha256;
            });
        });
    };
    const content::SourceCheck& now = state_.entries[state_.selected];
    if (wants(now) || (ready_locked(state_.selected) && !has_all(now))) {
        return;
    }
    const auto better = std::ranges::find_if(state_.entries, wants);
    if (better != state_.entries.end()) {
        state_.selected = static_cast<std::size_t>(better - state_.entries.begin());
        OPENMOO2_LOG_DEBUG("app", "import: the patch is for entry {}", state_.selected);
    }
}

// The data folder holds a whole import (a stopped or failed one leaves the earlier data as it was).
bool ImportFlow::earlier_import_whole() const {
    std::error_code ec;
    return fs::is_regular_file(config_.data_dir / std::string(content::kManifestName), ec);
}

// Checks every copy found on the computer.
void ImportFlow::search() {
    {
        const std::scoped_lock lock(mutex_);
        state_.searching = true;
    }
    post([this, stops = stops_.load()] {
        cancel_ = false;
        std::vector<content::Candidate> found = config_.finder();
        if (std::optional<content::Candidate> earlier = content::earlier_import(config_.data_dir, *config_.table)) {
            found.insert(found.begin(), std::move(*earlier));
        }
        OPENMOO2_LOG_DEBUG("app", "import: the search found {} places", found.size());
        check_all(found, stops);
    });
}

// Checks one path the player chose.
void ImportFlow::add_source(const fs::path& path) {
    {
        const std::scoped_lock lock(mutex_);
        state_.notice = FlowNotice::none;
    }
    post([this, path, stops = stops_.load()] {
        cancel_ = false;
        check_all({given_candidate(path)}, stops);
    });
}

// Checks the discs in the drives.
void ImportFlow::add_drives() {
    {
        const std::scoped_lock lock(mutex_);
        state_.notice = FlowNotice::none;
        state_.searching = true;  // a drive may need seconds until its disc turns
    }
    post([this, stops = stops_.load()] {
        cancel_ = false;
        const std::vector<content::Candidate> drives = config_.drives();
        if (drives.empty() && !stopped(stops)) {
            OPENMOO2_LOG_DEBUG("app", "import: no disc in a drive");
            const std::scoped_lock lock(mutex_);
            state_.notice = FlowNotice::no_drive;
            return;
        }
        check_all(drives, stops);
    });
}

void ImportFlow::tell(FlowNotice notice) {
    const std::scoped_lock lock(mutex_);
    state_.notice = notice;
}

// Takes a copy off the list.
void ImportFlow::remove(std::size_t index) {
    const std::scoped_lock lock(mutex_);
    if (state_.phase != FlowPhase::choose || index >= state_.entries.size()) {
        return;
    }
    state_.entries.erase(state_.entries.begin() + static_cast<std::ptrdiff_t>(index));
    if (state_.selected > index || state_.selected >= state_.entries.size()) {
        state_.selected = state_.selected > 0 ? state_.selected - 1 : 0;
    }
    state_.notice = FlowNotice::none;
}

void ImportFlow::select(std::size_t index) {
    const std::scoped_lock lock(mutex_);
    if (state_.phase == FlowPhase::choose && index < state_.entries.size()) {
        state_.selected = index;
    }
}

bool ImportFlow::can_import() const {
    const std::scoped_lock lock(mutex_);
    return state_.phase == FlowPhase::choose && ready_locked(state_.selected) && !running_ && tasks_.empty();
}

// Starts importing the selected copy; the others supply missing files and texts.
void ImportFlow::start_import() {
    {
        const std::scoped_lock lock(mutex_);
        const bool ok = state_.phase == FlowPhase::choose && ready_locked(state_.selected);
        if (!ok) {
            state_.notice = FlowNotice::nothing_to_import;
            OPENMOO2_LOG_DEBUG("app", "import: nothing to import");
            return;
        }
        state_.phase = FlowPhase::importing;
        state_.notice = FlowNotice::none;
        state_.stage.clear();
        state_.done = 0;
        state_.total = 0;
        cancel_ = false;
    }
    post([this] { run_import(); });
}

void ImportFlow::run_import() {
    content::ImportOptions io;
    std::shared_ptr<const content::PreparedSource> prepared;
    content::Detection detection;
    {
        const std::scoped_lock lock(mutex_);
        const content::SourceCheck& main = state_.entries[state_.selected];
        io.source = main.source.root;
        // What the check has found is used again: the image is not extracted a second time, the files are not
        // hashed a second time.
        prepared = main.prepared;
        detection = main.detection;
        io.prepared = prepared.get();
        io.detection = &detection;
        for (std::size_t i = 0; i < state_.entries.size(); ++i) {
            const content::SourceCheck& other = state_.entries[i];
            if (i != state_.selected && other.readable) {
                io.text_sources.push_back(other.source.root);
            }
        }
        io.data_dir = config_.data_dir;
        io.scratch_dir = config_.scratch_dir;
        state_.busy = content::to_utf8(io.source);
        OPENMOO2_LOG_INFO("app", "import started from {} to {}, {} further sources", log::path_str(io.source),
                          log::path_str(io.data_dir), io.text_sources.size());
    }
    std::uint64_t free_left = config_.simulated_free_bytes.value_or(0);
    if (config_.simulated_free_bytes) {
        io.simulated_free_bytes = &free_left;
    }
    const content::PrepareOptions hooks = check_options(stops_);
    io.progress = hooks.progress;
    io.on_file = hooks.on_file;
    try {
        content::ImportResult result = content::import_data(io, *config_.table);
        const content::UiLanguage lang =
            config_.language == Language::german ? content::UiLanguage::de : content::UiLanguage::en;
        content::DataFiles files(result.data_dir);
        ImportedLanguages languages = languages_of(files, *config_.table, result.detection);
        const auto has = [&files](std::string_view name) { return files.file_path(name).has_value(); };
        if (const DataLanguage chosen = config_.data_language;
            chosen != DataLanguage::automatic && chosen != languages.starts_in && content::has_language(has, chosen) &&
            std::ranges::find(languages.there, chosen) == languages.there.end()) {
            languages.in_part = chosen;
            OPENMOO2_LOG_WARN("app", "import: the copy has only a part of the texts in '{}'",
                              data_language_word(chosen).code);
        } else {
            files.choose_language(chosen);
            // The computer's language was passed over because only a part of it is there (#1980): the page says so.
            const auto own = data_language_of(content::computer_language());
            if (chosen == DataLanguage::automatic && files.language_reason() == content::LanguageReason::order && own &&
                *own != files.language() && content::has_language(has, *own)) {
                languages.in_part = own;
            }
        }
        std::string warning =
            content::take_classic_texts_warning(result.data_dir, lang, files.language()).value_or(std::string{});
        OPENMOO2_LOG_INFO("app", "import finished: {} files copied, {} already there, data folder '{}'", result.copied,
                          result.skipped, log::path_str(result.data_dir));
        const std::scoped_lock lock(mutex_);
        state_.result = std::move(result);
        state_.classic_warning = std::move(warning);
        state_.languages = std::move(languages);
        state_.phase = FlowPhase::done;
        for (content::SourceCheck& entry : state_.entries) {
            entry.prepared.reset();  // the extracted disc images are not needed any more
        }
    } catch (const content::ImportError& e) {
        const std::scoped_lock lock(mutex_);
        state_.earlier_whole = earlier_import_whole();
        if (e.code() == "cancelled") {
            state_.phase = FlowPhase::choose;
            OPENMOO2_LOG_INFO("app", "import cancelled");
            state_.notice = FlowNotice::cancelled;
        } else {
            OPENMOO2_LOG_WARN("app", "import failed ({}): {}", e.code(), e.what());
            state_.phase = FlowPhase::failed;
            state_.error_code = e.code();
            state_.error = e.what();
            state_.error_message = e.message();
        }
    } catch (const std::exception& e) {
        OPENMOO2_LOG_ERROR("app", "import failed: {}", e.what());
        const std::scoped_lock lock(mutex_);
        state_.phase = FlowPhase::failed;
        state_.earlier_whole = earlier_import_whole();
        state_.error_code = "io-error";
        state_.error = content::fitting(e.what());
        state_.error_message = {"", {}, state_.error};
    }
}

// Stops the running check or import.
void ImportFlow::cancel() {
    cancel_ = true;
    ++stops_;
    OPENMOO2_LOG_DEBUG("app", "import: cancel");
    const std::scoped_lock lock(mutex_);
    if (state_.phase != FlowPhase::importing) {
        tasks_.clear();  // checks queued behind the running one are dropped (the import task itself must still run)
    }
    state_.searching = false;
}

void ImportFlow::back_to_list() {
    const std::scoped_lock lock(mutex_);
    if (state_.phase == FlowPhase::failed || state_.phase == FlowPhase::done) {
        state_.phase = FlowPhase::choose;
        state_.result.reset();
        state_.error.clear();
        state_.error_code.clear();
        state_.error_message = {};
    }
}

void ImportFlow::set_state_for_test(FlowSnapshot state) {
    const std::scoped_lock lock(mutex_);
    state_ = std::move(state);
}

// A copy of the state for the screen, with the advice on repairs and patches worked out.
FlowSnapshot ImportFlow::snapshot() const {
    const std::scoped_lock lock(mutex_);
    FlowSnapshot out = state_;
    out.repair.clear();
    out.upgrade.clear();
    for (std::size_t i = 0; i < out.entries.size(); ++i) {
        out.repair.push_back(repair_for(out.entries, i));
        out.upgrade.push_back(upgrade_for(out.entries, i));
    }
    return out;
}

}  // namespace openmoo2::app
