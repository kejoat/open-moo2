// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The encyclopedia (#305, docs/design/encyclopedia.md) in the look of the original's dialogs: the areas in a row at the
// top, below it at the left a search field and the pages of the chosen area, then the page with its numbers and text. A
// wide canvas has a third column with the picture, a narrow one shows it on the page (#2411); it always stands in the
// same room (#2810). Links are words of the text (#2816). The window uses the whole canvas. It knows neither the game
// nor the player: the app hands in the book.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/book_pictures.hpp"
#include "openmoo2/ui/encyclopedia_book.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/stop_picture.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "openmoo2/ui/turning_picture.hpp"

namespace openmoo2::ui {

struct FieldPlace;
class PictureFit;
inline constexpr render::Size kBookLargest{1280, 720};

// Pixels the words of the open book need. The numbers here stand for a book without letters.
struct BookMeasures {
    std::int32_t name = 170;  // the longest name of all areas, so the list is as wide in each of them
    std::array<std::int32_t, kBookAreaCount> areas{70, 50, 60, 48, 36, 104, 64, 38};
    std::int32_t known = 0;  // the word of the button beside the search; 0 = the book has nothing it could leave out
};

// Where the parts stand on a canvas: more rows give longer lists and pages.
struct EncyclopediaLayout {
    MetalPanel panel{};
    std::array<render::Rect, kBookAreaCount> areas{};  // each word with half of the space beside it
    std::int32_t rule_y = 0;                           // the line below them
    render::Rect search{};                             // the box to type into (#2807)
    render::Rect known{};                              // the button beside it (#2808); no width = there is none
    std::int32_t list_rule = 0;                        // the line between them and the list
    render::Rect entry_bar{};                          // of the list, at its right
    render::Rect list{};                               // the rows of the pages
    render::Rect page{};                               // the page's rows
    render::Rect page_bar{};                           // at the right of the page
    // The third column; no width = the picture stands on the page.
    render::Rect side{};
    // The room of every picture: the same place on all pages (#2810). In the third column it stays where it is, on the
    // page it moves with the rows.
    render::Rect room{};
    render::Rect back{};
    render::Rect tree{};
    render::Rect close{};
    std::size_t list_rows = 0;
    std::size_t page_rows = 0;
};
// `picture`: false = the open page has none. Then there is no third column, and only the page and its scroll bar stand
// otherwise (#2875).
[[nodiscard]] EncyclopediaLayout encyclopedia_layout(render::Size canvas, const BookMeasures& words = {},
                                                     bool picture = true) noexcept;
inline constexpr std::int32_t kBookRow = 15;   // a row of the lists
inline constexpr std::int32_t kBookLine = 13;  // a line of a page

// The lines of a value behind its label: the first one has `first` pixels, the ones below `rest`. A word goes on in the
// next line at a mark of the data (code 8) or behind a hyphen of its own; one without such a place starts a line of its
// own, and only what no line can hold is divided at a joint or a syllable (#2601), at last after a letter. A divided
// word always has a hyphen (#889). A number with its sign stays with the word before it where a line can hold both.
// `width` measures a text in pixels.
[[nodiscard]] std::vector<std::string> value_lines(std::string_view value, std::int32_t first, std::int32_t rest,
                                                   const std::function<std::int32_t(std::string_view)>& width);

// The encyclopedia window.
class EncyclopediaScreen final : public Screen {
public:
    // `tree` opens the technology tree (null = no button); it gets the flag its Close button sets so that this window
    // closes too. `start` = the page shown first; none = the first one.
    EncyclopediaScreen(std::shared_ptr<const MetalArt> art, std::shared_ptr<const Book> book, Language language,
                       std::optional<std::size_t> start = std::nullopt,
                       std::function<Transition(std::shared_ptr<bool>)> tree = nullptr);

    [[nodiscard]] std::string_view name() const noexcept override { return "encyclopedia"; }
    [[nodiscard]] bool takes_text() const noexcept override { return true; }
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kBookLargest; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        buttons_.let_go();
        list_scroll_.let_go();
        page_scroll_.let_go();
        edit_.end_drag();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition tick() override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override {
        std::vector<HeldButton> out = held_list(buttons_, list_scroll_, page_scroll_);
        out.insert(out.begin(), HeldButton{.field = layout_.search, .own = true});
        return out;
    }
    [[nodiscard]] bool drag_from(render::Point press) const override {
        return list_scroll_.track().contains(press) || page_scroll_.track().contains(press) ||
               layout_.search.contains(press);
    }
    [[nodiscard]] MarkFields mark_fields() const override;  // what its keys stand on
    // The parts of the window: Tab goes from one to the next, the arrows stay inside, Enter presses. Letters search in
    // each of them.
    // `motion` = a turning picture, `mine` = the button "known" beside the search.
    enum class BookPart : std::uint8_t { list, links, motion, chapters, mine, buttons };
    [[nodiscard]] BookPart part() const noexcept { return part_; }
    void draw(Surface& surface) override;

