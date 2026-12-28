// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sound thread must never wait, so it may not ask for memory (#1878): a program of its own, because its operator
// new counts. On Linux the library of the sounds with a place uses the same one; on Windows only our own part is
// counted.
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <new>
#include <span>
#include <vector>

#include "openmoo2/audio/rear_music.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"

namespace {
std::atomic<int> asked{0};

void* counted(std::size_t size) {
    ++asked;
    if (void* const place = std::malloc(size > 0 ? size : 1)) {  // NOLINT(*-no-malloc)
        return place;
    }
    throw std::bad_alloc();
}
}  // namespace

void* operator new(std::size_t size) {
    return counted(size);
}
void* operator new[](std::size_t size) {
    return counted(size);
}
// The forms that do not throw, too: the memory sanitizer wants new and delete of the same kind.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    ++asked;
    return std::malloc(size > 0 ? size : 1);  // NOLINT(*-no-malloc)
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    ++asked;
    return std::malloc(size > 0 ? size : 1);  // NOLINT(*-no-malloc)
}
void operator delete(void* place, const std::nothrow_t&) noexcept {
    std::free(place);  // NOLINT(*-no-malloc)
}
void operator delete[](void* place, const std::nothrow_t&) noexcept {
    std::free(place);  // NOLINT(*-no-malloc)
}
void operator delete(void* place) noexcept {
    std::free(place);  // NOLINT(*-no-malloc)
}
void operator delete[](void* place) noexcept {
    std::free(place);  // NOLINT(*-no-malloc)
}
void operator delete(void* place, std::size_t) noexcept {
    std::free(place);  // NOLINT(*-no-malloc)
}
void operator delete[](void* place, std::size_t) noexcept {
    std::free(place);  // NOLINT(*-no-malloc)
}

using namespace openmoo2;

TEST_CASE("sound thread: the mix of 32 sounds with a place asks for no memory (#1878)", "[platform][audio]") {
    const std::filesystem::path file = platform::spatial_library_file(content::executable_dir());
    REQUIRE(std::filesystem::exists(file));
    for (const audio::Listening how : {audio::Listening::speakers, audio::Listening::headphones,
                                       audio::Listening::surround_51, audio::Listening::surround_71}) {
        const auto mixer = platform::SpatialMixer::open(file, how);
        REQUIRE(mixer);
        const std::vector<float> sound(22050, 0.25F);
        REQUIRE(mixer->enter(audio::Room::hall, 1.0F));
        std::vector<std::unique_ptr<platform::SpatialMixer::Voice>> voices;
        for (int i = 0; i < 32; ++i) {
            voices.push_back(mixer->voice());
            REQUIRE(voices.back()->play(sound, 22050, {.across = 10 * i - 160, .blast = i % 2 == 0}, 100, i % 3 != 0));
        }
        std::vector<float> out(480 * mixer->channels());
        const int before = asked;
        for (int call = 0; call < 200; ++call) {  // two seconds: the sounds end meanwhile
            mixer->render(out);
        }
        CHECK(asked == before);
        CHECK(voices.front()->left() == 0);
        // And while they are stopped, moved and begun again in between.
        for (int call = 0; call < 50; ++call) {
            REQUIRE(voices[static_cast<std::size_t>(call) % 32]->play(sound, 11025, {.across = call}, 50));
            voices[static_cast<std::size_t>(call + 7) % 32]->stop();
            if (call % 10 == 0) {
                REQUIRE(mixer->enter(call % 20 == 0 ? audio::Room::bridge : audio::Room::hall, 1.0F));
            }
            const int now = asked;
            mixer->render(out);
            CHECK(asked == now);
        }
    }
    CHECK(asked > 0);  // it does count
    // The music from behind.
    audio::RearMusic music;
    const std::vector<float> stereo(960, 0.5F);
    std::vector<float> out(480 * 8);
    const int before = asked;
    music.process(stereo, out, 8);
    CHECK(asked == before);
}
