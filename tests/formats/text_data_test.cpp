// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test: runs only when MOO2_LBX_DIR points to a folder with the player's own LBX files (no game data is part
// of the repository). Parses every text/record entry and every WAV entry of the folder. When MOO2_TEXT_DIGESTS names
// the output of `py -3 -I original/tools/lbxtext.py digest <dir>` (the Python reference), every entry is compared with
// its line: layout kind, record count and size, string count, control-code count and a CRC-32 over the strings (T
// lines), and the WAV header fields, name and CRC-32 of the chunk list (S lines).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <string>

#include "openmoo2/cli/png.hpp"
#include "openmoo2/formats/lbx.hpp"
#include "openmoo2/formats/sound.hpp"
#include "openmoo2/formats/text.hpp"

using namespace openmoo2;
using namespace openmoo2::formats;
namespace fs = std::filesystem;

namespace {
// The value of an environment variable, empty when it is not set.
std::string env_value(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

using Digests = std::map<std::string, std::string>;  // line without its last token -> last token

// Reads the reference list of checksums.
Digests load_reference(const std::string& path) {
    Digests d;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (line.size() < 12) {
            continue;
        }
        const auto sp = line.rfind(' ');
        d[line.substr(0, sp)] = line.substr(sp + 1);
    }
    return d;
}

// The upper case name without extension, and a checksum as text.
std::string upper_stem(const fs::path& p) {
    std::string s = p.stem().string();
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

std::string hex(std::uint32_t v) {
    return std::format("{:08x}", v);
}
}  // namespace

TEST_CASE("text and sound: every table and WAV of a real install parses (needs MOO2_LBX_DIR)",
          "[formats][text][sound][data]") {
    const std::string dir_env = env_value("MOO2_LBX_DIR");
    if (dir_env.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir{dir_env};
    REQUIRE(fs::is_directory(dir));
    const std::string reference_path = env_value("MOO2_TEXT_DIGESTS");
    const bool compare = !reference_path.empty();
    const Digests reference = compare ? load_reference(reference_path) : Digests{};
    if (compare) {
        REQUIRE_FALSE(reference.empty());
    }

    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir)) {
        std::string ext = e.path().extension().string();
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (e.is_regular_file() && ext == ".lbx") {
            files.push_back(e.path());
        }
    }
    std::ranges::sort(files);
    REQUIRE_FALSE(files.empty());

    Digests ours;
    std::size_t text_entries = 0;
    std::size_t strings = 0;
    std::size_t wavs = 0;
    for (const fs::path& path : files) {
        const std::string file = path.filename().generic_string();
        const std::string stem = upper_stem(path);
        auto lbx = read_lbx_file(path);
        REQUIRE(lbx.has_value());
        if (lbx->kind != LbxFileKind::archive) {
            continue;
        }
        const auto& entries = lbx->archive.entries;
        std::vector<std::string> names;
        if (stem == "SOUND" && !entries.empty()) {
            names = sound_names(entries[0]);
        }
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const Bytes& e = entries[i];
            const EntryLayout lay = classify_entry(stem, e);
            if (i == 0 && lay.kind == LayoutKind::packed) {
                // verified string counts of the English global tables (docs/re/formats/lbx-text.md)
                const auto table = parse_string_table(e, file);
                REQUIRE(table.has_value());
                if (stem == "ESTRINGS" && table->block_size == 21000) {
                    CHECK(table->size() == 812);
                } else if (stem == "HESTRNGS" && table->block_size == 13521) {
                    CHECK(table->size() == 397);
                } else if (stem == "RSTRING0" && table->block_size == 6500) {
                    CHECK(table->size() == 177);
                }
            }
            if (lay.kind != LayoutKind::other && lay.kind != LayoutKind::empty) {
                const std::vector<std::string> list = entry_strings(stem, e);
                std::size_t codes = 0;
                std::uint32_t crc = 0;
                for (const std::string& s : list) {
                    codes += count_codes(s);
                    // tokens must account for every byte of the string
                    std::size_t covered = 0;
                    for (const TextToken& t : tokenize(s)) {
                        covered += t.kind == TokenKind::literal ? t.text.size() : 1;
                    }
                    REQUIRE(covered == s.size());
                    Bytes len;
                    for (int b = 0; b < 4; ++b) {
                        len.push_back(static_cast<std::uint8_t>((s.size() >> (8 * b)) & 0xFF));
                    }
                    crc = cli::crc32(len, crc);
                    crc = cli::crc32({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}, crc);  // NOLINT
                }
                ++text_entries;
                strings += list.size();
                ours[std::format("T {} {} {} {} {} {} {}", file, i, to_string(lay.kind), lay.count, lay.record_size,
                                 list.size(), codes)] = hex(crc);
            }
            const auto wav = parse_wav(e, std::format("{}:{}", file, i));
            if (wav) {
                ++wavs;
                const std::string name = (i > 0 && i <= names.size()) ? names[i - 1] : std::string{"-"};
                std::string chunk_text;
                for (const WavChunk& c : wav->chunks) {
                    chunk_text += std::format("{}:{};", c.tag, c.size);
                }
                const std::uint32_t crc = cli::crc32(
                    {reinterpret_cast<const std::uint8_t*>(chunk_text.data()), chunk_text.size()});  // NOLINT
                ours[std::format("S {} {} {} {} {} {} {} {} {} {}", file, i, e.size(), wav->channels, wav->rate,
                                 wav->bits, wav->data_bytes, wav->riff_size_ok ? 1 : 0, wav->chunks.size(), name)] =
                    hex(crc);
            }
        }
    }
    INFO("text entries " << text_entries << ", strings " << strings << ", WAV entries " << wavs);
    std::cout << std::format("text/sound data test: {} text entries, {} strings, {} WAV entries, {} digest lines\n",
                             text_entries, strings, wavs, ours.size());
    CHECK(text_entries > 0);
    if (compare) {
        std::size_t missing = 0;
        std::size_t different = 0;
        for (const auto& [key, value] : reference) {
            const auto it = ours.find(key);
            if (it == ours.end()) {
                if (++missing <= 5) {
                    UNSCOPED_INFO("missing in the C++ result: " << key);
                }
            } else if (it->second != value) {
                if (++different <= 5) {
                    UNSCOPED_INFO("different CRC for: " << key);
                }
            }
        }
        std::size_t extra = 0;
        for (const auto& [key, value] : ours) {
            if (!reference.contains(key)) {
                if (++extra <= 5) {
                    UNSCOPED_INFO("not in the reference: " << key);
                }
            }
        }
        CHECK(missing == 0);
        CHECK(different == 0);
        CHECK(extra == 0);
    }
}
