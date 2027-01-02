// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Moving saves into the folder of the deleted ones, all or none (deleted_saves.hpp).
#include "openmoo2/app/deleted_saves.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/local_time.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

using Clock = std::chrono::steady_clock;

// The first line of the note; the second one is the name of the folder, the others those of the files.
constexpr std::string_view kHalf = "OpenMOO2: this deletion has not ended";
constexpr int kMostInOneSecond = 1000;

AfterEachMove* listener = nullptr;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

// The files of one folder that go together.
struct Group {
    fs::path dir{};
    fs::path into{};
    std::vector<fs::path> files{};  // in the order they move: each save before its companions
    std::size_t moved = 0;
};

fs::path note_of(const fs::path& dir) {
    return dir / kDeletedFolder / kHalfDeletion;
}

bool write_note(const Group& group) {
    std::string text = std::format("{}\n{}\n", kHalf, content::to_utf8(group.into.filename()));
    for (const fs::path& file : group.files) {
        text += content::to_utf8(file.filename()) + '\n';
    }
    return !replace_file(note_of(group.dir), bytes_of(text));
}

// False while somebody else has it open: then it would count once more.
bool drop_note(const fs::path& dir) {
    const auto until = Clock::now() + kPatience;
    std::error_code ec;
    while (fs::remove(note_of(dir), ec), ec) {
        if (!wait_for_next_try(until)) {
            OPENMOO2_LOG_WARN("app", "{} cannot be removed: {}", log::path_str(note_of(dir)), ec.message());
            return false;
        }
    }
    return true;
}

// A folder for this deletion, named after the time, that is not there yet; empty = it cannot be made.
fs::path make_folder(const fs::path& dir) {
    const auto local = local_time(std::time(nullptr));
    const std::string name =
        local ? std::format("{:04}-{:02}-{:02} {:02}-{:02}-{:02}", local->tm_year + 1900, local->tm_mon + 1,
                            local->tm_mday, local->tm_hour, local->tm_min, local->tm_sec)
              : std::string{"saves"};
    std::error_code ec;
    fs::create_directories(dir / kDeletedFolder, ec);
    for (int n = 1; !ec && n <= kMostInOneSecond; ++n) {
        const fs::path out = dir / kDeletedFolder / (n == 1 ? name : std::format("{} ({})", name, n));
        if (fs::create_directory(out, ec)) {
            return out;
        }
    }
    OPENMOO2_LOG_WARN("app", "no folder for deleted saves in {}: {}", log::path_str(dir), ec.message());
    return {};
}

// Gives the file another place on the same disk, never over one that is there. A scanner that reads it lets go within
// moments; `until` is one wait for all files of a deletion.
bool move_file(const fs::path& from, const fs::path& to, Clock::time_point until) {
    for (;;) {
        std::error_code ec;
        if (fs::symlink_status(to, ec).type() != fs::file_type::not_found) {
            return false;
        }
        fs::rename(from, to, ec);
        if (!ec) {
            return true;
        }
        if (ec == std::errc::no_such_file_or_directory || ec == std::errc::cross_device_link ||
            !wait_for_next_try(until)) {
            OPENMOO2_LOG_WARN("app", "{} cannot be moved: {}", log::path_str(from), ec.message());
            return false;
        }
    }
}

// Whether somebody else has the file for himself, after a moment of patience.
bool is_held(const fs::path& file, Clock::time_point until) {
    while (!std::ifstream(file, std::ios::binary).is_open()) {
        if (!wait_for_next_try(until)) {
            return true;
        }
    }
    return false;
}

// Takes the folder of a deletion away when nothing is left in it, and that of all of them, too.
void drop_empty(const fs::path& into) {
    std::error_code ec;
    fs::remove(into, ec);
    fs::remove(into.parent_path(), ec);
}

