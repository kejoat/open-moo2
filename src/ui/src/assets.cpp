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

Expected<std::shared_ptr<const render::FontSet>, std::string> Assets::fonts() {
    if (fonts_) {
        return fonts_;
    }
    auto bytes = files_->entry(kFontArchive, 0);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    const std::string name = std::format("{}:0", kFontArchive);
    auto file = formats::parse_font_file(*bytes, name);
    if (!file) {
        return Unexpected<std::string>{file.error().message};
    }
    auto set = render::make_font_set(*file, name);
    if (!set) {
        return Unexpected<std::string>{set.error().message};
    }
    fonts_ = std::make_shared<const render::FontSet>(std::move(*set));
    return fonts_;
}

Expected<std::array<formats::BlendColour, formats::kFontBlendCount>, std::string> Assets::blend_colours() {
    auto bytes = files_->entry(kFontArchive, 0);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto file = formats::parse_font_file(*bytes, std::format("{}:0", kFontArchive));
    if (!file) {
        return Unexpected<std::string>{file.error().message};
    }
    return file->blends;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::h_strings() {
    if (h_strings_) {
        return h_strings_;
    }
    auto bytes = files_->entry(kHStringArchive, 0);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto table = formats::parse_string_table(*bytes, std::format("{}:0", kHStringArchive));
    if (!table) {
        return Unexpected<std::string>{table.error().message};
    }
    h_strings_ = std::make_shared<const formats::StringTable>(std::move(*table));
    return h_strings_;
}

Expected<std::shared_ptr<const formats::StringTable>, std::string> Assets::e_strings() {
    if (e_strings_) {
        return e_strings_;
    }
    auto bytes = files_->entry(kEStringArchive, 0);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    auto table = formats::parse_string_table(*bytes, std::format("{}:0", kEStringArchive));
    if (!table) {
        return Unexpected<std::string>{table.error().message};
    }
    e_strings_ = std::make_shared<const formats::StringTable>(std::move(*table));
    return e_strings_;
}

Expected<std::shared_ptr<const std::vector<std::string>>, std::string> Assets::tech_names() {
    if (tech_names_) {
        return tech_names_;
    }
    auto bytes = files_->entry(kTechNameArchive, 0);
    if (!bytes) {
        return Unexpected<std::string>{bytes.error()};
    }
    tech_names_ = std::make_shared<const std::vector<std::string>>(formats::packed_strings(*bytes));
    return tech_names_;
}

}  // namespace openmoo2::ui
