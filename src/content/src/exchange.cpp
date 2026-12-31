// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The exchange of an earlier import for a new one (exchange.hpp): there, back, and what a start makes of either.
#include "exchange.hpp"

#include <algorithm>
#include <atomic>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/folder_lock.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::content {
namespace fs = std::filesystem;
namespace {

using Clock = std::chrono::steady_clock;

// Whom a test asks before each step (ExchangeSteps); null = nobody.
std::atomic<const ExchangeSteps::May*> before_each_step{nullptr};

// Whether a step may be tried; false only in a test.
bool may(const fs::path& from, const fs::path& to) {
    const auto* const ask = before_each_step.load();
    return ask == nullptr || (*ask)(from, to);
}

// What lies where in a data folder.
struct Places {
    explicit Places(const fs::path& dir)
        : data(dir),
          stage(dir / std::string(kStagedFolder)),
          old(dir / std::string(kReplacedFolder)),
          list(dir / std::string(kManifestName)),
          new_list(stage / std::string(kManifestName)),
          journal(stage / std::string(kExchangeName)),
          way_back(stage / std::string(kWayBackName)) {}
    fs::path data;
    fs::path stage;
    fs::path old;
    fs::path list;
    fs::path new_list;  // there = the exchange goes forward
    fs::path journal;   // the files that the earlier game never had
    fs::path way_back;  // the same file under this name = the exchange goes back, whatever else is there
};

bool is_file(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

// The files of a folder by name, without what lies deeper; none when it is not there.
std::vector<std::string> files_in(const fs::path& folder) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (is_file(it->path())) {
            out.push_back(to_utf8(it->path().filename()));
        }
    }
    std::ranges::sort(out);
    return out;
}

// Removes one file, with the same patience as a move.
void remove_file(const fs::path& p, Clock::time_point until = Clock::now() + kPatience) {
    std::error_code ec = std::make_error_code(std::errc::text_file_busy);
    if (may(p, {})) {
        do {
            ec.clear();
            fs::remove(p, ec);
            if (!ec) {
                return;
            }
        } while (wait_for_next_try(until));
    }
    throw ImportError("io-error", std::format("cannot remove '{}': {}", to_utf8(p), ec.message()), "cannot-remove",
                      {to_utf8(p), ec.message()});
}

// Removes a folder that nobody needs any more. What another program holds stays for the next start.
void remove_folder(const fs::path& folder) {
    try {
        for (const std::string& name : files_in(folder)) {
            remove_file(folder / name);
        }
        std::error_code ec;
        fs::remove_all(folder, ec);
    } catch (const ImportError& e) {
        OPENMOO2_LOG_WARN("content", "'{}' stays for now: {}", log::path_str(folder), log::untrusted(e.what()));
    }
}

// The new files that no earlier one makes room for: written down before the first file moves.
constexpr std::string_view kNewFile = "new: ";
// `list`: the new list as it is written next; its sum stands here, so that a list changed since is found (#2714).
constexpr std::string_view kListSum = "list: ";
void write_journal(const Places& at, const std::set<std::string>& only_new, std::string_view list = {}) {
    std::string text =
        "OpenMOO2 exchanges the game data beside this folder. These files are new, the game before had none:\n";
    for (const std::string& name : only_new) {
        text += std::format("{}{}\n", kNewFile, name);
    }
    if (!list.empty()) {
        text += std::format("{}{}\n", kListSum, sha256_hex(list));
    }
    write_atomically(at.journal, text);
}

std::vector<std::string> read_journal(const fs::path& file) {
    constexpr std::uint64_t kMostBytes = 1ULL * 1024 * 1024;
    const auto text = read_file_text(file, kMostBytes, kPatience);
    if (!text) {
        throw ImportError("io-error", std::format("'{}': {}", to_utf8(file), text.error().text()), "manifest-held",
                          {to_utf8(file)});
    }
    std::vector<std::string> out;
    std::istringstream lines(*text);
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with(kNewFile) && line.ends_with(".LBX") && line.find_first_of("/\\") == std::string::npos) {
            out.push_back(line.substr(kNewFile.size()));
        }
    }
    return out;
}

