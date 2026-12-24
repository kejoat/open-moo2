// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colours of the empires 9 to 13 in pictures, texts and palettes.
#include "openmoo2/ui/empire_look.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/empire_colours.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kNewColours = kAllColours - kDataColours;
static_assert(kNewEmpireColours.size() == kNewColours);

// ---- shades: in OKLab, where equal steps look equally large --------------------------------------------------------

struct Lab {
    float l = 0, a = 0, b = 0;
};

// A channel from 0 to 1 in linear light.
float linear(float v) noexcept {
    return v <= 0.04045F ? v / 12.92F : std::pow((v + 0.055F) / 1.055F, 2.4F);
}

Lab to_lab(float red, float green, float blue) noexcept {
    const float r = linear(red);
    const float g = linear(green);
    const float b = linear(blue);
    const float l = std::cbrt(0.4122214708F * r + 0.5363325363F * g + 0.0514459929F * b);
    const float m = std::cbrt(0.2119034982F * r + 0.6806995451F * g + 0.1073969566F * b);
    const float s = std::cbrt(0.0883024619F * r + 0.2817188376F * g + 0.6299787005F * b);
    return {0.2104542553F * l + 0.7936177850F * m - 0.0040720468F * s,
            1.9779984951F * l - 2.4285922050F * m + 0.4505937099F * s,
            0.0259040371F * l + 0.7827717662F * m - 0.8086757660F * s};
}
Lab to_lab(const formats::Vga6& c) noexcept {
    return to_lab(static_cast<float>(c.r) / 63.0F, static_cast<float>(c.g) / 63.0F, static_cast<float>(c.b) / 63.0F);
}
Lab new_colour(std::size_t colour) {
    const EmpireRgb& c = kNewEmpireColours.at(colour - kDataColours);
    return to_lab(static_cast<float>(c.r) / 255.0F, static_cast<float>(c.g) / 255.0F, static_cast<float>(c.b) / 255.0F);
}

// The nearest six-bit colour.
formats::Vga6 to_vga(const Lab& c) noexcept {
    const auto cube = [](float v) { return v * v * v; };
    const float l = cube(c.l + 0.3963377774F * c.a + 0.2158037573F * c.b);
    const float m = cube(c.l - 0.1055613458F * c.a - 0.0638541728F * c.b);
    const float s = cube(c.l - 0.0894841775F * c.a - 1.2914855480F * c.b);
    const auto six = [](float v) {
        v = std::clamp(v, 0.0F, 1.0F);
        const float coded = v <= 0.0031308F ? v * 12.92F : 1.055F * std::pow(v, 1.0F / 2.4F) - 0.055F;
        return static_cast<std::uint8_t>(std::lround(coded * 63.0F));
    };
    return {six(4.0767416621F * l - 3.3077115913F * m + 0.2309699292F * s),
            six(-1.2684380046F * l + 2.6097574011F * m - 0.3413193965F * s),
            six(-0.0041960863F * l - 0.7034186147F * m + 1.7076147010F * s)};
}

// Hue and strength count twice, as they do for the eye.
float distance(const Lab& p, const Lab& q) noexcept {
    return std::hypot(p.l - q.l, 2.0F * (p.a - q.a), 2.0F * (p.b - q.b));
}

// The colour itself for `step` 0, darker towards -1 (black), lighter towards 1 (white).
Lab shaded(const Lab& to, float step) noexcept {
    const float k = 1.0F - std::abs(step);
    return {to.l * k + std::max(step, 0.0F), to.a * k, to.b * k};
}

