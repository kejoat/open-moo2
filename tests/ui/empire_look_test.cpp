// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colours of the empires 9 to 13 in every picture (#616, docs/design/more-empires.md section 4.1): nothing changes
// for the old eight, no picture uses the palette entries that are given away, and on every screen the new colours look
// like no other empire's. With OPENMOO2_LOOK_DIR the hidden case writes a sheet per kind of picture with all 13
// colours: game data, never published.
#include "openmoo2/ui/empire_look.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "colour_sight.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/empire_colours.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using test::Eye;
using test::Triple;

namespace {

// Ramps of all kinds, made up: the entries 110 to 119 are dark to light green, 1 to 29 grey, the rest a colour cube.
formats::Vga6Palette made_up_palette() {
    formats::Vga6Palette p{};
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        p[i] = {static_cast<std::uint8_t>(v % 7 * 10), static_cast<std::uint8_t>(v / 7 % 7 * 10),
                static_cast<std::uint8_t>(v / 49 * 10)};
    }
    for (std::uint8_t i = 1; i < 30; ++i) {
        p[i] = {static_cast<std::uint8_t>(2 * i), static_cast<std::uint8_t>(2 * i), static_cast<std::uint8_t>(2 * i)};
    }
    for (std::uint8_t i = 0; i < 10; ++i) {
        p[110U + i] = {0, static_cast<std::uint8_t>(9 + 6 * i), 0};
    }
    return p;
}

formats::Vga6 exact(std::size_t colour) {
    const ui::EmpireRgb& c = ui::kNewEmpireColours.at(colour - ui::kDataColours);
    const auto six = [](std::uint8_t v) { return static_cast<std::uint8_t>((v * 63 + 127) / 255); };
    return {six(c.r), six(c.g), six(c.b)};
}

// One screen with its palette, the archives whose pictures stand on it (entries: none = all) and its text entries.
struct Shown {
    std::string name{};
    const ui::EmpireScreen* screen = nullptr;
    formats::Vga6Palette palette{};
    struct Pictures {
        std::string archive{};
        std::vector<std::size_t> entries{};
    };
    std::vector<Pictures> pictures{};
    int pointer_palette = 0;
    // The smallest distance of a new colour to any other must be this, per colour sight. Where it is under the 4 to 5
    // of the old eight among themselves the reason stands beside it.
    std::array<double, 4> least{};
};

// The palette part of a picture over another palette.
formats::Vga6Palette over(ui::Assets& assets, formats::Vga6Palette palette, std::string_view archive,
                          std::size_t entry) {
    const auto picture = assets.picture(archive, entry);
    REQUIRE(picture);
    ui::Surface s;
    s.set_palette(palette);
    if ((*picture)->palette) {
        s.apply(*(*picture)->palette);
    }
    return s.palette();
}

std::vector<std::size_t> range(std::size_t first, std::size_t count) {
    std::vector<std::size_t> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = first + i;
    }
    return out;
}

