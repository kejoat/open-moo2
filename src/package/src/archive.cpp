// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading a package without unpacking it (archive.hpp).
#include "openmoo2/package/archive.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <system_error>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/zip.hpp"
#include "openmoo2/package/names.hpp"

namespace openmoo2::package {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kLongestName = 100;
constexpr formats::ZipLimits kZipLimits{
    .entries = 2 * kMostEntries, .directory_bytes = std::uint64_t{1} << 20, .backslashes_are_slashes = true};
constexpr std::string_view kLink = " (link)";  // behind the name of a passed-over link

// The bytes of the file, taken over and not copied: it may have 64 MiB.
class OwnedBytes final : public formats::ByteSource {
public:
    OwnedBytes(std::string name, std::vector<std::uint8_t> bytes) : name_(std::move(name)), bytes_(std::move(bytes)) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return bytes_.size(); }
    [[nodiscard]] const std::string& name() const noexcept override { return name_; }
    [[nodiscard]] formats::DiscStatus read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
        if (offset > bytes_.size() || out.size() > bytes_.size() - offset) {
            return formats::DiscError{.code = formats::DiscErrorCode::out_of_range,
                                      .message = std::format("{}: {} bytes at {} are outside its {} bytes", name_,
                                                             out.size(), offset, bytes_.size())};
        }
        std::ranges::copy(std::span{bytes_}.subspan(static_cast<std::size_t>(offset), out.size()), out.begin());
        return std::nullopt;
    }

private:
    std::string name_;
    std::vector<std::uint8_t> bytes_;
};

