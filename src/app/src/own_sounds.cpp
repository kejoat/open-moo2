// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Finds the files in place of the game's sounds (own_sounds.hpp).
#include "openmoo2/app/own_sounds.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <format>
#include <map>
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
constexpr std::array<std::string_view, 8> kOtherKinds{".oga", ".opus", ".mp3", ".m4a", ".aac", ".wma", ".aif", ".aiff"};
// Unpacked pieces stay in memory up to so many bytes of their files, the one played longest ago goes first.
constexpr std::uint64_t kMostUnpacked = std::uint64_t{64} << 20;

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
    tell(true, std::format("own sound not used: {}{}{}: {}", log::path_str(file), name.empty() ? "" : " ",
                           log::untrusted(name), log::untrusted(why, kLongestReason)));
    if (fault != SoundFault::unreadable && !refused_sound()) {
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

// The sounds that were refused in this run, with the state of the file then (found_wrong).
struct Wrong {
    std::string mark{};
    formats::SoundProblem why{};
};
std::map<std::pair<std::string, std::string>, Wrong>& wrong_sounds() {
    static std::map<std::pair<std::string, std::string>, Wrong> all;
    return all;
}
void keep_wrong(const fs::path& file, const std::string& name, const formats::SoundProblem& why) {
    auto& all = wrong_sounds();
    const std::pair key{path_to_text(file), name};
    if (why.fault != SoundFault::unreadable && (all.size() < kMostTold || all.contains(key))) {
        all[key] = {.mark = mark_of(file, name), .why = why};
    }
}

using Opened = audio::OwnSounds::Opened;

// Opens a file of a mod or of the player; everything about it is checked again, for it may have changed. `settled`: it
// is not being written just now, so what is wrong with it is wrong. Else the player is told nothing, and it is looked
// at again later.
Opened open_sound(const package::PackedPlace& place, const std::string& name, bool music, bool settled,
                  Patience* patience = nullptr) {
    try {
        std::string state = mark_of(place.file, name);
        auto bytes = package::open_packed(place, patience);
        if (!bytes) {
            const bool held = bytes.error().held || !settled;
            const bool damaged = !held && !place.packed.empty();
            refuse(place.file, name, damaged ? SoundFault::cut_off : SoundFault::unreadable, bytes.error().text.en);
            return {.held = held};
        }
        auto sound = audio::OwnSound::open(std::move(*bytes), music);
        if (!sound) {
            const bool held = sound.error().fault == SoundFault::unreadable || !settled;
            refuse(place.file, name, held ? SoundFault::unreadable : sound.error().fault, sound.error().en);
            if (!held) {
                keep_wrong(place.file, name, sound.error());
            }
            return {.held = held};
        }
        return {.sound = std::move(*sound), .state = std::move(state)};
    } catch (const std::exception& e) {  // no memory for it
        refuse(place.file, name, SoundFault::unreadable, e.what());
        return {};
    }
}

// Pieces that had to be unpacked, so that it is done once and not each time they begin.
class UnpackedMusic {
public:
    [[nodiscard]] std::shared_ptr<const audio::OwnSound> find(const std::string& state) {
        if (const auto at = std::ranges::find(all_, state, &One::state); at != all_.end()) {
            std::rotate(at, at + 1, all_.end());
            return all_.back().sound;
        }
        return nullptr;
    }
    // Only one that is ready: before that it holds its file open, and Windows lets nobody replace or delete such a
    // file.
    void keep(const std::string& state, std::shared_ptr<const audio::OwnSound> sound, std::uint64_t bytes) {
        std::erase_if(all_, [&state](const One& o) { return o.state == state; });
        all_.push_back({.state = state, .sound = std::move(sound), .bytes = bytes});
        std::uint64_t sum = 0;
        for (const One& o : all_) {
            sum += o.bytes;
        }
        while (sum > kMostUnpacked && all_.size() > 1) {
            sum -= all_.front().bytes;
            all_.erase(all_.begin());
        }
    }

private:
    struct One {
        std::string state{};
        std::shared_ptr<const audio::OwnSound> sound{};
        std::uint64_t bytes = 0;
    };
    std::vector<One> all_{};  // the one played last at the end
};

void add(audio::OwnSounds& out, const formats::SoundPlace& what, formats::SoundKind kind,
         const package::PackedPlace& where, const std::string& name, const std::shared_ptr<UnpackedMusic>& unpacked) {
    auto& all = what.music ? out.music : out.effects;
    const std::string mark = mark_of(where.file, name);
    const bool packed = !where.packed.empty();
    audio::OwnSounds::Entry entry{.mark = mark, .packed = packed || kind != formats::SoundKind::wav};
    entry.open = [where, name, mark, unpacked, packed, music = what.music]() -> Opened {
        // Another file than the one of the look, for a mod or a sound was replaced meanwhile: not a word about faults.
        const bool same = mark_of(where.file, name) == mark;
        if (auto known = packed && same ? unpacked->find(mark) : nullptr) {
            return {.sound = std::move(known), .state = mark};
        }
        return open_sound(where, name, music, same);
    };
    entry.is_damaged = [where, name, mark](const formats::SoundProblem& why) {
        const bool same = mark_of(where.file, name) == mark;
        refuse(where.file, name, same ? why.fault : SoundFault::unreadable, why.en);
        if (same) {
            keep_wrong(where.file, name, why);
        }
    };
    if (packed && what.music) {
        entry.is_ready = [mark, unpacked, size = where.size](const std::shared_ptr<const audio::OwnSound>& sound) {
            unpacked->keep(mark, sound, size);
        };
    }
    all[what.number] = std::move(entry);
}

// One look: the list, the wait for held files, and whether there were some that did not come free.
struct Look {
    std::shared_ptr<audio::OwnSounds> out = std::make_shared<audio::OwnSounds>();
    std::shared_ptr<Patience> patience{};
    std::shared_ptr<UnpackedMusic> unpacked{};
    bool held = false;
};

void sounds_of_mods(const Options& options, const Session& session, Look& look) {
    const auto on = [](const std::string& wish) {
        const auto read = ModWish::read(wish);
        return read && read->on;
    };
    if (options.no_mods || (options.mods.empty() && std::ranges::none_of(session.mods, on))) {
        return;
    }
    const ModShelf shelf = look_at_mods(options, session, ModLook::on, look.patience);
    look.held = look.held || shelf.folder_held || std::ranges::any_of(shelf.files, [](const ModFile& f) {
                    return f.wanted && std::ranges::any_of(f.read.problems, &package::Problem::held);
                });
    for (const std::size_t i : shelf.order) {
        for (const mods::ModSound& s : shelf.files[i].read.mod->sounds) {
            add(*look.out, *s.place, s.shape.kind, s.where, s.file, look.unpacked);
        }
    }
}

// The player's folder: names in small and large letters, for his system may not tell them apart.
void sounds_of_folder(const fs::path& folder, bool music, Look& look) {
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
        look.held = true;
    }
    // Of two files with one name the first one with a good head counts: FLAC, OGG, WAV, however they are written.
    std::ranges::sort(files, {}, [](const fs::path& f) { return std::pair{small(path_to_text(f.filename())), f}; });
    std::size_t used = 0;
    std::set<const formats::SoundPlace*> taken;
    for (const fs::path& file : files) {
        const std::string ending = small(path_to_text(file.extension()));
        if (std::ranges::find(kOtherKinds, ending) != kOtherKinds.end()) {
            refuse(file, {}, SoundFault::other_kind, "only WAV, FLAC and OGG files can be played");
            continue;
        }
        if (std::ranges::find(formats::kSoundEndings, ending) == formats::kSoundEndings.end()) {
            continue;
        }
        const auto* const place = formats::sound_place(music, small(path_to_text(file.stem())));
        if (place == nullptr) {
            refuse(file, {}, SoundFault::unknown_name, "the game has no sound of this name");
            continue;
        }
        const package::PackedPlace where{.file = file, .alone = true};
        // An editor may still be writing it.
        constexpr std::chrono::seconds kStillWritten{10};
        std::error_code no_time;
        const auto age = fs::file_time_type::clock::now() - fs::last_write_time(file, no_time);
        const Opened opened =
            open_sound(where, {}, music, no_time || std::chrono::abs(age) > kStillWritten, look.patience.get());
        look.held = look.held || opened.held;
        if (!opened.sound) {
            continue;
        }
        if (!taken.insert(place).second) {  // battle-1.flac and battle-1.wav
            tell(false,
                 std::format("own sounds: {} is left out, another file of this name counts", log::path_str(file)));
            continue;
        }
        add(*look.out, *place, opened.sound->shape().kind, where, {}, look.unpacked);
        ++used;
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
    return saves.parent_path() / "own-sounds" / (music ? "music" : "sounds");
}

FoundSounds find_own_sounds(const Options& options, const Session& session, std::chrono::milliseconds patience) {
    if (!session.program_is_remake() || !session.comforts.own_sounds) {
        return {};
    }
    static const auto unpacked = std::make_shared<UnpackedMusic>();
    Look look{.patience = std::make_shared<Patience>(patience), .unpacked = unpacked};
    try {
        sounds_of_mods(options, session, look);
        for (const bool music : {true, false}) {
            sounds_of_folder(own_sounds_folder(session.save_dir, music), music, look);
        }
    } catch (const std::exception& e) {  // a name that cannot be written, or no memory
        tell(true, std::format("own sounds not used: {}", log::untrusted(e.what(), kLongestReason)));
        return {};
    }
    const audio::OwnSounds& all = *look.out;
    OPENMOO2_LOG_DEBUG("app", "own sounds: {} pieces of music, {} effects, held={}", all.music.size(),
                       all.effects.size(), look.held);
    return {.sounds = all.music.empty() && all.effects.empty() ? nullptr : look.out, .held = look.held};
}

std::optional<RefusedSound> take_refused_sound() {
    return std::exchange(refused_sound(), std::nullopt);
}

std::optional<formats::SoundProblem> found_wrong(const fs::path& file, const std::string& name) {
    const auto at = wrong_sounds().find({path_to_text(file), name});
    if (at == wrong_sounds().end() || at->second.mark != mark_of(file, name)) {
        return std::nullopt;
    }
    return at->second.why;
}

}  // namespace openmoo2::app