// All screens that show an empire's colour, but the battle: its two sides have palette parts of their own.
std::vector<Shown> all_screens(ui::Assets& assets) {
    const auto font = [&](std::size_t n) {
        const auto p = assets.font_palette(n);
        REQUIRE(p);
        return (*p)->colours;
    };
    std::vector<Shown> out;
    const formats::Vga6Palette map = over(assets, font(0), "BUFFER0.LBX", 0);
    out.push_back({"map",
                   &ui::kMapEmpires,
                   map,
                   {{"BUFFER0.LBX"}, {"STARBG.LBX"}, {"FLEET.LBX"}, {"OFFICER.LBX"}, {"MAINPUPS.LBX"}},
                   0,
                   {19, 9, 10, 9}});
    out.push_back(
        {"planets", &ui::kPlanetsEmpires, over(assets, {}, "PLNTSUM.LBX", 0), {{"PLNTSUM.LBX"}}, 0, {21, 8, 13, 11}});
    out.push_back({"colonies",
                   &ui::kColoniesEmpires,
                   over(assets, {}, "COLSUM.LBX", 0),
                   {{"COLSUM.LBX"}, {"GSTAR.LBX", range(23, 10)}, {"RACEICON.LBX"}, {"COLONY2.LBX"}},
                   0,
                   {16, 5, 10, 4}});
    Shown colony{"colony",
                 &ui::kColonyEmpires,
                 font(1),
                 {{"COLONY.LBX"},
                  {"COLONY2.LBX"},
                  {"COLSYSDI.LBX"},
                  {"COLPUPS.LBX"},
                  {"RACEICON.LBX"},
                  {"PLANETS.LBX"},
                  {"COLGCBT.LBX"}},
                 1,
                 {10, 4, 4, 6}};
    for (int k = 0; k < 5; ++k) {
        colony.pictures.push_back({std::format("BLDG{}.LBX", k)});
    }
    out.push_back(colony);
    // Red-weak eyes see lime as this yellow: a frame round a portrait with its name, never the colour alone.
    out.push_back({"races", &ui::kRacesEmpires, over(assets, {}, "RACES.LBX", 0), {{"RACES.LBX"}}, 0, {18, 0, 4, 8}});
    out.push_back({"report",
                   &ui::kReportEmpires,
                   over(assets, {}, "RACERPRT.LBX", 0),
                   {{"RACERPRT.LBX"}, {"APP_PICS.LBX"}},
                   0,
                   {18, 0, 4, 8}});
    out.push_back({"info", &ui::kInfoEmpires, over(assets, {}, "INFO.LBX", 1), {{"INFO.LBX"}}, 0, {14, 5, 5, 7}});
    out.push_back({"seats",
                   &ui::kSeatEmpires,
                   font(11),
                   {{"MULTIGM.LBX", {0, 19, 20, 21}}, {"MULTIGM.LBX", range(46, 104)}},
                   11,
                   {14, 5, 5, 7}});
    out.push_back({"banner",
                   &ui::kBannerEmpires,
                   over(assets, over(assets, font(9), "RACEOPT.LBX", 0), "RACESEL.LBX", 32),
                   {{"RACEOPT.LBX", {0}}, {"RACESEL.LBX", {32}}, {"RACESEL.LBX", range(34, 104)}},
                   9,
                   {}});
    for (std::size_t race = 0; race < 13; ++race) {
        out.push_back({std::format("audience {}", race),
                       &ui::kAudienceEmpires,
                       over(assets, {}, "DIPLOMAT.LBX", race),
                       {{"DIPLOMAT.LBX"}},
                       0,
                       {14, 5, 5, 7}});
    }
    return out;
}

// Which values the pixels of the pictures have.
std::array<bool, 256> used_by(ui::Assets& assets, const Shown::Pictures& pictures) {
    std::array<bool, 256> used{};
    std::vector<std::size_t> entries = pictures.entries;
    if (entries.empty()) {
        const auto archive = assets.files().archive(pictures.archive);
        REQUIRE(archive);
        entries = range(0, (*archive)->count());
    }
    for (const std::size_t e : entries) {
        const auto bytes = assets.files().entry(pictures.archive, e);
        if (!bytes) {
            continue;
        }
        const auto picture = formats::parse_picture(*bytes);
        if (!picture) {
            continue;  // not a picture: tables between them
        }
        for (std::size_t f = 0; f < picture->frame_count; ++f) {
            const auto frame = formats::decode_frame_alone(*bytes, *picture, f);
            for (std::size_t i = 0; frame && i < frame->pixels.size(); ++i) {
                if (frame->mask[i] != 0) {
                    used[frame->pixels[i]] = true;
                }
            }
        }
    }
    return used;
}

}  // namespace

TEST_CASE("empire look: the eight colours of the data stay as they are (#616)", "[ui][empires]") {
    const formats::Vga6Palette palette = made_up_palette();
    render::Sprite picture;
    picture.size = {16, 16};
    picture.coding = render::Sprite::Coding::raw;
    for (int v = 0; v < 256; ++v) {
        picture.bytes.push_back(static_cast<std::uint8_t>(v));
    }
    for (std::size_t colour = 0; colour < ui::kDataColours; ++colour) {
        const ui::EmpireInk ink(palette, ui::kMapEmpires, colour);
        CHECK(ink.row() == colour);
        CHECK(ink.sprite(picture).bytes == picture.bytes);
        CHECK(sim::colour_picture(static_cast<int>(colour)) == colour);
        CHECK(ui::ship_block(colour) == colour);
    }
    CHECK(ui::ship_block(8) == 8);  // the ships of nobody
}

