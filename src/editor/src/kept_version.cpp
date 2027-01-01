// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading and writing one whole version of a campaign (kept_version.hpp).
#include "openmoo2/editor/kept_version.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/formats/zip.hpp"

namespace openmoo2::editor {
namespace {

constexpr std::string_view kReadme = "readme.txt";
constexpr int kFormat = 1;
constexpr std::array<std::string_view, 3> kKinds{"saved", "day", "outside"};
constexpr std::string_view kHead =
    "One whole version of a campaign, kept by the campaign editor of OpenMOO2.\n"
    "Do not change it: the lines below hold the check sum of each file.\n";

// No version is larger: whoever writes one has read it within these limits (storage.cpp).
constexpr std::uint64_t kMostContent = std::uint64_t{65} << 20;
constexpr std::size_t kMostEntries = 1000;

const BeforeEachStep* watching = nullptr;  // tests only, one thread

// The readme: a head for people, then one line "key: value" for each thing; the last one is the sum of all before it.
std::string readme_of(const KeptVersion& v) {
    std::string out{kHead};
    const auto line = [&out](std::string_view key, std::string_view value) {
        out += std::format("{}: {}\n", key, value);
    };
    line("format", std::to_string(kFormat));
    line("kind", kKinds[static_cast<std::size_t>(v.kind) % kKinds.size()]);
    line("time", v.time);
    line("program", v.program);
    line("done", v.done ? "yes" : "no");
    for (const auto& [name, hash] : hashes_of(v.files)) {
        line("file", hash + " " + name);
    }
    for (const auto& [name, hash] : v.before) {
        line("before", hash + " " + name);
    }
    line("sum", sha256_hex(out));
    return out;
}

// What the readme says; `listed` gets the hash of each file that must be there.
Expected<KeptVersion, Unread> read_readme(std::string_view text, Hashes& listed) {
    if (!text.starts_with(kHead)) {
        return Unexpected{Unread::damaged};
    }
    KeptVersion out;
    out.done = false;
    bool summed = false;
    std::size_t at = kHead.size();
    while (at < text.size() && !summed) {
        const std::size_t end = text.find('\n', at), colon = text.find(": ", at);
        if (end == std::string_view::npos || colon == std::string_view::npos || colon > end) {
            return Unexpected{Unread::damaged};
        }
        const std::string_view key = text.substr(at, colon - at), value = text.substr(colon + 2, end - colon - 2);
        const auto hash_into = [&value](Hashes& hashes) {
            const std::size_t gap = value.find(' ');
            if (gap != std::string_view::npos) {
                hashes[std::string{value.substr(gap + 1)}] = std::string{value.substr(0, gap)};
            }
        };
        if (key == "format") {
            int format = 0;
            std::from_chars(value.data(), value.data() + value.size(), format);
            if (format != kFormat) {
                return Unexpected{format > kFormat ? Unread::newer : Unread::damaged};
            }
        } else if (key == "kind") {
            const auto kind = std::ranges::find(kKinds, value);
            if (kind == kKinds.end()) {
                return Unexpected{Unread::damaged};
            }
            out.kind = static_cast<VersionKind>(kind - kKinds.begin());
        } else if (key == "time") {
            out.time = value;
        } else if (key == "program") {
            out.program = value;
        } else if (key == "done") {
            out.done = value == "yes";
        } else if (key == "file") {
            hash_into(listed);
        } else if (key == "before") {
            hash_into(out.before);
        } else if (key == "sum") {
            summed = value == sha256_hex(text.substr(0, at)) && end + 1 == text.size();
            if (!summed) {
                return Unexpected{Unread::damaged};
            }
        }
        at = end + 1;
    }
    return summed ? Expected<KeptVersion, Unread>{std::move(out)} : Unexpected{Unread::damaged};
}

Expected<KeptVersion, Unread> version_in(std::span<const std::uint8_t> bytes) {
    const auto zip = formats::ZipArchive::open(std::make_shared<formats::MemorySource>("a kept version", bytes),
                                               {.entries = kMostEntries});
    std::uint64_t all = 0;  // looked at before any memory is taken; ours are stored, never packed
    for (const formats::ZipEntry& entry : zip ? zip->entries() : std::vector<formats::ZipEntry>{}) {
        all += entry.method == 0 ? std::min(entry.size, kMostContent) : kMostContent + 1;
    }
    if (!zip || all > kMostContent) {
        return Unexpected{Unread::damaged};
    }
    campaign::PackageFiles files;
    std::string readme;
    for (const formats::ZipEntry& entry : zip->entries()) {
        const auto content = zip->read(entry);
        if (!content) {
            return Unexpected{Unread::damaged};
        }
        std::string text(content->begin(), content->end());
        if (entry.name == kReadme) {
            readme = std::move(text);
        } else {
            files.files.emplace_back(entry.name, std::move(text));
        }
    }
    Hashes listed;
    auto out = read_readme(readme, listed);
    if (!out) {
        return out;
    }
    std::ranges::sort(files.files);
    if (hashes_of(files) != listed || files.files.size() != listed.size()) {
        return Unexpected{Unread::damaged};
    }
    out->files = std::move(files);
    return out;
}

}  // namespace

Hashes hashes_of(const campaign::PackageFiles& files) {
    Hashes out;
    for (const auto& [name, text] : files.files) {
        out[name] = sha256_hex(text);
    }
    return out;
}

Expected<KeptVersion, Unread> read_version(const std::filesystem::path& file) {
    const auto bytes = read_file_bytes(file, 2 * kMostContent, kPatience);
    if (!bytes) {
        const auto why = bytes.error().why;
        return Unexpected{why == ReadError::Why::missing      ? Unread::missing
                          : why == ReadError::Why::unreadable ? Unread::held
                                                              : Unread::damaged};
    }
    auto out = version_in(*bytes);
    if (!out) {
        OPENMOO2_LOG_WARN("editor", "'{}' is no whole version of a campaign", log::path_str(file));
    }
    return out;
}

std::optional<FileProblem> write_version(const std::filesystem::path& file, const KeptVersion& version,
                                         const std::function<bool()>& ready) {
    const std::string readme = readme_of(version);
    std::vector<formats::ZipFile> entries{{.name = std::string{kReadme}, .bytes = bytes_of(readme)}};
    for (const auto& [name, text] : version.files.files) {
        entries.push_back({.name = name, .bytes = bytes_of(text)});
    }
    const std::vector<std::uint8_t> bytes = formats::write_stored_zip(entries);
    // What could not be read again is never put in the place of what can be.
    if (const auto back = version_in(bytes); !back || hashes_of(back->files) != hashes_of(version.files)) {
        OPENMOO2_LOG_ERROR("editor", "'{}': the new version cannot be read again", log::path_str(file));
        return FileProblem::write;
    }
    BeforeEachStep::now();
    std::error_code ec;  // without the folder the writing itself fails and says so
    std::filesystem::create_directories(file.parent_path(), ec);
    if (!ready) {
        return make_file(file, bytes);
    }
    return replace_file_when(file, bytes, [&ready] {
        BeforeEachStep::now();
        return ready();
    });
}

BeforeEachStep::BeforeEachStep(std::function<void()> step) : step_(std::move(step)) {
    watching = this;
}
BeforeEachStep::~BeforeEachStep() {
    watching = nullptr;
}
void BeforeEachStep::now() {
    if (watching != nullptr) {
        watching->step_();
    }
}

}  // namespace openmoo2::editor
