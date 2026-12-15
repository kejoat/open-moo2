// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the text/record table and sound readers on synthetic entries (no game data).
#include "openmoo2/formats/text.hpp"

#include <catch2/catch_test_macros.hpp>
#include <random>
#include <vector>

#include "openmoo2/formats/sound.hpp"
#include "text_builder.hpp"

using namespace openmoo2;
using namespace openmoo2::formats;
using test::bytes_of;
using test::make_table;

TEST_CASE("text table: exact size only", "[formats][text]") {
    const Bytes t = make_table(3, 4, "ab");
    const auto table = parse_text_table(t, "T:0");
    REQUIRE(table.has_value());
    CHECK(table->count == 3);
    CHECK(table->record_size == 4);
    CHECK(table->payload.size() == 12);
    CHECK(table->record(0).size() == 4);
    CHECK(table->record(3).empty());

    Bytes longer = t;
    longer.push_back('x');
    const auto bad = parse_text_table(longer, "T:1");
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().code == TextErrorCode::not_a_table);
    CHECK(bad.error().message.find("T:1") != std::string::npos);
    CHECK(bad.error().message.find("17") != std::string::npos);  // the entry size is in the message
    CHECK(parse_text_table(Bytes{1, 0}, "T").error().code == TextErrorCode::too_short);
    CHECK(parse_text_table(Bytes{0, 0, 4, 0}, "T").error().code == TextErrorCode::not_a_table);
    CHECK(parse_text_table(Bytes{1, 0, 0, 0}, "T").error().code == TextErrorCode::not_a_table);
}

TEST_CASE("text: packed strings and records keep the NUL rule", "[formats][text]") {
    const Bytes a = bytes_of(std::string("one\0two\0\0three\0\0\0\0", 18));
    const auto s = packed_strings(a);
    REQUIRE(s.size() == 4);
    CHECK(s[0] == "one");
    CHECK(s[1] == "two");
    CHECK(s[2].empty());
    CHECK(s[3] == "three");
    CHECK(packed_strings(Bytes(5, 0)).empty());
    CHECK(packed_strings(Bytes{}).empty());
    // A last string without its terminator is not a string (the game scans for NULs).
    CHECK(packed_strings(bytes_of("ab")).empty());
    CHECK(packed_strings(bytes_of(std::string("ab\0cd", 5))).size() == 1);

    // Stale bytes after the first NUL of a record are ignored but stay in the entry.
    const Bytes t = make_table(2, 8, std::string("hi\0stalex", 9));
    const auto table = parse_text_table(t);
    REQUIRE(table.has_value());
    const auto rs = record_strings(*table);
    REQUIRE(rs.size() == 2);
    CHECK(rs[0] == "hi");
    CHECK(rs[1] == "x");  // second record starts at payload offset 8
    CHECK(record_string(*table, 1).value() == "x");
    CHECK(record_string(*table, 2).error().code == TextErrorCode::bad_index);
}

TEST_CASE("string tables are addressed by number", "[formats][text]") {
    const Bytes e = make_table(1, 40, std::string("alpha\0beta\0\0gamma\0", 18));
    const auto st = parse_string_table(e, "ESTRINGS.LBX:0");
    REQUIRE(st.has_value());
    CHECK(st->size() == 4);
    CHECK(st->block_size == 40);
    CHECK(st->at(0).value() == "alpha");
    CHECK(st->at(2).value().empty());
    CHECK(st->at(3).value() == "gamma");
    CHECK(st->at(4).error().code == TextErrorCode::bad_index);
    CHECK(parse_string_table(make_table(2, 4, "a"), "x").error().code == TextErrorCode::bad_layout);

    CHECK(string_archive_name(StringTableKind::e_strings, 0).value() == "ESTRINGS");
    CHECK(string_archive_name(StringTableKind::e_strings, 1).value() == "ESTRGERM");
    CHECK(string_archive_name(StringTableKind::h_strings, 2).value() == "HFSTRNGS");
    CHECK(string_archive_name(StringTableKind::h_strings, 5).value() == "HESTRNGS");  // Polish falls back to English
    CHECK(string_archive_name(StringTableKind::r_strings, 3).value() == "RSTRING3");
    CHECK(string_archive_name(StringTableKind::r_strings, 6).error().code == TextErrorCode::bad_index);
}