TEST_CASE("empire look: new colours come out of the green ones, dark to light (#616)", "[ui][empires]") {
    formats::Vga6Palette palette = made_up_palette();
    CHECK_FALSE(ui::map_has_new_colours(palette));
    const formats::Vga6Palette before = palette;
    ui::add_empire_colours(palette, ui::kMapEmpires);
    CHECK(ui::map_has_new_colours(palette));
    for (std::size_t i = 0; i < palette.size(); ++i) {
        INFO("entry " << i);
        CHECK((palette[i] == before[i] || (i >= ui::kMapSpareFirst && i < ui::kMapSpareFirst + 11)));
    }
    for (std::size_t colour = ui::kDataColours; colour < ui::kAllColours; ++colour) {
        INFO("colour " << colour);
        const ui::EmpireInk ink(palette, ui::kMapEmpires, colour);
        CHECK(ink.row() == ui::kMapEmpires.like);
        CHECK(palette[ink(ui::kMapEmpires.main)] == exact(colour));
        CHECK(ink(0) == 0);
        CHECK(ink(12) == 12);  // grey
        const auto light = [&](int entry) {
            const formats::Vga6& c = palette[ink(entry)];
            return c.r + c.g + c.b;
        };
        CHECK(light(111) < light(113));
        CHECK(light(113) < light(116));
    }
}

TEST_CASE("empire look: picture numbers keep empires and monsters apart (#616)", "[ui][empires]") {
    for (int colour = 0; colour < sim::kEmpireColours; ++colour) {
        CHECK(sim::picture_colour(sim::colour_picture(colour)) == colour);
    }
    for (int other = sim::kDataColours; other < sim::kFirstNewPicture; ++other) {
        CHECK_FALSE(sim::picture_colour(other));
    }
    CHECK_FALSE(sim::picture_colour(-1));
    CHECK_FALSE(sim::picture_colour(sim::kPictureNumbers));
}

TEST_CASE("empire look: every new colour has its shape, monsters and nobody have none (#616)",
          "[ui][empires][access]") {
    ui::set_access_look({.signs = true});
    const auto drawn = [](std::size_t picture) {
        ui::Surface s;
        s.set_palette(made_up_palette());
        ui::draw_picture_sign(s, {100, 100}, picture);
        std::vector<std::uint8_t> box;
        for (std::int32_t y = 95; y <= 105; ++y) {
            for (std::int32_t x = 95; x <= 105; ++x) {
                box.push_back(s.pixels().at({x, y}));
            }
        }
        return box;
    };
    const std::vector<std::uint8_t> nothing(121, 0);
    std::vector<std::vector<std::uint8_t>> shapes;
    for (int colour = 0; colour < sim::kEmpireColours; ++colour) {
        shapes.push_back(drawn(sim::colour_picture(colour)));
        CHECK(shapes.back() != nothing);
        CHECK(std::ranges::count(shapes, shapes.back()) == 1);
    }
    for (std::size_t other = 8; other < 16; ++other) {
        CHECK(drawn(other) == nothing);
    }
    ui::set_access_look({});
}

TEST_CASE("empire look: no picture uses the palette entries given to the new colours (needs MOO2_LBX_DIR)",
          "[ui][empires][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    for (const Shown& shown : all_screens(assets)) {
        if (shown.name.starts_with("audience") && shown.name != "audience 0") {
            continue;  // one archive for all of them
        }
        for (const Shown::Pictures& pictures : shown.pictures) {
            const std::array<bool, 256> used = used_by(assets, pictures);
            for (const ui::SpareEntry& spare : shown.screen->spare) {
                INFO(shown.name << ", " << pictures.archive << ", entry " << int{spare.entry});
                CHECK_FALSE(used[spare.entry]);
            }
        }
        const auto pointers = assets.font_palette(static_cast<std::size_t>(shown.pointer_palette));
        REQUIRE(pointers);
        for (const auto& pointer : (*pointers)->cursors) {
            for (const std::uint8_t v : pointer) {
                for (const ui::SpareEntry& spare : shown.screen->spare) {
                    INFO(shown.name << ", pointer, entry " << int{spare.entry});
                    CHECK(v != spare.entry);
                }
            }
        }
    }
}