// A pixel of a picture in the old colour `main`, in the new colour `to`: darker and lighter by the same steps, and grey
// stays grey. What is only partly coloured (a shine) becomes that part of the new colour.
struct Shade {
    Lab lab{};
    float coloured = 0;  // 0 grey .. 1 as coloured as `main`
};
Shade shade(const Lab& pixel, const Lab& main, const Lab& to) noexcept {
    constexpr float kStronger =
        1.35F;  // the new colours are pale: a pixel nearly as coloured as `main` takes them whole
    const float strength = main.a * main.a + main.b * main.b;
    if (pixel.l <= 0 || main.l <= 0 || main.l >= 1 || strength <= 0) {
        return {pixel, 0};
    }
    // How much of the old colour's own hue the pixel has, for its lightness.
    const float part = (pixel.a * main.a + pixel.b * main.b) / strength * main.l / pixel.l;
    const float coloured = std::clamp(part * kStronger, 0.0F, 1.0F);
    // Lighter than the old colour itself: whiter only as far as it is less coloured.
    const Lab full =
        shaded(to, pixel.l <= main.l ? pixel.l / main.l - 1.0F
                                     : std::min((pixel.l - main.l) / (1.0F - main.l), 1.0F) * (1.0F - coloured));
    return {{pixel.l + (full.l - pixel.l) * coloured, full.a * coloured, full.b * coloured}, coloured};
}

// ---- the tables of the last palettes -------------------------------------------------------------------------------

constexpr float kGrey = 0.12F;    // less coloured than this: the pixel is a grey one and stays
constexpr float kBright = 0.85F;  // shades from here on must not look like an old empire's colour
constexpr float kTooNear = 0.1F;  // ... which is nearer than this (OKLab)

using InkMap = std::array<std::uint8_t, 256>;

// The entry of the screen's palette for every entry of a picture or text in the old colour `screen.like`.
InkMap make_map(const formats::Vga6Palette& palette, const EmpireScreen& screen, std::size_t colour) {
    std::array<Lab, 256> labs{};
    std::ranges::transform(palette, labs.begin(), [](const formats::Vga6& c) { return to_lab(c); });
    const Lab to = new_colour(colour);
    const Lab& main = labs.at(screen.main);
    // Which entries may be used, and which of them look like an old empire.
    std::array<bool, 256> usable{};
    std::array<bool, 256> like_old{};
    for (std::size_t e = 1; e < labs.size(); ++e) {
        usable.at(e) = e < screen.shifting_first || e > screen.shifting_last;
        like_old.at(e) = std::ranges::any_of(
            screen.old, [&](std::uint8_t o) { return o != 0 && distance(labs.at(e), labs.at(o)) < kTooNear; });
    }
    for (const SpareEntry& s : screen.spare) {
        usable.at(s.entry) = true;
    }
    InkMap out{};
    for (std::size_t v = 0; v < out.size(); ++v) {
        out.at(v) = static_cast<std::uint8_t>(v);
        const Shade wanted = shade(labs.at(v), main, to);
        if (v == 0 || wanted.coloured < kGrey) {
            continue;
        }
        const bool bright = wanted.coloured > 0.5F && wanted.lab.l >= kBright * to.l;
        float best = 1e9F;
        for (std::size_t e = 1; e < labs.size(); ++e) {
            const float d = distance(labs.at(e), wanted.lab);
            if (usable.at(e) && d < best && !(bright && like_old.at(e))) {
                best = d;
                out.at(v) = static_cast<std::uint8_t>(e);
            }
        }
    }
    return out;
}

// The tables of one palette. They are asked for at every text of every picture, so the last palettes keep theirs.
struct Kept {
    const EmpireScreen* screen = nullptr;
    formats::Vga6Palette palette{};
    std::array<std::shared_ptr<const InkMap>, kNewColours> maps{};
};

std::shared_ptr<const InkMap> kept_map(const formats::Vga6Palette& palette, const EmpireScreen& screen,
                                       std::size_t colour) {
    constexpr std::size_t kPlaces = 4;
    thread_local std::array<Kept, kPlaces> kept{};
    thread_local std::size_t oldest = 0;
    auto place = std::ranges::find_if(kept, [&](const Kept& k) { return k.screen == &screen && k.palette == palette; });
    if (place == kept.end()) {
        place = kept.begin() + static_cast<std::ptrdiff_t>(oldest);
        oldest = (oldest + 1) % kPlaces;
        *place = {.screen = &screen, .palette = palette};
    }
    auto& map = place->maps.at(colour - kDataColours);
    if (!map) {
        map = std::make_shared<const InkMap>(make_map(palette, screen, colour));
    }
    return map;
}

