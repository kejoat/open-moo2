// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Parts for the screens the remake adds (issue #233, docs/design/native-look.md): everything is cut at run time from
// the player's own pictures, so an added screen looks like the original's dialogs and nothing of the game is in this
// repository. Two looks exist:
//
//   metal    the dialogs over a running game (the original's game menu and settings): grey frame, switch column, orange
//            texts. The frame comes in one size only; `stretched` makes it larger by repeating its plain parts.
//   console  the new-game screens (the original's custom race screen): pipes around a green grid, green texts.
//
// The pictures carry words in the original's lettering; `blank_face` wipes them, and the labels are written in our
// own lettering (lettering.hpp), so one set of parts serves every label in both languages. The logic parts
// (ListScroller, ButtonRow) know no pictures and are tested without game data.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/picture_remap.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// A text of the remake itself in both languages (UTF-8).
struct Bilingual {
    std::string_view en{};
    std::string_view de{};
    [[nodiscard]] constexpr std::string_view in(Language l) const noexcept { return l == Language::german ? de : en; }
};

// ---- pictures as plain pixels -----------------------------------------------------------------------------------

// A picture as palette indices with holes (kClear), for cutting and stretching.
struct PixelImage {
    static constexpr std::int16_t kClear = -1;  // transparent
    render::Size size{};
    std::vector<std::int16_t> pixels{};  // row by row, palette index or kClear

    PixelImage() = default;
    explicit PixelImage(render::Size s, std::int16_t fill = kClear);
    [[nodiscard]] bool empty() const noexcept { return pixels.empty(); }
    // Outside the picture: kClear.
    [[nodiscard]] std::int16_t at(std::int32_t x, std::int32_t y) const noexcept;
    void set(std::int32_t x, std::int32_t y, std::int16_t value) noexcept;
};

// The sprite decoded; pixels without colour become kClear.
[[nodiscard]] PixelImage to_pixels(const render::Sprite& sprite);
[[nodiscard]] PixelImage cropped(const PixelImage& image, render::Rect part);
// Fills `area` with the part `tile` of the same picture, repeated (wipes a title or a button out of a frame).
void fill_with_tile(PixelImage& image, render::Rect area, render::Rect tile);
// Larger by `extra` pixels: the columns left of `before.x` / the rows above `before.y` are shown twice. `extra` may be
// more than that part is wide; it is then repeated from column / row `from`.
[[nodiscard]] PixelImage stretched(const PixelImage& image, render::Size extra, render::Point before,
                                   render::Point from);
// The button without its word: the rows of `letters` take the plain row above (upper half) or below (lower half), which
// carry the same shine from left to right.
[[nodiscard]] PixelImage blank_face(const PixelImage& button, render::Rect letters);
// The same without a seam: from the row above to the row below in even steps of `palette`, the picture's own.
[[nodiscard]] PixelImage blank_face(const PixelImage& button, render::Rect letters,
                                    const formats::Vga6Palette& palette);
// The CLEAR button of the custom race screen without its word. Only the letters go, so the light at both ends runs on
// into the face without an edge (#3034).
[[nodiscard]] PixelImage clear_button_face(const PixelImage& button, bool held, const formats::Vga6Palette& palette);
// Wider or narrower by columns in the middle.
[[nodiscard]] PixelImage with_width(const PixelImage& image, std::int32_t width);
// The same picture with every colour at `percent` of its brightness (the original's dimmed buttons), in colours of
// `palette`.
[[nodiscard]] PixelImage dimmed(const PixelImage& image, const formats::Vga6Palette& palette, std::int32_t percent);

// ---- drawing ----------------------------------------------------------------------------------------------------

// How a text is drawn: the font and the two shades of its strokes, with the original's outline passes.
struct TextLook {
    std::size_t font = 2;
    formats::Vga6 shade{};
    formats::Vga6 body{};
    unsigned outline = 0;                          // formats::style_passes: 1 = shadow below right, others = more sides
    formats::Vga6 outline_colour{};                // black = colour 0 of every palette
    std::optional<formats::Vga6> shade_outline{};  // the outline of the shade pixels, if another colour
    std::optional<std::int32_t> hspace{};
    bool bold = false;  // strokes a pixel wider, closer to the fat capitals on the original's buttons and titles
};