// Puts everything back: the new files into the waiting folder, the old ones to their places. A file that is held stays
// where it is, and the others go on. Returns the first fault; without one the exchange has never been.
std::optional<ImportError> go_back(const Places& at) {
    // Whoever held one file may hold others: some patience, once for all of them.
    const auto until = Clock::now() + 5 * kPatience;
    std::optional<ImportError> fault;
    const auto step = [&fault](const auto& work) {
        try {
            work();
            return true;
        } catch (const ImportError& e) {
            OPENMOO2_LOG_WARN("content", "a file did not go back: {}", log::untrusted(e.what()));
            if (!fault) {
                fault = e;
            }
            return false;
        }
    };
    for (const std::string& name : files_in(at.old)) {
        const fs::path place = at.data / name;
        if (is_file(place) && is_file(at.stage / name)) {
            continue;  // its exchange has not begun: a leftover of an older version, for tidy_old()
        }
        if (!is_file(place) || step([&] { move_file(place, at.stage / name, until); })) {
            step([&] { move_file(at.old / name, place, until); });
        }
    }
    const fs::path& journal = is_file(at.way_back) ? at.way_back : at.journal;
    if (is_file(journal)) {
        step([&] {
            for (const std::string& name : read_journal(journal)) {
                if (is_file(at.data / name) && !is_file(at.stage / name)) {
                    step([&] { move_file(at.data / name, at.stage / name, until); });
                }
            }
        });
    }
    if (!fault) {
        (void)flush_folder(at.data);  // the names of before; what the files hold was never touched
        (void)flush_folder(at.stage);
        // The list first: with the other file alone there is nothing left to do, with the list alone it would go
        // forward.
        step([&] {
            remove_file(at.new_list, until);
            remove_file(at.way_back, until);
            remove_file(at.journal, until);
        });
        std::error_code ec;
        fs::remove(at.old, ec);  // only when it is empty
    }
    return fault;
}

// From now on the exchange goes back, also after the end of the program: that is one rename. When not even that works,
// the next start goes forward, unless everything is back by then.
std::optional<ImportError> turn_back(const Places& at) {
    try {
        if (!is_file(at.journal)) {
            write_journal(at, {});
        }
        move_file(at.journal, at.way_back);
    } catch (const ImportError& e) {
        OPENMOO2_LOG_WARN("content", "the exchange cannot be turned: {}", log::untrusted(e.what()));
    }
    return go_back(at);
}

// The list of the data; nothing when it is damaged: then it says nothing about any file.
std::optional<Manifest> list_of(const Places& at) {
    try {
        return read_manifest(at.data);
    } catch (const ImportError& e) {
        if (e.key() == "manifest-held") {
            throw;  // it is there (#1529)
        }
        OPENMOO2_LOG_DEBUG("content", "no list that can be read: {}", log::untrusted(e.what()));
        return std::nullopt;
    }
}

// Whether the list is the one whose sum the journal has. A journal of a version before says nothing about it. One that
// cannot be read now ends the attempt: without it a damaged list could cost a file its last copy.
bool sum_fits(const fs::path& journal, const fs::path& list) {
    constexpr std::uint64_t kMostBytes = 1ULL * 1024 * 1024;
    const auto text = read_file_text(journal, kMostBytes, kPatience);
    if (!text) {
        throw ImportError("io-error", std::format("'{}': {}", to_utf8(journal), text.error().text()), "manifest-held",
                          {to_utf8(journal)});
    }
    std::istringstream lines(*text);
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with(kListSum)) {
            return hash_file(list) == line.substr(kListSum.size());
        }
    }
    return true;
}

// The list of the waiting game. One that names nothing is none: with it every file of the earlier game would be one too
// many (#2714).
Manifest waiting_list(const Places& at) {
    Manifest list = read_manifest(at.stage);
    const std::string path = to_utf8(at.new_list);
    if (listed_files(list).empty()) {
        throw ImportError("bad-manifest", std::format("'{}' names no file of the game", path), "bad-manifest", {path});
    }
    if (is_file(at.journal) && !sum_fits(at.journal, at.new_list)) {
        throw ImportError("bad-manifest", std::format("'{}' is not the list that was written", path), "bad-manifest",
                          {path});
    }
    return list;
}

// A version that wrote no journal has begun the exchange: what lies where says which files are new.
void write_missing_journal(const Places& at) {
    if (is_file(at.journal)) {
        return;
    }
    const std::optional<Manifest> list = list_of(at);
    const std::set<std::string> before = list ? listed_files(*list) : std::set<std::string>{};
    std::set<std::string> only_new;
    for (const std::string& name : listed_files(waiting_list(at))) {
        const bool waits = is_file(at.stage / name);
        if (!is_file(at.old / name) && waits != is_file(at.data / name) &&
            (waits || (list && !before.contains(name)))) {
            only_new.insert(name);
        }
    }
    write_journal(at, only_new);
}

