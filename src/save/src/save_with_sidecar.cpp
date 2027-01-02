// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loading a save of either format (an original one with its sidecar), and writing both kinds.
#include "openmoo2/save/save_with_sidecar.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/long_path.hpp"
#include "openmoo2/core/read_file.hpp"
#include "openmoo2/core/safe_file.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/remembered_rules.hpp"

namespace openmoo2::save {
namespace {

SaveError remake_error(const RemakeError& e) {
    const bool newer = e.code == RemakeErrorCode::newer_format || e.code == RemakeErrorCode::newer_layout ||
                       e.code == RemakeErrorCode::unknown_section;
    return {.code = newer ? SaveErrorCode::newer_program : SaveErrorCode::remake_save,
            .file = e.file,
            .offset = e.offset,
            .message = e.message};
}

// A Remake save: its game and settings, with a warning when a newer program wrote it.
Expected<LoadedSave, SaveError> load_remake(const Bytes& bytes, const std::filesystem::path& path) {
    auto remake = parse_remake_save(bytes, path_to_text(path));
    if (!remake) {
        return Unexpected{remake_error(remake.error())};
    }
    // The tables of the original's size, larger star and planet tables (#163) or the records for 13 empires (#434).
    auto state = to_game_save(*remake, path_to_text(path));
    if (!state) {
        return Unexpected{remake_error(state.error())};
    }
    LoadedSave out;
    out.save = std::move(*state);
    out.format = SaveFormat::remake;
    out.file_sha256 = save_digest(bytes);
    out.sidecar = remake_settings_sidecar(*remake);
    out.match = SidecarMatch::ok;
    if (remake->from_newer) {
        out.warnings.push_back(std::format(
            "{}: written by a newer program (format {}.{}); unknown parts are kept, newer settings may be ignored",
            path_to_text(path), remake->format_major, remake->format_minor));
    }
    out.remake = std::move(remake->meta);
    OPENMOO2_LOG_DEBUG("save", "'{}' loaded as a Remake save: {} bytes, {} warnings", log::path_str(path), bytes.size(),
                       out.warnings.size());
    return out;
}

// While a save and its sidecar are replaced, the sidecar of before stands here. When there was none, a line says so.
std::filesystem::path sidecar_of_before(const std::filesystem::path& save_path) {
    std::filesystem::path out = sidecar_path(save_path);
    out += ".old";
    return out;
}
std::string no_sidecar_line(std::span<const std::uint8_t> save_bytes) {
    return std::format("openmoo2-no-sidecar {}\n", save_digest(save_bytes));
}

// The bytes of a save or of a sidecar.
Expected<std::string, ReadError> bytes_in(const std::filesystem::path& file) {
    return read_file_text(file, std::max(kMaxSidecarFile, kMaxOriginalFile));
}
// Whether the file is there and only cannot be read now: another program has it for itself. One that is no save at all
// (a folder, far too large) is not meant: it would keep its place for ever.
bool held(const Expected<std::string, ReadError>& read) {
    return !read && read.error().why == ReadError::Why::unreadable;
}

// What the file `.old` says about a save with these bytes: nothing, or that the save was the last whole one (#992),
// with its sidecar or without one.
struct KeptSidecar {
    bool belongs = false;
    std::optional<Sidecar> sidecar{};
};
KeptSidecar kept_sidecar(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
    const std::filesystem::path before = sidecar_of_before(path);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(before, ec)) {
        return {};
    }
    if (const auto text = bytes_in(before); text && *text == no_sidecar_line(bytes)) {
        return {.belongs = true};
    }
    auto read = read_sidecar_file(before);
    if (!read || match_sidecar(*read, bytes) != SidecarMatch::ok) {
        return {};
    }
    return {.belongs = true, .sidecar = std::move(*read)};
}

// Whether a damaged sidecar may have named rules the player chose: a line of one is left in it, or the line that
// follows them in every sidecar (serialize_sidecar) is not, so nobody can know.
bool may_name_rules(std::string_view text) {
    const auto has_line = [text](std::string_view key) { return text.find(std::format("\n{} ", key)) != text.npos; };
    return has_line("option") || has_line("overlay") || has_line("rule") || !has_line("rules-hash");
}

// Leaves at `before`, the `.old` of a place, what belongs to the save at `from`: a copy of its sidecar, whatever it
// holds, or the line that there is none (nothing for a file that is no save). True when it is on the disk.
bool keep_sidecar_of(const std::filesystem::path& from, const std::filesystem::path& sidecar,
                     const std::filesystem::path& before) {
    std::error_code ec;
    std::filesystem::remove(before, ec);
    if (!sidecar.empty()) {
        return std::filesystem::copy_file(sidecar, before, ec) && flush_to_disk(before);
    }
    const auto save = bytes_in(from);
    return !held(save) && !replace_file(before, bytes_of(save ? no_sidecar_line(bytes_of(*save)) : std::string{}));
}

// Before a save is written or moved to `path`: another one whose name differs only in the letter case keeps the
// companion that this one would take, now under exactly its own name (#2244). False = it cannot, so nothing may be
// written.
bool leave_to_twin(const std::filesystem::path& path) {
    const std::filesystem::path twin = twin_with_sidecar(path);
    if (twin.empty()) {
        return true;
    }
    const SettledSidecar settled = settle_sidecar(twin);
    if (!settled.in_place || settled.file.empty()) {
        return settled.in_place;
    }
    std::error_code ec;
    std::filesystem::rename(settled.file, own_sidecar_path(twin), ec);
    OPENMOO2_LOG_INFO("save", "'{}' {} its companion file under its own name", log::path_str(twin),
                      ec ? "cannot get" : "has");
    return !ec;
}

// Whether the folder of `file` lists it, though its own path may be too long to open (#2094).
bool listed_but_too_long(const std::filesystem::path& file) {
    if (!path_too_long(file, kShortFilePath)) {
        return false;
    }
    std::error_code ec;
    for (std::filesystem::directory_iterator it(file.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().filename() == file.filename()) {
            return true;
        }
    }
    return false;
}

}  // namespace

