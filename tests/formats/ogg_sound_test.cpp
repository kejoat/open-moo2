// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own music and sounds that are OGG (#2123): the samples, the pages, and what happens to files that are cut, damaged or
// do not mean well. The files lie ready-made in tests/fuzz/sound-seeds: tones of our own, no game data.
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "../../src/formats/src/vorbis_reader.h"
#include "ogg_pages.hpp"
#include "openmoo2/formats/own_sound.hpp"
#include "openmoo2/formats/sound_decoder.hpp"

using namespace openmoo2;
using Catch::Approx;
using formats::SoundFault;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes seed(const std::string& name) {
    const auto path =
        std::filesystem::path(OPENMOO2_SOURCE_DIR) / "tests" / "fuzz" / "sound-seeds" / ("ogg-" + name + ".seed");
    std::ifstream in(path, std::ios::binary);
    Bytes out{std::istreambuf_iterator<char>(in), {}};
    INFO(path.string());
    REQUIRE_FALSE(out.empty());
    return out;
}

struct Decoded {
    formats::SoundShape shape{};
    std::vector<float> samples{};
    std::optional<SoundFault> fault{};
    std::string en{}, de{};  // its sentence
};

// Everything out of a file; the fault of its head or of the way through it.
Decoded decoded(const Bytes& bytes, bool music = false) {
    Decoded out;
    const auto file = std::make_shared<formats::MemorySource>("test", bytes);
    const auto keep = [&out](const formats::SoundProblem& p) {
        CHECK_FALSE(p.en.empty());
        CHECK_FALSE(p.de.empty());
        out.fault = p.fault;
        out.en = p.en;
        out.de = p.de;
    };
    const auto shape = formats::read_sound_shape(*file, music);
    if (!shape) {
        keep(shape.error());
        return out;
    }
    out.shape = *shape;
    const auto decoder = formats::open_sound_decoder(file, *shape, music);
    REQUIRE(decoder);
    for (;;) {
        const auto got = decoder->next(out.samples);
        if (!got) {
            keep(got.error());
            break;
        }
        if (*got == 0) {
            break;
        }
    }
    return out;
}

// The two packets the reader begins with, and how it answers.
struct Begun {
    int answer = 0;
    std::size_t most = 0;  // memory it ever had
};
Begun begun(const Bytes& file) {
    const auto packets = test::ogg_packets(test::ogg_pages(file));
    REQUIRE(packets.size() > 3);
    openmoo2_vorbis* const reader = openmoo2_vorbis_new();
    REQUIRE(reader != nullptr);
    const Bytes &form = packets[0], &setup = packets[2];
    Begun out;
    out.answer = openmoo2_vorbis_begin(reader, form.data(), form.size(), setup.data(), setup.size());
    static_cast<void>(openmoo2_vorbis_memory(reader, &out.most));
    openmoo2_vorbis_delete(reader);
    return out;
}

}  // namespace

TEST_CASE("own sounds: the tone in an OGG file comes out", "[formats][own][ogg]") {
    struct Tone {
        const char* name;
        std::uint32_t rate;
        std::uint16_t channels;
        double seconds;
    };
    for (const Tone& t : {Tone{"tone-mono", 8000, 1, 0.5}, Tone{"tone", 44100, 2, 1.5}}) {
        CAPTURE(t.name);
        const Decoded got = decoded(seed(t.name));
        CHECK_FALSE(got.fault);
        CHECK(got.shape.kind == formats::SoundKind::ogg);
        CHECK(got.shape.rate == t.rate);
        CHECK(got.shape.channels == t.channels);
        CHECK(got.shape.frames() == 0);  // its head does not say
        const auto frames = static_cast<std::size_t>(std::lround(t.seconds * t.rate));
        REQUIRE(got.samples.size() == frames * t.channels);
        // A tone of 441 Hz, half as strong as can be, in the second channel a quarter; its packing loses a little.
        for (std::uint16_t c = 0; c < t.channels; ++c) {
            double off = 0.0;
            for (std::size_t n = 0; n < frames; ++n) {
                const double wave =
                    0.5 / (c + 1) * std::sin(2.0 * std::numbers::pi * 441.0 * static_cast<double>(n) / t.rate);
                const double d = got.samples[n * t.channels + c] - wave;
                off += d * d;
            }
            CHECK(std::sqrt(off / static_cast<double>(frames)) < 0.02);
        }
    }
    const Decoded noise = decoded(seed("noise"));
    CHECK_FALSE(noise.fault);
    CHECK(noise.samples.size() == std::size_t{2} * 8820);
    CHECK(std::ranges::all_of(noise.samples, [](float s) { return s >= -1.0F && s <= 1.0F; }));
}

