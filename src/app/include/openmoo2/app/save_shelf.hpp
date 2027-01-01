// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The saves of one place for the Remake's page LOAD (#1800, docs/design/load-page.md): which files belong to it, in
// what order, and what is in them; and what a folder of the computer holds. All of it runs beside the picture (Errand),
// reads only and remembers what was read, so the page opens at once with hundreds of saves, too. One exception: a
// deletion that the end of the program broke off is put back first (deleted_saves.hpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/deleted_saves.hpp"
#include "openmoo2/app/errand.hpp"
#include "openmoo2/app/playthrough_names.hpp"
#include "openmoo2/app/save_slots.hpp"

namespace openmoo2::app {

// Where saves can come from.
enum class SavePlace : std::uint8_t {
    current,   // the player's own folder: slots, quick and automatic saves
    backups,   // there, too: what the program has kept (kept_games.hpp), and the .backup files
    original,  // the slots of the original game
    folder,    // any folder the player has chosen
};
// The folders behind the places, copied so that a thread can hold them.
struct SaveFolders {
    std::filesystem::path own{};
    std::filesystem::path automatic{};  // --auto-save-dir, else empty
    std::vector<std::filesystem::path> original{};
    std::filesystem::path chosen{};
};

// What tells a game from the others on the page with the playthroughs (#1802).
struct GameHead {
    // A star on the map; `own`: with a colony of the player, never in a game of several people.
    struct Star {
        std::uint16_t x = 0, y = 0;
        std::uint8_t colour = 0;
        bool own = false;
    };
    GameIdentity game{};  // empty = it is no game this program can read
    std::vector<Star> stars{};
    std::uint8_t difficulty = 0;
    int people = 0;  // humans in it, also those who are beaten
    // Of the only human, else 0: they would tell one player about another (#572).
    int met = 0, colonies = 0, systems = 0;
    std::array<std::string, 2> campaign{};  // title of the campaign, by Language, UTF-8
    // A game of several people whose save is called after one of them, as the original does it: "<ruler>, <race>, ...".
    bool named_after_one = false;
};

// What is known of a save.
struct ReadSave {
    SaveSlot slot{};
    SaveListKind kind = SaveListKind::others;
    std::array<std::string, 2> map_words{};  // of a campaign, by Language: "map 2, <title>", UTF-8
    GameHead head{};
    std::filesystem::file_time_type written{};
    SaveStamp stamp{};  // of the files as they were read
};

// What was read since the program started. A file is read again when its size or its time is another one, or those of
// its companion file; one that another program holds, or that was written a moment ago, is never remembered.
class SaveHeads {
public:
    // `names`: the language of the open data, for the names of saves of another one (names_shown).
    explicit SaveHeads(std::optional<DataLanguage> names = std::nullopt) : names_(names) {}
    [[nodiscard]] ReadSave read(const std::filesystem::path& file);
    // For tests: called before a file is read, as if the drive took its time.
    void set_delay(std::function<void()> delay) { delay_ = std::move(delay); }
    [[nodiscard]] std::size_t files_read() const;  // for tests: how many were really opened

private:
    std::optional<DataLanguage> names_{};
    mutable std::mutex mutex_{};
    std::map<std::filesystem::path, std::pair<SaveStamp, ReadSave>> known_{};
    std::size_t read_ = 0;
    std::function<void()> delay_{};
};

// The saves of a place as they are read: the one written last first, always, so a list only grows at its end.
struct Shelf {
    enum class Trouble : std::uint8_t { none, unreadable, missing, too_long };
    std::vector<ReadSave> saves{};
    PlaythroughNames names{};  // that the player has given, from his own folder, whatever place this is
    std::size_t files = 0;     // so many there are to read
    std::size_t left_out = 0;  // of a folder with very many saves: older ones that are not shown
    std::size_t too_long = 0;  // saves whose own path is too long to open: not shown (#2094)
    Trouble trouble = Trouble::none;
};
inline constexpr std::size_t kMostShelfSaves = 1000;
// current: the slots, the older files of slots with both formats and all others of the own folder. backups: the kept
// games and the .backup files. original: its slots. folder: every save in it. Files of the same time keep this order.
[[nodiscard]] Errand<Shelf> read_shelf(SavePlace place, SaveFolders folders, std::shared_ptr<SaveHeads> heads);

// What a folder holds: its folders and its saves by name, nothing else.
struct FolderContent {
    std::filesystem::path path{};  // the one that was read: when the wanted one is gone, the next above it
    std::vector<std::filesystem::path> folders{};
    std::vector<std::filesystem::path> saves{};
    std::size_t seen = 0;   // entries looked at so far
    bool left_out = false;  // there is more than a list can show
    Shelf::Trouble trouble = Shelf::Trouble::none;
};
inline constexpr std::size_t kMostFolderLines = 5000;  // folders, and as many saves
// `nearest`: a folder that is not there gives way to the nearest one above it that is.
[[nodiscard]] Errand<FolderContent> read_folder(std::filesystem::path folder, bool nearest);

// For tests only: as long as one lives, every list of a folder made here breaks off after so many entries, as when a
// drive goes in the middle.
class ListBreaksOff {
public:
    explicit ListBreaksOff(int entries) noexcept;
    ~ListBreaksOff();
    ListBreaksOff(const ListBreaksOff&) = delete;
    ListBreaksOff& operator=(const ListBreaksOff&) = delete;
    ListBreaksOff(ListBreaksOff&&) = delete;
    ListBreaksOff& operator=(ListBreaksOff&&) = delete;
};

// Whether a name is that of a save, or of a copy of one the program has kept beside it.
[[nodiscard]] bool named_like_a_save(const std::filesystem::path& file);

}  // namespace openmoo2::app
