// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/save_with_sidecar.hpp"

#include <format>
#include <fstream>
#include <iterator>

namespace openmoo2::save {
namespace {

SaveError remake_error(const RemakeError& e) {
    return {.code = SaveErrorCode::remake_save, .file = e.file, .offset = e.offset, .message = e.message};
}

Expected<LoadedSave, SaveError> load_remake(const Bytes& bytes, const std::filesystem::path& path) {
    auto remake = parse_remake_save(bytes, path.string());
    if (!remake) {
        return Unexpected{remake_error(remake.error())};
    }
    // The simulation holds the 1.31 tables today: a larger game is refused here with the table that does not fit.
    auto state = to_original_save(*remake, path.string());
    if (!state) {
        RemakeError e = state.error();
        e.message += " (this version of the program plays games of the original's size only)";
        return Unexpected{remake_error(e)};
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
    return out;
}

}  // namespace

Expected<LoadedSave, SaveError> load_save_with_sidecar(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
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
    const std::filesystem::path sc_path = sidecar_path(path);
    auto sidecar = read_sidecar_file(sc_path);
    if (!sidecar) {
        out.warnings.push_back(std::format("ignoring the sidecar, loading as Classic: {}", sidecar.error().message));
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
    }
    return out;
}

std::string write_save_with_sidecar(const std::filesystem::path& path, const SaveFile& save, Sidecar settings) {
    const auto bytes = serialize_original_save(save, path.string());
    if (!bytes) {
        return bytes.error().message;
    }
    const auto written = write_original_save_file(path, save);
    if (!written) {
        return written.error().message;
    }
    settings.format_version = kSidecarFormatVersion;
    settings.from_newer = false;
    settings.save_sha256 = save_digest(*bytes);
    if (const auto err = write_sidecar_file(sidecar_path(path), settings)) {
        return err->message;
    }
    return {};
}

std::string write_remake_game(const std::filesystem::path& path, const SaveFile& save, const Sidecar& settings,
                              std::string_view origin, std::string_view origin_sha256) {
    std::optional<Sidecar> carried = settings;
    auto remake = from_original_save(save, carried, origin, origin_sha256, path.string());
    if (!remake) {
        return remake.error().message;
    }
    if (!settings.remake_version.empty()) {
        remake->meta.remake_version = settings.remake_version;
    }
    const auto written = write_remake_save_file(path, *remake);
    if (!written) {
        return written.error().message;
    }
    return {};
}

}  // namespace openmoo2::save