TEST_CASE("own sounds: every way an OGG file packs its samples is read", "[formats][own][ogg]") {
    for (const char* name : {"kind0", "kind1", "kind2", "order", "holes", "old-floor"}) {
        CAPTURE(name);
        const Decoded got = decoded(seed(name));
        CHECK_FALSE(got.fault);
        CHECK(got.samples.size() % 128 == 0);
        CHECK(std::ranges::any_of(got.samples, [](float s) { return std::abs(s) > 0.0001F; }));
        // The same once more: nothing depends on what lay in the memory before.
        CHECK(decoded(seed(name)).samples == got.samples);
    }
    // The same samples through two kinds of lists.
    CHECK(decoded(seed("order")).samples == decoded(seed("kind1-mono")).samples);
}

TEST_CASE("own sounds: OGG files that do not mean well are refused", "[formats][own][ogg]") {
    for (const char* name : {"bad-a1", "bad-a2", "bad-a3", "bad-a4", "bad-b1", "bad-b2", "bad-b3"}) {
        CAPTURE(name);
        CHECK(decoded(seed(name)).fault == SoundFault::cut_off);
        CHECK(begun(seed(name)).answer == OPENMOO2_VORBIS_DAMAGED);
    }
    CHECK_FALSE(decoded(seed("b0")).fault);  // just inside
    // Those that ask for more than they need are refused before anything of it is built.
    for (const char* name : {"bad-c1", "bad-c2", "bad-c3"}) {
        CAPTURE(name);
        CHECK(decoded(seed(name)).fault == SoundFault::unsupported);
        const Begun b = begun(seed(name));
        CHECK(b.answer == OPENMOO2_VORBIS_TOO_LARGE);
        CHECK(b.most < std::size_t{1} << 20);
    }
    // What an ordinary file needs is far below the limits.
    for (const char* name : {"tone", "noise", "tone-mono"}) {
        CAPTURE(name);
        const Begun b = begun(seed(name));
        CHECK(b.answer == OPENMOO2_VORBIS_OK);
        CHECK(b.most < OPENMOO2_VORBIS_MOST_MEMORY / 16);
    }
}

TEST_CASE("own sounds: an OGG file sounds the same on every system", "[formats][own][ogg]") {
    // The same values with the longest codes there are and with short ones.
    const Decoded one = decoded(seed("e1")), other = decoded(seed("e2"));
    CHECK_FALSE(one.fault);
    CHECK_FALSE(other.fault);
    REQUIRE(one.samples.size() == other.samples.size());
    CHECK(one.samples == other.samples);
    CHECK(std::ranges::any_of(one.samples, [](float s) { return std::abs(s) > 0.0001F; }));
}

TEST_CASE("own sounds: positions in an OGG file that cannot be cost at most the end of the sound",
          "[formats][own][ogg]") {
    const Decoded plain = decoded(seed("kind1-mono"));
    REQUIRE(plain.samples.size() == std::size_t{11} * 128);
    for (const char* name : {"d1", "d2", "d3"}) {
        CAPTURE(name);
        const Decoded got = decoded(seed(name));
        CHECK_FALSE(got.fault);
        CHECK(got.samples == plain.samples);
    }
}

