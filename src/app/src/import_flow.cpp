// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The import screen's model (import_flow.hpp): finds, checks and imports the player's copies beside the picture.
#include "openmoo2/app/import_flow.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <iterator>
#include <mutex>
#include <utility>

#include "openmoo2/app/errand.hpp"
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

// Everything the flow and its work share. The work holds it, too, so it lasts until both are through with it. Each
// piece of work knows the number of `stops` it began with: when that has changed, somebody has stopped or left it, and
// it changes nothing any more.
struct ImportFlow::Room : std::enable_shared_from_this<Room> {
    struct Task {
        std::function<void()> run{};
        bool writes = false;  // the import
        bool search = false;  // the first search for installed copies
    };

    explicit Room(FlowConfig given) : config(std::move(given)) {}

    void post(Task task);
    void work(unsigned number);
    [[nodiscard]] std::vector<content::Candidate> places(bool only_drives, unsigned began);
    void check_all(const std::vector<content::Candidate>& places, unsigned began);
    [[nodiscard]] content::PrepareOptions check_options(unsigned began);
    void add_checked(content::SourceCheck check, unsigned began);
    void select_for_patch(const content::SourceCheck& patch);
    void run_import(unsigned began);
    void look_at_earlier();
    [[nodiscard]] bool ready(std::size_t index) const;
    void go_on(unsigned began) const;
    void clear_progress();

    FlowConfig config;  // stays as it is
    mutable std::mutex mutex{};
    mutable std::condition_variable idle{};
    std::deque<Task> tasks{};
    unsigned worker = 0;   // the number of the thread at work, 0 = none; one that was given up has another number
    unsigned workers = 0;  // how many there were
    bool writing = false;  // an import runs
    unsigned stops = 0;    // counts what was stopped
    FlowSnapshot state{};
};

// Orders a piece of work; a thread begins when none is at it. Called without the lock.
void ImportFlow::Room::post(Task task) {
    unsigned number = 0;
    {
        const std::scoped_lock lock(mutex);
        tasks.push_back(std::move(task));
        if (worker == 0) {
            worker = number = ++workers;
        }
    }
    if (number != 0) {
        const Errand<int> begun([room = shared_from_this(), number](Errand<int>::Room&) { room->work(number); });
    }
}

// Does what is ordered, one after the other, until nothing is left or this thread was given up.
void ImportFlow::Room::work(unsigned number) {
    for (;;) {
        Task task;
        {
            const std::scoped_lock lock(mutex);
            if (worker != number) {
                return;
            }
            task = std::move(tasks.front());
            tasks.pop_front();
            writing = task.writes;
        }
        try {
            task.run();
        } catch (const content::ImportError& e) {
            if (e.code() == "cancelled") {
                OPENMOO2_LOG_DEBUG("app", "import: a search has ended after its stop");
            } else {
                OPENMOO2_LOG_ERROR("app", "import screen task failed: {}", e.what());
            }
        } catch (const std::exception& e) {
            OPENMOO2_LOG_ERROR("app", "import screen task failed: {}", e.what());
        }
        const std::scoped_lock lock(mutex);
        if (worker != number) {
            return;
        }
        writing = false;
        state.search_open = state.search_open && !task.search;
        clear_progress();
        if (tasks.empty()) {
            state.searching = false;  // also when the task has failed
            worker = 0;
            idle.notify_all();
            return;
        }
    }
}

// Nothing is being looked at any more. With the lock.
void ImportFlow::Room::clear_progress() {
    state.busy.clear();
    if (state.phase == FlowPhase::choose) {
        state.stage.clear();
        state.file.clear();
        state.done = 0;
        state.total = 0;
    }
}

// Leaves the work that began at `began` when somebody has stopped it since. With the lock.
void ImportFlow::Room::go_on(unsigned began) const {
    if (began != stops) {
        throw content::ImportError("cancelled", "the check was stopped", "cancelled");
    }
}

