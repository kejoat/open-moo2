// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Everything that is wrong or missing in a campaign as one list (docs/design/campaign-editor-steps.md section 3.15,
// #2491; Remake only): what stops the campaign first, then the hints. SHOW ME leads to the text, the way or the goal
// itself, and BACK from there to this list.
//
// Like the other pages it holds nothing of the campaign: it shows editor::Work::points(). The list is one spot
// (EditorScreen::Spot), inside of which the arrows walk.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/editor/work.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

namespace editor_check {
struct Places;
}

class CheckScreen final : public Screen {
public:
    using Spot = EditorScreen::Spot;

    CheckScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                std::shared_ptr<EditorDesk> desk, Language language, EditorHost host);
    ~CheckScreen() override;
    CheckScreen(const CheckScreen&) = delete;
    CheckScreen& operator=(const CheckScreen&) = delete;
    CheckScreen(CheckScreen&&) = delete;
    CheckScreen& operator=(CheckScreen&&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override { return kEditorName; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kConsoleLargest; }
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return true; }
    [[nodiscard]] std::optional<OwnSize> own_size() const override;
    void own_size_room(bool larger, bool finer, std::int32_t steps) override;
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    void other_opens() override;
    void press_lost() override { other_opens(); }
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::int64_t shown_page() const override;
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override;
    // "Once more" starts though nothing is saved: a double click is not that (#2272).
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return play_anyway_ ? std::optional<std::int64_t>{2} : std::nullopt;
    }
    void draw(Surface& surface) override;

    // ---- for tests and the drawing ----
    [[nodiscard]] std::vector<Spot> spots() const;
    [[nodiscard]] int focus() const noexcept { return place_->focus; }
    [[nodiscard]] std::string status() const;
    [[nodiscard]] const editor::Work& work() const noexcept { return *desk_->work; }
    // What stands in the list: one row for each point.
    struct Row {
        editor::Advice::Kind kind = editor::Advice::Kind::look;
        std::string station{};             // its title, or "Campaign"
        std::vector<std::string> words{};  // the sentence, in lines as wide as the page has room
        std::string file{};                // where to change it when no page can, else ""
        std::int32_t height = 0;
    };
    [[nodiscard]] std::vector<Row> rows() const;
    [[nodiscard]] std::size_t chosen() const;  // the row the keys are at
    // Where one of them is; none = not in sight.
    [[nodiscard]] std::optional<render::Rect> row_rect(std::size_t row) const;
    using Heard = std::function<void(std::string_view text, std::int32_t width, std::int32_t room)>;
    void set_heard(Heard heard) { heard_ = std::move(heard); }

private:
    [[nodiscard]] std::string say(Bilingual words) const { return std::string{words.in(language_)}; }
    [[nodiscard]] std::string said(const editor::Words& words) const { return german() ? words.de : words.en; }
    [[nodiscard]] bool german() const { return language_ == Language::german; }
    [[nodiscard]] editor_check::Places places() const;
    [[nodiscard]] std::vector<Row> rows_in(const editor_check::Places& at) const;
    [[nodiscard]] std::vector<render::Rect> rects_of(const editor_check::Places& at,
                                                     const std::vector<Row>& rows) const;  // no height = not in sight
    void status_spots(std::vector<Spot>& out, const editor_check::Places& at) const;
    void key_spots(std::vector<Spot>& out, const editor_check::Places& at) const;
    [[nodiscard]] std::optional<std::pair<std::string, std::string>> help_of(int id) const;
    // ---- input ----
    Transition key(const InputEvent& event);
    Transition press(int id);
    void choose(std::size_t row);
    void walk(std::int64_t by);
    void show_row();
    void look_ahead();  // at the galaxy of one more map
    void step_focus(int by);
    bool move_focus(int right, int down);
    void keep_in_sight();
    Transition show_me();
    void repair();
    Transition play();
    void tell(std::string text);
    [[nodiscard]] Transition change_screen(EditorPage page);
    void canvas_changed() override;
    void follow_look();
    // ---- drawing (editor_check_draw.cpp) ----
    void draw_rows(Surface& surface, NativePainter& painter, const editor_check::Places& at);
    void draw_status(NativePainter& painter, const editor_check::Places& at);
    void heard(std::string_view text, std::int32_t width, std::int32_t room) const;

    std::shared_ptr<const EditorArt> art_;
    std::shared_ptr<const EditorNames> names_;
    std::shared_ptr<EditorDesk> desk_;
    EditorPlace* place_;
    LiveLanguage language_;
    EditorHost host_;
    std::array<bool, 2> size_room_{};
    std::unique_ptr<editor_parts::Backdrop> backdrop_;
    bool large_letters_ = false;
    Heard heard_{};
    bool keys_ = false;
    std::optional<int> held_{};
    bool inside_ = false;
    bool play_anyway_ = false;
    std::string note_{};
    int note_ticks_ = 0;
    std::uint32_t ticks_ = 0;
};

// The numbers of its spots; the buttons at the bottom have those of the chart (chart_spot::kShowMe, editor_spot).
namespace check_spot {
inline constexpr int kPoints = 600;                    // the list
inline constexpr int kBefore = 601, kNextPoint = 602;  // the row above, the row below
}  // namespace check_spot

}  // namespace openmoo2::ui
