// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Sounds with a place out of OpenAL Soft (#1878), as samples in memory: nothing is heard. The library lies beside the
// tests; where only the program was brought over without it, the cases are skipped (the ctest `spatial_library` is
// not).
#include "openmoo2/platform/spatial_mixer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "silent_device.hpp"
#include "tone_bands.hpp"

using namespace openmoo2;
using audio::EffectPlace;
using audio::Listening;
using platform::SpatialMixer;

namespace {

std::filesystem::path library() {
    return platform::spatial_library_file(content::executable_dir());
}

std::unique_ptr<SpatialMixer> mixer_or_skip(Listening how) {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    auto mixer = SpatialMixer::open(library(), how);
    REQUIRE(mixer);
    return mixer;
}

// Noise, always the same: every pitch at once.
std::vector<float> noise(std::size_t samples, float loud = 0.25F) {
    std::minstd_rand random(7);
    std::vector<float> out(samples);
    for (float& s : out) {
        s = loud * (static_cast<float>(random() % 2001U) / 1000.0F - 1.0F);
    }
    return out;
}

std::vector<float> tone(std::uint32_t rate, double pitch, double seconds, float loud = 0.25F) {
    std::vector<float> out(static_cast<std::size_t>(rate * seconds));
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = loud * static_cast<float>(std::sin(2.0 * std::numbers::pi * pitch * static_cast<double>(i) / rate));
    }
    return out;
}

struct Sides {
    double left = 0.0;
    double right = 0.0;
};
// The mean strength of each side.
Sides strength(std::span<const float> mix) {
    Sides sum;
    for (std::size_t i = 0; i + 1 < mix.size(); i += 2) {
        sum.left += double{mix[i]} * mix[i];
        sum.right += double{mix[i + 1]} * mix[i + 1];
    }
    const double frames = static_cast<double>(mix.size() / 2);
    return {std::sqrt(sum.left / frames), std::sqrt(sum.right / frames)};
}
double strength_of(std::span<const float> samples) {
    double sum = 0.0;
    for (const float s : samples) {
        sum += double{s} * s;
    }
    return std::sqrt(sum / static_cast<double>(samples.size()));
}

std::vector<float> rendered(SpatialMixer& mixer, std::size_t frames, std::size_t at_once = 480) {
    std::vector<float> out(frames * 2);
    for (std::size_t at = 0; at < frames; at += at_once) {
        mixer.render(std::span{out}.subspan(at * 2, std::min(at_once, frames - at) * 2));
    }
    return out;
}

// The middle of a second of this sound from there.
std::vector<float> heard_from(SpatialMixer& mixer, const std::vector<float>& sound, const EffectPlace& place,
                              std::uint32_t rate = SpatialMixer::kRate) {
    const auto voice = mixer.voice();
    REQUIRE(voice->play(sound, rate, place, 100));
    static_cast<void>(rendered(mixer, 4800));
    return rendered(mixer, 24000);
}

double decibels(double ratio) {
    return 20.0 * std::log10(ratio);
}

void set_name(const char* name, const std::string& value) {
#if defined(_WIN32)
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

void write(const std::filesystem::path& file, const std::string& bytes) {
    std::ofstream(file, std::ios::binary) << bytes;
}

}  // namespace

TEST_CASE("spatial library: the build puts it beside the tests", "[.spatial-library]") {
    INFO(library().string());
    REQUIRE(std::filesystem::exists(library()));
    REQUIRE(SpatialMixer::open(library(), Listening::headphones));
    CHECK(platform::spatial_libraries_loaded() >= 1);
    // A bare name is one of the current folder, even when the right file lies there.
    const std::filesystem::path before = std::filesystem::current_path();
    std::filesystem::current_path(library().parent_path());
    CHECK_FALSE(SpatialMixer::open(library().filename(), Listening::headphones));
    std::filesystem::current_path(before);
    CHECK(std::filesystem::exists(library().parent_path() / OPENMOO2_REFUSING_LIBRARY));  // else its test is skipped
}

