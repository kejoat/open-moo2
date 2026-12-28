// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The samples and the loudness of an own sound, and that every sound the game can ask for has a name (#1883). Made-up
// tones.
#include "openmoo2/audio/own_sound.hpp"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "../formats/flac_builder.hpp"
#include "../formats/wav_builder.hpp"
#include "openmoo2/audio/game_audio.hpp"

using namespace openmoo2;
using Catch::Approx;
using test::Tone;

namespace {

std::shared_ptr<const audio::OwnSound> own(const Tone& t, bool music = false) {
    const auto sound = audio::OwnSound::open(std::make_shared<formats::MemorySource>("test", test::wav(t)), music);
    REQUIRE(sound);
    return *sound;
}

}  // namespace

TEST_CASE("own sounds: every sound and every piece the game asks for has a name", "[audio][own]") {
    for (int e = 0; e <= static_cast<int>(audio::Effect::beam_back_at_shield); ++e) {
        const auto effect = static_cast<audio::Effect>(e);
        INFO(audio::effect_name(effect));
        CHECK(formats::sound_place_of_number(false, audio::effect_entry(effect)) != nullptr);
    }
    std::set<audio::TrackId> tracks;
    for (int c = 0; c <= static_cast<int>(audio::MusicCue::diplomacy); ++c) {
        for (int theme = 0; theme <= 16; ++theme) {
            for (unsigned pick = 0; pick < 3; ++pick) {
                if (const auto plan =
                        audio::plan_music(static_cast<audio::MusicCue>(c), theme, [pick](unsigned) { return pick; })) {
                    tracks.insert(plan->track);
                }
            }
        }
    }
    std::size_t music = 0;
    for (const formats::SoundPlace& p : formats::sound_places()) {
        music += p.music ? std::size_t{1} : std::size_t{0};
        CHECK((!p.music || tracks.contains(p.number)));  // and no name is for nothing
    }
    CHECK(tracks.size() == music);
}

TEST_CASE("own sounds: the samples come out as they are, in pieces of any size", "[audio][own]") {
    for (const std::uint16_t bits : {std::uint16_t{8}, std::uint16_t{16}}) {
        for (const std::uint16_t channels : {std::uint16_t{1}, std::uint16_t{2}}) {
            const Tone t{.channels = channels, .bits = bits};
            const auto sound = own(t);
            std::vector<float> all;
            for (std::uint64_t at = 0; at < sound->shape().frames();) {
                const auto n = std::min<std::uint64_t>(777, sound->shape().frames() - at);
                REQUIRE(sound->read(at, static_cast<std::size_t>(n), 1.0F, all));
                at += n;
            }
            REQUIRE(all.size() == sound->shape().frames() * channels);
            float worst = 0.0F;
            for (std::size_t i = 0; i < all.size(); ++i) {
                const double wave =
                    0.5 * std::sin(2.0 * 3.14159265358979 * 441.0 * static_cast<double>(i / channels) / 22050.0);
                worst = std::max(worst, std::abs(all[i] - static_cast<float>(wave)));
            }
            CHECK(worst < (bits == 8 ? 0.01F : 0.0001F));
        }
    }
    const auto sound = own({});
    std::vector<float> out{1.0F};
    CHECK_FALSE(sound->read(sound->shape().frames(), 1, 1.0F, out));
    CHECK_FALSE(sound->read(~std::uint64_t{0}, 2, 1.0F, out));
    CHECK(out.size() == 1);
    CHECK(sound->read(sound->shape().frames(), 0, 1.0F, out));
}

TEST_CASE("own sounds: loudness does not depend on form, length or pauses", "[audio][own]") {
    const double wanted = 0.5 / std::sqrt(2.0);
    CHECK(own({})->loudness() == Approx(wanted).epsilon(0.02));
    CHECK(own({.rate = 48000, .channels = 2})->loudness() == Approx(wanted).epsilon(0.02));
    CHECK(own({.bits = 8})->loudness() == Approx(wanted).epsilon(0.02));
    CHECK(own({.rate = 8000, .bits = 8, .seconds = 300.0}, true)->loudness() == Approx(wanted).epsilon(0.02));
    // Half of it is silence.
    std::vector<std::uint8_t> samples = test::tone_samples({.bits = 8, .seconds = 1.0});
    samples.resize(samples.size() * 2, 128);
    CHECK(audio::loudness_u8(samples, 1, 22050) == Approx(wanted).epsilon(0.02));
    CHECK(audio::loudness_u8({}, 1, 22050) == 0.0);
    CHECK(audio::loudness_u8(std::vector<std::uint8_t>(5000, 128), 1, 22050) == 0.0);
}

