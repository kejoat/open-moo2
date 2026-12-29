// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The saves of a place and the folders of the computer, read beside the picture (save_shelf.hpp, errand.hpp).
#include "openmoo2/app/save_shelf.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <format>
#include <optional>
#include <system_error>
#include <utility>

#include "campaign_boxes.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/kept_games.hpp"
#include "openmoo2/content/computer_places.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/player_marks.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/sim/empire_fields.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;

// ---- errands ------------------------------------------------------------------------------------------------------

namespace {

// Never destroyed: a thread may end after everything else has.
struct Running {
    std::mutex mutex{};
    std::condition_variable less{};
    int count = 0;
};
Running& running() {
    static auto* const the = new Running;  // NOLINT(cppcoreguidelines-owning-memory)
    return *the;
}

}  // namespace

namespace detail {

void errand_begins() noexcept {
    const std::scoped_lock lock(running().mutex);
    ++running().count;
}

void errand_ends() noexcept {
    {
        const std::scoped_lock lock(running().mutex);
        --running().count;
    }
    running().less.notify_all();
}

}  // namespace detail

bool wait_for_errands(std::chrono::milliseconds most) noexcept {
    std::unique_lock lock(running().mutex);
    return running().less.wait_for(lock, most, [] { return running().count == 0; });
}

// ---- what was read ------------------------------------------------------------------------------------------------

SaveHeads::Stamp SaveHeads::stamp_of(const fs::path& file) {
    Stamp out;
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
    const fs::path companion = save::sidecar_path(file);
    out.size = size(file);
    out.time = time(file);
    out.companion_size = size(companion);
    out.companion_time = time(companion);
    return out;
}

// What the page with the playthroughs shows of a game.
static GameHead head_of(const save::LoadedSave& loaded) {
    const save::SaveFile& s = loaded.save;
    GameHead out;
    out.game = game_identity(s, loaded.sidecar ? &*loaded.sidecar : nullptr);
    if (s.header.raw.size() > save::kDifficultyOffset) {
        out.difficulty = s.header.raw[save::kDifficultyOffset];
    }
    const std::size_t empires = std::min<std::size_t>(s.player_count, s.players.size());
    std::optional<std::size_t> human;
    for (std::size_t e = 0; e < empires; ++e) {
        if (s.players[e].raw[save::kSeatControlOffset] == save::kHumanControl) {
            ++out.people;
            human = human.value_or(e);
        }
    }
    const std::size_t count = std::min<std::size_t>(s.star_count, s.stars.size());
    out.stars.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        out.stars.push_back({.x = s.stars[i].x, .y = s.stars[i].y, .colour = s.stars[i].color});
    }
    if (out.people > 1 || save::game_mode(s) != save::GameMode::single) {
        for (std::size_t e = 0; e < empires; ++e) {
            const std::string start =
                std::format("{}, {}", s.players[e].leader, s.players[e].race).substr(0, kNameLength);
            out.named_after_one =
                out.named_after_one || (!s.players[e].leader.empty() && s.header.description.starts_with(start));
        }
        return out;
    }
    const std::size_t me = human.value_or(0);
    for (const save::Colony& c : s.colonies) {
        if (!c.used() || c.owner != me || c.planet >= s.planets.size() || c.planet >= s.planet_count) {
            continue;
        }
        out.colonies += c.raw[save::kColonyOutpostOffset] == 0 ? 1 : 0;
        if (const std::size_t star = s.planets[c.planet].star; star < count) {
            out.stars[star].own = true;
        }
    }
    out.systems = static_cast<int>(std::ranges::count(out.stars, true, &GameHead::Star::own));
    for (std::size_t e = 0; e < empires && me < empires; ++e) {
        out.met += e != me && sim::empire_u8(s.players[me].raw, save::kPlayerContactOffset, e) != 0 ? 1 : 0;
    }
    return out;
}