// The disk has the files `names` of the data folder, whoever wrote them, and the folders know where all files are now.
// Throws when it could not take them: then nothing may be removed.
void put_on_disk(const Places& at, const std::set<std::string>& names) {
    const auto need = [](bool taken, const fs::path& p) {
        if (!taken) {
            throw ImportError("io-error", std::format("cannot write '{}'", to_utf8(p)), "cannot-write", {to_utf8(p)});
        }
    };
    for (const std::string& name : names) {
        need(flush_to_disk(at.data / name), at.data / name);
    }
    for (const fs::path* const folder : {&at.stage, &at.old, &at.data}) {
        need(flush_folder(*folder), *folder);
    }
}

// Moves what is still to move; the new list last, and with it the new game counts. Goes on wherever it was broken off.
// The earlier files go only when the disk has the new ones: until then a power failure costs neither game. `staged` are
// the names the import has just put into the waiting folder; one that is gone since ends the exchange.
std::size_t go_forward(const Places& at, const std::set<std::string>& staged = {}) {
    const Manifest incoming = waiting_list(at);
    const std::set<std::string> now = listed_files(incoming);
    const std::optional<Manifest> list = list_of(at);  // held: nothing has moved in this call
    const std::set<std::string> before = list ? listed_files(*list) : std::set<std::string>{};
    std::size_t gone = 0;
    try {
        std::error_code ec;
        fs::create_directories(at.old, ec);  // the first move says why it is not there
        put_on_disk(at, {});                 // the waiting files, their list and the journal have their names
        for (const std::string& name : now) {
            if (!is_file(at.stage / name) && !staged.contains(name)) {
                continue;  // it was right already, or it has its place
            }
            if (fs::exists(at.data / name)) {
                move_file(at.data / name, at.old / name);
            }
            move_file(at.stage / name, at.data / name);
        }
        for (const std::string& name : before) {
            if (!now.contains(name) && fs::exists(at.data / name)) {
                move_file(at.data / name, at.old / name);
                ++gone;
            }
        }
        put_on_disk(at, now);
        // A copy may have changed while the others were being written.
        for (const ManifestFile& f : incoming.files) {
            if (now.contains(f.name) && !file_is(at.data / f.name, f.size, f.sha256)) {
                const auto path = to_utf8(at.data / f.name);
                throw ImportError("verify-failed", std::format("The imported file '{}' is damaged.", path),
                                  "imported-file-damaged", {path});
            }
        }
        move_file(at.new_list, at.list);
    } catch (const std::exception& e) {
        OPENMOO2_LOG_WARN("content", "the new data could not take its place, the old one goes back: {}",
                          log::untrusted(e.what()));
        (void)turn_back(at);
        throw;
    }
    try {
        put_on_disk(at, {std::string(kManifestName)});
    } catch (const ImportError& e) {  // the new game counts already; the next start looks at it before it tidies up
        OPENMOO2_LOG_WARN("content", "the earlier files stay for now: {}", log::untrusted(e.what()));
        return gone;
    }
    // The old files first: without them and without a list the waiting folder means nothing.
    remove_folder(at.old);
    remove_folder(at.stage);
    return gone;
}

// Whether the list wants the file `name` that was put aside, because the one in its place is another or gone.
bool wanted(const Places& at, const Manifest& list, const std::string& name) {
    const auto entry = std::ranges::find(list.files, name, &ManifestFile::name);
    return entry != list.files.end() && !file_is(at.data / name, entry->size, entry->sha256) &&
           file_is(at.old / name, entry->size, entry->sha256);
}

bool all_right(const Places& at, const Manifest& list) {
    return std::ranges::all_of(list.files,
                               [&](const ManifestFile& f) { return file_is(at.data / f.name, f.size, f.sha256); });
}

// Files that were put aside while no exchange is going on: the ended one could not remove them (#1530), or an older
// version could not put them back. What the list wants goes to its place. The rest goes when the game is complete
// without it, else it stays, for it may be the last copy; only an import (`make_room`) does without.
void tidy_old(const Places& at, const Manifest& list, bool make_room) {
    const std::vector<std::string> names = files_in(at.old);
    if (!names.empty()) {
        std::vector<std::string> others;
        for (const std::string& name : names) {
            if (!wanted(at, list, name)) {
                others.push_back(name);
                continue;
            }
            if (is_file(at.data / name)) {
                std::error_code ec;
                fs::create_directories(at.stage, ec);
                move_file(at.data / name, at.stage / name);
            }
            move_file(at.old / name, at.data / name);
            OPENMOO2_LOG_INFO("content", "{} of the earlier import is back in its place", log::untrusted(name));
        }
        if (!others.empty() && (make_room || all_right(at, list))) {
            std::set<std::string> game = listed_files(list);  // the program may have ended before the disk had it
            game.insert(std::string(kManifestName));
            put_on_disk(at, game);
            for (const std::string& name : others) {
                remove_file(at.old / name);
            }
        }
    }
    std::error_code ec;
    fs::remove(at.old, ec);  // only when it is empty
}

