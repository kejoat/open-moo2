// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// One campaign while the guide of the editor is open (docs/design/campaign-editor-steps.md sections 3.4 and 4, #1638):
// the document, the plan it holds, the galaxy that belongs to it, and saving by itself. The pages
// (ui/editor_screen.hpp) ask and tell only this; whoever makes galaxies is given by the program.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/galaxy_facts.hpp"
#include "openmoo2/editor/plan.hpp"
#include "openmoo2/editor/storage.hpp"

namespace openmoo2::editor {

// Where the campaigns made here lie, and their older states, in the player's folder of campaigns.
[[nodiscard]] std::filesystem::path work_folder(const std::filesystem::path& campaigns);
[[nodiscard]] std::filesystem::path copies_folder(const std::filesystem::path& campaigns);

class Work {
public:
    // Makes the galaxy of a plan as the game will; the error is a sentence for the author.
    using Look = std::function<Expected<GalaxyFacts, std::string>(const Plan&)>;
    enum class Lamp : std::uint8_t {
        untouched,  // new, and nothing was done yet: nothing lies on the disk
        saved,
        saving,     // changed; written in a moment
        not_saved,  // why() says the reason; it is tried again
        outside,    // another program has changed the files: take_outside() or keep_mine()
    };
    enum class Text : std::uint8_t { title, begin, end, place };

    // A new campaign that can be played at once; `campaigns` = the player's folder, `seed` where the search for a fair
    // galaxy begins. Nothing is written before the first change.
    [[nodiscard]] static Expected<std::unique_ptr<Work>, std::string> begin(std::string_view language,
                                                                            std::filesystem::path campaigns,
                                                                            std::uint32_t seed, Look look);
    // One that lies in work_folder(). The error: not to be opened, or more than the guide can show.
    [[nodiscard]] static Expected<std::unique_ptr<Work>, Words> open(const std::filesystem::path& folder,
                                                                     std::filesystem::path campaigns, Look look);

    [[nodiscard]] const Plan& plan() const noexcept { return plan_; }
    [[nodiscard]] const GalaxyFacts& galaxy() const noexcept { return facts_; }
    [[nodiscard]] const Document& document() const noexcept { return document_; }
    // What is wrong, the worst first: from the guide, else from the game's own reader.
    [[nodiscard]] const Advice& advice() const noexcept { return advice_; }

    // ---- changing ----
    // The document becomes what `to` says, as one step; numbers and texts nobody has touched follow. The result says
    // why nothing was changed, empty = done.
    std::string change(std::string step, Plan to);
    // One field of a goal gets the value it has in `value`. The same field again and again is one step, until another
    // change or finish_typing().
    std::string set_field(std::string step, const Task& value, FieldKind field);
    // What stands in a field of text while it is typed; `place` for Text::place.
    std::string type(Text text, std::string step, const std::string& words, std::string_view place = {});
    // The field is left. An empty text of a box gets the program's own again.
    void finish_typing();
    // Another galaxy, and the one before it (as long as the editor is open).
    std::string another_galaxy(std::string step, std::uint32_t seed);
    [[nodiscard]] bool has_galaxy_before() const noexcept { return !seeds_.empty(); }
    std::string galaxy_before(std::string step);

    [[nodiscard]] std::string undo_name() const { return document_.undo_name(); }
    [[nodiscard]] std::string redo_name() const { return document_.redo_name(); }
    bool undo();
    bool redo();

    // ---- saving ----
    [[nodiscard]] Lamp lamp() const noexcept { return lamp_; }
    [[nodiscard]] const Words& why() const noexcept { return why_; }
    // So many milliseconds have passed: writes what has changed a second ago.
    void tick(int milliseconds);
    // At once, before the campaign is played or left; false = it could not be written, or is changed outside.
    bool save_now();
    // The program ends, or nobody will come back to this campaign: written now, or, when another program has changed
    // the files, kept among the copies. False = neither could be done, and why() says the reason.
    bool rescue();
    // The window got the focus: whether somebody else has worked on the files.
    void look_outside();
    std::string take_outside();
    std::string keep_mine();
    // The folder of the campaign; empty = nothing was written yet.
    [[nodiscard]] std::filesystem::path folder() const {
        return storage_ ? storage_->folder() : std::filesystem::path{};
    }

private:
    Work(Document document, std::filesystem::path campaigns, Look look)
        : document_(std::move(document)), campaigns_(std::move(campaigns)), look_(std::move(look)) {}
    // Reads the plan again after the document has changed; false = the guide cannot show it any more.
    bool renew();
    [[nodiscard]] Expected<GalaxyFacts, std::string> galaxy_of(const Plan& plan);
    void changed();
    [[nodiscard]] std::optional<Words> make_folder();
    void judge();

    Document document_;
    std::filesystem::path campaigns_;
    Look look_;
    std::optional<Storage> storage_{};
    Plan plan_{};
    GalaxyFacts facts_{};
    Advice advice_{};
    std::vector<std::uint32_t> seeds_{};                       // of the galaxies that were left
    std::vector<std::pair<std::string, GalaxyFacts>> made_{};  // the last few, for undo and redo
    Lamp lamp_ = Lamp::untouched;
    Words why_{};
    bool rescued_ = false;                            // this state lies among the copies
    int waited_ = 0;                                  // milliseconds since the last change
    std::pair<std::string, FieldKind> same_field_{};  // the goal and the field the last step has set
};

}  // namespace openmoo2::editor
