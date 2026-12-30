// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The technologies as a tree (#305, docs/design/encyclopedia.md): the research branches side by side, the fields of
// each in their order, and what a field offers. At 640 columns three branches fit, more on a wider canvas; the others
// follow page by page with Left / Right, or one by one and round the ends if the player likes that (#2412). It knows
// neither the game nor the player: the app hands in the lines.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/book_hide.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// What a line of the tree stands for.
enum class TreeLineKind : std::uint8_t { field, cost, open, known, researching, passed_over, never, locked, gap };

// One line of a branch.
struct TreeLine {
    TreeLineKind kind = TreeLineKind::gap;
    std::string text{};                 // font codes
    std::optional<std::size_t> page{};  // of the encyclopedia
    bool unfinished = false;            // the first line of the first field the empire has not finished
};
// One research branch of the tree.
struct TreeBranch {
    std::string heading{};  // font codes
    std::vector<TreeLine> lines{};
};

// Places of the tree screen's parts.
struct TreeLayout {
    MetalPanel panel{};
    render::Rect headings{};
    render::Rect body{};
    render::Rect bar{};
    render::Rect legend{};
    render::Rect back{};
    render::Rect left{};  // <
    render::Rect pages{};
    render::Rect right{};  // >
    render::Rect close{};
    std::size_t columns = 0;  // branches in sight
    std::int32_t column_width = 0;
    std::size_t rows = 0;
};
[[nodiscard]] TreeLayout tree_layout(render::Size canvas, std::size_t branches) noexcept;
inline constexpr render::Size kTreeLargest{1280, 720};
inline constexpr std::int32_t kTreeLine = 13;

// The research tree of all branches side by side.
class TechTreeScreen final : public Screen {
public:
    // `open_page` opens a page of the encyclopedia over the tree. Close sets `close_all`, so that the window below
    // closes too; without it Close only closes the tree. `goes_round` is asked at every look, the player can change it
    // while the tree is open: true = the arrows go round the ends and < and > move by one branch; none or false = the
    // arrows stop there and the tree is turned by whole pages.
    TechTreeScreen(std::shared_ptr<const MetalArt> art, std::vector<TreeBranch> branches, Language language,
                   std::function<Transition(std::size_t page)> open_page,
                   std::shared_ptr<bool> close_all = std::make_shared<bool>(false),
                   std::function<bool()> goes_round = nullptr);

    // Makes the lines again in the language of now (#1296).
    using BranchSource = std::function<std::vector<TreeBranch>()>;
    void set_branch_source(BranchSource source) { source_ = std::move(source); }
    // What the source leaves out (#2418): the lines are made again when the player chooses otherwise in the open tree.
    void set_hides(std::function<BookHide()> hides) {
        hides_ = std::move(hides);
        hide_ = hides_ ? hides_() : BookHide::nothing;
    }

    [[nodiscard]] std::string_view name() const noexcept override { return "tech-tree"; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kTreeLargest; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        buttons_.let_go();
        scroll_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    Transition tick() override;
    // A row or line counts where the button is let go (docs/re/input-fields.md): the whole screen is one field.
    [[nodiscard]] std::vector<HeldButton> held_buttons() const override { return held_list(buttons_, scroll_); }
    [[nodiscard]] bool drag_from(render::Point press) const override { return scroll_.track().contains(press); }
    // Two areas: the lines with a page, and the buttons. The arrows go through the whole tree, which moves along.
    [[nodiscard]] MarkFields mark_fields() const override;
    bool walk_mark(MarkStep step) override;
    // A right click leaves here and explains nothing: Shift + Enter does nothing.
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return true; }
    std::int32_t scroll_list(std::int32_t lines) override;
    void shown_again() override { mouse_ = {-1, -1}; }  // a page over it has closed: the pointer is elsewhere
    void draw(Surface& surface) override;

    [[nodiscard]] std::size_t first_branch() const noexcept { return first_; }
    [[nodiscard]] std::size_t first_row() const noexcept { return scroll_.first(); }
    [[nodiscard]] const TreeLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] const std::vector<TreeBranch>& branches() const noexcept { return branches_; }

protected:
    void canvas_changed() override;

private:
    void look_at_language();
    void look_at_option();
    [[nodiscard]] bool goes_round() const { return goes_round_ && goes_round_(); }
    [[nodiscard]] std::size_t last_first() const;  // the first branch in sight at the end of the tree
    void show_from(std::size_t branch);            // the view begins there, or on its page
    void bring_in(std::size_t branch);             // moves the view only when the branch is out of sight
    void turn(bool forward);                       // < and >
    void measure();
    [[nodiscard]] const TreeLine* line_at(render::Point at) const noexcept;

    std::shared_ptr<const MetalArt> art_;
    std::vector<TreeBranch> branches_;
    LiveLanguage language_;
    Language shown_language_;  // the lines'
    BranchSource source_{};
    std::function<BookHide()> hides_{};
    BookHide hide_ = BookHide::nothing;  // at the last look
    std::function<Transition(std::size_t)> open_page_;
    std::shared_ptr<bool> closing_;
    std::function<bool()> goes_round_;
    bool round_ = false;  // at the last look
    TreeLayout layout_;
    ButtonRow buttons_;
    ListScroller scroll_;
    render::Point mouse_{-1, -1};  // the line there glows
    std::size_t first_ = 0;
    std::size_t kept_ = 0;  // the branch whose page is shown: it stays in sight in a window of another size
};

}  // namespace openmoo2::ui