TEST_CASE("spatial mixer: with two speakers both sides are as loud as without the library", "[platform][audio]") {
    const auto mixer = mixer_or_skip(Listening::speakers);
    const std::vector<float> sound = noise(48000);
    for (const EffectPlace place : {EffectPlace{}, EffectPlace{.across = -100}, EffectPlace{.across = 100},
                                    EffectPlace{.across = 35}, EffectPlace{.across = -60, .away = 40},
                                    EffectPlace{.across = 180, .away = 80}, EffectPlace{.across = 9, .away = 900}}) {
        CAPTURE(place.across, place.away);
        const Sides got = strength(heard_from(*mixer, sound, place));
        const audio::SideGains want = audio::gains_at(place);
        const double whole = strength_of(sound);
        CHECK(std::abs(got.left / whole - want.left) < 0.03);
        CHECK(std::abs(got.right / whole - want.right) < 0.03);
    }
}

TEST_CASE("spatial mixer: with headphones the nearer ear hears more and sooner, about as loud as two speakers",
          "[platform][audio]") {
    const auto mixer = mixer_or_skip(Listening::headphones);
    // Like the effects of the game: 22,050 samples a second, so nothing above 11 kHz.
    constexpr std::uint32_t kRate = 22050;
    const std::vector<float> sound = noise(kRate);
    const std::vector<float> from_left = heard_from(*mixer, sound, {.across = -100}, kRate);
    const Sides ahead = strength(heard_from(*mixer, sound, {}, kRate));
    const Sides left = strength(from_left);
    const Sides right = strength(heard_from(*mixer, sound, {.across = 100}, kRate));
    CHECK(std::abs(decibels(ahead.left / ahead.right)) < 1.0);
    CHECK(decibels(left.left / left.right) > 4.0);
    CHECK(decibels(right.right / right.left) > 4.0);
    // The same sound comes to the far ear a little later: the shift at which both sides are most alike.
    double most = 0.0;
    std::size_t later = 0;
    for (std::size_t shift = 0; shift < 60; ++shift) {
        double alike = 0.0;
        for (std::size_t i = 0; i < 8000; ++i) {
            alike += double{from_left[2 * i]} * from_left[2 * (i + shift) + 1];
        }
        if (alike > most) {
            most = alike;
            later = shift;
        }
    }
    CHECK(later >= 8);  // of 48,000 a second: 0.17 to 0.8 milliseconds
    CHECK(later <= 38);
    // As loud as with two speakers, so nobody has to turn a knob.
    const auto both = [](const Sides& s) { return std::sqrt((s.left * s.left + s.right * s.right) / 2.0); };
    const auto speakers = mixer_or_skip(Listening::speakers);
    for (const int across : {0, 50, -100}) {
        const double here = both(strength(heard_from(*mixer, sound, {.across = across}, kRate)));
        const double there = both(strength(heard_from(*speakers, sound, {.across = across}, kRate)));
        INFO("across " << across << ": louder by " << decibels(here / there) << " dB, later by " << later);
        CHECK(std::abs(decibels(here / there)) < 1.5);
    }
}

TEST_CASE("spatial mixer: a battle with headphones is as loud as with two speakers, its deep tones too (#2293)",
          "[platform][audio]") {
    // Both ears together, over sounds from the left edge to the right one.
    const auto heard = [](Listening how) {
        const auto mixer = mixer_or_skip(how);
        std::array<double, 5> sum{};
        for (const int across : {-100, -50, 0, 50, 100}) {
            const auto voice = mixer->voice();
            REQUIRE(voice->play(test::battle_noise(96000), SpatialMixer::kRate, {.across = across}, 100));
            const std::vector<float> mix = rendered(*mixer, 96000);
            for (const std::size_t ear : {std::size_t{0}, std::size_t{1}}) {
                const auto more = test::energies(mix, 2, ear);
                for (std::size_t b = 0; b < sum.size(); ++b) {
                    sum.at(b) += more.at(b);
                }
            }
        }
        return sum;
    };
    const auto head = heard(Listening::headphones);
    const auto two = heard(Listening::speakers);
    std::array<double, 5> louder{};
    for (std::size_t b = 0; b < louder.size(); ++b) {
        louder.at(b) = decibels(std::sqrt(head.at(b) / two.at(b)));
    }
    INFO(std::format("louder by {:.2f} dB; 20 to 120 Hz {:.2f}, to 500 {:.2f}, to 2000 {:.2f}, to 8000 {:.2f}",
                     louder[0], louder[1], louder[2], louder[3], louder[4]));
    CHECK(std::abs(louder[0]) < 1.5);
    CHECK(std::abs(louder[1]) < 1.5);
    CHECK(std::abs(louder[2]) < 1.5);
    CHECK(std::abs(louder[3]) < 3.0);  // the colour that a head gives to a sound
    CHECK(std::abs(louder[4]) < 3.0);
}

