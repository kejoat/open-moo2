// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One campaign while the editor is open (docs/design/campaign-editor-steps.md sections 3.4 and 4, #1638): the document,
// its chart (#1948), the plan of the map that is worked on with the galaxy that belongs to it, and saving by itself.
// The pages (ui/editor_screen.hpp, ui/editor_chart.hpp) ask and tell only this; whoever makes galaxies is given by the
// program.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/chart.hpp"
#include "openmoo2/editor/chart_check.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/galaxy_facts.hpp"
#include "openmoo2/editor/ids.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/rule_edit.hpp"
#include "openmoo2/editor/show_me.hpp"
#include "openmoo2/editor/storage.hpp"
#include "openmoo2/editor/story.hpp"
#include "openmoo2/editor/text_table.hpp"

namespace openmoo2::editor {

struct Meant;    // text_rule.hpp
struct OwnText;  // own_text.hpp

// Where the tables of the texts of the campaigns made here lie that somebody else translates (text_table.hpp).
[[nodiscard]] std::filesystem::path tables_folder(const std::filesystem::path& campaigns);

class Work {
public:
    // Makes the galaxy of a plan as the game will; `rules` = what the campaign says about its rules, as JSON, "" = the
    // recommended ones. The error is a sentence for the author.
    using Look = std::function<Expected<GalaxyFacts, Words>(const Plan&, const std::string& rules)>;
    enum class Lamp : std::uint8_t {
        untouched,  // new, and nothing was done yet: nothing lies on the disk
        saved,
        saving,     // changed; written in a moment
        not_saved,  // or not all of it: why() says the reason; it is tried again
        outside,    // the folder has another version than was saved last: take_outside() or keep_mine()
    };
    enum class Text : std::uint8_t { title, begin, end, place };

    // A new campaign that can be played at once; `campaigns` = the player's folder, `seed` where the search for a fair
    // galaxy begins. Nothing is written before the first change or keep().
    [[nodiscard]] static Expected<std::unique_ptr<Work>, Words> begin(std::string_view language,
                                                                      std::filesystem::path campaigns,
                                                                      std::uint32_t seed, Look look);
    // One that lies in work_folder(). The error: why it cannot be opened.
    [[nodiscard]] static Expected<std::unique_ptr<Work>, Words> open(const std::filesystem::path& folder,
                                                                     std::filesystem::path campaigns, Look look);

    [[nodiscard]] const Plan& plan() const noexcept { return plan_; }
    // Whether the map changes planets when it begins: the galaxy the editor knows is the one before that (#2727).
    [[nodiscard]] bool changes_planets_at_start(std::string_view station) const;
    [[nodiscard]] const GalaxyFacts& galaxy() const noexcept { return facts_; }
    [[nodiscard]] const Document& document() const noexcept { return document_; }
    // What is wrong with the map, the worst first: from the guide, else from the game's own reader.
    [[nodiscard]] const Advice& advice() const noexcept { return advice_; }

    // ---- the chart ----
    [[nodiscard]] const Chart& chart() const noexcept { return chart_; }
    // Another number whenever the campaign has changed, for whoever keeps something made from it.
    [[nodiscard]] std::uint64_t version() const noexcept { return version_; }
    // While typing, show the pending check in place of the previous result. PLAY finishes typing first.
    [[nodiscard]] bool checking() const noexcept { return check_in_ > 0; }
    // Everything that is wrong or missing in the campaign, empty while checking. What stops it comes first.
    [[nodiscard]] const std::vector<Point>& points() const noexcept { return points_; }
    // How many more the reader has found: a list tells fifty mistakes and fifty warnings.
    [[nodiscard]] std::size_t untold() const noexcept { return untold_; }
    // Whether the reader has stopped before it was through: it looks at the ways and names once every part can be
    // read, and at the texts once those are right.
    [[nodiscard]] bool more_behind() const noexcept { return more_behind_; }
    // Where the author changes what a point is about.
    [[nodiscard]] Target target_of(const Point& point) const;
    // Whether plan() is that of a map: without one the pages of the guide have nothing to show.
    [[nodiscard]] bool has_map() const noexcept { return has_map_; }
    // The guide shows the whole campaign: one map and nothing but an ending behind it.
    [[nodiscard]] bool guide_shows_all() const noexcept;
    // Whether the guide can show it as far as it goes: there is one map, and it is none made by hand.
    [[nodiscard]] bool guide_fits() const noexcept { return has_map_ && chart_.maps == 1; }
    // The pages of the guide are about this map from now on; false = it was made by hand.
    bool show_map(std::string_view station);
    // The plan of a map, and its galaxy as far as that was looked at; null = made by hand, or not yet.
    [[nodiscard]] const Plan* plan_of(std::string_view station) const noexcept;
    [[nodiscard]] const GalaxyFacts* galaxy_of_map(std::string_view station) const;
    // Looks at the galaxy of one more map; false = all are known. For the time in which nobody does anything.
    bool look_at_next_map();

