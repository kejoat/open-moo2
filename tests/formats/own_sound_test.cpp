// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The names of the game's sounds and the look at a stranger's WAV file (#1883). Made-up tones, no game data.
#include "openmoo2/formats/own_sound.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "wav_builder.hpp"

using namespace openmoo2;
using formats::SoundFault;
using test::Tone;
using Bytes = std::vector<std::uint8_t>;

namespace {

auto shape_of(const Bytes& file, bool music = false) {
    return formats::read_sound_shape(formats::MemorySource{"test", file}, music);
}
std::optional<SoundFault> fault_of(const Bytes& file, bool music = false) {
    const auto shape = shape_of(file, music);
    if (shape) {
        return std::nullopt;
    }
    CHECK_FALSE(shape.error().en.empty());
    CHECK_FALSE(shape.error().de.empty());
    return shape.error().fault;
}

}  // namespace

TEST_CASE("own sounds: every name is there once, and can be a file of a mod", "[formats][own]") {
    std::set<std::pair<bool, std::string_view>> names;
    std::set<std::pair<bool, std::uint16_t>> numbers;
    for (const formats::SoundPlace& p : formats::sound_places()) {
        INFO(p.name);
        CHECK(names.insert({p.music, p.name}).second);
        CHECK(numbers.insert({p.music, p.number}).second);
        CHECK(p.name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string_view::npos);
        CHECK_FALSE(p.en.empty());
        CHECK_FALSE(p.de.empty());
        CHECK(formats::sound_place(p.music, p.name) == &p);
        CHECK(formats::sound_place_of_number(p.music, p.number) == &p);
    }
    CHECK(formats::sound_file_name(*formats::sound_place(true, "battle-1")) == "music/battle-1.wav");
    CHECK(formats::sound_file_name(*formats::sound_place(false, "click")) == "sounds/click.wav");
    CHECK(formats::sound_place(true, "click") == nullptr);
    CHECK(formats::sound_place(false, "33") == nullptr);
}

TEST_CASE("own sounds: the page for authors names every one of them", "[formats][own][docs]") {
    std::ifstream in(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "docs" / "modding" / "sounds.md", std::ios::binary);
    const std::string page{std::istreambuf_iterator<char>(in), {}};
    for (const formats::SoundPlace& p : formats::sound_places()) {
        INFO(formats::sound_file_name(p) << ": " << p.en << " / " << p.de);
        const std::string row =
            "| `" + formats::sound_file_name(p) + "` | " + std::string{p.en} + " | " + std::string{p.de} + " |";
        CHECK(page.find(row) != std::string::npos);
    }
}

TEST_CASE("own sounds: 8 and 16 bit, mono and stereo, at the usual rates", "[formats][own]") {
    for (const std::uint32_t rate : {8000U, 11025U, 22050U, 32000U, 44100U, 48000U}) {
        for (const std::uint16_t channels : {std::uint16_t{1}, std::uint16_t{2}}) {
            for (const std::uint16_t bits : {std::uint16_t{8}, std::uint16_t{16}}) {
                const auto shape = shape_of(test::wav({.rate = rate, .channels = channels, .bits = bits}));
                REQUIRE(shape);
                CHECK(shape->rate == rate);
                CHECK(shape->channels == channels);
                CHECK(shape->bits == bits);
                CHECK(shape->data_at == 44);
                CHECK(shape->frames() == (rate + 1) / 2);
            }
        }
    }
}

TEST_CASE("own sounds: other parts of the file and the longer form are read over", "[formats][own]") {
    const Tone t{.channels = 2};
    Bytes chunks;
    test::put_chunk(chunks, "LIST", Bytes(13, 7));  // an odd length: a byte fills it up
    Bytes form = test::wav_form(t, 0xFFFE);
    test::put_le(form, 22, 2);
    test::put_le(form, 16, 2);
    test::put_le(form, 3, 4);
    test::put_le(form, 1, 2);  // PCM, then the rest of the mark
    form.resize(40);
    test::put_chunk(chunks, "fmt ", form);
    test::put_chunk(chunks, "data", test::tone_samples(t));
    test::put_chunk(chunks, "tail", Bytes(5, 1));
    const auto shape = shape_of(test::wav_of(chunks));
    REQUIRE(shape);
    CHECK(shape->channels == 2);
    CHECK(shape->data_at == 12 + 8 + 14 + 8 + 40 + 8);
    CHECK(shape->frames() == 11025);
}