TEST_CASE("spatial mixer: after headphones two speakers are again exactly what they were (#2293)",
          "[platform][audio]") {
    const std::vector<float> sound = test::battle_noise(24000);
    const auto fresh = mixer_or_skip(Listening::speakers);
    const auto changed = mixer_or_skip(Listening::headphones);
    static_cast<void>(heard_from(*changed, test::battle_noise(48000), {.across = 30}));
    REQUIRE(changed->listen(Listening::speakers));
    static_cast<void>(rendered(*changed, 9600));
    CHECK(strength(rendered(*changed, 480)).left == 0.0);
    const auto one = fresh->voice();
    const auto other = changed->voice();
    REQUIRE(one->play(sound, SpatialMixer::kRate, {.across = -40}, 100));
    REQUIRE(other->play(sound, SpatialMixer::kRate, {.across = -40}, 100));
    CHECK(rendered(*fresh, 24000) == rendered(*changed, 24000));
}

TEST_CASE("spatial mixer: the edge, far beyond it and the direction around the head", "[audio]") {
    CHECK(audio::head_place({}).degrees == 0.0F);
    CHECK(audio::head_place({}).loud == 1.0F);
    CHECK(audio::head_place({.across = 100}).degrees == -audio::head_place({.across = -100}).degrees);
    float before = 0.0F;
    for (int across = 10; across < 3000; across += 10) {
        const audio::HeadPlace at = audio::head_place({.across = across, .away = std::max(across - 100, 0)});
        CHECK(at.degrees > before);
        before = at.degrees;
    }
    CHECK(before > 90.0F);
    CHECK(before < 110.0F);
    // Above the picture is not beside the head.
    CHECK(audio::head_place({.across = 0, .away = 300}).degrees == 0.0F);
}

TEST_CASE("spatial mixer: a sound has its length, its volume and its end", "[platform][audio]") {
    const auto mixer = mixer_or_skip(Listening::speakers);
    const std::vector<float> sound = noise(22050);
    const auto voice = mixer->voice();
    CHECK(voice->left() == 0);
    REQUIRE(voice->play(sound, 22050, {}, 100));
    CHECK(voice->left() == 22050);
    static_cast<void>(rendered(*mixer, 24000));  // half a second
    CHECK(voice->left() < 11100);
    CHECK(voice->left() > 10900);
    const double loud = strength(rendered(*mixer, 4800)).left;
    voice->set_volume(25);
    static_cast<void>(rendered(*mixer, 960));
    CHECK(std::abs(strength(rendered(*mixer, 4800)).left / loud - 0.25) < 0.02);
    static_cast<void>(rendered(*mixer, 24000));
    CHECK(voice->left() == 0);
    CHECK(strength(rendered(*mixer, 480)).left < 1e-6);
    // Again, and stopped; a rate that no sound of the game has.
    REQUIRE(voice->play(sound, 1, {.across = -5000, .away = 5000}, 100));
    REQUIRE(voice->play(sound, 22050, {}, 0));
    CHECK(strength(rendered(*mixer, 4800)).left < 1e-6);
    voice->stop();
    CHECK(voice->left() == 0);
}

TEST_CASE("spatial mixer: nothing cracks when the way to listen changes, a sound stops or its volume jumps",
          "[platform][audio]") {
    const auto mixer = mixer_or_skip(Listening::speakers);
    const std::vector<float> sound = tone(48000, 200.0, 3.0);
    const auto voice = mixer->voice();
    REQUIRE(voice->play(sound, SpatialMixer::kRate, {.across = -40}, 100));
    const auto steepest = [](const std::vector<float>& mix) {
        float most = 0.0F;
        for (std::size_t i = 2; i < mix.size(); ++i) {
            most = std::max(most, std::abs(mix[i] - mix[i - 2]));
        }
        return most;
    };
    static_cast<void>(rendered(*mixer, 4800));
    const float usual = steepest(rendered(*mixer, 4800));
    std::vector<float> mix;
    const auto more = [&] {
        const std::vector<float> next = rendered(*mixer, 4800);
        mix.insert(mix.end(), next.begin(), next.end());
    };
    more();
    voice->set_volume(30);
    more();
    voice->set_volume(100);
    more();
    const std::size_t left = voice->left();
    CHECK(mixer->listen(Listening::headphones));
    CHECK(mixer->listening() == Listening::headphones);
    CHECK(voice->left() == left);  // it goes on
    more();
    CHECK(mixer->listen(Listening::speakers));
    more();
    voice->stop();
    more();
    INFO("usual " << usual << ", most " << steepest(mix));
    CHECK(steepest(mix) < 4.0F * usual);
}

