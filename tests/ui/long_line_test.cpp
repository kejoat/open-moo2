// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Long lines in the Remake's own windows (#304, #299): what is typed stays inside its window with the end visible, and
// the list of keys keeps its two columns apart. No game data: a font of blocks.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "openmoo2/ui/find_screen.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/note_screens.hpp"

using namespace openmoo2;

namespace {

// Every letter is 6 pixels wide (8 with its gap) and one row of pixels high.
std::shared_ptr<const ui::MetalArt> block_art() {
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 7;
        face.hspace = 1;
        face.advance.fill(6);
        for (std::size_t c = '!'; c < 256; ++c) {
            for (std::int16_t x = 0; x < 6; ++x) {
                face.glyphs[c].push_back({x, 0, 1});
            }
        }
    }
    auto art = std::make_shared<ui::MetalArt>();
    art->fonts = std::move(fonts);
    art->palette[1] = {63, 63, 63};
    return art;
}

// The rightmost drawn column; -1 = nothing.
std::int32_t drawn_to(ui::Surface& surface) {
    std::int32_t right = -1;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 639; x > right; --x) {
            if (surface.pixels().at({x, y}) != 0) {
                right = x;
            }
        }
    }
    return right;
}

// Types that many letters; width of a text in the test font.
void type(ui::Screen& screen, std::size_t letters) {
    ui::InputEvent e;
    e.key = ui::Key::character;
    e.character = 'w';
    for (std::size_t i = 0; i < letters; ++i) {
        screen.handle(e);
    }
}

std::int32_t text_w(std::string_view text) {
    const auto letters =
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; });
    return static_cast<std::int32_t>(letters) * 6;
}

}  // namespace

TEST_CASE("long lines: the note editor and the find line stay inside their windows", "[ui][notes][find]") {
    ui::Surface surface;
    const auto art = block_art();
    surface.set_palette(art->palette);
    ui::NoteEditScreen editor(art, Language::english, "A", {.star = 1}, false, {});
    type(editor, kNoteTextMax);
    editor.draw(surface);
    CHECK(drawn_to(surface) >= 0);
    CHECK(drawn_to(surface) < ui::kNotePanel.rect().x + ui::kNotePanel.rect().w - 20);

    surface.fill(0);
    ui::FindScreen find(art, {}, Language::english, "F", {});
    type(find, ui::kFindNameMax);
    find.draw(surface);
    CHECK(drawn_to(surface) < ui::kFindPanel.rect().x + ui::kFindPanel.rect().w - 20);
}

TEST_CASE("long lines: the end of a typed line is kept", "[ui][text]") {
    ui::Surface surface;
    const auto art = block_art();
    const ui::NativePainter painter(surface, art->palette, art->fonts.get());
    const ui::TextLook look{.font = 2};
    CHECK(ui::tail_fitting(painter, look, "abc_", 100) == "abc_");
    const std::string cut = ui::tail_fitting(painter, look, "abcdefghijklmnopqrstuvwxyzäöü_", 100);
    CHECK(cut.starts_with("..."));
    CHECK(cut.ends_with("äöü_"));
    CHECK(painter.width(look, cut) <= 100);
    const std::vector<std::string> lines = painter.wrap(look, std::string(60, 'w'), 100);
    REQUIRE(lines.size() > 1);
    std::string all;
    for (const std::string& line : lines) {
        CHECK(painter.line_width(look, line) <= 100);
        all += line;
    }
    CHECK(all == std::string(60, 'w'));
}

// A cut between the two bytes of an umlaut left a sign that no font has: "?.." instead of "...".
TEST_CASE("long lines: a line is cut between characters, never inside an umlaut (#1327)", "[ui][text]") {
    const std::string line = "aäöüßÄÖÜäöüßz";
    const auto whole = [&line](std::string cut) {
        if (cut == line) {
            return true;
        }
        REQUIRE(cut.ends_with("..."));
        cut.resize(cut.size() - 3);
        const bool inside = cut.size() < line.size() && (static_cast<unsigned char>(line[cut.size()]) & 0xC0U) == 0x80U;
        return line.starts_with(cut) && !inside;
    };
    ui::Surface surface;
    const auto art = block_art();
    const ui::NativePainter painter(surface, art->palette, art->fonts.get());
    const ui::TextLook look{.font = 2};
    for (std::int32_t width = 0; width <= painter.width(look, line); ++width) {
        INFO(width << " pixels");
        CHECK(whole(ui::shortened(painter, look, line, width)));
    }
    for (std::int32_t left = 0; left <= text_w(line); ++left) {
        INFO(left << " pixels in the list of keys");
        const auto rows = ui::key_help_rows({{.keys = "A", .meaning = line}}, ui::kKeyHelpMeaningX + left, text_w);
        CHECK(whole(rows.front().meaning));
    }
    std::string last = "ü";
    ui::drop_last_character(last);
    CHECK(last.empty());
    ui::drop_last_character(last);
    CHECK(last.empty());
}

TEST_CASE("list of keys: the meaning starts after the keys and ends inside the box", "[ui][comforts]") {
    const std::vector<ui::KeyHelpRow> plain{{.keys = "C  or  F2", .meaning = "Colonies"}};
    CHECK(ui::key_help_rows(plain, 344, text_w).front().meaning_x == ui::kKeyHelpMeaningX);
    const std::vector<ui::KeyHelpRow> own{
        {.keys = "Wheel, 0 and Shift + A", .meaning = "Zoom the map"},
        {.keys = "Umschalt + E / Umschalt + G", .meaning = "Flotte: alle / keine"},
        {.keys = "6", .meaning = "Notizen; im Sternfenster die des Sterns"},
        {.keys = "Mausrad, Umschalt + B und Umschalt + A", .meaning = "Karte vergrößern"}};
    for (const ui::KeyHelpRow& row : ui::key_help_rows(own, 344, text_w)) {
        INFO(row.keys << " | " << row.meaning);
        CHECK(text_w(row.keys) < row.meaning_x);
        CHECK(row.meaning_x + text_w(row.meaning) <= 344);
        CHECK_FALSE(row.meaning.empty());
    }
}
