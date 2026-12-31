// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Texts drawn with the original's fonts (docs/re/formats/lbx-fonts.md, docs/re/galaxy-map.md "Star names"). A FontSet
// is the six fonts of a font archive with every glyph decoded once; draw_text puts a string on the canvas the way the
// original's string printer does: advance = glyph width + horizontal spacing, glyph pixels carry colour slots 0..7 that
// the caller maps to palette indices, an outline style first draws the text shifted in the outline colour, and the
// clip rectangle cuts per pixel (hypothesis for glyphs; verified for whole names inside the galaxy-map window).
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/gfx_error.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::render {

struct GlyphPixel {
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint8_t slot = 0;  // colour slot 0..7
};

struct FontFace {
    std::int32_t height = 0;
    std::int32_t hspace = 0;  // pixels added after every glyph
    std::int32_t vspace = 0;  // added to the height for a line feed
    std::array<std::uint8_t, 256> advance{};
    std::array<std::vector<GlyphPixel>, 256> glyphs{};
};

struct FontSet {
    std::array<FontFace, formats::kFontCount> faces{};
};

// Code 255 is never drawn by the original (its font selection copies only codes 0..254).
[[nodiscard]] Expected<FontSet, formats::GfxError> make_font_set(const formats::FontFile& file,
                                                                 std::string_view name = "<font>");

// The remake's own windows write German with umlauts (#194). The original's fonts have no umlaut glyphs (the German
// edition's language font replaces ASCII symbol codes instead, docs/re/formats/lbx-text.md), and the game's own texts
// never use codes 128 and up as letters, so these Latin-1 codes are free: `with_composed_umlauts` fills the codes of
// A, O, U and a, o, u with a diaeresis in every font that has no glyph there, composed from the base letter and two
// dots two rows above its top (fonts that already have a glyph there are untouched). The original's font data is never
// changed; this works on the decoded copy and needs no German data folder. The code of the sharp s gets two letters s.
// `german` = the fonts of the German edition, which hold the real seven letters on ASCII symbol codes: the Latin-1
// codes show those instead. ui::Assets::fonts() gives every screen fonts that went through this.
[[nodiscard]] FontSet with_composed_umlauts(FontSet fonts, bool german = false);

// For the Remake, before all others here: the smallest font has a meaningless picture on every code from 0x80 on, also
// on those of the letters above and of names from other data. This takes them away, so that the letters come there, too
// (#2675). Classic keeps the original's pictures.
[[nodiscard]] FontSet with_free_letter_codes(FontSet fonts);

// For the Remake: the Spanish fonts have no picture for the o with an accent in their smallest size, a shape nobody can
// read for the e with one there, and the letter O for the capital E with an accent in the two smallest sizes (#2833).
// Such a letter comes from its plain one, the two small ones with an accent above. Classic keeps the original's
// pictures.
[[nodiscard]] FontSet with_whole_letters(FontSet fonts, DataLanguage language);

// The fonts of a language show letters of its own in the place of ASCII signs (docs/re/formats/lbx-text.md "Letters
// beyond ASCII"): which sign shows which letter, as a Latin-1 code. English: none.
struct FontLetter {
    char sign;
    std::uint8_t latin1;
};
[[nodiscard]] std::span<const FontLetter> font_letters(DataLanguage language) noexcept;

// French, Spanish and Italian fonts lack `& < = >` and others, which the remake's own windows write (#1565): this fills
// free codes of `fonts` with those signs out of the English fonts. use_own_signs(true) makes utf8_to_font_text() take
// them; ui::Assets switches it for the data that are open. `only_free`, for Classic: the smallest font has pictures on
// nearly every code from 0x80 on, and they stay; the codes that only older names of the Remake hold get none either.
[[nodiscard]] FontSet with_own_signs(FontSet fonts, const FontSet& english, bool only_free = false);
void use_own_signs(bool on) noexcept;
// A text of the data without the codes that only we use: the original draws nothing on them, our fonts a sign (#2447).
[[nodiscard]] std::string without_own_codes(std::string text);

// A name of a game that went on with data of another language keeps every letter (#2149): one that the fonts lack
// stands on its Latin-1 code. This fills the free codes of such letters with the picture of the plain one.
[[nodiscard]] FontSet with_plain_letters(FontSet fonts);

// A name in the signs of the fonts of `from`, in those of `to`: byte for byte, and turned back it is the same again.
// A letter that `to` lacks stays on its Latin-1 code, a sign that shows a letter there goes to a free code.
[[nodiscard]] std::string turned_name(std::string_view codes, DataLanguage from, DataLanguage to);

// A name for a save in the original's format: no code above 0x7E. What only the Remake's fonts draw becomes the sign of
// the letter in this language, else the plain letter.
[[nodiscard]] std::string name_for_original(std::string_view codes, DataLanguage language);

// The language whose own letters (font_letters) the open data's fonts have; ui::Assets sets it for the data that are
// open (#1839). utf8_to_font_text() then writes such a letter as the sign that shows it.
void use_data_letters(DataLanguage language) noexcept;

// UTF-8 to the codes of the fonts above: the six umlauts and the sharp s become their Latin-1 codes (0xC4 0xD6 0xDC
// 0xE4 0xF6 0xFC 0xDF), dashes and quotes become ASCII, a letter of the open data's fonts their sign, another accented
// letter the plain one (e for an e with an accent), any other non-ASCII character '?'.
[[nodiscard]] std::string utf8_to_font_text(std::string_view utf8);

// The same for a text of ours with places for values: every "{}" takes the next value as it is, in the codes of the
// fonts already (a number, or a name out of the data or a save). Always use this and never look for "{}" in a finished
// font text: with French, Spanish and Italian data the brackets have other codes there (#2674).
[[nodiscard]] std::string font_text_with(std::string_view utf8, std::span<const std::string> values);
[[nodiscard]] std::string font_text_with(std::string_view utf8, std::initializer_list<std::string> values);

// The way back, for a name from the game's data or a save (#298): the codes of the fonts above as UTF-8, with the
// letters that the fonts of this language of the data keep on ASCII signs. A code that is no letter becomes '?', a
// control code a blank, the mark 0x08 where a long word may be parted nothing; text that is UTF-8 already (C3 and a
// second byte) stays, so converting twice is harmless.
[[nodiscard]] std::string font_text_to_utf8(std::string_view codes, DataLanguage language);

struct TextStyle {
    std::size_t font = 0;                                           // 0..5
    std::array<std::uint8_t, formats::kFontColourSlots> colours{};  // palette index per colour slot
    unsigned outline_style = 0;                                     // 0..5 (formats::style_passes)
    std::uint8_t outline_colour = 0;
    std::optional<std::uint8_t> outline_slot0{};  // outline colour of pixels of colour slot 0, if different
    std::optional<std::int32_t> hspace{};         // replaces the font's horizontal spacing
    // Glyphs of width 0 (codes the font has no picture for) advance by nothing instead of the spacing: how the original
    // draws star names pushed against the map border (docs/re/galaxy-map.md); its width function still counts them.
    bool zero_width_no_advance = false;
    std::optional<std::int32_t> space_width{};  // replaces the width of the blank
};

// The string ends at a NUL or code 21; codes below 32 are skipped (not drawn, no advance), as the original's width
// function counts only codes of 32 and above.
// Width = sum of (glyph width + horizontal spacing), the original's text width.
[[nodiscard]] std::int32_t text_width(const FontSet& fonts, const TextStyle& style,
                                      std::span<const std::uint8_t> text) noexcept;
[[nodiscard]] std::int32_t text_width(const FontSet& fonts, const TextStyle& style, std::string_view text) noexcept;

// The narrowest blank of each font when a text is squeezed into its place (0x399684).
inline constexpr std::array<std::int32_t, formats::kFontCount> kSmallestBlank{0, 1, 1, 1, 2, 3};

// The original's one-line printer for a text that must fit into `width` pixels: while the text is wider, the blank
// shrinks to a smallest width per font, then the letter spacing to 1, then the next smaller font starts again with its
// own blank and spacing. `style` unchanged when the text fits; the last try when not even font 0 does.
[[nodiscard]] TextStyle squeezed_style(const FontSet& fonts, TextStyle style, std::string_view text,
                                       std::int32_t width) noexcept;
// Draws a text squeezed like that; in a smaller font it stands in the middle of the line of the font it was meant for.
void draw_squeezed_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at, std::string_view text,
                        std::int32_t width, const ClipRect* clip = nullptr) noexcept;

// Draws with the top-left corner of the first glyph cell at `at`: outline passes first, then the text. `clip` null =
// only the canvas bounds limit it.
void draw_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at,
               std::span<const std::uint8_t> text, const ClipRect* clip) noexcept;
void draw_text(Framebuffer8& fb, const FontSet& fonts, const TextStyle& style, Point at, std::string_view text,
               const ClipRect* clip) noexcept;

}  // namespace openmoo2::render