ReadSave SaveHeads::read(const fs::path& file) {
    // A file written again within the same tick of the clock keeps its time: only what is older is remembered.
    constexpr auto kYoung = std::chrono::seconds(3);
    constexpr std::size_t kMostKnown = 4000;
    if (delay_) {
        delay_();
    }
    const Stamp stamp = stamp_of(file);
    {
        const std::scoped_lock lock(mutex_);
        if (const auto known = known_.find(file); known != known_.end() && known->second.first == stamp) {
            return known->second.second;
        }
        ++read_;
    }
    ReadSave out;
    std::optional<save::LoadedSave> loaded;
    out.slot = read_save_slot(file, 0, names_, &loaded);
    out.written = stamp.time;
    if (loaded) {
        out.head = head_of(*loaded);
    }
    if (loaded && out.slot.campaign) {
        for (const Language language : {Language::english, Language::german}) {
            const auto which = static_cast<std::size_t>(language);
            Session words;  // only its language counts
            words.language = language;
            out.map_words.at(which) = saved_map_words(words, *loaded, &out.head.campaign.at(which));
        }
    }
    const auto now = fs::file_time_type::clock::now();
    const bool held = out.slot.state == SlotState::damaged && out.slot.trouble == SaveTrouble::held;
    if (!held && out.slot.state != SlotState::empty && stamp.time < now - kYoung &&
        stamp.companion_time < now - kYoung && stamp == stamp_of(file)) {
        const std::scoped_lock lock(mutex_);
        if (known_.size() >= kMostKnown) {
            known_.clear();
        }
        known_[file] = {stamp, out};
    }
    return out;
}

std::size_t SaveHeads::files_read() const {
    const std::scoped_lock lock(mutex_);
    return read_;
}

// ---- the files of a place -----------------------------------------------------------------------------------------

