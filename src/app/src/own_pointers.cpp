// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds and reads the player's own mouse pointers, with limits.
#include "openmoo2/app/own_pointers.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#include "openmoo2/app/own_pictures.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/formats/png.hpp"

namespace openmoo2::app {
namespace {

namespace fs = std::filesystem;

struct Refusal {
    std::string why{};
    bool content = false;  // it stays so: the player has to do something
};

// Reads one file as a still picture.
Expected<render::PointerFilmPtr, Refusal> read_pointer(const fs::path& path, std::size_t shape) {
    const auto unread = [](std::string why) { return Unexpected<Refusal>{{std::move(why), false}}; };
    const auto wrong = [](std::string why) { return Unexpected<Refusal>{{std::move(why), true}}; };
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        return unread(ec ? "cannot be read: " + ec.message() : std::string{"is no ordinary file"});
    }
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        return unread("cannot be read: " + ec.message());
    }
    if (size > kMostPointerBytes) {
        return wrong(std::format("has {} bytes, at most {} are read", size, kMostPointerBytes));
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::ifstream in(path, std::ios::binary);
    in.read(reinterpret_cast<char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            static_cast<std::streamsize>(bytes.size()));
    if (!in && !bytes.empty()) {
        return unread(std::format("cannot be read to its end ({} of {} bytes)", in.gcount(), size));
    }
    // The size stands at the beginning: nothing is unpacked before it is known to be small.
    const auto dots = formats::png_size(bytes);
    if (!dots) {
        return wrong(dots.error());
    }
    if (dots->width != dots->height || dots->width < kFewestPointerDots || dots->width > kMostPointerDots) {
        return wrong(std::format("is {}x{}, it has to be square with {} to {} pixels on a side", dots->width,
                                 dots->height, kFewestPointerDots, kMostPointerDots));
    }
    auto picture = formats::decode_png_rgba(bytes);
    if (!picture) {
        return wrong(picture.error());
    }
    // The reader takes the last word on the size; the head was only looked at.
    if (picture->width != dots->width || picture->height != dots->height) {
        return wrong("says two different sizes");
    }
    const auto side = static_cast<std::int32_t>(picture->width);
    auto film = std::make_shared<render::PointerFilm>();
    film->hot = shape == static_cast<std::size_t>(ui::PointerShape::normal) ? render::Point{}
                                                                            : render::Point{side / 2, side / 2};
    film->pictures.push_back({{side, side}, std::move(picture->rgba)});
    return render::PointerFilmPtr{std::move(film)};
}

// The shape a file stands for by its name; kPointerShapes = none.
std::size_t shape_of(const fs::path& path) {
    if (content::to_upper_ascii(content::to_utf8(path.extension())) != ".PNG") {
        return ui::kPointerShapes;
    }
    const std::string name = content::to_upper_ascii(content::to_utf8(path.stem()));
    std::size_t shape = 0;
    while (shape < ui::kPointerShapes && content::to_upper_ascii(std::string{ui::pointer_shape_name(shape)}) != name) {
        ++shape;
    }
    return shape;
}

// read_own_pointers without the net below it.
OwnPointers look(const fs::path& folder) {
    OwnPointers out;
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) {
        OPENMOO2_LOG_DEBUG("app", "no own pointers: {}", log::path_str(folder));
        return out;
    }
    std::vector<fs::path> files;
    std::size_t entries = 0;
    for (auto it = fs::directory_iterator(folder, ec);
         !ec && it != fs::directory_iterator() && ++entries <= kMostFolderEntries; it.increment(ec)) {
        if (listed_name(it->path())) {  // else characters that are none (#1044)
            files.push_back(it->path());
        }
    }
    if (ec) {
        OPENMOO2_LOG_WARN("data", "own pointers: {} cannot be read: {}", log::path_str(folder), ec.message());
    }
    std::ranges::sort(files);  // of two names that only differ in case the first one counts, on every system
    auto found = std::make_shared<ui::PointerSet>();
    std::array<bool, ui::kPointerShapes> named{};
    std::size_t used = 0;
    for (const fs::path& path : files) {
        const std::size_t shape = shape_of(path);
        const bool none = shape == ui::kPointerShapes;
        if (none || std::exchange(named[shape], true)) {
            OPENMOO2_LOG_DEBUG("app", "own pointers: {} is none of them", log::path_str(path));
            if (!none || content::to_upper_ascii(content::to_utf8(path.extension())) == ".PNG") {
                out.files.push_back({.state = none ? PointerFile::State::other_name : PointerFile::State::covered,
                                     .file = path,
                                     .shape = shape});
            }
            continue;
        }
        auto film = read_pointer(path, shape);
        if (film) {
            found->shapes[shape].idle = std::move(*film);
            out.files.push_back({.file = path, .shape = shape});
            ++used;
            continue;
        }
        OPENMOO2_LOG_WARN("data", "own pointer not used: {}: {}", log::path_str(path),
                          log::untrusted(film.error().why, 300));
        out.files.push_back({.state = film.error().content ? PointerFile::State::refused : PointerFile::State::held,
                             .file = path,
                             .shape = shape});
        if (film.error().content) {
            out.refused.push_back(path);
        }
    }
    OPENMOO2_LOG_INFO("data", "own pointers: {} of {} kinds in {}", used, ui::kPointerShapes, log::path_str(folder));
    if (used > 0) {
        out.looks = std::move(found);
    }
    return out;
}

}  // namespace

fs::path own_pointers_folder(const fs::path& save_dir) {
    const fs::path beside = own_pictures_folder(save_dir, OwnPicture::council);
    return beside.empty() ? fs::path{} : beside.parent_path() / "pointers";
}

OwnPointers read_own_pointers(const fs::path& folder) {
    try {
        return look(folder);
    } catch (const std::exception& e) {  // a name that cannot be written, or no memory
        OPENMOO2_LOG_WARN("data", "own pointers not used: {}", log::untrusted(e.what(), 300));
        return {};
    }
}

}  // namespace openmoo2::app
