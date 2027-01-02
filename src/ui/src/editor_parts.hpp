// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the pages of the campaign editor have in common (editor_screen.hpp, editor_chart.hpp): a text that is typed in a
// field, and the parts of the large pages: their sizes, their colours, fields, and the frame with the star field.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/work.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/reading_font.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/star_map.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui::editor_parts {

// ---- typing ---------------------------------------------------------------------------------------------------------

// Where a text is typed. With `lines` it has rows, of which `rows` are in sight from `first` on; else it is one line.
struct TypedField {
    render::Rect rect{};
    TextWidth width{};
    bool lines = false;
    std::int32_t pitch = 1;
    std::size_t rows = 1;

    [[nodiscard]] std::vector<TextLine> all_lines(std::string_view text) const;
    // Scrolls so far that the cursor is in sight.
    void show_cursor(std::string_view text, const TextEdit& edit, std::size_t& first) const;
    // The place in the text under a point.
    [[nodiscard]] std::size_t place_at(const std::string& text, const TextEdit& edit, std::size_t first,
                                       render::Point at) const;
    // A key inside the text; `nothing` = the key is not the text's.
    TextEdit::Did key(std::string& text, TextEdit& edit, const InputEvent& event, const TextRule& rule,
                      const TextTools* tools) const;
};

// ---- the goals ------------------------------------------------------------------------------------------------------

// A piece of a goal's sentence as it is shown: a sum has the money of the data (`names` may be null). Only a sum: a
// star or an opponent may have "BC" in its name.
[[nodiscard]] std::string shown_piece(editor::Piece piece, const EditorNames* names);

// ---- show me --------------------------------------------------------------------------------------------------------

// Whether a page can go there; everything else is changed in a file.
[[nodiscard]] bool can_show(const editor::Work& work, const editor::Target& target);
// The list of mistakes and gaps is opened from this page, and left again to it.
void open_check(EditorDesk& desk, EditorPage from);
void leave_check(EditorDesk& desk);
// Makes the desk ready for the page that shows the target, and says which one that is.
[[nodiscard]] EditorPage aim_at(EditorDesk& desk, const editor::Target& target);
// "That is changed in the file text/de.json, line 12."
[[nodiscard]] std::string file_words(const editor::Target& target, bool german);

// A line that ends in "..." where it has no more room.
[[nodiscard]] std::string cut_line(const ReadingFont& font, std::string text, std::int32_t room);

// ---- the line at the bottom -----------------------------------------------------------------------------------------

// The sentence at the bottom has two lines: a longer one ends in "...", and a right click shows all of it (#2826).
inline constexpr std::size_t kStatusLines = 2;
[[nodiscard]] std::string fitted_sentence(const ReadingFont& font, std::string words, std::int32_t room);
void draw_sentence(ReadingInk& ink, const ReadingFont& font, render::Rect status, std::int32_t left, std::int32_t right,
                   const std::string& words);
// The box with the whole sentence; null = there is none.
[[nodiscard]] std::unique_ptr<Screen> sentence_box(const EditorArt* art, bool german, const std::string& words);
// A line with less room than this gives its button for the list the place of a repair that is not there.
inline constexpr std::int32_t kNarrowLine = 400;
[[nodiscard]] render::Rect list_button(render::Rect list, render::Rect status, render::Rect repair, bool repairs);

// ---- the large pages ------------------------------------------------------------------------------------------------

inline constexpr std::int32_t kEdge = 8;  // free pixels at the sides of a part
inline constexpr std::int32_t kButtonHeight = 20;
inline constexpr std::int32_t kSocket = 6;                // the metal around a button
inline constexpr std::int32_t kHeadingRows = 24;          // rows of a heading or of the tabs
inline constexpr std::int32_t kColumnGap = 10;            // between the two columns of the wide panel
inline constexpr std::int32_t kListWidth = 66;            // of the button for the list of mistakes and gaps
inline constexpr std::int32_t kLampWords = 72;            // of "saved" and its like beside two tabs (#2828)
inline constexpr Bilingual kListWord{"Check", "Prüfen"};  // "List" is a tab of the page "goals and events"

// How high a small x is: larger letters where there is room for them, and with the switch for larger boxes.
[[nodiscard]] std::int32_t letters_of(render::Size canvas);

