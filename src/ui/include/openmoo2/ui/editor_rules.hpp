// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Goals and events of a map in the campaign editor (docs/design/campaign-editor-steps.md section 3.14, #2100; Remake
// only): the star map with marks at the stars they speak of, a time line of the turns below it, a list of all of them,
// and the chosen one as sentences with fields. The simple view offers ready-made ones, the extended view everything a
// map can do; both show the same.
//
// Like the other pages it holds nothing of the campaign: it shows and changes editor::Work. What can be clicked or
// reached with Tab is a spot (EditorScreen::Spot); a list, the map and the time line are one spot each, inside of which
// the arrows walk.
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

#include "openmoo2/editor/rules.hpp"
#include "openmoo2/editor/work.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

namespace editor_rules {
struct Places;
struct Flow;
struct Shown;
}  // namespace editor_rules

class MapRulesScreen final : public Screen {
public:
    using Spot = EditorScreen::Spot;
    using Tab = RulesPlace::Tab;
    using Open = RulesPlace::Open;

    MapRulesScreen(std::shared_ptr<const EditorArt> art, std::shared_ptr<const EditorNames> names,
                   std::shared_ptr<EditorDesk> desk, Language language, EditorHost host);
    ~MapRulesScreen() override;
    MapRulesScreen(const MapRulesScreen&) = delete;
    MapRulesScreen& operator=(const MapRulesScreen&) = delete;
    MapRulesScreen(MapRulesScreen&&) = delete;
    MapRulesScreen& operator=(MapRulesScreen&&) = delete;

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
    void draw(Surface& surface) override;

    // ---- for tests and the drawing ----
    [[nodiscard]] std::vector<Spot> spots() const;
    [[nodiscard]] int focus() const noexcept { return place_->focus; }
    [[nodiscard]] std::string status() const;
    [[nodiscard]] const editor::Work& work() const noexcept { return *desk_->work; }
    [[nodiscard]] const std::vector<editor::Rule>& rules() const;
    [[nodiscard]] const editor::Rule* chosen() const;
    [[nodiscard]] const RulesPlace& where() const noexcept { return place_->rules; }
    // The rows of the list: of all goals and events, or of what can be taken now.
    struct Row {
        std::string text{};
        bool heading = false;
        bool enabled = true;
        bool on = false;
        std::size_t number = 0;  // of the rule, of the choice, of the form ...
    };
    [[nodiscard]] const std::vector<Row>& rows() const;
    // Where one of them is; none = not in sight.
    [[nodiscard]] std::optional<render::Rect> row_rect(std::size_t row) const;
    // The mark of a rule on the time line.
    [[nodiscard]] std::optional<render::Rect> mark_rect(const editor::RuleRef& rule) const;
    using Heard = std::function<void(std::string_view text, std::int32_t width, std::int32_t room)>;
    void set_heard(Heard heard) { heard_ = std::move(heard); }

private:
    struct Typed {
        enum class What : std::uint8_t { place, id, text, note };
        What what = What::text;
        std::string text{};
        std::string id{};  // of the place, of the ships ...
        editor::IdKind kind{};
        std::size_t most = 0;
        bool lines = false;
    };
    struct Field {
        const editor::Slot* slot = nullptr;
        const JsonValue* part = nullptr;
        const JsonValue* value = nullptr;
    };

