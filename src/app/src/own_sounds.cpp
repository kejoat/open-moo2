// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds the files in place of the game's sounds (own_sounds.hpp).
#include "openmoo2/app/own_sounds.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/package/archive.hpp"

namespace openmoo2::app {
namespace {

namespace fs = std::filesystem;
using formats::SoundFault;

constexpr std::size_t kMostEntries = 1000;  // of a folder that are looked at
constexpr std::size_t kMostTold = 1000, kLongestReason = 300;
// Kinds of sound that other programs know, so the player hears why nothing happens. Everything else in the folder, a
// text or a picture, is his own business.
constexpr std::array<std::string_view, 9> kOtherKinds{".ogg", ".oga", ".opus", ".flac", ".mp3",
                                                      ".m4a", ".aac", ".wma",  ".aif"};

std::optional<RefusedSound>& refused_sound() {
    static std::optional<RefusedSound> first;
    return first;
}

// A line in the small log, each only once a run.
void tell(bool fault, const std::string& line) {
    static std::set<std::string> told;
    if (told.size() >= kMostTold || !told.insert(line).second) {
        return;
    }
    if (fault) {
        OPENMOO2_LOG_WARN("data", "{}", line);
    } else {
        OPENMOO2_LOG_INFO("data", "{}", line);
    }
}

// `file` for the player, `name` inside of it for the log. One that only cannot be read now is not told to him.
void refuse(const fs::path& file, const std::string& name, SoundFault fault, const std::string& why) {
    static bool told_player = false;
    tell(true, std::format("own sound not used: {}{}{}: {}", log::path_str(file), name.empty() ? "" : " ",
                           log::untrusted(name), log::untrusted(why, kLongestReason)));
    if (fault != SoundFault::unreadable && !std::exchange(told_player, true)) {
        refused_sound() = RefusedSound{.file = file, .fault = fault};
    }
}

std::string small(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return text;
}

// Says which state of a file it is: size and time.
std::string mark_of(const fs::path& file, const std::string& inside) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    const auto time = fs::last_write_time(file, ec).time_since_epoch().count();
    return std::format("{}|{}|{}|{}", path_to_text(file), inside, size, time);
}

using Opened = std::shared_ptr<const audio::OwnSound>;

// Opens a file of a mod or of the player; everything about it is checked again, for it may have changed.
Opened open_sound(const package::PackedPlace& place, const std::string& name, bool music) {
    try {
        auto bytes = package::open_packed(place);
        if (!bytes) {
            refuse(place.file, name, SoundFault::unreadable, bytes.error().text.en);
            return nullptr;
        }
        auto sound = audio::OwnSound::open(std::move(*bytes), music);
        if (!sound) {
            refuse(place.file, name, sound.error().fault, sound.error().en);
            return nullptr;
        }
        return std::move(*sound);
    } catch (const std::exception& e) {  // no memory for it
        refuse(place.file, name, SoundFault::unreadable, e.what());
        return nullptr;
    }
}

void add(audio::OwnSounds& out, const formats::SoundPlace& what, package::PackedPlace where, std::string name) {
    auto& all = what.music ? out.music : out.effects;
    std::string mark = mark_of(where.file, name);
    all[what.number] = {.mark = std::move(mark),
                        .open = [where = std::move(where), name = std::move(name), music = what.music] {
                            return open_sound(where, name, music);
                        }};
}

void sounds_of_mods(const Options& options, const Session& session, audio::OwnSounds& out) {
    const auto on = [](const std::string& wish) {
        const auto read = ModWish::read(wish);
        return read && read->on;
    };
    if (options.no_mods || (options.mods.empty() && std::ranges::none_of(session.mods, on))) {
        return;
    }
    const ModShelf shelf = look_at_mods(options, session);
    for (const std::size_t i : shelf.order) {
        for (const mods::ModSound& s : shelf.files[i].read.mod->sounds) {
            add(out, *s.place, s.where, s.file);
        }
    }
}

// The player's folder: names in small and large letters, for his system may not tell them apart.
void sounds_of_folder(const fs::path& folder, bool music, audio::OwnSounds& out) {
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) {
        return;
    }
    std::vector<fs::path> files;
    std::size_t entries = 0;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end && ++entries <= kMostEntries; it.increment(ec)) {
        std::error_code one;
        if (listed_name(it->path()) && it->is_regular_file(one)) {
            files.push_back(it->path());
        }
    }
    if (ec) {
        tell(true, std::format("own sounds: {} cannot be read: {}", log::path_str(folder), ec.message()));
    }
    std::ranges::sort(files);
    std::size_t used = 0;
    for (const fs::path& file : files) {
        const std::string ending = small(path_to_text(file.extension()));
        if (std::ranges::find(kOtherKinds, ending) != kOtherKinds.end()) {
            refuse(file, {}, SoundFault::other_kind, "only WAV files can be played");
            continue;
        }
        if (ending != ".wav") {
            continue;
        }
        const auto* const place = formats::sound_place(music, small(path_to_text(file.stem())));
        if (place == nullptr) {
            refuse(file, {}, SoundFault::unknown_name, "the game has no sound of this name");
            continue;
        }
        const std::uintmax_t size = fs::file_size(file, ec);
        const package::PackedPlace where{.file = file, .size = ec ? 0 : std::uint64_t{size}};
        if (open_sound(where, {}, music)) {
            add(out, *place, where, {});
            ++used;
        }
    }
    if (used > 0) {
        tell(false,
             std::format("own sounds: {} files in {} take the place of the game's", used, log::path_str(folder)));
    }
}

}  // namespace

fs::path own_sounds_folder(const fs::path& save_dir, bool music) {
    if (save_dir.empty()) {
        return {};
    }
    std::error_code ec;
    fs::path saves = fs::absolute(save_dir, ec).lexically_normal();
    if (!saves.has_filename()) {  // written with a slash at its end
        saves = saves.parent_path();
    }
    return saves.parent_path() / (music ? "music" : "sounds");
}

std::shared_ptr<const audio::OwnSounds> find_own_sounds(const Options& options, const Session& session) {
    if (!session.program_is_remake() || !session.comforts.own_sounds) {
        return nullptr;
    }
    auto out = std::make_shared<audio::OwnSounds>();
    try {
        sounds_of_mods(options, session, *out);
        for (const bool music : {true, false}) {
            sounds_of_folder(own_sounds_folder(session.save_dir, music), music, *out);
        }
    } catch (const std::exception& e) {  // a name that cannot be written, or no memory
        tell(true, std::format("own sounds not used: {}", log::untrusted(e.what(), kLongestReason)));
        return nullptr;
    }
    OPENMOO2_LOG_DEBUG("app", "own sounds: {} pieces of music, {} effects", out->music.size(), out->effects.size());
    return out->music.empty() && out->effects.empty() ? nullptr : out;
}

std::optional<RefusedSound> take_refused_sound() {
    return std::exchange(refused_sound(), std::nullopt);
}

}  // namespace openmoo2::app