TEST_CASE("own sounds: an OGG file that is cut or damaged anywhere is refused", "[formats][own][ogg]") {
    for (const char* name : {"kind2", "tone-mono"}) {
        CAPTURE(name);
        const Bytes whole = seed(name);
        for (std::size_t size = 0; size < whole.size(); ++size) {
            INFO("cut at " << size << " of " << whole.size());
            CHECK(decoded({whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size)}).fault);
        }
        for (std::size_t at = 0; at < whole.size(); ++at) {
            Bytes bad = whole;
            bad[at] = static_cast<std::uint8_t>(bad[at] ^ (1U << (at % 8)));
            INFO("byte " << at << " of " << whole.size());
            CHECK(decoded(bad).fault);
        }
    }
}

TEST_CASE("own sounds: one stream in an OGG file, from its first page to its last", "[formats][own][ogg]") {
    const Bytes file = seed("kind1-mono");
    const Decoded plain = decoded(file);
    const auto pages = test::ogg_pages(file);
    REQUIRE(pages.size() > 5);
    const auto fault = [](const std::vector<Bytes>& some) { return decoded(test::ogg_of(some)).fault; };
    CHECK_FALSE(fault(pages));
    // Two pieces one behind the other, and two at the same time.
    Bytes twice = file;
    twice.insert(twice.end(), file.begin(), file.end());
    CHECK(decoded(twice).fault == SoundFault::unsupported);
    auto mixed = pages;
    auto other = pages[0];
    other[14] ^= 1;
    mixed.insert(mixed.begin() + 1, other);
    CHECK(fault(mixed) == SoundFault::unsupported);
    mixed = pages;
    mixed[4][14] ^= 1;
    CHECK(fault(mixed) == SoundFault::unsupported);
    // A page is missing, comes twice or in another order.
    mixed = pages;
    mixed.erase(mixed.begin() + 4);
    CHECK(fault(mixed) == SoundFault::cut_off);
    mixed = pages;
    mixed.insert(mixed.begin() + 4, pages[4]);
    CHECK(fault(mixed) == SoundFault::cut_off);
    mixed = pages;
    std::swap(mixed[3], mixed[4]);
    CHECK(fault(mixed) == SoundFault::cut_off);
    // The last page does not say that it is the last.
    mixed = pages;
    mixed.back()[5] = 0;
    CHECK(fault(mixed) == SoundFault::cut_off);
    // Notes of other programs behind the end do not matter.
    Bytes more = file;
    more.resize(more.size() + 128, 'T');
    const Decoded got = decoded(more);
    CHECK_FALSE(got.fault);
    CHECK(got.samples == plain.samples);
}

TEST_CASE("own sounds: the work of one step in an OGG file is limited", "[formats][own][ogg]") {
    const auto pages = test::ogg_pages(seed("kind1-mono"));
    const auto blank = [&pages] {  // a page with nothing on it
        test::OggPage p(pages[4].begin(), pages[4].begin() + 27);
        p[26] = 0;
        return p;
    }();
    auto hollow = blank;  // and one with a packet that has nothing in it
    hollow[26] = 1;
    hollow.push_back(0);
    for (const auto& page : {blank, hollow}) {
        for (const std::size_t count : {std::size_t{5}, std::size_t{500}}) {
            CAPTURE(page.size(), count);
            auto some = pages;
            some.insert(some.begin() + 5, count, page);
            for (std::size_t n = 0; n < some.size(); ++n) {
                test::number_page(some[n], static_cast<std::uint32_t>(n));
            }
            CHECK(decoded(test::ogg_of(some)).fault.has_value() == (count == 500));
        }
    }
    const auto file = std::make_shared<formats::MemorySource>("test", seed("tone"));
    const auto shape = formats::read_sound_shape(*file, false);
    REQUIRE(shape);
    const auto decoder = formats::open_sound_decoder(file, *shape, false);
    std::vector<float> out;
    for (std::size_t frames = 1; frames != 0;) {
        const std::uint64_t before = decoder->begun();
        const auto got = decoder->next(out);
        REQUIRE(got);
        frames = *got;
        CHECK(decoder->begun() - before <= 2);
    }
    CHECK(decoder->begun() > 50);
}

