// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// All texts of a campaign with two languages side by side (docs/design/campaign-editor-steps.md section 3.16, #2515;
// Remake only): a list of them in the order of the way, below it the chosen one in both languages. A second language
// can be begun here, and the table can be written to a file for somebody else and taken back.
//
// Like the other pages it holds nothing of the campaign: it shows and changes editor::Work. The list is one spot
// (EditorScreen::Spot), inside of which the arrows walk; the two texts are fields.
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

namespace editor_texts {
struct Places;
}

class TextsScreen final : public Screen {
public:
    using Spot = EditorScreen::Spot;

    TextsScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                std::shared_ptr<EditorDesk> desk, Language language, EditorHost host);
    ~TextsScreen() override;
    TextsScreen(const TextsScreen&) = delete;
    TextsScreen& operator=(const TextsScreen&) = delete;
    TextsScreen(TextsScreen&&) = delete;
    TextsScreen& operator=(TextsScreen&&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override { return kEditorName; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kConsoleLargest; }
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return true; }
    [[nodiscard]] std::optional<OwnSize> own_size() const override;
    void own_size_room(bool larger, bool finer, std::int32_t steps) override;
    [[nodiscard]] bool takes_text() const noexcept override;
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;
    void other_opens() override;
    void press_lost() override { other_opens(); }
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::int64_t shown_page() const override;
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override;
    // "Once more" starts though nothing is saved, or lets a table write over translations: a double click is not that
    // (#2272).
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return play_anyway_   ? std::optional<std::int64_t>{2}
               : take_anyway_ ? std::optional<std::int64_t>{3}
                              : std::nullopt;
    }
    void draw(Surface& surface) override;

    // ---- for tests and the drawing ----
    [[nodiscard]] std::vector<Spot> spots() const;
    [[nodiscard]] int focus() const noexcept { return place_->focus; }
    [[nodiscard]] std::string status() const;
    [[nodiscard]] const editor::Work& work() const noexcept { return *desk_->work; }
    [[nodiscard]] const editor::TextTable& table() const;
    [[nodiscard]] std::size_t chosen() const;  // the row the fields are about
    // Where a row is; none = not in sight.
    [[nodiscard]] std::optional<render::Rect> row_rect(std::size_t row) const;
    using Heard = std::function<void(std::string_view text, std::int32_t width, std::int32_t room)>;
    void set_heard(Heard heard) { heard_ = std::move(heard); }

private:
    struct Typed {
        bool main = false;
        std::string text{};
        editor::TextLimit limit{};
    };

    [[nodiscard]] std::string say(Bilingual words) const { return std::string{words.in(language_)}; }
    [[nodiscard]] std::string said(const editor::Words& words) const { return german() ? words.de : words.en; }
    [[nodiscard]] bool german() const { return language_ == Language::german; }
    [[nodiscard]] const editor::TextRow* row() const;
    [[nodiscard]] std::string station_of(const editor::TextRow& row) const;
    [[nodiscard]] editor_texts::Places places() const;
    [[nodiscard]] std::size_t fit(const editor_texts::Places& at) const;  // rows of the list
    [[nodiscard]] std::optional<std::pair<std::string, std::string>> help_of(int id) const;
    // ---- texts ----
    [[nodiscard]] std::optional<Typed> typed() const;
    [[nodiscard]] editor_parts::TypedField field_of(bool main, const editor_texts::Places& at) const;
    void store(const Typed& typed);
    void show_cursor();
    // ---- input ----
    Transition key(const InputEvent& event);
    bool text_key(const InputEvent& event);
    Transition press(int id);
    Transition back();
    Transition play();
    void put_focus(int id);
    void step_focus(int by);
    bool move_focus(int right, int down);
    void keep_in_sight();
    void choose(std::size_t row);
    void walk(std::int64_t by);
    void show_row();
    void next_missing(bool from_first = false);
    void begin_language();
    void other_language();
    Transition write_table();
    Transition take_table();
    void tell(std::string text, int times = 1);
    [[nodiscard]] Transition change_screen(EditorPage page);
    void canvas_changed() override;
    void follow_look();
    // ---- drawing (editor_texts_draw.cpp) ----
    void draw_rows(NativePainter& painter, const editor_texts::Places& at);
    void draw_fields(NativePainter& painter, const editor_texts::Places& at);
    void draw_status(NativePainter& painter, const editor_texts::Places& at);
    void heard(std::string_view text, std::int32_t width, std::int32_t room) const;

    std::shared_ptr<const EditorArt> art_;
    std::shared_ptr<const EditorNames> names_;
    std::shared_ptr<EditorDesk> desk_;
    EditorPlace* place_;
    LiveLanguage language_;
    EditorHost host_;
    std::array<bool, 2> size_room_{};
    std::unique_ptr<editor_parts::Backdrop> backdrop_;
    // The table as it was read last: thousands of texts are not read for every picture.
    mutable editor::TextTable table_{};
    mutable std::optional<std::pair<std::uint64_t, std::string>> read_{};
    bool large_letters_ = false;
    Heard heard_{};
    bool keys_ = false;
    std::optional<int> held_{};
    bool inside_ = false;
    bool play_anyway_ = false;
    bool take_anyway_ = false;  // READ TABLE was pressed, and some translations would give way to the table's
    std::string note_{};
    int note_ticks_ = 0;
    std::uint32_t ticks_ = 0;
};

// The numbers of its spots; the keys of the frame have those of the other pages (editor_spot, check_spot).
namespace texts_spot {
inline constexpr int kTexts = 620;                       // the list
inline constexpr int kMainText = 621, kOtherText = 622;  // the fields
inline constexpr int kBegin = 623, kOther = 624;         // a second language; the next one of several
inline constexpr int kWrite = 625, kTake = 626;          // the table as a file
inline constexpr int kTextsPage = 627;                   // the way here
}  // namespace texts_spot

}  // namespace openmoo2::ui
