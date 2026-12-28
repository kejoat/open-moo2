// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the zip reader and inflate (issue #63). Archives are built in the test; the deflate streams were made
// with an independent compressor (stored, fixed-Huffman and dynamic-Huffman blocks). No game data.
#include "openmoo2/formats/zip.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "synthetic_disc.hpp"
#include "synthetic_zip.hpp"

using namespace openmoo2::formats;
using namespace openmoo2::test;

namespace {

// A text that deflates well.
std::vector<std::uint8_t> long_text() {
    std::string s;
    for (int i = 0; i < 40; ++i) {
        s += "line " + std::to_string(i % 7) + ": the quick brown fox jumps over the lazy dog; ";
    }
    return bytes_of(s);
}

// Raw deflate of long_text(), one dynamic Huffman block.
const std::vector<std::uint8_t> kDynamic{
    0xed, 0xd0, 0x49, 0x12, 0x40, 0x30, 0x10, 0x46, 0xe1, 0xab, 0xfc, 0x47, 0x30, 0x2f, 0x38, 0x8d, 0x21, 0x08, 0x91,
    0x26, 0xc4, 0x74, 0x7a, 0xc5, 0x11, 0x7a, 0xa9, 0x7a, 0xfd, 0xea, 0xdb, 0x3c, 0xa3, 0xad, 0x42, 0x90, 0x63, 0xeb,
    0x15, 0x16, 0xaf, 0xeb, 0x11, 0x95, 0xa3, 0xc3, 0xa2, 0xa5, 0x13, 0x83, 0x9f, 0xe6, 0x15, 0xb4, 0x2b, 0xf7, 0x65,
    0x53, 0xde, 0x17, 0x1a, 0xea, 0x0a, 0x98, 0x17, 0x85, 0x1c, 0x14, 0x71, 0x50, 0xcc, 0x41, 0x09, 0x07, 0xa5, 0x1c,
    0x94, 0x71, 0x90, 0x2c, 0x97, 0xe5, 0xb2, 0x5c, 0x96, 0xcb, 0x72, 0x59, 0xfe, 0x87, 0xe5, 0x0f};
const std::string kFixedText = "abcabcabcabcabcabc hello hello hello";
// Deflate streams made with an independent compressor.
const std::vector<std::uint8_t> kFixed{0x4b, 0x4c, 0x4a, 0x4e, 0x44, 0x45, 0x0a, 0x19,
                                       0xa9, 0x39, 0x39, 0xf9, 0xc8, 0x24, 0x00};

// A byte source over bytes in memory.
std::shared_ptr<const ByteSource> memory(const std::vector<std::uint8_t>& bytes) {
    return std::make_shared<MemorySource>("test.zip", bytes);
}

// The same, and it counts the bytes that are read from it.
class CountingSource final : public ByteSource {
public:
    explicit CountingSource(const std::vector<std::uint8_t>& bytes) : bytes_("test.zip", bytes) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return bytes_.size(); }
    [[nodiscard]] const std::string& name() const noexcept override { return bytes_.name(); }
    [[nodiscard]] DiscStatus read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
        count += out.size();
        return bytes_.read(offset, out);
    }
    mutable std::uint64_t count = 0;

private:
    MemorySource bytes_;
};

// Changes a 32-bit number in place.
void set32(std::vector<std::uint8_t>& bytes, std::size_t at, std::size_t value) {
    for (std::size_t k = 0; k < 4; ++k) {
        bytes[at + k] = static_cast<std::uint8_t>(value >> (8 * k));
    }
}
std::size_t get32(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    std::size_t out = 0;
    for (std::size_t k = 0; k < 4; ++k) {
        out |= std::size_t{bytes[at + k]} << (8 * k);
    }
    return out;
}

// The archive of one entry (its name begins with a letter and a digit) with `count` entries that share its data.
std::vector<std::uint8_t> shared_by(int count, const std::vector<std::uint8_t>& one) {
    const std::size_t end = one.size() - 22;
    const std::size_t directory = get32(one, end + 16);
    std::vector<std::uint8_t> out(one.begin(), one.begin() + static_cast<std::ptrdiff_t>(directory));
    for (int i = 0; i < count; ++i) {
        std::vector<std::uint8_t> entry(one.begin() + static_cast<std::ptrdiff_t>(directory),
                                        one.begin() + static_cast<std::ptrdiff_t>(end));
        entry[46] = static_cast<std::uint8_t>('A' + (i / 10));
        entry[47] = static_cast<std::uint8_t>('0' + (i % 10));
        out.insert(out.end(), entry.begin(), entry.end());
    }
    const std::size_t length = out.size() - directory;
    out.insert(out.end(), one.begin() + static_cast<std::ptrdiff_t>(end), one.end());
    out[out.size() - 14] = out[out.size() - 12] = static_cast<std::uint8_t>(count);
    set32(out, out.size() - 10, length);
    return out;
}