TEST_CASE("spatial library: settings, names of the environment and head data of others change nothing",
          "[platform][audio]") {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    // The library reads such things once, when it starts: this counts where every case is a program of its own (ctest).
    const std::filesystem::path dir = std::filesystem::absolute(test::unique_root("openmoo2-spatial-settings"));
    std::filesystem::create_directories(dir);
    // Left and right swapped, no sound around the head, and head data that are silent.
    const std::string settings = "[general]\nstereo-encoding = uhj\nhrtf-paths = " + dir.string() +
                                 "\ndisable-cpu-exts = all\n[game_compat]\nreverse-x = true\n";
    std::string head = "MinPHR03";
    const auto number = [&head](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) {
            head.push_back(static_cast<char>(value >> (8 * i) & 0xFFU));
        }
    };
    number(48000, 4);
    number(1, 1);   // both ears
    number(16, 1);  // samples of each direction
    number(1, 1);   // one distance
    number(1000, 2);
    number(5, 1);  // heights, each with one direction
    for (int i = 0; i < 5; ++i) {
        number(1, 1);
    }
    head.append(std::size_t{16} * 5 * 2 * 3 + 5 * 2, '\0');
    write(dir / "silent.mhr", head);
    for (const char* const name : {"alsoft.ini", "alsoft.conf", ".alsoftrc"}) {
        write(dir / name, settings);
    }
    const std::filesystem::path before = std::filesystem::current_path();
    std::filesystem::current_path(dir);
    set_name("ALSOFT_CONF", (dir / "alsoft.ini").string());
    set_name("ALSOFT_LOCAL_PATH", dir.string());
    set_name("ALSOFT_LOGLEVEL", "3");
    set_name("ALSOFT_LOGFILE", (dir / "log.txt").string());
    set_name("ALSOFT_DRIVERS", "nothing");
    set_name("__ALSOFT_REVERSE_X", "true");
    set_name("XDG_CONFIG_HOME", dir.string());
    set_name("XDG_CONFIG_DIRS", dir.string());
    set_name("XDG_DATA_HOME", dir.string());
    const auto mixer = SpatialMixer::open(library(), Listening::headphones);
    std::filesystem::current_path(before);
    REQUIRE(mixer);
    const std::vector<float> sound = noise(48000);
    const Sides left = strength(heard_from(*mixer, sound, {.across = -100}));
    CHECK(left.left > 0.05);
    CHECK(decibels(left.left / left.right) > 4.0);
    REQUIRE(mixer->listen(Listening::speakers));
    const Sides beside = strength(heard_from(*mixer, sound, {.across = -100}));
    CHECK(std::abs(beside.left / strength_of(sound) - audio::gains_at({.across = -100}).left) < 0.03);
    CHECK_FALSE(std::filesystem::exists(dir / "log.txt"));
}