// The mark of an unfinished import beside a list: the program ended between the two, when everything is there.
void drop_old_mark(const Places& at, const Manifest& list) {
    const fs::path mark = at.data / std::string(kUnfinishedName);
    if (is_file(mark) && all_right(at, list)) {
        remove_file(mark);
    }
}

// Whether every file of the waiting list is there and right, waiting or in its place already. The program that wrote
// them may have ended with a power failure, which can leave a name without its content, and a virus scanner may have
// taken one away. Reads all of them, so only a broken-off exchange asks. What cannot be read is not proven either.
bool new_game_there(const Places& at) {
    const Manifest list = waiting_list(at);
    const std::set<std::string> names = listed_files(list);
    const auto until = Clock::now() + 5 * kPatience;
    return std::ranges::all_of(list.files, [&](const ManifestFile& f) {
        if (!names.contains(f.name)) {
            return true;
        }
        const fs::path waits = at.stage / f.name;
        const fs::path file = is_file(waits) ? waits : at.data / f.name;
        for (;;) {
            try {
                if (file_is(file, f.size, f.sha256)) {
                    return true;
                }
                OPENMOO2_LOG_WARN("content", "'{}' of the new game is gone or damaged", log::path_str(file));
                return false;
            } catch (const ImportError& e) {
                if (!wait_for_next_try(until)) {
                    OPENMOO2_LOG_WARN("content", "a file of the new game: {}", log::untrusted(e.what()));
                    return false;
                }
            }
        }
    });
}

// An older version left files waiting that the list wants, and then began another exchange, which has not come to them
// yet: the file in their place is of neither game. They go back first, or either way would cost the last copy.
void put_back_waiting(const Places& at) {
    const std::vector<std::string> names = files_in(at.old);
    const std::optional<Manifest> list = names.empty() ? std::nullopt : list_of(at);
    if (!list) {
        return;
    }
    for (const std::string& name : names) {
        if (is_file(at.data / name) && is_file(at.stage / name) && wanted(at, *list, name)) {
            move_file(at.old / name, at.data / name);
        }
    }
}

// Brings to its end whatever is there. True when an exchange went forward. Throws at a file that is held.
bool settle(const Places& at, bool make_room) {
    bool forward = false;
    if (is_file(at.way_back)) {
        OPENMOO2_LOG_INFO("content", "files of the earlier import in {} still go back", log::path_str(at.data));
        if (const auto fault = go_back(at)) {
            throw *fault;
        }
    } else if (is_file(at.new_list)) {
        OPENMOO2_LOG_INFO("content", "an exchange of the data in {} was broken off: finishing it",
                          log::path_str(at.data));
        put_back_waiting(at);
        try {
            (void)waiting_list(at);
            forward = true;
        } catch (const ImportError& e) {
            if (e.key() == "manifest-held") {
                throw;  // the next start goes on with it (#1113)
            }
            // Not written by an import that got this far: the old data stays.
            OPENMOO2_LOG_WARN("content", "the waiting import is not usable: {}", log::untrusted(e.what()));
        }
        if (forward) {
            write_missing_journal(at);
            forward = new_game_there(at);
        }
        if (forward) {
            (void)go_forward(at);
        } else if (const auto fault = turn_back(at)) {
            throw *fault;
        }
    }
    if (const std::optional<Manifest> list = list_of(at)) {
        tidy_old(at, *list, make_room);
        drop_old_mark(at, *list);
    }
    return forward;
}

// Whether there is anything for settle() to do: a start with a sound folder waits for nobody.
bool something_left(const Places& at) {
    std::error_code ec;
    return is_file(at.way_back) || is_file(at.new_list) || fs::exists(at.old, ec) ||
           (is_file(at.list) && is_file(at.data / std::string(kUnfinishedName)));
}

}  // namespace