TEST_CASE("message and diplomacy entries", "[formats][text]") {
    CHECK(parse_message(make_table(1, 30, "hello"), "m").value() == "hello");
    CHECK(parse_message(make_table(2, 30, "hello"), "m").error().code == TextErrorCode::bad_layout);

    const Bytes d = test::make_diplomacy(1, {"first wording", "second", "third"});
    const auto e = parse_diplomacy(d, "DIPLOMSE.LBX:0");
    REQUIRE(e.has_value());
    CHECK(e->flag == 1);
    CHECK(e->used_slots == 3);
    CHECK(e->slots.size() == kDiplomacySlotCount);
    CHECK(e->slots[1] == "second");
    CHECK(e->slots[3].empty());
    CHECK(e->non_empty() == 3);
    CHECK(parse_diplomacy(make_table(1, 100, "x"), "d").error().code == TextErrorCode::bad_layout);
}

TEST_CASE("named records split the identifier from the text", "[formats][text]") {
    std::string rec = "NAME_ONE";
    rec.resize(63, '\0');
    rec += "text one";
    rec.resize(1063, '\0');
    const Bytes t = make_table(2, 1063, rec + rec);
    const auto table = parse_text_table(t);
    REQUIRE(table.has_value());
    const auto named = parse_named_records(*table);
    REQUIRE(named.has_value());
    REQUIRE(named->size() == 2);
    CHECK((*named)[0].name == "NAME_ONE");
    CHECK((*named)[1].text == "text one");
    const Bytes small = make_table(1, 40, "x");
    CHECK(parse_named_records(*parse_text_table(small)).error().code == TextErrorCode::bad_layout);
}

TEST_CASE("layout classification follows the archive name", "[formats][text]") {
    CHECK(classify_entry("ESTRINGS", Bytes{}).kind == LayoutKind::empty);
    CHECK(classify_entry("LBXPIC", make_table(1, 4, "x")).kind == LayoutKind::other);

    const auto packed = classify_entry("RSTRING3", make_table(1, 20, std::string("ab\0cde\0", 7)));
    CHECK(packed.kind == LayoutKind::packed);
    CHECK(packed.strings == 2);
    CHECK(packed.max_len == 3);
    CHECK(packed.padding == 14);
    CHECK(classify_entry("RSTRINGX", make_table(1, 20, "")).kind != LayoutKind::packed);

    const auto dip = classify_entry("DIPLOMSE", test::make_diplomacy(0, {"a", "b"}));
    CHECK(dip.kind == LayoutKind::diplomacy);
    CHECK(dip.slots_used == 2);
    CHECK(dip.header[1] == 2);
    CHECK(entry_strings("DIPLOMSE", test::make_diplomacy(0, {"a", "b"})).size() == 2);

    const auto msg = classify_entry("JIMTEXT", make_table(1, 100, "hi"));
    CHECK(msg.kind == LayoutKind::message);
    CHECK_FALSE(msg.message_empty);
    CHECK(classify_entry("JIMTEXT", make_table(1, 100, "")).message_empty);
    CHECK(entry_strings("JIMTEXT", make_table(1, 100, "hi")) == std::vector<std::string>{"hi"});

    const auto rec = classify_entry("RACENAME", make_table(3, 10, std::string("a\0\0\0\0\0\0\0\0\0b", 11)));
    CHECK(rec.kind == LayoutKind::records_text);
    CHECK(rec.non_empty == 2);
    CHECK(classify_entry("HERODATA", make_table(2, 4, "")).kind == LayoutKind::records_binary);
    CHECK(classify_entry("HERODATA", make_table(2, 4, "ab")).kind == LayoutKind::records_mixed);

    // Entries without a table header: strings or numbers.
    const auto nohead = classify_entry("TECHNAME", bytes_of(std::string("abc\0def\0", 8)));
    CHECK(nohead.kind == LayoutKind::packed_noheader);
    CHECK(nohead.strings == 2);
    CHECK(classify_entry("CUSTMSTR", Bytes{1, 2, 3, 4, 5, 6, 7}).kind == LayoutKind::binary);
}