TEST_CASE("empire look: no box over the map takes the new colours' entries away (needs MOO2_LBX_DIR)",
          "[ui][empires][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    // The box over a beaten colony gives its planet the entries 192 to 242 (#901): its frame and buttons use none of
    // them, nor do its two clouds, whose values from 240 on are no entries but steps of transparency.
    const std::array<bool, 256> box = used_by(assets, {"MAINPUPS.LBX", {53, 54, 55, 60, 78, 79, 80, 81, 82}});
    const std::array<bool, 256> clouds = used_by(assets, {"MAINPUPS.LBX", {61, 73}});
    for (std::size_t e = ui::kPlanetPaletteFirst; e < ui::kMapSpareFirst; ++e) {
        INFO("entry " << e);
        CHECK_FALSE(box[e]);
        CHECK_FALSE((e < formats::kBlendFirst && clouds[e]));
    }
    // Palette parts that are set as they are while the map shows: the research boxes, the ships of the fleet box.
    const auto clear = [](const std::string& what, const std::optional<formats::PalettePart>& part) {
        REQUIRE(part);
        INFO(what << ": " << part->colours.size() << " colours from " << part->start);
        for (const ui::SpareEntry& e : ui::kMapEmpires.spare) {
            CHECK((e.entry < part->start || e.entry >= part->start + part->colours.size()));
        }
    };
    for (const std::size_t entry : {std::size_t{0}, std::size_t{14}}) {
        const auto picture = assets.picture("TECHSEL.LBX", entry);
        REQUIRE(picture);
        clear("research box", (*picture)->palette);
    }
    for (std::size_t colour = 0; colour < ui::kAllColours; ++colour) {
        const auto ships = ui::ship_colours(assets, "SHIPS.LBX", 50, 49, colour);
        REQUIRE(ships);
        clear("ships of a fleet", *ships);
    }
}

TEST_CASE("empire look: on every screen the new colours look like no other empire's (needs MOO2_LBX_DIR)",
          "[ui][empires][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    for (Shown& shown : all_screens(assets)) {
        if (shown.name == "banner") {
            continue;  // pictures only, their colours are on the sheets
        }
        ui::add_empire_colours(shown.palette, *shown.screen);
        std::vector<Triple> old;
        for (const std::uint8_t e : shown.screen->old) {
            if (e != 0) {
                old.push_back(test::linear(shown.palette[e]));
            }
        }
        std::vector<Triple> fresh;
        for (std::size_t c = ui::kDataColours; c < ui::kAllColours; ++c) {
            const ui::EmpireInk ink(shown.palette, *shown.screen, c);
            fresh.push_back(test::linear(shown.palette[ink(shown.screen->main)]));
            const double off = test::distance_2000(fresh.back(), test::linear(exact(c)), Eye::normal);
            INFO(shown.name << ", colour " << c << " is " << off << " from its own tone, entry "
                            << int{ink(shown.screen->main)});
            CHECK(off < 12);  // above, a colour gets another name
        }
        for (std::size_t i = 0; i < test::kColourEyes.size(); ++i) {
            double least = 1000;
            for (std::size_t a = 0; a < fresh.size(); ++a) {
                for (const Triple& o : old) {
                    least = std::min(least, test::distance_2000(fresh[a], o, test::kColourEyes[i]));
                }
                for (std::size_t b = 0; b < a; ++b) {
                    least = std::min(least, test::distance_2000(fresh[a], fresh[b], test::kColourEyes[i]));
                }
            }
            INFO(shown.name << ", eye " << i << ": smallest distance " << least);
            CHECK(least >= shown.least[i]);
        }
    }
}