// ---- the screens --------------------------------------------------------------------------------------------------

// Spare entries, five per shade: the shade `shades[k]` of the colours 8 to 12.
template <std::size_t N, std::size_t K>
constexpr std::array<SpareEntry, N> spread(const std::array<std::uint8_t, N>& entries,
                                           const std::array<std::uint8_t, K>& shades) {
    static_assert(N <= K * kNewColours);
    std::array<SpareEntry, N> out{};
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = {entries[i], static_cast<std::uint8_t>(kDataColours + i % kNewColours), shades[i / kNewColours]};
    }
    return out;
}

// Found by a search over all pictures, pointers and text colours of each screen; tests/ui/empire_look_test.cpp looks
// for them in the pictures again.
// Fleets and leaders share pictures and boxes with the map, so only entries free on all of them count: the five
// colours, a darker shade of each and a dark one of cyan, which the map's own blue would replace worst.
constexpr auto kMapSpare = spread(std::to_array<std::uint8_t>({249, 250, 251, 252, 253, 243, 244, 245, 246, 247, 248}),
                                  std::to_array<std::uint8_t>({116, 113, 111}));
// The rows have six shades per old empire; the second is nearly the first and is given away (planets_list_screen.cpp).
constexpr auto kPlanetsSpare =
    spread(std::to_array<std::uint8_t>({208, 214, 232, 244, 250}), std::to_array<std::uint8_t>({223}));
constexpr auto kColoniesSpare =
    spread(std::to_array<std::uint8_t>({45, 46, 47, 48, 61, 73, 74, 254}), std::to_array<std::uint8_t>({234, 232}));
// Only two are free there: for lime, which would else look like the old green, and cream. The others come near enough.
// The soldiers need a darker lime more.
constexpr std::array<SpareEntry, 2> kColonySpare{{{254, 9, 234}, {243, 12, 234}}};
constexpr std::array<SpareEntry, 2> kGroundSpare{{{254, 9, 197}, {243, 9, 195}}};
constexpr auto kRacesSpare =
    spread(std::to_array<std::uint8_t>({192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206}),
           std::to_array<std::uint8_t>({147, 149, 150}));
constexpr auto kReportSpare = spread(std::to_array<std::uint8_t>({62, 63, 65, 66, 68, 69, 71, 72, 73, 74}),
                                     std::to_array<std::uint8_t>({147, 149}));
constexpr auto kInfoSpare =
    spread(std::to_array<std::uint8_t>({47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 61, 62}),
           std::to_array<std::uint8_t>({214, 212, 211}));
constexpr auto kAudienceSpare = spread(std::to_array<std::uint8_t>({226, 228, 232, 237, 246, 247, 249, 251, 254}),
                                       std::to_array<std::uint8_t>({253, 252}));
constexpr auto kSeatSpare =
    spread(std::to_array<std::uint8_t>({169, 171, 177, 181, 182, 186, 187, 196, 199, 201, 202, 208, 212,
                                        213, 216, 220, 222, 223, 224, 226, 227, 228, 242, 244, 245}),
           std::to_array<std::uint8_t>({128, 127, 126, 129, 124}));
constexpr auto kBannerSpare =
    spread(std::to_array<std::uint8_t>({167, 169, 170, 171, 172, 173, 202, 203, 204, 205, 249, 250, 251, 252, 253,
                                        254, 255, 31,  32,  33,  34,  39,  40,  42,  94,  95,  121, 122, 123, 125}),
           std::to_array<std::uint8_t>({237, 222, 225, 228, 231, 234}));

constexpr std::array<std::uint8_t, 8> kMapOld{79, 104, 116, 22, 67, 154, 51, 91};
constexpr std::array<std::uint8_t, 8> kFrameOld{67, 139, 147, 38, 61, 95, 106, 47};
constexpr std::array<std::uint8_t, 8> kColonyOld{238, 187, 234, 102, 251, 156, 242, 0};

}  // namespace

