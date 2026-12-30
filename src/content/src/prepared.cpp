// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Makes a source usable as a folder: patch archives and disc images are unpacked into a scratch folder.
#include "openmoo2/content/prepared.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <fstream>
#include <numeric>
#include <random>
#include <set>
#include <span>
#include <vector>

#include "openmoo2/content/error.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/source.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/disc.hpp"
#include "openmoo2/formats/zip.hpp"

namespace openmoo2::content {
namespace fs = std::filesystem;
namespace f = openmoo2::formats;
namespace {

// A reader's error as the import error of a disc image or of an archive.
[[noreturn]] void raise(const f::DiscError& e) {
    const char* code = e.code == f::DiscErrorCode::unsupported_format ? "disc-image-unsupported"
                       : e.code == f::DiscErrorCode::io               ? "io-error"
                                                                      : "disc-image-invalid";
    throw ImportError(code, std::format("{} [{}]", e.message, f::to_string(e.code)), "disc-error",
                      {e.message, std::string(f::to_string(e.code))});
}

[[noreturn]] void raise_archive(const f::DiscError& e) {
    const char* code = e.code == f::DiscErrorCode::unsupported_format ? "archive-unsupported"
                       : e.code == f::DiscErrorCode::io               ? "io-error"
                                                                      : "archive-invalid";
    throw ImportError(code, std::format("{} [{}]", e.message, f::to_string(e.code)), "archive-error",
                      {e.message, std::string(f::to_string(e.code))});
}

// A name inside the image that is safe to create below the scratch folder.
bool safe_component(std::string_view c) {
    if (c.empty() || c == "." || c == "..") {
        return false;
    }
    for (const char ch : c) {
        const auto u = static_cast<unsigned char>(ch);
        if (u < 0x20 || u >= 0x7F || std::string_view("\\/:*?\"<>|").find(ch) != std::string_view::npos) {
            return false;
        }
    }
    return true;
}

// A new name for a scratch folder.
std::string unique_suffix() {
    static std::atomic<unsigned> counter{0};
    std::random_device rd;
    return std::format("{:08x}{:x}", rd(), counter.fetch_add(1));
}

constexpr std::string_view kDiscFolder = "openmoo2-disc-";
constexpr std::string_view kPatchFolder = "openmoo2-patch-";

// Removes our scratch folders that a killed program has left (#1531). One of the last day may belong to another
// program that runs now, and one made since this program first unpacked something is its own.
void remove_old_scratch(const fs::path& base) {
    using Clock = fs::file_time_type::clock;
    static const fs::file_time_type first_use = Clock::now();
    const fs::file_time_type limit = std::min<fs::file_time_type>(first_use, Clock::now() - std::chrono::hours(24));
    std::vector<fs::path> old;
    std::error_code ec;
    for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = to_utf8(it->path().filename());
        std::error_code e;
        if ((name.starts_with(kDiscFolder) || name.starts_with(kPatchFolder)) &&
            it->symlink_status(e).type() == fs::file_type::directory && fs::last_write_time(it->path(), e) < limit &&
            !e) {
            old.push_back(it->path());
        }
    }
    for (const fs::path& folder : old) {
        std::error_code e;
        fs::remove_all(folder, e);
        if (e) {
            OPENMOO2_LOG_WARN("content", "cannot remove the old scratch folder '{}': {}", log::path_str(folder),
                              e.message());
        } else {
            OPENMOO2_LOG_INFO("content", "'{}' of an import that was broken off is removed", log::path_str(folder));
        }
    }
}

// Refuses what no copy of the game unpacks to, or what the disk has no room for, before a file is written (#1050).
void check_room(const fs::path& given, const fs::path& base, std::size_t files, std::uint64_t bytes,
                const PrepareOptions& options, const char* code) {
    constexpr std::uint64_t kMiB = 1024ULL * 1024;
    const auto in_mib = [](std::uint64_t n) { return std::to_string((n + kMiB - 1) / kMiB); };
    if (files > kMostUnpackedFiles || bytes > options.most_bytes) {
        throw ImportError(code,
                          std::format("'{}' would unpack to {} files with {} MiB, far more than the game has; nothing "
                                      "is unpacked",
                                      to_utf8(given), files, in_mib(bytes)),
                          "unpack-too-large", {to_utf8(given), std::to_string(files), in_mib(bytes)});
    }
    fs::path there = base;  // the scratch folder may not be made yet
    std::error_code ec;
    while (!there.empty() && !fs::exists(there, ec) && there != there.parent_path()) {
        there = there.parent_path();
    }
    const fs::space_info room = fs::space(there.empty() ? fs::path{"."} : there, ec);
    if (!ec && room.available < bytes) {
        throw ImportError("io-error",
                          std::format("'{}' needs {} MiB in the folder '{}' to be unpacked, {} MiB are free",
                                      to_utf8(given), in_mib(bytes), to_utf8(base), in_mib(room.available)),
                          "unpack-no-room", {to_utf8(given), in_mib(bytes), to_utf8(base), in_mib(room.available)});
    }
}

// Extracts the *.LBX entries of the archive into a new scratch folder and returns it (removed again on errors).
fs::path extract_archive(const fs::path& given, const PrepareOptions& options) {
    f::DiscStatus open_error;
    auto file = std::make_shared<f::FileSource>(given, &open_error);
    if (open_error) {
        raise_archive(*open_error);
    }
    auto zip = f::ZipArchive::open(file);
    if (!zip) {
        raise_archive(zip.error());
    }
    // Only *.LBX entries are used, by base name (a patch may keep its files in a folder); anything else is ignored.
    std::vector<const f::ZipEntry*> wanted;
    std::set<std::string> seen;
    bool any_lbx = false;  // the archive has game data files, just none of the wanted ones
    for (const f::ZipEntry& e : zip->entries()) {
        if (e.is_directory()) {
            continue;
        }
        const std::size_t slash = e.name.find_last_of("/\\");
        const std::string name = to_upper_ascii(slash == std::string::npos ? e.name : e.name.substr(slash + 1));
        if (!name.ends_with(".LBX")) {
            continue;
        }
        any_lbx = true;
        if (options.keep && !options.keep(name)) {
            continue;
        }
        if (!safe_component(name) || !seen.insert(name).second) {
            throw ImportError(
                "archive-invalid",
                std::format("'{}': the entry '{}' has an unsafe or duplicate file name", to_utf8(given), e.name),
                "archive-bad-name", {to_utf8(given), e.name});
        }
        wanted.push_back(&e);
    }
    if (wanted.empty() && any_lbx) {
        throw ImportError("nothing-needed",
                          std::format("the archive '{}' has none of the files still needed", to_utf8(given)),
                          "archive-nothing-needed", {to_utf8(given)});
    }
    if (wanted.empty()) {
        throw ImportError("no-game-data",
                          std::format("no *.LBX game data files in the archive '{}' ({} entries)", to_utf8(given),
                                      zip->entries().size()),
                          "archive-no-lbx", {to_utf8(given), std::to_string(zip->entries().size())});
    }
    const fs::path base = options.scratch_dir.empty() ? default_scratch_dir() : options.scratch_dir;
    remove_old_scratch(base);
    check_room(given, base, wanted.size(),
               std::accumulate(wanted.begin(), wanted.end(), std::uint64_t{0},
                               [](std::uint64_t n, const f::ZipEntry* e) { return n + e->size; }),
               options, "archive-invalid");
    const fs::path staging = base / (std::string(kPatchFolder) + unique_suffix());
    std::error_code ec;
    fs::create_directories(staging, ec);
    if (ec) {
        throw ImportError("io-error",
                          std::format("cannot create the scratch folder '{}': {}", to_utf8(staging), ec.message()),
                          "cannot-create-scratch", {to_utf8(staging), ec.message()});
    }
    // The folder goes again unless every entry was written.
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            if (!path.empty()) {
                std::error_code e;
                fs::remove_all(path, e);
            }
        }
    } guard{staging};
    std::size_t done = 0;
    for (const f::ZipEntry* e : wanted) {
        if (options.on_file) {
            options.on_file(e->name);
        }
        auto bytes = zip->read(*e);
        if (!bytes) {
            raise_archive(bytes.error());
        }
        const std::size_t slash = e->name.find_last_of("/\\");
        const fs::path target =
            staging / to_upper_ascii(slash == std::string::npos ? e->name : e->name.substr(slash + 1));
        std::ofstream dest(target, std::ios::binary | std::ios::trunc);
        dest.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
        dest.flush();
        if (!dest) {
            throw ImportError("io-error", std::format("write error in '{}' (disk full?)", to_utf8(target)),
                              "write-error-short", {to_utf8(target)});
        }
        if (options.progress) {
            options.progress("extract", ++done, wanted.size());
        }
    }
    guard.path.clear();
    OPENMOO2_LOG_DEBUG("content", "unpacked {} of {} entries of {} into {}", wanted.size(), zip->entries().size(),
                       log::path_str(given), log::path_str(staging));
    return staging;
}

}  // namespace

