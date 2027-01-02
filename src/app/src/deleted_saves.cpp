// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Moving saves into the folder of the deleted ones, all or none (deleted_saves.hpp).
#include "openmoo2/app/deleted_saves.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <format>
#include <fstream>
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

// One deletion: everything in it stands in one folder, so one note tells of all of it.
struct Move {
    fs::path dir{};
    fs::path into{};
    std::vector<fs::path> files{};  // in the order they move: each save before its companions
    std::size_t moved = 0;
};

fs::path note_of(const fs::path& dir) {
    return dir / kDeletedFolder / kHalfDeletion;
}

// Never over a note that is there: it may be that of another computer, whose files it alone can bring back.
bool write_note(const Move& move) {
    std::string text = std::format("{}\n{}\n", kHalf, content::to_utf8(move.into.filename()));
    for (const fs::path& file : move.files) {
        text += content::to_utf8(file.filename()) + '\n';
    }
    return !make_file(note_of(move.dir), bytes_of(text));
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
    (void)flush_folder(note_of(dir).parent_path());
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

// Gives the file another place on the same disk, never over one that is there, whoever made it and when. A scanner that
// reads it lets go within moments; `until` is one wait for all files of a deletion.
bool move_file(const fs::path& from, const fs::path& to, Clock::time_point until) {
    for (;;) {
        std::error_code ec;
        if (move_to_free_name(from, to, ec)) {
            return true;
        }
        if (!ec) {
            return false;  // the place is taken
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

// Puts the moved files back, the last one first, so that no save ever stands there without its companion. The note goes
// last; false = it stays, and the next look goes on.
bool put_back(Move& move) {
    const auto until = Clock::now() + kPatience;
    std::error_code ec;
    for (; move.moved > 0; --move.moved) {
        const fs::path& file = move.files[move.moved - 1];
        const fs::path now = move.into / file.filename();
        if (fs::exists(now, ec) && !move_file(now, file, until)) {  // one that is back already is no fault
            return false;
        }
    }
    if (drop_note(move.dir)) {
        drop_empty(move.into);
    }
    return true;
}

// The save among the names of a note that a companion file belongs to; any other name is its own. In any letter case:
// a companion can be written otherwise than its save (#2244).
fs::path owner_of(const fs::path& name, const std::vector<std::string>& lines) {
    const auto plain = [](const fs::path& p) { return content::to_upper_ascii(content::to_utf8(p)); };
    for (const std::string& line : lines) {
        if (line.empty()) {
            continue;
        }
        const fs::path companion = save::own_sidecar_path(content::from_utf8(line)).filename();
        fs::path before = companion;
        before += ".old";
        if (plain(name) == plain(companion) || plain(name) == plain(before)) {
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
    out.free = drop_note(dir);  // no note of ours: nothing has moved by it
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

bool stands_in(const fs::path& dir, const fs::path& file) {
    return !dir.empty() && dir / file.filename() == file;
}

Deletion delete_saves(const fs::path& dir, std::span<const SaveToDelete> saves) {
    using Result = Deletion::Result;
    // No other program of this login writes there between this look and the last move.
    const FolderLock lock(dir);
    if (lock.busy()) {
        return {.result = Result::busy, .file = dir};
    }
    if (!undo_in(dir).free) {
        return {.result = Result::held, .file = note_of(dir)};
    }
    const auto until = Clock::now() + kPatience;
    std::error_code ec;
    for (const SaveToDelete& save : saves) {
        if (!stands_in(dir, save.file) || !fs::is_regular_file(save.file, ec) ||
            stamp_of_save(save.file) != save.stamp) {
            return {.result = Result::changed, .file = save.file};
        }
        if (is_held(save.file, until)) {
            return {.result = Result::held, .file = save.file};
        }
    }
    Move move{.dir = dir};
    const auto take = [&move](fs::path file) {
        if (std::ranges::find(move.files, file) == move.files.end()) {  // two saves can have one companion (#2244)
            move.files.push_back(std::move(file));
        }
    };
    for (const SaveToDelete& save : saves) {
        if (!save::settle_sidecar(save.file).in_place) {
            return {.result = Result::held, .file = save.file};
        }
        take(save.file);
        for (fs::path& beside : save::files_beside(save.file)) {
            if (is_held(beside, until)) {
                return {.result = Result::held, .file = std::move(beside)};
            }
            take(std::move(beside));
        }
    }

    Deletion out;
    move.into = make_folder(dir);
    if (move.into.empty() || !write_note(move)) {
        if (!move.into.empty()) {
            drop_empty(move.into);
        }
        OPENMOO2_LOG_WARN("app", "nothing deleted in {}: no folder or no note for it", log::path_str(dir));
        return {.result = Result::no_folder, .file = dir / kDeletedFolder};
    }
    const auto all_moved = [&] {
        for (const fs::path& file : move.files) {
            if (!move_file(file, move.into / file.filename(), until)) {
                out = {.result = fs::exists(file, ec) ? Result::held : Result::changed, .file = file};
                return false;
            }
            ++move.moved;
            if (listener != nullptr && !listener->goes_on(file)) {
                out.result = Result::stopped;
                return false;
            }
        }
        // Another computer with the same folder may have taken this for a deletion that was broken off.
        for (const fs::path& file : move.files) {
            if (!fs::exists(move.into / file.filename(), ec)) {
                out = {.result = Result::changed, .file = file};
                return false;
            }
        }
        (void)flush_folder(move.into);
        (void)flush_folder(dir);
        // From here on the deletion counts: one step for all of it.
        if (!drop_note(dir)) {
            out = {.result = Result::held, .file = note_of(dir)};
            return false;
        }
        return true;
    };
    if (all_moved()) {
        OPENMOO2_LOG_INFO("app", "{} files of deleted saves are in {} now", move.moved, log::path_str(move.into));
        out.folder = move.into;
        return out;
    }
    if (out.result != Result::stopped && !put_back(move)) {
        out.result = Result::torn;
        out.folder = move.into;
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