enum class TextPlace : std::uint8_t { left, centre, right };

// Draws with the colours of the pictures' own palette on whatever palette the surface has: equal entries stay, the
// others go through the original's colour search (as its message boxes do). Make one per drawing.
class NativePainter {
public:
    NativePainter(Surface& surface, const formats::Vga6Palette& picture_palette, const render::FontSet* fonts);
    // Draws a picture in the screen's colours; `lamp` keeps its lit parts visible on any palette.
    void image(const PixelImage& image, render::Point at, const render::ClipRect* clip = nullptr);
    // A picture with a light in it (switches, volume segments, held arrows): blue, or green where the screen's palette
    // has no blue to show it with.
    void lamp(const PixelImage& image, render::Point at, const render::ClipRect* clip = nullptr);
    [[nodiscard]] std::uint8_t colour(const formats::Vga6& c) const;
    // `at.x` is the left edge, the centre or the right edge of the text. Returns its width.
    std::int32_t text(const TextLook& look, render::Point at, std::string_view utf8,
                      TextPlace place = TextPlace::left) const;
    // Width of the text in this look.
    [[nodiscard]] std::int32_t width(const TextLook& look, std::string_view utf8) const;
    // Word wrap at `width` pixels, a longer word is cut; gives the lines in the fonts' own codes, so draw them with
    // `line`.
    [[nodiscard]] std::vector<std::string> wrap(const TextLook& look, std::string_view utf8, std::int32_t width) const;
    void line(const TextLook& look, render::Point at, std::string_view font_text) const;
    [[nodiscard]] std::int32_t line_width(const TextLook& look, std::string_view font_text) const;
    [[nodiscard]] Surface& surface() noexcept { return *surface_; }

private:
    void blit(const PixelImage& image, render::Point at, const render::ClipRect* clip, const PictureRemap& remap);
    Surface* surface_;
    formats::Vga6Palette pictures_;
    const render::FontSet* fonts_;
    ColourFinder finder_;
    PictureRemap remap_{};
    std::optional<PictureRemap> lamp_{};  // made when first needed
};

// ---- scrolling --------------------------------------------------------------------------------------------------

// The scroll bar of a list like the original's: an arrow at each end, a thumb in the track. Wheel, arrows, track and
// thumb are handled here; the screen only asks for `first()`. An arrow scrolls a row when it is pressed.
class ListScroller {
public:
    static constexpr std::int32_t kWheelRows = 3;
    // `bar` = the whole bar with its arrows, `visible` = rows shown at once.
    ListScroller(render::Rect bar, std::size_t visible) noexcept : bar_(bar), visible_(visible) {}
    // Another place and number of visible rows (a taller canvas); the same rows stay in view as far as they can.
    void set_place(render::Rect bar, std::size_t visible) noexcept;
    // The number of rows of the list; the first visible one is pulled back into range.
    void set_total(std::size_t total) noexcept;
    [[nodiscard]] std::size_t first() const noexcept { return first_; }
    [[nodiscard]] std::size_t visible() const noexcept { return visible_; }
    [[nodiscard]] bool scrolls() const noexcept { return total_ > visible_; }
    [[nodiscard]] bool dragging() const noexcept { return drag_.has_value(); }
    // 0 = the upper, 1 = the lower arrow while the button is held on it.
    [[nodiscard]] std::optional<std::size_t> pressed_arrow() const noexcept { return pressed_; }
    // Moves the view, kept within the list.
    void scroll_by(std::int32_t rows) noexcept;
    void scroll_to(std::size_t first) noexcept;
    void show(std::size_t row) noexcept;  // scrolls just so far that `row` is visible
    // `row`, or the visible row next to it: what a list marks after it was scrolled under the mark.
    [[nodiscard]] std::size_t nearest_seen(std::size_t row) const noexcept;
    // True when the event belonged to the bar (or was the wheel).
    bool handle(const InputEvent& event) noexcept;
    void let_go() noexcept {  // ends a drag whose release goes to another screen
        drag_.reset();
        pressed_.reset();
    }