// The entries 192 to 255 of the map's palettes hold the ships' or the planets' colours, 1 to 79 of the colony's the
// landscape, 192 to 255 of the report's the picture of a technology.
constexpr EmpireScreen kMapEmpires{
    .main = 116, .shifting_first = 192, .shifting_last = 255, .old = kMapOld, .spare = kMapSpare};
constexpr EmpireScreen kPlanetsEmpires{
    .main = 223, .old = {211, 217, 223, 229, 235, 241, 247, 253}, .spare = kPlanetsSpare};
constexpr EmpireScreen kColoniesEmpires{
    .main = 234, .old = {238, 221, 234, 110, 133, 214, 241, 158}, .spare = kColoniesSpare};
constexpr EmpireScreen kColonyEmpires{
    .main = 234, .shifting_first = 1, .shifting_last = 79, .old = kColonyOld, .spare = kColonySpare};
constexpr EmpireScreen kGroundEmpires{
    .main = 197, .shifting_first = 1, .shifting_last = 79, .old = kColonyOld, .spare = kGroundSpare};
constexpr EmpireScreen kRacesEmpires{.main = 147, .old = kFrameOld, .spare = kRacesSpare};
constexpr EmpireScreen kReportEmpires{
    .main = 147, .shifting_first = 191, .shifting_last = 255, .old = kFrameOld, .spare = kReportSpare};
constexpr EmpireScreen kInfoEmpires{.main = 214, .old = {198, 206, 214, 222, 230, 238, 246, 254}, .spare = kInfoSpare};
constexpr EmpireScreen kAudienceEmpires{
    .main = 253, .old = {243, 240, 253, 227, 245, 235, 244, 241}, .spare = kAudienceSpare};
constexpr EmpireScreen kSeatEmpires{.main = 128, .old = {116, 122, 128, 134, 140, 146, 152, 158}, .spare = kSeatSpare};
constexpr EmpireScreen kBannerEmpires{.main = 237, .shifting_first = 207, .shifting_last = 237, .spare = kBannerSpare};

// The exact shades in the spare entries; the old colour is read before anything is written.
void add_empire_colours(formats::Vga6Palette& palette, const EmpireScreen& screen) {
    const formats::Vga6Palette from = palette;
    for (const SpareEntry& s : screen.spare) {
        palette.at(s.entry) =
            to_vga(shade(to_lab(from.at(s.of)), to_lab(from.at(screen.main)), new_colour(s.colour)).lab);
    }
}

void add_empire_colours(Surface& surface, const EmpireScreen& screen) {
    formats::Vga6Palette palette = surface.palette();
    add_empire_colours(palette, screen);
    surface.set_palette(palette);
}

bool map_has_new_colours(const formats::Vga6Palette& palette) {
    for (std::size_t k = 0; k < kNewColours; ++k) {
        if (palette.at(kMapSpare.at(k).entry) != to_vga(new_colour(kDataColours + k))) {
            return false;
        }
    }
    return true;
}

Expected<formats::Vga6Palette, std::string> map_empire_palette(Assets& assets) {
    auto palette = assets.font_palette(0);
    if (!palette) {
        return Unexpected<std::string>{palette.error()};
    }
    formats::Vga6Palette out = (*palette)->colours;
    add_empire_colours(out, kMapEmpires);
    return out;
}

formats::Vga6Palette empire_palette(const std::optional<formats::PalettePart>& part, const EmpireScreen& screen) {
    formats::Vga6Palette out{};
    for (std::size_t i = 0; part && i < part->colours.size() && part->start + i < out.size(); ++i) {
        out.at(part->start + i) = part->colours[i];
    }
    add_empire_colours(out, screen);
    return out;
}

// ---- texts and pictures --------------------------------------------------------------------------------------------

// A colour outside the thirteen keeps its low bits, as in the original.
EmpireInk::EmpireInk(const formats::Vga6Palette& palette, const EmpireScreen& screen, std::size_t colour)
    : row_(is_new_colour(colour) ? screen.like : colour % kDataColours) {
    if (is_new_colour(colour)) {
        map_ = kept_map(palette, screen, colour);
    }
}

