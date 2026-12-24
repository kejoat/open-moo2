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

// Reads a picture; null and a line in the log when it cannot be used.
std::shared_ptr<const formats::RgbImage> open_picture(const fs::path& path) {
    const auto start = std::chrono::steady_clock::now();
    const auto bytes = read_file(path, kMostPictureBytes, kMostPictureBytes);
    if (!bytes) {
        refused(path, bytes.error());
        return nullptr;
    }
    // The file may have changed since its size was looked at.
    const auto size = formats::png_size(*bytes);
    if (!size || std::int64_t{size->width} * size->height > kMostPicturePixels) {
        refused(path, size ? "is too large now" : size.error());
        return nullptr;
    }
    auto picture = formats::decode_png(*bytes);
    if (!picture) {
        refused(path, picture.error());
        return nullptr;
    }
    OPENMOO2_LOG_DEBUG(
        "app", "own picture {} read in {} ms", log::path_str(path),
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    return std::make_shared<const formats::RgbImage>(std::move(*picture));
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

std::shared_ptr<const ui::OwnHalls> find_own_halls(const fs::path& folder) {
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) {
        OPENMOO2_LOG_DEBUG("app", "no own pictures of the council: {}", log::path_str(folder));
        return nullptr;
    }
    std::vector<fs::path> found;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        if (content::to_upper_ascii(content::to_utf8(it->path().extension())) == ".PNG") {
            found.push_back(it->path());
        }
        if (found.size() > kMostOwnPictures) {
            OPENMOO2_LOG_WARN("app", "own pictures: more than {} in {}, the others are left out", kMostOwnPictures,
                              log::path_str(folder));
            found.pop_back();
            break;
        }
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
            return open_picture(files[i]);
        } catch (const std::exception& e) {  // no memory for it
            refused(files[i], e.what());
            return nullptr;
        }
    };
    return out;
}

std::shared_ptr<const ui::OwnHalls> own_halls(const Session& session) {
    const bool remake = session.program_mode.value_or(session.game_mode) == save::SidecarMode::modern;
    return remake && session.comforts.own_pictures ? find_own_halls(council_pictures_folder(session.save_dir))
                                                   : nullptr;
}

}  // namespace openmoo2::app