TEST_CASE("spatial library: a missing, a broken and a wrong file leave our own places", "[platform][audio]") {
    const std::filesystem::path dir = std::filesystem::absolute(test::unique_root("openmoo2-spatial-wrong"));
    std::filesystem::create_directories(dir);
    write(dir / "text.dll", "this is no library");
    write(dir / "empty.dll", "");
    // Never out of the current folder, not even when the folder of the program is not known.
    CHECK(platform::spatial_library_file({}).empty());
    std::vector<std::filesystem::path> files{{}, dir / "missing.dll", dir / "text.dll", dir / "empty.dll", dir};
    std::error_code ec;
    if (std::filesystem::exists(library())) {  // the right one, cut off at different places
        const std::uintmax_t size = std::filesystem::file_size(library());
        for (const std::uintmax_t left : {size / 2, size / 4, size / 50, std::uintmax_t{40}}) {
            const std::filesystem::path cut = dir / std::format("first-{}.dll", left);
            std::filesystem::copy_file(library(), cut);
            std::filesystem::resize_file(cut, left);
            files.push_back(cut);
        }
    }
    // A sound library, but not this one.
#if defined(_WIN32)
    const std::filesystem::path windows = content::from_utf8(content::environment_variable("SystemRoot"));
    std::filesystem::copy_file(windows / "System32/version.dll", dir / "other.dll", ec);
#else
    std::filesystem::copy_file("/lib/x86_64-linux-gnu/libm.so.6", dir / "other.dll", ec);
#endif
    if (!ec) {
        files.push_back(dir / "other.dll");
    }
    const int loaded = platform::spatial_libraries_loaded();
    const test::SilentDevice device;
    for (const std::filesystem::path& file : files) {
        CAPTURE(file.string());
        CHECK_FALSE(SpatialMixer::open(file, Listening::headphones));
        const platform::SoundOutput output(file);
        output.listen(Listening::headphones);
        output.listen(Listening::speakers);
        const auto stream = output.stream();
        CHECK_FALSE(stream->open_at({22050, 1, audio::SampleKind::f32}, {.across = 50}));
        CHECK(stream->open({22050, 2, audio::SampleKind::f32}));  // what the game does then
    }
    CHECK(platform::spatial_libraries_loaded() == loaded);
}

TEST_CASE("spatial library: another file of the same library plays, too", "[platform][audio]") {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    // OPENMOO2_OTHER_OPENAL names one that somebody built; otherwise a copy of ours in another folder.
    std::filesystem::path other = content::from_utf8(content::environment_variable("OPENMOO2_OTHER_OPENAL"));
    if (other.empty()) {
        const std::filesystem::path dir = std::filesystem::absolute(test::unique_root("openmoo2-spatial-other"));
        std::filesystem::create_directories(dir);
        other = dir / library().filename();
        std::filesystem::copy_file(library(), other);
    }
    const auto mixer = SpatialMixer::open(other, Listening::headphones);
    REQUIRE(mixer);
    const Sides right = strength(heard_from(*mixer, noise(48000), {.across = 100}));
    CHECK(decibels(right.right / right.left) > 4.0);
}

TEST_CASE("spatial mixer: orders while the sound thread asks for samples", "[platform][audio]") {
    const auto mixer = mixer_or_skip(Listening::headphones);
    std::atomic<bool> over{false};
    std::atomic<int> bad{0};
    std::atomic<int> calls{0};
    std::thread sound([&] {
        std::vector<float> out(512);
        while (!over) {
            mixer->render(out);
            bad += static_cast<int>(std::ranges::count_if(out, [](float s) { return std::abs(s) > 64.0F; }));
            ++calls;
        }
    });
    std::vector<std::unique_ptr<SpatialMixer::Voice>> voices;
    for (int i = 0; i < 8; ++i) {
        voices.push_back(mixer->voice());
    }
    std::minstd_rand random(3);
    const std::vector<float> sounds = noise(4000);
    for (int i = 0; i < 4000 || calls == 0; ++i) {  // on a busy computer the thread may begin late
        SpatialMixer::Voice& voice = *voices[random() % voices.size()];
        const std::span<const float> part = std::span{sounds}.first(1 + random() % sounds.size());
        switch (random() % 4U) {
            case 0:
                voice.stop();
                break;
            case 1:
                voice.set_volume(static_cast<int>(random() % 101U));
                break;
            default:
                static_cast<void>(voice.play(part, 22050, {.across = static_cast<int>(random() % 300U) - 150}, 80));
        }
        CHECK(voice.left() <= sounds.size());
    }
    over = true;
    sound.join();
    CHECK(bad == 0);
    CHECK(calls > 0);
}

