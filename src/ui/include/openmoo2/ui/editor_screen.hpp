// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The guide of the campaign editor (docs/design/campaign-editor-steps.md sections 1 and 4, #1638; Remake only): five
// pages from a name to a map that can be played, in the look of the original's dialogs. The pages hold nothing of the
// campaign themselves: they show and change editor::Work.
//
// One more page is no part of the guide but the first of the editor's large ones (section 3.12, #1726): all of the map
// at once in the frame of the main screen, on a canvas of any size and with a size of its own.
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
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/star_map.hpp"
#include "openmoo2/ui/text_edit.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"

namespace openmoo2::ui {

namespace editor_places {
struct Places;
}
namespace editor_parts {
struct TypedField;
class Backdrop;
}  // namespace editor_parts

inline constexpr std::size_t kEditorRaces = 13;

// The page "console": from so many columns on the map stands beside the panel, and the panel has two columns.
inline constexpr std::int32_t kConsoleMiddle = 960, kConsoleWide = 1600;
inline constexpr render::Size kConsoleLeast{960, 540};  // the canvas it asks for where the window has it
inline constexpr render::Size kConsoleLargest{4096, 4096};
// What is shown where the canvas has room for one thing, or beside the map.
enum class ConsoleView : std::uint8_t { map, goals, words };

// Pictures of the pages, all from the player's data.
struct ChartArt;  // chart_art.hpp
struct EditorArt {
    std::shared_ptr<const ChartArt> chart{};
    std::shared_ptr<const ConsoleFrameArt> frame{};  // of the page "console"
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
    // By number, as the file has them; empty = the data have none.
    std::vector<std::string> technologies{}, buildings{}, leaders{}, hulls{};
};

enum class EditorPage : std::uint8_t { name, who, galaxy, tasks, words, console, chart, rules, check, texts };
inline constexpr std::size_t kEditorPages = 5;  // of the guide

// Where the author is on the chart (editor_chart.hpp).
struct ChartPlace {
    enum class Tab : std::uint8_t { chart, station, campaign };
    EditorPage from = EditorPage::chart;  // the page of the guide it was opened from; chart = from the list
    Tab tab = Tab::chart;   // where the canvas shows one thing at a time; beside the chart one of the other two
    std::string station{};  // the chosen one
    std::optional<editor::WayRef> pick{};  // this way is asked for a target
    std::string aim{};                     // and the keys are at this station
    std::size_t first_way = 0;             // of its ways in the panel, where not all have room
    std::size_t page = 0, answer = 0;      // of the chosen station
    int leader = 0;                        // whose reservation the lamp shows
    int detail = -1;                       // how much a card shows, 0 the most; -1 = by the room there is
    render::Point scroll{};                // the first column and row of the chart in sight, in pixels
    std::size_t first_line = 0;            // of the text
};

// Where the author is on the page "goals and events" (editor_rules.hpp).
struct RulesPlace {
    enum class Tab : std::uint8_t { map, list, sentence };  // where the canvas shows one thing at a time
    // What can be taken now, in the place of the list: a new goal, event ..., something for the chosen one, or what
    // stands in the open field.
    enum class Open : std::uint8_t { none, goal, event, defeat, start, condition, effect, more, value };
    EditorPage from = EditorPage::console;  // the page it was opened from
    std::string station{};                  // the map
    Tab tab = Tab::list;
    bool extended = false;  // everything a map can do, not only the ready-made ones
    std::optional<editor::RuleRef> rule{};
    editor::Path line{};         // of the chosen rule: the line that is taken out, moved ...; empty = the first one
    editor::Path part{};         // where the open field stands ...
    std::string member{};        // ... and its name, "" = none is open
    std::size_t level = 1;       // of a number with one for each level: easy, normal, hard
    std::size_t first_rule = 0;  // the first row of the list in sight
    Open open = Open::none;
    std::size_t row = 0, first_row = 0;  // of what can be taken
    std::string find{};                  // only rows with these letters
    std::int32_t scroll = 0;             // of the sentences, in pixels
    std::size_t first_line = 0;          // of a text
    std::string raw{};                   // a name as it is typed, before it becomes one of the file
    bool typing = false;                 // `raw` counts
};

// Where the author is in the list of mistakes and gaps (editor_check.hpp).
struct CheckPlace {
    EditorPage from = EditorPage::chart;  // the page it was opened from
    std::size_t row = 0, first = 0;       // the chosen one, and the first in sight
    // That page as it was: SHOW ME leads to other maps and other pages, and BACK brings all of it back.
    bool from_chart = false, after_victory = false;
    EditorPage guide = EditorPage::tasks;
    ConsoleView view = ConsoleView::goals;
    RulesPlace rules{};
    std::string map{};  // the map the pages of the guide were about
};

// Where the author is in the table of all texts (editor_texts.hpp).
struct TextsPlace {
    EditorPage from = EditorPage::chart;  // the page it was opened from
    std::string other{};                  // the language beside the main one, "" = the campaign's second
    std::size_t row = 0, first = 0;       // the chosen one, and the first in sight
    std::size_t first_line = 0;           // of the text that is typed
};

// Where the author is. It outlives the screen, so a test game comes back to the same page and the same letter.
struct EditorPlace {
    EditorPage page = EditorPage::name;
    EditorPage guide = EditorPage::tasks;  // the page "console" and the chart: where they were opened from
    bool from_chart = false;               // a page of the guide: it shows a map of the chart and leads back there
    ConsoleView view = ConsoleView::goals;
    int finer = 0;                                      // and so many steps finer (below 0: larger) than it begins with
    int focus = 0;                                      // the spot the keys are at
    std::size_t seat = 0;                               // page "who": 0 the player, then the opponents
    std::string task{};                                 // page "tasks": the goal ...
    editor::FieldKind field = editor::FieldKind::none;  // ... and its field
    bool after_victory = false;                         // page "words": which of the two texts
    TextEdit edit{};
    ChartPlace chart{};
    RulesPlace rules{};
    CheckPlace check{};
    TextsPlace texts{};
    std::optional<editor::Target> aim{};  // what SHOW ME wants to see: the page that opens next goes there
    bool from_check = false;              // the page was opened by the list, so BACK leads there
};
// What the program does for the pages.
struct EditorHost {
    std::function<Transition()> play{};   // the campaign as it is now, and back to this desk
    std::function<Transition()> leave{};  // to the list
    std::function<Transition(const std::string& title, const std::string& text)> show_box{};
    std::function<std::uint32_t()> new_seed{};
    // The box that asks which of two versions of the campaign goes on; `answer` gets whether the other one is taken.
    // Closed without an answer it is asked again by the button in the line at the bottom.
    std::function<Transition(const editor::Choice& choice, std::function<void(bool take)> answer)> choose_version{};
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
    bool version_asked = false;          // the box has come by itself
    std::optional<bool> take_version{};  // its answer, for the next tick of the page: true = the other version
};

inline constexpr MetalPanel kEditorPanel{{22, 22}, {316, 58}};

class EditorScreen final : public Screen {
public:
    using Host = EditorHost;
    // What can be clicked, or reached with Tab.
    struct Spot {
        enum class Kind : std::uint8_t {
            button,
            lamp,   // one of a group, or a line of a list
            field,  // of a sentence
            text,   // one line that is typed
            area,   // several lines
            map,
            key,  // of the frame of the page "console"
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
    ~EditorScreen() override;
    EditorScreen(const EditorScreen&) = delete;
    EditorScreen& operator=(const EditorScreen&) = delete;
    EditorScreen(EditorScreen&&) = delete;
    EditorScreen& operator=(EditorScreen&&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override { return kEditorName; }
    [[nodiscard]] bool opaque() const noexcept override { return console_; }
    // The page "console" uses any canvas and asks for dots of its own size.
    [[nodiscard]] bool wide() const noexcept override { return console_; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override { return kConsoleLargest; }
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return console_; }
    [[nodiscard]] std::optional<OwnSize> own_size() const override;
    void own_size_room(bool larger, bool finer, std::int32_t steps) override;
    [[nodiscard]] bool takes_text() const noexcept override;
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    Transition handle(const InputEvent& event) override;
    // "Once more" leaves or starts though nothing is saved: a double click is not that (#2272).
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        // Each warning is a question of its own.
        return leave_anyway_  ? std::optional<std::int64_t>{1}
               : play_anyway_ ? std::optional<std::int64_t>{2}
                              : std::nullopt;
    }
    Transition tick() override;
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] bool drag_from(render::Point press) const override;
    void other_opens() override;
    void press_lost() override { other_opens(); }
    // The spot the keys are at, as light (#1420). In a text the cursor shows it, on the map the star.
    [[nodiscard]] MarkFields mark_fields() const override;
    [[nodiscard]] std::int64_t shown_page() const override {
        return static_cast<std::int64_t>(place_->page) * 8 + (console_ ? static_cast<std::int64_t>(place_->view) : 0);
    }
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
    [[nodiscard]] ConsoleView view() const noexcept { return place_->view; }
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
        std::vector<std::int32_t> tops{};  // of each goal
        std::int32_t bottom = 0;
    };

