// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The one device of the Remake (#1876), with the sound library's drivers that play nothing: one writes what a sound
// card would get into a file, and the test reads it. Nothing is heard.
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"
#include "silent_device.hpp"

using namespace openmoo2;

namespace {

// The driver that writes into a file, while it lives.
class FileDevice {
public:
    explicit FileDevice(const std::filesystem::path& file) {
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "disk", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file.string().c_str(), SDL_HINT_OVERRIDE);
        started_ = SDL_InitSubSystem(SDL_INIT_AUDIO);
        const char* driver = started_ ? SDL_GetCurrentAudioDriver() : nullptr;
        there_ = driver != nullptr && std::string{driver} == "disk";
    }
    ~FileDevice() {
        if (started_) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
        SDL_ResetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE);
        SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
    }
    FileDevice(const FileDevice&) = delete;
    FileDevice& operator=(const FileDevice&) = delete;
    [[nodiscard]] bool there() const { return there_; }

private:
    bool started_ = false;
    bool there_ = false;
};

// A wave as loud as 8 bits can be.
std::vector<std::uint8_t> loud(std::uint32_t rate, std::uint32_t pitch) {
    std::vector<std::uint8_t> out(rate / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::uint8_t>(
            128.0 + 127.0 * std::sin(2.0 * std::numbers::pi * pitch * static_cast<double>(i) / rate));
    }
    return out;
}

// The samples in the file, by the format of the device.
std::vector<float> samples_of(const std::filesystem::path& file, SDL_AudioFormat format) {
    std::ifstream in(file, std::ios::binary);
    std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
    std::vector<float> out;
    if (format == SDL_AUDIO_F32) {
        out.resize(bytes.size() / sizeof(float));
        std::copy_n(bytes.begin(), out.size() * sizeof(float), reinterpret_cast<char*>(out.data()));
    } else if (format == SDL_AUDIO_S16) {
        std::vector<std::int16_t> whole(bytes.size() / 2);
        std::copy_n(bytes.begin(), whole.size() * 2, reinterpret_cast<char*>(whole.data()));
        for (const std::int16_t v : whole) {
            out.push_back(static_cast<float>(v) / 32768.0F);
        }
    }
    return out;
}

}  // namespace

TEST_CASE("sound output: 33 loud streams reach the card without being cut off", "[platform][audio]") {
    const std::filesystem::path dir = test::unique_root("openmoo2-sound-output");
    std::filesystem::create_directories(dir);
    const auto play = [&](const std::string& name, bool together) {
        const std::filesystem::path file = dir / name;
        SDL_AudioSpec spec{};
        {
            const FileDevice device(file);
            REQUIRE(device.there());
            const platform::SoundOutput output;
            std::vector<std::unique_ptr<audio::AudioSink>> streams;
            for (std::uint32_t n = 0; n < 33; ++n) {
                streams.push_back(together ? output.stream() : std::make_unique<platform::AudioStream>());
                REQUIRE(streams.back()->open({22050, 1}));
                CHECK(streams.back()->is_clock());
                streams.back()->queue(loud(22050, 100 + n));
            }
            CHECK(test::wait_until(
                [&] { return std::ranges::all_of(streams, [](const auto& s) { return s->queued_bytes() == 0; }); }));
            REQUIRE(SDL_GetAudioDeviceFormat(0xFFFFFFFFU, &spec, nullptr));
        }
        return samples_of(file, spec.format);
    };
    const auto at_full = [](const std::vector<float>& s) {
        return std::ranges::count_if(s, [](float v) { return std::abs(v) >= 0.9999F; });
    };
    const std::vector<float> limited = play("one.raw", true);
    REQUIRE(limited.size() > 10000);
    const float peak = std::abs(*std::ranges::max_element(limited, {}, [](float v) { return std::abs(v); }));
    CHECK(peak <= 1.0F);
    CHECK(peak > 0.5F);
    // Classic's way, each for itself, for comparison: the sum is far beyond full scale (or cut off there).
    const std::vector<float> cut = play("each.raw", false);
    REQUIRE(cut.size() > 10000);
    CHECK(at_full(cut) > 5 * (at_full(limited) + 1));
}

