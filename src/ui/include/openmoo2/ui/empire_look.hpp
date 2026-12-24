// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How every coloured picture and text gets the colours of the empires 9 to 13 (#616, docs/design/more-empires.md
// section 4.1). The player's data has each coloured picture eight times. For a new colour the picture or the text of
// one of the eight is taken and its colour ramp replaced, in memory only. A screen shows 256 colours: entries of its
// palette that nothing on it uses get exact shades, the others are the nearest ones it has. For the colours 0 to 7
// everything here gives back what it got.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::ui {

class Assets;
class Surface;

inline constexpr std::size_t kDataColours = static_cast<std::size_t>(sim::kDataColours);
inline constexpr std::size_t kAllColours = static_cast<std::size_t>(sim::kEmpireColours);
[[nodiscard]] constexpr bool is_new_colour(std::size_t colour) noexcept {
    return colour >= kDataColours && colour < kAllColours;
}

// ---- screens ------------------------------------------------------------------------------------------------------

// A palette entry no picture and no text of a screen uses: it gets the shade of `colour` that the entry `of` has for
// the old colour the new ones are made from.
struct SpareEntry {
    std::uint8_t entry = 0;
    std::uint8_t colour = 0;
    std::uint8_t of = 0;
};

// How one screen (one palette) shows the new colours.
struct EmpireScreen {
    std::uint8_t like = 2;  // the old colour whose pictures and texts they are made from
    std::uint8_t main = 0;  // its usual entry: becomes the new colour itself, others darker or lighter
    // Entries that change while the screen shows (ships, planets, landscapes): used only where they are spare ones.
    std::uint8_t shifting_first = 255;
    std::uint8_t shifting_last = 255;
    std::array<std::uint8_t, 8> old{};  // the usual entries of the eight old colours: no new one may look like them
    std::span<const SpareEntry> spare{};
};

// The palettes; `old` and `main` are entries of the tables beside the drawing code.
extern const EmpireScreen kMapEmpires;  // galaxy map with its boxes, fleets and leaders screen
extern const EmpireScreen kPlanetsEmpires;
extern const EmpireScreen kColoniesEmpires;  // the lists with the small star map
extern const EmpireScreen kColonyEmpires;    // colony screen and ground battle: texts
extern const EmpireScreen kGroundEmpires;    // the soldiers' pictures on the same palette
extern const EmpireScreen kRacesEmpires;
extern const EmpireScreen kReportEmpires;
extern const EmpireScreen kInfoEmpires;
extern const EmpireScreen kAudienceEmpires;
extern const EmpireScreen kSeatEmpires;    // several players at one computer
extern const EmpireScreen kBannerEmpires;  // new game: the banners

// Puts the exact shades into the screen's spare entries. Only for a picture that shows a new colour: with up to eight
// empires a palette is never touched.
void add_empire_colours(formats::Vga6Palette& palette, const EmpireScreen& screen);
void add_empire_colours(Surface& surface, const EmpireScreen& screen);
// On the map's palettes the entries from here on (eleven) hold the new colours; the planets of a star leave them alone.
inline constexpr std::size_t kMapSpareFirst = 243;
[[nodiscard]] bool map_has_new_colours(const formats::Vga6Palette& palette);
// The colours of the map with the exact shades in it: for pictures made before anything is drawn.
[[nodiscard]] Expected<formats::Vga6Palette, std::string> map_empire_palette(Assets& assets);

// The colours of a screen whose palette comes with a picture, with the exact shades in it.
[[nodiscard]] formats::Vga6Palette empire_palette(const std::optional<formats::PalettePart>& part,
                                                  const EmpireScreen& screen);

// ---- texts and lines ----------------------------------------------------------------------------------------------

// The palette entries of one empire: `row()` is the row of a table per old colour, `ink(entry)` turns an entry of that
// row into the empire's. For the old colours nothing changes.
class EmpireInk {
public:
    EmpireInk(const formats::Vga6Palette& palette, const EmpireScreen& screen, std::size_t colour);
    [[nodiscard]] std::size_t row() const noexcept { return row_; }
    [[nodiscard]] std::uint8_t operator()(int entry) const noexcept {
        const auto e = static_cast<std::uint8_t>(entry);
        return map_ ? (*map_)[e] : e;
    }
    // All pixels of a picture (blend classes of a see-through one stay).
    [[nodiscard]] render::Sprite sprite(const render::Sprite& picture) const;

private:
    std::size_t row_ = 0;
    std::shared_ptr<const std::array<std::uint8_t, 256>> map_{};  // null: an old colour
};

// ---- pictures -----------------------------------------------------------------------------------------------------

// The picture of an empire's colour out of a row of eight: entry `first` + `stride` * colour. A new colour takes the
// one of `screen.like` in its own shades of `palette` (that of the screen, after add_empire_colours).
[[nodiscard]] Expected<std::shared_ptr<const render::Sprite>, std::string> empire_sprite(
    Assets& assets, std::string_view archive, std::size_t first, std::size_t stride, std::size_t colour,
    std::size_t frame, const formats::Vga6Palette& palette, const EmpireScreen& screen);

// The same for a row by picture number (sim::colour_picture): 8 and what follows are pictures of their own, for
// monsters, for a star of nobody and for a black hole.
[[nodiscard]] Expected<std::shared_ptr<const render::Sprite>, std::string> marker_sprite(
    Assets& assets, std::string_view archive, std::size_t first, std::size_t picture, std::size_t frame,
    const formats::Vga6Palette& palette, const EmpireScreen& screen);
// The pictures of a row of star markers: 0..10, then those of the new colours if the screen shows any.
[[nodiscard]] constexpr bool has_marker(std::size_t picture, bool new_colours) noexcept {
    constexpr std::size_t kDataMarkers = 11;
    return picture < kDataMarkers || (new_colours && picture >= static_cast<std::size_t>(sim::kFirstNewPicture));
}

// Ships have a drawing of their own per colour and a palette part with it. `picture` is a picture number
// (sim::colour_picture, 8 = the ships of nobody). A new colour uses the drawings of the old one that looks most
// different from it.
[[nodiscard]] std::size_t ship_block(std::size_t picture) noexcept;
// The palette part of the ships of an empire: the entry `palette_entry` of its block of `per_colour` pictures. The
// first 16 colours, the painted parts of the hull, become the new colour's ramp, the next 16, its metal, a plain grey.
[[nodiscard]] Expected<std::optional<formats::PalettePart>, std::string> ship_colours(
    Assets& assets, std::string_view archive, std::size_t per_colour, std::size_t palette_entry, std::size_t colour);

}  // namespace openmoo2::ui