PreparedSource::PreparedSource(PreparedSource&& other) noexcept
    : root(std::move(other.root)),
      label(std::move(other.label)),
      from_disc_image(other.from_disc_image),
      from_archive(other.from_archive),
      staging_(std::move(other.staging_)) {
    other.staging_.clear();
}

PreparedSource& PreparedSource::operator=(PreparedSource&& other) noexcept {
    if (this != &other) {
        if (!staging_.empty()) {
            std::error_code ec;
            fs::remove_all(staging_, ec);
        }
        root = std::move(other.root);
        label = std::move(other.label);
        from_disc_image = other.from_disc_image;
        from_archive = other.from_archive;
        staging_ = std::move(other.staging_);
        other.staging_.clear();
    }
    return *this;
}

PreparedSource::~PreparedSource() {
    if (!staging_.empty()) {
        std::error_code ec;
        fs::remove_all(staging_, ec);
        if (ec) {
            OPENMOO2_LOG_WARN("content", "cannot remove the scratch folder '{}': {}", log::path_str(staging_),
                              ec.message());
        }
    }
}

fs::path default_scratch_dir() {
    if (const std::string over = environment_variable("OPENMOO2_SCRATCH_DIR"); !over.empty()) {
        return fs::path(over);
    }
    std::error_code ec;
    return fs::temp_directory_path(ec);
}