    // This window lies over the tree: Back leads there, Close also closes what is below (through `close_all`).
    void set_over_tree(std::shared_ptr<bool> close_all);
    // Makes the book again in the language of now, with the same pages at the same numbers: the player can choose
    // another one while the window is open (#1296).
    using BookSource = std::function<std::shared_ptr<const Book>()>;
    void set_book_source(BookSource source) { source_ = std::move(source); }
    // What is hidden (#2418); asked at every look, the player can change it while the window is open.
    void set_hides(std::function<BookHide()> hides);

    // Where the turning pictures come from (#2471), read when their page is opened; null = the page keeps its still
    // one. `moves` is asked at every look: false = the picture is held where it is, as with the calm pictures.
    using TurningSource = std::function<std::shared_ptr<const TurningPicture>(int app)>;
    void set_turning(TurningSource source, std::function<bool()> moves);
    // Where the pictures of a page that `shows` something come from, asked when it is opened (#2812, #2814).
    using PictureSource = std::function<std::shared_ptr<const BookPicture>(const BookPage& page)>;
    void set_pictures(PictureSource source);
    // What a click on a turning picture does: it holds the pictures or lets them go on (#2499, #2839). `there`: false =
    // it would do nothing now, because the animations are off.
    struct MotionSwitch {
        std::function<bool()> there{};
        std::function<void()> press{};
    };
    void set_motion_switch(MotionSwitch click) { motion_switch_ = std::move(click); }
    // The trial of #2499 (stop_picture.hpp): true = stop shows the still picture, asked at every look.
    void set_trial(std::function<bool()> stop_shows_still);
    // What the picture does now: it turns, runs on to the nearest frame, changes into the still one or back, is still
    // or is held.
    enum class Motion : std::uint8_t { turns, runs_on, fades_out, still, fades_in, held };
    [[nodiscard]] Motion motion() const noexcept { return motion_; }
    // Where a click holds the picture or lets it go on: the part of its room that is in sight. None on a page without a
    // turning picture, or while a click would do nothing.
    [[nodiscard]] std::optional<render::Rect> motion_rect() const;
    [[nodiscard]] bool moving() const noexcept { return moving_; }
    // The frame that is drawn now, none while the page has a still picture.
    [[nodiscard]] std::optional<std::size_t> turning_frame() const;