TEST_CASE("own sounds: the head of an OGG file says what it is", "[formats][own][ogg]") {
    const auto pages = test::ogg_pages(seed("kind1-mono"));
    const auto changed = [&pages](std::size_t at, std::uint8_t value) {  // a byte of the first packet
        auto some = pages;
        some[0][28 + at] = value;
        return decoded(test::ogg_of(some)).fault;
    };
    CHECK(changed(11, 3) == SoundFault::unsupported);  // channels
    CHECK(changed(11, 0) == SoundFault::unsupported);
    CHECK(changed(14, 1) == SoundFault::unsupported);  // 73,536 Hz
    CHECK(changed(13, 0) == SoundFault::unsupported);  // 64 Hz
    CHECK(changed(7, 1) == SoundFault::cut_off);       // another version
    CHECK(changed(28, 0xF0) == SoundFault::cut_off);   // blocks larger than there are
    CHECK(changed(29, 0) == SoundFault::cut_off);
    CHECK(changed(1, 'x') == SoundFault::other_kind);
    auto opus = pages;
    test::put_text_at(opus[0], 28, "OpusHead");
    const auto file = std::make_shared<formats::MemorySource>("test", test::ogg_of(opus));
    const auto shape = formats::read_sound_shape(*file, false);
    REQUIRE_FALSE(shape);
    CHECK(shape.error().en.find("(Opus)") != std::string::npos);
    CHECK(shape.error().de.find("(Opus)") != std::string::npos);
}

TEST_CASE("own sounds: notes and pictures in an OGG file are stepped over", "[formats][own][ogg]") {
    const Bytes file = seed("kind1-mono");
    const Decoded plain = decoded(file);
    for (const std::size_t size : {std::size_t{0}, std::size_t{100'000}, std::size_t{1} << 20}) {
        CAPTURE(size);
        Bytes notes(7 + size, 0xFF);  // nothing in them makes sense
        notes[0] = 3;
        test::put_text_at(notes, 1, "vorbis");
        const Decoded got = decoded(test::ogg_with_notes(file, notes));
        if (size > 1'000'000) {
            CHECK(got.fault == SoundFault::unsupported);
        } else {
            CHECK_FALSE(got.fault);
            CHECK(got.samples == plain.samples);
        }
    }
}

TEST_CASE("own sounds: an OGG file that goes on for longer than a sound may is stopped", "[formats][own][ogg]") {
    // The same page of sound again and again: 16 seconds of 8,000 Hz.
    auto pages = test::ogg_pages(seed("kind1-mono"));
    const auto again = pages[4];
    while (pages.size() < 504) {
        pages.insert(pages.begin() + 4, again);
    }
    for (std::size_t n = 0; n < pages.size(); ++n) {
        test::number_page(pages[n], static_cast<std::uint32_t>(n));
    }
    const Bytes file = test::ogg_of(pages);
    const Decoded got = decoded(file);
    CHECK(got.fault == SoundFault::too_long);
    // Only its end would tell how long it is, so the sentence names no length (#2475).
    CHECK(got.en == "the sound is longer than 15 seconds, more is not allowed here");
    CHECK(got.de == "der Ton ist länger als 15 Sekunden, mehr ist hier nicht erlaubt");
    CHECK(got.samples.size() <= std::size_t{15} * 8000);
    CHECK_FALSE(decoded(file, true).fault);
    CHECK(decoded(seed("kind1-mono"), true).fault == SoundFault::too_short);
}