TEST_CASE("own sounds: what the game cannot play has its reason", "[formats][own]") {
    CHECK(fault_of({}) == SoundFault::not_a_sound);
    CHECK(fault_of(Bytes(100, 0)) == SoundFault::not_a_sound);
    CHECK(fault_of({'O', 'g', 'g', 'S', 0, 0, 0, 0, 0, 0, 0, 0, 0}) == SoundFault::cut_off);
    CHECK(fault_of(test::wav({.bits = 24})) == SoundFault::unsupported);
    CHECK(fault_of(test::wav({.channels = 6})) == SoundFault::unsupported);
    CHECK(fault_of(test::wav({.rate = 96000})) == SoundFault::unsupported);
    CHECK(fault_of(test::wav({.rate = 7999})) == SoundFault::unsupported);
    Bytes packed;
    test::put_chunk(packed, "fmt ", test::wav_form({}, 3));  // floating point
    test::put_chunk(packed, "data", Bytes(100));
    CHECK(fault_of(test::wav_of(packed)) == SoundFault::unsupported);
    // Too long, too short.
    CHECK_FALSE(fault_of(test::wav({.rate = 8000, .bits = 8, .seconds = 15.0})));
    CHECK(fault_of(test::wav({.rate = 8000, .bits = 8, .seconds = 15.1})) == SoundFault::too_long);
    const auto says = [](double seconds, bool music) {
        const auto shape = shape_of(test::wav({.rate = 8000, .bits = 8, .seconds = seconds}), music);
        REQUIRE_FALSE(shape);
        return std::pair{shape.error().en, shape.error().de};
    };
    using Said = std::pair<std::string, std::string>;
    // Rounded it would be the limit itself, as if the file were within it (#2475).
    CHECK(says(15.1, false) == Said{"the sound is longer than 15 seconds, more is not allowed here",
                                    "der Ton ist länger als 15 Sekunden, mehr ist hier nicht erlaubt"});
    CHECK(says(600.25, true) == Said{"the sound is longer than 600 seconds, more is not allowed here",
                                     "der Ton ist länger als 600 Sekunden, mehr ist hier nicht erlaubt"});
    CHECK(says(16.0, false) == Said{"the sound lasts 16 seconds, at most 15 are allowed here",
                                    "der Ton dauert 16 Sekunden, erlaubt sind hier höchstens 15"});
    CHECK(says(600.5, true) == Said{"the sound lasts 601 seconds, at most 600 are allowed here",
                                    "der Ton dauert 601 Sekunden, erlaubt sind hier höchstens 600"});
    CHECK_FALSE(fault_of(test::wav({.rate = 8000, .bits = 8, .seconds = 15.1}), true));
    CHECK(fault_of(test::wav({.rate = 8000, .bits = 8, .seconds = 601.0}), true) == SoundFault::too_long);
    CHECK(fault_of(test::wav({.seconds = 0.9}), true) == SoundFault::too_short);
    CHECK(fault_of(test::wav({.seconds = 0.0})) == SoundFault::too_short);
    // A form that contradicts itself, and parts that are missing or in the wrong order.
    Bytes wrong_block = test::wav({});
    wrong_block[32] = 3;
    CHECK(fault_of(wrong_block) == SoundFault::cut_off);
    Bytes no_data;
    test::put_chunk(no_data, "fmt ", test::wav_form({}));
    CHECK(fault_of(test::wav_of(no_data)) == SoundFault::cut_off);
    Bytes other_order;
    test::put_chunk(other_order, "data", Bytes(100));
    test::put_chunk(other_order, "fmt ", test::wav_form({}));
    CHECK(fault_of(test::wav_of(other_order)) == SoundFault::cut_off);
    for (const std::size_t before : {std::size_t{1} << 20, std::size_t{2} << 20}) {  // a picture before the sound
        Bytes late;
        test::put_chunk(late, "fmt ", test::wav_form({}));
        test::put_chunk(late, "LIST", Bytes(before - 100, 1));
        test::put_chunk(late, "data", test::tone_samples({}));
        CHECK(fault_of(test::wav_of(late)).has_value() == (before > formats::kLatestSound));
    }
}

TEST_CASE("own sounds: a file that is cut anywhere is refused, never played in part", "[formats][own]") {
    const Bytes whole = test::wav({.seconds = 0.01});
    REQUIRE_FALSE(fault_of(whole));
    for (std::size_t size = 0; size < whole.size(); ++size) {
        INFO(size);
        CHECK(fault_of({whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size)}));
    }
}

TEST_CASE("own sounds: a part of a file gives its bytes and none beside them", "[formats][own]") {
    const auto whole = std::make_shared<formats::MemorySource>("test", Bytes{0, 1, 2, 3, 4, 5, 6, 7});
    const formats::PartSource part{whole, 2, 4};
    Bytes out(4);
    CHECK_FALSE(part.read(0, out));
    CHECK(out == Bytes{2, 3, 4, 5});
    CHECK(part.read(1, out));
    CHECK(part.read(5, {}));
}
