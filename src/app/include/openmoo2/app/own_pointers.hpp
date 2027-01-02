// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Mouse pointers of the player's own (#2426, docs/design/mouse-pointers.md, Remake only): PNG files with fixed names in
// the folder `pictures/pointers` beside the save games. The program only reads them. Size, format and dimensions are
// checked before a file is used; one that cannot be used leaves the original's picture for its kind.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "openmoo2/ui/pointer_set.hpp"

namespace openmoo2::app {

inline constexpr std::uintmax_t kMostPointerBytes = 1024 * 1024;  // of a file; 256x256 has 0.25 MB at most
inline constexpr std::uint32_t kFewestPointerDots = 16;           // on each side; the picture is square
inline constexpr std::uint32_t kMostPointerDots = 256;

// The folder; empty without a folder for saves (runs by a machine).
[[nodiscard]] std::filesystem::path own_pointers_folder(const std::filesystem::path& save_dir);

// What became of one PNG file of the folder, for the list in the game (#2980, own_files_list.hpp).
struct PointerFile {
    enum class State : std::uint8_t {
        usable,
        other_name,  // it names no pointer
        covered,     // another file has the same name in other letters
        refused,
        held,  // it cannot be read now
    };
    State state = State::usable;
    std::filesystem::path file{};
    std::size_t shape = 0;  // ui::pointer_shape_name
};
struct OwnPointers {
    ui::PointerSetPtr looks{};  // null = no file can be used
    // Files with a right name whose content cannot be used; one that only could not be read now is in the log alone.
    std::vector<std::filesystem::path> refused{};
    std::vector<PointerFile> files{};
};
// Looks at the folder anew. Upper and lower case in a name count as the same; files with other names are passed over.
// "normal.png" clicks with its upper left corner, every other picture with its middle.
[[nodiscard]] OwnPointers read_own_pointers(const std::filesystem::path& folder);

}  // namespace openmoo2::app
