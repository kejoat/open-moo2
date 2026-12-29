// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The echo of rooms (#1880), as samples in memory or in a file. Nothing is heard.
#include "openmoo2/audio/room.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "file_device.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"
#include "silent_device.hpp"
#include "tone_bands.hpp"

using namespace openmoo2;
using audio::Listening;
using audio::Room;
using platform::SpatialMixer;

namespace {

constexpr std::array kEveryWay{Listening::speakers, Listening::headphones, Listening::surround_51,
                               Listening::surround_71};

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

std::vector<float> noise(std::size_t samples) {
    std::minstd_rand random(7);
    std::vector<float> out(samples);
    for (float& s : out) {
        s = 0.25F * (static_cast<float>(random() % 2001U) / 1000.0F - 1.0F);
    }
    return out;
}

std::vector<float> rendered(SpatialMixer& mixer, std::size_t frames) {
    std::vector<float> out(frames * mixer.channels());
    for (std::size_t at = 0; at < frames; at += 480) {
        mixer.render(
            std::span{out}.subspan(at * mixer.channels(), std::min<std::size_t>(480, frames - at) * mixer.channels()));
    }
    return out;
}

double strength(std::span<const float> mix) {
    double sum = 0.0;
    for (const float s : mix) {
        sum += double{s} * s;
    }
    return std::sqrt(sum / static_cast<double>(mix.size()));
}

// How loud it is a while after the end of a noise of 0.2 seconds: at 0.05, 0.5, 1 and 5 seconds, as a part of the
// noise.
std::array<double, 4> dies_away(SpatialMixer& mixer, Room room, float strong, bool in_room = true) {
    REQUIRE(mixer.enter(room, strong));
    const auto voice = mixer.voice();
    REQUIRE(voice->play(noise(9600), SpatialMixer::kRate, {}, 100, in_room));
    const double loud = strength(rendered(mixer, 9600));
    std::array<double, 4> out{};
    std::size_t now = 0;
    constexpr std::array<std::size_t, 4> kAt{2400, 24000, 48000, 240000};
    for (std::size_t i = 0; i < kAt.size(); ++i) {
        static_cast<void>(rendered(mixer, kAt.at(i) - now));
        out.at(i) = strength(rendered(mixer, 4800)) / loud;
        now = kAt.at(i) + 4800;
    }
    CHECK(voice->left() == 0);  // the sound itself is over, its voice free
    return out;
}

}  // namespace

TEST_CASE("rooms: which screen is which room, and what sounds in it (#1880)", "[audio]") {
    using audio::SoundGroup;
    for (const char* const name :
         {"council", "audience", "invader-room", "room-council", "room-audience", "room-invaders"}) {
        CHECK(audio::room_of_screen(name) == Room::hall);
    }
    for (const char* const name : {"ground-combat", "landing"}) {
        CHECK(audio::room_of_screen(name) == Room::planet);
    }
    for (const char* const name : {"tactical", "galaxy-map", "main-menu", "colonies-list", "room-news"}) {
        CHECK(audio::room_of_screen(name) == Room::bridge);
    }
    for (const char* const name : {"video", "event-clip"}) {
        CHECK(audio::room_of_screen(name) == Room::none);
    }
    CHECK_FALSE(audio::room_of_screen("notice-box"));
    for (const Room room : {Room::none, Room::bridge, Room::hall, Room::planet}) {
        CHECK(audio::echoes(room, SoundGroup::effects) == (room != Room::none));
        CHECK(audio::echoes(room, SoundGroup::clicks) == (room == Room::hall));
        CHECK_FALSE(audio::echoes(room, SoundGroup::music));
        CHECK_FALSE(audio::echoes(room, SoundGroup::films));
        CHECK(audio::shape_of(room, 0.0F).gain == 0.0F);
        CHECK((audio::shape_of(room, 1.0F).gain > audio::shape_of(room, 0.4F).gain) == (room != Room::none));
    }
}

