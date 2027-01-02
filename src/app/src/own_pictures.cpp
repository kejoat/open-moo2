// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds and reads the player's own pictures, with limits.
#include "openmoo2/app/own_pictures.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <format>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/formats/picture_file.hpp"

namespace openmoo2::app {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

// The first `most` bytes of an ordinary file of at most `limit` bytes.
Expected<Bytes, std::string> read_file(const fs::path& path, std::uintmax_t limit, std::uintmax_t most) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        return Unexpected<std::string>{ec ? "cannot be read: " + ec.message() : "is missing or no ordinary file"};
    }
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec || size > limit) {
        return Unexpected<std::string>{ec ? "cannot be read: " + ec.message()
                                          : std::format("has {} bytes, at most {} are read", size, limit)};
    }
    Bytes out(static_cast<std::size_t>(std::min(size, most)));
    std::ifstream in(path, std::ios::binary);
    in.read(reinterpret_cast<char*>(out.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            static_cast<std::streamsize>(out.size()));
    if (!in && !out.empty()) {
        return Unexpected<std::string>{std::format("cannot be read to its end ({} of {} bytes)", in.gcount(), size)};
    }
    return out;
}

// Why a picture cannot be used: because of what is in the file, which stays so, or (no fault) because it could not be
// read just now.
struct Refusal {
    std::string why{};
    std::optional<formats::PictureFault> fault{};
};

// The bytes of a picture file, at most `most` of them.
Expected<Bytes, Refusal> picture_bytes(const fs::path& path, std::uintmax_t most) {
    auto bytes = read_file(path, kMostPictureBytes, most);
    if (!bytes) {
        std::error_code ec;
        const std::uintmax_t size = fs::file_size(path, ec);
        const bool large = !ec && size > kMostPictureBytes;
        return Unexpected<Refusal>{
            {bytes.error(), large ? std::optional{formats::PictureFault::too_large} : std::nullopt}};
    }
    return std::move(*bytes);
}

// Size of a picture from its first bytes, within the limits.
Expected<render::Size, Refusal> picture_size(const fs::path& path) {
    auto head = picture_bytes(path, kPictureHeadBytes);
    if (!head) {
        return Unexpected<Refusal>{head.error()};
    }
    auto size = formats::picture_size(*head, kMostPicturePixels);
    if (!size && size.error().fault == formats::PictureFault::cut_off && head->size() == kPictureHeadBytes) {
        // A camera may write a small copy and notes before the size: look at the whole file.
        head = picture_bytes(path, kMostPictureBytes);
        if (!head) {
            return Unexpected<Refusal>{head.error()};
        }
        size = formats::picture_size(*head, kMostPicturePixels);
    }
    if (!size) {
        return Unexpected<Refusal>{{size.error().detail, size.error().fault}};
    }
    return render::Size{static_cast<std::int32_t>(size->width), static_cast<std::int32_t>(size->height)};
}

// What the text file beside a picture says.
Expected<render::HallPlaces, std::string> hall_places(const fs::path& path, render::Size size) {
    const auto bytes = read_file(path, render::kLargestWindowFile, render::kLargestWindowFile);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    return render::parse_hall_places(std::string(bytes->begin(), bytes->end()), size);
}

// A line for the player: in the small log, which is always kept (docs/logging.md), but each only once until the program
// ends, for scenes come again and again.
void tell(bool fault, const std::string& line) {
    static std::set<std::string> told;
    if (told.size() < 1000 && told.insert(line).second) {
        if (fault) {
            OPENMOO2_LOG_WARN("data", "{}", line);
        } else {
            OPENMOO2_LOG_INFO("data", "{}", line);
        }
        return;
    }
    OPENMOO2_LOG_DEBUG("app", "{}", line);
}

void refused(const fs::path& path, const std::string& why) {
    tell(true, std::format("own picture not used: {}: {}", log::path_str(path), log::untrusted(why, 300)));
}

