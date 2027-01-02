// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Saves the player deletes (#2973, #2976, docs/design/load-page.md "Deleting"): they move into a folder of their own in
// the folder they stood in, all of them or none, and can be loaded from there. Nothing is ever taken out of that folder
// by the program. Remake only; no screens here.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace openmoo2::app {

inline constexpr std::string_view kDeletedFolder = "Deleted";
// Stands in it while files move, and only then: where they go and what they are called.
inline constexpr std::string_view kHalfDeletion = "unfinished.txt";

// Size and time of a save and of its companion file: another one means that somebody has written there since.
struct SaveStamp {
    std::uintmax_t size = 0, companion_size = 0;
    std::filesystem::file_time_type time{}, companion_time{};
    friend bool operator==(const SaveStamp&, const SaveStamp&) = default;
};
[[nodiscard]] SaveStamp stamp_of_save(const std::filesystem::path& save);

// A save that shall go, as it was when the player was asked.
struct SaveToDelete {
    std::filesystem::path file{};
    SaveStamp stamp{};
};

struct Deletion {
    enum class Result : std::uint8_t {
        done,
        changed,    // a save is gone, or another one than the player saw
        held,       // another program has a file of it open
        busy,       // another OpenMOO2 works in the folder
        no_folder,  // the folder for them cannot be made or written to
        torn,       // it failed, and not every file could be put back: `folder` has the rest until the next look
        stopped,    // by a test (AfterEachMove)
    };
    Result result = Result::done;
    std::filesystem::path file{};    // that stood in the way
    std::filesystem::path folder{};  // where the saves are now
};
// Takes these saves of the folder `dir` away with everything that belongs to each (companion files), all or none. One
// folder, one note, one step that makes it count: a save that stands elsewhere is refused.
[[nodiscard]] Deletion delete_saves(const std::filesystem::path& dir, std::span<const SaveToDelete> saves);
// Whether a file stands in this very folder, however its path is written.
[[nodiscard]] bool stands_in(const std::filesystem::path& dir, const std::filesystem::path& file);

// Puts back what a deletion has moved in `dir` that the end of the program broke off. Asked before anybody looks at the
// saves of the folder or writes one: the lists, Continue, every save. It costs one look for the note when there is
// none. Returns how many files came back. Never while this thread holds the folder (FolderLock).
int undo_half_deletions(const std::filesystem::path& dir);

// For tests only: as long as one lives, `then` is called after each file a deletion has moved, and false stands for the
// end of the program at that moment: nothing is put back and nothing is noted any more.
class AfterEachMove {
public:
    explicit AfterEachMove(std::function<bool(const std::filesystem::path& from)> then);
    ~AfterEachMove();
    AfterEachMove(const AfterEachMove&) = delete;
    AfterEachMove& operator=(const AfterEachMove&) = delete;
    AfterEachMove(AfterEachMove&&) = delete;
    AfterEachMove& operator=(AfterEachMove&&) = delete;
    [[nodiscard]] bool goes_on(const std::filesystem::path& from) const { return then_(from); }

private:
    std::function<bool(const std::filesystem::path&)> then_;
};

}  // namespace openmoo2::app
