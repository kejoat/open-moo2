// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The guide of the campaign editor (docs/design/campaign-editor-steps.md sections 1 and 4, #1638; Remake only): five
// pages from a name to a map that can be played, in the look of the original's dialogs. The pages hold nothing of the
// campaign themselves: they show and change editor::Work.
//
// Every page is a list of spots (what can be clicked or reached with Tab), made anew whenever it is asked for. So the
// mouse, the keys, the drawing and the tests all use the same places, and no page can forget the keyboard.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/work.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/star_map.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kEditorRaces = 13;

// Pictures of the pages, all from the player's data.
struct EditorArt {
    std::shared_ptr<const MetalArt> metal{};
    std::shared_ptr<const TutorialMarkArt> marks{};  // the brackets round a star of the map
    std::shared_ptr<const NoticeBoxArt> box{};       // the box the player of the campaign will see
    StarMapArt stars{};
    formats::Vga6Palette portrait_colours{};
    std::array<PixelImage, kEditorRaces> portraits{};  // 76 x 88
};
[[nodiscard]] Expected<std::shared_ptr<const EditorArt>, std::string> load_editor_art(Assets& assets);

// Names of the player's own data (UTF-8).
struct EditorNames {
    std::array<std::string, kEditorRaces> races{};
    std::array<std::string, kEditorRaces> about{};  // what the race can do, as the new game tells it
    std::string money = "BC";                       // the unit of the data's language
};

enum class EditorPage : std::uint8_t { name, who, galaxy, tasks, words };
inline constexpr std::size_t kEditorPages = 5;

// Where the author is. It outlives the screen, so a test game comes back to the same page and the same letter.
struct EditorPlace {
    EditorPage page = EditorPage::name;
    int focus = 0;                                      // the spot the keys are at
    std::size_t seat = 0;                               // page "who": 0 the player, then the opponents
    std::string task{};                                 // page "tasks": the goal ...
    editor::FieldKind field = editor::FieldKind::none;  // ... and its field
    bool after_victory = false;                         // page "words": which of the two texts
    TextEdit edit{};
};
// A desk that goes away writes what is not saved yet, whatever ends it: the editor is left, the program ends, an error.
struct EditorDesk {
    EditorDesk() = default;
    EditorDesk(const EditorDesk&) = delete;
    EditorDesk& operator=(const EditorDesk&) = delete;
    EditorDesk(EditorDesk&&) = delete;
    EditorDesk& operator=(EditorDesk&&) = delete;
    ~EditorDesk();
    std::unique_ptr<editor::Work> work{};
    EditorPlace place{};
    // The player has said yes to the script of this campaign (#159): then no change of it asks again at this desk.
    bool script_known = false;
};

inline constexpr MetalPanel kEditorPanel{{22, 22}, {316, 58}};

class EditorScreen final : public Screen {
public:
    struct Host {
        std::function<Transition()> play{};   // the campaign as it is now, and back to this desk
        std::function<Transition()> leave{};  // to the list
        std::function<Transition(const std::string& title, const std::string& text)> show_box{};
        std::function<std::uint32_t()> new_seed{};
    };
    // What can be clicked, or reached with Tab.
    struct Spot {
        enum class Kind : std::uint8_t {
            button,
            lamp,   // one of a group, or a line of a list
            field,  // of a sentence
            text,   // one line that is typed
            area,   // several lines
            map,
        };
        int id = 0;
        Kind kind = Kind::button;
        render::Rect rect{};
        std::string label{};
        bool on = false;  // the chosen one of its group
        bool enabled = true;
    };

    EditorScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                 std::shared_ptr<EditorDesk> desk, Language language, Host host);

    [[nodiscard]] std::string_view name() const noexcept override { return "campaign-editor"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    [[nodiscard]] bool takes_text() const noexcept override;
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;
    void other_opens() override;
    void press_lost() override { other_opens(); }
    // The spot the keys are at, as light (#1420). In a text the cursor shows it, on the map the star.
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::int64_t shown_page() const override { return static_cast<std::int64_t>(place_->page); }
    // What is pressed several times in a row: a number, a value of a sentence, undo, another galaxy.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override;
    void draw(Surface& surface) override;

    // For tests and the drawing: the spots of the page in the order of Tab, the one the keys are at, and the line at
    // the bottom.
    [[nodiscard]] std::vector<Spot> spots() const;
    [[nodiscard]] int focus() const noexcept { return place_->focus; }
    [[nodiscard]] EditorPage page() const noexcept { return place_->page; }
    [[nodiscard]] std::string status() const;
    [[nodiscard]] const editor::Work& work() const noexcept { return *desk_->work; }
    // Every text the page draws outside of its spots, with the room it has; `tell` hears them.
    using Heard = std::function<void(std::string_view text, std::int32_t width, std::int32_t room)>;
    void set_heard(Heard heard) { heard_ = std::move(heard); }

private:
    struct Field {  // a field of a sentence on the page
        std::string task{};
        editor::FieldKind kind = editor::FieldKind::none;
        render::Rect rect{};
        std::string text{};
    };
    struct SentencePart {  // plain words of a sentence
        render::Point at{};
        std::string text{};
    };
    struct HandGoal {  // a goal written by hand: the whole sentence is one place
        std::size_t task = 0;
        render::Rect rect{};
    };
    struct Sentences {
        std::vector<Field> fields{};
        std::vector<HandGoal> by_hand{};
        std::vector<SentencePart> words{};
        std::int32_t bottom = 0;
    };

    [[nodiscard]] std::string say(Bilingual words) const;
    [[nodiscard]] std::string in_money_of_data(std::string text) const;
    [[nodiscard]] bool german() const { return language_ == Language::german; }
    [[nodiscard]] const editor::Plan& plan() const { return desk_->work->plan(); }
    // ---- the spots of each page ----
    void name_spots(std::vector<Spot>& out) const;
    void who_spots(std::vector<Spot>& out) const;
    void galaxy_spots(std::vector<Spot>& out) const;
    void task_spots(std::vector<Spot>& out) const;
    void words_spots(std::vector<Spot>& out) const;
    void status_spots(std::vector<Spot>& out) const;
    [[nodiscard]] Sentences sentences() const;
    [[nodiscard]] const editor::Task* chosen_task() const;
    [[nodiscard]] std::vector<std::string> rival_names() const;
    [[nodiscard]] std::string race_name(int race) const;
    // ---- input ----
    Transition key(const InputEvent& event);
    Transition press(int id);
    void go(EditorPage page);
    void put_focus(int id);
    void step_focus(int by);
    bool move_focus(int right, int down);
    bool field_key(const InputEvent& event);
    bool map_key(const InputEvent& event);
    bool text_key(const InputEvent& event);
    Transition back();
    Transition leave();
    Transition play();
    void take_star(int star);
    void set_field(const editor::Task& value, editor::FieldKind field);
    void typed_digit(int digit);
    void change(Bilingual step, editor::Plan to);
    void text_is_another();       // after undo and redo
    void tell(std::string text);  // in the line at the bottom, for a while
    [[nodiscard]] std::optional<std::pair<std::string, std::string>> help_of(int id) const;
    // ---- text ----
    struct Typed {
        editor::Work::Text what = editor::Work::Text::title;
        std::string text{};
        std::size_t most = 0;  // bytes, or signs of a star's name
    };
    [[nodiscard]] std::optional<Typed> typed() const;  // the text of the focus
    [[nodiscard]] TextRule rule(const Typed& typed) const;
    void store(const Typed& typed);
    [[nodiscard]] std::vector<TextLine> area_lines() const;
    void show_cursor();
    [[nodiscard]] std::size_t area_place(render::Point at) const;
    [[nodiscard]] std::size_t line_place(render::Point at) const;
    // ---- drawing (editor_draw.cpp) ----
    void draw_page(NativePainter& painter);
    void draw_name(NativePainter& painter);
    void draw_who(NativePainter& painter);
    void draw_galaxy(NativePainter& painter);
    void draw_tasks(NativePainter& painter);
    void draw_words(NativePainter& painter);
    void draw_status(NativePainter& painter);
    void draw_spot(NativePainter& painter, const Spot& spot);
    void draw_map(NativePainter& painter, render::Rect area, bool places);
    void heard(const NativePainter& painter, const TextLook& look, std::string_view text, std::int32_t room) const;
    std::int32_t lines(NativePainter& painter, const TextLook& look, render::Point at, std::string_view text,
                       std::int32_t width, std::size_t most) const;

    std::shared_ptr<const EditorArt> art_;
    std::shared_ptr<const EditorNames> names_;
    std::shared_ptr<EditorDesk> desk_;
    EditorPlace* place_;
    LiveLanguage language_;
    Host host_;
    Heard heard_{};
    bool keys_ = false;          // the last input was a key: the map shows the star it is at
    std::optional<int> held_{};  // the button that is held down
    bool inside_ = false;        // and the pointer is on it
    bool leave_anyway_ = false;  // Escape was pressed though nothing could be saved
    bool play_anyway_ = false;   // the same with PLAY IT
    int digits_ = 0;             // typed into the number so far
    int cursor_star_ = -1;       // the star the arrow keys are at
    int seen_star_ = -1;         // the star under the pointer
    std::size_t first_line_ = 0;
    std::string note_{};
    int note_ticks_ = 0;
    std::uint32_t ticks_ = 0;
};

// The numbers of the spots, for the program's own tests.
namespace editor_spot {
inline constexpr int kBack = 1, kUndo = 2, kPlay = 3, kNext = 4, kRepair = 5, kTakeIt = 6;
inline constexpr int kTitle = 10, kSeat = 20, kRemoveRival = 30, kRace = 40, kStrength = 60;
inline constexpr int kSize = 80, kNewGalaxy = 90, kGalaxyBefore = 91;
inline constexpr int kMap = 100, kLess = 101, kMore = 102, kStarName = 103, kRemoveTask = 104, kCard = 110;
inline constexpr int kHandGoal = 160;     // + the goal's number: one written by hand
inline constexpr int kFieldOfTask = 200;  // + 10 * the goal's number + the number of the field in its sentence
inline constexpr int kWhich = 120, kArea = 122, kShow = 123;
}  // namespace editor_spot

// The place of the text on the page "words", and how many lines of it are seen at once.
inline constexpr std::size_t kEditorLines = 11;

}  // namespace openmoo2::ui