// Texts on the dark ground of the panel.
inline constexpr formats::Vga6 kWords{45, 49, 55}, kFieldWords{58, 60, 63}, kAnswer{32, 60, 28}, kQuiet{30, 33, 38};
inline constexpr formats::Vga6 kWarn{62, 60, 26}, kWrong{63, 34, 26};
inline constexpr formats::Vga6 kPanelGround{0, 3, 4}, kStripGround{2, 4, 7}, kBoxGround{1, 4, 7},
    kChosenGround{3, 8, 18}, kAreaGround{1, 2, 4};
inline constexpr formats::Vga6 kFieldGround{3, 7, 22}, kOpenGround{8, 17, 46}, kLitGround{14, 30, 62};
inline constexpr formats::Vga6 kEdgeDark{5, 6, 8}, kEdgeLight{22, 25, 32}, kChosenEdge{30, 38, 56};

// A sunken field with a thin edge.
void draw_field_ground(NativePainter& painter, render::Rect r, formats::Vga6 ground, formats::Vga6 light);
// A piece of a text that is typed, with its part of the marking and with the cursor when that stands in it: a line
// under its place, as the fields of the game have it.
void draw_read_part(NativePainter& painter, ReadingInk& ink, render::Point at, const std::string& text,
                    const TextEdit& edit, TextLine part, bool cursor);
// One line in its field; a long one shows the part with the cursor. Returns the width that is drawn.
std::int32_t draw_read_line(NativePainter& painter, const ReadingFont& font, render::Rect field,
                            const std::string& text, const TextEdit& edit, bool typing);
// The lines of a text in its field; returns the line behind the last one in sight.
std::size_t draw_read_lines(NativePainter& painter, const ReadingFont& font, const TypedField& field,
                            const std::string& text, const TextEdit& edit, std::size_t first, bool typing);

// The frame as it was put together last.
struct FramePicture {
    ConsoleFrame frame{};
    std::int32_t title = -1;
    std::optional<std::size_t> held{};
    WideFrame picture{};
};
// The frame with its title and the star field, each put together once and kept until its place or its words change.
class Backdrop {
public:
    void draw_sky(NativePainter& painter, const StarMapArt& art, render::Rect area);
    void draw_frame(Surface& surface, NativePainter& painter, const ConsoleFrameArt& art, const ConsoleFrame& frame,
                    std::string_view title, std::optional<std::size_t> held);

private:
    std::optional<FramePicture> frame_{};
    render::Rect sky_at_{};
    render::Framebuffer8 sky_{};
};

// ---- two versions of the campaign (editor/storage.hpp)
// ---------------------------------------------------------------

inline constexpr Bilingual kTwoVersions{"There are two versions of this campaign. Which one goes on?",
                                        "Von dieser Kampagne gibt es zwei Fassungen. Welche soll bleiben?"};
inline constexpr Bilingual kChooseWord{"Choose", "Entscheiden"};
// Opens the box. Without one nothing is chosen: there is nothing to ask any more, or the page says why it cannot.
[[nodiscard]] Transition ask_version(EditorDesk& desk, const EditorHost& host);
// For the end of each tick of a page: the answer of the box is pressed there, and the box comes by itself once, not
// while somebody types. Nothing = the page goes on.
[[nodiscard]] std::optional<Transition> on_two_versions(EditorDesk& desk, const EditorHost& host,
                                                        const std::function<Transition(int id)>& press);
// Before a page leads out of the editor: saves, or keeps the campaign beside another version. What the author has to
// read first; nothing = go. Whoever tries once more goes in any case (`anyway`).
[[nodiscard]] std::optional<editor::Words> before_leaving(EditorDesk& desk, bool& anyway);
// What the line at the bottom has no room for, as with the names of files: a box with it. Nothing = it fits.
[[nodiscard]] std::optional<Transition> long_words(const EditorHost& host, const std::string& title,
                                                   const std::string& words);
inline constexpr Bilingual kBoxTitle{"Campaign", "Kampagne"};

// What the player's data call a people, a technology, a building, a leader and a hull, for the sentences about goals.
[[nodiscard]] editor::RuleNames data_names(std::shared_ptr<const EditorNames> names);

// The word of the lamp "saved".
[[nodiscard]] Bilingual lamp_words(const editor::Work& work) noexcept;
// Draws that word, its right end at `at`, the upper edge of the row of buttons. One that is wider than its room beside
// the tabs, as "changed outside", stands in two lines (#3020). `heard`, where set, hears every line with its room.
void draw_lamp_words(const NativePainter& painter, const TextLook& look, render::Point at, const std::string& words,
                     std::int32_t room, const std::function<void(std::string_view, std::int32_t, std::int32_t)>& heard);

}  // namespace openmoo2::ui::editor_parts