// The sidecar goes first, because the one of before can stand beside it for that moment, while the save has only one
// place. For a save without one the line that says so stands there, and the old sidecar goes last.
std::string replace_save_files(const std::filesystem::path& path, std::span<const std::uint8_t> bytes,
                               const std::string* sidecar) {
    const std::size_t sidecar_size = sidecar != nullptr ? sidecar->size() : 0;
    const auto error = [](const std::filesystem::path& file, FileProblem problem, std::size_t size) {
        return std::format("{}: {}", path_to_generic_text(file), file_problem_text(problem, size));
    };
    // A saving that did not end comes first: its `.old` may be the only right sidecar and is needed below.
    if (!leave_to_twin(path) || !settle_sidecar(path).in_place) {
        return error(sidecar_path(path), FileProblem::replace, sidecar_size);
    }
    // Looked for once: which file it is can change with what is written below (#2244).
    const std::filesystem::path companion = sidecar_path(path);
    const std::filesystem::path before = sidecar_of_before(path);
    std::error_code ec;
    const bool had_sidecar = std::filesystem::exists(companion, ec);
    // Everything lies on the disk before anything is replaced.
    if (const auto problem = write_beside(path, bytes)) {
        return error(path, *problem, bytes.size());
    }
    std::optional<FileProblem> problem;
    if (sidecar == nullptr) {
        problem = had_sidecar ? replace_file(before, bytes_of(no_sidecar_line(bytes))) : std::nullopt;
    } else if (problem = write_beside(companion, bytes_of(*sidecar)); !problem) {
        if (keep_sidecar_of(path, had_sidecar ? companion : std::filesystem::path{}, before)) {
            problem = take_place(companion);
        } else {
            problem = FileProblem::write;
            drop_beside(companion);
        }
    }
    if (problem) {
        drop_beside(path);
        std::filesystem::remove(before, ec);  // the sidecar itself has not been touched
        return error(companion, *problem, sidecar_size);
    }
    if (const auto refused = take_place(path)) {
        // The save of before stays, so its sidecar takes its place again, in one step. When that fails, or the program
        // ends here, it stands at `before`, and the next look at the save finds it (settle_sidecar, the load).
        if (sidecar == nullptr) {
            std::filesystem::remove(before, ec);  // its sidecar was not touched
        } else if (had_sidecar) {
            std::filesystem::rename(before, companion, ec);
        } else if (std::filesystem::remove(companion, ec); !ec) {
            std::filesystem::remove(before, ec);
        }
        OPENMOO2_LOG_DEBUG("save", "'{}' and its sidecar stay as they were", log::path_str(path));
        return error(path, *refused, bytes.size());
    }
    if (sidecar == nullptr && had_sidecar) {
        std::filesystem::remove(companion, ec);
        if (ec) {
            return {};  // held: the line at `before` tells that it does not belong here (settle_sidecar)
        }
    }
    std::filesystem::remove(before, ec);
    return {};
}

