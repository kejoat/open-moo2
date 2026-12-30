// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own music and sounds that are FLAC (#2091): the look at the head, the samples, and what happens to files that lie,
// are cut or damaged. Made-up tones, no game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "flac_builder.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/sound_decoder.hpp"

using namespace openmoo2;
using formats::SoundFault;
using test::Flac;
using test::FlacWay;
using Bytes = std::vector<std::uint8_t>;

namespace {

struct Decoded {
    std::vector<float> samples{};
    std::optional<SoundFault> fault{};
    std::string en{}, de{};  // its sentence
};

// Everything out of a file; the fault of its head or of the way through it.
Decoded decoded(const Bytes& bytes, bool music = false) {
    Decoded out;
    const auto file = std::make_shared<formats::MemorySource>("test", bytes);
    const auto shape = formats::read_sound_shape(*file, music);
    const auto keep = [&out](const formats::SoundProblem& p) {
        CHECK_FALSE(p.en.empty());
        CHECK_FALSE(p.de.empty());
        out.fault = p.fault;
        out.en = p.en;
        out.de = p.de;
    };
    if (!shape) {
        keep(shape.error());
        return out;
    }
    const auto decoder = formats::open_sound_decoder(file, *shape, music);
    REQUIRE(decoder);
    for (;;) {
        const std::size_t before = out.samples.size();
        const auto got = decoder->next(out.samples);
        if (!got) {
            CHECK(out.samples.size() == before);
            keep(got.error());
            break;
        }
        CHECK(out.samples.size() == before + *got * shape->channels);
        if (*got == 0) {
            break;
        }
    }
    CHECK(decoder->frames() * shape->channels >= out.samples.size());
    return out;
}

// The file with other things before the sound: every kind of part there is, and marks of other programs.
Bytes with_parts(const Flac& f, const Bytes& picture, bool notes_in_front) {
    Bytes out;
    if (notes_in_front) {
        test::put_text(out, "ID3");
        out.insert(out.end(), {4, 0, 0, 0, 0, 1, 2});  // 130 bytes
        out.resize(out.size() + 130, 0xFF);
    }
    test::put_text(out, "fLaC");
    test::put_flac_part(out, 0, test::flac_form(f, test::flac_samples(f.tone).size()), false);
    test::put_flac_part(out, 3, Bytes(18, 0xFF), false);
    test::put_flac_part(out, 4, Bytes(40, 0xFF), false);  // notes that say nonsense about their length
    test::put_flac_part(out, 6, picture, false);
    test::put_flac_part(out, 1, Bytes(50, 0), true);
    const Bytes blocks = test::flac_blocks(f);
    out.insert(out.end(), blocks.begin(), blocks.end());
    return out;
}

}  // namespace

TEST_CASE("own sounds: every sample of a FLAC file comes out, however it is packed", "[formats][own][flac]") {
    for (const FlacWay way : {FlacWay::verbatim, FlacWay::fixed, FlacWay::predicted}) {
        for (const std::uint16_t bits :
             {std::uint16_t{8}, std::uint16_t{12}, std::uint16_t{16}, std::uint16_t{20}, std::uint16_t{24}}) {
            for (const int form : {0, 1, 2}) {  // mono, stereo, stereo with the difference
                const Flac f{.tone = {.rate = 44100,
                                      .channels = static_cast<std::uint16_t>(form == 0 ? 1 : 2),
                                      .bits = bits,
                                      .seconds = 0.1},
                             .way = way,
                             .side = form == 2};
                CAPTURE(static_cast<int>(way), bits, form);
                const Decoded got = decoded(test::flac(f));
                CHECK_FALSE(got.fault);
                REQUIRE(got.samples.size() == std::size_t{4410} * f.tone.channels);
                for (std::uint16_t c = 0; c < f.tone.channels; ++c) {
                    const auto wanted = test::flac_samples(f.tone, c);
                    std::size_t wrong = 0;
                    for (std::size_t n = 0; n < wanted.size(); ++n) {
                        const float full = static_cast<float>(1 << (bits - 1));
                        const float sample = static_cast<float>(wanted[n]) / full;
                        wrong += got.samples[n * f.tone.channels + c] == sample ? std::size_t{0} : std::size_t{1};
                    }
                    CHECK(wrong == 0);
                }
            }
        }
    }
}

