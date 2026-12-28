// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A package of a stranger (docs/design/campaign-next.md section 6.1): one zip archive, or an author's folder with the
// same content. It is read and never unpacked: a file comes out of it into memory when it is asked for, so no name in
// it ever becomes a path on the disk. Every limit is looked at before memory is taken, every name is compared with the
// short list of what the format allows, and what does not fit makes the whole package unusable.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/package/problem.hpp"

namespace openmoo2::formats {
class ByteSource;
class ZipArchive;
}  // namespace openmoo2::formats

namespace openmoo2::package {

inline constexpr std::uint64_t kMostPackageBytes = std::uint64_t{64} << 20;   // the file
inline constexpr std::uint64_t kMostContentBytes = std::uint64_t{256} << 20;  // everything in it together
inline constexpr std::uint64_t kMostEntryBytes = std::uint64_t{32} << 20;     // one sound or picture
inline constexpr std::uint64_t kMostTextBytes = std::uint64_t{1} << 20;       // one file of words or numbers
inline constexpr std::size_t kMostEntries = 500;
inline constexpr std::size_t kMostPassedOver = 50;  // names of files without a place that are kept
// An entry may be so many times larger than its packed bytes; small ones may be more.
inline constexpr std::uint64_t kMostGrowth = 100, kFreeGrowth = std::uint64_t{64} << 10;

// A place where a package may have files.
struct Place {
    std::string_view folder{};  // "rules/"; empty = beside the main file
    std::string_view ending{};  // ".json"
    std::uint64_t most = kMostTextBytes;
    std::string_view only{};  // the one allowed name without the ending; empty = any
    bool languages = false;   // the names are languages: "en", "pt-BR"
    bool inside = false;      // the files lie one folder deeper: "pictures/buffer0/161.png"
};

// One kind of package.
struct Format {
    std::string_view name{};  // "openmoo2-mod", the word in the main file
    int major = 1, minor = 0;
    std::string_view main_file{};  // "mod.json"
    std::string_view ending{};     // ".ommod"
    Said the_package{};            // "the mod" / "der Mod"
    std::span<const Place> places{};
};

// The place a name belongs to, or null: nothing else may be in a package.
[[nodiscard]] const Place* place_of(const Format& format, std::string_view name) noexcept;

struct PackedFile {
    std::string name{};
    std::uint64_t size = 0;
};

// Where a file of a package lies on the disk, for one that is read later and piece by piece, while the package itself
// is not kept in memory.
struct PackedPlace {
    std::filesystem::path file{};  // the archive, or the file itself in an author's folder
    std::string packed{};          // its name in the archive when it has to be unpacked; empty = it lies there as it is
    std::uint64_t at = 0, size = 0;
    bool alone = false;  // a file of its own: when it is opened, it has the size it has then
};
// Opens it again. The file may have changed meanwhile: what comes out of it must be checked like any stranger's. A
// packed one (formats::EntrySource) is unpacked only as far as somebody reads. `patience` = to wait for a file that is
// held; null, while a game runs = not at all.
[[nodiscard]] Expected<std::shared_ptr<const formats::ByteSource>, Problem> open_packed(const PackedPlace& place,
                                                                                        Patience* patience = nullptr);

class Archive {
public:
    // A file or a folder of an author. The folder's other files are left alone, links in it are not followed.
    // `patience` is shared by whoever looks at many of them; without it this one has its own.
    // `whole`: the file is read to its end at once, has its check number, and stays what it was. Else it is open on the
    // disk while this object lives, and only what somebody asks for is read: for a list of many files.
    [[nodiscard]] static Expected<std::shared_ptr<const Archive>, Problem> open(
        const Format& format, const std::filesystem::path& path, std::shared_ptr<Patience> patience = nullptr,
        bool whole = true);
    // An archive that is in memory; `name` for the log.
    [[nodiscard]] static Expected<std::shared_ptr<const Archive>, Problem> read_bytes(const Format& format,
                                                                                      std::vector<std::uint8_t> bytes,
                                                                                      std::string_view name);
    ~Archive();
    Archive(const Archive&) = delete;
    Archive& operator=(const Archive&) = delete;

    // Sorted by name; every name has a place in the format.
    [[nodiscard]] const std::vector<PackedFile>& files() const noexcept { return files_; }
    [[nodiscard]] bool has(std::string_view name) const noexcept;
    // One file; its size is that of files() or it is an error.
    [[nodiscard]] Expected<std::string, Problem> read(std::string_view name) const;

    // The same as something to look into: only what somebody reads is read and unpacked, and no check sum is looked at.
    [[nodiscard]] Expected<std::shared_ptr<const formats::ByteSource>, Problem> look_into(std::string_view name) const;
    // Of an archive that was read from memory the place names no file.
    [[nodiscard]] PackedPlace place(std::string_view name) const;

    // What lies in an author's folder and has no place in the format, by name ("rules/council.json.txt", "Rules/"):
    // left alone, but he must hear of it. Empty for an archive, where such a file is a mistake.
    [[nodiscard]] const std::vector<std::string>& passed_over() const noexcept { return passed_over_; }

    // SHA-256 of the file as it lies on the disk; empty = a folder, which may change at any time, or not read whole.
    [[nodiscard]] const std::string& sha256() const noexcept { return sha256_; }

private:
    Archive();
    [[nodiscard]] static Expected<std::shared_ptr<Archive>, Problem> read_zip(
        const Format& format, std::shared_ptr<const formats::ByteSource> file, std::string sha256,
        std::string_view name);
    std::filesystem::path folder_{};
    std::filesystem::path file_{};  // the archive on the disk
    std::shared_ptr<Patience> patience_ = std::make_shared<Patience>();
    std::unique_ptr<const formats::ZipArchive> zip_;
    std::vector<PackedFile> files_{};
    std::vector<std::string> passed_over_{};
    std::string sha256_{};
};

}  // namespace openmoo2::package