SettledSidecar settle_sidecar(const std::filesystem::path& path) {
    const std::filesystem::path companion = sidecar_path(path);
    const std::filesystem::path before = sidecar_of_before(path);
    std::error_code ec;
    const auto as_it_is = [&] { return std::filesystem::exists(companion, ec) ? companion : std::filesystem::path{}; };
    if (!std::filesystem::exists(before, ec)) {
        return {.file = as_it_is()};
    }
    // A save, or `.old`, that is there but cannot be read (another program has it for itself): nobody knows whether
    // they belong together, so `.old` must stay.
    const auto text = bytes_in(path);
    if (!text) {
        return {.file = as_it_is(), .in_place = !held(text)};
    }
    const std::span<const std::uint8_t> bytes = bytes_of(*text);
    if (const auto now = read_sidecar_file(companion); now && match_sidecar(*now, bytes) == SidecarMatch::ok) {
        std::filesystem::remove(before, ec);  // the saving had ended but for this
        return {.file = companion};
    }
    if (held(bytes_in(before))) {
        return {.file = as_it_is(), .in_place = false};
    }
    const KeptSidecar kept = kept_sidecar(path, bytes);
    if (!kept.belongs) {
        return {.file = as_it_is()};
    }
    if (kept.sidecar) {
        std::filesystem::rename(before, companion, ec);
        if (ec) {
            OPENMOO2_LOG_WARN("save", "'{}' cannot take the place of the sidecar: {}", log::path_str(before),
                              ec.message());
            return {.file = before, .in_place = false};
        }
    } else {
        std::filesystem::remove(companion, ec);
        if (ec) {
            OPENMOO2_LOG_WARN("save", "'{}' belongs to no save and cannot be removed: {}", log::path_str(companion),
                              ec.message());
            return {.in_place = false};
        }
        std::filesystem::remove(before, ec);
    }
    OPENMOO2_LOG_INFO("save", "'{}': a saving had not ended; the game of before is whole again", log::path_str(path));
    return {.file = as_it_is()};
}