TEST_CASE("own sounds: the head of a FLAC file says what it is", "[formats][own][flac]") {
    const auto shape_of = [](const Bytes& b, bool music = false) {
        return formats::read_sound_shape(formats::MemorySource{"test", b}, music);
    };
    const auto shape = shape_of(test::flac({.tone = {.rate = 48000, .channels = 2, .bits = 24}}));
    REQUIRE(shape);
    CHECK(shape->kind == formats::SoundKind::flac);
    CHECK(shape->rate == 48000);
    CHECK(shape->channels == 2);
    CHECK(shape->bits == 24);
    CHECK(shape->data_at == 42);
    CHECK(shape->frames() == 24000);
    const auto open_end = shape_of(test::flac({.says_length = false}));
    REQUIRE(open_end);
    CHECK(open_end->frames() == 0);
    // Outside of the limits, each with its reason.
    const auto fault = [&](const Flac& f, bool music = false) {
        const auto s = shape_of(test::flac(f), music);
        return s ? std::nullopt : std::optional{s.error().fault};
    };
    CHECK(fault({.tone = {.rate = 96000}}) == SoundFault::unsupported);
    CHECK(fault({.tone = {.rate = 7999}}) == SoundFault::unsupported);
    CHECK(fault({.tone = {.channels = 6}}) == SoundFault::unsupported);
    CHECK(fault({.tone = {.bits = 7}}) == SoundFault::unsupported);
    CHECK(fault({.tone = {.rate = 8000, .bits = 8, .seconds = 15.1}}) == SoundFault::too_long);
    CHECK_FALSE(fault({.tone = {.rate = 8000, .bits = 8, .seconds = 15.1}}, true));
    CHECK(fault({.tone = {.seconds = 0.9}}, true) == SoundFault::too_short);
}