char small_letter(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// A part of a name: small letters, digits, _ and -.
bool plain_part(std::string_view s) noexcept {
    return !s.empty() && std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

// A name for a sentence: printable and short.
std::string shown(std::string_view name) {
    constexpr std::size_t kShown = 80;
    return log::untrusted(name, kShown);
}

Unexpected<Problem> refuse(std::string file, std::string en, std::string de) {
    OPENMOO2_LOG_DEBUG("package", "refused: {}{}{}", log::untrusted(file), file.empty() ? "" : ": ",
                       log::untrusted(en));
    return Unexpected<Problem>{{.file = std::move(file), .text = {std::move(en), std::move(de)}}};
}
// A file or folder that is there and cannot be read now, or one that is no such file.
Unexpected<Problem> not_read(std::string file, const ReadError& error) {
    const bool held = error.why == ReadError::Why::unreadable;
    auto out = refuse(
        std::move(file), held ? "the file cannot be read now" : "the file cannot be read: " + error.text(),
        held ? "die Datei lässt sich gerade nicht lesen" : "die Datei lässt sich nicht lesen: " + error.text_de());
    out.error.held = held;
    return out;
}
Unexpected<Problem> folder_not_read(std::string folder) {
    auto out = refuse(std::move(folder), "the folder cannot be read now", "der Ordner lässt sich gerade nicht lesen");
    out.error.held = true;
    return out;
}
Unexpected<Problem> unreadable(const formats::DiscError& error) {
    auto out = refuse({}, std::format("the archive cannot be read: {}", shown(error.message)),
                      std::format("das Archiv ist nicht lesbar: {}", shown(error.message)));
    out.error.held = error.code == formats::DiscErrorCode::io;  // the disk, not what is in the file
    return out;
}
Unexpected<Problem> too_many(std::size_t count) {
    return refuse({}, std::format("{} files in it, at most {} are allowed", count, kMostEntries),
                  std::format("{} Dateien darin, erlaubt sind höchstens {}", count, kMostEntries));
}
// `beside` = what lies in an author's folder and has no place there: "mod.json.txt" looks like the right name while
// Windows hides the endings.
Unexpected<Problem> no_main_file(const Format& format, std::span<const std::string> beside = {}) {
    if (std::ranges::find(beside, std::string{format.main_file} + std::string{kLink}) != beside.end()) {
        return refuse(std::string{format.main_file},
                      "the file is a link, and links are not followed: put the file itself here",
                      "die Datei ist eine Verknüpfung, der nicht gefolgt wird: Lege die Datei selbst hierher");
    }
    const std::string_view stem = format.main_file.substr(0, format.main_file.find('.') + 1);
    const auto close = std::ranges::find_if(beside, [&](const std::string& name) {
        return !name.ends_with(kLink) && !name.ends_with('/') && name.size() > stem.size() &&
               std::ranges::equal(name.substr(0, stem.size()), stem, {}, small_letter);
    });
    if (close != beside.end()) {
        return refuse(
            std::string{format.main_file},
            std::format("the file is missing; here lies \"{}\", which must be called {}", shown(*close),
                        format.main_file),
            std::format("die Datei fehlt; hier liegt \"{}\", das muss {} heißen", shown(*close), format.main_file));
    }
    return refuse(std::string{format.main_file}, "the file is missing; it must lie at the top and not in a folder",
                  "die Datei fehlt; sie muss ganz oben liegen und nicht in einem Ordner");
}

// The limits of one file and of all together; `total` grows.
std::optional<Problem> too_large(const Format& format, const PackedFile& file, std::uint64_t& total) {
    const Place* place = place_of(format, file.name);
    const std::uint64_t most = place == nullptr ? 0 : place->most;
    if (file.size > most) {
        return refuse(file.name, std::format("the file has {} bytes, at most {} are allowed", file.size, most),
                      std::format("die Datei hat {} Bytes, erlaubt sind höchstens {}", file.size, most))
            .error;
    }
    total += file.size;
    if (total > kMostContentBytes) {
        return refuse({}, std::format("everything in it together is larger than {} bytes", kMostContentBytes),
                      std::format("alles darin zusammen ist größer als {} Bytes", kMostContentBytes))
            .error;
    }
    return std::nullopt;
}

// Whether the folder "rules/" of an archive is one of the format's (some programs write folders as entries).
bool known_folder(const Format& format, std::string_view name) noexcept {
    return std::ranges::any_of(format.places, [&](const Place& p) {
        return !p.folder.empty() &&
               (name == p.folder || (p.inside && name.starts_with(p.folder) &&
                                     plain_part(name.substr(p.folder.size(), name.size() - p.folder.size() - 1))));
    });
}

// What is in an author's folder: the files with a place in the format, and the names of everything else.
struct Listed {
    std::vector<PackedFile> files{};
    std::vector<std::string> others{};
    std::size_t looked_at = 0;
    std::optional<Problem> fault{};  // a folder or a file that is there and cannot be looked at
};
// One level deep, or two where the format has it.
void list_folder(const Format& format, const fs::path& folder, const std::string& inside, int levels, Listed& out) {
    constexpr std::size_t kMostLookedAt = 20 * kMostEntries;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end && out.looked_at < kMostLookedAt;
         it.increment(ec)) {
        ++out.looked_at;
        std::error_code kind_error;
        const fs::file_type kind = it->symlink_status(kind_error).type();  // of the link itself, not of its aim
        const std::string name = inside + listed_name(it->path()).value_or("");
        if (kind == fs::file_type::directory && levels > 0 && known_folder(format, name + "/")) {
            list_folder(format, it->path(), name + "/", levels - 1, out);
        } else if (kind == fs::file_type::regular && place_of(format, name) != nullptr) {
            std::error_code size_error;
            const std::uintmax_t size = it->file_size(size_error);
            if (size_error) {
                out.fault = not_read(name, ReadError{}).error;
                return;
            }
            out.files.push_back({.name = name, .size = std::uint64_t{size}});
        } else if (!name.substr(inside.size()).starts_with('.') && out.others.size() < kMostPassedOver) {
            // Names with a dot in front belong to the system or to other programs (.git).
            // A name with signs that are no letters; Linux hands out its bytes.
            const bool no_text = name.size() == inside.size() || !is_utf8(name);
            out.others.push_back(shown(no_text ? inside + "?" : name) + (kind == fs::file_type::directory ? "/"
                                                                         : kind == fs::file_type::regular
                                                                             ? std::string{}
                                                                             : std::string{kLink}));
        }
        if (out.fault) {
            return;
        }
    }
    if (ec) {  // else the numbers in it would be left out without a word
        out.fault = folder_not_read(inside).error;
    }
}

}  // namespace

const Place* place_of(const Format& format, std::string_view name) noexcept {
    if (name.size() > kLongestName) {
        return nullptr;
    }
    for (const Place& p : format.places) {
        if (!name.starts_with(p.folder) || !name.ends_with(p.ending) ||
            name.size() <= p.folder.size() + p.ending.size()) {
            continue;
        }
        std::string_view stem = name.substr(p.folder.size(), name.size() - p.folder.size() - p.ending.size());
        if (p.inside) {
            const std::size_t slash = stem.find('/');
            if (slash == std::string_view::npos || !plain_part(stem.substr(0, slash))) {
                continue;
            }
            stem.remove_prefix(slash + 1);
        }
        if (p.languages ? is_language(stem) : p.only.empty() ? plain_part(stem) : stem == p.only) {
            return &p;
        }
    }
    return nullptr;
}

Archive::Archive() = default;
Archive::~Archive() = default;

bool Archive::has(std::string_view name) const noexcept {
    return std::ranges::binary_search(files_, name, {}, [](const PackedFile& f) { return std::string_view{f.name}; });
}