namespace {

constexpr std::string_view kOriginalSuffix = ".GAM";

bool is_backup(const fs::path& file) {
    const std::string end = content::to_utf8(file.extension());
    return end == kBackupSuffix || end.starts_with(std::string{kBackupSuffix} + "-");
}

// A file to read, and which slot it is.
struct Wanted {
    fs::path file{};
    SaveListKind kind = SaveListKind::others;
    int number = 0;
    fs::file_time_type written{};
};

std::atomic<int> breaks_after{-1};  // ListBreaksOff; -1 = never

// The next entry of a folder; `seen` = how many were looked at, this one too.
void next_entry(fs::directory_iterator& it, int seen, std::error_code& ec) {
    it.increment(ec);
    if (const int most = breaks_after; !ec && most >= 0 && seen >= most) {
        ec = std::make_error_code(std::errc::io_error);
    }
}

// Why a folder could not be listed. Too long comes first: Windows then says that there is no such folder (#2094).
Shelf::Trouble trouble_of(const fs::path& folder, const std::error_code& ec) {
    if (path_too_long(folder, kShortFolderPath, ec)) {
        return Shelf::Trouble::too_long;
    }
    return ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory ? Shelf::Trouble::missing
                                                                                          : Shelf::Trouble::unreadable;
}

// Why a file of a list has no save any more: none = it alone has gone; else its folder does not tell (#2238).
Shelf::Trouble trouble_behind(const fs::path& file) {
    std::error_code ec;
    if (fs::status(file, ec).type() == fs::file_type::not_found) {
        const fs::directory_iterator look(file.parent_path(), ec);
    }
    return ec ? trouble_of(file.parent_path(), ec) : Shelf::Trouble::none;
}

// The saves of a folder, the newest first, and whether it could be read.
struct Listed {
    std::vector<std::pair<fs::file_time_type, fs::path>> files{};
    Shelf::Trouble trouble = Shelf::Trouble::none;
    std::vector<fs::path> too_long{};  // saves of the folder whose own path is too long to open (#2094)
};
Listed saves_in(const fs::path& dir, const Errand<Shelf>::Room& room) {
    Listed out;
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    if (ec) {
        out.trouble = trouble_of(dir, ec);
        return out;
    }
    int seen = 0;
    for (const fs::directory_iterator end; !ec && it != end && !room.dropped(); next_entry(it, ++seen, ec)) {
        std::error_code one;
        if (named_like_a_save(it->path()) && it->is_regular_file(one) && listed_name(it->path())) {
            // The folder can be short enough to be listed and a file in it too long to be opened.
            if (path_too_long(it->path(), kShortFilePath)) {
                out.too_long.push_back(it->path());
                continue;
            }
            const auto time = it->last_write_time(one);
            out.files.emplace_back(one ? fs::file_time_type::min() : time, it->path());
        }
    }
    if (ec) {  // not read to its end
        out.trouble = trouble_of(dir, ec);
    }
    std::ranges::sort(out.files, std::ranges::greater{});
    return out;
}

// The files that belong to a place.
std::vector<Wanted> files_of_place(SavePlace place, const SaveFolders& folders, Errand<Shelf>::Room& room) {
    std::vector<Wanted> out;
    // The first folder that says too little is told.
    const auto trouble = [&room](Shelf::Trouble t) {
        room.change([t](Shelf& s) { s.trouble = s.trouble == Shelf::Trouble::none ? t : s.trouble; });
    };
    // A folder of the player's own that is missing waits for the first save, but not on a drive that is gone (#2238).
    const auto own_trouble = [&trouble](const fs::path& dir, Shelf::Trouble t) {
        if (t != Shelf::Trouble::missing || !folder_can_be_there(dir)) {
            trouble(t);
        }
    };
    std::error_code ec;
    const auto missing_saves = [&room](std::size_t n) {
        if (n != 0) {
            room.change([n](Shelf& s) { s.too_long += n; });
        }
    };
    if (place == SavePlace::folder) {
        Listed listed = saves_in(folders.chosen, room);
        trouble(listed.trouble);
        missing_saves(listed.too_long.size());
        if (listed.files.size() > kMostShelfSaves) {
            const std::size_t more = listed.files.size() - kMostShelfSaves;
            listed.files.resize(kMostShelfSaves);
            room.change([more](Shelf& s) { s.left_out = more; });
        }
        for (auto& [time, file] : listed.files) {
            out.push_back({std::move(file), SaveListKind::others, 0, {}});
        }
        return out;
    }
    if (place == SavePlace::original) {
        for (const fs::path& dir : folders.original) {
            if (dir.empty() || (!folders.own.empty() && fs::equivalent(dir, folders.own, ec))) {
                continue;
            }
            const auto slots = slot_files(dir, true);
            for (const SlotFiles& slot : slots) {
                if (!slot.first.empty()) {
                    out.push_back({slot.first, SaveListKind::original, slot.number, {}});
                }
            }
            Listed listed = saves_in(dir, room);
            trouble(listed.trouble);
            for (auto& [time, file] : listed.files) {  // the same name in another letter case (#2237)
                if (is_slot_file(file) && !stands_in_slot(slots, file) &&
                    content::to_upper_ascii(content::to_utf8(file.extension())) == kOriginalSuffix) {
                    out.push_back({std::move(file), SaveListKind::others, 0, {}});
                }
            }
        }
        return out;
    }
    std::vector<fs::path> dirs{folders.own};
    if (!folders.automatic.empty() && !fs::equivalent(folders.automatic, folders.own, ec)) {
        dirs.push_back(folders.automatic);
    }
    std::erase(dirs, fs::path{});
    if (place == SavePlace::backups) {
        for (const fs::path& dir : dirs) {
            const Listed listed = saves_in(dir, room);
            own_trouble(dir, listed.trouble);
            missing_saves(static_cast<std::size_t>(std::ranges::count_if(
                listed.too_long, [](const fs::path& file) { return is_backup(file) || is_kept_game(file); })));
            for (fs::path& file : kept_files(dir)) {
                if (!path_too_long(file, kShortFilePath)) {
                    out.push_back({std::move(file), SaveListKind::kept, 0, {}});
                }
            }
        }
        return out;
    }
    std::array<SlotFiles, kSaveSlots> slots;
    if (!folders.own.empty()) {
        std::vector<Wanted> older;
        slots = slot_files(folders.own, false);
        for (const SlotFiles& slot : slots) {
            if (!slot.first.empty()) {
                out.push_back({slot.first, SaveListKind::own, slot.number, {}});
            }
            if (!slot.second.empty()) {
                // Called the older one only when it surely is; else its file name says which one it is (#1853).
                const bool known = written_order(written_at(slot.second), written_at(slot.first)) < 0;
                older.push_back({slot.second,
                                 known ? SaveListKind::own_second : SaveListKind::others,
                                 known ? slot.number : 0,
                                 {}});
            }
        }
        std::ranges::move(older, std::back_inserter(out));
    }
    std::vector<std::pair<fs::file_time_type, fs::path>> rest;
    for (const fs::path& dir : dirs) {
        Listed listed = saves_in(dir, room);
        own_trouble(dir, listed.trouble);
        missing_saves(static_cast<std::size_t>(std::ranges::count_if(
            listed.too_long, [](const fs::path& file) { return !is_backup(file) && !is_kept_game(file); })));
        for (auto& [time, file] : listed.files) {
            if (!is_backup(file) && !is_kept_game(file) && !stands_in_slot(slots, file)) {
                rest.emplace_back(time, std::move(file));
            }
        }
    }
    std::ranges::sort(rest, std::ranges::greater{});
    for (auto& [time, file] : rest) {
        out.push_back({std::move(file), SaveListKind::others, 0, {}});
    }
    // A slot's file of that length is counted above and has no line.
    std::erase_if(out, [](const Wanted& w) { return path_too_long(w.file, kShortFilePath); });
    return out;
}

}  // namespace

