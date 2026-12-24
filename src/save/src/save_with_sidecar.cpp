// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loading a save of either format (an original one with its sidecar), and writing both kinds.
#include "openmoo2/save/save_with_sidecar.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>

#include "openmoo2/core/log.hpp"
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
    auto remake = parse_remake_save(bytes, path.string());
    if (!remake) {
        return Unexpected{remake_error(remake.error())};
    }
    // The tables of the original's size, larger star and planet tables (#163) or the records for 13 empires (#434).
    auto state = to_game_save(*remake, path.string());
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
            path.string(), remake->format_major, remake->format_minor));
    }
    out.remake = std::move(remake->meta);
    OPENMOO2_LOG_DEBUG("save", "'{}' loaded as a Remake save: {} bytes, {} warnings", log::path_str(path), bytes.size(),
                       out.warnings.size());
    return out;
}

}  // namespace

Expected<LoadedSave, SaveError> load_save_with_sidecar(const std::filesystem::path& path) {
    log::hide_folder(path.parent_path());
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        OPENMOO2_LOG_DEBUG("save", "'{}' cannot be opened", log::path_str(path));
        return Unexpected{SaveError{.code = SaveErrorCode::io,
                                    .file = path.string(),
                                    .offset = 0,
                                    .message = std::format("{}: cannot open the file", path.string())}};
    }
    const Bytes bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (is_remake_save(bytes)) {
        return load_remake(bytes, path);
    }
    auto parsed = parse_save(bytes, path.string());
    if (!parsed) {
        return Unexpected{parsed.error()};
    }
    LoadedSave out;
    out.save = std::move(*parsed);
    out.file_sha256 = save_digest(bytes);
    // The sidecar beside it: trusted only when it belongs to exactly these bytes.
    const std::filesystem::path sc_path = sidecar_path(path);
    auto sidecar = read_sidecar_file(sc_path);
    if (!sidecar) {
        out.warnings.push_back(std::format("ignoring the sidecar, loading as Classic: {}", sidecar.error().message));
        OPENMOO2_LOG_DEBUG("save", "'{}' loaded as Classic: the sidecar is unreadable ({})", log::path_str(path),
                           to_string(sidecar.error().code));
        return out;
    }
    out.match = match_sidecar(*sidecar, bytes);
    if (out.match == SidecarMatch::stale) {
        out.warnings.push_back(std::format(
            "{}: the sidecar does not belong to this save (the save changed after it was written); ignoring it, "
            "loading as Classic",
            sc_path.string()));
    } else if (out.match == SidecarMatch::ok) {
        if ((*sidecar)->from_newer) {
            out.warnings.push_back(std::format(
                "{}: written by a newer program (format version {}); unknown keys are kept, newer settings may be "
                "ignored",
                sc_path.string(), (*sidecar)->format_version));
        }
        out.sidecar = std::move(**sidecar);
        if (out.sidecar->mode == SidecarMode::modern) {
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
    const auto bytes = serialize_original_save(save, path.string());
    if (!bytes) {
        return bytes.error().message;
    }
    if (settings.mode == SidecarMode::modern) {
        settings.options = sim::saved_options(sim::rule_option_registry(), settings.options);
    }
    // Keys of a newer version can only stand in a file of that version (#936).
    settings.format_version =
        settings.unknown.empty() ? kSidecarFormatVersion : std::max(kSidecarFormatVersion, settings.format_version);
    settings.from_newer = false;
    settings.save_sha256 = save_digest(*bytes);
    // Settings that cannot be written are found before the save of before is replaced.
    if (const auto text = serialize_sidecar(settings, sidecar_path(path).string()); !text) {
        return text.error().message;
    }
    const auto stored = write_original_save_file(path, save);
    if (!stored) {
        return stored.error().message;
    }
    std::string sidecar_text;
    if (const auto err = write_sidecar_file(sidecar_path(path), settings, &sidecar_text)) {
        return err->message;
    }
    OPENMOO2_LOG_DEBUG("save", "'{}' written as an original save with its sidecar, {} bytes", log::path_str(path),
                       bytes->size());
    if (written != nullptr) {
        *written = {.save = *bytes, .sidecar = std::move(sidecar_text)};
    }
    return {};
}

std::string write_remake_game(const std::filesystem::path& path, const SaveFile& save, const Sidecar& settings,
                              std::string_view origin, std::string_view origin_sha256, SaveContent* written) {
    log::hide_folder(path.parent_path());
    std::optional<Sidecar> carried = settings;
    auto remake = from_original_save(save, carried, origin, origin_sha256, path.string());
    if (!remake) {
        return remake.error().message;
    }
    if (!settings.remake_version.empty()) {
        remake->meta.remake_version = settings.remake_version;
    }
    Bytes bytes;
    auto stored = write_remake_save_file(path, *remake, &bytes);
    if (!stored && stored.error().code == RemakeErrorCode::too_large && settings.kept) {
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

}  // namespace openmoo2::save