// The same archive behind a program that unpacks it by itself, its places corrected.
std::vector<std::uint8_t> behind_program(std::size_t program, std::vector<std::uint8_t> zip) {
    const std::size_t end = zip.size() - 22;
    const std::size_t directory = get32(zip, end + 16);
    for (std::size_t p = directory; p < end;) {
        set32(zip, p + 42, get32(zip, p + 42) + program);
        p += 46 + zip[p + 28] + (std::size_t{zip[p + 29]} << 8);
    }
    set32(zip, end + 16, directory + program);
    zip.insert(zip.begin(), program, 0x4D);
    return zip;
}

}  // namespace

TEST_CASE("zip: stored, fixed and dynamic deflate entries", "[formats][zip]") {
    const auto bytes = build_zip({{"A.LBX", bytes_of("stored content"), {}},
                                  {"sub/B.LBX", bytes_of(kFixedText), kFixed},
                                  {"C.LBX", long_text(), kDynamic},
                                  {"dir/", {}, {}}});
    auto zip = ZipArchive::open(memory(bytes));
    REQUIRE(zip.has_value());
    REQUIRE(zip->entries().size() == 4);
    CHECK(zip->entries()[0].method == 0);
    CHECK(zip->entries()[1].method == 8);
    CHECK(zip->entries()[3].is_directory());
    CHECK(*zip->read(zip->entries()[0]) == bytes_of("stored content"));
    CHECK(*zip->read(zip->entries()[1]) == bytes_of(kFixedText));
    CHECK(*zip->read(zip->entries()[2]) == long_text());
    CHECK(zip->read(zip->entries()[3])->empty());
}

TEST_CASE("zip: damaged archives are errors with the values involved", "[formats][zip]") {
    const auto good = build_zip({{"C.LBX", long_text(), kDynamic}});
    SECTION("a CRC that does not match") {
        auto zip = ZipArchive::open(memory(build_zip({{"C.LBX", long_text(), kDynamic}}, 1)));
        REQUIRE(zip.has_value());
        const auto r = zip->read(zip->entries()[0]);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().message.find("CRC-32") != std::string::npos);
        CHECK(r.error().message.find("C.LBX") != std::string::npos);
    }
    SECTION("truncated deflate data") {
        auto cut = kDynamic;
        cut.resize(40);
        auto zip = ZipArchive::open(memory(build_zip({{"C.LBX", long_text(), cut}})));
        REQUIRE(zip.has_value());
        const auto r = zip->read(zip->entries()[0]);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().message.find("deflate") != std::string::npos);
    }
    SECTION("not a zip file") {
        const auto r = ZipArchive::open(memory(std::vector<std::uint8_t>(500, 0x41)));
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::not_a_volume);
        CHECK_FALSE(ZipArchive::open(memory({1, 2, 3})).has_value());
    }
    SECTION("every truncation of a valid archive is an error or an archive, never a crash") {
        for (std::size_t n = 0; n < good.size(); ++n) {
            auto zip = ZipArchive::open(
                memory(std::vector<std::uint8_t>(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n))));
            if (zip) {
                for (const ZipEntry& e : zip->entries()) {
                    (void)zip->read(e);
                }
            }
        }
    }
    SECTION("every flipped byte of the deflate stream is an error or the right data") {
        for (std::size_t i = 0; i < kDynamic.size(); ++i) {
            auto bad = kDynamic;
            bad[i] ^= 0x5A;
            const auto r = inflate_raw(bad, long_text().size(), "t");
            if (r) {
                CHECK(r->size() == long_text().size());
            }
        }
    }
    SECTION("an unsupported method") {
        auto zip = ZipArchive::open(memory(good));
        REQUIRE(zip.has_value());
        ZipEntry e = zip->entries()[0];
        e.method = 12;
        const auto r = zip->read(e);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == DiscErrorCode::unsupported_format);
    }
}

TEST_CASE("inflate: size is bounded by the declared size", "[formats][zip]") {
    CHECK_FALSE(inflate_raw(kDynamic, 100, "t").has_value());                     // longer than declared
    CHECK_FALSE(inflate_raw(kDynamic, long_text().size() + 1, "t").has_value());  // shorter than declared
    CHECK_FALSE(inflate_raw(kDynamic, kMaxZipEntryBytes + 1, "t").has_value());   // over the limit
    CHECK(inflate_raw(kDynamic, long_text().size(), "t").has_value());
    // A stored block: 5 bytes "hello", final.
    const std::vector<std::uint8_t> stored{0x01, 0x05, 0x00, 0xFA, 0xFF, 'h', 'e', 'l', 'l', 'o'};
    CHECK(*inflate_raw(stored, 5, "t") == bytes_of("hello"));
    const std::vector<std::uint8_t> bad_len{0x01, 0x05, 0x00, 0xFB, 0xFF, 'h', 'e', 'l', 'l', 'o'};
    CHECK_FALSE(inflate_raw(bad_len, 5, "t").has_value());
}