TEST_CASE("rooms: the bridge is short, the hall long, a planet faint, and each ends (#1880)", "[platform][audio]") {
    for (const Listening how : kEveryWay) {
        const auto mixer = mixer_or_skip(how);
        REQUIRE(mixer->has_rooms());
        const auto dry = dies_away(*mixer, Room::none, 1.0F);
        const auto bridge = dies_away(*mixer, Room::bridge, 1.0F);
        const auto hall = dies_away(*mixer, Room::hall, 1.0F);
        const auto subtle = dies_away(*mixer, Room::hall, 0.4F);
        const auto planet = dies_away(*mixer, Room::planet, 1.0F);
        const auto outside = dies_away(*mixer, Room::hall, 1.0F, false);
        INFO(
            std::format("way {}: bridge {:.4f} {:.4f} {:.4f}, hall {:.4f} {:.4f} {:.4f}, subtle {:.4f}, planet {:.4f} "
                        "{:.4f} {:.4f}",
                        static_cast<int>(how), bridge[0], bridge[1], bridge[2], hall[0], hall[1], hall[2], subtle[0],
                        planet[0], planet[1], planet[2]));
        CHECK(dry[0] < 1e-6);
        CHECK(outside[0] < 1e-6);  // a sound that wants no echo has none
        CHECK(bridge[0] > 0.02);
        CHECK(bridge[1] < 0.1 * bridge[0]);
        CHECK(hall[0] > 0.05);
        CHECK(hall[0] < 0.5);
        CHECK(hall[2] > 0.002);
        CHECK(hall[2] > 10.0 * bridge[2]);
        CHECK(hall[2] < 0.3 * hall[0]);
        CHECK(std::abs(subtle[0] / hall[0] - 0.4) < 0.05);
        CHECK(planet[0] > 0.005);
        CHECK(planet[0] < 0.7 * hall[0]);
        for (const auto& room : {bridge, hall, planet}) {
            CHECK(room[3] < 1e-4);
        }
    }
}

TEST_CASE("rooms: the echo makes neither side louder than the other (#2294)", "[platform][audio]") {
    // Sounds of a battle, as many from the left as from the right: what the echo does to each side.
    const auto sides = [](SpatialMixer& mixer, Room room) {
        REQUIRE(mixer.enter(room, 1.0F));
        std::array<std::array<double, 5>, 2> sum{};
        for (const int across : {-60, 0, 60}) {
            const auto voice = mixer.voice();
            REQUIRE(voice->play(test::battle_noise(96000), SpatialMixer::kRate, {.across = across}, 100, true));
            const std::vector<float> mix = rendered(mixer, 240000);  // with the end of the echo
            for (std::size_t side = 0; side < 2; ++side) {
                const auto more = test::energies(mix, mixer.channels(), side);
                for (std::size_t b = 0; b < more.size(); ++b) {
                    sum.at(side).at(b) += more.at(b);
                }
            }
        }
        return sum;
    };
    for (const Listening how : kEveryWay) {
        const auto mixer = mixer_or_skip(how);
        const auto dry = sides(*mixer, Room::none);
        for (const Room room : {Room::bridge, Room::hall, Room::planet}) {
            const auto wet = sides(*mixer, room);
            std::array<double, 5> leans{};  // to the right, in dB
            for (std::size_t b = 0; b < leans.size(); ++b) {
                leans.at(b) = 10.0 * std::log10(wet[1].at(b) / dry[1].at(b) * dry[0].at(b) / wet[0].at(b));
            }
            INFO(std::format("way {}, room {}: {:.2f} dB to the right; by tone {:.2f} {:.2f} {:.2f} {:.2f}",
                             static_cast<int>(how), static_cast<int>(room), leans[0], leans[1], leans[2], leans[3],
                             leans[4]));
            CHECK(std::abs(leans[0]) < 0.2);
            CHECK(std::abs(leans[1]) < 0.3);  // it was 1.2 on the bridge
            CHECK(std::abs(leans[2]) < 0.5);
        }
    }
}

TEST_CASE("rooms: only the echo of a sound that is played elsewhere (#1880)", "[platform][audio]") {
    for (const Listening how : kEveryWay) {
        const auto mixer = mixer_or_skip(how);
        const auto voice = mixer->voice();
        REQUIRE(voice->play_echo(noise(9600), SpatialMixer::kRate, 100));  // no room yet
        CHECK(strength(rendered(*mixer, 9600)) < 1e-6);
        REQUIRE(mixer->enter(Room::hall, 1.0F));
        REQUIRE(voice->play_echo(noise(9600), SpatialMixer::kRate, 100));
        CHECK(strength(rendered(*mixer, 480)) < 0.001);  // the first wall comes after 22 milliseconds
        static_cast<void>(rendered(*mixer, 4800));
        const double loud = strength(rendered(*mixer, 4320));
        CHECK(loud > 0.005);
        // The voice is good for a sound of its own afterwards.
        REQUIRE(voice->play(noise(9600), SpatialMixer::kRate, {}, 100));
        static_cast<void>(rendered(*mixer, 480));
        CHECK(strength(rendered(*mixer, 4800)) > 3.0 * loud);
    }
}