// Puts the moved files of a group back, the last one first, so that no save ever stands there without its companion.
bool put_back(Group& group) {
    const auto until = Clock::now() + kPatience;
    while (group.moved > 0) {
        const fs::path& file = group.files[group.moved - 1];
        if (!move_file(group.into / file.filename(), file, until)) {
            return false;
        }
        --group.moved;
    }
    if (drop_note(group.dir)) {
        drop_empty(group.into);
    }
    return true;
}

// The saves by their folders, in one order for every program, so that two never wait for each other.
std::vector<Group> by_folder(std::span<const SaveToDelete> saves) {
    std::vector<Group> out;
    for (const SaveToDelete& save : saves) {
        const fs::path dir = save.file.parent_path();
        if (std::ranges::find(out, dir, &Group::dir) == out.end()) {
            out.push_back({.dir = dir});
        }
    }
    std::ranges::sort(out, {}, &Group::dir);
    return out;
}

// The save among the names of a note that a companion file belongs to; any other name is its own.
fs::path owner_of(const fs::path& name, const std::vector<std::string>& lines) {
    for (const std::string& line : lines) {
        const fs::path companion = save::own_sidecar_path(content::from_utf8(line)).filename();
        fs::path before = companion;
        before += ".old";
        if (!line.empty() && (name == companion || name == before)) {
            return content::from_utf8(line);
        }
    }
    return name;
}

struct Undone {
    bool free = true;  // nothing of an earlier deletion is left to do
    int back = 0;
};
// Work of undo_half_deletions for whoever holds the folder already.
Undone undo_in(const fs::path& dir) {
    constexpr std::uint64_t kMostNote = 1024 * 1024;
    const auto note = read_file_text(note_of(dir), kMostNote, kPatience);
    if (!note) {
        return {.free = note.error().why == ReadError::Why::missing};
    }
    std::vector<std::string> lines;
    for (std::size_t at = 0; at < note->size();) {
        const std::size_t end = std::min(note->find('\n', at), note->size());
        lines.push_back(note->substr(at, end - at));
        at = end + 1;
    }
    // Names and nothing else: anybody may have changed the note.
    const auto is_name = [](const fs::path& p) {
        return !p.empty() && p == p.filename() && p != fs::path{"."} && p != fs::path{".."};
    };
    Undone out;
    constexpr std::size_t kNames = 2;
    if (lines.size() > kNames && lines[0] == kHalf && is_name(content::from_utf8(lines[1]))) {
        const fs::path from = dir / kDeletedFolder / content::from_utf8(lines[1]);
        const auto until = Clock::now() + kPatience;
        std::error_code ec;
        std::size_t left = 0;
        // The last one first, as in put_back.
        for (std::size_t i = lines.size(); i-- > kNames;) {
            const fs::path name = content::from_utf8(lines[i]);
            if (!is_name(name) || !fs::is_regular_file(from / name, ec)) {
                continue;
            }
            // When another game has the save's place meanwhile, the old one and its companion stay where they are.
            const fs::path save = owner_of(name, lines);
            const bool taken = fs::exists(from / save, ec) && fs::exists(dir / save, ec);
            if (taken || fs::exists(dir / name, ec)) {
                ++left;
            } else if (move_file(from / name, dir / name, until)) {
                ++out.back;
            } else {
                out.free = false;  // held: the next look tries again
            }
        }
        OPENMOO2_LOG_WARN("app", "a deletion in {} had not ended: {} files are back, {} stay there", log::path_str(dir),
                          out.back, left);
        if (out.free && drop_note(dir)) {
            drop_empty(from);
            return out;
        }
        out.free = false;
        return out;
    }
    out.free = drop_note(dir);  // the program ended while it was written: nothing had moved
    return out;
}

}  // namespace

AfterEachMove::AfterEachMove(std::function<bool(const fs::path&)> then) : then_(std::move(then)) {
    listener = this;
}
AfterEachMove::~AfterEachMove() {
    listener = nullptr;
}