Expected<std::shared_ptr<const Archive>, Problem> Archive::read_bytes(const Format& format,
                                                                      std::vector<std::uint8_t> bytes,
                                                                      std::string_view name) {
    std::string sha256 = sha256_hex(std::span<const std::uint8_t>{bytes});
    auto read = read_zip(format, std::make_shared<OwnedBytes>("archive", std::move(bytes)), std::move(sha256), name);
    if (!read) {
        return Unexpected<Problem>{read.error()};
    }
    return std::shared_ptr<const Archive>{std::move(*read)};
}

Expected<std::shared_ptr<Archive>, Problem> Archive::read_zip(const Format& format,
                                                              std::shared_ptr<const formats::ByteSource> file,
                                                              std::string sha256, std::string_view name) {
    if (file->size() > kMostPackageBytes) {
        return refuse(
            {}, std::format("the file has {} bytes, at most {} are allowed", file->size(), kMostPackageBytes),
            std::format("die Datei hat {} Bytes, erlaubt sind höchstens {}", file->size(), kMostPackageBytes));
    }
    std::shared_ptr<Archive> out(new Archive());
    out->sha256_ = std::move(sha256);
    auto zip = formats::ZipArchive::open(std::move(file), kZipLimits);
    if (!zip) {
        return unreadable(zip.error());
    }
    if (zip->entries().size() > kMostEntries) {
        return too_many(zip->entries().size());
    }
    if (const auto error = zip->check_layout()) {
        return unreadable(*error);
    }
    std::uint64_t total = 0;
    for (const formats::ZipEntry& e : zip->entries()) {
        if (e.is_directory()) {
            if (!known_folder(format, e.name) || e.size != 0) {
                return refuse(shown(e.name), "this folder does not belong into the file",
                              "dieser Ordner gehört nicht in die Datei");
            }
            continue;
        }
        if (place_of(format, e.name) == nullptr) {
            return refuse(shown(e.name),
                          "this file does not belong into the package (wrong folder, ending or name; names have small "
                          "letters, digits, _ and - only)",
                          "diese Datei gehört nicht in das Paket (falscher Ordner, falsche Endung oder falscher Name; "
                          "Namen haben nur Kleinbuchstaben, Ziffern, _ und -)");
        }
        if (e.size > kFreeGrowth && e.size / kMostGrowth > e.compressed_size) {
            return refuse(e.name, std::format("{} packed bytes would become {}", e.compressed_size, e.size),
                          std::format("aus {} gepackten Bytes würden {}", e.compressed_size, e.size));
        }
        out->files_.push_back({.name = e.name, .size = e.size});
        if (auto problem = too_large(format, out->files_.back(), total)) {
            return Unexpected<Problem>{std::move(*problem)};
        }
    }
    std::ranges::sort(out->files_, {}, &PackedFile::name);
    if (const auto twice = std::ranges::adjacent_find(out->files_, {}, &PackedFile::name); twice != out->files_.end()) {
        return refuse(twice->name, "the file is in the package twice", "die Datei ist zweimal im Paket");
    }
    if (!out->has(format.main_file)) {
        return no_main_file(format);
    }
    OPENMOO2_LOG_DEBUG("package", "{}: {} files, {} bytes in them, SHA-256 {}", log::untrusted(name),
                       out->files_.size(), total, out->sha256_);
    out->zip_ = std::make_unique<const formats::ZipArchive>(std::move(*zip));
    return out;
}

Expected<std::shared_ptr<const Archive>, Problem> Archive::open(const Format& format, const fs::path& path,
                                                                std::shared_ptr<Patience> patience, bool whole) {
    if (!patience) {
        patience = std::make_shared<Patience>();
    }
    std::error_code ec;
    if (!whole && fs::is_regular_file(path, ec)) {
        auto file = open_packed({.file = path, .alone = true}, patience.get());
        if (!file) {
            return Unexpected<Problem>{file.error()};
        }
        auto read = read_zip(format, std::move(*file), {}, path_to_text(path.filename()));
        if (!read) {
            return Unexpected<Problem>{read.error()};
        }
        (*read)->file_ = path;
        return std::shared_ptr<const Archive>{std::move(*read)};
    }
    if (!fs::is_directory(path, ec)) {
        auto bytes = openmoo2::read_file_bytes(path, kMostPackageBytes, *patience);
        if (!bytes) {
            return not_read({}, bytes.error());
        }
        std::string sha256 = sha256_hex(std::span<const std::uint8_t>{*bytes});
        auto read = read_zip(format, std::make_shared<OwnedBytes>("archive", std::move(*bytes)), std::move(sha256),
                             path_to_text(path.filename()));
        if (!read) {
            return Unexpected<Problem>{read.error()};
        }
        (*read)->file_ = path;
        return std::shared_ptr<const Archive>{std::move(*read)};
    }
    std::shared_ptr<Archive> out(new Archive());
    out->folder_ = path;
    out->patience_ = std::move(patience);
    Listed listed;
    list_folder(format, path, {}, 2, listed);
    if (listed.fault) {
        return Unexpected<Problem>{std::move(*listed.fault)};
    }
    out->files_ = std::move(listed.files);
    out->passed_over_ = std::move(listed.others);
    std::ranges::sort(out->passed_over_);
    std::ranges::sort(out->files_, {}, &PackedFile::name);
    if (out->files_.size() > kMostEntries) {
        return too_many(out->files_.size());
    }
    std::uint64_t total = 0;
    for (const PackedFile& f : out->files_) {
        if (auto problem = too_large(format, f, total)) {
            return Unexpected<Problem>{std::move(*problem)};
        }
    }
    if (!out->has(format.main_file)) {
        return no_main_file(format, out->passed_over_);
    }
    OPENMOO2_LOG_DEBUG("package", "folder {}: {} files, {} bytes", log::path_str(path), out->files_.size(), total);
    return std::shared_ptr<const Archive>{std::move(out)};
}

