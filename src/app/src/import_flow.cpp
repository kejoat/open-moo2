// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/import_flow.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/warnings.hpp"
#include "openmoo2/core/log.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;

namespace {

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

bool same_place(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::equivalent(a, b, ec) && !ec) {
        return true;
    }
    return a.lexically_normal() == b.lexically_normal();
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

content::Candidate given_candidate(const fs::path& p) {
    const content::SourceKind kind = content::is_disc_image_path(p)      ? content::SourceKind::disc_image
                                     : content::is_patch_archive_path(p) ? content::SourceKind::patch_archive
                                                                         : content::SourceKind::folder;
    return {kind, p, "chosen by the player"};
}

}  // namespace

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

void ImportFlow::wait_idle() const {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return (tasks_.empty() && !running_) || stop_; });
}

content::PrepareOptions ImportFlow::check_options() {
    content::PrepareOptions po;
    po.scratch_dir = config_.scratch_dir;
    po.progress = [this](std::string_view stage, std::size_t done, std::size_t total) {
        if (cancel_) {
            throw content::ImportError("cancelled", "the check was stopped", "cancelled");
        }
        const std::scoped_lock lock(mutex_);
        state_.stage = std::string{stage};
        state_.done = done;
        state_.total = total;
    };
    po.on_file = [this](std::string_view name) {
        if (config_.on_file_hook) {
            config_.on_file_hook(name);
        }
        if (cancel_) {
            throw content::ImportError("cancelled", "the check was stopped", "cancelled");
        }
        const std::scoped_lock lock(mutex_);
        state_.file = std::string{name};
    };
    return po;
}

bool ImportFlow::ready_locked(std::size_t index) const {
    if (index >= state_.entries.size()) {
        return false;
    }
    const content::SourceCheck& c = state_.entries[index];
    return c.importable() || (c.damaged() && repair_for(state_.entries, index).complete);
}

void ImportFlow::add_checked(content::SourceCheck check) {
    const std::scoped_lock lock(mutex_);
    if (check.error_code == "cancelled") {
        state_.notice = FlowNotice::check_stopped;
        return;
    }
    for (const content::SourceCheck& have : state_.entries) {
        if (same_place(have.source.root, check.source.root)) {
            state_.notice = FlowNotice::already_listed;
            return;
        }
    }
    const bool usable = check.importable();
    state_.entries.push_back(std::move(check));
    const bool selected_usable = state_.selected < state_.entries.size() - 1 && ready_locked(state_.selected);
    if (usable && !selected_usable) {
        state_.selected = state_.entries.size() - 1;
    }
}

void ImportFlow::search() {
    {
        const std::scoped_lock lock(mutex_);
        state_.searching = true;
    }
    post([this] {
        cancel_ = false;
        std::vector<content::Candidate> found = config_.finder();
        for (const content::Candidate& c : found) {
            if (cancel_) {
                break;
            }
            {
                const std::scoped_lock lock(mutex_);
                state_.busy = content::to_utf8(c.root);
            }
            add_checked(content::check_source(c, *config_.table, check_options()));
        }
        const std::scoped_lock lock(mutex_);
        state_.searching = false;
    });
}

void ImportFlow::add_source(const fs::path& path) {
    {
        const std::scoped_lock lock(mutex_);
        state_.notice = FlowNotice::none;
    }
    post([this, path] {
        cancel_ = false;
        {
            const std::scoped_lock lock(mutex_);
            state_.busy = content::to_utf8(path);
        }
        add_checked(content::check_source(given_candidate(path), *config_.table, check_options()));
    });
}

void ImportFlow::add_drives() {
    {
        const std::scoped_lock lock(mutex_);
        state_.notice = FlowNotice::none;
    }
    post([this] {
        cancel_ = false;
        const std::vector<content::Candidate> drives = config_.drives();
        if (drives.empty()) {
            const std::scoped_lock lock(mutex_);
            state_.notice = FlowNotice::no_drive;
            return;
        }
        for (const content::Candidate& c : drives) {
            if (cancel_) {
                break;
            }
            {
                const std::scoped_lock lock(mutex_);
                state_.busy = content::to_utf8(c.root);
            }
            add_checked(content::check_source(c, *config_.table, check_options()));
        }
    });
}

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

void ImportFlow::start_import() {
    {
        const std::scoped_lock lock(mutex_);
        const bool ok = state_.phase == FlowPhase::choose && ready_locked(state_.selected);
        if (!ok) {
            state_.notice = FlowNotice::nothing_to_import;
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
    }
    std::uint64_t free_left = config_.simulated_free_bytes.value_or(0);
    if (config_.simulated_free_bytes) {
        io.simulated_free_bytes = &free_left;
    }
    const content::PrepareOptions hooks = check_options();
    io.progress = hooks.progress;
    io.on_file = hooks.on_file;
    try {
        content::ImportResult result = content::import_data(io, *config_.table);
        const content::UiLanguage lang =
            config_.language == Language::german ? content::UiLanguage::de : content::UiLanguage::en;
        std::string warning = content::take_classic_texts_warning(result.data_dir, lang).value_or(std::string{});
        OPENMOO2_LOG_INFO("app", "import finished: {} files copied, {} already there, data folder '{}'", result.copied,
                          result.skipped, content::to_utf8(result.data_dir));
        const std::scoped_lock lock(mutex_);
        state_.result = std::move(result);
        state_.classic_warning = std::move(warning);
        state_.phase = FlowPhase::done;
        for (content::SourceCheck& entry : state_.entries) {
            entry.prepared.reset();  // the extracted disc images are not needed any more
        }
    } catch (const content::ImportError& e) {
        const std::scoped_lock lock(mutex_);
        if (e.code() == "cancelled") {
            state_.phase = FlowPhase::choose;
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
        state_.error_code = "io-error";
        state_.error = e.what();
        state_.error_message = {"", {}, e.what()};
    }
}

void ImportFlow::cancel() {
    cancel_ = true;
    const std::scoped_lock lock(mutex_);
    if (state_.phase != FlowPhase::importing) {
        tasks_.clear();  // checks queued behind the running one are dropped (the import task itself must still run)
    }
    state_.searching = false;
}

void ImportFlow::back_to_list() {
    const std::scoped_lock lock(mutex_);
    if (state_.phase == FlowPhase::failed) {
        state_.phase = FlowPhase::choose;
        state_.error.clear();
        state_.error_code.clear();
        state_.error_message = {};
    }
}

void ImportFlow::set_state_for_test(FlowSnapshot state) {
    const std::scoped_lock lock(mutex_);
    state_ = std::move(state);
}

FlowSnapshot ImportFlow::snapshot() const {
    const std::scoped_lock lock(mutex_);
    FlowSnapshot out = state_;
    out.repair.clear();
    for (std::size_t i = 0; i < out.entries.size(); ++i) {
        out.repair.push_back(repair_for(out.entries, i));
    }
    return out;
}

}  // namespace openmoo2::app
