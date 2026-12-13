#include "openmoo2/ui/assets.hpp"

#include <format>

#include "openmoo2/content/paths.hpp"

namespace openmoo2::ui {

Expected<std::shared_ptr<const formats::Picture>, std::string> Assets::picture(std::string_view archive,
                                                                               std::size_t entry) {
    const std::string up = content::to_upper_ascii(archive);
    if (auto it = pictures_.find({up, entry}); it != pictures_.end()) {
        return it->second;
    }
    auto bytes = files_->entry(up, entry);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto pic = formats::parse_picture(*bytes, std::format("{}:{}", up, entry));
    if (!pic) {
        return Unexpected<std::string>{pic.error().message};
    }
    auto shared = std::make_shared<const formats::Picture>(std::move(*pic));
    pictures_.emplace(std::make_tuple(up, entry), shared);
    return shared;
}

Expected<std::shared_ptr<const render::Sprite>, std::string> Assets::sprite(std::string_view archive, std::size_t entry,
                                                                            std::size_t frame) {
    const std::string up = content::to_upper_ascii(archive);
    if (auto it = sprites_.find({up, entry, frame}); it != sprites_.end()) {
        return it->second;
    }
    auto pic = picture(up, entry);
    if (!pic) {
        return Unexpected<std::string>{pic.error()};
    }
    auto bytes = files_->entry(up, entry);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto s = render::make_sprite(*bytes, **pic, frame, std::format("{}:{}", up, entry));
    if (!s) {
        return Unexpected<std::string>{s.error().message};
    }
    auto shared = std::make_shared<const render::Sprite>(std::move(*s));
    sprites_.emplace(std::make_tuple(up, entry, frame), shared);
    return shared;
}

Expected<std::shared_ptr<const formats::PaletteEntry>, std::string> Assets::font_palette(std::size_t n) {
    if (auto it = palettes_.find(n); it != palettes_.end()) {
        return it->second;
    }
    auto bytes = files_->entry(kFontArchive, n + 1);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto p = formats::parse_palette_entry(*bytes, std::format("{}:{}", kFontArchive, n + 1));
    if (!p) {
        return Unexpected<std::string>{p.error().message};
    }
    auto shared = std::make_shared<const formats::PaletteEntry>(*p);
    palettes_.emplace(n, shared);
    return shared;
}

}  // namespace openmoo2::ui