    [[nodiscard]] render::Rect bar() const noexcept { return bar_; }
    [[nodiscard]] render::Rect arrow(std::size_t index) const noexcept;
    [[nodiscard]] render::Rect track() const noexcept;
    [[nodiscard]] render::Rect thumb() const noexcept;  // the whole track when everything is visible

private:
    // Puts the thumb's top at this pixel row and takes the first row from it.
    [[nodiscard]] std::size_t max_first() const noexcept { return total_ > visible_ ? total_ - visible_ : 0; }
    void drag_to(std::int32_t thumb_top) noexcept;
    render::Rect bar_;
    std::size_t visible_;
    std::size_t total_ = 0;
    std::size_t first_ = 0;
    std::optional<std::int32_t> drag_{};  // pointer y minus thumb top at the press
    std::optional<std::size_t> pressed_{};
};

// ---- buttons ----------------------------------------------------------------------------------------------------

// Buttons act when the mouse button is released on the one it was pressed on; while it is held there, the button shows
// its pressed picture (as the original's). Disabled buttons do nothing.
class ButtonRow {
public:
    explicit ButtonRow(std::vector<render::Rect> rects) : rects_(std::move(rects)), enabled_(rects_.size(), true) {}
    [[nodiscard]] const render::Rect& rect(std::size_t i) const { return rects_.at(i); }
    [[nodiscard]] std::size_t count() const noexcept { return rects_.size(); }
    void move(std::size_t i, render::Rect to) { rects_.at(i) = to; }
    void enable(std::size_t i, bool on) { enabled_.at(i) = on; }
    [[nodiscard]] bool enabled(std::size_t i) const { return enabled_.at(i); }
    [[nodiscard]] std::optional<std::size_t> at(render::Point p) const;
    // The button that shows its pressed picture.
    [[nodiscard]] std::optional<std::size_t> held() const noexcept { return inside_ ? pressed_ : std::nullopt; }
    // True while the mouse button is held after a press on one of them (the press belongs to the row).
    [[nodiscard]] bool active() const noexcept { return pressed_.has_value(); }
    // The button that was clicked by this event.
    std::optional<std::size_t> handle(const InputEvent& event);
    void let_go() noexcept {  // without a click
        pressed_.reset();
        inside_ = false;
    }

private:
    std::vector<render::Rect> rects_;
    std::vector<bool> enabled_;
    std::optional<std::size_t> pressed_{};
    bool inside_ = false;
};

// ---- the parts --------------------------------------------------------------------------------------------------

// Pictures and colours of the scroll bar.
struct ScrollBarArt {
    formats::Vga6Palette palette{};                     // the palette its pictures belong to
    PixelImage track{};                                 // 15 x 106, open in the middle
    std::array<std::array<PixelImage, 2>, 2> arrows{};  // up, down: normal / pressed
    std::array<formats::Vga6, 8> thumb{};               // its colours from left to right
};
inline constexpr std::int32_t kScrollBarWidth = 15;
inline constexpr std::int32_t kScrollArrowHeight = 25;

// Faces and lettering of a drawn button: normal, pressed, disabled.
struct ButtonArt {
    std::array<PixelImage, 3> faces{};          // the original's button without its word: normal, pressed, dimmed
    LetterStyle letters{};                      // our lettering, as the original's painted words (#537)
    std::array<LetterLook, 3> looks{};          // its colours: normal, pressed, dimmed
    std::array<std::int32_t, 2> letters_top{};  // top of its capitals in the normal / pressed face
    std::int32_t margin = 0;                    // columns kept free at each side of the word
    // Only for a label with a character our lettering does not have: the game's font.
    std::array<std::int32_t, 2> label_top{};  // top of the label in the normal / pressed face
    TextLook label{};
    TextLook pressed_label{};
    TextLook dim_label{};
    // Set by tests only: hears every label drawn on a button, with the button and the label's width.
    std::function<void(std::string_view label, render::Rect button, std::int32_t label_width)> drawn{};
};

// The original's help box (right click on something): a text box with a title.
struct HelpBoxArt {
    std::shared_ptr<const NoticeBoxArt> box{};  // with its own CLOSE button
    std::shared_ptr<const render::FontSet> fonts{};
};