TEST_CASE("own sounds: pictures and notes in a FLAC file are stepped over", "[formats][own][flac]") {
    const Flac f{.tone = {.seconds = 0.05}};
    const Decoded plain = decoded(test::flac(f));
    for (const bool notes_in_front : {false, true}) {
        const Decoded got = decoded(with_parts(f, Bytes(100'000, 0xFF), notes_in_front));
        CHECK_FALSE(got.fault);
        CHECK(got.samples == plain.samples);
    }
    CHECK(decoded(with_parts(f, Bytes(formats::kLatestSound, 1), false)).fault == SoundFault::unsupported);
    // Notes of an MP3 file, and then something else.
    Bytes other;
    test::put_text(other, "ID3");
    other.resize(500, 0);
    CHECK(decoded(other).fault == SoundFault::not_a_sound);
    other[6] = 0x7F;  // 256 MB of notes
    CHECK(decoded(other).fault == SoundFault::unsupported);
}

TEST_CASE("own sounds: a FLAC file that lies about its length is refused while it is read", "[formats][own][flac]") {
    const Flac f{.tone = {.rate = 8000, .bits = 8, .seconds = 1.0}};
    const auto lies = [&](std::uint64_t frames, const Flac& real) {
        Bytes out;
        test::put_text(out, "fLaC");
        test::put_flac_part(out, 0, test::flac_form(f, frames), true);
        const Bytes blocks = test::flac_blocks(real);
        out.insert(out.end(), blocks.begin(), blocks.end());
        return out;
    };
    CHECK_FALSE(decoded(lies(8000, f)).fault);
    CHECK(decoded(lies(8001, f)).fault == SoundFault::cut_off);
    CHECK(decoded(lies(7999, f)).fault == SoundFault::cut_off);
    // It says nothing, and goes on for longer than a sound may.
    Flac longer = f;
    longer.tone.seconds = 15.0;
    CHECK_FALSE(decoded(lies(0, longer)).fault);
    longer.tone.seconds = 16.0;
    const Decoded got = decoded(lies(0, longer));
    CHECK(got.fault == SoundFault::too_long);
    CHECK(got.en == "the sound is longer than 15 seconds, more is not allowed here");  // it says no length (#2475)
    CHECK(got.de == "der Ton ist länger als 15 Sekunden, mehr ist hier nicht erlaubt");
    CHECK(got.samples.size() <= 15U * 8000U);
    CHECK_FALSE(decoded(lies(0, longer), true).fault);
    Flac shorter = f;
    shorter.tone.seconds = 0.5;
    CHECK(decoded(lies(0, shorter), true).fault == SoundFault::too_short);
    CHECK(decoded(lies(0, {.tone = {.seconds = 0.0}})).fault == SoundFault::too_short);
    // Silence packs to almost nothing: ten minutes in a few kilobytes, and more of it than allowed.
    Flac silence{.tone = {.rate = 8000, .channels = 2, .seconds = 601.0, .strength = 0.0}, .block = 65535};
    CHECK(test::flac(silence).size() < 20'000);
    CHECK(decoded(test::flac(silence), true).fault == SoundFault::too_long);
    silence.says_length = false;
    CHECK(decoded(test::flac(silence), true).fault == SoundFault::too_long);
}

TEST_CASE("own sounds: the form of a FLAC file does not change on its way", "[formats][own][flac]") {
    const Flac one{.tone = {.rate = 44100, .channels = 1, .bits = 16, .seconds = 0.02}};  // one block
    for (const auto& [channels, bits] : {std::pair{2, 16}, std::pair{1, 24}, std::pair{8, 16}}) {
        CAPTURE(channels, bits);
        // Blocks that say their form themselves: the bits and the channels of another file.
        Flac other = one;
        other.tone.channels = static_cast<std::uint16_t>(channels);
        other.tone.bits = static_cast<std::uint16_t>(bits);
        Bytes blocks = test::flac_blocks(other);
        Bytes file = test::flac(one);
        file.resize(42);
        // The block with its own form in its head, and both check sums again.
        blocks[3] = static_cast<std::uint8_t>((channels - 1) << 4 | (bits == 24 ? 6 : 4) << 1);
        blocks[7] = test::flac_crc8(std::span{blocks}.first(7));
        const unsigned sum = test::flac_crc16(std::span{blocks}.first(blocks.size() - 2));
        blocks[blocks.size() - 2] = static_cast<std::uint8_t>(sum >> 8);
        blocks[blocks.size() - 1] = static_cast<std::uint8_t>(sum & 0xFF);
        file.insert(file.end(), blocks.begin(), blocks.end());
        CHECK(decoded(file).fault == SoundFault::cut_off);
    }
}

TEST_CASE("own sounds: a FLAC file that is cut or damaged anywhere is refused", "[formats][own][flac]") {
    for (const bool says_length : {true, false}) {
        for (const FlacWay way : {FlacWay::verbatim, FlacWay::fixed, FlacWay::predicted}) {
            const Flac f{
                .tone = {.channels = 2, .seconds = 0.02}, .way = way, .block = 100, .says_length = says_length};
            const Bytes whole = test::flac(f);
            REQUIRE_FALSE(decoded(whole).fault);
            std::size_t whole_ones = 0;
            for (std::size_t size = 0; size < whole.size(); ++size) {
                const auto cut = decoded({whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size)});
                whole_ones += cut.fault ? std::size_t{0} : std::size_t{1};
            }
            // Only one that does not say its length can be cut between two blocks without anybody seeing it.
            CHECK(whole_ones == (says_length ? 0 : 4));
            // One bit is another one. The check sums see it in the blocks; in the head it may be another speed.
            for (std::size_t at = 42; at < whole.size(); ++at) {
                Bytes bad = whole;
                bad[at] = static_cast<std::uint8_t>(bad[at] ^ (1U << (at % 8)));
                const Decoded got = decoded(bad);
                INFO("byte " << at << " of " << whole.size());
                CHECK(got.fault);
            }
        }
    }
}

TEST_CASE("own sounds: what stands behind the sound of a FLAC file does not matter", "[formats][own][flac]") {
    const Flac f{.tone = {.seconds = 0.1}};
    Bytes file = test::flac(f);
    const Decoded plain = decoded(file);
    file.resize(file.size() + 128, 'T');  // notes at the end, as some programs write them
    const Decoded got = decoded(file);
    CHECK_FALSE(got.fault);
    CHECK(got.samples == plain.samples);
}

TEST_CASE("own sounds: the work of one step in a FLAC file is limited", "[formats][own][flac]") {
    for (const bool wrong_sums : {false, true}) {
        CAPTURE(wrong_sums);
        const Bytes bytes = test::flac({.tone = {.seconds = 0.2}, .block = 16, .wrong_sums = wrong_sums});
        const auto file = std::make_shared<formats::MemorySource>("test", bytes);
        const auto shape = formats::read_sound_shape(*file, false);
        REQUIRE(shape);
        const auto decoder = formats::open_sound_decoder(file, *shape, false);
        std::vector<float> out;
        std::uint64_t steps = 0;
        for (;;) {
            const std::uint64_t before = decoder->begun();
            const auto got = decoder->next(out);
            CHECK(decoder->begun() - before <= 2);  // not all that lie in the piece of the file that was read
            if (!got || *got == 0) {
                CHECK(got.has_value() != wrong_sums);
                break;
            }
            ++steps;
        }
        CHECK(steps == (wrong_sums ? 0 : 276));
    }
}
