#pragma once
// Pictures and palettes of the imported data for the screens, decoded once and kept (docs/design/ui-screens.md). A
// screen's factory loads everything it draws through this, so drawing itself never fails.
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"

namespace openmoo2::ui {

inline constexpr std::string_view kFontArchive = "FONTS.LBX";

class Assets {
public:
    explicit Assets(content::DataFiles& files) : files_(&files) {}

    // Header (size, frame count, palette part) of a picture entry. Errors name the archive, entry and problem.
    [[nodiscard]] Expected<std::shared_ptr<const formats::Picture>, std::string> picture(std::string_view archive,
                                                                                         std::size_t entry);
    // The stored frame `frame` of a picture entry, ready to draw with the original's rules.
    [[nodiscard]] Expected<std::shared_ptr<const render::Sprite>, std::string> sprite(std::string_view archive,
                                                                                      std::size_t entry,
                                                                                      std::size_t frame = 0);
    // Palette n of the font archive (entry n + 1; docs/re/formats/lbx-palettes.md), with its 20 mouse cursors.
    [[nodiscard]] Expected<std::shared_ptr<const formats::PaletteEntry>, std::string> font_palette(std::size_t n);

    // The six fonts of the font archive (entry 0), glyphs decoded once.
    [[nodiscard]] Expected<std::shared_ptr<const render::FontSet>, std::string> fonts();

    // The 16 blend colours of the font archive (entry 0), for translucent pictures (Surface::set_blend_colours).
    [[nodiscard]] Expected<std::array<formats::BlendColour, formats::kFontBlendCount>, std::string> blend_colours();

private:
    using Key = std::tuple<std::string, std::size_t, std::size_t>;
    content::DataFiles* files_;
    std::map<std::tuple<std::string, std::size_t>, std::shared_ptr<const formats::Picture>> pictures_;
    std::map<Key, std::shared_ptr<const render::Sprite>> sprites_;
    std::map<std::size_t, std::shared_ptr<const formats::PaletteEntry>> palettes_;
    std::shared_ptr<const render::FontSet> fonts_;
};

}  // namespace openmoo2::ui