// Installed copies and discs of this computer, or only the discs. Before every folder of a drive it asks whether it was
// stopped: a backup disk has many (#2527).
std::vector<content::Candidate> ImportFlow::Room::places(bool only_drives, unsigned began) {
    if (const auto& given = only_drives ? config.drives : config.finder; given) {
        return given();
    }
    std::vector<content::Candidate> found;
    if (!only_drives) {
        try {
            found = content::discover_sources(content::system_locations());
        } catch (const std::exception& e) {
            OPENMOO2_LOG_WARN("app", "search for installed copies failed: {}", e.what());
        }
    }
    const content::FileFn on_folder = check_options(began).on_file;
    for (content::Candidate& drive : config.mounts.empty() ? content::discover_drives(on_folder)
                                                           : content::drives_among(config.mounts, on_folder)) {
        found.push_back(std::move(drive));
    }
    return found;
}

// Checks the places one after the other and lists what they hold, until somebody stops it.
void ImportFlow::Room::check_all(const std::vector<content::Candidate>& places, unsigned began) {
    for (const content::Candidate& c : places) {
        {
            const std::scoped_lock lock(mutex);
            go_on(began);
            state.busy = content::to_utf8(c.root);
        }
        add_checked(content::check_source(c, *config.table, check_options(began)), began);
    }
}

// Progress and stop of a check or an import; a stop works by an exception.
content::PrepareOptions ImportFlow::Room::check_options(unsigned began) {
    content::PrepareOptions po;
    po.scratch_dir = config.scratch_dir;
    po.progress = [this, began](std::string_view stage, std::size_t done, std::size_t total) {
        const std::scoped_lock lock(mutex);
        go_on(began);
        state.stage = std::string{stage};
        state.done = done;
        state.total = total;
    };
    po.on_file = [this, began](std::string_view name) {
        if (config.on_file_hook) {
            config.on_file_hook(name);
        }
        const std::scoped_lock lock(mutex);
        go_on(began);
        constexpr std::size_t kMostLetters = 100;  // about one line of the window
        state.file = shortened(name, kMostLetters);
    };
    return po;
}

// Whether the entry can be imported, alone or with files of other entries. With the lock.
bool ImportFlow::Room::ready(std::size_t index) const {
    if (index >= state.entries.size()) {
        return false;
    }
    const content::SourceCheck& c = state.entries[index];
    if (c.source.kind == content::SourceKind::imported) {
        return c.importable() && !upgrade_for(state.entries, index).given.empty();
    }
    return c.importable() || (c.damaged() && repair_for(state.entries, index).complete);
}

// Takes a checked copy into the list and selects the first usable one.
void ImportFlow::Room::add_checked(content::SourceCheck check, unsigned began) {
    // Whether two names are one place the drives say, so they are asked with the lock open: the screen reads the state.
    std::vector<fs::path> listed;
    {
        const std::scoped_lock lock(mutex);
        go_on(began);
        std::ranges::transform(state.entries, std::back_inserter(listed),
                               [](const content::SourceCheck& have) { return have.source.root; });
    }
    if (config.before_compare) {
        config.before_compare();
    }
    const auto same =
        std::ranges::find_if(listed, [&check](const fs::path& have) { return same_place(have, check.source.root); });
    const std::scoped_lock lock(mutex);
    go_on(began);
    auto at = same == listed.end() ? state.entries.end()
                                   : std::ranges::find_if(state.entries, [&same](const content::SourceCheck& have) {
                                         return have.source.root == *same;
                                     });
    if (at != state.entries.end() && same_outcome(*at, check)) {
        state.notice = FlowNotice::already_listed;
        OPENMOO2_LOG_DEBUG("app", "import: {} is already listed", log::path_str(check.source.root));
        return;
    }
    const bool usable = check.importable() && check.source.kind != content::SourceKind::imported;
    const bool patch = !check.patches.empty();
    OPENMOO2_LOG_INFO("app", "import: checked {}, edition '{}', importable={}, damaged={}",
                      log::path_str(check.source.root), check.detection.edition_id, usable, check.damaged());
    if (at != state.entries.end()) {  // the player has repaired it, or another disc lies in the drive
        check.source = at->source;
        *at = std::move(check);
    } else {
        state.entries.push_back(std::move(check));
        at = std::prev(state.entries.end());
    }
    const auto index = static_cast<std::size_t>(at - state.entries.begin());
    const bool selected_usable = state.selected != index && ready(state.selected);
    if (usable && !selected_usable) {
        state.selected = index;
    }
    if (patch) {
        select_for_patch(state.entries[index]);
    }
}