Expected<std::string, Problem> Archive::read(std::string_view name) const {
    const auto known = std::ranges::find(files_, name, &PackedFile::name);
    if (known == files_.end()) {
        return refuse(shown(name), "the file is missing", "die Datei fehlt");
    }
    if (zip_) {
        const auto entry = std::ranges::find(zip_->entries(), name, &formats::ZipEntry::name);
        const auto bytes = zip_->read(*entry);
        if (!bytes) {
            return refuse(known->name, std::format("damaged: {}", shown(bytes.error().message)),
                          std::format("beschädigt: {}", shown(bytes.error().message)));
        }
        return std::string{bytes->begin(), bytes->end()};
    }
    auto text = openmoo2::read_file_text(folder_ / path_from_text(known->name), known->size, *patience_);
    if (!text) {
        return not_read(known->name, text.error());
    }
    return std::move(*text);
}

Expected<std::shared_ptr<const formats::ByteSource>, Problem> Archive::look_into(std::string_view name) const {
    if (!zip_ && has(name)) {
        return open_packed(place(name), patience_.get());
    }
    if (!has(name)) {
        return refuse(shown(name), "the file is missing", "die Datei fehlt");
    }
    const auto bytes = zip_->look_into(*std::ranges::find(zip_->entries(), name, &formats::ZipEntry::name));
    if (!bytes) {
        return unreadable(bytes.error());
    }
    return *bytes;
}

PackedPlace Archive::place(std::string_view name) const {
    const auto known = std::ranges::find(files_, name, &PackedFile::name);
    if (known == files_.end()) {
        return {};
    }
    if (!zip_) {
        return {.file = folder_ / path_from_text(known->name), .size = known->size, .alone = true};
    }
    const auto entry = std::ranges::find(zip_->entries(), name, &formats::ZipEntry::name);
    if (entry->method == 0) {
        if (const auto at = zip_->data_at(*entry)) {
            return {.file = file_, .at = *at, .size = known->size};
        }
    }
    return {.file = file_, .packed = known->name, .size = known->size};
}

Expected<std::shared_ptr<const formats::ByteSource>, Problem> open_packed(const PackedPlace& place,
                                                                          Patience* patience) {
    const std::string name = place.packed.empty() ? path_to_text(place.file.filename()) : place.packed;
    const auto changed = [&name] {
        return refuse(name, "the file has changed since it was looked at",
                      "die Datei hat sich geändert, seit sie angesehen wurde");
    };
    formats::DiscStatus error;
    std::shared_ptr<const formats::ByteSource> whole = std::make_shared<formats::FileSource>(place.file, &error);
    std::error_code ec;
    while (error && patience != nullptr && fs::exists(place.file, ec) && patience->wait()) {
        error.reset();
        whole = std::make_shared<formats::FileSource>(place.file, &error);
    }
    if (error) {
        return not_read(name, ReadError{});
    }
    if (place.alone) {
        return whole;
    }
    if (place.packed.empty()) {
        if (place.at > whole->size() || place.size > whole->size() - place.at) {
            return changed();
        }
        return std::shared_ptr<const formats::ByteSource>{
            std::make_shared<formats::PartSource>(std::move(whole), place.at, place.size)};
    }
    const auto zip = formats::ZipArchive::open(std::move(whole), kZipLimits);
    if (!zip) {
        return unreadable(zip.error());
    }
    const auto entry = std::ranges::find(zip->entries(), place.packed, &formats::ZipEntry::name);
    if (entry == zip->entries().end() || entry->size != place.size || entry->size > kMostEntryBytes) {
        return changed();
    }
    const auto bytes = zip->look_into(*entry);
    if (!bytes) {
        return unreadable(bytes.error());
    }
    return *bytes;
}

}  // namespace openmoo2::package