    [[nodiscard]] std::string say(Bilingual words) const { return std::string{words.in(language_)}; }
    [[nodiscard]] std::string said(const editor::Words& words) const { return german() ? words.de : words.en; }
    [[nodiscard]] std::string said(editor::Said words) const { return std::string{german() ? words.de : words.en}; }
    [[nodiscard]] bool german() const { return language_ == Language::german; }
    [[nodiscard]] const std::string& station() const { return place_->rules.station; }
    [[nodiscard]] const editor::GalaxyFacts* galaxy() const { return work().galaxy_of_map(station()); }
    [[nodiscard]] const JsonValue* in_map(const editor::Path& part) const;
    [[nodiscard]] std::string race_name(int race) const;
    [[nodiscard]] std::string empire_name(std::string_view id) const;
    void make_names();
    [[nodiscard]] const editor_rules::Shown& shown() const;
    [[nodiscard]] const editor::RuleLine* chosen_line() const;
    // What can be added to the chosen line, or to the whole of it.
    struct Extra {
        const editor::Slot* slot = nullptr;
        editor::Path part{};
        bool whole = false;
    };
    [[nodiscard]] std::vector<Extra> extras() const;
    // The part of the file a field stands in, and its name there; the line of a field by the number of its spot.
    [[nodiscard]] std::pair<editor::Path, std::string> field_at(std::size_t line, std::size_t piece) const;
    [[nodiscard]] editor::Path line_of_field(std::size_t number) const;
    // ---- the open field ----
    [[nodiscard]] Field open_field() const;
    [[nodiscard]] bool taking() const { return place_->rules.open != Open::none; }
    [[nodiscard]] std::size_t& first_row() const {
        return taking() ? place_->rules.first_row : place_->rules.first_rule;
    }
    [[nodiscard]] std::string question() const;
    [[nodiscard]] std::optional<editor::IdKind> id_kind(const Field& field) const;
    [[nodiscard]] std::string place_of_field() const;  // the id of the place it names, "" = it asks for none
    // ---- places (editor_rules_places.cpp) ----
    [[nodiscard]] editor_rules::Places places() const;
    [[nodiscard]] const editor_rules::Flow& flow(const editor_rules::Places& at) const;
    void adds_spots(std::vector<Spot>& out, const editor_rules::Places& at) const;
    void sentence_spots(std::vector<Spot>& out, const editor_rules::Places& at, bool all) const;
    void line_spots(std::vector<Spot>& out, const editor_rules::Places& at) const;
    void answer_spots(std::vector<Spot>& out, const editor_rules::Places& at) const;
    void status_spots(std::vector<Spot>& out, const editor_rules::Places& at) const;
    void key_spots(std::vector<Spot>& out, const editor_rules::Places& at) const;
    [[nodiscard]] std::vector<Spot> make_spots(bool all) const;  // `all`: also the fields that are scrolled away
    [[nodiscard]] int turns_shown() const;                       // the last turn of the time line
    [[nodiscard]] std::int32_t turn_at(const editor_rules::Places& at, int turn) const;
    [[nodiscard]] int turn_under(const editor_rules::Places& at, std::int32_t x) const;
    struct Mark {
        std::size_t rule = 0;
        render::Rect rect{};
        bool limit = false;  // the last turn of a goal
    };
    [[nodiscard]] std::vector<Mark> marks(const editor_rules::Places& at) const;
    // ---- rows ----
    void rows_of_rules(std::vector<Row>& out) const;
    void rows_of_cards(std::vector<Row>& out) const;
    void rows_of_choices(std::vector<Row>& out) const;
    // ---- input ----
    Transition key(const InputEvent& event);
    bool list_key(const InputEvent& event);
    bool map_key(const InputEvent& event);
    bool time_key(const InputEvent& event);
    bool field_key(const InputEvent& event);
    Transition press(int id);
    Transition press_field(int id);
    void put_focus(int id);
    void step_focus(int by);
    bool move_focus(int right, int down);
    void keep_in_sight();
    void choose(const editor::RuleRef& rule);
    void show_row(std::size_t row);
    void show_field();
    void open_rows(Open open);
    void close_rows();
    void take_row(std::size_t row);
    void walk_rows(int by);
    void to_sentences(bool line);
    void open_part(const editor::Path& part, const editor::Path& line, std::string_view member);
    void do_step(Bilingual step, const std::function<editor::RuleResult(const editor::RuleEdit&)>& make,
                 const std::string& same = {});
    void after(const editor::Work::RuleDid& did);
    void step_value(int by, bool large);
    void typed_digit(int digit);
    void set_number(std::int64_t value, bool typing);
    void take_star(int star);
    void set_turn(const editor::Rule& rule, int turn);
    void remove_line();
    void move_line(int by);
    Transition show_point(bool here);  // `here` = never on another page
    void show_target(const editor::Target& target);
    void tell(std::string text);
    [[nodiscard]] std::vector<editor::Point> points() const { return work().points_of_map(station()); }
    [[nodiscard]] Transition change_screen(EditorPage page);
    Transition back();
    Transition play();
    void canvas_changed() override;
    void follow_look();
    void press_on_time(render::Point at);
    [[nodiscard]] std::optional<std::pair<std::string, std::string>> help_of(int id) const;
    // ---- texts ----
    [[nodiscard]] std::optional<Typed> typed() const;                   // of the field the keys write into
    [[nodiscard]] std::optional<Typed> typed_of(const Field& f) const;  // of the open field, empty = it has none
    [[nodiscard]] bool field_is_simple(const Field& f) const;           // the simple view can change it
    [[nodiscard]] editor_parts::TypedField typed_field(const editor_rules::Places& at) const;
    [[nodiscard]] TextRule rule_of(const Typed& typed) const;
    void store(const Typed& typed);
    void show_cursor();
    // ---- drawing (editor_rules_draw.cpp) ----
    void draw_map(NativePainter& painter, const editor_rules::Places& at);
    void draw_time(NativePainter& painter, const editor_rules::Places& at);
    void draw_rows(NativePainter& painter, const editor_rules::Places& at);
    void draw_sentences(NativePainter& painter, const editor_rules::Places& at);
    void draw_answer(NativePainter& painter, const editor_rules::Places& at);
    void draw_status(NativePainter& painter, const editor_rules::Places& at);
    void draw_spot(NativePainter& painter, NativePainter& metal, const editor_rules::Places& at, const Spot& spot);
    void heard(std::string_view text, std::int32_t width, std::int32_t room) const;