    [[nodiscard]] const Book& book() const noexcept { return *book_; }
    [[nodiscard]] std::optional<std::size_t> page() const noexcept { return page_; }
    [[nodiscard]] BookArea area() const noexcept { return area_; }
    void other_opens() override { edit_.end_drag(); }
    void shown_again() override { by_pointer_ = false; }  // what lay over it has closed: the pointer is elsewhere
    [[nodiscard]] const std::string& query() const noexcept { return query_; }
    [[nodiscard]] const std::vector<std::size_t>& shown() const noexcept { return shown_; }
    // Where an entry of the list or the heading of a group stands, when it is in sight.
    [[nodiscard]] std::optional<render::Rect> entry_rect(std::size_t entry) const;
    [[nodiscard]] std::optional<render::Rect> heading_rect(int group) const;
    // The button "known" (#2415, #2808): the list the original's technology review has. It can be pressed where a list
    // holds things the empire lacks; elsewhere it is dim, and mine_rect() is empty.
    [[nodiscard]] bool only_mine() const noexcept { return mine_; }
    [[nodiscard]] std::optional<render::Rect> mine_rect() const;
    [[nodiscard]] std::size_t page_scroll() const noexcept { return page_scroll_.first(); }
    [[nodiscard]] const EncyclopediaLayout& layout() const noexcept { return layout_; }
    // Where the shown picture and its room stand with the page at its top (known after a draw); no picture = empty.
    [[nodiscard]] render::Rect picture_rect() const noexcept {
        return {picture_.at.x, picture_.at.y, picture_.image.size.w, picture_.image.size.h};
    }
    [[nodiscard]] render::Rect room_rect() const noexcept {
        return picture_.image.empty() ? render::Rect{} : layout_.room;
    }
    // The place of the link `n` of the shown page, when it is in sight (known after a draw); of one that goes on in the
    // next line, the first part.
    [[nodiscard]] std::optional<render::Rect> link_rect(std::size_t n) const;
    // The names below the things in the room, font codes, with the place of their letters (known after a draw).
    struct PictureName {
        std::string words{};
        std::size_t font = 2;
        render::Rect at{};
    };
    [[nodiscard]] const std::vector<PictureName>& picture_names() const noexcept { return picture_.names; }
    // The words of every link as they are drawn (known after a draw).
    [[nodiscard]] std::vector<std::string> link_words() const;
    // The lines of the shown page's text as they are drawn (known after a draw).
    [[nodiscard]] std::vector<std::string> text_lines() const;
    // The lines of each value in the head of the shown page (known after a draw).
    [[nodiscard]] std::vector<std::vector<std::string>> fact_lines() const;
    void open(std::size_t page);  // as a link does: the shown page goes into the history

protected:
    void canvas_changed() override;

private:
    // A piece of a line of text, `link` = the number of the link it belongs to.
    struct Piece {
        std::string words{};
        std::int32_t x = 0;  // from the left edge of the page
        std::int32_t w = 0;
        std::optional<std::size_t> link{};
    };
    struct Row {
        enum class Kind : std::uint8_t { title, fact, text, gap };
        Kind kind = Kind::gap;
        std::string first{};   // label of a fact, else the line
        std::string second{};  // value of a fact
        std::vector<Piece> pieces{};
    };
    // The page's picture in the size in which it stands in its room.
    struct Picture {
        PixelImage image{};
        render::Point at{};  // with the page at its top
        std::vector<PictureName> names{};
    };
    [[nodiscard]] FieldPlace query_place() const noexcept;
    // How far the picture has moved up with the page: only where it stands on the page.
    [[nodiscard]] std::int32_t picture_up() const noexcept {
        return beside() ? 0 : static_cast<std::int32_t>(page_scroll_.first()) * kBookLine;
    }
    void refilter();
    void switch_mine();
    void show_focus();  // the marked entry, with its heading when that stands right above
    void mark_open_page();
    void look_at_language();
    void look_at_hides();
    [[nodiscard]] bool pictures_move() const;
    void look_at_motion();
    [[nodiscard]] bool has_motion_switch() const;
    void press_motion();
    [[nodiscard]] bool trial_on() const;
    StopPicture& trial_picture();
    const StopPicture::Shown* trial_shown();  // what the trial shows in place of a frame now, if anything
    void find_turning();
    void find_links();            // those of the shown page that lead to a page one may see
    void show(std::size_t page);  // without history
    void open_found(std::size_t page);
    void choose_area(BookArea area);
    Transition back();
    Transition key(const InputEvent& event);
    Transition press_button(std::size_t button);
    Transition press_part();  // Enter
    [[nodiscard]] std::size_t link_count() const noexcept { return links_.size(); }
    void next_part(bool back);
    bool step_part(int by);                                     // false = the arrow means something else here
    [[nodiscard]] std::optional<std::size_t> link_row() const;  // the row of the lit link, known after a draw
    void measure();                                             // what the words of the book need
    void place_parts();                                         // every part anew, the lists stay where they are
    void layout_rows(const NativePainter& painter);
    void look_at_room();  // whether the open page needs one
    void fit_turning();
    const PixelImage& fitted_frame(std::size_t frame);
    void layout_picture(const NativePainter& painter, const BookPage& page);
    void layout_several(const NativePainter& painter);
    void layout_text(const NativePainter& painter, const BookPage& page);
    void draw_room(NativePainter& painter) const;
    void draw_picture(Surface& surface, const PixelImage& image) const;
    void draw_list(NativePainter& painter);
    void draw_search(NativePainter& painter) const;
    void draw_mine(NativePainter& painter) const;
    void draw_arrow(NativePainter& painter, std::size_t entry, bool chosen) const;
    void draw_row(NativePainter& painter, const Row& row, render::Point at, std::optional<std::size_t> glowing) const;
    [[nodiscard]] bool beside() const noexcept { return layout_.side.w > 0; }
    struct ListRow;
    [[nodiscard]] const ListRow* list_line_at(render::Point at) const noexcept;  // a heading as well
    [[nodiscard]] std::optional<std::size_t> list_row_at(render::Point at) const noexcept;
    // The group of the list that is looked through now, whose heading is brighter (#2631); -1 = none.
    [[nodiscard]] int lit_group() const noexcept;
    // A line of the list as it lights up: from the edge to the scroll bar, or to the page without one.
    [[nodiscard]] render::Rect list_line(std::size_t visible) const noexcept;
    [[nodiscard]] std::optional<BookArea> area_at(render::Point at) const noexcept;
    [[nodiscard]] std::optional<std::size_t> link_at(render::Point at) const noexcept;
    [[nodiscard]] bool lacks(std::size_t page) const noexcept;  // a page about something the empire does not have

