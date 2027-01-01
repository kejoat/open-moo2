// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The document of the campaign editor (docs/design/campaign-editor-steps.md section 3.2, #1498): the very trees of
// campaign.json and the files of texts, in the order their author wrote them, with everything this program does not
// know. Commands change them, each can be undone, and what comes out is always a campaign the game can open again.
// No window, no files here (storage.hpp), and no rules of its own: the game's reader is the only judge of a campaign.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/json.hpp"

namespace openmoo2::editor {

// Where a value stands: the file, then names of members and numbers of items ("campaign.json", "nodes", 0, "title").
using Step = std::variant<std::string, std::size_t>;
using Path = std::vector<Step>;
// "campaign.json: nodes[0].title", for messages.
[[nodiscard]] std::string path_text(const Path& path);

inline constexpr std::size_t kAtEnd = static_cast<std::size_t>(-1);

// One change of a tree. A file is a member of the outermost level, so a language is put in and taken out like a value.
struct Command {
    enum class Kind : std::uint8_t {
        set,     // the value at `at` becomes `value`; a member that is not there is added at the end of its object
        insert,  // `value` comes before the item `at` of a list (its size = at the end), or becomes the new member `at`
                 // of an object at the place `to`
        erase,   // `at` is taken out
        move,    // `at` goes to the place `to` of its list or object, counted without it
    };
    Kind kind = Kind::set;
    Path at{};
    JsonValue value{};
    std::size_t to = kAtEnd;
};
[[nodiscard]] Command set_value(Path at, JsonValue value);
[[nodiscard]] Command insert_value(Path at, JsonValue value, std::size_t to = kAtEnd);
[[nodiscard]] Command erase_value(Path at);
[[nodiscard]] Command move_value(Path at, std::size_t to);

// Values for the commands.
[[nodiscard]] JsonValue text_value(std::string_view text);
[[nodiscard]] JsonValue number_value(std::int64_t number);
[[nodiscard]] JsonValue truth_value(bool truth);

// A mistake or a warning of the game's reader with the value it is about.
struct Finding {
    campaign::Problem problem{};  // its line: in the file as file_text() gives it
    Path at{};                    // empty = the whole campaign, or a file that is not there
};

// How often the game's reader has judged a campaign on this thread, for tests: it is the dear part of every letter.
[[nodiscard]] std::size_t times_judged() noexcept;

// Why a campaign is not opened, as the one problem that is told.
[[nodiscard]] campaign::Problem cannot_open(std::string en, std::string de);

// A sentence for the author in both languages. It cannot be made of one text: with a list of members instead of the
// constructor `Unexpected<Words>{text}` would compile and leave the German one empty.
struct Words {
    std::string en{}, de{};
    Words() = default;
    Words(std::string english, std::string german) : en(std::move(english)), de(std::move(german)) {}
    // Of a refusal: there is none.
    [[nodiscard]] bool empty() const noexcept { return en.empty(); }
};

// The error: why nothing was changed. The language of the program is not that of the campaign, so whoever refuses
// something says it in both (#2500).
using ChangeResult = Expected<std::monostate, Words>;

class Document {
public:
    // The files as campaign::read_folder gives them. Refused, with the reason: a file that is no JSON, one that is no
    // campaign, and a campaign of another major format. Mistakes inside are no reason, they are for the editor.
    [[nodiscard]] static Expected<Document, std::vector<campaign::Problem>> open(const campaign::PackageFiles& files);

    // ---- looking ----
    // The value at a path, nullptr when there is none. Valid until the next change.
    [[nodiscard]] const JsonValue* find(const Path& path) const noexcept;
    [[nodiscard]] std::vector<std::string> file_names() const;
    // The bytes a file has when it is saved now: those of its author as long as it says the same, else in the layout
    // of write_json(). Empty = no such file.
    [[nodiscard]] std::string file_text(std::string_view name) const;
    [[nodiscard]] campaign::PackageFiles files() const;
    // What the game says about files(), in its order; at most campaign::kMaxProblems mistakes, as many warnings, and as
    // many texts that are not translated and stations nobody comes to. `untold` gets how many mistakes and other
    // warnings there are beyond that.
    [[nodiscard]] std::vector<Finding> check(std::size_t* untold = nullptr) const;
    // The same without the places, everything there is.
    [[nodiscard]] std::vector<campaign::Problem> problems() const;
    // The same files without a step to undo: a change is tried on it before it is made here.
    [[nodiscard]] Document without_steps() const;