TEST_CASE("own sounds: as loud as the sound they replace, and no loud surprise", "[audio][own]") {
    CHECK(audio::gain_for(0.4, 0.1) == Approx(0.25));
    CHECK(audio::gain_for(0.1, 0.15) == Approx(1.5));
    CHECK(audio::gain_for(0.01, 0.4) == Approx(2.0));  // its noise would grow, too
    CHECK(audio::gain_for(0.0, 0.4) == Approx(0.4));   // silence, and no surprise if there is more in it
    CHECK(audio::gain_for(0.7, 0.0) < 0.2F);           // nothing to compare with
}

TEST_CASE("own sounds: a sound is measured whole, in steps, and one that is known not again", "[audio][own]") {
    const auto sound = own({.rate = 48000, .channels = 2, .seconds = 20.0}, true);
    CHECK(sound->state() == audio::OwnSound::State::more);
    int steps = 0;
    while (sound->prepare(std::chrono::microseconds{0}) == audio::OwnSound::State::more) {
        ++steps;
    }
    CHECK(steps > 100);
    const double loud = sound->loudness();
    CHECK(loud == own({.rate = 48000, .channels = 2, .seconds = 20.0}, true)->loudness());
    const auto known = own({.rate = 48000, .channels = 2, .seconds = 20.0}, true);
    known->take_measured({.loudness = 0.25, .bytes = 0});
    CHECK(known->state() == audio::OwnSound::State::ready);
    CHECK(known->loudness() == 0.25);
}

namespace {

using namespace std::chrono_literals;

std::shared_ptr<const audio::OwnSound> packed(const std::vector<std::uint8_t>& bytes, bool music) {
    const auto sound = audio::OwnSound::open(std::make_shared<formats::MemorySource>("test", bytes), music);
    REQUIRE(sound);
    return *sound;
}
void make_ready(const audio::OwnSound& sound) {
    while (sound.prepare(1ms) == audio::OwnSound::State::more) {
    }
}

}  // namespace

TEST_CASE("own sounds: a FLAC file gives any place of itself, as a WAV file does", "[audio][own][flac]") {
    const test::Flac f{.tone = {.channels = 2, .seconds = 1.5, .pitch = 0.4}, .block = 500};
    const auto wanted = test::flac_samples(f.tone);
    for (const bool music : {false, true}) {
        CAPTURE(music);
        const auto sound = packed(test::flac(f), music);
        std::vector<float> out{1.0F};
        CHECK(sound->state() == audio::OwnSound::State::more);
        CHECK_FALSE(sound->read(0, 10, 1.0F, out));  // nobody has looked at it yet
        make_ready(*sound);
        REQUIRE(sound->state() == audio::OwnSound::State::ready);
        CHECK(sound->problem() == nullptr);
        const std::uint64_t frames = sound->shape().frames();
        REQUIRE(frames == wanted.size());
        CHECK_FALSE(sound->read(frames, 1, 1.0F, out));
        CHECK_FALSE(sound->read(~std::uint64_t{0}, 2, 1.0F, out));
        CHECK(out.size() == 1);
        // Forward, back, a jump, over the edge of a block, to the end and from the beginning again.
        struct Piece {
            std::size_t first, count;
        };
        const std::size_t end = wanted.size();
        for (const Piece& p : {Piece{0, 700}, Piece{700, 1}, Piece{701, 4000}, Piece{100, 50}, Piece{20000, 3000},
                               Piece{end - 7, 7}, Piece{0, 10}, Piece{499, 2}, Piece{0, end}}) {
            CAPTURE(p.first, p.count);
            out.clear();
            REQUIRE(sound->read(p.first, p.count, 0.5F, out));
            REQUIRE(out.size() == p.count * 2);
            std::size_t wrong = 0;
            for (std::size_t n = 0; n < p.count; ++n) {
                const float sample = static_cast<float>(wanted[p.first + n]) / 32768.0F * 0.5F;
                wrong += out[n * 2] == sample ? std::size_t{0} : std::size_t{1};
            }
            CHECK(wrong == 0);
        }
        // A place that is reached bit by bit.
        sound->go_to(30000);
        CHECK(sound->state() == (music ? audio::OwnSound::State::more : audio::OwnSound::State::ready));
        make_ready(*sound);
        out.clear();
        REQUIRE(sound->read(30000, 1, 1.0F, out));
        CHECK(out[0] == static_cast<float>(wanted[30000]) / 32768.0F);
    }
}