SaveStamp stamp_of_save(const fs::path& save) {
    SaveStamp out;
    std::error_code ec;
    const auto size = [&ec](const fs::path& of) {
        const std::uintmax_t n = fs::file_size(of, ec);
        return ec ? 0 : n;
    };
    // Not the zero of the clock for a file that is not there: on Linux that lies in the future.
    const auto time = [&ec](const fs::path& of) {
        const auto t = fs::last_write_time(of, ec);
        return ec ? fs::file_time_type::min() : t;
    };
    const fs::path companion = save::sidecar_path(save);
    out.size = size(save);
    out.time = time(save);
    out.companion_size = size(companion);
    out.companion_time = time(companion);
    return out;
}

Deletion delete_saves(std::span<const SaveToDelete> saves) {
    using Result = Deletion::Result;
    std::vector<Group> groups = by_folder(saves);
    // No other program writes there between this look and the last move.
    std::vector<std::unique_ptr<FolderLock>> locks;
    for (const Group& group : groups) {
        locks.push_back(std::make_unique<FolderLock>(group.dir));
        if (locks.back()->busy()) {
            return {.result = Result::busy, .file = group.dir};
        }
    }
    for (const Group& group : groups) {
        if (!undo_in(group.dir).free) {
            return {.result = Result::held, .file = note_of(group.dir)};
        }
    }
    const auto until = Clock::now() + kPatience;
    std::error_code ec;
    for (const SaveToDelete& save : saves) {
        if (!fs::is_regular_file(save.file, ec) || stamp_of_save(save.file) != save.stamp) {
            return {.result = Result::changed, .file = save.file};
        }
        if (is_held(save.file, until)) {
            return {.result = Result::held, .file = save.file};
        }
    }
    for (const SaveToDelete& save : saves) {
        if (!save::settle_sidecar(save.file).in_place) {
            return {.result = Result::held, .file = save.file};
        }
        Group& group = *std::ranges::find(groups, save.file.parent_path(), &Group::dir);
        if (std::ranges::find(group.files, save.file) != group.files.end()) {
            continue;
        }
        group.files.push_back(save.file);
        for (fs::path& beside : save::files_beside(save.file)) {
            if (is_held(beside, until)) {
                return {.result = Result::held, .file = std::move(beside)};
            }
            group.files.push_back(std::move(beside));
        }
    }

    Deletion out;
    bool ended = false;  // by a test
    const auto work = [&] {
        for (Group& group : groups) {
            group.into = make_folder(group.dir);
            if (group.into.empty() || !write_note(group)) {
                out = {.result = Result::no_folder, .file = group.dir / kDeletedFolder};
                return false;
            }
        }
        for (Group& group : groups) {
            for (const fs::path& file : group.files) {
                if (!move_file(file, group.into / file.filename(), until)) {
                    out = {.result = fs::exists(file, ec) ? Result::held : Result::changed, .file = file};
                    return false;
                }
                ++group.moved;
                if (listener != nullptr && !listener->goes_on(file)) {
                    ended = true;
                    return false;
                }
            }
            (void)flush_folder(group.into);
            (void)flush_folder(group.dir);
        }
        for (const Group& group : groups) {
            if (!drop_note(group.dir)) {
                out = {.result = Result::held, .file = note_of(group.dir)};
                return false;
            }
        }
        return true;
    };
    if (work()) {
        for (const Group& group : groups) {
            OPENMOO2_LOG_INFO("app", "{} files of deleted saves are in {} now", group.moved, log::path_str(group.into));
            out.folders.push_back(group.into);
        }
        return out;
    }
    if (ended) {
        return out;
    }
    for (Group& group : groups) {
        if (!group.into.empty() && !put_back(group)) {
            out.result = Result::torn;
            out.folders.push_back(group.into);
        }
    }
    OPENMOO2_LOG_WARN("app", "nothing deleted, {} stood in the way: reason {}", log::path_str(out.file),
                      static_cast<int>(out.result));
    return out;
}

int undo_half_deletions(const fs::path& dir) {
    std::error_code ec;
    if (dir.empty() || !fs::exists(note_of(dir), ec)) {
        return 0;
    }
    const FolderLock lock(dir);
    return lock.busy() ? 0 : undo_in(dir).back;
}

}  // namespace openmoo2::app
