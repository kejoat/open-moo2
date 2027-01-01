// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Save and sidecar together (#124, docs/design/save-sidecar.md): writing a save also writes its sidecar, loading reads
// it and decides whether it can be trusted. Nothing here ever fails a load because of the sidecar. A Remake save
// (remake_save.hpp, #157) loads through the same entry: the format is recognised by its content, not its name.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/sidecar.hpp"

namespace openmoo2::save {

// Original save or Modern save.
enum class SaveFormat : std::uint8_t { original, remake };

struct LoadedSave {
    // The game state. A Remake save is converted to the 1.31 layout the simulation works on today (#163 lifts that).
    SaveFile save{};
    SaveFormat format = SaveFormat::original;
    // A Remake save's metadata (origin, mods, ...); empty for an original save.
    std::optional<RemakeMeta> remake{};
    std::string file_sha256{};  // SHA-256 of the file as read (the origin of an import)
    // The sidecar that belongs to this save and is trusted; empty = Classic (no sidecar, a stale or a broken one). For
    // a Remake save: its settings in sidecar form (mode modern, rule set, options, journal; save_sha256 empty).
    std::optional<Sidecar> sidecar{};
    SidecarMatch match = SidecarMatch::none;
    // An original save that is the export of a Remake game: its own sidecar says so (mode modern as it stands on the
    // disk, not as set by somebody who takes the game over afterwards).
    bool exported = false;
    // A sidecar with chosen rules stood beside the save and could not be used: it belongs to other bytes (`match` is
    // stale), or it is damaged and nothing in it proves that no rule was chosen. The player is told, for the game goes
    // on by the original's rules.
    bool settings_lost = false;
    // The same for numbers that mods had changed: they are gone, and nobody can choose them again for this game.
    bool mod_numbers_lost = false;
    // One sentence each for a sidecar that was ignored (stale, unreadable) or comes from a newer program version.
    std::vector<std::string> warnings{};

    [[nodiscard]] SidecarMode mode() const noexcept { return sidecar ? sidecar->mode : SidecarMode::classic; }
};

// A game of the Remake written before invader ships that leave a star counted as home (#1766, turn number 9) gets
// them back: no size counts more ships as sent out than are on the map. Once, at the load; a game of this version is
// left as it is, and so is a save of the original. Ships count by their builder, so a captured one stays counted as
// sent out, as in the original. Also such a game that was exported to the original's format: its sidecar names no turn
// number, so it is counted at every load. That gives back only an invader ship that was captured and then scrapped or
// lost. Returns by how many the counts fell.
int recount_invaders_home(LoadedSave& loaded);
// The same for the export of a Remake game to the original's format (`exported`, as to_original_save gives it), for the
// original cannot put the counts right. A game that was taken over from the original and not saved by the program since
// is left byte for byte. Returns by how many the counts fell.
int recount_invaders_for_export(const RemakeSave& game, SaveFile& exported);
// Such a game that was saved in the middle of a turn is left alone, too: that turn must run as it was saved, or its
// battles would be lost (#439). Then the number it was saved with: the next saves keep it, and the first load without a
// waiting turn does the recount. Empty = nothing is owed.
[[nodiscard]] std::optional<std::uint32_t> recount_owed(const LoadedSave& loaded);

// What a writer put on disk: the bytes of the save and, when it has one, the text of its sidecar.
struct SaveContent {
    Bytes save{};
    std::optional<std::string> sidecar{};
};

// The bytes of a save of either format. Its first bytes say which it is, and with that how large it may be, before the
// whole is read (#1061).
[[nodiscard]] Expected<Bytes, SaveError> read_save_bytes(const std::filesystem::path& path);

// Reads the save (errors as read_save_file) and the sidecar next to it. A sidecar that is missing gives Classic
// silently; a stale, broken or newer one gives a warning (Classic for the first two), never an error. A Remake save is
// read and converted instead (error code remake_save with the Remake reader's message when it is damaged, from a newer
// major version or larger than the simulation holds; a newer minor version is a warning). `read` (when given) gets
// both files as they were read, nothing when the sidecar could not be.
[[nodiscard]] Expected<LoadedSave, SaveError> load_save_with_sidecar(const std::filesystem::path& path,
                                                                     std::optional<SaveContent>* read = nullptr);
// The same for a load the player asked for: while another program holds the save or its sidecar (SaveErrorCode::held)
// it tries again for at most one second. A virus scanner or a synchronised folder lets go in that time.
[[nodiscard]] Expected<LoadedSave, SaveError> load_save_patiently(const std::filesystem::path& path,
                                                                  std::optional<SaveContent>* read = nullptr);

// Writes `path` as write_original_save_file does and `<path>.openmoo2` from `settings` (its save_sha256 is set from
// the bytes written, from_newer is ignored; format_version counts only when `unknown` holds keys of a newer version,
// which go back into the file). Both files are new afterwards or, with an error, both are those of before (#992). When
// the program ends between the two steps, the old save stands beside the new sidecar and `<path>.openmoo2.old`; the
// load then takes that one. Returns the error text, empty on success; then `written` (when given) holds the content of
// both files as it was written, not read back.
[[nodiscard]] std::string write_save_with_sidecar(const std::filesystem::path& path, const SaveFile& save,
                                                  Sidecar settings, SaveContent* written = nullptr);

// The same for bytes that are there already: a copy of a save and of its companion text (null = it has none) takes the
// place of the two files at `path`, which are whole again after any failure. Returns the error text.
[[nodiscard]] std::string replace_save_files(const std::filesystem::path& path, std::span<const std::uint8_t> bytes,
                                             const std::string* sidecar);

// When the program ended in the middle of such a saving, the sidecar that belongs to the save on the disk stands at
// `<path>.openmoo2.old`. This puts it back in its place. Called before anybody replaces, copies or moves the two files;
// the load asks the same without changing a file.
struct SettledSidecar {
    std::filesystem::path file{};  // the sidecar that belongs to the save, empty = it has none
    bool in_place = true;          // false: `.old` may be the only right one still, so nobody may write there
};
SettledSidecar settle_sidecar(const std::filesystem::path& path);

// The files that stand beside a save and belong to it: its sidecar, and the one of before when a saving has not ended.
// Only those that are there.
[[nodiscard]] std::vector<std::filesystem::path> files_beside(const std::filesystem::path& save);

// Moves a save with its sidecar over another one, whose sidecar goes with it. Whenever the program ends, one whole game
// is there. Returns why the save had to stay where it is, empty on success.
[[nodiscard]] std::string move_save_with_sidecar(const std::filesystem::path& from, const std::filesystem::path& to);

// Writes a Remake game (docs/design/remake-save.md): the state of `save`, the settings of `settings` (program version,
// rule set, overlays, options, rules hash, journal; mode and save_sha256 are not used) and the origin (`origin`,
// `origin_sha256`: kOriginNewGame and empty for a game started in the remake). What a newer program left in the file
// (`settings.kept`) goes back into it, unless the game would not fit any more. Through a temporary file. Returns the
// error text, empty on success, with `written` as above.
[[nodiscard]] std::string write_remake_game(const std::filesystem::path& path, const SaveFile& save, Sidecar settings,
                                            std::string_view origin, std::string_view origin_sha256,
                                            SaveContent* written = nullptr);

}  // namespace openmoo2::save