PreparedSource prepare_source(const fs::path& given, const PrepareOptions& options) {
    OPENMOO2_LOG_SCOPE("content::prepare_source", "given={}", to_utf8(given));
    PreparedSource out;
    std::error_code ec;
    if (!(fs::is_regular_file(given, ec) && (is_disc_image_path(given) || is_patch_archive_path(given)))) {
        out.root = find_data_root(given, options.on_file);
        out.label = to_utf8(out.root);
        OPENMOO2_LOG_DEBUG("content", "source is a folder: {}", log::path_str(out.root));
        return out;
    }

    if (is_patch_archive_path(given)) {
        out.staging_ = extract_archive(given, options);
        out.root = out.staging_;
        out.label = std::format("{} (patch archive)", to_utf8(given));
        out.from_archive = true;
        return out;
    }

    // A disc image: list its files, extract the wanted LBX files, then find the data folder.
    auto image = f::open_disc_image(given);
    if (!image) {
        raise(image.error());
    }
    auto iso = f::Iso9660::open(*image);
    if (!iso) {
        raise(iso.error());
    }
    auto files = iso->list_files();
    if (!files) {
        raise(files.error());
    }
    std::vector<const f::IsoFile*> wanted;
    bool any_lbx = false;
    for (const f::IsoFile& file : *files) {
        const std::size_t slash = file.path.rfind('/');
        const std::string name = to_upper_ascii(slash == std::string::npos ? file.path : file.path.substr(slash + 1));
        any_lbx = any_lbx || name.ends_with(".LBX");
        if (name.ends_with(".LBX") && (!options.keep || options.keep(name))) {
            wanted.push_back(&file);
        }
    }
    if (wanted.empty() && any_lbx) {
        throw ImportError("nothing-needed",
                          std::format("the disc image '{}' has none of the files still needed", to_utf8(given)),
                          "image-nothing-needed", {to_utf8(given)});
    }
    if (wanted.empty()) {
        throw ImportError("no-game-data",
                          std::format("no *.LBX game data files on the disc image '{}' (volume '{}', "
                                      "{} files)",
                                      to_utf8(given), iso->volume_id(), files->size()),
                          "image-no-lbx", {to_utf8(given), iso->volume_id(), std::to_string(files->size())});
    }

    const fs::path base = options.scratch_dir.empty() ? default_scratch_dir() : options.scratch_dir;
    remove_old_scratch(base);
    check_room(given, base, wanted.size(),
               std::accumulate(wanted.begin(), wanted.end(), std::uint64_t{0},
                               [](std::uint64_t n, const f::IsoFile* e) { return n + e->size; }),
               options, "disc-image-invalid");
    const fs::path staging = base / (std::string(kDiscFolder) + unique_suffix());
    fs::create_directories(staging, ec);
    if (ec) {
        throw ImportError("io-error",
                          std::format("cannot create the scratch folder '{}': {}", to_utf8(staging), ec.message()),
                          "cannot-create-scratch", {to_utf8(staging), ec.message()});
    }
    out.staging_ = staging;  // from here on the destructor cleans up, also when an error is thrown
    OPENMOO2_LOG_INFO("content", "extracting {} LBX files of '{}' to '{}'", wanted.size(), log::path_str(given),
                      log::path_str(staging));

    constexpr std::size_t kChunk = 1U << 20;
    std::vector<std::uint8_t> buffer(kChunk);
    std::size_t done = 0;
    for (const f::IsoFile* file : wanted) {
        if (options.on_file) {
            options.on_file(file->path);
        }
        fs::path target = staging;
        std::string rest = file->path;
        while (!rest.empty()) {
            const std::size_t slash = rest.find('/');
            const std::string part = rest.substr(0, slash);
            if (!safe_component(part)) {
                throw ImportError("disc-image-invalid",
                                  std::format("'{}': the name '{}' of a file on the disc is not a safe file name",
                                              to_utf8(given), file->path),
                                  "image-bad-name", {to_utf8(given), file->path});
            }
            target /= part;
            rest = slash == std::string::npos ? std::string{} : rest.substr(slash + 1);
        }
        fs::create_directories(target.parent_path(), ec);
        std::ofstream dest(target, std::ios::binary | std::ios::trunc);
        if (!dest) {
            throw ImportError("io-error", std::format("cannot create '{}'", to_utf8(target)), "cannot-create",
                              {to_utf8(target)});
        }
        for (std::uint64_t at = 0; at < file->size; at += kChunk) {
            if (at > 0 && options.on_file) {  // a slow disc: a stop does not wait for the whole file
                options.on_file(file->path);
            }
            const auto take = static_cast<std::size_t>(std::min<std::uint64_t>(kChunk, file->size - at));
            if (auto err = iso->read_file(*file, at, std::span<std::uint8_t>(buffer.data(), take))) {
                raise(*err);
            }
            dest.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(take));
        }
        dest.flush();
        if (!dest) {
            throw ImportError("io-error", std::format("write error in '{}' (disk full?)", to_utf8(target)),
                              "write-error-short", {to_utf8(target)});
        }
        if (options.progress) {
            options.progress("extract", ++done, wanted.size());
        }
    }
    out.root = find_data_root(staging);
    out.label = std::format("{} (disc image, volume '{}')", to_utf8(given), iso->volume_id());
    out.from_disc_image = true;
    return out;
}

}  // namespace openmoo2::content