// The first refused picture the player was not told of yet.
std::optional<RefusedPicture>& refused_picture() {
    static std::optional<RefusedPicture> first;
    return first;
}

// The same for a picture: one that only could not be read just now is asked again, so the player is not told.
void refused(const fs::path& path, const Refusal& refusal) {
    refused(path, refusal.why);
    if (refusal.fault && !refused_picture()) {
        refused_picture() = RefusedPicture{.file = path, .fault = *refusal.fault};
    }
}

// The same for the text file `beside` a picture of the council.
void places_refused(const fs::path& picture, const fs::path& beside, const std::string& why) {
    refused(beside, why);
    std::error_code ec;
    const bool held = fs::is_regular_file(beside, ec) && !std::ifstream(beside, std::ios::binary);
    if (!held && !refused_picture()) {
        refused_picture() = RefusedPicture{.file = picture, .places = true};
    }
}

// Reads a picture.
Expected<std::shared_ptr<const formats::RgbImage>, Refusal> read_picture(const fs::path& path) {
    const auto start = std::chrono::steady_clock::now();
    const auto bytes = picture_bytes(path, kMostPictureBytes);
    if (!bytes) {
        return Unexpected<Refusal>{bytes.error()};
    }
    // The file may have changed since its size was looked at: the limits count again.
    auto picture = formats::decode_picture(*bytes, kMostPicturePixels);
    if (!picture) {
        return Unexpected<Refusal>{{picture.error().detail, picture.error().fault}};
    }
    OPENMOO2_LOG_DEBUG(
        "app", "own picture {} read in {} ms", log::path_str(path),
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    return std::make_shared<const formats::RgbImage>(std::move(*picture));
}

// The pictures read last, the newest at the end, and also what is wrong in one that cannot be used: neither is read
// again as long as the file is the same.
class KeptPictures {
public:
    // Null and a line in the log when the picture cannot be used.
    std::shared_ptr<const formats::RgbImage> get(const fs::path& path) {
        std::error_code ec;
        const Stamp now{fs::file_size(path, ec), fs::last_write_time(path, ec)};
        auto it = std::ranges::find(kept_, path, &Kept::path);
        if (it != kept_.end() && (ec || !(it->stamp == now))) {
            kept_.erase(it);
            it = kept_.end();
        }
        bool keep = !ec;  // else there is nothing to know the file again by
        if (it == kept_.end()) {
            Kept fresh{path, now, nullptr, {}};
            if (auto picture = read_picture(path); picture) {
                fresh.picture = std::move(*picture);
            } else {
                fresh.refusal = picture.error();
                keep = keep && fresh.refusal.fault.has_value();  // a copy may still run: asked again next time
            }
            kept_.push_back(std::move(fresh));
        } else {
            std::rotate(it, it + 1, kept_.end());
        }
        const std::shared_ptr<const formats::RgbImage> out = kept_.back().picture;
        if (!out) {
            refused(path, kept_.back().refusal);
        }
        if (!keep) {
            kept_.pop_back();
        }
        std::size_t bytes = 0;
        for (const Kept& k : kept_) {
            bytes += k.picture ? k.picture->rgb.size() : 0;
        }
        while (kept_.size() > 1 && (bytes > kMostKeptBytes || kept_.size() > 2 * kMostOwnPictures)) {
            bytes -= kept_.front().picture ? kept_.front().picture->rgb.size() : 0;
            kept_.erase(kept_.begin());
        }
        return out;
    }

    // What is known to be wrong in a file that has not changed since; reads nothing.
    [[nodiscard]] std::optional<formats::PictureFault> wrong(const fs::path& path) const {
        std::error_code ec;
        const Stamp now{fs::file_size(path, ec), fs::last_write_time(path, ec)};
        const auto it = std::ranges::find(kept_, path, &Kept::path);
        return it != kept_.end() && !ec && it->stamp == now && !it->picture ? it->refusal.fault : std::nullopt;
    }

private:
    struct Stamp {
        std::uintmax_t size = 0;
        fs::file_time_type time{};
        friend bool operator==(const Stamp&, const Stamp&) = default;
    };
    struct Kept {
        fs::path path;
        Stamp stamp;
        std::shared_ptr<const formats::RgbImage> picture;
        Refusal refusal{};
    };
    std::vector<Kept> kept_;
};

KeptPictures& kept_pictures() {
    static KeptPictures kept;
    return kept;
}

// The names of the folders.
std::string_view folder_name(OwnPicture what) {
    switch (what) {
        case OwnPicture::council:
            return "council";
        case OwnPicture::audience:
            return "audience";
        case OwnPicture::news:
            return "news";
        case OwnPicture::invaders:
            return "invaders";
        case OwnPicture::invaders_cave:
            return "invaders-cave";
    }
    return "other";
}

// The endings that are looked at. Of two files with the same name the ending that stands first here wins.
constexpr auto kEndings = std::to_array<std::string_view>({".PNG", ".JPG", ".JPEG", ".WEBP", ".BMP", ".TGA", ".GIF"});

// A file with one of the endings: its name without the ending, and the place of the ending in the list.
struct Candidate {
    fs::path path;
    std::string name;
    std::size_t place = 0;
};

// Endings of pictures that other programs know and this one does not, for the list in the game alone.
constexpr auto kOtherEndings =
    std::to_array<std::string_view>({".TIF", ".TIFF", ".HEIC", ".AVIF", ".JXL", ".PSD", ".SVG", ".PCX"});

// Takes out what has the name of a file with a better ending, and what is too much; the rest in the order of the names.
// `told` hears what was taken out.
std::vector<fs::path> chosen_files(std::vector<Candidate> files, const fs::path& folder,
                                   std::vector<PictureFile>& told) {
    std::ranges::stable_sort(files, {}, &Candidate::place);
    std::vector<fs::path> out;
    for (const Candidate& file : files) {
        const auto better = std::ranges::find_if(
            files, [&file](const Candidate& other) { return other.place < file.place && other.name == file.name; });
        if (better != files.end()) {
            tell(false, std::format("own picture left out: {}, {} has the same name", log::path_str(file.path),
                                    log::path_str(better->path)));
            told.push_back({.state = PictureFile::State::covered, .file = file.path, .by = better->path});
            continue;
        }
        if (out.size() == kMostOwnPictures) {
            tell(true, std::format("own pictures: more than {} in {}, the others are left out", kMostOwnPictures,
                                   log::path_str(folder)));
            told.push_back({.state = PictureFile::State::too_many, .file = file.path});
            continue;
        }
        out.push_back(file.path);
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace

fs::path own_pictures_folder(const fs::path& save_dir, OwnPicture what) {
    if (save_dir.empty()) {
        return {};
    }
    std::error_code ec;
    fs::path saves = fs::absolute(save_dir, ec).lexically_normal();
    if (!saves.has_filename()) {  // written with a slash at its end
        saves = saves.parent_path();
    }
    return saves.parent_path() / "pictures" / folder_name(what);
}

// find_own_pictures without the net below it; `told` gets every file.
static std::shared_ptr<const ui::OwnHalls> look_for_pictures(const fs::path& folder, OwnPicture what,
                                                             std::vector<PictureFile>& told) {
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) {
        OPENMOO2_LOG_DEBUG("app", "no own pictures for '{}': {}", folder_name(what), log::path_str(folder));
        return nullptr;
    }
    std::vector<Candidate> candidates;
    std::size_t odd = 0;
    std::size_t entries = 0;
    for (auto it = fs::directory_iterator(folder, ec);
         !ec && it != fs::directory_iterator() && ++entries <= kMostFolderEntries; it.increment(ec)) {
        if (!listed_name(it->path())) {
            ++odd;  // characters in its name that are none (#1044)
            continue;
        }
        const std::string kind = content::to_upper_ascii(content::to_utf8(it->path().extension()));
        if (const auto ending = std::ranges::find(kEndings, kind); ending != kEndings.end()) {
            candidates.push_back({it->path(), content::to_upper_ascii(content::to_utf8(it->path().stem())),
                                  static_cast<std::size_t>(ending - kEndings.begin())});
        } else if (std::ranges::find(kOtherEndings, kind) != kOtherEndings.end()) {
            told.push_back({.state = PictureFile::State::refused,
                            .file = it->path(),
                            .fault = formats::PictureFault::unknown_kind});
        }
    }
    if (ec) {
        tell(true, std::format("own pictures: {} cannot be read: {}", log::path_str(folder), ec.message()));
    }
    if (odd > 0) {
        tell(true, std::format("own pictures: {} file(s) in {} have a name with invalid characters, left out", odd,
                               log::path_str(folder)));
    }
    const std::vector<fs::path> found = chosen_files(std::move(candidates), folder, told);
    auto out = std::make_shared<ui::OwnHalls>();
    std::vector<fs::path> files;
    for (const fs::path& path : found) {
        const auto size = picture_size(path);
        if (!size) {
            refused(path, size.error());
            told.push_back({.state = size.error().fault ? PictureFile::State::refused : PictureFile::State::held,
                            .file = path,
                            .fault = size.error().fault});
            continue;
        }
        const PictureFile good{.file = path, .size = *size, .hall = files.size()};
        if (what != OwnPicture::council) {  // no seats: the middle of the picture is the original's painting
            told.push_back(good);
            out->halls.push_back({.name = content::to_utf8(path.filename()), .size = *size});
            files.push_back(path);
            continue;
        }
        fs::path beside = path;
        beside.replace_extension(".txt");
        auto places = hall_places(beside, *size);
        if (!places || places->windows.size() < ui::kFewestHallSeats) {
            places_refused(
                path, beside,
                places ? std::format("{} windows, at least {} are needed", places->windows.size(), ui::kFewestHallSeats)
                       : places.error());
            told.push_back({.state = PictureFile::State::refused, .file = path});
            continue;
        }
        told.push_back(good);
        out->halls.push_back({content::to_utf8(path.filename()), *size, std::move(places->windows), places->apart});
        files.push_back(path);
    }
    if (!found.empty()) {
        tell(false, std::format("own pictures for '{}': {} of {} in {} can be used", folder_name(what), files.size(),
                                found.size(), log::path_str(folder)));
    }
    if (files.empty()) {
        return nullptr;
    }
    out->open = [files](std::size_t i) -> std::shared_ptr<const formats::RgbImage> {
        if (i >= files.size()) {
            return nullptr;
        }
        try {
            return kept_pictures().get(files[i]);
        } catch (const std::exception& e) {  // no memory for it
            refused(files[i], e.what());
            return nullptr;
        }
    };
    return out;
}

OwnPictureFolder look_at_own_pictures(const fs::path& folder, OwnPicture what) {
    OwnPictureFolder out;
    try {
        out.halls = look_for_pictures(folder, what, out.files);
    } catch (const std::exception& e) {  // a folder whose name cannot be written, or no memory
        tell(true, std::format("own pictures not used: {}", log::untrusted(e.what(), 300)));
        out.halls = nullptr;
    }
    return out;
}

std::shared_ptr<const ui::OwnHalls> find_own_pictures(const fs::path& folder, OwnPicture what) {
    return look_at_own_pictures(folder, what).halls;
}

std::optional<formats::PictureFault> found_wrong_picture(const fs::path& file) {
    return kept_pictures().wrong(file);
}

std::optional<RefusedPicture> take_refused_picture() {
    return std::exchange(refused_picture(), std::nullopt);
}

std::shared_ptr<const ui::OwnHalls> own_pictures(const Session& session, OwnPicture what) {
    const bool remake = session.program_is_remake();
    return remake && session.comforts.own_pictures
               ? find_own_pictures(own_pictures_folder(session.save_dir, what), what)
               : nullptr;
}

}  // namespace openmoo2::app