    // One step on the chart. `station` = the one to look at afterwards.
    struct Did {
        Words fault{};  // why nothing was changed, empty = done
        std::string station{};
    };
    Did change_chart(std::string step, const std::function<ChartResult(const ChartEdit&)>& make);
    // The switches for ships and designs of a map (#2525). What the author has written about the ships by hand comes
    // back with the switch until something else changes (ChartStation::ships_off); undo brings it back at any time.
    Did toggle_fleet(std::string step, const std::string& station, bool designs);
    // The same switch for the money, the technologies and the leaders, with their limits (ChartStation::bring_off).
    Did toggle_bring(std::string step, const std::string& station);
    // A new station inside this way, behind the station, or before it when that is an ending.
    Did add_station(std::string step, StationKind kind, const WayRef& way, std::optional<Cell> cell = std::nullopt);
    Did add_station(std::string step, StationKind kind, std::string_view station);
    Did tell_story(std::string step, Story story);
    Did repair(std::string step, Point point);  // a copy: the points are made anew by it
    // What stands in a text of the chart while it is typed; `own` = what it gets when it is left empty.
    Words type_title(std::string step, std::string_view station, const std::string& words);  // "" = the campaign
    // `named` = where campaign.json names the text (ChartText).
    Words type_text(std::string step, const Path& named, const std::string& words, const Words& own);

    // ---- goals and events (rules.hpp) ----
    struct RuleDid {
        Words fault{};  // why nothing was changed, empty = done
        Path chosen{};  // the part to look at afterwards, from the map on
        std::string member{};
    };
    // One step on the goals and events of a map, also of one made by hand. `same` = what it is about: the same again
    // and again is one step, until another change or finish_typing(); "" = always one of its own.
    RuleDid change_rules(std::string step, std::string_view station,
                         const std::function<RuleResult(const RuleEdit&)>& make, const std::string& same = {});
    // The name of a group of ships, of something to remember or of a result, while it is typed: whoever names it
    // follows. `now` = its id as it is; the result is the new one, or the fault.
    Expected<std::string, Words> type_id(std::string step, IdKind kind, std::string_view station,
                                         const std::string& now, const std::string& words);
    // The name of a place while it is typed; a place gets one with the first letter, and loses it when it is left
    // empty.
    Words type_place(std::string step, std::string_view station, std::string_view place, const std::string& words);
    // The mistakes of a map, its worst first.
    [[nodiscard]] std::vector<Point> points_of_map(std::string_view station) const;

    // ---- two languages (text_table.hpp) ----
    [[nodiscard]] TextTable text_table(std::string_view other = {}) const {
        return read_text_table(document_, chart_, other);
    }
    Did begin_language(std::string step, std::string_view language);
    // What stands in a text while it is typed, in the main language and in another one. An empty one gets back what it
    // said, and in another language it is no version any more.
    Words type_row(std::string step, const TextRow& row, const std::string& words);
    Words type_translation(std::string step, const std::string& key, std::string_view language,
                           const std::string& words);
    // The file with the table of this campaign; empty = it was never saved.
    [[nodiscard]] std::filesystem::path table_path() const;
    // Writes the table; what somebody else has put into the file is kept beside it. The error: why it cannot be.
    [[nodiscard]] Expected<std::filesystem::path, Words> write_table(std::string_view other, bool german);
    // Takes what the file has, as one step. `over`: also where the author has to say so (TableTaken::asked); that
    // counts for the very file that made the question, another one in its place asks anew.
    [[nodiscard]] Expected<TableTaken, Words> take_table(std::string step, bool over = false);