render::Sprite EmpireInk::sprite(const render::Sprite& picture) const {
    render::Sprite out = picture;
    if (map_) {
        for (std::uint8_t& v : out.bytes) {
            v = picture.translucent && v >= formats::kBlendFirst ? v : (*map_)[v];
        }
    }
    return out;
}

Expected<std::shared_ptr<const render::Sprite>, std::string> empire_sprite(Assets& assets, std::string_view archive,
                                                                           std::size_t first, std::size_t stride,
                                                                           std::size_t colour, std::size_t frame,
                                                                           const formats::Vga6Palette& palette,
                                                                           const EmpireScreen& screen) {
    if (!is_new_colour(colour)) {
        return assets.sprite(archive, first + stride * colour, frame);
    }
    const std::size_t entry = first + stride * screen.like;
    auto picture = assets.sprite(archive, entry, frame);
    if (!picture) {
        return picture;
    }
    OPENMOO2_LOG_TRACE("ui", "picture {}:{} frame {} made for colour {}", archive, entry, frame, colour);
    return std::make_shared<const render::Sprite>(EmpireInk(palette, screen, colour).sprite(**picture));
}

Expected<std::shared_ptr<const render::Sprite>, std::string> marker_sprite(Assets& assets, std::string_view archive,
                                                                           std::size_t first, std::size_t picture,
                                                                           std::size_t frame,
                                                                           const formats::Vga6Palette& palette,
                                                                           const EmpireScreen& screen) {
    const auto colour = sim::picture_colour(static_cast<int>(picture));
    return colour ? empire_sprite(assets, archive, first, 1, *colour, frame, palette, screen)
                  : assets.sprite(archive, first + picture, frame);
}

// The old colours farthest from cyan, lime, lilac, salmon and cream among those with a plain metal hull.
std::size_t ship_block(std::size_t picture) noexcept {
    constexpr std::array<std::size_t, kNewColours> kBlocks{0, 6, 1, 2, 4};
    const auto colour = sim::picture_colour(static_cast<int>(picture));
    return colour && is_new_colour(*colour) ? kBlocks[*colour - kDataColours] : picture;
}

Expected<std::optional<formats::PalettePart>, std::string> ship_colours(Assets& assets, std::string_view archive,
                                                                        std::size_t per_colour,
                                                                        std::size_t palette_entry, std::size_t colour) {
    const std::size_t block =
        is_new_colour(colour) ? ship_block(sim::colour_picture(static_cast<int>(colour))) : colour;
    auto picture = assets.picture(archive, block * per_colour + palette_entry);
    if (!picture) {
        return Unexpected<std::string>{picture.error()};
    }
    std::optional<formats::PalettePart> part = (*picture)->palette;
    if (part && is_new_colour(colour)) {
        // From nearly black over the colour itself to nearly white, as the ramps of the old colours.
        constexpr std::size_t kPainted = 16;
        constexpr std::size_t kMain = 10;
        constexpr float kDarkest = -0.78F;
        constexpr float kLightest = 0.6F;
        const Lab to = new_colour(colour);
        for (std::size_t i = 0; i < std::min(kPainted, part->colours.size()); ++i) {
            const float step =
                i <= kMain ? kDarkest * static_cast<float>(kMain - i) / static_cast<float>(kMain)
                           : kLightest * static_cast<float>(i - kMain) / static_cast<float>(kPainted - 1 - kMain);
            part->colours[i] = to_vga(shaded(to, step));
        }
        // The metal of the hull behind them loses the tint of the old colour and gets a little of the new one.
        constexpr std::size_t kMetal = 32;
        constexpr float kTint = 0.2F;
        for (std::size_t i = kPainted; i < std::min(kMetal, part->colours.size()); ++i) {
            const float l = to_lab(part->colours[i]).l;
            part->colours[i] = to_vga({l, to.a * kTint * l, to.b * kTint * l});
        }
    }
    return part;
}

}  // namespace openmoo2::ui