    [[nodiscard]] std::string say(Bilingual words) const;
    [[nodiscard]] std::string said(const editor::Words& words) const { return german() ? words.de : words.en; }
    [[nodiscard]] std::string in_money_of_data(std::string text) const;
    [[nodiscard]] bool german() const { return language_ == Language::german; }
    [[nodiscard]] const editor::Plan& plan() const { return desk_->work->plan(); }
    // ---- the spots of each page ----
    void name_spots(std::vector<Spot>& out) const;
    void who_spots(std::vector<Spot>& out) const;
    void galaxy_spots(std::vector<Spot>& out) const;
    void task_spots(std::vector<Spot>& out) const;
    void words_spots(std::vector<Spot>& out) const;
    void goal_spots(std::vector<Spot>& out, const editor_places::Places& places) const;
    void card_spots(std::vector<Spot>& out, const editor_places::Places& places) const;
    void status_spots(std::vector<Spot>& out) const;
    // The page "console" (editor_console.cpp).
    void console_spots(std::vector<Spot>& out) const;
    [[nodiscard]] editor_places::Places console_places() const;
    Transition press_console(int id);
    void show_view(ConsoleView view);
    void next_view(int by);
    void to_the_map();  // where the canvas shows one thing at a time: a star is asked for
    void canvas_changed() override;
    void keep_in_sight();  // the keys never stand on what this page does not show now
    [[nodiscard]] Transition change_screen(EditorPage page);  // between the guide and the page "console"
    // Where the parts of the page are that both have.
    [[nodiscard]] editor_places::Places places() const;
    [[nodiscard]] Sentences sentences(const editor_places::Places& at) const;
    [[nodiscard]] TextWidth area_width(const editor_places::Places& at) const;
    [[nodiscard]] const editor::Task* chosen_task() const;
    [[nodiscard]] std::vector<std::string> rival_names() const;
    [[nodiscard]] std::string race_name(int race) const;
    [[nodiscard]] std::string heading() const;
    [[nodiscard]] bool shows_end() const;  // the words after the victory belong to this map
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
    // `of_places` is said instead of the general sentence about places that moved.
    void change(Bilingual step, editor::Plan to, std::string of_places = {});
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
    [[nodiscard]] const std::string& area_text() const;
    [[nodiscard]] editor_parts::TypedField area_field(const editor_places::Places& at) const;
    [[nodiscard]] editor_parts::TypedField typed_field() const;
    void show_cursor();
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
    // Of the page "console" (editor_console_draw.cpp).
    void draw_console(Surface& surface);
    void draw_goals(NativePainter& painter, NativePainter& metal, const editor_places::Places& at);
    void draw_open_field(NativePainter& painter, const editor_places::Places& at);
    void draw_area(NativePainter& painter, const editor_places::Places& at);
    void draw_console_status(NativePainter& painter, const editor_places::Places& at);
    void draw_console_spot(NativePainter& painter, NativePainter& metal, const editor_places::Places& at,
                           const Spot& spot);
    void draw_console_frame(Surface& surface, NativePainter& painter, const editor_places::Places& at);
    [[nodiscard]] std::string field_words() const;  // what the open field asks, or the star under the pointer
    [[nodiscard]] std::string lamp_words() const;   // whether everything is saved
    void heard(const NativePainter& painter, const TextLook& look, std::string_view text, std::int32_t room) const;
    std::int32_t lines(NativePainter& painter, const TextLook& look, render::Point at, std::string_view text,
                       std::int32_t width, std::size_t most) const;