    // ---- changing ----
    // The document becomes what `to` says, as one step; numbers and texts nobody has touched follow. The result says
    // why nothing was changed, empty = done.
    Words change(std::string step, Plan to);
    // One field of a goal gets the value it has in `value`. The same field again and again is one step, until another
    // change or finish_typing().
    Words set_field(std::string step, const Task& value, FieldKind field);
    // What stands in a field of text while it is typed; `place` for Text::place.
    Words type(Text text, std::string step, const std::string& words, std::string_view place = {});
    // The field is left, or something else is done: an empty text of a box gets the program's own again, a translation
    // without words is none. Every other step does it by itself first. True: what was typed had to be taken back, and
    // take_note() says why.
    bool finish_typing();
    // Whether somebody is in the middle of a text: from its first letter until the field is left.
    [[nodiscard]] bool typing() const noexcept { return typed_.has_value(); }
    // What the page has to say once: why the typing of a field was taken back when it was left, or that an interrupted
    // saving lies among the copies. Empty = nothing.
    [[nodiscard]] Words take_note() { return std::exchange(taken_back_, {}); }
    // Another galaxy, and the one before it (as long as the editor is open).
    Words another_galaxy(std::string step, std::uint32_t seed);
    [[nodiscard]] bool has_galaxy_before() const noexcept;
    Words galaxy_before(std::string step);

    [[nodiscard]] std::string undo_name() const { return document_.undo_name(); }
    [[nodiscard]] std::string redo_name() const { return document_.redo_name(); }
    bool undo();
    bool redo();

    // The names of the player's data: hints speak of a technology, a building or a leader by them (#2921).
    void call_by(RuleNames names);

    // ---- saving ----
    [[nodiscard]] Lamp lamp() const noexcept { return lamp_; }
    [[nodiscard]] const Words& why() const noexcept { return why_; }
    // So many milliseconds have passed: writes what has changed a second ago. While two versions wait for an answer the
    // own one is kept beside the other every five minutes.
    void tick(int milliseconds);
    // The author is done with it: a new campaign that nobody has changed is worth writing, too (#2296).
    void keep() noexcept { lamp_ = lamp_ == Lamp::untouched ? Lamp::saving : lamp_; }
    // At once, before the campaign is played or left; false = it is not on the disk, or another version is there. True
    // also when the folder has to wait for a file somebody holds: all of it lies in one file then (Storage).
    bool save_now();
    // The program ends, the campaign is tried out, or nobody will come back to it: written now, or, when another
    // program has changed the files, kept beside theirs; then beside() says how, else it is empty. False = it is kept
    // nowhere, why() says the reason.
    bool rescue();
    [[nodiscard]] const Words& beside() const noexcept { return beside_; }
    // The window got the focus: whether somebody else has worked on the files.
    void look_outside();
    // What the author has to know when lamp() is `outside`. Nothing = there is nothing to choose any more, and the
    // campaign is saved; or it cannot be told just now, then lamp() stays and take_note() says why. The two answers
    // count for what this has found last.
    [[nodiscard]] std::optional<Choice> question();
    Words take_outside();
    Words keep_mine();
    // The folder of the campaign; empty = nothing was written yet.
    [[nodiscard]] std::filesystem::path folder() const {
        return storage_ ? storage_->folder() : std::filesystem::path{};
    }

private:
    Work(Document document, std::filesystem::path campaigns, Look look)
        : document_(std::move(document)), campaigns_(std::move(campaigns)), look_(std::move(look)) {}
    // Reads chart and plan again after the document has changed.
    void renew(bool defer_check = false);
    [[nodiscard]] Expected<GalaxyFacts, Words> galaxy_of(const Plan& plan);
    [[nodiscard]] const GalaxyFacts* known_galaxy(const Plan& plan) const;
    // The commands for a map and, with another people for the player, for all other maps; `words` = the texts (file and
    // name) that get other words by them.
    struct Change {
        std::vector<Command> commands{};
        std::set<std::pair<std::string, std::string>> words{};
    };
    [[nodiscard]] Expected<Change, Words> commands_for(const Plan& to);
    [[nodiscard]] Expected<Document, Words> new_map(Card card);
    // A plan with the first fair galaxy from its seed on.
    [[nodiscard]] static Expected<GalaxyFacts, Words> fair_plan(Plan& plan, const Look& look, const std::string& rules);
    // What decides about the galaxy of a plan in this campaign.
    [[nodiscard]] std::string mark_of(const Plan& plan) const;
    Did done(ChartResult change, std::string step);
    // ---- the one way to the files, which keeps every text its author has not changed (text_rule.hpp) ----
    // Why this state may not follow on the present one, empty = it may.
    [[nodiscard]] Words kept(const Document& after, const Meant& meant) const;
    enum class Into : std::uint8_t { new_step, last_step };
    // Tried on a copy first. The result: why nothing was changed, empty = done.
    [[nodiscard]] Words carry_out(std::string step, std::vector<Command> commands, const Meant& meant,
                                  Into into = Into::new_step);
    // The text that has the cursor, from its first letter until the field is left.
    struct Typed {
        enum class Empty : std::uint8_t {  // what becomes of it when it is left empty
            back,                          // it says `back` again
            begin,                         // the program's words before the map, as its goals are then
            end,                           // and after it
            title,                         // the program's title for `station`, "" = for the campaign
            none,                          // a translation: there is none any more
            nameless,                      // the place has no name any more
            stays,                         // the guide asks for it
        };
        Path who{};  // the member that names it; without one, or in another language, the text itself
        Empty empty = Empty::stays;
        Words back{};
        std::string station{};
        bool asks = false;  // the star of a goal: the guide does not complain of a name that is being typed
        Path at{};          // where the words stand
    };
    void begin_typing(const Path& who);
    [[nodiscard]] Words type_into(std::string step, Typed how, OwnText own, const std::string& words);
    [[nodiscard]] std::string said_so_far() const;
    Words type_title_of(std::string step, std::string_view station, const std::string& words, const std::string& back);
    Words type_name(std::string step, std::string_view station, std::string_view place, const std::string& words,
                    const std::string& back);
    void changed();
    void step_back_in();
    // Writes what the document says now, also in the middle of the typing.
    bool store();
    void listen();
    [[nodiscard]] std::optional<Words> make_folder();
    void judge();
    void finish_check();
    // A step on the goals together with the words of the map that follow them.
    [[nodiscard]] Expected<Change, Words> with_words(std::vector<Command> commands) const;
    // Why an opponent cannot go: something else speaks of it.
    [[nodiscard]] std::optional<Words> still_named(const std::vector<Command>& commands) const;

