// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The archives of the data folder: listing, opening (the last few are kept), fonts and palettes.
#include "openmoo2/viewer/catalog.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::viewer {
namespace {
namespace fs = std::filesystem;
// Archives kept in memory.
constexpr std::size_t kCacheSize = 4;

std::string stem_of(std::string_view upper) {
    return std::string(upper.ends_with(".LBX") ? upper.substr(0, upper.size() - 4) : upper);
}

// Changes needed to turn one name into the other, for "did you mean".
std::size_t edit_distance(std::string_view a, std::string_view b) {
    std::vector<std::size_t> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        row[j] = j;
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diag = row[0];
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t up = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diag + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diag = up;
        }
    }
    return row[b.size()];
}

}  // namespace

std::string did_you_mean(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        out += i == 0 ? "; did you mean " : (i + 1 == names.size() ? " or " : ", ");
        out += names[i];
    }
    return names.empty() ? out : out + "?";
}

std::string counted(std::size_t n, std::string_view singular, std::string_view plural) {
    return std::format("{} {}", n, n == 1 ? singular : plural);
}

std::string upper_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

Catalog::Catalog(fs::path dir) : dir_(std::move(dir)) {
    std::error_code ec;
    for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (!it->is_regular_file(ec2)) {
            continue;
        }
        const std::string name = upper_ascii(listed_name(it->path()).value_or(""));
        if (name.size() > 4 && name.ends_with(".LBX")) {
            archives_.push_back({name, it->file_size(ec2), it->path()});
        }
    }
    if (ec) {
        error_ = std::format("cannot read the data folder '{}': {}", dir_.string(), ec.message());
        OPENMOO2_LOG_DEBUG("viewer", "{}", error_);  // the caller prints error() once
    } else if (archives_.empty()) {
        error_ = std::format("no *.LBX files in '{}' (import your game first: openmoo2-tool import)", dir_.string());
    }
    std::ranges::sort(archives_, {}, &ArchiveInfo::name);
    summaries_.resize(archives_.size());
    OPENMOO2_LOG_DEBUG("viewer", "data folder '{}': {} archives", log::path_str(dir_), archives_.size());
}

std::optional<std::size_t> Catalog::find(std::string_view name) const {
    const std::string up = upper_ascii(name);
    const auto it = std::ranges::find(archives_, up, &ArchiveInfo::name);
    if (it == archives_.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(it - archives_.begin());
}

std::vector<std::string> Catalog::similar_names(std::string_view name, std::size_t max) const {
    const std::string want = stem_of(upper_ascii(name));
    if (want.empty()) {
        return {};
    }
    const std::size_t limit = std::max<std::size_t>(2, want.size() / 3);
    std::vector<std::pair<std::size_t, std::string>> scored;
    for (const ArchiveInfo& a : archives_) {
        const std::string have = stem_of(a.name);
        const bool prefix = want.size() >= 2 && (have.starts_with(want) || want.starts_with(have));
        const std::size_t d = edit_distance(want, have);
        if (prefix || d <= limit) {
            scored.emplace_back(prefix ? std::min<std::size_t>(d, 1) : d + 1, a.name);
        }
    }
    std::ranges::sort(scored);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < scored.size() && i < max; ++i) {
        out.push_back(scored[i].second);
    }
    return out;
}

Expected<ArchiveHandle, std::string> Catalog::open(std::string_view name) {
    const std::string up = upper_ascii(name);
    for (auto it = cache_.begin(); it != cache_.end(); ++it) {
        if ((*it)->name == up) {
            cache_.splice(cache_.begin(), cache_, it);
            return cache_.front();
        }
    }
    const auto index = find(up);
    if (!index) {
        OPENMOO2_LOG_DEBUG("viewer", "archive '{}' is not in the data folder", log::untrusted(up));
        return Unexpected<std::string>{
            std::format("archive '{}' is not in '{}'{}", up, dir_.string(), did_you_mean(similar_names(up, 3)))};
    }
    const fs::path path = archives_[*index].path;
    auto file = formats::read_lbx_file(path);
    if (!file) {
        return Unexpected<std::string>{file.error().message};
    }
    auto handle = std::make_shared<const OpenArchive>(OpenArchive{up, std::move(*file)});
    cache_.push_front(handle);
    while (cache_.size() > kCacheSize) {
        cache_.pop_back();
    }
    OPENMOO2_LOG_DEBUG("viewer", "opened {} ({} entries)", up, handle->file.archive.count());
    return handle;
}

// What a file holds, from its first 8 bytes: a video, an archive with its entry count, or neither.
std::string Catalog::summary(std::size_t index) {
    if (index >= archives_.size()) {
        return {};
    }
    std::string& cached = summaries_[index];
    if (!cached.empty()) {
        return cached;
    }
    std::ifstream in(archives_[index].path, std::ios::binary);
    std::array<std::uint8_t, 8> head{};
    in.read(reinterpret_cast<char*>(head.data()), head.size());
    if (in.gcount() < 8) {
        cached = "too short";
    } else if (head[0] == 'S' && head[1] == 'M' && head[2] == 'K') {
        cached = "video";
    } else if (head[2] == 0xAD && head[3] == 0xFE && head[4] == 0 && head[5] == 0) {
        cached = counted(static_cast<std::size_t>(head[0] | (head[1] << 8)), "entry", "entries");
    } else {
        cached = "not an archive";
    }
    return cached;
}

Expected<formats::PaletteEntry, std::string> Catalog::font_palette(std::size_t n) {
    auto a = open("FONTS.LBX");
    if (!a) {
        return Unexpected<std::string>{a.error()};
    }
    const auto& entries = (*a)->file.archive.entries;
    if (n + 1 >= entries.size()) {
        return Unexpected<std::string>{
            std::format("FONTS.LBX has no palette {} (it has {} entries)", n, entries.size())};
    }
    auto pe = formats::parse_palette_entry(entries[n + 1], std::format("FONTS.LBX:{}", n + 1));
    if (!pe) {
        return Unexpected<std::string>{pe.error().message};
    }
    return *pe;
}

std::size_t Catalog::font_palette_count() {
    auto a = open("FONTS.LBX");
    if (!a || (*a)->file.kind != formats::LbxFileKind::archive) {
        return 0;
    }
    const std::size_t n = (*a)->file.archive.count();
    return n > 1 ? n - 1 : 0;
}

Expected<formats::FontFile, std::string> Catalog::fonts(std::string_view archive) {
    auto a = open(archive);
    if (!a) {
        return Unexpected<std::string>{a.error()};
    }
    if ((*a)->file.kind != formats::LbxFileKind::archive || (*a)->file.archive.count() == 0) {
        return Unexpected<std::string>{std::format("{} is not an archive with a font entry", archive)};
    }
    auto ff = formats::parse_font_file((*a)->file.archive.entries[0], std::format("{}:0", (*a)->name));
    if (!ff) {
        return Unexpected<std::string>{ff.error().message};
    }
    return *ff;
}

}  // namespace openmoo2::viewer