TEST_CASE("sound output: a stream alone, its volume and its end, and the connection that ends", "[platform][audio]") {
    const test::SilentDevice device;
    const platform::SoundOutput output;
    const auto music = output.stream();
    const auto effect = output.stream();
    CHECK_FALSE(music->is_clock());
    REQUIRE(music->open({22050, 1}));
    CHECK(music->set_gain(40));
    music->queue(std::vector<std::uint8_t>(22050 * 20, 0x80));
    REQUIRE(effect->open({11025, 2}));
    effect->queue(std::vector<std::uint8_t>(2205, 0x80));
    CHECK(test::wait_until([&] { return effect->queued_bytes() == 0; }));  // it has been played
    CHECK(music->queued_bytes() > 22050 * 10);
    CHECK(test::wait_until([&] { return music->queued_bytes() < 22050 * 20; }));
    effect->close();
    CHECK_FALSE(effect->is_clock());
    CHECK(music->is_clock());
    platform::drop_sound_connection();
    CHECK_FALSE(music->is_clock());
    REQUIRE(music->open({22050, 1}));
    music->queue(std::vector<std::uint8_t>(2205, 0x80));
    CHECK(test::wait_until([&] { return music->queued_bytes() == 0; }));
}

TEST_CASE("sound output: another device is taken while something plays, and one that is missing is the default (#1875)",
          "[platform][audio]") {
    const test::SilentDevice device;
    const std::vector<std::string> names = platform::sound_devices();
    REQUIRE_FALSE(names.empty());
    const platform::SoundOutput output;
    output.choose("no such device");
    const auto music = output.stream();
    CHECK_FALSE(output.lost());
    REQUIRE(music->open({22050, 1}));  // the default
    CHECK_FALSE(output.lost());        // it was never on the chosen one, so nothing is lost when any device goes
    music->queue(std::vector<std::uint8_t>(22050 * 20, 0x80));
    const auto effect = output.stream();
    REQUIRE(effect->open({22050, 1}));
    effect->queue(std::vector<std::uint8_t>(22050, 0x80));
    for (const std::string& name : {names.front(), std::string{}, names.front(), std::string{"gone"}}) {
        CAPTURE(name);
        const std::size_t before = music->queued_bytes();
        output.choose(name);
        output.move();
        CHECK(music->is_clock());
        CHECK(effect->is_clock());
        CHECK_FALSE(output.lost());
        CHECK(music->queued_bytes() > before - 11025);  // nothing is lost
        const std::size_t there = music->queued_bytes();
        CHECK(test::wait_until([&] { return music->queued_bytes() < there; }));  // and it goes on
    }
    CHECK(test::wait_until([&] { return effect->queued_bytes() == 0; }));
    CHECK(music->queued_bytes() > 22050 * 10);
}

TEST_CASE("sound output: a sound with a place reaches the card as loud as it should, at every volume (#1878)",
          "[platform][audio]") {
    const std::filesystem::path library = platform::spatial_library_file(content::executable_dir());
    if (!std::filesystem::exists(library)) {
        SKIP("the library is not beside this program");
    }
    const std::filesystem::path dir = test::unique_root("openmoo2-sound-output-placed");
    std::filesystem::create_directories(dir);
    constexpr float kLoud = 0.1F;  // so quiet that the limiter has nothing to do
    std::vector<float> tone(22050);
    for (std::size_t i = 0; i < tone.size(); ++i) {
        tone[i] = kLoud * static_cast<float>(std::sin(2.0 * std::numbers::pi * 441.0 * static_cast<double>(i) / 22050));
    }
    const audio::EffectPlace place{.across = -100};
    const audio::SideGains want = audio::gains_at(place);
    for (const int percent : {100, 50}) {
        const std::filesystem::path file = dir / std::to_string(percent);
        SDL_AudioSpec spec{};
        {
            const FileDevice device(file);
            REQUIRE(device.there());
            const platform::SoundOutput output(library);
            output.listen(audio::Listening::speakers);
            const auto stream = output.stream();
            CHECK(stream->set_gain(percent));
            REQUIRE(stream->open_at({22050, 1, audio::SampleKind::f32}, place));
            stream->queue({reinterpret_cast<const std::uint8_t*>(tone.data()), tone.size() * sizeof(float)});
            CHECK(test::wait_until([&] { return stream->queued_bytes() == 0; }));
            REQUIRE(SDL_GetAudioDeviceFormat(0xFFFFFFFFU, &spec, nullptr));
        }
        REQUIRE(spec.channels == 2);
        const std::vector<float> mix = samples_of(file, spec.format);
        REQUIRE(mix.size() > 20000);
        // The highest point of each side is that of the tone.
        std::array<float, 2> top{};
        for (std::size_t i = 0; i < mix.size(); ++i) {
            top.at(i % 2) = std::max(top.at(i % 2), mix[i]);
        }
        const float whole = kLoud * static_cast<float>(percent) / 100.0F;
        INFO(percent << " percent: " << top[0] / whole << " and " << top[1] / whole << ", wanted " << want.left
                     << " and " << want.right);
        CHECK(std::abs(top[0] / whole - want.left) < 0.05F);
        CHECK(std::abs(top[1] / whole - want.right) < 0.05F);
    }
}