ExchangeSteps::ExchangeSteps(May may) : may_(std::move(may)) {
    before_each_step.store(&may_);
}
ExchangeSteps::~ExchangeSteps() {
    before_each_step.store(nullptr);
}

void move_file(const fs::path& from, const fs::path& to, Clock::time_point until) {
    std::error_code ec = std::make_error_code(std::errc::text_file_busy);
    if (may(from, to)) {
        do {
            ec.clear();
            fs::rename(from, to, ec);
            if (!ec) {
                return;
            }
        } while (wait_for_next_try(until));
    }
    throw ImportError("io-error",
                      std::format("cannot rename '{}' to '{}': {}", to_utf8(from), to_utf8(to), ec.message()),
                      "cannot-rename", {to_utf8(from), to_utf8(to), ec.message()});
}

fs::path with_part(fs::path target) {
    target += ".part";
    return target;
}

void write_atomically(const fs::path& target, const std::string& text) {
    const fs::path tmp = with_part(target);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        if (!out) {
            throw ImportError("io-error", std::format("cannot write '{}'", to_utf8(tmp)), "cannot-write",
                              {to_utf8(tmp)});
        }
    }
    if (!flush_to_disk(tmp)) {
        throw ImportError("io-error", std::format("cannot write '{}'", to_utf8(tmp)), "cannot-write", {to_utf8(tmp)});
    }
    move_file(tmp, target);
    (void)flush_folder(target.parent_path());
    OPENMOO2_LOG_DEBUG("content", "wrote {} ({} bytes)", log::path_str(target), text.size());
}

bool file_is(const fs::path& p, std::uint64_t size, const std::string& sha) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) != size) {
        return false;
    }
    return hash_file(p) == sha;
}

std::set<std::string> listed_files(const Manifest& m) {
    std::set<std::string> out;
    for (const ManifestFile& f : m.files) {
        if (f.name.find_first_of("/\\:") == std::string::npos && f.name.ends_with(".LBX")) {
            out.insert(f.name);
        }
    }
    return out;
}

void settle_data(const fs::path& dir) {
    if (const Places at(dir); something_left(at)) {
        (void)settle(at, true);
    }
}

std::size_t exchange_data(const fs::path& dir, const std::string& list, const std::set<std::string>& staged) {
    const Places at(dir);
    std::set<std::string> only_new;
    for (const std::string& name : files_in(at.stage)) {
        std::error_code ec;
        if (!fs::exists(at.data / name, ec)) {
            only_new.insert(name);
        }
    }
    write_journal(at, only_new, list);
    write_atomically(at.new_list, list);  // from here on it goes forward
    try {
        return go_forward(at, staged);
    } catch (const ImportError& e) {
        if (e.key() == "manifest-held") {  // nothing has moved; as after every failure nothing goes on by itself
            (void)turn_back(at);
        }
        throw;
    }
}

bool finish_staged_import(const fs::path& data_dir) {
    const Places at(data_dir);
    if (!something_left(at)) {
        return false;
    }
    // The other program is through with it soon: it moves files, and it waits for held ones a few seconds only.
    const FolderLock lock(data_dir, std::chrono::seconds(10));
    if (lock.busy()) {
        OPENMOO2_LOG_WARN("content", "another program is changing the data in {}", log::path_str(data_dir));
        return false;
    }
    try {
        return settle(at, false);
    } catch (const ImportError& e) {
        OPENMOO2_LOG_WARN("content", "the exchange of the data waits: {}", log::untrusted(e.what()));
        return false;
    }
}

bool earlier_files_wait(const fs::path& data_dir) {
    const Places at(data_dir);
    const std::vector<std::string> names = files_in(at.old);
    if (!is_file(at.list)) {
        return false;
    }
    try {
        const bool back = is_file(at.way_back);
        if (back || is_file(at.new_list)) {
            if (!names.empty()) {
                return true;
            }
            // Even one extra archive can change which language the game uses.
            return std::ranges::any_of(read_journal(back ? at.way_back : at.journal), [&](const std::string& name) {
                return is_file(at.data / name) && !is_file(at.stage / name);
            });
        }
        if (names.empty()) {
            return false;
        }
        const std::optional<Manifest> list = list_of(at);
        return list && std::ranges::any_of(names, [&](const std::string& name) { return wanted(at, *list, name); });
    } catch (const ImportError& e) {
        OPENMOO2_LOG_WARN("content", "cannot tell whether the data are whole: {}", log::untrusted(e.what()));
        return true;
    }
}

}  // namespace openmoo2::content
