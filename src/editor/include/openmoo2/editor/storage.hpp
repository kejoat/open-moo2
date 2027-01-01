// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The folder of the campaign that is edited (docs/design/campaign-editor-steps.md section 3.4, #1498, #2840). A saving
// writes the whole campaign into one file first, the state, and then the single files of the folder. So one whole
// version lies on the disk at every moment, and the one question left is whether the folder is what the state says.
// A version that this program does not know is never written over without a copy and the author's word.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/editor/copies.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

// Where the campaigns made here lie, and their states and other versions, in the player's folder of campaigns.
[[nodiscard]] std::filesystem::path work_folder(const std::filesystem::path& campaigns);
[[nodiscard]] std::filesystem::path copies_folder(const std::filesystem::path& campaigns);

struct SaveResult {
    enum class State : std::uint8_t {
        saved,    // the folder holds the document; `files` = those that were written or taken away
        kept,     // the document lies whole in the state, but not all of it in the folder; `why` says the reason
        changed,  // another version lies there: nothing was written (question, take_outside, keep_mine)
        failed,   // nothing was written, `why` says the reason
    };
    State state = State::saved;
    std::vector<std::string> files{};
    Words why{};
};

// Two versions of a campaign, of which the author chooses one.
struct Choice {
    std::string mine_time{};    // Moment::text(); empty = not saved yet
    std::string theirs_time{};  // empty = nobody can tell
    Difference difference{};
    bool gone = false;      // the files of the campaign are not there any more
    bool half = false;      // some of them are new and some old: a saving was cut off, and then one was changed
    bool can_take = false;  // the other version is a campaign the editor can open
    std::optional<std::string> third_time{};  // there is a third one, saved then: it is a copy whatever is chosen
    std::filesystem::path copies{};           // the folder where the one lies afterwards that was not chosen
};

class Storage {
public:
    struct Opened;
    // Opens the campaign of a folder. `copies` = the folder for its state and its other versions, outside of the
    // campaign; without one the files are only replaced one by one (the tool, which changes the layout only).
    [[nodiscard]] static Expected<Opened, std::vector<campaign::Problem>> open(
        const std::filesystem::path& folder, const std::optional<std::filesystem::path>& copies);
    // For a new campaign, of which nothing lies on the disk yet.
    [[nodiscard]] static Storage for_new(std::filesystem::path folder, std::filesystem::path copies) {
        return Storage{std::move(folder), Copies{std::move(copies)}};
    }

    // The files in which the folder differed from the document when it was last looked at; none = all is saved.
    [[nodiscard]] std::vector<std::string> unsaved(const Document& document) const;
    // Writes what differs. Whatever is not exactly what this program wrote or read last goes to the copies first.
    [[nodiscard]] SaveResult save(const Document& document, const Moment& when);

    // Whether a version lies there that this program does not know. False when it cannot be read just now.
    [[nodiscard]] bool changed_outside(const Document& document);
    // What the author has to know for his choice; nothing = there is no other version any more. The error: it cannot be
    // read just now, so nothing is asked and nothing is chosen.
    [[nodiscard]] Expected<std::optional<Choice>, Words> question(const Document& document);
    // The two answers. They count for what question() has found last and for nothing else: refused when something else
    // lies there now.
    // TAKE IT: the document becomes the other version, as one step to undo; what it was goes to the copies.
    [[nodiscard]] ChangeResult take_outside(Document& document, const Moment& when);
    // KEEP MINE: the next save() may write over the other version.
    [[nodiscard]] ChangeResult keep_mine(const Document& document);
    // The question is open and the work goes on, is tried out or left: the document becomes the state, so it is asked
    // again the next time. A state of somebody else stays, and the document goes to the copies. What the author is told
    // of it; the error: it is kept nowhere. The folder is left as it is. Called once more before the answer, the new
    // one takes the place of the one that was kept last: there is one of the own version, not many (#2888).
    [[nodiscard]] Expected<Words, Words> keep_version(const Document& document, const Moment& when);