    std::shared_ptr<const EditorArt> art_;
    std::shared_ptr<const EditorNames> names_;
    std::shared_ptr<EditorDesk> desk_;
    EditorPlace* place_;
    LiveLanguage language_;
    Host host_;
    bool console_ = false;             // this screen shows the page "console", for as long as it is open
    std::array<bool, 2> size_room_{};  // a larger and a finer size are left
    std::unique_ptr<editor_parts::Backdrop> backdrop_;
    std::string map_{};  // the station this page is about
    Heard heard_{};
    bool keys_ = false;          // the last input was a key: the map shows its star, a goal its field
    std::optional<int> held_{};  // the button that is held down
    bool inside_ = false;        // and the pointer is on it
    bool leave_anyway_ = false;  // Escape was pressed though nothing could be saved
    bool play_anyway_ = false;   // the same with PLAY IT
    int digits_ = 0;             // typed into the number so far
    int cursor_star_ = -1;       // the star the arrow keys are at
    int seen_star_ = -1;         // the star under the pointer
    std::size_t first_line_ = 0;
    // The switch for larger boxes changes the large page's letters and lines without another canvas (#1920).
    void follow_look();
    bool large_letters_ = false;
    std::string note_{};
    int note_ticks_ = 0;
    std::uint32_t ticks_ = 0;
};

// The screen for the page the desk is at.
[[nodiscard]] std::unique_ptr<Screen> open_editor_page(std::shared_ptr<const EditorArt> art,
                                                       std::shared_ptr<const EditorNames> names,
                                                       std::shared_ptr<EditorDesk> desk, Language language,
                                                       EditorHost host);

// The numbers of the spots, for the program's own tests.
namespace editor_spot {
inline constexpr int kBack = 1, kUndo = 2, kPlay = 3, kNext = 4, kRepair = 5, kTakeIt = 6, kConsole = 7, kStory = 8;
// The answers to the question which of two versions goes on (kTakeIt, too): no buttons, the box gives them.
inline constexpr int kKeepMine = 9;
// Asks it. It stands in the place of kRepair, and that can happen while the button is held: with a number of its own
// the release does nothing then.
inline constexpr int kChooseVersion = 139;
inline constexpr int kTitle = 10, kSeat = 20, kRemoveRival = 30, kRace = 40, kStrength = 60;
inline constexpr int kSize = 80, kNewGalaxy = 90, kGalaxyBefore = 91;
inline constexpr int kMap = 100, kLess = 101, kMore = 102, kStarName = 103, kRemoveTask = 104, kCard = 110;
inline constexpr int kHandGoal = 160;     // + the goal's number: one written by hand
inline constexpr int kFieldOfTask = 200;  // + 10 * the goal's number + the number of the field in its sentence
inline constexpr int kWhich = 120, kArea = 122, kShow = 123;
inline constexpr int kTab = 130, kZoom = 134, kRedo = 136, kHelp = 137;  // page "console"
inline constexpr int kRulesPage = 138;                                   // the way to goals and events
}  // namespace editor_spot

// The place of the text on the page "words", and how many lines of it are seen at once.
inline constexpr std::size_t kEditorLines = 11;

}  // namespace openmoo2::ui