ListBreaksOff::ListBreaksOff(int entries) noexcept {
    breaks_after = entries;
}
ListBreaksOff::~ListBreaksOff() {
    breaks_after = -1;
}

bool named_like_a_save(const fs::path& file) {
    const fs::path name = is_backup(file) ? file.stem() : file.filename();
    const std::string end = content::to_upper_ascii(content::to_utf8(name.extension()));
    return end == kOriginalSuffix || end == content::to_upper_ascii(save::kRemakeSuffix);
}

Errand<Shelf> read_shelf(SavePlace place, SaveFolders folders, std::shared_ptr<SaveHeads> heads) {
    OPENMOO2_LOG_DEBUG("app", "saves of place {} are read", static_cast<int>(place));
    return Errand<Shelf>([place, folders = std::move(folders), heads = std::move(heads)](Errand<Shelf>::Room& room) {
        const content::NoDriveBoxes quiet;
        std::vector<Wanted> files = files_of_place(place, folders, room);
        // The newest first, so that the playthroughs come in the order they were played.
        for (Wanted& w : files) {
            std::error_code ec;
            w.written = fs::last_write_time(w.file, ec);
        }
        std::ranges::stable_sort(files, std::ranges::greater{}, &Wanted::written);
        room.change([&](Shelf& s) { s.files = files.size(); });
        std::vector<fs::path> gone;  // folders that went while their files were read: nobody waits for each file again
        for (const Wanted& w : files) {
            if (room.dropped()) {
                return;
            }
            // The original's folder can be listed and a slot in it too long to be opened (#2150); the other places
            // have counted theirs already.
            if (path_too_long(w.file, kShortFilePath)) {
                room.change([](Shelf& s) {
                    --s.files;
                    ++s.too_long;
                });
                continue;
            }
            if (std::ranges::find(gone, w.file.parent_path()) != gone.end()) {
                room.change([](Shelf& s) { --s.files; });
                continue;
            }
            ReadSave save = heads->read(w.file);
            if (save.slot.state == SlotState::empty) {
                if (const Shelf::Trouble t = trouble_behind(w.file); t != Shelf::Trouble::none) {
                    gone.push_back(w.file.parent_path());
                    room.change([t](Shelf& s) { s.trouble = s.trouble == Shelf::Trouble::none ? t : s.trouble; });
                }
            }
            save.kind = w.kind;
            save.slot.number = w.number;
            // A copy of something that was no save already is none of the player's games; a kept one says so.
            const bool shown = place != SavePlace::backups || is_kept_game(w.file) ||
                               save.slot.state == SlotState::ready || save.slot.state == SlotState::network;
            room.change([&](Shelf& s) {
                if (shown && save.slot.state != SlotState::empty) {
                    s.saves.push_back(std::move(save));
                } else {
                    --s.files;
                }
            });
        }
        OPENMOO2_LOG_INFO("app", "list of saves read, nothing loaded: {} files of place {}", files.size(),
                          static_cast<int>(place));
    });
}

