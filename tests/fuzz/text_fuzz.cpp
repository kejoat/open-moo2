// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// libFuzzer target: arbitrary bytes as a text table, string table, diplomacy entry, wav entry or name list must never
// crash, hit undefined behaviour or allocate without bound. The first byte selects the reader (0 table and layouts,
// 1 string table and tokens, 2 diplomacy entry, 3 WAV entry, 4 sound name list), the rest is the entry. Build:
// cmake -DOPENMOO2_BUILD_FUZZERS=ON with clang (preset linux-clang-sanitize); run: fuzz_text <corpus dir>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "openmoo2/formats/sound.hpp"
#include "openmoo2/formats/text.hpp"

using namespace openmoo2::formats;

namespace {
// Parse an entry as text table, string table or WAV and read what was found.
void fuzz_table(std::span<const std::uint8_t> e) {
    if (const auto t = parse_text_table(e, "fuzz")) {
        (void)record_strings(*t);
        (void)record_string(*t, t->count, "fuzz");
        (void)parse_named_records(*t, kNamedRecordNameSize, "fuzz");
    }
    (void)packed_strings(e);
    for (const std::string_view stem :
         {"ESTRINGS", "RSTRING2", "DIPLOMSE", "JIMTEXT", "RACENAME", "HERODATA", "TECHNAME"}) {
        (void)classify_entry(stem, e);
        (void)entry_strings(stem, e);
    }
}

void fuzz_string_table(std::span<const std::uint8_t> e) {
    if (const auto st = parse_string_table(e, "fuzz")) {
        for (std::size_t n = 0; n <= st->size(); n += 1 + st->size() / 8) {
            (void)st->at(n);
        }
        for (const std::string& s : st->strings) {
            (void)tokenize(s);
            (void)escape_text(s);
            (void)count_codes(s);
        }
    }
    (void)parse_message(e, "fuzz");
}

void fuzz_wav(std::span<const std::uint8_t> e) {
    if (const auto w = parse_wav(e, "fuzz")) {
        (void)w->seconds();
    }
}
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size == 0) {
        return 0;
    }
    const std::span<const std::uint8_t> entry(data + 1, size - 1);
    switch (data[0] % 5) {
        case 0:
            fuzz_table(entry);
            break;
        case 1:
            fuzz_string_table(entry);
            break;
        case 2:
            (void)parse_diplomacy(entry, "fuzz");
            break;
        case 3:
            fuzz_wav(entry);
            break;
        default:
            (void)sound_names(entry);
            break;
    }
    return 0;
}
