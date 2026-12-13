#include "openmoo2/viewer/catalog.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>

#include "openmoo2/core/log.hpp"

namespace openmoo2::viewer {
namespace {
namespace fs = std::filesystem;
constexpr std::size_t kCacheSize = 4;
}  // namespace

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
        const std::string name = upper_ascii(it->path().filename().string());
        if (name.size() > 4 && name.ends_with(".LBX")) {
            archives_.push_back({name, it->file_size(ec2), it->path()});
        }
    }
    if (ec) {
        error_ = std::format("cannot read the data folder '{}': {}", dir_.string(), ec.message());
        OPENMOO2_LOG_WARN("viewer", "{}", error_);
    } else if (archives_.empty()) {
        error_ = std::format("no *.LBX files in '{}' (import your game first: openmoo2-tool import)", dir_.string());
    }
    std::ranges::sort(archives_, {}, &ArchiveInfo::name);
    summaries_.resize(archives_.size());
}

std::optional<std::size_t> Catalog::find(std::string_view name) const {
    const std::string up = upper_ascii(name);
    const auto it = std::ranges::find(archives_, up, &ArchiveInfo::name);
    if (it == archives_.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(it - archives_.begin());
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
        return Unexpected<std::string>{std::format("archive '{}' is not in '{}'", up, dir_.string())};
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
        cached = std::format("{} entries", head[0] | (head[1] << 8));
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
