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
constexpr std::array<std::string_view, 10> kOtherKinds{".ogg", ".oga", ".opus", ".flac", ".mp3",
                                                       ".m4a", ".aac", ".wma",  ".aif",  ".aiff"};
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

using Opened = audio::OwnSounds::Opened;

// Opens a file of a mod or of the player; everything about it is checked again, for it may have changed.
Opened open_sound(const package::PackedPlace& place, const std::string& name, bool music,
                  Patience* patience = nullptr) {
    try {
        auto bytes = package::open_packed(place, patience);
        if (!bytes) {
            refuse(place.file, name, bytes.error().held ? SoundFault::unreadable : SoundFault::cut_off,
                   bytes.error().text.en);
            return {.held = bytes.error().held};
        }
        auto sound = audio::OwnSound::open(std::move(*bytes), music);
        if (!sound) {
            refuse(place.file, name, sound.error().fault, sound.error().en);
            return {.held = sound.error().fault == SoundFault::unreadable};
        }
        return {.sound = std::move(*sound)};
    } catch (const std::exception& e) {  // no memory for it
        refuse(place.file, name, SoundFault::unreadable, e.what());
        return {};
    }
}

// Pieces that had to be unpacked, so that it is done once and not each time they begin.
class UnpackedMusic {
public:
    [[nodiscard]] std::shared_ptr<const audio::OwnSound> find(const std::string& mark) {
        const auto at = std::ranges::find(all_, mark, &One::mark);
        if (at == all_.end() || at->sound->state() == audio::OwnSound::State::damaged) {
            return nullptr;
        }
        std::rotate(at, at + 1, all_.end());
        return all_.back().sound;
    }
    void keep(const std::string& mark, std::shared_ptr<const audio::OwnSound> sound, std::uint64_t bytes) {
        // One that was left before it was there holds its file open: nobody else could replace it.
        std::erase_if(all_, [&mark](const One& o) {
            return o.mark == mark || o.sound->state() != audio::OwnSound::State::ready;
        });
        all_.push_back({.mark = mark, .sound = std::move(sound), .bytes = bytes});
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
        std::string mark{};
        std::shared_ptr<const audio::OwnSound> sound{};
        std::uint64_t bytes = 0;
    };
    std::vector<One> all_{};  // the one played last at the end
};

void add(audio::OwnSounds& out, const formats::SoundPlace& what, const package::PackedPlace& where,
         const std::string& name, const std::shared_ptr<UnpackedMusic>& unpacked) {
    auto& all = what.music ? out.music : out.effects;
    const std::string mark = mark_of(where.file, name);
    const bool packed = !where.packed.empty();
    all[what.number] = {
        .mark = mark,
        .open = [where, name, mark, unpacked, keep = packed && what.music, music = what.music]() -> Opened {
            if (auto known = keep ? unpacked->find(mark) : nullptr) {
                return {.sound = std::move(known)};
            }
            Opened opened = open_sound(where, name, music);
            if (keep && opened.sound) {
                unpacked->keep(mark, opened.sound, where.size);
            }
            return opened;
        },
        .packed = packed,
        .is_damaged = [where,
                       name] { refuse(where.file, name, SoundFault::cut_off, "damaged: its check sum is wrong"); }};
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
    const ModShelf shelf = look_at_mods(options, session, true, look.patience);
    look.held = look.held || !shelf.not_all.en.empty() || std::ranges::any_of(shelf.files, [](const ModFile& f) {
                    return f.wanted && std::ranges::any_of(f.read.problems, &package::Problem::held);
                });
    for (const std::size_t i : shelf.order) {
        for (const mods::ModSound& s : shelf.files[i].read.mod->sounds) {
            add(*look.out, *s.place, s.where, s.file, look.unpacked);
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
        const Opened opened = open_sound(where, {}, music, look.patience.get());
        look.held = look.held || opened.held;
        if (opened.sound) {
            add(*look.out, *place, where, {}, look.unpacked);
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

}  // namespace openmoo2::app