TEST_CASE("crc32", "[formats][zip]") {
    CHECK(crc32_of(bytes_of("123456789")) == 0xCBF43926U);
    CHECK(crc32_of({}) == 0);
}

TEST_CASE("zip: data in countless pieces is refused, small and empty pieces of a packer are read", "[formats][zip]") {
    // Pieces of 200 bytes, stored as they are, each with an empty one behind it: what a packer writes that hands on its
    // data at once. 4000 pieces are more than are free.
    std::vector<std::uint8_t> text;
    std::vector<std::uint8_t> pieces;
    for (int i = 0; i < 2000; ++i) {
        const std::vector<std::uint8_t> part(200, static_cast<std::uint8_t>(i));
        text.insert(text.end(), part.begin(), part.end());
        pieces.insert(pieces.end(), {0, 200, 0, 0x37, 0xFF});
        pieces.insert(pieces.end(), part.begin(), part.end());
        pieces.insert(pieces.end(), {static_cast<std::uint8_t>(i == 1999 ? 1 : 0), 0, 0, 0xFF, 0xFF});
    }
    auto zip = ZipArchive::open(memory(build_zip({{"A.LBX", text, pieces}})));
    REQUIRE(zip.has_value());
    const auto read = zip->read(zip->entries()[0]);
    REQUIRE(read.has_value());
    CHECK(*read == text);

    // The same bits again and again: pieces that hold nothing, and pieces of one byte.
    for (const auto& [bits, length] : {std::pair{0b010U, 10U}, std::pair{0b0000000'00001100'010U, 18U}}) {
        CAPTURE(length);
        std::vector<std::uint8_t> many(400'000, 0);
        for (std::size_t i = 0; i < many.size() * 8; ++i) {
            many[i / 8] = static_cast<std::uint8_t>(many[i / 8] | (((bits >> (i % length)) & 1U) << (i % 8)));
        }
        const auto r = inflate_raw(many, 100'000'000, "t");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().message.find("blocks") != std::string::npos);
    }
}

TEST_CASE("zip: packed data that are far larger than their file are refused before they are read", "[formats][zip]") {
    std::vector<std::uint8_t> packed = kDynamic;
    packed.resize(kDynamic.size() + 1000, 0);  // a little behind the end of the stream does no harm
    auto zip = ZipArchive::open(memory(build_zip({{"A.LBX", long_text(), packed}})));
    REQUIRE(zip.has_value());
    CHECK(*zip->read(zip->entries()[0]) == long_text());
    packed.resize((2 * long_text().size()) + (64 * 1024) + 1, 0);
    zip = ZipArchive::open(memory(build_zip({{"A.LBX", long_text(), packed}})));
    REQUIRE(zip.has_value());
    const auto r = zip->read(zip->entries()[0]);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().message.find("packed bytes") != std::string::npos);
}

TEST_CASE("zip: a stored entry with an untrue size is refused before its data are read", "[formats][zip]") {
    std::vector<std::uint8_t> bytes = build_zip({{"A.LBX", std::vector<std::uint8_t>(5000, 7), {}}});
    const auto honest = std::make_shared<CountingSource>(bytes);
    auto zip = ZipArchive::open(honest);
    REQUIRE(zip.has_value());
    const std::uint64_t before = honest->count;
    CHECK(zip->read(zip->entries()[0])->size() == 5000);
    CHECK(honest->count - before == 5030);  // the header of the entry and its data
    set32(bytes, get32(bytes, bytes.size() - 6) + 24, 3);
    const auto untrue = std::make_shared<CountingSource>(bytes);
    zip = ZipArchive::open(untrue);
    REQUIRE(zip.has_value());
    const std::uint64_t opened = untrue->count;
    const auto r = zip->read(zip->entries()[0]);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().message.find("differs from the size 3") != std::string::npos);
    CHECK(untrue->count - opened <= 30);
}