TEST_CASE("sound output: a sound with a place goes the way of all others: volume, limiter, another device, the end",
          "[platform][audio]") {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    const test::SilentDevice device;
    const std::vector<std::string> names = platform::sound_devices();
    REQUIRE_FALSE(names.empty());
    const platform::SoundOutput output(library());
    const auto stream = output.stream();
    const audio::PcmFormat format{22050, 1, audio::SampleKind::f32};
    CHECK_FALSE(stream->open_at(format, {}));  // nobody asked for places yet
    output.listen(Listening::headphones);
    CHECK_FALSE(stream->open_at({22050, 2, audio::SampleKind::f32}, {}));
    CHECK_FALSE(stream->open_at({22050, 1}, {}));
    REQUIRE(stream->open_at(format, {.across = 80}));
    CHECK(stream->is_clock());
    CHECK(stream->set_gain(50));
    const std::vector<float> sound = noise(22050 * 120);  // for a busy machine (#2435)
    const auto* const bytes = reinterpret_cast<const std::uint8_t*>(sound.data());
    stream->queue({bytes, sound.size() * sizeof(float)});
    CHECK(stream->queued_bytes() <= sound.size() * sizeof(float));
    std::size_t before = stream->queued_bytes();
    const auto goes_on = [&] { return stream->queued_bytes() < before - 400; };
    CHECK(test::wait_until(goes_on));
    for (const Listening how : {Listening::speakers, Listening::headphones}) {
        output.listen(how);
        before = stream->queued_bytes();
        CHECK(before > sound.size());
        CHECK(test::wait_until(goes_on));
    }
    output.choose(names.front());
    output.move();
    before = stream->queued_bytes();
    CHECK(before > sound.size());
    CHECK(test::wait_until(goes_on));
    // The same sink for a sound without a place, and back.
    REQUIRE(stream->open({22050, 1}));
    CHECK(stream->queued_bytes() == 0);
    stream->queue(std::vector<std::uint8_t>(2205, 0x80));
    CHECK(test::wait_until([&] { return stream->queued_bytes() == 0; }));
    REQUIRE(stream->open_at(format, {.across = -80}));
    stream->queue({bytes, std::size_t{2205} * sizeof(float)});
    CHECK(stream->queued_bytes() > 0);
    CHECK(test::wait_until([&] { return stream->queued_bytes() == 0; }));
    // The connection ends while it sounds, and there is a new one.
    REQUIRE(stream->open_at(format, {}));
    stream->queue({bytes, sound.size() * sizeof(float)});
    platform::drop_sound_connection();
    CHECK_FALSE(stream->is_clock());
    CHECK(stream->queued_bytes() == 0);
    REQUIRE(stream->open_at(format, {}));
    stream->queue({bytes, sound.size() * sizeof(float)});
    before = stream->queued_bytes();
    CHECK(test::wait_until(goes_on));
}

TEST_CASE("spatial mixer: the time of one call with 32 sounds", "[.measure-spatial]") {
    using Clock = std::chrono::steady_clock;
    const auto micros = [](Clock::time_point since) {
        return static_cast<double>(std::chrono::nanoseconds(Clock::now() - since).count()) / 1000.0;
    };
    const auto start = Clock::now();
    const auto mixer = mixer_or_skip(Listening::headphones);
    std::string said = std::format("load and start {:.1f} ms, {} bytes", micros(start) / 1000.0,
                                   std::filesystem::file_size(library()));
    const std::vector<float> sound = noise(std::size_t{22050} * 60);
    for (const Listening how : {Listening::speakers, Listening::headphones}) {
        const auto change = Clock::now();
        REQUIRE(mixer->listen(how));
        said += std::format("\n{}, change {:.1f} ms", how == Listening::headphones ? "headphones" : "two speakers",
                            micros(change) / 1000.0);
        for (const int count : {0, 1, 32}) {
            std::vector<std::unique_ptr<SpatialMixer::Voice>> voices;
            for (int i = 0; i < count; ++i) {
                voices.push_back(mixer->voice());
                REQUIRE(voices.back()->play(sound, 22050, {.across = 6 * i - 96}, 100));
            }
            std::vector<double> times;
            std::vector<float> out(960);  // 10 ms
            for (int i = 0; i < 2000; ++i) {
                const auto begin = Clock::now();
                mixer->render(out);
                times.push_back(micros(begin));
            }
            std::ranges::sort(times);
            said += std::format("\n  {} sounds, 10 ms: middle {:.1f} us, 99 of 100 below {:.1f} us, longest {:.1f} us",
                                count, times[1000], times[1980], times.back());
        }
    }
    WARN(said);
}
