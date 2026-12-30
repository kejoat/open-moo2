// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The names of the game's music and sounds, and the look at the head of a stranger's file (own_sound.hpp).
#include "openmoo2/formats/own_sound.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "gfx_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "own_sound_internal.hpp"

namespace openmoo2::formats {
namespace {

constexpr SoundPlace music(std::string_view name, std::uint16_t track, std::string_view en, std::string_view de) {
    return {.name = name, .music = true, .number = track, .en = en, .de = de};
}
constexpr SoundPlace sound(std::string_view name, std::uint16_t entry, std::string_view en, std::string_view de) {
    return {.name = name, .music = false, .number = entry, .en = en, .de = de};
}

// What each one is: docs/re/game-audio.md. A name stays valid in later versions, for files of others use it.
constexpr std::array kPlaces{
    music("map-1", 1, "map, lists and menus, first piece", "Karte, Listen und Menüs, erstes Stück"),
    music("map-2", 2, "map, lists and menus, second piece", "Karte, Listen und Menüs, zweites Stück"),
    music("map-3", 3, "map, lists and menus, third piece", "Karte, Listen und Menüs, drittes Stück"),
    music("battle-1", 4, "a battle in space, first piece", "Raumschlacht, erstes Stück"),
    music("battle-2", 5, "a battle in space, second piece", "Raumschlacht, zweites Stück"),
    music("battle-3", 6, "a battle in space, third piece", "Raumschlacht, drittes Stück"),
    music("ship-design", 8, "the design of a ship", "Schiffsentwurf"),
    music("ground-battle", 10, "troops land on a colony", "Truppen landen auf einer Kolonie"),
    music("science", 117, "a new technology; plays once", "Neue Technologie; spielt einmal"),
    music("news", 118, "the news", "Nachrichten"),
    music("council", 119, "the council", "Der Rat"),
    music("invaders", 120, "the room of the invaders", "Der Raum der Invasoren"),
    music("audience-1", 101, "friendly words of race 1", "Freundliche Worte von Volk 1"),
    music("audience-2", 102, "friendly words of race 2", "Freundliche Worte von Volk 2"),
    music("audience-3", 103, "friendly words of race 3", "Freundliche Worte von Volk 3"),
    music("audience-4", 104, "friendly words of race 4", "Freundliche Worte von Volk 4"),
    music("audience-5", 105, "friendly words of race 5", "Freundliche Worte von Volk 5"),
    music("audience-6", 106, "friendly words of race 6", "Freundliche Worte von Volk 6"),
    music("audience-7", 107, "friendly words of race 7", "Freundliche Worte von Volk 7"),
    music("audience-8", 108, "friendly words of race 8", "Freundliche Worte von Volk 8"),
    music("audience-9", 109, "friendly words of race 9", "Freundliche Worte von Volk 9"),
    music("audience-10", 110, "friendly words of race 10", "Freundliche Worte von Volk 10"),
    music("audience-11", 111, "friendly words of race 11", "Freundliche Worte von Volk 11"),
    music("audience-12", 112, "friendly words of race 12", "Freundliche Worte von Volk 12"),
    music("audience-13", 113, "friendly words of race 13", "Freundliche Worte von Volk 13"),
    music("hostile-1", 114, "hostile words of any race, first piece", "Feindselige Worte, erstes Stück"),
    music("hostile-2", 115, "hostile words of any race, second piece", "Feindselige Worte, zweites Stück"),
    music("hostile-3", 116, "hostile words of any race, third piece", "Feindselige Worte, drittes Stück"),

    sound("click", 41, "a click on a line, a star, a switch", "Klick auf eine Zeile, einen Stern, einen Schalter"),
    sound("button", 40, "a click on a button with a picture", "Klick auf einen Knopf mit Bild"),
    sound("new-turn", 51, "a new turn is called", "Ein neuer Spielzug beginnt"),
    sound("volume", 33, "the sample when a volume was changed", "Hörprobe nach dem Ändern einer Lautstärke"),
    sound("menu-moves", 53, "main menu: the monitor moves in", "Hauptmenü: Der Monitor fährt herein"),
    sound("menu-stops", 54, "main menu: the monitor stops", "Hauptmenü: Der Monitor hält an"),
    sound("landing", 58, "a colony is founded: the landers come down", "Neue Kolonie: Die Landefähren sinken"),
    sound("touchdown", 57, "a colony is founded: a lander stands", "Neue Kolonie: Eine Landefähre setzt auf"),
    sound("boarding", 67, "a raid or a boarding", "Überfall oder Entern"),
    sound("engine", 31, "a ship starts its engine; also a walking tank",
          "Ein Schiff startet sein Triebwerk; auch ein Panzer, der geht"),
    sound("retreat", 52, "a ship leaves the battle", "Ein Schiff verlässt den Kampf"),
    sound("teleport", 55, "a ship jumps to another place", "Ein Schiff springt an einen anderen Ort"),
    sound("missile", 32, "missiles are launched", "Raketenstart"),
    sound("torpedo-1", 61, "a torpedo of the first kind", "Torpedo der ersten Art"),
    sound("torpedo-2", 60, "a torpedo of the second kind", "Torpedo der zweiten Art"),
    sound("torpedo-3", 59, "a torpedo of the third kind", "Torpedo der dritten Art"),
    sound("beam-1", 12, "beam weapon 1; also a rifle on the ground", "Strahlwaffe 1; auch ein Gewehr am Boden"),
    sound("beam-2", 15, "beam weapon 2", "Strahlwaffe 2"),
    sound("beam-3", 1, "beam weapon 3; also a rifle on the ground", "Strahlwaffe 3; auch ein Gewehr am Boden"),
    sound("beam-4", 23, "beam weapon 4", "Strahlwaffe 4"),
    sound("beam-5", 9, "beam weapon 5; also a rifle on the ground", "Strahlwaffe 5; auch ein Gewehr am Boden"),
    sound("beam-6", 14, "beam weapon 6", "Strahlwaffe 6"),
    sound("beam-7", 11, "beam weapon 7; also the beam that spins ships",
          "Strahlwaffe 7; auch der Strahl, der Schiffe dreht"),
    sound("beam-8", 22, "beam weapon 8", "Strahlwaffe 8"),
    sound("beam-9", 19, "beam weapon 9; also a rifle on the ground", "Strahlwaffe 9; auch ein Gewehr am Boden"),
    sound("beam-10", 2, "beam weapon 10", "Strahlwaffe 10"),
    sound("beam-11", 21, "beam weapon 11", "Strahlwaffe 11"),
    sound("beam-12", 13, "beam weapon 12; also a rifle on the ground", "Strahlwaffe 12; auch ein Gewehr am Boden"),
    sound("beam-other", 5, "three rare beam weapons", "Drei seltene Strahlwaffen"),
    sound("beam-stored", 18, "a beam out of a charged store", "Ein Strahl aus einem geladenen Speicher"),
    sound("shield-hit", 38, "a shield is hit", "Treffer auf einen Schild"),
    sound("shield-thrown-back", 42, "a beam that was thrown back hits a shield",
          "Ein zurückgeworfener Strahl trifft einen Schild"),
    sound("hull-hit", 29, "a beam gets through to the hull", "Ein Strahl dringt bis zum Rumpf durch"),
    sound("small-hit", 28, "a missile, a fighter or a soldier is hit", "Treffer auf Rakete, Jäger oder Soldat"),
    sound("explosion-small", 24, "a small ship breaks up, a bomb hits",
          "Ein kleines Schiff zerbricht, eine Bombe trifft"),
    sound("explosion-large", 30, "a large ship breaks up", "Ein großes Schiff zerbricht"),
    sound("explosion-long", 43, "sounds together with explosion-large", "Klingt zusammen mit explosion-large"),
    sound("blast", 8, "sounds together with blast-engine and blast-own",
          "Klingt zusammen mit blast-engine und blast-own"),
    sound("blast-engine", 47, "an engine blows up", "Ein Triebwerk explodiert"),
    sound("blast-own", 25, "a ship blows itself up", "Ein Schiff sprengt sich selbst"),
    sound("blast-area", 20, "a weapon that hits everything around", "Eine Waffe, die alles ringsum trifft"),
    sound("monster-1", 63, "a monster breaks up, first kind", "Ein Monster vergeht, erste Art"),
    sound("monster-2", 66, "a monster breaks up, second kind", "Ein Monster vergeht, zweite Art"),
    sound("monster-3", 65, "a monster breaks up, third kind", "Ein Monster vergeht, dritte Art"),
    sound("monster-4", 64, "a monster breaks up, fourth kind", "Ein Monster vergeht, vierte Art"),
    sound("monster-5", 62, "a monster breaks up, fifth kind", "Ein Monster vergeht, fünfte Art"),
    sound("missile-field", 4, "a field catches missiles", "Ein Feld fängt Raketen ab"),
    sound("cloak", 10, "a ship disappears or appears; also the field that holds ships",
          "Ein Schiff verschwindet oder erscheint; auch das Feld, das Schiffe festhält"),
    sound("spin", 3, "a ship is spun around", "Ein Schiff wird herumgewirbelt"),
    sound("web-flies", 27, "the web flies to a ship", "Das Netz fliegt zu einem Schiff"),
    sound("web-opens", 68, "the web opens around a ship", "Das Netz öffnet sich um ein Schiff"),
};

using detail::begins;
using detail::refuse_sound;
using detail::unread_sound;

}  // namespace

namespace detail {

Unexpected<SoundProblem> refuse_sound(const ByteSource& file, SoundFault fault, std::string en, std::string de) {
    OPENMOO2_LOG_DEBUG("formats", "{}: sound refused: {}", log::untrusted(file.name()), en);
    return Unexpected<SoundProblem>{{.fault = fault, .en = std::move(en), .de = std::move(de)}};
}
Unexpected<SoundProblem> unread_sound(const ByteSource& file, const DiscError& why) {
    if (why.code != DiscErrorCode::io) {  // an entry of an archive that cannot be unpacked
        return refuse_sound(file, SoundFault::cut_off, "the file is damaged", "die Datei ist beschädigt");
    }
    return refuse_sound(file, SoundFault::unreadable, "the file cannot be read now",
                        "die Datei lässt sich gerade nicht lesen");
}

bool begins(std::span<const std::uint8_t> bytes, std::string_view tag) {
    return bytes.size() >= tag.size() && std::ranges::equal(bytes.first(tag.size()), tag, [](std::uint8_t a, char b) {
               return a == static_cast<std::uint8_t>(b);
           });
}

Unexpected<SoundProblem> sound_too_late(const ByteSource& file, std::uint64_t at) {
    return refuse_sound(
        file, SoundFault::unsupported,
        std::format("{} bytes of other things stand before the sound, at most {} are allowed; save it without a "
                    "picture and notes",
                    at, kLatestSound),
        std::format("vor dem Ton stehen {} Bytes mit anderem, erlaubt sind höchstens {}; speichere ihn ohne Bild und "
                    "Notizen",
                    at, kLatestSound));
}

std::optional<Unexpected<SoundProblem>> wrong_length(const ByteSource& file, std::uint64_t frames, std::uint32_t rate,
                                                     bool music, bool whole) {
    const std::uint32_t most = longest_seconds(music);
    if (frames > std::uint64_t{most} * rate) {
        // Never the limit itself as the length: the file would seem to be within it (#2475).
        const std::uint64_t seconds = (frames + (rate / 2)) / rate;
        if (!whole || seconds <= most) {
            return refuse_sound(file, SoundFault::too_long,
                                std::format("the sound is longer than {} seconds, more is not allowed here", most),
                                std::format("der Ton ist länger als {} Sekunden, mehr ist hier nicht erlaubt", most));
        }
        return refuse_sound(file, SoundFault::too_long,
                            std::format("the sound lasts {} seconds, at most {} are allowed here", seconds, most),
                            std::format("der Ton dauert {} Sekunden, erlaubt sind hier höchstens {}", seconds, most));
    }
    if (frames < (music ? std::uint64_t{kShortestMusicSeconds} * rate : std::uint64_t{1})) {
        return refuse_sound(file, SoundFault::too_short,
                            music ? "a piece of music must last at least one second" : "there is no sound in the file",
                            music ? "ein Musikstück muss mindestens eine Sekunde dauern" : "in der Datei ist kein Ton");
    }
    return std::nullopt;
}

}  // namespace detail

std::span<const SoundPlace> sound_places() noexcept {
    return kPlaces;
}

const SoundPlace* sound_place(bool music, std::string_view name) noexcept {
    for (const SoundPlace& p : kPlaces) {
        if (p.music == music && p.name == name) {
            return &p;
        }
    }
    return nullptr;
}

const SoundPlace* sound_place_of_number(bool music, std::uint16_t number) noexcept {
    for (const SoundPlace& p : kPlaces) {
        if (p.music == music && p.number == number) {
            return &p;
        }
    }
    return nullptr;
}

std::string sound_file_name(const SoundPlace& place) {
    return std::format("{}/{}.wav", place.music ? "music" : "sounds", place.name);
}

DiscStatus PartSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (offset > size_ || out.size() > size_ - offset) {
        return DiscError{.code = DiscErrorCode::out_of_range,
                         .message = std::format("{}: {} bytes at {} are outside of a part of {} bytes", name(),
                                                out.size(), offset, size_)};
    }
    return whole_->read(at_ + offset, out);
}