// The metal look (palette 0).
struct MetalArt {
    formats::Vga6Palette palette{};
    std::shared_ptr<const render::FontSet> fonts{};  // with composed umlauts
    PixelImage frame{};                              // the settings dialog without its title, switches and button
    PixelImage socket{};                             // the recess a button sits in
    std::array<PixelImage, 3> column{};              // switch column: top end, the rail of one row (17), bottom end
    std::array<PixelImage, 2> switches{};            // off, on
    std::array<PixelImage, 2> volume{};              // ten segments: dark, lit
    PixelImage rule{};                               // a horizontal bar of the list's border
    ButtonArt button{};
    ScrollBarArt scroll{};
    std::shared_ptr<const HelpBoxArt> help{};
};
// Loads the parts of the metal dialog; errors name the archive and entry.
[[nodiscard]] Expected<std::shared_ptr<const MetalArt>, std::string> load_metal_art(Assets& assets);

// The console look (palette 9 with the colours of the custom race screen).
struct ConsoleArt {
    formats::Vga6Palette palette{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::shared_ptr<const render::FontSet> fonts{};  // with composed umlauts
    PixelImage backdrop{};                           // 640 x 480: the pipe frame around the green grid
    PixelImage name_bar{};                           // the plate for the title, 377 x 46
    std::array<PixelImage, 3> boxes{};               // free, taken, not available
    ButtonArt button{};
    ScrollBarArt scroll{};
    std::shared_ptr<const HelpBoxArt> help{};
    std::string_view money{"BC"};  // the unit of the player's data, for our texts
};
// Loads the parts of the console look (the custom race screen's).
[[nodiscard]] Expected<std::shared_ptr<const ConsoleArt>, std::string> load_console_art(Assets& assets);

// Where the metal dialog has its parts, for a dialog at `at` larger than the original's by `extra`; less high: whole
// pieces of kMetalPieceHeight.
// `rows` of buttons stand in the strip below the list, each kMetalButtonPitch under the one before.
struct MetalPanel {
    render::Point at{};
    render::Size extra{};
    std::int32_t rows = 1;
    [[nodiscard]] render::Rect rect() const noexcept;
    [[nodiscard]] render::Rect list() const noexcept;  // the dark field inside, the switch column included
    // The place of a button of `width` pixels in the strip below the list; `centre_x` counts from the panel's left.
    [[nodiscard]] render::Rect button(std::int32_t centre_x, std::int32_t width, std::int32_t row = 0) const noexcept;
};
// The first column of the bar's picture beside a line: the arrows stand a pixel further right than the track.
[[nodiscard]] std::int32_t bar_edge(const ListScroller& bar, const render::Rect& line) noexcept;
// A line of a list in such a panel as it lights up under the mark: from the left edge of the dark field (`column`
// pixels further right: a switch column) to the scroll bar, or to the right edge while the list has none.
[[nodiscard]] render::Rect metal_line(const MetalPanel& panel, const render::Rect& line,
                                      const ListScroller* bar = nullptr, std::int32_t column = 0) noexcept;
inline constexpr render::Size kMetalPanelSize{279, 378};  // the original's
inline constexpr std::int32_t kMetalPieceHeight = 58;  // the side pipes repeat after so many rows: a dialog grows by it
inline constexpr std::int32_t kMetalPieceWidth = 79;   // and so many columns of its rails fit to themselves
inline constexpr std::int32_t kMetalRowPitch = 17;
inline constexpr std::int32_t kMetalFirstRow = 38;  // top of the first row, from the panel's top
inline constexpr std::int32_t kMetalLabelX = 52;    // the labels' left edge, from the panel's left
inline constexpr std::int32_t kMetalButtonHeight = 20;
inline constexpr std::int32_t kMetalButtonPitch = 33;  // the height of a recess: those of two rows meet
inline constexpr render::Size kVolumeBarSize{155, 12};

// The panel with its frame, its empty list field and the title. The switch column runs from the top of the field over
// `column_height` pixels (0 = none).
void draw_metal_panel(NativePainter& painter, const MetalArt& art, const MetalPanel& panel, std::string_view title,
                      std::int32_t column_height);
// A dialog title in the lettering of the original's painted ones: `at.x` is its middle, `at.y` the top of the capitals;
// `room` = columns it may take.
void draw_metal_title(NativePainter& painter, std::string_view title, render::Point at, std::int32_t room);
// The switch of the row with its top at `row_top` (screen pixels).
void draw_switch(NativePainter& painter, const MetalArt& art, const MetalPanel& panel, std::int32_t row_top, bool on);
// Ten segments, `percent` / 10 of them lit.
void draw_volume_bar(NativePainter& painter, const MetalArt& art, render::Point at, std::int32_t percent);
// The line that closes a part of the list field, from edge to edge.
void draw_metal_rule(NativePainter& painter, const MetalArt& art, const MetalPanel& panel, std::int32_t y);
// The recess around a button of the metal look; draw it before the button.
void draw_socket(NativePainter& painter, const MetalArt& art, render::Rect button);
// A dark field with a word in the recess of a button, as large as the button that would stand there.
void draw_socket_field(NativePainter& painter, const MetalArt& art, render::Rect button, std::string_view utf8);

// A button of the given size with its label in capitals, in our lettering; a long word gets narrower letters.
void draw_button(NativePainter& painter, const ButtonArt& art, render::Rect r, std::string_view label, bool pressed,
                 bool enabled);
// Two more buttons of the console windows (0 left, 1 right): their places in the middle of the pipe frame's device, and
// the dark slot that takes the place of the device's display; draw the slot before the buttons.
[[nodiscard]] render::Rect console_middle_button(std::size_t index) noexcept;
void draw_console_slot(NativePainter& painter, render::Point moved = {});  // `moved` from its place at 640x480
void draw_scroll_bar(Surface& surface, const ScrollBarArt& art, const ListScroller& scroller);

// A help box over any screen: a right click on an option opens it, the next click or key closes it.
class HelpBoxScreen final : public Screen {
public:
    HelpBoxScreen(std::shared_ptr<const HelpBoxArt> art, std::string title, std::string text);
    [[nodiscard]] std::string_view name() const noexcept override { return "help-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;
    [[nodiscard]] const std::string& title() const noexcept { return title_; }
    [[nodiscard]] const std::string& text() const noexcept { return text_; }

private:
    std::shared_ptr<const HelpBoxArt> art_;
    std::string title_;
    std::string text_;
};

// The box of HelpBoxScreen for `lines` lines of text, with its title; returns where the first line starts. The lines
// are kHelpBoxPitch apart, kHelpBoxTextWidth wide and look like kHelpBoxText.
inline constexpr std::int32_t kHelpBoxPitch = 13;
inline constexpr std::int32_t kHelpBoxTextWidth = 344;
inline constexpr TextLook kHelpBoxText{.font = 2, .shade = {0, 14, 0}, .body = {18, 36, 14}};
render::Point draw_help_box(Surface& surface, const NativePainter& painter, const NoticeBoxArt& art,
                            std::string_view title, std::size_t lines);
// The title of that box as font text, in as many lines as the box's width asks for.
[[nodiscard]] std::vector<std::string> help_title_lines(const NativePainter& painter, std::string_view title);

// NativePainter::wrap for a text of several paragraphs: a line break (\n) begins a new line. With `keep_empty` two of
// them leave a line without words, else it is left out.
[[nodiscard]] std::vector<std::string> wrap_paragraphs(const NativePainter& painter, const TextLook& look,
                                                       std::string_view text, std::int32_t width,
                                                       bool keep_empty = false);

// Takes the last character off a UTF-8 text, with all its bytes; an empty text stays empty.
void drop_last_character(std::string& text);
// The UTF-8 text shortened with "..." to fit `width` pixels.
[[nodiscard]] std::string shortened(const NativePainter& painter, const TextLook& look, std::string text,
                                    std::int32_t width);
// The same for a line the player is typing: the end stays, "..." stands for what does not fit before it.
[[nodiscard]] std::string tail_fitting(const NativePainter& painter, const TextLook& look, std::string text,
                                       std::int32_t width);

// Capital letters, the umlauts included (button labels and dialog titles of the original are in capitals).
[[nodiscard]] std::string upper_utf8(std::string_view utf8);

}  // namespace openmoo2::ui