    std::shared_ptr<const MetalArt> art_;
    std::shared_ptr<const Book> book_;
    LiveLanguage language_;
    Language shown_language_;  // the book's
    BookSource source_{};
    std::function<Transition(std::shared_ptr<bool>)> tree_;
    std::shared_ptr<bool> closing_ = std::make_shared<bool>(false);
    bool over_tree_ = false;
    BookMeasures measures_{};
    EncyclopediaLayout layout_;
    ButtonRow buttons_;
    ListScroller list_scroll_;
    ListScroller page_scroll_;
    BookArea area_ = BookArea::technologies;
    std::string query_{};
    TextEdit edit_{};
    std::vector<std::size_t> shown_{};
    // A row of the list: a heading, or an entry with its place in `shown_`.
    struct ListRow {
        std::optional<std::size_t> entry{};
        int group = -1;
    };
    std::vector<ListRow> list_{};
    bool mine_ = false;                  // only what the empire has
    bool mine_can_ = false;              // the button would change this list
    std::vector<std::size_t> row_of_{};  // of every entry
    std::size_t focus_ = 0;
    bool untouched_ = true;  // no entry of the list has been the open page since it was made
    BookPart part_ = BookPart::list;
    std::size_t part_at_ = 0;  // the lit link, chapter or button
    // What the pointer lights: nothing while the keys are used, and nothing while a button, a bar or a marked text
    // holds the mouse, because letting go there presses no line.
    [[nodiscard]] render::Point pointed() const noexcept {
        const bool busy = buttons_.active() || edit_.dragging() || list_scroll_.dragging() || page_scroll_.dragging() ||
                          list_scroll_.pressed_arrow() || page_scroll_.pressed_arrow();
        return by_pointer_ && !busy ? mouse_ : render::Point{-1, -1};
    }
    bool by_pointer_ = false;      // the last input was the mouse's
    render::Point mouse_{-1, -1};  // where the mouse was last: a real movement leads back to the list
    std::optional<std::size_t> page_{};
    std::vector<std::size_t> history_{};
    bool by_typing_ = false;  // the open page is one the typing of a search has brought: the next one takes its place
    std::vector<BookLink> links_{};
    std::function<BookHide()> hides_{};
    BookHide hide_ = BookHide::nothing;  // at the last look
    std::vector<Row> rows_{};
    Picture picture_{};
    bool with_picture_ = true;  // the layout has a place for one
    render::Size room_size_{};
    std::vector<std::uint8_t> room_lines_{};  // of the room, made when its size changes
    TurningSource turning_source_{};
    std::function<bool()> moves_{};
    std::shared_ptr<const TurningPicture> turning_{};  // of the open page
    // Its frames in the size of the room, each made when it is shown for the first time.
    std::vector<PixelImage> fitted_{};
    render::Size fitted_size_{};
    std::shared_ptr<PictureFit> fit_{};
    std::shared_ptr<const TurningPicture> fitted_of_{};  // which one, and
    render::Size fitted_for_{};                          // for which room
    MotionSwitch motion_switch_{};
    PictureSource picture_source_{};
    std::shared_ptr<const BookPicture> shows_{};  // what the open page has from there
    bool clicked_here_ = false;                   // since the window opened
    std::function<bool()> trial_{};
    std::optional<StopPicture> trial_picture_{};  // made when it is needed
    Motion motion_ = Motion::held;
    int faded_ = 0;         // how far the still picture has come, of StopPicture::kFadeTicks
    bool moving_ = false;   // at the last look: pictures may move
    std::size_t step_ = 0;  // of its round
    TurningPace pace_{};
    bool stale_ = true;  // the rows need laying out again
};

}  // namespace openmoo2::ui