std::string_view to_string(SoundKind kind) noexcept {
    return kind == SoundKind::flac ? "FLAC" : kind == SoundKind::ogg ? "OGG" : "WAV";
}

namespace {

// The heads of the parts of a WAV file.
Expected<SoundShape, SoundProblem> read_wav_shape(const ByteSource& file, bool music) {
    using detail::u16_at;
    using detail::u32_at;
    constexpr std::uint16_t kPcm = 1, kExtended = 0xFFFE;
    constexpr std::size_t kMostChunks = 1000;  // each costs a look into the file
    constexpr std::uint32_t kPlainFormat = 16, kExtendedFormat = 40;
    SoundShape out;
    std::uint16_t block = 0;
    bool data = false;
    std::uint64_t at = 12;  // behind the two marks of the kind
    for (std::size_t n = 0; n < kMostChunks && !data && at <= file.size() && file.size() - at >= 8; ++n) {
        std::array<std::uint8_t, 8> chunk{};
        if (const auto error = file.read(at, chunk)) {
            return unread_sound(file, *error);
        }
        const std::uint32_t size = u32_at(chunk, 4);
        const std::uint64_t rest = file.size() - at - chunk.size();
        if (begins(chunk, "fmt ") && out.rate == 0) {
            std::array<std::uint8_t, kExtendedFormat> form{};
            const std::uint32_t look = size >= kExtendedFormat ? kExtendedFormat : kPlainFormat;
            if (size < kPlainFormat || rest < look) {
                break;  // told below: there is no whole form
            }
            if (const auto error = file.read(at + chunk.size(), std::span{form}.first(look))) {
                return unread_sound(file, *error);
            }
            std::uint16_t kind = u16_at(form, 0);
            if (kind == kExtended && look == kExtendedFormat) {  // the kind stands at the beginning of a longer mark
                kind = u16_at(form, 24);
            }
            out.channels = u16_at(form, 2);
            out.rate = u32_at(form, 4);
            block = u16_at(form, 12);
            out.bits = u16_at(form, 14);
            if (kind != kPcm || (out.bits != 8 && out.bits != 16) || out.channels < 1 || out.channels > 2 ||
                out.rate < kLowestSoundRate || out.rate > kHighestSoundRate) {
                return refuse_sound(
                    file, SoundFault::unsupported,
                    std::format("the file has another form ({}{} bit, {} channels, {} Hz); save it as WAV "
                                "with 8 or 16 bit PCM, one or two channels, {} to {} Hz",
                                kind == kPcm ? "" : "packed or floating point, ", out.bits, out.channels, out.rate,
                                kLowestSoundRate, kHighestSoundRate),
                    std::format("die Datei hat eine andere Form ({}{} Bit, {} Kanäle, {} Hz); speichere sie "
                                "als WAV mit 8 oder 16 Bit PCM, einem oder zwei Kanälen, {} bis {} Hz",
                                kind == kPcm ? "" : "gepackt oder Gleitkomma, ", out.bits, out.channels, out.rate,
                                kLowestSoundRate, kHighestSoundRate));
            }
        } else if (begins(chunk, "data")) {
            if (at > kLatestSound) {
                return detail::sound_too_late(file, at);
            }
            data = true;
            out.data_at = at + chunk.size();
            out.data_bytes = size;
            if (size > rest) {
                return refuse_sound(file, SoundFault::cut_off,
                                    std::format("the file ends too early: {} bytes of sound of {}", rest, size),
                                    std::format("die Datei endet zu früh: {} Bytes Ton von {}", rest, size));
            }
        }
        at += chunk.size() + std::uint64_t{size} + (size & 1U);
    }
    if (out.rate == 0 || !data || block != out.frame_bytes()) {
        return refuse_sound(file, SoundFault::cut_off, "the file is damaged: parts are missing or do not fit together",
                            "die Datei ist beschädigt: Teile fehlen oder passen nicht zusammen");
    }
    out.data_bytes -= out.data_bytes % out.frame_bytes();
    if (auto wrong = detail::wrong_length(file, out.frames(), out.rate, music)) {
        return std::move(*wrong);
    }
    return out;
}

}  // namespace

Expected<SoundShape, SoundProblem> read_sound_shape(const ByteSource& file, bool music) {
    std::array<std::uint8_t, 12> head{};
    if (file.size() >= head.size()) {
        if (const auto error = file.read(0, head)) {
            return unread_sound(file, *error);
        }
    }
    if (begins(head, "RIFF") && begins(std::span{head}.subspan(8), "WAVE")) {
        return read_wav_shape(file, music);
    }
    if (begins(head, "fLaC") || begins(head, "ID3")) {  // some programs put notes of MP3 files before it
        return detail::read_flac_shape(file, music);
    }
    if (begins(head, "OggS")) {
        return detail::read_ogg_shape(file);
    }
    return refuse_sound(file, SoundFault::not_a_sound, "the content is no WAV, FLAC or OGG file",
                        "der Inhalt ist keine WAV-, FLAC- oder OGG-Datei");
}

}  // namespace openmoo2::formats