// The patch brings the selected copy nothing: another one in the list that wants it is selected.
void ImportFlow::Room::select_for_patch(const content::SourceCheck& patch) {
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
    const content::SourceCheck& now = state.entries[state.selected];
    if (wants(now) || (ready(state.selected) && !has_all(now))) {
        return;
    }
    const auto better = std::ranges::find_if(state.entries, wants);
    if (better != state.entries.end()) {
        state.selected = static_cast<std::size_t>(better - state.entries.begin());
        OPENMOO2_LOG_DEBUG("app", "import: the patch is for entry {}", state.selected);
    }
}

// After an import that was stopped or has failed: what is with the game imported earlier. As a rule it is as it was,
// but some of its files may wait for another program to let go. With the lock.
void ImportFlow::Room::look_at_earlier() {
    std::error_code ec;
    const bool there = fs::is_regular_file(config.data_dir / std::string(content::kManifestName), ec);
    state.earlier_mixed = there && content::earlier_files_wait(config.data_dir);
    state.earlier_whole = there && !state.earlier_mixed;
}

// Imports the selected copy with the lock open; nobody gives this work up, so what it says at its end counts.
void ImportFlow::Room::run_import(unsigned began) {
    content::ImportOptions io;
    std::shared_ptr<const content::PreparedSource> prepared;
    content::Detection detection;
    {
        const std::scoped_lock lock(mutex);
        const content::SourceCheck& main = state.entries[state.selected];
        io.source = main.source.root;
        // What the check has found is used again: the image is not extracted a second time, the files are not
        // hashed a second time.
        prepared = main.prepared;
        detection = main.detection;
        io.prepared = prepared.get();
        io.detection = &detection;
        for (std::size_t i = 0; i < state.entries.size(); ++i) {
            const content::SourceCheck& other = state.entries[i];
            if (i != state.selected && other.readable) {
                io.text_sources.push_back(other.source.root);
            }
        }
        io.data_dir = config.data_dir;
        io.scratch_dir = config.scratch_dir;
        state.busy = content::to_utf8(io.source);
        OPENMOO2_LOG_INFO("app", "import started from {} to {}, {} further sources", log::path_str(io.source),
                          log::path_str(io.data_dir), io.text_sources.size());
    }
    std::uint64_t free_left = config.simulated_free_bytes.value_or(0);
    if (config.simulated_free_bytes) {
        io.simulated_free_bytes = &free_left;
    }
    const content::PrepareOptions hooks = check_options(began);
    io.progress = hooks.progress;
    io.on_file = hooks.on_file;
    try {
        content::ImportResult result = content::import_data(io, *config.table);
        const content::UiLanguage lang =
            config.language == Language::german ? content::UiLanguage::de : content::UiLanguage::en;
        content::DataFiles files(result.data_dir);
        ImportedLanguages languages = languages_of(files, *config.table, result.detection);
        const auto has = [&files](std::string_view name) { return files.file_path(name).has_value(); };
        if (const DataLanguage chosen = config.data_language;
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
        const std::scoped_lock lock(mutex);
        state.result = std::move(result);
        state.classic_warning = std::move(warning);
        state.languages = std::move(languages);
        state.phase = FlowPhase::done;
        for (content::SourceCheck& entry : state.entries) {
            entry.prepared.reset();  // the extracted disc images are not needed any more
        }
    } catch (const content::ImportError& e) {
        const std::scoped_lock lock(mutex);
        look_at_earlier();
        if (e.code() == "cancelled") {
            state.phase = FlowPhase::choose;
            OPENMOO2_LOG_INFO("app", "import cancelled");
            state.notice = FlowNotice::cancelled;
        } else {
            OPENMOO2_LOG_WARN("app", "import failed ({}): {}", e.code(), e.what());
            state.phase = FlowPhase::failed;
            state.error_code = e.code();
            state.error = e.what();
            state.error_message = e.message();
        }
    } catch (const std::exception& e) {
        OPENMOO2_LOG_ERROR("app", "import failed: {}", e.what());
        const std::scoped_lock lock(mutex);
        state.phase = FlowPhase::failed;
        look_at_earlier();
        state.error_code = "io-error";
        state.error = content::fitting(e.what());
        state.error_message = {"", {}, state.error};
    }
}

// ---- the screen's side ----

ImportFlow::ImportFlow(FlowConfig config) : room_(std::make_shared<Room>(std::move(config))) {
    if (room_->config.table == nullptr) {
        room_->config.table = &content::builtin_edition_table();
    }
    room_->state.searching = false;
}

ImportFlow::~ImportFlow() {
    // They go here, not with the last thread that holds the room: else unpacked images stay when the program ends.
    std::vector<content::SourceCheck> entries;
    std::unique_lock lock(room_->mutex);
    ++room_->stops;
    room_->tasks.clear();
    if (room_->writing) {
        room_->idle.wait(lock, [this] { return room_->worker == 0; });
    }
    room_->worker = 0;
    entries.swap(room_->state.entries);
}

// For tests and the headless import: until the queue is empty.
void ImportFlow::wait_idle() const {
    std::unique_lock lock(room_->mutex);
    room_->idle.wait(lock, [this] { return room_->worker == 0; });
}

// Checks every copy found on the computer.
void ImportFlow::search() {
    unsigned began = 0;
    {
        const std::scoped_lock lock(room_->mutex);
        room_->state.searching = true;
        room_->state.search_open = true;
        began = room_->stops;
    }
    // A task names the room by its address: it stands in it, and whoever does it holds the room.
    const auto look = [room = room_.get(), began] {
        std::vector<content::Candidate> found = room->places(false, began);
        if (std::optional<content::Candidate> earlier =
                content::earlier_import(room->config.data_dir, *room->config.table)) {
            found.insert(found.begin(), std::move(*earlier));
        }
        OPENMOO2_LOG_DEBUG("app", "import: the search found {} places", found.size());
        room->check_all(found, began);
    };
    room_->post({.run = look, .search = true});
}

// Checks one path the player chose.
void ImportFlow::add_source(const fs::path& path) {
    unsigned began = 0;
    {
        const std::scoped_lock lock(room_->mutex);
        room_->state.notice = FlowNotice::none;
        began = room_->stops;
    }
    room_->post({.run = [room = room_.get(), path, began] { room->check_all({given_candidate(path)}, began); }});
}

// Checks the discs in the drives.
void ImportFlow::add_drives() {
    unsigned began = 0;
    {
        const std::scoped_lock lock(room_->mutex);
        room_->state.notice = FlowNotice::none;
        room_->state.searching = true;  // a drive may need seconds until its disc turns
        began = room_->stops;
    }
    room_->post({.run = [room = room_.get(), began] {
        const std::vector<content::Candidate> drives = room->places(true, began);
        if (drives.empty()) {
            const std::scoped_lock lock(room->mutex);
            room->go_on(began);
            OPENMOO2_LOG_DEBUG("app", "import: no disc in a drive");
            room->state.notice = FlowNotice::no_drive;
            return;
        }
        room->check_all(drives, began);
    }});
}

void ImportFlow::tell(FlowNotice notice) {
    const std::scoped_lock lock(room_->mutex);
    room_->state.notice = notice;
}

// Takes a copy off the list.
void ImportFlow::remove(std::size_t index) {
    const std::scoped_lock lock(room_->mutex);
    if (room_->state.phase != FlowPhase::choose || index >= room_->state.entries.size()) {
        return;
    }
    room_->state.entries.erase(room_->state.entries.begin() + static_cast<std::ptrdiff_t>(index));
    if (room_->state.selected > index || room_->state.selected >= room_->state.entries.size()) {
        room_->state.selected = room_->state.selected > 0 ? room_->state.selected - 1 : 0;
    }
    room_->state.notice = FlowNotice::none;
}

void ImportFlow::select(std::size_t index) {
    const std::scoped_lock lock(room_->mutex);
    if (room_->state.phase == FlowPhase::choose && index < room_->state.entries.size()) {
        room_->state.selected = index;
    }
}

bool ImportFlow::can_import() const {
    const std::scoped_lock lock(room_->mutex);
    return room_->state.phase == FlowPhase::choose && room_->ready(room_->state.selected) && room_->worker == 0;
}

// Starts importing the selected copy; the others supply missing files and texts.
void ImportFlow::start_import() {
    unsigned began = 0;
    {
        const std::scoped_lock lock(room_->mutex);
        FlowSnapshot& state = room_->state;
        if (state.phase != FlowPhase::choose || !room_->ready(state.selected)) {
            state.notice = FlowNotice::nothing_to_import;
            OPENMOO2_LOG_DEBUG("app", "import: nothing to import");
            return;
        }
        state.phase = FlowPhase::importing;
        state.notice = FlowNotice::none;
        state.stage.clear();
        state.done = 0;
        state.total = 0;
        began = room_->stops;
    }
    room_->post({.run = [room = room_.get(), began] { room->run_import(began); }, .writes = true});
}

// Stops the running import, or gives up the check that runs.
void ImportFlow::cancel() {
    OPENMOO2_LOG_DEBUG("app", "import: cancel");
    const std::scoped_lock lock(room_->mutex);
    ++room_->stops;
    if (room_->writing) {
        return;  // it ends at its next file and says so itself
    }
    FlowSnapshot& state = room_->state;
    if (state.phase == FlowPhase::importing) {  // still behind a check
        state.phase = FlowPhase::choose;
        state.notice = FlowNotice::cancelled;
    } else if (room_->worker != 0) {
        state.notice = FlowNotice::check_stopped;
    }
    room_->tasks.clear();
    room_->worker = 0;
    room_->clear_progress();
    state.searching = false;
    room_->idle.notify_all();
}

void ImportFlow::back_to_list() {
    const std::scoped_lock lock(room_->mutex);
    if (room_->state.phase == FlowPhase::failed || room_->state.phase == FlowPhase::done) {
        room_->state.phase = FlowPhase::choose;
        room_->state.result.reset();
        room_->state.error.clear();
        room_->state.error_code.clear();
        room_->state.error_message = {};
    }
}

void ImportFlow::set_state_for_test(FlowSnapshot state) {
    const std::scoped_lock lock(room_->mutex);
    room_->state = std::move(state);
}

// A copy of the state for the screen, with the advice on repairs and patches worked out.
FlowSnapshot ImportFlow::snapshot() const {
    const std::scoped_lock lock(room_->mutex);
    FlowSnapshot out = room_->state;
    out.repair.clear();
    out.upgrade.clear();
    for (std::size_t i = 0; i < out.entries.size(); ++i) {
        out.repair.push_back(repair_for(out.entries, i));
        out.upgrade.push_back(upgrade_for(out.entries, i));
    }
    return out;
}

}  // namespace openmoo2::app