// Whether the folder has another save whose name differs from this one in the letter case alone (#2237).
static bool has_twin(const std::filesystem::path& save) {
    const auto small = [](const std::filesystem::path& p) {
        std::string out = path_to_text(p.filename());
        std::ranges::transform(out, out.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return out;
    };
    std::error_code ec;
    for (std::filesystem::directory_iterator it(save.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().filename() != save.filename() && small(it->path()) == small(save)) {
            return true;
        }
    }
    return false;
}

std::vector<std::filesystem::path> files_beside(const std::filesystem::path& save) {
    const std::filesystem::path companion = sidecar_path(save);
    if (companion.filename() != own_sidecar_path(save).filename() && has_twin(save)) {
        // Written in other letters, it may be the twin's: then only its content says whose it is.
        const auto text = bytes_in(save);
        const auto read = read_sidecar_file(companion);
        if (!text || !read || match_sidecar(*read, bytes_of(*text)) != SidecarMatch::ok) {
            return {};
        }
    }
    std::vector<std::filesystem::path> out{companion, sidecar_of_before(save)};
    std::erase_if(out, [](const std::filesystem::path& file) {
        std::error_code ec;
        return !std::filesystem::is_regular_file(file, ec);
    });
    return out;
}

std::string move_save_with_sidecar(const std::filesystem::path& from, const std::filesystem::path& to) {
    std::error_code ec;
    if (!leave_to_twin(to)) {
        return "the companion file of a save with the same name in other letters cannot be renamed";
    }
    if (!settle_sidecar(to).in_place) {  // the save there may have to stay, and `.old` is all it has
        return "the companion file of the save there cannot be put back";
    }
    const SettledSidecar own = settle_sidecar(from);
    if (!own.in_place) {
        return "its companion file cannot be put back";
    }
    // Looked for once, before anything moves (#2244).
    const std::filesystem::path to_companion = sidecar_path(to), to_before = sidecar_of_before(to);
    const std::filesystem::path from_companion = sidecar_path(from), from_before = sidecar_of_before(from);
    const bool both = !own.file.empty() || std::filesystem::exists(to_companion, ec);
    if (both) {
        // As in replace_save_files: at every moment one of the two places has a whole game.
        if (!keep_sidecar_of(from, own.file, to_before)) {
            std::filesystem::remove(to_before, ec);
            return "its companion file cannot be copied";
        }
    }
    std::filesystem::rename(from, to, ec);
    if (ec) {
        std::string reason = ec.message();
        if (both) {
            std::filesystem::remove(to_before, ec);
        }
        return reason;
    }
    if (both) {
        // Whatever it is: one that does not fit the save has to say so at the new place, too.
        if (own.file.empty()) {
            // While the one of the save that stood there is left, the line that this save has none stays, too.
            if (std::filesystem::remove(to_companion, ec); !ec) {
                std::filesystem::remove(to_before, ec);
            }
        } else {
            std::filesystem::rename(to_before, to_companion, ec);
        }
        if (!std::filesystem::equivalent(from_companion, to_companion, ec)) {  // the same name in other letters
            std::filesystem::remove(from_companion, ec);
        }
        std::filesystem::remove(from_before, ec);
    }
    return {};
}

Expected<Bytes, SaveError> read_save_bytes(const std::filesystem::path& path) {
    // Without a first byte nobody knows which kind it is (another program may hold the file): with the larger limit the
    // reader names the true reason.
    const auto first = first_file_bytes(path, kRemakeMagic.size());
    const bool remake = first.empty() || is_remake_save(first);
    auto bytes = read_file_bytes(path, remake ? kRemakeMaxFileSize : kMaxOriginalFile);
    if (!bytes) {
        OPENMOO2_LOG_DEBUG("save", "'{}' is not read: {}", log::path_str(path), bytes.error().text());
        const bool held = bytes.error().why == ReadError::Why::unreadable;
        return Unexpected{SaveError{.code = held ? SaveErrorCode::held : SaveErrorCode::io,
                                    .file = path_to_text(path),
                                    .offset = 0,
                                    .message = std::format("{}: {}", path_to_text(path), bytes.error().text())}};
    }
    return std::move(*bytes);
}

Expected<LoadedSave, SaveError> load_save_with_sidecar(const std::filesystem::path& path,
                                                       std::optional<SaveContent>* read) {
    log::hide_folder(path.parent_path());
    auto file = read_save_bytes(path);
    if (!file) {
        return Unexpected{file.error()};
    }
    const Bytes& bytes = *file;
    const std::filesystem::path sc_path = sidecar_path(path);
    const auto companion = read_sidecar_text(sc_path);
    if (read != nullptr && companion) {
        *read = SaveContent{.save = bytes, .sidecar = *companion};
    }
    if (is_remake_save(bytes)) {
        return load_remake(bytes, path);
    }
    // Without its sidecar this would be another game, and the next save would make that last (#1111).
    const auto refuse_held = [](const std::filesystem::path& what) {
        const std::string name = path_to_text(what);
        OPENMOO2_LOG_DEBUG("save", "'{}' is there and cannot be read: the save is not loaded", log::path_str(what));
        return SaveError{.code = SaveErrorCode::held,
                         .file = name,
                         .offset = 0,
                         .message = std::format("{}: {}", name, ReadError{}.text())};
    };
    if (!companion && companion.error().code == SidecarErrorCode::held) {
        return Unexpected{refuse_held(sc_path)};
    }
    // A companion that is there and whose path is too long would be taken for none (#2094).
    for (const std::filesystem::path& beside : {sc_path, sidecar_of_before(path)}) {
        if (listed_but_too_long(beside)) {
            const std::string name = path_to_text(beside);
            OPENMOO2_LOG_DEBUG("save", "'{}' has a path too long to open: the save is not loaded",
                               log::path_str(beside));
            return Unexpected{SaveError{.code = SaveErrorCode::path_too_long,
                                        .file = name,
                                        .offset = 0,
                                        .message = std::format("{}: its path is too long to be opened", name)}};
        }
    }
    auto parsed = parse_save(bytes, path_to_text(path));
    if (!parsed) {
        return Unexpected{parsed.error()};
    }
    LoadedSave out;
    out.save = std::move(*parsed);
    out.file_sha256 = save_digest(bytes);
    // The sidecar beside it: trusted only when it belongs to exactly these bytes.
    auto sidecar = parse_sidecar_text(companion, sc_path);
    if (!sidecar || match_sidecar(*sidecar, bytes) != SidecarMatch::ok) {
        if (held(bytes_in(sidecar_of_before(path)))) {  // it may be the right one
            return Unexpected{refuse_held(sidecar_of_before(path))};
        }
        if (KeptSidecar kept = kept_sidecar(path, bytes); kept.belongs) {
            OPENMOO2_LOG_INFO("save", "'{}': the last saving did not end; the game of before is whole",
                              log::path_str(path));
            sidecar = std::move(kept.sidecar);
        }
    }
    if (!sidecar) {
        out.settings_lost = !companion || !*companion || may_name_rules(**companion);
        out.mod_numbers_lost = companion && *companion && (**companion).find("\nrule ") != std::string::npos;
        out.warnings.push_back(std::format("ignoring the sidecar, loading as Classic: {}", sidecar.error().message));
        OPENMOO2_LOG_DEBUG("save", "'{}' loaded as Classic: the sidecar is unreadable ({})", log::path_str(path),
                           to_string(sidecar.error().code));
        return out;
    }
    out.match = match_sidecar(*sidecar, bytes);
    if (out.match == SidecarMatch::stale) {
        out.settings_lost = !(*sidecar)->options.empty();
        out.mod_numbers_lost = !(*sidecar)->rule_changes.empty();
        out.warnings.push_back(std::format(
            "{}: the sidecar does not belong to this save (the save changed after it was written); ignoring it, "
            "loading as Classic",
            path_to_text(sc_path)));
    } else if (out.match == SidecarMatch::ok) {
        if ((*sidecar)->from_newer) {
            out.warnings.push_back(std::format(
                "{}: written by a newer program (format version {}); unknown keys are kept, newer settings may be "
                "ignored",
                path_to_text(sc_path), (*sidecar)->format_version));
        }
        out.sidecar = std::move(**sidecar);
        if (out.sidecar->mode == SidecarMode::modern) {
            out.exported = true;
            out.sidecar->newer_options = sim::newer_options(sim::rule_option_registry(), out.sidecar->options);
            out.sidecar->options = sim::read_saved_options(sim::rule_option_registry(), out.sidecar->options);
        }
    }
    OPENMOO2_LOG_DEBUG("save", "'{}' loaded as an original save: {} bytes, {}, {} warnings", log::path_str(path),
                       bytes.size(),
                       out.match == SidecarMatch::none    ? "no sidecar"
                       : out.match == SidecarMatch::stale ? "a stale sidecar ignored"
                                                          : "with its sidecar",
                       out.warnings.size());
    return out;
}

std::string write_save_with_sidecar(const std::filesystem::path& path, const SaveFile& save, Sidecar settings,
                                    SaveContent* written) {
    log::hide_folder(path.parent_path());
    const auto bytes = serialize_original_save(save, path_to_text(path));
    if (!bytes) {
        return bytes.error().message;
    }
    if (settings.mode == SidecarMode::modern) {
        settings.options = sim::saved_options(sim::rule_option_registry(), settings.options, settings.newer_options);
    }
    // Keys of a newer version can only stand in a file of that version (#936).
    settings.format_version =
        settings.unknown.empty() ? kSidecarFormatVersion : std::max(kSidecarFormatVersion, settings.format_version);
    settings.from_newer = false;
    settings.save_sha256 = save_digest(*bytes);
    auto sidecar_text = serialize_sidecar(settings, path_to_text(sidecar_path(path)));
    if (!sidecar_text) {
        return sidecar_text.error().message;
    }
    if (std::string error = replace_save_files(path, *bytes, &*sidecar_text); !error.empty()) {
        return error;
    }
    OPENMOO2_LOG_DEBUG("save", "'{}' written as an original save with its sidecar, {} bytes", log::path_str(path),
                       bytes->size());
    if (written != nullptr) {
        *written = {.save = *bytes, .sidecar = std::move(*sidecar_text)};
    }
    return {};
}

std::string write_remake_game(const std::filesystem::path& path, const SaveFile& save, Sidecar settings,
                              std::string_view origin, std::string_view origin_sha256, SaveContent* written) {
    log::hide_folder(path.parent_path());
    std::vector<std::uint8_t> replay = std::move(settings.replay);  // many megabytes in a long game: never copied here
    settings.replay.clear();
    const std::optional<Sidecar> carried = std::move(settings);
    auto remake = from_original_save(save, carried, origin, origin_sha256, path_to_text(path));
    if (!remake) {
        return remake.error().message;
    }
    remake->replay = std::move(replay);
    if (!carried->remake_version.empty()) {
        remake->meta.remake_version = carried->remake_version;
    }
    Bytes bytes;
    auto stored = write_remake_save_file(path, *remake, &bytes);
    if (!stored && stored.error().code == RemakeErrorCode::too_large && carried->kept) {
        // What a newer program left in the file takes the room the game needs: the game comes first.
        OPENMOO2_LOG_WARN("save", "'{}': the parts of a newer program do not fit any more and are left out: {}",
                          log::path_str(path), stored.error().message);
        remake->meta.unknown.clear();
        remake->game_unknown.clear();
        remake->rand_unknown.clear();
        remake->unknown_sections.clear();
        stored = write_remake_save_file(path, *remake, &bytes);
    }
    if (!stored) {
        return stored.error().message;
    }
    if (written != nullptr) {
        *written = {.save = std::move(bytes), .sidecar = std::nullopt};
    }
    OPENMOO2_LOG_DEBUG("save", "'{}' written as a Remake game, origin {}", log::path_str(path), log::untrusted(origin));
    return {};
}

Expected<LoadedSave, SaveError> load_save_patiently(const std::filesystem::path& path,
                                                    std::optional<SaveContent>* read) {
    const auto until = std::chrono::steady_clock::now() + kPatience;
    while (true) {
        auto loaded = load_save_with_sidecar(path, read);
        if (loaded || loaded.error().code != SaveErrorCode::held || !wait_for_next_try(until)) {
            return loaded;
        }
    }
}

namespace {

// Whether invader ships that left the map may still count as sent out in this game.
bool counts_from_before(const LoadedSave& loaded) {
    constexpr std::uint32_t kCountedHomeSince = 9;  // sim::kTurnCalculation of the repair (#1766)
    return (loaded.remake || loaded.exported) && loaded.mode() == SidecarMode::modern &&
           loaded.sidecar->turn_calculation < kCountedHomeSince;
}

}  // namespace

// See the header.
std::optional<std::uint32_t> recount_owed(const LoadedSave& loaded) {
    return counts_from_before(loaded) && !loaded.sidecar->turn.empty() ? std::optional{loaded.sidecar->turn_calculation}
                                                                       : std::nullopt;
}

// See the header.
int recount_invaders_home(LoadedSave& loaded) {
    // The builder, not the owner: a captured ship stays counted as sent out, as in the original.
    constexpr int kShipHull = 0x10, kShipBuilder = 0x5D, kShipMode = 0x64, kFree = 5;
    if (!counts_from_before(loaded) || recount_owed(loaded)) {
        return 0;
    }
    auto state = to_turn_state(loaded.save);
    if (!state) {
        return 0;  // the load refuses such a file anyway
    }
    const sim::EmpireLayout& layout = sim::layout_of(state->players);
    int back = 0;
    for (std::size_t size = 0; size < state->invaders.deployed.size(); ++size) {
        int out = 0;
        for (int i = 0; i < state->num_ships; ++i) {
            if (layout.is(sim::SpecialOwner::invaders, state->ships.i8(i, kShipBuilder)) &&
                static_cast<std::size_t>(state->ships.u8(i, kShipHull)) == size &&
                state->ships.u8(i, kShipMode) != kFree) {
                ++out;
            }
        }
        auto& deployed = state->invaders.deployed[size];
        if (deployed > out) {
            back += deployed - out;
            deployed = static_cast<std::int16_t>(out);
        }
    }
    if (back != 0) {
        if (const auto error = apply_turn_state(loaded.save, *state)) {
            OPENMOO2_LOG_WARN("save", "the invaders' counts could not be put right");
            return 0;
        }
    }
    return back;
}

// See the header.
int recount_invaders_for_export(const RemakeSave& game, SaveFile& exported) {
    if (game.meta.origin == kOriginOriginal131) {
        const auto bytes = serialize_original_save(exported, "export");
        if (game.meta.rules_hash.empty() || (bytes && save_digest(*bytes) == game.meta.origin_sha256)) {
            return 0;  // nobody has played it here: it goes back as it came
        }
    }
    LoadedSave counted;
    counted.save = std::move(exported);
    counted.remake = game.meta;
    counted.sidecar = remake_settings_sidecar(game);
    const int back = recount_invaders_home(counted);
    exported = std::move(counted.save);
    return back;
}

}  // namespace openmoo2::save
