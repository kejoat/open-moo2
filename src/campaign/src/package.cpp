// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The files of a campaign from a folder or a save (package.hpp).
#include "openmoo2/campaign/package.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <optional>
#include <system_error>

#include "checks.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"

namespace openmoo2::campaign {
namespace {

constexpr std::string_view kMain = "campaign.json", kTextFolder = "text/", kTextEnding = ".json";
constexpr std::size_t kMostTextFiles = 30;

// The language of "text/en.json", nothing for any other name.
std::optional<std::string_view> text_language(std::string_view name) {
    if (!name.starts_with(kTextFolder) || !name.ends_with(kTextEnding) ||
        name.size() <= kTextFolder.size() + kTextEnding.size()) {
        return std::nullopt;
    }
    name.remove_prefix(kTextFolder.size());
    name.remove_suffix(kTextEnding.size());
    return is_language(name) ? std::optional{name} : std::nullopt;
}

// A whole file, at most kMaxTextFile bytes; `name` is what the message calls it.
Expected<std::string, std::string> read_file(const std::filesystem::path& path, std::string_view name) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : std::streamoff{-1};
    if (size < 0) {
        return Unexpected{std::format("{}: the file cannot be opened", name)};
    }
    if (static_cast<std::uint64_t>(size) > kMaxTextFile) {
        return Unexpected{std::format("{}: the file has {} bytes, at most {} are allowed", name, size, kMaxTextFile)};
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    in.seekg(0);
    in.read(text.data(), size);
    if (!in && size != 0) {
        return Unexpected{std::format("{}: the file cannot be read", name)};
    }
    return text;
}

// Numbers of 32 bits, low byte first, and texts with their length in front.
void put32(std::vector<std::uint8_t>& out, std::size_t value) {
    for (int k = 0; k < 4; ++k) {
        out.push_back(static_cast<std::uint8_t>((value >> (8 * k)) & 0xFFU));
    }
}
void put_text(std::vector<std::uint8_t>& out, std::string_view text) {
    put32(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}
// The next number or text; false when the bytes end before.
bool take32(std::span<const std::uint8_t>& in, std::size_t& value) {
    if (in.size() < 4) {
        return false;
    }
    value = std::size_t{in[0]} | (std::size_t{in[1]} << 8) | (std::size_t{in[2]} << 16) | (std::size_t{in[3]} << 24);
    in = in.subspan(4);
    return true;
}
bool take_text(std::span<const std::uint8_t>& in, std::string& text) {
    std::size_t size = 0;
    if (!take32(in, size) || size > in.size()) {
        return false;
    }
    text.assign(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(size));
    in = in.subspan(size);
    return true;
}

}  // namespace

const std::string* PackageFiles::find(std::string_view name) const noexcept {
    const auto found = std::ranges::find_if(files, [&](const auto& f) { return f.first == name; });
    return found == files.end() ? nullptr : &found->second;
}

std::string sentences_of(const std::vector<Problem>& problems) {
    std::string out;
    for (const Problem& p : problems) {
        out += (out.empty() ? "" : "\n") + p.sentence();
    }
    return out;
}

Expected<PackageFiles, std::string> read_folder(const std::filesystem::path& path) {
    std::error_code ec;
    const std::filesystem::path folder = std::filesystem::is_directory(path, ec) ? path : path.parent_path();
    PackageFiles out;
    auto main = read_file(folder / "campaign.json", kMain);
    if (!main) {
        return Unexpected{main.error()};
    }
    std::size_t total = main->size();
    out.files.emplace_back(kMain, std::move(*main));
    const std::filesystem::path texts = folder / "text";
    for (auto it = std::filesystem::directory_iterator(texts, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        std::error_code kind;
        const std::u8string plain = it->path().filename().generic_u8string();
        const std::string name = std::string{kTextFolder} + std::string{plain.begin(), plain.end()};
        if (!text_language(name) || it->is_symlink(kind) || !it->is_regular_file(kind)) {
            continue;
        }
        if (out.files.size() > kMostTextFiles) {
            return Unexpected{std::format("more than {} files of texts", kMostTextFiles)};
        }
        auto text = read_file(it->path(), name);
        if (!text) {
            return Unexpected{text.error()};
        }
        total += text->size();
        out.files.emplace_back(name, std::move(*text));
    }
    if (total > kMaxPackedSize) {
        return Unexpected{
            std::format("the campaign has {} bytes of text files, at most {} are allowed", total, kMaxPackedSize)};
    }
    std::ranges::sort(out.files);
    OPENMOO2_LOG_DEBUG("campaign", "{}: {} files, {} bytes", log::path_str(folder), out.files.size(), total);
    return out;
}

Expected<std::shared_ptr<const Package>, std::vector<Problem>> open_package(PackageFiles files) {
    std::vector<Problem> problems;
    const std::string* main = files.find(kMain);
    if (main == nullptr) {
        problems.push_back({.file = std::string{kMain}, .text = "the file is missing"});
        return Unexpected{std::move(problems)};
    }
    ReadResult read = read_campaign(*main, kMain);
    problems = std::move(read.problems);
    auto out = std::make_shared<Package>();
    for (const auto& [name, text] : files.files) {
        const auto language = text_language(name);
        if (!language) {
            continue;
        }
        // The checks look at the languages of "languages" only, so no other one may be shown.
        if (read.campaign && std::ranges::find(read.campaign->languages, *language) == read.campaign->languages.end()) {
            if (room_for(problems, true)) {
                problems.push_back(
                    {.warning = true,
                     .file = name,
                     .text = std::format("the language {} is not in \"languages\": the file is not used", *language)});
            }
            continue;
        }
        out->texts.read(*language, text, name, problems);
    }
    if (read.campaign) {
        out->campaign = std::move(*read.campaign);
        out->texts.set_default_language(out->campaign.default_language);
        check_texts(out->campaign, out->texts, problems);
    }
    if (std::ranges::any_of(problems, [](const Problem& p) { return !p.warning; })) {
        return Unexpected{std::move(problems)};
    }
    out->warnings = std::move(problems);
    const std::vector<std::uint8_t> packed = pack_files(files);
    out->sha256 = sha256_hex(std::span<const std::uint8_t>{packed});
    out->files = std::move(files);
    OPENMOO2_LOG_INFO("campaign", "campaign {} {} opened: {} stations, {} warnings, SHA-256 {}", out->campaign.id,
                      out->campaign.version, out->campaign.stations.size(), out->warnings.size(), out->sha256);
    return std::shared_ptr<const Package>{std::move(out)};
}

std::vector<std::uint8_t> pack_files(const PackageFiles& files) {
    std::vector<std::uint8_t> out;
    put32(out, files.files.size());
    for (const auto& [name, text] : files.files) {
        put_text(out, name);
        put_text(out, text);
    }
    return out;
}

Expected<PackageFiles, std::string> unpack_files(std::span<const std::uint8_t> bytes) {
    constexpr std::size_t kRoomForNames = 4096;
    std::size_t count = 0;
    PackageFiles out;
    if (bytes.size() > kMaxPackedSize + kRoomForNames || !take32(bytes, count) || count > kMostTextFiles + 1) {
        return Unexpected{std::format("the campaign in the save is damaged ({} bytes, {} files)", bytes.size(), count)};
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::string name, text;
        if (!take_text(bytes, name) || !take_text(bytes, text) || (name != kMain && !text_language(name)) ||
            out.find(name) != nullptr) {
            return Unexpected{std::format("the campaign in the save is damaged at file {} of {}", i + 1, count)};
        }
        out.files.emplace_back(std::move(name), std::move(text));
    }
    if (!bytes.empty()) {
        return Unexpected{std::format("the campaign in the save has {} bytes too many", bytes.size())};
    }
    return out;
}

}  // namespace openmoo2::campaign
