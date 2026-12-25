// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds and reads the player's own pictures, with limits.
#include "openmoo2/app/own_pictures.hpp"

#include <algorithm>
#include <chrono>
#include <exception>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/png.hpp"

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

// Size of a PNG from its first bytes, within the limits.
Expected<render::Size, std::string> picture_size(const fs::path& path) {
    const auto head = read_file(path, kMostPictureBytes, formats::kPngHeadBytes);
    if (!head) {
        return Unexpected<std::string>{head.error()};
    }
    const auto size = formats::png_size(*head);
    if (!size) {
        return Unexpected<std::string>{size.error()};
    }
    if (std::int64_t{size->width} * size->height > kMostPicturePixels) {
        return Unexpected<std::string>{
            std::format("is {}x{}, at most {} pixels are shown", size->width, size->height, kMostPicturePixels)};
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

void refused(const fs::path& path, const std::string& why) {
    OPENMOO2_LOG_WARN("app", "own picture not used: {}: {}", log::path_str(path), log::untrusted(why, 300));
}

// Why a picture cannot be used: because of what is in the file, which stays so, or because it could not be read just
// now.
struct Refusal {
    std::string why;
    bool of_content = false;
};

// Reads a picture.
Expected<std::shared_ptr<const formats::RgbImage>, Refusal> read_picture(const fs::path& path) {
    const auto start = std::chrono::steady_clock::now();
    const auto bytes = read_file(path, kMostPictureBytes, kMostPictureBytes);
    if (!bytes) {
        return Unexpected<Refusal>{Refusal{bytes.error(), false}};
    }
    // The file may have changed since its size was looked at.
    const auto size = formats::png_size(*bytes);
    if (!size || std::int64_t{size->width} * size->height > kMostPicturePixels) {
        return Unexpected<Refusal>{Refusal{size ? "is too large now" : size.error(), true}};
    }
    auto picture = formats::decode_png(*bytes);
    if (!picture) {
        return Unexpected<Refusal>{Refusal{picture.error(), true}};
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
                fresh.why = picture.error().why;
                keep = keep && picture.error().of_content;  // a copy may still run: asked again next time
            }
            kept_.push_back(std::move(fresh));
        } else {
            std::rotate(it, it + 1, kept_.end());
        }
        const std::shared_ptr<const formats::RgbImage> out = kept_.back().picture;
        if (!out) {
            refused(path, kept_.back().why);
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
        std::string why;
    };
    std::vector<Kept> kept_;
};

KeptPictures& kept_pictures() {
    static KeptPictures kept;
    return kept;
}

}  // namespace

fs::path council_pictures_folder(const fs::path& save_dir) {
    if (save_dir.empty()) {
        return {};
    }
    std::error_code ec;
    fs::path saves = fs::absolute(save_dir, ec).lexically_normal();
    if (!saves.has_filename()) {  // written with a slash at its end
        saves = saves.parent_path();
    }
    return saves.parent_path() / "pictures" / "council";
}

// find_own_halls without the net below it.
static std::shared_ptr<const ui::OwnHalls> look_for_halls(const fs::path& folder) {
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) {
        OPENMOO2_LOG_DEBUG("app", "no own pictures of the council: {}", log::path_str(folder));
        return nullptr;
    }
    std::vector<fs::path> found;
    std::vector<fs::path> jpegs;
    std::size_t odd = 0;
    std::size_t entries = 0;
    for (auto it = fs::directory_iterator(folder, ec);
         !ec && it != fs::directory_iterator() && ++entries <= kMostFolderEntries; it.increment(ec)) {
        std::string kind;
        try {
            (void)content::to_utf8(it->path().filename());
            kind = content::to_upper_ascii(content::to_utf8(it->path().extension()));
        } catch (const std::exception&) {
            ++odd;  // characters in its name that are none: such a file cannot even be named in the log
            continue;
        }
        if (kind == ".PNG") {
            found.push_back(it->path());
        } else if (kind == ".JPG" || kind == ".JPEG") {
            jpegs.push_back(it->path());
        }
        if (found.size() > kMostOwnPictures) {
            OPENMOO2_LOG_WARN("app", "own pictures: more than {} in {}, the others are left out", kMostOwnPictures,
                              log::path_str(folder));
            found.pop_back();
            break;
        }
    }
    if (odd > 0) {
        OPENMOO2_LOG_WARN("app", "own pictures: {} file(s) in {} have a name with invalid characters, left out", odd,
                          log::path_str(folder));
    }
    if (!jpegs.empty()) {  // the usual mistake: say what to do
        refused(jpegs.front(), std::format("only PNG files are read; open it in a picture program and save it as PNG{}",
                                           jpegs.size() > 1 ? std::format(" ({} such files)", jpegs.size()) : ""));
    }
    std::ranges::sort(found);
    auto out = std::make_shared<ui::OwnHalls>();
    std::vector<fs::path> files;
    for (const fs::path& path : found) {
        const auto size = picture_size(path);
        if (!size) {
            refused(path, size.error());
            continue;
        }
        fs::path beside = path;
        beside.replace_extension(".txt");
        auto places = hall_places(beside, *size);
        if (!places || places->windows.size() < ui::kFewestHallSeats) {
            refused(beside, places ? std::format("{} windows, at least {} are needed", places->windows.size(),
                                                 ui::kFewestHallSeats)
                                   : places.error());
            continue;
        }
        out->halls.push_back({content::to_utf8(path.filename()), *size, std::move(places->windows), places->apart});
        files.push_back(path);
    }
    OPENMOO2_LOG_INFO("app", "own pictures of the council: {} of {} in {} can be used", files.size(), found.size(),
                      log::path_str(folder));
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

std::shared_ptr<const ui::OwnHalls> find_own_halls(const fs::path& folder) {
    try {
        return look_for_halls(folder);
    } catch (const std::exception& e) {  // a folder whose name cannot be written, or no memory
        OPENMOO2_LOG_WARN("app", "own pictures not used: {}", log::untrusted(e.what(), 300));
        return nullptr;
    }
}

std::shared_ptr<const ui::OwnHalls> own_halls(const Session& session) {
    const bool remake = session.program_mode.value_or(session.game_mode) == save::SidecarMode::modern;
    return remake && session.comforts.own_pictures ? find_own_halls(council_pictures_folder(session.save_dir))
                                                   : nullptr;
}

}  // namespace openmoo2::app
