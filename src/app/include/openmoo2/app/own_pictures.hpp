// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures of the player's own (#904, docs/design/own-pictures.md, Remake only): a folder `pictures` beside the save
// games, with a folder for each scene. The program only reads them. A file from outside may hold anything: size, kind,
// dimensions and every number are checked before it is used, and a file that cannot be used leaves the usual picture
// and one line in the log.
#include <cstdint>
#include <filesystem>
#include <memory>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/own_hall.hpp"

namespace openmoo2::app {

inline constexpr std::uintmax_t kMostPictureBytes = 32 * 1024 * 1024;  // of a file; a painting for 4K has about 16
inline constexpr std::int64_t kMostPicturePixels = 20'000'000;         // 7680x2160 has 16.6 million
inline constexpr std::size_t kMostOwnPictures = 16;                    // looked at in one folder
inline constexpr std::size_t kMostFolderEntries = 1000;                // files of any kind passed on the way to them
inline constexpr std::size_t kMostKeptBytes = 64 * 1024 * 1024;        // of pictures kept after they were read

// The folder of the council's pictures; empty without a folder for saves (runs by a machine).
[[nodiscard]] std::filesystem::path council_pictures_folder(const std::filesystem::path& save_dir);

// The halls in a folder: every NAME.png with its NAME.txt (render/picture_windows.hpp). Null = there is none, which is
// the usual case and no error. Only the sizes are read here; OwnHalls::open reads a picture. The pictures read last are
// kept until the program ends (kMostKeptBytes), so only the first meeting waits for the file; a changed file is read
// again. Only for the thread of the window.
[[nodiscard]] std::shared_ptr<const ui::OwnHalls> find_own_halls(const std::filesystem::path& folder);

// The halls for the next meeting: null in Classic, with the setting off and without pictures.
[[nodiscard]] std::shared_ptr<const ui::OwnHalls> own_halls(const Session& session);

}  // namespace openmoo2::app
