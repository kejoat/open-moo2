// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The windows of the build lists (#295, docs/design/build-lists.md), in the metal look of the settings dialog: the
// lists with the new colonies they are for, the editor of one list, and the choice of colonies that get one. They know
// neither the game nor the settings file: the app gives them names and takes what the player decides.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::ui {

inline constexpr MetalPanel kBuildListsPanel{{62, 22}, {236, 58}};
inline constexpr std::size_t kBuildListsLines = 17;                    // text lines above the rule
inline constexpr std::size_t kBuildListRows = kBuildListsLines - 1;    // the lists, below the colony's line
inline constexpr std::size_t kBuildEditRows = kBuildListsLines - 2;    // below the name and the headings
inline constexpr std::size_t kBuildTargetRows = kBuildListsLines - 1;  // the colonies, below the list's name

// What the windows need of the art and the texts. `names`: building number (or -2, -3) to its name in the player's
// data.
struct BuildListsArt {
    std::shared_ptr<const MetalArt> metal{};
    std::map<std::int16_t, std::string> names{};
    LiveLanguage language{};
};

// Where the parts are (screen pixels), for the pointer and the tests.
[[nodiscard]] render::Rect build_lists_row_rect(std::size_t visible_row) noexcept;    // a list
[[nodiscard]] render::Rect build_lists_start_rect(std::size_t visible_row) noexcept;  // which new colonies get it
[[nodiscard]] render::Rect build_lists_button_rect(std::size_t index) noexcept;       // use, new, edit, delete, close
[[nodiscard]] render::Rect build_edit_all_rect(std::size_t visible_row) noexcept;     // a building of all
[[nodiscard]] render::Rect build_edit_item_rect(std::size_t visible_row) noexcept;    // an item of the list
[[nodiscard]] render::Rect build_edit_button_rect(std::size_t index) noexcept;        // from queue, clear, OK, cancel
[[nodiscard]] render::Rect build_targets_button_rect(std::size_t index) noexcept;     // all, none, put on, cancel

// The window with the lists: use, make, edit and delete.
class BuildListsScreen final : public Screen {
public:
    // Where the lists can go. `where`: the colony's name, empty = the player chooses colonies after USE.
    struct Place {
        std::string where{};
        std::vector<std::int16_t> queue{};    // what the colony builds: "from queue" of the editor
        std::vector<std::int16_t> waiting{};  // what waits there for its turn
    };
    struct Hooks {
        std::function<void(const std::vector<BuildList>&)> changed{};  // to be stored
        std::function<Transition(const BuildList&)> use{};             // unset: nothing to put a list on
        std::function<void()> forget{};                                // nothing shall wait at the colony any more
    };
    BuildListsScreen(BuildListsArt art, std::vector<BuildList> lists, Place place, Hooks hooks);

    [[nodiscard]] std::string_view name() const noexcept override { return "build-lists"; }
    // The line Space changes.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return selected_; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    // DELETE asks for a second press; a double click is not one (#2272).
    [[nodiscard]] std::optional<std::int64_t> binding_question() const override {
        return sure_ ? std::optional{asked_} : std::nullopt;
    }
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;

    [[nodiscard]] const std::vector<BuildList>& lists() const noexcept { return lists_; }
    [[nodiscard]] std::optional<std::size_t> selected() const noexcept { return selected_; }

private:
    [[nodiscard]] std::size_t rows() const noexcept { return lists_.size() + (place_.waiting.empty() ? 0 : 1); }
    [[nodiscard]] bool forget_row(std::size_t row) const noexcept { return row == lists_.size(); }
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    void select(std::optional<std::size_t> row);
    void store();
    void next_start(std::size_t list);
    Transition press(std::size_t button);
    Transition edit(std::optional<std::size_t> list);
    Transition key(const InputEvent& event);
    [[nodiscard]] std::string help_text() const;

    BuildListsArt art_;
    std::vector<BuildList> lists_;
    Place place_;
    Hooks hooks_;
    ListScroller scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> selected_{};
    std::optional<std::size_t> hover_{};
    bool sure_ = false;                     // DELETE was pressed once: the next press deletes
    std::optional<std::size_t> clicked_{};  // the row of the last click on a name: a double click is two on one row
    std::int64_t asked_ = 0;                // each request is a question of its own
};

