// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "window_picture.hpp"

#include <chrono>
#include <cstdint>
#include <exception>
#include <format>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>

#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/covered_thread.hpp"
#include "openmoo2/core/local_time.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/platform/user_folders.hpp"
#include "openmoo2/render/pointer_film.hpp"

namespace openmoo2::app {
namespace fs = std::filesystem;
namespace {

// The picture as a new file in the folder, which is made when it is not there. Empty = that did not work.
fs::path write_file(const std::vector<std::uint8_t>& png, const fs::path& folder) {
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) {
        OPENMOO2_LOG_WARN("app", "the folder for the picture cannot be made: {}: {}", log::path_str(folder),
                          ec.message());
        return {};
    }
    fs::path file = free_picture_name(folder, std::time(nullptr));
    std::ofstream out(file, std::ios::binary);
    if (!out) {
        OPENMOO2_LOG_WARN("app", "the picture of the window cannot be made: {}", log::path_str(file));
        return {};
    }
    out.write(reinterpret_cast<const char*>(png.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
              static_cast<std::streamsize>(png.size()));
    out.close();
    if (!out) {
        OPENMOO2_LOG_WARN("app", "the picture of the window cannot be written: {}", log::path_str(file));
        fs::remove(file, ec);  // half a file helps nobody
        return {};
    }
    return file;
}

// The file in the first folder that takes it.
WindowPictures::Done keep(const render::Rgba32Image& picture, const std::vector<PictureFolder>& folders) {
    std::vector<std::uint8_t> rgb;
    rgb.reserve(picture.bytes.size() / 4 * 3);
    for (std::size_t i = 0; i + 3 < picture.bytes.size(); i += 4) {
        rgb.insert(rgb.end(), {picture.bytes[i], picture.bytes[i + 1], picture.bytes[i + 2]});
    }
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(picture.size.w), static_cast<std::uint32_t>(picture.size.h),
                                rgb, formats::PngPacking::small);
    if (png.empty()) {
        OPENMOO2_LOG_WARN("app", "the window gave no picture ({}x{})", picture.size.w, picture.size.h);
        return {};
    }
    for (const PictureFolder& folder : folders) {
        if (fs::path file = write_file(png, folder.path); !file.empty()) {
            OPENMOO2_LOG_INFO("app", "picture of the window: {}x{}, {} bytes, {}", picture.size.w, picture.size.h,
                              png.size(), log::path_str(file));
            return {std::move(file), folder.in_pictures};
        }
    }
    return {};
}

}  // namespace

std::vector<PictureFolder> window_picture_folders(const Options& options, const fs::path& save_dir) {
    std::vector<PictureFolder> out;
    if (options.save_dir.empty() && !run_by_machine(options)) {
        if (const std::string pictures = platform::user_pictures_folder(); !pictures.empty()) {
            out.push_back({content::from_utf8(pictures) / "OpenMOO2", true});
        }
    }
    if (const fs::path beside = own_pictures_folder(save_dir, OwnPicture::council); !beside.empty()) {
        out.push_back({beside.parent_path().parent_path() / "screenshots", false});
    }
    return out;
}

fs::path free_picture_name(const fs::path& folder, std::time_t now) {
    std::string name = "OpenMOO2";
    if (const auto t = local_time(now)) {
        name += std::format(" {:04}-{:02}-{:02} {:02}-{:02}-{:02}", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
                            t->tm_hour, t->tm_min, t->tm_sec);
    }
    std::error_code ec;
    fs::path file = folder / (name + ".png");
    for (int n = 2; fs::exists(file, ec); ++n) {
        file = folder / std::format("{} ({}).png", name, n);
    }
    return file;
}

struct WindowPictures::Box {
    std::mutex mutex;
    std::optional<render::Rgba32Image> picture;
};

WindowPictures::~WindowPictures() {
    try {
        write();
    } catch (const std::exception& e) {
        OPENMOO2_LOG_WARN("app", "the picture of the window is lost: {}", e.what());
    }
    // The future waits for a file that is being written.
}

void WindowPictures::take(const Grab& grab, Pointer pointer, std::vector<PictureFolder> folders) {
    asked_ = false;
    folders_ = std::move(folders);
    box_ = std::make_shared<Box>();
    grab([box = box_, pointer = std::move(pointer)](const render::Rgba32Image& shown) {
        render::Rgba32Image picture = shown;
        render::lay_pointer_over(picture, pointer.picture, pointer.at);
        const std::scoped_lock lock(box->mutex);
        box->picture = std::move(picture);
    });
}

// Gives a picture that has come to a thread of its own, which writes the file.
void WindowPictures::write() {
    if (!box_) {
        return;
    }
    std::optional<render::Rgba32Image> picture;
    {
        const std::scoped_lock lock(box_->mutex);
        picture = std::exchange(box_->picture, std::nullopt);
    }
    if (picture) {
        box_.reset();
        file_ = covered_async([picture = std::move(*picture), folders = folders_] { return keep(picture, folders); });
    }
}

std::optional<WindowPictures::Done> WindowPictures::done(bool wait) {
    write();
    if (!file_.valid() || (!wait && file_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)) {
        return std::nullopt;
    }
    try {
        return file_.get();
    } catch (const std::exception& e) {  // no memory for so large a picture
        OPENMOO2_LOG_WARN("app", "the picture of the window is lost: {}", e.what());
        return Done{};
    }
}

}  // namespace openmoo2::app