TEST_CASE("tokens name the control and placeholder codes", "[formats][text]") {
    const std::string text = "Hi \x80 and\n\x95\x96 x";
    const auto t = tokenize(text);
    REQUIRE(t.size() == 7);
    CHECK(t[0].kind == TokenKind::literal);
    CHECK(t[0].text == "Hi ");
    CHECK(t[1].kind == TokenKind::placeholder);
    CHECK(t[1].code == 0x80);
    CHECK(t[2].text == " and");
    CHECK(t[3].kind == TokenKind::control);
    CHECK(t[3].code == 0x0A);
    CHECK(t[4].kind == TokenKind::placeholder);
    CHECK(t[4].code == 0x95);
    CHECK(t[5].kind == TokenKind::high);
    CHECK(t[6].text == " x");
    CHECK(count_codes(text) == 4);
    CHECK(escape_text(std::string("a\\b\x01\xE9", 5)) == "a\\\\b\\x01\\xe9");
    CHECK(tokenize("").empty());
}

TEST_CASE("wav: header, chunk list and duration", "[formats][sound]") {
    Bytes extra = bytes_of("LIST");
    test::put(extra, 4, 4);
    extra.insert(extra.end(), {'a', 'b', 'c', 'd'});
    const Bytes w = test::make_wav(2, 22050, 8, 44100, extra);
    const auto info = parse_wav(w, "S:1");
    REQUIRE(info.has_value());
    CHECK(info->pcm());
    CHECK(info->channels == 2);
    CHECK(info->rate == 22050);
    CHECK(info->bits == 8);
    CHECK(info->data_bytes == 44100);
    CHECK(info->riff_size_ok);
    REQUIRE(info->chunks.size() == 3);
    CHECK(info->chunks[0].tag == "fmt ");
    CHECK(info->chunks[1].tag == "data");
    CHECK(info->chunks[2].tag == "LIST");
    CHECK(info->seconds() == 1.0);

    const Bytes odd = test::make_wav(1, 10989, 8, 11);  // odd data length: a pad byte follows
    CHECK(parse_wav(odd).value().chunks.size() == 2);

    Bytes wrong = w;
    wrong[4] ^= 1;
    CHECK_FALSE(parse_wav(wrong).value().riff_size_ok);
    CHECK(parse_wav(Bytes(8, 0), "x").error().code == SoundErrorCode::not_a_wav);
    CHECK(parse_wav(bytes_of(std::string("RIFF\0\0\0\0WAVE", 12))).error().code ==
          SoundErrorCode::not_a_wav);  // no fmt chunk
}

TEST_CASE("sound names and music tracks", "[formats][sound]") {
    const Bytes list = test::make_name_list({"CLICK", "BOOM"}, 5);
    const auto names = sound_names(list);
    REQUIRE(names.size() == 2);
    CHECK(names[1] == "BOOM");
    CHECK(sound_names(Bytes(10, 'x')).empty());  // shorter than one slot

    CHECK(music_source(2).value().archive == "STREAM");
    CHECK(music_source(2).value().entry == 2);
    CHECK(music_source(100).value().archive == "STREAM");
    CHECK(music_source(101).value().archive == "STREAMHD");
    CHECK(music_source(117).value().entry == 17);
    CHECK(music_source(0).error().code == SoundErrorCode::bad_index);
    CHECK(music_source(201).error().code == SoundErrorCode::bad_index);
}

TEST_CASE("text and sound readers survive damaged entries", "[formats][text][sound]") {
    std::vector<Bytes> seeds{make_table(1, 40, std::string("alpha\0beta\0", 11)), test::make_diplomacy(1, {"a", "b"}),
                             test::make_wav(2, 22050, 8, 20)};
    std::mt19937 rng(7);
    for (const Bytes& seed : seeds) {
        for (std::size_t cut = 0; cut <= seed.size(); cut += 1 + seed.size() / 24) {
            const Bytes prefix(seed.begin(), seed.begin() + static_cast<std::ptrdiff_t>(cut));
            for (int round = 0; round < 4; ++round) {
                Bytes b = prefix;
                if (!b.empty() && round > 0) {
                    b[rng() % b.size()] = static_cast<std::uint8_t>(rng());
                }
                (void)parse_text_table(b);
                (void)parse_string_table(b);
                (void)parse_message(b);
                (void)parse_diplomacy(b);
                (void)parse_wav(b);
                (void)sound_names(b);
                for (const char* stem : {"ESTRINGS", "DIPLOMSE", "JIMTEXT", "RACENAME", "TECHNAME", "HERODATA"}) {
                    (void)classify_entry(stem, b);
                    for (const auto& s : entry_strings(stem, b)) {
                        (void)tokenize(s);
                    }
                }
            }
        }
    }
    SUCCEED();
}
