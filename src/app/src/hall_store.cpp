// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing the hall of fame (hall_store.hpp).
#include "openmoo2/app/hall_store.hpp"

#include <system_error>
#include <utility>

#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"

namespace openmoo2::app {

namespace {

// The table in the file as it is, nothing is made.
LoadedHall read_hall(const std::filesystem::path& file) {
    LoadedHall out;
    auto bytes = read_file_bytes(file, kSmallFile, kPatience);
    if (!bytes) {
        out.unread = bytes.error().why == ReadError::Why::unreadable;
        if (out.unread) {
            out.held = file;
        } else if (bytes.error().why != ReadError::Why::missing) {
            out.damaged = file;
        }
        OPENMOO2_LOG_DEBUG("app", "no hall of fame: {}: {}", log::path_str(file), bytes.error().text());
        return out;
    }
    auto parsed = sim::HallOfFame::parse(*bytes);
    if (!parsed) {
        OPENMOO2_LOG_WARN("app", "'{}' is ignored: {}", log::path_str(file), parsed.error());
        out.damaged = file;
        return out;
    }
    out.hall = std::move(*parsed);
    out.known = std::move(*bytes);
    return out;
}

// The folder of the table, made when it is not there: nobody can hold one that is missing.
std::filesystem::path ready_folder(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    return file.parent_path();
}

bool is_missing(const std::filesystem::path& file) {
    std::error_code ec;
    return std::filesystem::status(file, ec).type() == std::filesystem::file_type::not_found;
}

// Makes the Remake's table out of the HOF.M2 beside it. What it returns is the table that counts, also when the file
// could not be made: a score that is entered then is written with the whole copy.
LoadedHall make_remake_hall(const std::filesystem::path& file) {
    const std::filesystem::path shared = file.parent_path() / kClassicHallName;
    LoadedHall out = read_hall(shared);
    if (out.unread) {
        OPENMOO2_LOG_WARN("app", "hall of fame: '{}' cannot be read, it is copied for the Remake the next time",
                          log::path_str(shared));
        return out;
    }
    const std::vector<std::uint8_t> bytes = out.known ? *out.known : out.hall.serialize();
    const bool copied = out.known.has_value();
    out.known.reset();  // nothing stands in the Remake's file yet
    (void)ready_folder(file);
    if (const auto problem = create_file(file, bytes)) {
        OPENMOO2_LOG_WARN("app", "hall of fame: '{}' could not be made: {}", log::path_str(file),
                          file_problem_text(*problem, bytes.size()));
        return out;
    }
    OPENMOO2_LOG_INFO("app", "hall of fame of the Remake made: {}", copied ? "a copy of HOF.M2" : "empty");
    LoadedHall made = read_hall(file);  // another program may have been first
    if (made.damaged.empty()) {
        made.damaged = std::move(out.damaged);  // the HOF.M2 that could not be copied
    }
    return made;
}

// Before Classic writes: the Remake gets the table as it is now. False = not yet.
bool remake_has_its_own(const std::filesystem::path& classic_file) {
    const std::filesystem::path file = classic_file.parent_path() / kRemakeHallName;
    if (is_missing(file)) {
        (void)make_remake_hall(file);
    }
    return !is_missing(file);
}

}  // namespace

std::filesystem::path hall_file_in(const std::filesystem::path& folder, bool classic) {
    return folder / (classic ? kClassicHallName : kRemakeHallName);
}

bool wants_first_hall(const std::filesystem::path& file) {
    if (file.empty()) {
        return false;
    }
    if (is_missing(file)) {
        return true;
    }
    const LoadedHall there = read_hall(file);
    return !there.known && !there.unread;
}

void write_first_hall(const std::filesystem::path& file, const sim::HallOfFame& hall) {
    if (!wants_first_hall(file)) {
        return;
    }
    const FolderLock lock(ready_folder(file));  // no other program enters a score between the look and the write
    if (!wants_first_hall(file)) {
        return;
    }
    if (!remake_has_its_own(file)) {
        OPENMOO2_LOG_WARN("app", "hall of fame: '{}' is not written yet, the Remake has no table of its own",
                          log::path_str(file));
        return;
    }
    const std::vector<std::uint8_t> bytes = hall.serialize();
    // Only where none is, or in the place of a damaged one: another program may have written a table meanwhile.
    if (const auto problem =
            is_missing(file) ? create_file(file, bytes) : replace_known_file(file, std::nullopt, bytes, kPatience)) {
        OPENMOO2_LOG_WARN("app", "hall of fame: '{}': {}", log::path_str(file),
                          file_problem_text(*problem, bytes.size()));
    }
}

LoadedHall load_hall(const std::filesystem::path& file, const std::optional<sim::HallOfFame>& when_missing) {
    if (file.empty()) {
        return {};
    }
    if (is_missing(file)) {
        if (file.filename() == kRemakeHallName) {
            return make_remake_hall(file);
        }
        LoadedHall out;
        if (when_missing) {
            out.hall = *when_missing;
        }
        return out;
    }
    return read_hall(file);
}

HallAtTheEnd::HallAtTheEnd(std::filesystem::path file, std::optional<sim::HallOfFame> when_missing)
    : file_(std::move(file)), when_missing_(std::move(when_missing)) {
    if (file_.empty() && when_missing_) {
        hall_ = *when_missing_;
    }
}

void HallAtTheEnd::page_opens() {
    if (file_.empty() || !when_missing_ || !is_missing(file_)) {
        return;
    }
    write_first_hall(file_, *when_missing_);
    made_here_ = !is_missing(file_);
}

sim::HallOfFame::Outcome HallAtTheEnd::enter(const HallScore& score) {
    waiting_.push_back(score);
    return save();
}

sim::HallOfFame::Outcome HallAtTheEnd::place(const HallScore& score) {
    waiting_.push_back(score);
    enter_waiting(false);
    return last_;
}

sim::HallOfFame::Outcome HallAtTheEnd::save() {
    if (!waiting_.empty()) {
        enter_waiting(true);
    }
    return last_;
}

bool HallAtTheEnd::finish() {
    (void)save();
    return waiting_.empty();
}

// Reads the table and enters every score that waits; `write`: also in the file, while no other program does the same.
void HallAtTheEnd::enter_waiting(bool write) {
    // Those the page does not show yet, in the table as far as it is known here.
    const auto show_waiting = [this] {
        for (; shown_ < waiting_.size(); ++shown_) {
            last_ = hall_.insert(waiting_[shown_].entry, waiting_[shown_].cheated);
        }
        hall_.normalise();
    };
    const auto all_done = [this] {
        waiting_.clear();
        shown_ = 0;
        made_here_ = false;  // the next score meets a loaded table and drops its lowest entry
    };
    if (file_.empty()) {
        show_waiting();
        all_done();
        return;
    }
    const FolderLock lock(ready_folder(file_));
    LoadedHall loaded = load_hall(file_, when_missing_);
    if (!loaded.damaged.empty()) {
        damaged_ = loaded.damaged;
    }
    if (loaded.unread) {
        OPENMOO2_LOG_WARN("app", "hall of fame: '{}' cannot be read, the score is not entered",
                          log::path_str(loaded.held));
        in_the_way_ = std::move(loaded.held);
        show_waiting();
        return;
    }
    // Only a load sorts the original's table, so the first score drops the entry that was made first, the best one.
    if (made_here_ && loaded.known == when_missing_->serialize()) {
        loaded.hall = *when_missing_;
    }
    hall_ = std::move(loaded.hall);
    bool changed = !loaded.known;  // a table is made where none is
    for (const HallScore& score : waiting_) {
        last_ = hall_.insert(score.entry, score.cheated);
        changed = changed || last_.inserted;
    }
    hall_.normalise();  // the page shows it in order, also when nothing was entered
    shown_ = waiting_.size();
    if (!write) {
        return;
    }
    if (!changed) {
        all_done();
        return;
    }
    if (file_.filename() == kClassicHallName) {
        // When it fails the score is written all the same: it is better in both tables later than lost.
        (void)remake_has_its_own(file_);
    }
    OPENMOO2_LOG_DEBUG("app", "writing the hall of fame to {}", log::path_str(file_));
    const std::vector<std::uint8_t> bytes = hall_.serialize();
    if (const auto problem = replace_known_file(file_, loaded.known, bytes, kPatience)) {
        OPENMOO2_LOG_WARN("app", "hall of fame: '{}': {}", log::path_str(file_),
                          file_problem_text(*problem, bytes.size()));
        in_the_way_ = file_;
        return;
    }
    all_done();
}

}  // namespace openmoo2::app