TEST_CASE("rooms: from one room to the next, and to another way to listen, nothing cracks (#1880)",
          "[platform][audio]") {
    std::vector<float> tone(std::size_t{48000} * 30);
    for (std::size_t i = 0; i < tone.size(); ++i) {
        tone[i] = 0.25F * static_cast<float>(std::sin(2.0 * std::numbers::pi * 200.0 * static_cast<double>(i) / 48000));
    }
    for (const Listening how : kEveryWay) {
        const auto mixer = mixer_or_skip(how);
        CAPTURE(static_cast<int>(how));
        const std::size_t channels = mixer->channels();
        REQUIRE(mixer->enter(Room::bridge, 1.0F));
        const auto voice = mixer->voice();
        REQUIRE(voice->play(tone, SpatialMixer::kRate, {.across = -40}, 100, true));
        static_cast<void>(rendered(*mixer, 48000));
        // How sharp the sharpest bend is: next to nothing for a low tone and its echo, however loud, and much for a
        // crack.
        const auto sharpest = [&](std::span<const float> mix) {
            float most = 0.0F;
            for (std::size_t i = 3 * channels; i < mix.size(); ++i) {
                most = std::max(most, std::abs(mix[i] - 3.0F * mix[i - channels] + 3.0F * mix[i - 2 * channels] -
                                               mix[i - 3 * channels]));
            }
            return most;
        };
        const auto next = mixer->voice();
        std::vector<float> burst(tone.begin(), tone.begin() + 480);  // it begins and ends softly
        for (std::size_t i = 0; i < burst.size(); ++i) {
            const double swell = std::sin(std::numbers::pi * static_cast<double>(i) / 480.0);
            burst[i] *= static_cast<float>(swell * swell);
        }
        std::vector<float> mix;
        const auto more = [&](std::size_t frames) {
            const std::vector<float> now = rendered(*mixer, frames);
            mix.insert(mix.end(), now.begin(), now.end());
        };
        more(4800);
        // Also while the echo before has hardly begun. The next sound begins in silence, in the new room.
        for (const std::size_t wait : {std::size_t{24000}, std::size_t{960}}) {
            for (const auto& [room, strong] : {std::pair{Room::hall, 1.0F},
                                               {Room::planet, 1.0F},
                                               {Room::none, 0.0F},
                                               {Room::hall, 0.4F},
                                               {Room::hall, 1.0F},
                                               {Room::bridge, 1.0F}}) {
                REQUIRE(mixer->enter(room, strong));
                REQUIRE(next->play(burst, SpatialMixer::kRate, {}, 100, true));
                more(wait);
            }
        }
        mixer->enter(Room::none, 0.0F);
        more(9600);
        INFO("sharpest " << sharpest(mix));
        CHECK(sharpest(mix) < 0.001F);  // it was 0.057 with one echo for all rooms
    }
    // The room stays when the way to listen changes.
    const auto mixer = mixer_or_skip(Listening::speakers);
    REQUIRE(mixer->enter(Room::hall, 1.0F));
    for (const Listening how : kEveryWay) {
        REQUIRE(mixer->listen(how));
        const auto voice = mixer->voice();
        REQUIRE(voice->play(noise(4800), SpatialMixer::kRate, {}, 100, true));
        static_cast<void>(rendered(*mixer, 9600));
        CHECK(strength(rendered(*mixer, 4800)) > 0.002);
    }
}