    Document document_;
    std::filesystem::path campaigns_;
    Look look_;
    std::optional<Storage> storage_{};
    Plan plan_{};
    GalaxyFacts facts_{};
    std::string facts_of_{};  // the mark of the plan they belong to
    std::string rules_{};     // as Look gets them
    int check_in_ = 0;        // remaining milliseconds of the pause after a letter
    Advice advice_{};
    Chart chart_{};
    std::uint64_t version_ = 0;
    std::vector<Plan> plans_{};  // of all maps the guide can show
    std::vector<Point> points_{};
    std::size_t untold_ = 0;
    bool more_behind_ = false;
    std::string map_{};  // the station plan_ is about
    bool has_map_ = false;
    std::optional<Typed> typed_{};
    Words taken_back_{};
    RuleNames names_{};                               // of the player's data, for the sentences of points()
    std::set<std::string, std::less<>> no_galaxy_{};  // marks of plans whose galaxy cannot be made
    std::vector<std::uint8_t> table_{};               // the file of the table as this program wrote it
    std::string asked_table_{};                       // the file that was read last and asks to be read once more
    // The galaxies that were left, each with the one that came for it. A map has only those that lead to its present
    // one: a new map with the name of one that is gone has none, and Undo brings back the map with its own.
    struct LeftGalaxy {
        std::string map{};
        std::uint32_t left = 0, now = 0;
    };
    [[nodiscard]] const LeftGalaxy* left_galaxy() const noexcept;
    std::vector<LeftGalaxy> seeds_{};
    std::vector<std::pair<std::string, GalaxyFacts>> made_{};  // the last ones, for undo, redo and the chart
    Lamp lamp_ = Lamp::untouched;
    Words why_{};
    Words beside_{};
    void add_note(const Words& said);                 // behind what the page has to say already
    int waited_ = 0;                                  // milliseconds since the last change
    int unsaved_ = 0;                                 // and since the first one that is not saved
    std::pair<std::string, FieldKind> same_field_{};  // the goal and the field the last step has set
    std::string same_rule_{};                         // the same for change_rules()
    struct Naming {
        IdKind kind{};
        std::string station{}, first{}, now{};  // the id before the typing, and as it is
        bool changed = false;                   // the last step is this renaming
        KnownProblems known{};                  // what the game says about the campaign with the first name
    };
    std::optional<Naming> renaming_{};
};

}  // namespace openmoo2::editor