TEST_CASE("own sounds: a FLAC file is as loud as the same WAV file, and looked at once", "[audio][own][flac]") {
    const Tone tone{.rate = 44100, .seconds = 5.0};
    const auto file = test::flac({.tone = tone});
    const auto first = packed(file, true);
    CHECK(first->state() == audio::OwnSound::State::more);
    CHECK(first->loudness() == Approx(own(tone)->loudness()).epsilon(0.001));
    CHECK(first->state() == audio::OwnSound::State::ready);
    const auto again = packed(file, true);
    again->take_measured(first->measured());
    CHECK(again->state() == audio::OwnSound::State::ready);
    std::vector<float> out;
    CHECK(again->read(0, std::size_t{5} * 44100, 1.0F, out));
    // Nobody knows how long this one is before its end; that is kept, too.
    const auto unsaid = test::flac({.tone = tone, .says_length = false});
    const auto open_end = packed(unsaid, true), open_again = packed(unsaid, true);
    CHECK(open_end->shape().frames() == 0);
    make_ready(*open_end);
    CHECK(open_end->shape().frames() == std::size_t{5} * 44100);
    open_again->take_measured(open_end->measured());
    CHECK(open_again->state() == audio::OwnSound::State::ready);
    CHECK(open_again->shape().frames() == std::size_t{5} * 44100);
    // An effect stays in memory, so it is decoded all the same.
    const auto effect = packed(file, false);
    effect->take_measured({.loudness = 0.25, .bytes = 1});
    CHECK(effect->state() == audio::OwnSound::State::more);
    make_ready(*effect);
    CHECK(effect->loudness() == first->loudness());
    // One that was damaged since it was measured.
    auto bad = file;
    bad[bad.size() / 2] ^= 1;
    const auto changed = packed(bad, true);
    changed->take_measured(first->measured());
    out.clear();
    CHECK_FALSE(changed->read(0, std::size_t{5} * 44100, 1.0F, out));
    CHECK(out.empty());
    CHECK(changed->state() == audio::OwnSound::State::damaged);
    REQUIRE(changed->problem() != nullptr);
    CHECK(changed->problem()->fault == formats::SoundFault::cut_off);
}

// How long it takes, for docs/design/own-sounds.md: a hidden measurement.
TEST_CASE("own sounds: the time a FLAC file takes", "[.measure-flac]") {
    for (const test::FlacWay way : {test::FlacWay::fixed, test::FlacWay::predicted}) {
        const auto file =
            test::flac({.tone = {.rate = 44100, .channels = 2, .seconds = 180.0}, .way = way, .block = 4096});
        const auto sound = packed(file, true);
        const auto start = std::chrono::steady_clock::now();
        auto before = start;
        std::chrono::steady_clock::duration longest{};
        int steps = 1;
        while (sound->prepare(6ms) == audio::OwnSound::State::more) {
            const auto now = std::chrono::steady_clock::now();
            longest = std::max(longest, now - before);
            before = now;
            ++steps;
        }
        const auto looked = std::chrono::steady_clock::now();
        std::vector<float> out;
        REQUIRE(sound->read(0, std::size_t{44100} * 2, 1.0F, out));
        const auto begun = std::chrono::steady_clock::now();
        const auto ms = [](std::chrono::steady_clock::duration d) {
            return std::chrono::duration<double, std::milli>(d).count();
        };
        WARN("3 minutes, " << file.size() << " bytes: the look " << ms(looked - start) << " ms in " << steps
                           << " steps, the longest " << ms(longest) << "; two seconds from the beginning "
                           << ms(begun - looked) << " ms");
    }
}