TEST_CASE("zip: all packed sizes together never exceed the archive", "[formats][zip]") {
    // Many files that share one honest piece of data.
    const std::vector<std::uint8_t> one = build_zip({{"A0.LBX", long_text(), kDynamic}});
    const auto source = std::make_shared<CountingSource>(shared_by(40, one));
    const auto shared = ZipArchive::open(source);
    REQUIRE_FALSE(shared.has_value());
    CHECK(shared.error().message.find("40 entries") != std::string::npos);
    CHECK(source->count < 2 * source->size());  // the end and the directory, no data of an entry
    // Each with its own data they open, and so does the archive with a program in front.
    std::vector<ZipItem> items;
    for (int i = 0; i < 40; ++i) {
        items.push_back({"A" + std::to_string(i) + ".LBX", long_text(), kDynamic});
    }
    const std::vector<std::uint8_t> own = build_zip(items);
    for (const auto& bytes : {own, behind_program(20'000, own)}) {
        auto zip = ZipArchive::open(memory(bytes));
        REQUIRE(zip.has_value());
        REQUIRE(zip->entries().size() == 40);
        CHECK(*zip->read(zip->entries()[39]) == long_text());
    }
    // One file whose size stands elsewhere (zip64) does not count: the others are still read.
    std::vector<std::uint8_t> large = own;
    set32(large, get32(large, large.size() - 6) + 20, 0xFFFFFFFFU);
    auto zip = ZipArchive::open(memory(large));
    REQUIRE(zip.has_value());
    CHECK_FALSE(zip->read(zip->entries()[0]).has_value());
    CHECK(*zip->read(zip->entries()[1]) == long_text());
}

TEST_CASE("zip: an entry that is unpacked bit by bit is the same as at once (#1883)", "[formats][zip]") {
    std::vector<std::uint8_t> data(300'000);
    std::uint32_t noise = 7;
    for (std::uint8_t& b : data) {
        noise = noise * 1664525U + 1013904223U;
        b = static_cast<std::uint8_t>(noise >> 24);
    }
    const auto open = [&data](std::uint32_t crc_xor) {
        const auto bytes = build_zip({{.name = "a.wav", .data = data, .deflated = packed_plainly(data)}}, crc_xor);
        auto zip = ZipArchive::open(std::make_shared<MemorySource>("test", bytes));
        REQUIRE(zip);
        const auto entry = zip->look_into(zip->entries()[0]);
        REQUIRE(entry);
        return std::dynamic_pointer_cast<const EntrySource>(*entry);
    };
    const auto file = open(0);
    REQUIRE(file);
    CHECK(file->size() == data.size());
    std::vector<std::uint8_t> head(44);
    CHECK_FALSE(file->read(0, head));
    CHECK(std::ranges::equal(head, std::span{data}.first(44)));
    CHECK(file->state() == EntrySource::State::more);  // only its beginning
    int steps = 0;
    while (file->unpack(1000) == EntrySource::State::more) {
        ++steps;
    }
    CHECK(steps > 250);
    CHECK(file->state() == EntrySource::State::whole);
    std::vector<std::uint8_t> all(data.size());
    CHECK_FALSE(file->read(0, all));
    CHECK(all == data);
    CHECK(file->read(1, all));
    // A wrong sum is seen at the end.
    const auto damaged = open(1);
    CHECK_FALSE(damaged->read(0, head));
    while (damaged->unpack(100'000) == EntrySource::State::more) {
    }
    CHECK(damaged->state() == EntrySource::State::damaged);
    CHECK(damaged->read(0, head));
}

TEST_CASE("zip: a step ends also when an entry holds a great many empty blocks (#1883)", "[formats][zip]") {
    // 60,000 bytes that are stored, then empty blocks as many as are allowed, then the last one.
    std::vector<std::uint8_t> data(60'000, 5), packed;
    const auto block = [&packed](bool last, std::span<const std::uint8_t> bytes) {
        const auto n = static_cast<std::uint32_t>(bytes.size());
        packed.push_back(last ? 1 : 0);
        put16(packed, n);
        put16(packed, ~n & 0xFFFFU);
        packed.insert(packed.end(), bytes.begin(), bytes.end());
    };
    block(false, data);
    for (int n = 0; n < 1500; ++n) {
        block(false, {});
    }
    block(true, {});
    const auto bytes = build_zip({{.name = "a.wav", .data = data, .deflated = packed}});
    const auto zip = ZipArchive::open(std::make_shared<MemorySource>("test", bytes));
    REQUIRE(zip);
    const auto entry = zip->look_into(zip->entries()[0]);
    REQUIRE(entry);
    const auto file = std::dynamic_pointer_cast<const EntrySource>(*entry);
    int steps = 0;
    while (file->unpack(1'000'000) == EntrySource::State::more) {
        ++steps;
    }
    CHECK(steps >= 5);
    CHECK(file->state() == EntrySource::State::whole);
}