// ---- folders ------------------------------------------------------------------------------------------------------

namespace {

// Folders of Windows itself in the root of every drive.
bool of_the_system(const fs::path& folder) {
    const std::string name = content::to_upper_ascii(content::to_utf8(folder.filename()));
    return name.starts_with("$") || name == "SYSTEM VOLUME INFORMATION";
}

// By name without regard to case; those that begin with a point, hidden on Linux, last.
void sort_by_name(std::vector<fs::path>& paths) {
    std::ranges::sort(paths, {}, [](const fs::path& p) {
        std::string name = content::to_upper_ascii(content::to_utf8(p.filename()));
        const bool hidden = name.starts_with(".");
        return std::pair{hidden, std::move(name)};
    });
}

}  // namespace

Errand<FolderContent> read_folder(fs::path folder, bool nearest) {
    OPENMOO2_LOG_DEBUG("app", "folder {} is read", log::path_str(folder));
    return Errand<FolderContent>([folder = std::move(folder), nearest](Errand<FolderContent>::Room& room) {
        const content::NoDriveBoxes quiet;
        FolderContent found;
        std::error_code ec;
        // Without "..", else the folder above it would be itself; the drive is asked, for a link may stand before it.
        found.path =
            std::ranges::find(folder, fs::path{".."}) != folder.end() ? fs::weakly_canonical(folder, ec) : folder;
        if (ec) {
            found.path = folder;
        }
        if (nearest) {
            while (!fs::is_directory(found.path, ec) && found.path.has_relative_path()) {
                found.path = found.path.parent_path();
            }
        }
        fs::directory_iterator it(found.path, ec);
        if (ec) {
            found.trouble = trouble_of(found.path, ec);
        }
        for (const fs::directory_iterator end; !ec && it != end; next_entry(it, static_cast<int>(found.seen), ec)) {
            constexpr std::size_t kTold = 500;  // entries between two signs of life
            if (room.dropped()) {
                return;
            }
            if (++found.seen % kTold == 0) {
                room.change([&found](FolderContent& c) { c.seen = found.seen; });
            }
            std::error_code one;  // a link that leads nowhere, an entry without rights: neither the one nor the other
            const bool save = named_like_a_save(it->path());
            const bool is_folder = it->is_directory(one);
            if (!(is_folder ? !of_the_system(it->path()) : save && it->is_regular_file(one)) ||
                !listed_name(it->path())) {
                continue;
            }
            std::vector<fs::path>& to = is_folder ? found.folders : found.saves;
            if (to.size() < kMostFolderLines) {
                to.push_back(it->path());
            } else {
                found.left_out = true;
            }
        }
        if (ec && found.trouble == Shelf::Trouble::none) {  // not read to its end
            found.trouble = trouble_of(found.path, ec);
        }
        sort_by_name(found.folders);
        sort_by_name(found.saves);
        room.change([&found](FolderContent& c) { c = std::move(found); });
    });
}

}  // namespace openmoo2::app