    // ---- changing ----
    // All of the commands or none, as one step to undo; each is looked at after those before it. `name` is what the
    // step says ("goal Hold 3 systems deleted"). Refused, with the reason: a place that is not there, and whatever
    // would make a file that cannot be read again (a name twice, too deep, too large, no UTF-8).
    [[nodiscard]] ChangeResult change(std::string name, std::vector<Command> commands);
    // The same, but it belongs to the step before: both are taken back together.
    [[nodiscard]] bool join(std::vector<Command> commands);
    // Takes the last step back as if it had never been: Redo leads to where it led before.
    void drop_last();
    // Typing in one field: changes of the same value are one step until finish_typing() or any other change.
    // `before` belongs to the step of the first letter (a text that gets a name of its own).
    [[nodiscard]] ChangeResult type(std::string name, Path at, JsonValue value, std::vector<Command> before = {});
    void finish_typing() noexcept { typing_.reset(); }
    // Other files in place of all of these (an older copy, a change from outside), as one step to undo.
    [[nodiscard]] ChangeResult take(std::string name, const campaign::PackageFiles& files);
    // Every file is written in the layout of write_json() from now on, also where nothing was changed.
    void tidy() noexcept;

    // ---- undo and redo ----
    // The names of the steps, empty = there is none.
    [[nodiscard]] std::string undo_name() const { return done_.empty() ? std::string{} : done_.back().name; }
    [[nodiscard]] std::string redo_name() const { return undone_.empty() ? std::string{} : undone_.back().name; }
    [[nodiscard]] std::size_t steps() const noexcept { return done_.size(); }
    bool undo();
    bool redo();

private:
    struct FileText {
        std::string name{};
        std::string text{};
    };
    struct OfAuthor {
        FileText as_written{};
        std::string tidy{};  // the same in our layout: as long as this is so, the author's bytes stay
    };
    // How the files were written before us.
    struct Handwriting {
        std::vector<OfAuthor> of_author{};
        std::set<std::string, std::less<>> windows_ends{};  // the files whose lines end as on Windows; they go on so
        std::vector<std::string> passed_over{};             // campaign::PackageFiles::passed_over, for the checks
    };
    // What leads back, in the order of the changes.
    struct Done {
        std::string name{};
        std::vector<Command> back{};
        std::optional<Handwriting> hand{};  // of a take(): that of the other side
    };
    Document() = default;
    // Carries one command out; the command that takes it back, or why it cannot be.
    [[nodiscard]] Expected<Command, Words> apply(Command command);
    // `whole`: the files of somebody else come in the place of all, with their mistakes.
    [[nodiscard]] ChangeResult apply_all(std::vector<Command> commands, std::vector<Command>& back, bool whole = false);
    void take_back(std::vector<Command>& back);
    bool step(std::vector<Done>& from, std::vector<Done>& to);
    [[nodiscard]] JsonValue* place(const Path& path, std::size_t steps) noexcept;
    // Notes a step that was carried out.
    void remember(Done step);
    // Writes these files anew; the reason when one could not be read again.
    [[nodiscard]] Words renew(const std::set<std::string>& names);
    // A tree in our layout, with the line ends its file has.
    [[nodiscard]] std::string written(std::string_view name, const JsonValue& tree) const;
    [[nodiscard]] const FileText* text_of(const std::vector<FileText>& list, std::string_view name) const noexcept;

    JsonValue root_{};              // an object with the files as members
    std::vector<FileText> tidy_{};  // each file in our layout, kept up to date
    Handwriting hand_{};
    std::vector<Done> done_{}, undone_{};
    // What the last step has made forgotten, for drop_last(): the steps for Redo, and the oldest one.
    struct Forgotten {
        std::vector<Done> undone{};
        std::optional<Done> oldest{};
    };
    std::optional<Forgotten> forgotten_{};  // none = the last step was not made just now
    std::optional<Path> typing_{};          // the value the last step typed into
};

inline constexpr std::size_t kMaxSteps = 1000;  // to undo; the oldest are forgotten

}  // namespace openmoo2::editor