    // What the author has to know of what was found on the disk or kept there, once; empty = nothing.
    [[nodiscard]] Words take_note() { return std::exchange(told_, {}); }

    [[nodiscard]] Copies* copies() noexcept { return copies_ ? &*copies_ : nullptr; }
    [[nodiscard]] const std::filesystem::path& folder() const noexcept { return folder_; }

private:
    Storage(std::filesystem::path folder, std::optional<Copies> copies)
        : folder_(std::move(folder)), copies_(std::move(copies)) {}

    // A version is known by the check sums of its files.
    struct Version {
        const campaign::PackageFiles* files = nullptr;
        const Hashes* sums = nullptr;
    };
    // State and folder as they lie there.
    struct Disk {
        campaign::PackageFiles folder{};
        Hashes folder_sums{}, state_sums{};
        std::optional<KeptVersion> state{};
        // The state is not done, and each file of the folder is what it was before or what it is to be: a saving that
        // was cut off, and the folder is no version of its own. `half`: the same, but for a file that is neither.
        bool going_on = false, half = false;
    };
    // `aside`: what is damaged or was noted by an older program gets another name, and the author is told.
    [[nodiscard]] Expected<Disk, Words> look(bool aside = true);
    void tell(const Words& more);  // behind what he is told already
    // The versions there that are neither these files nor known, the folder first.
    [[nodiscard]] std::vector<Version> foreign(const Disk& disk, const Hashes& mine) const;
    [[nodiscard]] Words keep_before(const Disk& disk, const Hashes& after, const Moment& when);
    [[nodiscard]] Words write_state(const campaign::PackageFiles& files, const Disk& disk, bool done,
                                    const Moment& when);
    [[nodiscard]] Words replace(const std::string& name, const std::string* now, const std::string* after) const;
    [[nodiscard]] std::string shown(const std::filesystem::path& copy) const;
    void set_note_aside(const Disk& disk);
    // Tells whether somebody has written the state since, without reading it.
    using StateMark = std::pair<std::filesystem::file_time_type, std::uintmax_t>;
    [[nodiscard]] StateMark state_mark() const;

    std::filesystem::path folder_;
    std::optional<Copies> copies_;
    Hashes known_{};                 // the version this program has read or saved last
    Hashes left_{};                  // the folder as this program has left it: half of a version when a file was held
    Hashes seen_{};                  // the folder as it was at the last look
    std::vector<Hashes> asked_{};    // the versions question() has shown
    std::vector<Hashes> allowed_{};  // those the author has answered about: they may be written over, after a copy
    Hashes beside_{};                // the state that keep_version() has written since the question came
    std::filesystem::path beside_copy_{};  // or the copy it has made instead
    Hashes beside_copy_sums_{};            // and what is in it
    StateMark state_mark_{};               // of the state at the last look
    bool state_lost_ = false;              // it was damaged and set aside: a new one is due at once
    std::string copied_day_{};             // the day of work that has its copy
    Words told_{};
};

struct Storage::Opened {
    Storage storage;
    Document document;
    SaveResult::State state = SaveResult::State::saved;  // `kept`: a saving was cut off and is to go on; `changed`
};

// Why a campaign with so many stations is not opened; empty = it is.
[[nodiscard]] Words too_many_stations(const Document& document);

// The one way to the files of a campaign for whoever plays, lists, checks or packs it: those of the state while a
// saving of the editor goes on or was cut off, so never half of one, else those of the folder. Any path of a campaign
// may be asked for.
[[nodiscard]] Expected<campaign::PackageFiles, Words> read_work(const std::filesystem::path& path);
// The folders of campaigns that have no campaign.json, but a state of which nobody has deleted the folder: for the
// list.
[[nodiscard]] std::vector<std::filesystem::path> cut_off_campaigns(const std::filesystem::path& campaigns);

}  // namespace openmoo2::editor
