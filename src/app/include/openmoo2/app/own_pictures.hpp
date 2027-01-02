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
#include <optional>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/formats/picture_file.hpp"
#include "openmoo2/ui/own_hall.hpp"

namespace openmoo2::app {

inline constexpr std::uintmax_t kMostPictureBytes = 64 * 1024 * 1024;  // of a file; 7680x2160 has about 33
inline constexpr std::int64_t kMostPicturePixels = 20'000'000;         // 7680x2160 has 16.6 million
inline constexpr std::uintmax_t kPictureHeadBytes = 256 * 1024;        // read for the size; the whole file if needed
inline constexpr std::size_t kMostOwnPictures = 16;                    // looked at in one folder
inline constexpr std::size_t kMostFolderEntries = 1000;                // files of any kind passed on the way to them
inline constexpr std::size_t kMostKeptBytes = 64 * 1024 * 1024;        // of pictures kept after they were read

// The paintings a player can replace, each with a folder of its own.
enum class OwnPicture : std::uint8_t { council, audience, news, invaders, invaders_cave };

// The folder of a painting's pictures; empty without a folder for saves (runs by a machine).
[[nodiscard]] std::filesystem::path own_pictures_folder(const std::filesystem::path& save_dir, OwnPicture what);

// The pictures in a folder: every PNG, JPEG, WebP, BMP, TGA and GIF file (#1177), for the council with its NAME.txt
// (render/picture_windows.hpp). Of files that differ only in their ending the first format of this list counts. Null =
// there is none, which is the usual case and no error. Only the sizes are read here; OwnHalls::open reads a picture.
// The pictures read last are kept until the program ends (kMostKeptBytes), so only the first scene waits for the file;
// a changed file is read again. Only for the thread of the window.
[[nodiscard]] std::shared_ptr<const ui::OwnHalls> find_own_pictures(const std::filesystem::path& folder,
                                                                    OwnPicture what);

// What became of one file of such a folder, for the list in the game (#2980, own_files_list.hpp).
struct PictureFile {
    enum class State : std::uint8_t {
        usable,
        covered,   // `by` has the same name and a better ending
        too_many,  // more than kMostOwnPictures
        refused,
        held,  // it cannot be read now
    };
    State state = State::usable;
    std::filesystem::path file{};
    render::Size size{};                           // of a usable one
    std::size_t hall = 0;                          // of a usable one: its place in OwnHalls::halls
    std::filesystem::path by{};                    // of a covered one
    std::optional<formats::PictureFault> fault{};  // of a refused one; none = its text file is at fault
};
struct OwnPictureFolder {
    std::shared_ptr<const ui::OwnHalls> halls{};  // as find_own_pictures
    std::vector<PictureFile> files{};             // also those of a kind no version reads
};
[[nodiscard]] OwnPictureFolder look_at_own_pictures(const std::filesystem::path& folder, OwnPicture what);
// What was found wrong with a picture when it was read to its end in this run; none = nothing, or the file has changed.
[[nodiscard]] std::optional<formats::PictureFault> found_wrong_picture(const std::filesystem::path& file);

// The pictures for a scene that opens now: null in Classic, with the setting off and without pictures.
[[nodiscard]] std::shared_ptr<const ui::OwnHalls> own_pictures(const Session& session, OwnPicture what);

// The first picture whose content could not be used since the last call; none in Classic, which never looks for one.
// The main loop tells the player (file_notices.hpp).
struct RefusedPicture {
    std::filesystem::path file{};
    formats::PictureFault fault = formats::PictureFault::damaged;
    bool places = false;  // the picture is good, but its text file is missing or does not say where the windows are
};
[[nodiscard]] std::optional<RefusedPicture> take_refused_picture();

}  // namespace openmoo2::app