TEST_CASE("rooms: a click on the card is as loud as before, and the hall answers (#1880)", "[platform][audio]") {
    if (!std::filesystem::exists(library())) {
        SKIP("the library is not beside this program");
    }
    const std::filesystem::path dir = test::unique_root("openmoo2-rooms");
    std::filesystem::create_directories(dir);
    std::vector<std::uint8_t> click(2205);  // a tenth of a second
    for (std::size_t i = 0; i < click.size(); ++i) {
        click[i] = static_cast<std::uint8_t>(std::lround(128.0 + 40.0 * std::sin(0.1 * static_cast<double>(i))));
    }
    int number = 0;
    struct Heard {
        float top = 0.0F;    // of the whole
        double after = 0.0;  // what comes 0.15 to 0.25 seconds after the first sample
    };
    const auto card = [&](float strong, bool wanted, bool music, const std::filesystem::path& from) {
        const std::filesystem::path file = dir / std::to_string(++number);
        SDL_AudioSpec spec{};
        {
            const test::FileDevice device(file);
            REQUIRE(device.there());
            const platform::SoundOutput output(from);
            output.room(Room::hall, strong);
            CHECK(output.has_rooms() == !from.empty());
            const auto stream = music ? output.music_stream() : output.stream();
            stream->echo(wanted);
            CHECK(stream->set_gain(50));
            REQUIRE(stream->open({22050, 1}));
            stream->queue(click);
            CHECK(test::wait_until([&] { return stream->queued_bytes() == 0; }));
            CHECK(stream->is_clock());
            const auto silence = output.stream();  // half a second more
            REQUIRE(silence->open({22050, 1}));
            silence->queue(std::vector<std::uint8_t>(11025, 0x80));
            CHECK(test::wait_until([&] { return silence->queued_bytes() == 0; }));
            REQUIRE(SDL_GetAudioDeviceFormat(0xFFFFFFFFU, &spec, nullptr));
        }
        const std::vector<float> mix = test::samples_of(file, spec.format);
        const auto first = static_cast<std::size_t>(
            std::ranges::find_if(mix, [](float s) { return std::abs(s) > 0.01F; }) - mix.begin());
        const std::size_t second = static_cast<std::size_t>(spec.freq) * 2;
        REQUIRE(mix.size() > first + second / 4);
        return Heard{.top = std::abs(*std::ranges::max_element(mix, {}, [](float s) { return std::abs(s); })),
                     .after = strength(std::span{mix}.subspan(first + second * 15 / 100, second / 10))};
    };
    const Heard plain = card(0.0F, true, false, library());
    CHECK(std::abs(plain.top - 0.156F) < 0.005F);
    CHECK(plain.after < 1e-4);
    const Heard full = card(1.0F, true, false, library());
    CHECK(full.after > 0.001);
    CHECK(full.top < 1.4F * plain.top);  // the echo comes on top
    CHECK(card(0.4F, true, false, library()).after < 0.6 * full.after);
    CHECK(card(1.0F, false, false, library()).after < 1e-4);  // a film, or a click on the bridge
    const Heard without = card(1.0F, true, false, {});        // no library: the sound as it was
    CHECK(without.after < 1e-4);
    CHECK(without.top == plain.top);
}

TEST_CASE("rooms: the time of one call with 32 sounds in the hall", "[.measure-spatial]") {
    using Clock = std::chrono::steady_clock;
    const std::vector<float> sound = noise(std::size_t{22050} * 60);
    std::string said;
    for (const Listening how : kEveryWay) {
        const auto mixer = mixer_or_skip(how);
        REQUIRE(mixer->enter(Room::hall, 1.0F));
        for (const int count : {0, 32}) {
            std::vector<std::unique_ptr<SpatialMixer::Voice>> voices;
            for (int i = 0; i < count; ++i) {
                voices.push_back(mixer->voice());
                REQUIRE(voices.back()->play(sound, 22050, {.across = 12 * i - 190, .blast = true}, 100, true));
            }
            std::vector<double> times;
            std::vector<float> out(480 * mixer->channels());
            for (int i = 0; i < 2000; ++i) {
                if (i % 100 == 0) {  // from room to room, both count then
                    REQUIRE(mixer->enter(i % 200 == 0 ? Room::hall : Room::bridge, 1.0F));
                }
                const auto begin = Clock::now();
                mixer->render(out);
                times.push_back(static_cast<double>(std::chrono::nanoseconds(Clock::now() - begin).count()) / 1000.0);
            }
            std::ranges::sort(times);
            said += std::format("\nway {}, {} sounds, 10 ms: middle {:.1f} us, 99 of 100 below {:.1f} us",
                                static_cast<int>(how), count, times[1000], times[1980]);
        }
    }
    WARN(said);
}
