// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The encyclopedia (#305, docs/design/encyclopedia.md) in the look of the original's dialogs: at the left a search
// line, the areas and the pages of the chosen one, at the right the page with its picture, numbers, text and links.
// It uses the whole canvas. It knows neither the game nor the player: the app hands in the book.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/encyclopedia_book.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

inline constexpr render::Size kBookLargest{1280, 720};

// Where the parts stand on a canvas: more rows give longer lists and pages.
struct EncyclopediaLayout {
    MetalPanel panel{};
    render::Rect search{};
    render::Rect areas{};  // kBookAreaCount rows
    render::Rect list{};   // the rows of the pages
    render::Rect entry_bar{};
    render::Rect page{};  // the page's rows
    render::Rect page_bar{};
    render::Rect back{};
    render::Rect tree{};
    render::Rect close{};
    std::size_t list_rows = 0;
    std::size_t page_rows = 0;
};
[[nodiscard]] EncyclopediaLayout encyclopedia_layout(render::Size canvas) noexcept;
inline constexpr std::int32_t kBookRow = 15;   // a row of the lists
inline constexpr std::int32_t kBookLine = 13;  // a line of a page

// The lines of a value behind its label: the first one has `first` pixels, the ones below `rest`. A word goes on in the
// next line at a mark of the data (code 8) or behind a hyphen of its own; one without such a place starts a line of its
// own, and only what no line can hold is divided after a letter. A divided word always has a hyphen (#889). `width`
// measures a text in pixels.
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
        out.insert(out.begin(), HeldButton{.field = search_field(), .own = true});
        return out;
    }
    [[nodiscard]] bool drag_from(render::Point press) const override {
        return list_scroll_.track().contains(press) || page_scroll_.track().contains(press) ||
               search_field().contains(press);
    }
    [[nodiscard]] MarkFields mark_fields() const override;  // what its keys stand on
    // The parts of the window: Tab goes from one to the next, the arrows stay inside, Enter presses. Letters search in
    // each of them.
    enum class BookPart : std::uint8_t { list, links, chapters, buttons };
    [[nodiscard]] BookPart part() const noexcept { return part_; }
    void draw(Surface& surface) override;

    // This window lies over the tree: Back leads there, Close also closes what is below (through `close_all`).
    void set_over_tree(std::shared_ptr<bool> close_all);
    // Makes the book again in the language of now, with the same pages at the same numbers: the player can choose
    // another one while the window is open (#1296).
    using BookSource = std::function<std::shared_ptr<const Book>()>;
    void set_book_source(BookSource source) { source_ = std::move(source); }

    [[nodiscard]] const Book& book() const noexcept { return *book_; }
    [[nodiscard]] std::optional<std::size_t> page() const noexcept { return page_; }
    [[nodiscard]] BookArea area() const noexcept { return area_; }
    void other_opens() override { edit_.end_drag(); }
    [[nodiscard]] const std::string& query() const noexcept { return query_; }
    [[nodiscard]] const std::vector<std::size_t>& shown() const noexcept { return shown_; }
    [[nodiscard]] std::size_t page_scroll() const noexcept { return page_scroll_.first(); }
    // The place of the link `n` of the shown page, when its row is in sight (known after a draw).
    [[nodiscard]] std::optional<render::Rect> link_rect(std::size_t n) const;
    // The lines of the shown page's text as they are drawn (known after a draw).
    [[nodiscard]] std::vector<std::string> text_lines() const;
    // The lines of each value in the head of the shown page (known after a draw).
    [[nodiscard]] std::vector<std::vector<std::string>> fact_lines() const;
    void open(std::size_t page);  // as a link does: the shown page goes into the history

protected:
    void canvas_changed() override;

private:
    struct Row {
        enum class Kind : std::uint8_t { title, fact, text, heading, link, gap };
        Kind kind = Kind::gap;
        std::string first{};   // label of a fact, else the line
        std::string second{};  // value of a fact
        std::size_t link = 0;
    };
    // The line of the search, empty before the first draw.
    [[nodiscard]] render::Rect search_field() const noexcept {
        return query_at_.x > 0 ? render::Rect{query_at_.x - 4, query_at_.y - 4,
                                              layout_.search.x + layout_.search.w - query_at_.x + 8, 16}
                               : render::Rect{};
    }
    void refilter();
    void mark_open_page();
    void look_at_language();
    void show(std::size_t page);  // without history
    void choose_area(BookArea area);
    Transition back();
    Transition key(const InputEvent& event);
    Transition press_button(std::size_t button);
    Transition press_part();  // Enter
    [[nodiscard]] std::size_t link_count() const noexcept { return page_ ? book_->pages[*page_].links.size() : 0; }
    void next_part(bool back);
    bool step_part(int by);                                     // false = the arrow means something else here
    [[nodiscard]] std::optional<std::size_t> link_row() const;  // the row of the lit link, known after a draw
    void layout_rows(const NativePainter& painter);
    [[nodiscard]] std::optional<std::size_t> list_row_at(render::Point at) const noexcept;
    [[nodiscard]] std::optional<BookArea> area_at(render::Point at) const noexcept;
    [[nodiscard]] std::optional<std::size_t> link_at(render::Point at) const noexcept;
    [[nodiscard]] render::Rect row_rect(std::size_t visible) const noexcept;

    std::shared_ptr<const MetalArt> art_;
    std::shared_ptr<const Book> book_;
    LiveLanguage language_;
    Language shown_language_;  // the book's
    BookSource source_{};
    std::function<Transition(std::shared_ptr<bool>)> tree_;
    std::shared_ptr<bool> closing_ = std::make_shared<bool>(false);
    bool over_tree_ = false;
    EncyclopediaLayout layout_;
    ButtonRow buttons_;
    ListScroller list_scroll_;
    ListScroller page_scroll_;
    BookArea area_ = BookArea::technologies;
    std::string query_{};
    TextEdit edit_{};
    render::Point query_at_{};  // where its letters begin (known after a draw)
    std::vector<std::size_t> shown_{};
    std::size_t focus_ = 0;
    BookPart part_ = BookPart::list;
    std::size_t part_at_ = 0;      // the lit link, chapter or button
    render::Point mouse_{-1, -1};  // where the mouse was last: a real movement leads back to the list
    std::optional<std::size_t> page_{};
    std::vector<std::size_t> history_{};
    std::vector<Row> rows_{};
    bool stale_ = true;  // the rows need laying out again
};

}  // namespace openmoo2::ui