// The editor of one list: all items left, the list's order right.
class BuildListEditScreen final : public Screen {
public:
    using Done = std::function<void(BuildList)>;
    BuildListEditScreen(BuildListsArt art, BuildList list, std::vector<std::int16_t> queue, Done done);

    [[nodiscard]] std::string_view name() const noexcept override { return "build-list-edit"; }
    [[nodiscard]] bool takes_text() const noexcept override { return true; }
    [[nodiscard]] bool takes_umlauts() const noexcept override { return true; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        all_scroller_.let_go();
        item_scroller_.let_go();
        buttons_.let_go();
        edit_.end_drag();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;

    void other_opens() override { edit_.end_drag(); }
    Transition tick() override {
        space_rests_ -= space_rests_ > 0 ? 1 : 0;
        return Transition::stay();
    }
    [[nodiscard]] const BuildList& list() const noexcept { return list_; }
    [[nodiscard]] const std::vector<std::int16_t>& all() const noexcept { return all_; }

private:
    void items_changed();
    void toggle(std::int16_t code);
    void click_item(std::size_t index);
    void step(const InputEvent& event);
    Transition press(std::size_t button);
    Transition type(const InputEvent& event);
    std::optional<Transition> button_key(const InputEvent& event);  // nothing: the key means what it does everywhere

    BuildListsArt art_;
    BuildList list_;
    std::vector<std::int16_t> queue_;
    std::vector<std::int16_t> all_{};  // trade goods, housing, the buildings by name
    Done done_;
    ListScroller all_scroller_;
    ListScroller item_scroller_;
    ButtonRow buttons_;
    std::optional<std::size_t> picked_{};  // an item picked up: the next click says where it goes
    enum class Part : std::uint8_t { name, all, items, buttons };
    static constexpr int kParts = 4;
    TextEdit edit_{};            // of the name
    Part part_ = Part::name;     // what the arrows and Space work on, chosen with Tab
    std::size_t all_focus_ = 0;  // the marked row of each side while the keyboard is there
    std::size_t item_focus_ = 0;
    std::size_t button_focus_ = 0;  // the lit button; Tab begins on the first one that can be pressed
    std::int32_t space_rests_ = 0;  // ticks until Space counts again: a button has sent the light to a list
};

// The choice of colonies a list is given to.
class BuildTargetsScreen final : public Screen {
public:
    struct Colony {
        std::uint16_t colony = 0;
        std::string name{};
        std::string note{};  // what it builds now
    };
    using Done = std::function<Transition(const std::vector<std::uint16_t>&)>;
    BuildTargetsScreen(BuildListsArt art, std::string list_name, std::vector<Colony> colonies, Done done);

    [[nodiscard]] std::string_view name() const noexcept override { return "build-targets"; }
    // The line Space changes.
    [[nodiscard]] std::optional<std::size_t> stepped_line() const override { return focus_; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    Transition handle(const InputEvent& event) override;
    void press_lost() override {
        scroller_.let_go();
        buttons_.let_go();
    }
    [[nodiscard]] ClickSound click_sound(render::Point at) const override;
    [[nodiscard]] KeyUse original_key_use(const InputEvent& key) const override {
        return key.key == Key::enter ? KeyUse::click : KeyUse::own;
    }
    [[nodiscard]] MarkFields mark_fields() const override;  // the line its keys stand on
    void draw(Surface& surface) override;

    [[nodiscard]] std::vector<std::uint16_t> chosen() const;

private:
    [[nodiscard]] std::optional<std::size_t> row_at(render::Point at) const noexcept;
    void choose(std::size_t row, bool on);
    Transition key(const InputEvent& event);
    void choose_all(bool on);
    Transition press(std::size_t button);

    BuildListsArt art_;
    std::string list_name_;
    std::vector<Colony> colonies_;
    std::vector<bool> on_;
    std::optional<std::size_t> focus_{};  // the row marked with the arrow keys: Space switches it
    Done done_;
    ListScroller scroller_;
    ButtonRow buttons_;
};

}  // namespace openmoo2::ui
