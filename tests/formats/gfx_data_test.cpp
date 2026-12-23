// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated test: runs only when MOO2_LBX_DIR points to a folder with the player's own LBX files (no game data is part
// of the repository). Decodes every picture, palette and font of the folder and counts the failures (there must be
// none). When MOO2_GFX_DIGESTS names the output of `py -3 -I original/tools/lbxgfx.py digest <dir>` (the Python
// reference, verified pixel for pixel against the running game), every frame, palette part, palette entry and glyph is
// compared with its CRC-32 line.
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
#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/lbx.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"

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

using Digests = std::map<std::string, std::string>;  // "P file entry sub" -> crc

// One line of the reference list and its checksums.
std::string key_of(char kind, const std::string& file, std::size_t entry, const std::string& sub) {
    return std::format("{} {} {} {}", kind, file, entry, sub);
}

std::string hex(std::uint32_t v) {
    return std::format("{:08x}", v);
}

std::uint32_t crc_of(std::initializer_list<std::span<const std::uint8_t>> chunks) {
    std::uint32_t c = 0;
    for (const auto chunk : chunks) {
        c = cli::crc32(chunk, c);
    }
    return c;
}

// Reads the reference list of checksums.
Digests load_reference(const std::string& path) {
    Digests d;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();  // the reference may have been written with Windows line endings
        }
        if (line.size() < 12) {
            continue;
        }
        const auto sp = line.rfind(' ');
        d[line.substr(0, sp)] = line.substr(sp + 1);
    }
    return d;
}
}  // namespace

TEST_CASE("gfx: every picture, palette and font of a real install decodes (needs MOO2_LBX_DIR)",
          "[formats][gfx][data]") {
    const std::string dir_env = env_value("MOO2_LBX_DIR");
    if (dir_env.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path dir{dir_env};
    REQUIRE(fs::is_directory(dir));
    const std::string reference_path = env_value("MOO2_GFX_DIGESTS");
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
    std::size_t pictures = 0;
    std::size_t frames = 0;
    std::size_t palettes = 0;
    std::size_t font_files = 0;
    std::size_t failures = 0;
    for (const fs::path& path : files) {
        const std::string file = path.filename().generic_string();
        auto lbx = read_lbx_file(path);
        REQUIRE(lbx.has_value());
        if (lbx->kind != LbxFileKind::archive) {
            continue;
        }
        const auto& entries = lbx->archive.entries;
        const bool font_archive =
            entries.size() > 1 && std::ranges::all_of(entries.begin() + 1, entries.end(),
                                                      [](const Bytes& e) { return e.size() == kPaletteEntrySize; });
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const Bytes& e = entries[i];
            const std::string name = std::format("{}:{}", file, i);
            if (font_archive) {
                if (i == 0) {
                    const auto ff = parse_font_file(e, name);
                    if (!ff) {
                        ++failures;
                        UNSCOPED_INFO(ff.error().message);
                        continue;
                    }
                    ++font_files;
                    for (std::size_t f = 0; f < kFontCount; ++f) {
                        for (std::size_t c = 0; c < 256; ++c) {
                            const auto g = decode_glyph(*ff, f, c, name);
                            if (!g) {
                                ++failures;
                                UNSCOPED_INFO(g.error().message);
                                continue;
                            }
                            Bytes raw;
                            for (const auto& row : g->rows) {
                                raw.push_back(static_cast<std::uint8_t>(row.size() & 0xFF));
                                raw.push_back(static_cast<std::uint8_t>(row.size() >> 8));
                                raw.insert(raw.end(), row.begin(), row.end());
                            }
                            ours[key_of('G', file, i, std::format("{}:{}", f, c))] = hex(crc_of({raw}));
                        }
                    }
                } else {
                    const auto pe = parse_palette_entry(e, name);
                    if (!pe) {
                        ++failures;
                        UNSCOPED_INFO(pe.error().message);
                        continue;
                    }
                    ++palettes;
                    Bytes cols;
                    for (const Vga6& c : pe->colours) {
                        cols.insert(cols.end(), {c.r, c.g, c.b});
                    }
                    std::uint32_t crc = cli::crc32(cols);
                    for (const auto& cursor : pe->cursors) {
                        crc = cli::crc32(cursor, crc);
                    }
                    ours[key_of('L', file, i, "0")] = hex(crc);
                }
                continue;
            }
            const EntryType type = guess_entry_type(e);
            if (type != EntryType::image && type != EntryType::image_anim) {
                continue;
            }
            const auto pic = parse_picture(e, name);
            if (!pic) {
                ++failures;
                UNSCOPED_INFO(pic.error().message);
                continue;
            }
            Bytes part;
            if (pic->palette) {
                for (const Vga6& c : pic->palette->colours) {
                    part.insert(part.end(), {c.r, c.g, c.b});
                }
                part.push_back(static_cast<std::uint8_t>(pic->palette->start & 0xFF));
                part.push_back(static_cast<std::uint8_t>(pic->palette->start >> 8));
            }
            ours[key_of('Q', file, i, "0")] = hex(crc_of({part}));
            const auto n = for_each_frame(
                e, *pic,
                [&](std::size_t index, const Frame& f) {
                    ++frames;
                    ours[key_of('P', file, i, std::to_string(index))] = hex(crc_of({f.pixels, f.mask}));
                },
                name);
            if (!n) {
                ++failures;
                UNSCOPED_INFO(n.error().message);
                continue;
            }
            ++pictures;
        }
    }
    std::cerr << "gfx data test: " << pictures << " pictures, " << frames << " frames, " << palettes << " palettes, "
              << font_files << " font files, " << failures << " failures\n";
    CHECK(failures == 0);
    CHECK(pictures > 0);

    if (compare) {
        std::size_t mismatches = 0;
        std::size_t missing = 0;
        for (const auto& [key, crc] : reference) {
            const auto it = ours.find(key);
            if (it == ours.end()) {
                if (++missing <= 5) {
                    UNSCOPED_INFO("missing in the C++ decode: " << key);
                }
            } else if (it->second != crc && ++mismatches <= 5) {
                UNSCOPED_INFO("differs: " << key << " C++ " << it->second << " reference " << crc);
            }
        }
        std::cerr << "gfx data test: compared " << reference.size() << " reference lines, " << mismatches << " differ, "
                  << missing << " missing, C++ decoded " << ours.size() << "\n";
        CHECK(mismatches == 0);
        CHECK(missing == 0);
        CHECK(ours.size() == reference.size());
    }
}