TEST_CASE("empire look: sheets with all 13 colours for the eye (OPENMOO2_LOOK_DIR)", "[.][empire-sheets]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string to = content::environment_variable("OPENMOO2_LOOK_DIR");
    if (dir.empty() || to.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_LOOK_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    std::vector<Shown> screens = all_screens(assets);
    const auto palette_of = [&](std::string_view name) {
        Shown& s = *std::ranges::find(screens, name, &Shown::name);
        formats::Vga6Palette p = s.palette;
        ui::add_empire_colours(p, *s.screen);
        return p;
    };
    const auto write = [&](const std::string& name, const ui::Surface& s, std::int32_t height) {
        std::ofstream out(std::filesystem::path(content::from_utf8(to)) / (name + ".ppm"), std::ios::binary);
        out << "P6\n640 " << height << "\n255\n";
        const formats::Palette rgb = s.rgb_palette();
        for (std::int32_t y = 0; y < height; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const auto& c = rgb.colors[s.pixels().at({x, y})];
                out.put(static_cast<char>(c.r)).put(static_cast<char>(c.g)).put(static_cast<char>(c.b));
            }
        }
        CHECK(out.good());
    };
    // One column per colour, one row per kind.
    struct Row {
        std::string archive{};
        std::size_t first = 0, stride = 1, frame = 0;
        std::int32_t height = 0;
    };
    const auto sheet = [&](const std::string& name, const formats::Vga6Palette& palette, const ui::EmpireScreen& screen,
                           const std::vector<Row>& rows) {
        ui::Surface s;
        s.set_palette(palette);
        std::int32_t y = 4;
        for (const Row& row : rows) {
            for (std::size_t c = 0; c < ui::kAllColours; ++c) {
                const auto sprite =
                    ui::empire_sprite(assets, row.archive, row.first, row.stride, c, row.frame, palette, screen);
                REQUIRE(sprite);
                s.draw(**sprite, {6 + 49 * static_cast<std::int32_t>(c), y});
            }
            y += row.height;
        }
        write(name, s, y);
    };
    const formats::Vga6Palette map = palette_of("map");
    sheet("map-icons", map, ui::kMapEmpires,
          {{"BUFFER0.LBX", 205, 4, 0, 16},
           {"BUFFER0.LBX", 206, 4, 0, 16},
           {"BUFFER0.LBX", 207, 4, 0, 16},
           {"BUFFER0.LBX", 208, 4, 0, 20},
           {"BUFFER0.LBX", 273, 1, 0, 30},
           {"BUFFER0.LBX", 35, 1, 0, 24},
           {"BUFFER0.LBX", 43, 1, 0, 24},
           {"BUFFER0.LBX", 265, 1, 3, 18},
           {"GSTAR.LBX", 1, 1, 0, 8}});
    sheet("fleets-icons", map, ui::kMapEmpires,
          {{"FLEET.LBX", 19, 1, 0, 14}, {"FLEET.LBX", 34, 1, 0, 9}, {"OFFICER.LBX", 130, 1, 0, 9}});
    sheet("planets-icons", palette_of("planets"), ui::kPlanetsEmpires,
          {{"PLNTSUM.LBX", 76, 1, 0, 30}, {"PLNTSUM.LBX", 15, 1, 0, 9}});
    sheet("colonies-stars", palette_of("colonies"), ui::kColoniesEmpires, {{"GSTAR.LBX", 23, 1, 0, 8}});
    sheet("seat-banners", palette_of("seats"), ui::kSeatEmpires,
          {{"MULTIGM.LBX", 46, 1, 0, 34}, {"MULTIGM.LBX", 54, 1, 0, 34}, {"MULTIGM.LBX", 62, 1, 0, 34}});
    {  // the new-game banners are wide: seven in a row
        const formats::Vga6Palette palette = palette_of("banner");
        ui::Surface s;
        s.set_palette(palette);
        for (std::size_t c = 0; c < ui::kAllColours; ++c) {
            const auto sprite = ui::empire_sprite(assets, "RACESEL.LBX", 34, 1, c, 0, palette, ui::kBannerEmpires);
            REQUIRE(sprite);
            s.draw(**sprite, {2 + 91 * static_cast<std::int32_t>(c % 7), 4 + 130 * static_cast<std::int32_t>(c / 7)});
        }
        write("new-game-banners", s, 270);
    }
    // Text ramps: a row per shade.
    for (const std::string_view name :
         {"map", "planets", "colonies", "colony", "races", "report", "info", "seats", "audience 0"}) {
        const Shown& shown = *std::ranges::find(screens, name, &Shown::name);
        ui::Surface s;
        s.set_palette(palette_of(name));
        for (std::size_t c = 0; c < ui::kAllColours; ++c) {
            const ui::EmpireInk ink(s.palette(), *shown.screen, c);
            const std::uint8_t entry = ui::is_new_colour(c) ? ink(shown.screen->main) : shown.screen->old[c];
            s.pixels().fill_rect({6 + 49 * static_cast<std::int32_t>(c), 4, 44, 24}, entry);
        }
        write("text-" + std::string{name}, s, 32);
    }
    // Ships: each column in the palette of its own colour, so the sheet is put together from one surface per colour.
    for (std::size_t c = 0; c < ui::kAllColours; ++c) {
        ui::Surface s;
        s.set_palette(map);
        const auto part = ui::ship_colours(assets, "SHIPS.LBX", 50, 49, c);
        REQUIRE(part);
        REQUIRE(*part);
        s.apply(**part);
        for (std::size_t k = 0; k < 6; ++k) {
            const auto ship =
                assets.sprite("SHIPS.LBX", ui::ship_block(sim::colour_picture(static_cast<int>(c))) * 50 + k * 8);
            REQUIRE(ship);
            s.draw(**ship, {4 + 56 * static_cast<std::int32_t>(k), 2});
        }
        write(std::format("ship-{:02}", c), s, 56);
    }
}