    std::shared_ptr<const EditorArt> art_;
    std::shared_ptr<const EditorNames> names_;
    std::shared_ptr<EditorDesk> desk_;
    EditorPlace* place_;
    LiveLanguage language_;
    EditorHost host_;
    editor::RuleNames said_names_{};
    std::array<bool, 2> size_room_{};
    std::unique_ptr<editor_parts::Backdrop> backdrop_;
    mutable std::unique_ptr<editor_rules::Shown> shown_;  // what was read out of the document last
    bool large_letters_ = false;
    Heard heard_{};
    bool keys_ = false;
    std::optional<int> held_{};
    bool inside_ = false;
    bool dragging_ = false;           // the mark of an event is held on the time line ...
    std::optional<int> drag_turn_{};  // ... and goes to this turn when it is let go
    render::Point pressed_{};
    int digits_ = 0;
    bool minus_ = false;
    int cursor_star_ = -1, seen_star_ = -1;
    std::size_t point_ = 0;
    bool leave_anyway_ = false, play_anyway_ = false;
    std::string note_{};
    int note_ticks_ = 0;
    std::uint32_t ticks_ = 0;
};

// The numbers of its spots; the keys of the frame, the map and the line at the bottom have those of the other pages
// (editor_spot, chart_spot::kShowMe).
namespace rules_spot {
inline constexpr int kTimeLine = 500, kList = 501, kPick = 502, kClosePick = 503;
inline constexpr int kRulesTab = 505;  // map, list, sentence
inline constexpr int kAddRule = 510;   // goal, event, defeat, at the start
inline constexpr int kAddCondition = 520, kAddEffect = 521, kAddMore = 522, kLineOut = 523, kTurnRound = 524,
                     kGroup = 525, kUp = 526, kDown = 527;
inline constexpr int kByLevel = 532, kShare = 533, kLevel = 534, kDropField = 538, kOpenList = 539;
inline constexpr int kNameField = 540, kTextField = 541;
inline constexpr int kExtended = 545;
inline constexpr std::size_t kEventCardRow = 1000;  // rows of new events: + the number of the ready-made one
inline constexpr int kHandle = 2000;                // + the number of the line
inline constexpr int kRuleField = 3000;             // + the number of the field in the sentences
}  // namespace rules_spot

}  // namespace openmoo2::ui
