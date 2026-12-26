// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Disc images: ISO, BIN/CUE, IMG/CCD and MDS/MDF down to the user bytes of the data track.
#include "openmoo2/formats/disc.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <fstream>
#include <limits>
#include <optional>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/utf8.hpp"

namespace openmoo2::formats {
namespace {

constexpr std::array<std::uint8_t, 12> kSync = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
constexpr std::uint32_t kPvdSector = 16;
constexpr std::uint64_t kFramesPerSecond = 75;
constexpr std::uintmax_t kMaxCueBytes = 1U << 20;
constexpr std::uintmax_t kMaxMdsBytes = 1U << 24;

// Every refusal of this file goes through one of the two.
Unexpected<DiscError> fail(DiscErrorCode code, std::string message) {
    OPENMOO2_LOG_DEBUG("formats", "disc image {}: {}", to_string(code), log::untrusted(message));
    return Unexpected<DiscError>{DiscError{code, std::move(message)}};
}

DiscError make_error(DiscErrorCode code, std::string message) {
    OPENMOO2_LOG_DEBUG("formats", "disc image {}: {}", to_string(code), log::untrusted(message));
    return DiscError{code, std::move(message)};
}

// Offset of the 2048 user bytes inside one sector.
std::uint32_t data_offset(SectorMode mode) noexcept {
    switch (mode) {
        case SectorMode::cooked:
            return 0;
        case SectorMode::mode1_raw:
            return 16;
        case SectorMode::mode2_raw:
            return 24;
    }
    return 0;
}

char lower_char(char c) noexcept {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
char upper_char(char c) noexcept {
    return static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
}

// Lower and upper case copies, a path as UTF-8 and its lower-case extension.
std::string lower(std::string_view s) {
    std::string r(s);
    std::ranges::transform(r, r.begin(), lower_char);
    return r;
}
std::string upper(std::string_view s) {
    std::string r(s);
    std::ranges::transform(r, r.begin(), upper_char);
    return r;
}

std::string path_text(const std::filesystem::path& p) {
    return path_to_text(p);
}

std::string extension_of(const std::filesystem::path& p) {
    return lower(path_text(p.extension()));
}

// A sector count that only counts sectors that lie completely inside the file.
std::uint32_t sectors_in(std::uint64_t size, std::uint64_t offset, std::uint32_t stride) noexcept {
    if (offset >= size) {
        return 0;
    }
    const std::uint64_t n = (size - offset) / stride;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(n, std::numeric_limits<std::uint32_t>::max()));
}

// The start of a primary volume descriptor.
bool is_pvd(std::span<const std::uint8_t> s) noexcept {
    return s.size() >= 7 && s[0] == 1 && s[1] == 'C' && s[2] == 'D' && s[3] == '0' && s[4] == '0' && s[5] == '1' &&
           s[6] == 1;
}

// A file next to `path` with the given extension (case-insensitive) and the same stem.
std::optional<std::filesystem::path> sibling(const std::filesystem::path& path, std::string_view ext) {
    std::error_code ec;
    const std::filesystem::path dir = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
    const std::string stem = lower(path_text(path.stem()));
    for (std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2) && extension_of(it->path()) == ext && lower(path_text(it->path().stem())) == stem) {
            return it->path();
        }
    }
    return std::nullopt;
}

// The last component of a name as written in a cue sheet ("C:\x\game.bin", "sub/game.bin" -> "game.bin"): a sheet
// must not be able to point anywhere but next to itself. On Windows "C:game.bin" names a drive too (#1333).
std::string base_name(std::string_view name) {
#if defined(_WIN32)
    constexpr std::string_view kCuts = "/\\:";
#else
    constexpr std::string_view kCuts = "/\\";
#endif
    const std::size_t cut = name.find_last_of(kCuts);
    return std::string(cut == std::string_view::npos ? name : name.substr(cut + 1));
}

// Helpers of the cue sheet: blanks cut off, a number, a time position.
std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

bool parse_uint(std::string_view s, unsigned& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && end == s.data() + s.size();
}

// "mm:ss:ff" -> frames
bool parse_msf(std::string_view s, std::uint64_t& frames) {
    unsigned part[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
        const std::size_t colon = s.find(':');
        if ((i < 2) != (colon != std::string_view::npos) || !parse_uint(s.substr(0, colon), part[i])) {
            return false;
        }
        s = colon == std::string_view::npos ? std::string_view{} : s.substr(colon + 1);
    }
    if (part[1] >= 60 || part[2] >= kFramesPerSecond) {
        return false;
    }
    frames = static_cast<std::uint64_t>(part[0]) * 60 * kFramesPerSecond + part[1] * kFramesPerSecond + part[2];
    return true;
}

// A file as a byte source.
DiscResult<std::shared_ptr<const ByteSource>> open_file(const std::filesystem::path& path) {
    DiscStatus err;
    auto source = std::make_shared<FileSource>(path, &err);
    if (err) {
        return Unexpected<DiscError>{*err};
    }
    return std::shared_ptr<const ByteSource>(std::move(source));
}

}  // namespace

std::string_view to_string(DiscErrorCode code) noexcept {
    switch (code) {
        case DiscErrorCode::io:
            return "io";
        case DiscErrorCode::unsupported_format:
            return "unsupported-format";
        case DiscErrorCode::bad_cue:
            return "bad-cue";
        case DiscErrorCode::not_a_volume:
            return "not-a-volume";
        case DiscErrorCode::bad_sector:
            return "bad-sector";
        case DiscErrorCode::bad_filesystem:
            return "bad-filesystem";
        case DiscErrorCode::out_of_range:
            return "out-of-range";
    }
    return "io";
}

std::string_view to_string(SectorMode mode) noexcept {
    switch (mode) {
        case SectorMode::cooked:
            return "MODE1/2048";
        case SectorMode::mode1_raw:
            return "MODE1/2352";
        case SectorMode::mode2_raw:
            return "MODE2/2352";
    }
    return "?";
}

// ---- sources ----------------------------------------------------------------------------------------------------

DiscStatus MemorySource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (offset > bytes_.size() || out.size() > bytes_.size() - offset) {
        return make_error(DiscErrorCode::out_of_range,
                          std::format("{}: read of {} bytes at offset {:#x} is outside the data (size {})", name_,
                                      out.size(), offset, bytes_.size()));
    }
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
    return std::nullopt;
}

FileSource::FileSource(const std::filesystem::path& path, DiscStatus* error) : name_(path_text(path)) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) {
        if (error != nullptr) {
            *error =
                make_error(DiscErrorCode::io, std::format("{}: cannot get the file size: {}", name_, ec.message()));
        }
        return;
    }
    stream_.open(path, std::ios::binary);
    if (!stream_) {
        if (error != nullptr) {
            *error = make_error(DiscErrorCode::io, std::format("{}: cannot open the file for reading", name_));
        }
        return;
    }
    size_ = size;
}

DiscStatus FileSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (offset > size_ || out.size() > size_ - offset) {
        return make_error(DiscErrorCode::out_of_range,
                          std::format("{}: read of {} bytes at offset {:#x} is outside the file (size {})", name_,
                                      out.size(), offset, size_));
    }
    if (out.empty()) {
        return std::nullopt;
    }
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max())) {
        return make_error(DiscErrorCode::out_of_range,
                          std::format("{}: offset {:#x} exceeds the file position range", name_, offset));
    }
    stream_.clear();
    stream_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    stream_.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (!stream_ || static_cast<std::size_t>(stream_.gcount()) != out.size()) {
        return make_error(DiscErrorCode::io, std::format("{}: I/O error reading {} bytes at offset {:#x} (got {})",
                                                         name_, out.size(), offset, stream_.gcount()));
    }
    return std::nullopt;
}

// ---- data track -------------------------------------------------------------------------------------------------

DiscStatus DiscImage::read_sector(std::uint32_t sector, std::span<std::uint8_t, kUserSectorSize> out) const {
    if (sector >= track_.sectors) {
        return make_error(
            DiscErrorCode::out_of_range,
            std::format("{}: sector {} is outside the data track ({} sectors of {} bytes from offset {:#x})", name(),
                        sector, track_.sectors, track_.sector_size, track_.file_offset));
    }
    const std::uint64_t base = track_.file_offset + static_cast<std::uint64_t>(sector) * track_.sector_size;
    if (track_.mode == SectorMode::cooked) {
        return source_->read(base, out);
    }
    std::array<std::uint8_t, 24> head{};  // sync(12) + header(4) + subheader(8)
    if (auto err = source_->read(base, head)) {
        return err;
    }
    if (!std::equal(kSync.begin(), kSync.end(), head.begin())) {
        return make_error(DiscErrorCode::bad_sector,
                          std::format("{}: sector {} (offset {:#x}): sync pattern missing (first bytes {:02x} {:02x} "
                                      "... {:02x}); the layout is not {}",
                                      name(), sector, base, head[0], head[1], head[11], to_string(track_.mode)));
    }
    const unsigned mode_byte = head[15];
    const unsigned expected = track_.mode == SectorMode::mode1_raw ? 1U : 2U;
    if (mode_byte != expected) {
        return make_error(DiscErrorCode::bad_sector,
                          std::format("{}: sector {} (offset {:#x}): header mode byte is {} but the track is {}",
                                      name(), sector, base + 15, mode_byte, to_string(track_.mode)));
    }
    if (track_.mode == SectorMode::mode2_raw && (head[18] & 0x20U) != 0) {
        return make_error(DiscErrorCode::unsupported_format,
                          std::format("{}: sector {} (offset {:#x}): MODE2 Form 2 sector (submode {:#04x}) holds no "
                                      "2048-byte user data",
                                      name(), sector, base + 18, head[18]));
    }
    return source_->read(base + data_offset(track_.mode), out);
}

DiscResult<DiscImage> sniff_disc_image(std::shared_ptr<const ByteSource> source) {
    struct Layout {
        SectorMode mode;
        std::uint32_t stride;
    };
    static constexpr std::array<Layout, 4> kLayouts{{{SectorMode::cooked, kUserSectorSize},
                                                     {SectorMode::mode1_raw, kRawSectorSize},
                                                     {SectorMode::mode2_raw, kRawSectorSize},
                                                     {SectorMode::mode1_raw, kRawSectorSize + kSubchannelSize}}};
    std::string tried;
    for (const Layout& l : kLayouts) {
        const std::uint64_t pvd_at = static_cast<std::uint64_t>(kPvdSector) * l.stride;
        const std::uint32_t skip = data_offset(l.mode);
        if (pvd_at + skip + kUserSectorSize > source->size()) {
            tried += std::format(" {}/{}: file too short;", to_string(l.mode), l.stride);
            continue;
        }
        std::array<std::uint8_t, 16> head{};
        if (auto err = source->read(pvd_at + skip, head)) {
            return Unexpected<DiscError>{*err};
        }
        if (!is_pvd(head)) {
            tried += std::format(" {}/{}: no descriptor at offset {:#x};", to_string(l.mode), l.stride, pvd_at + skip);
            continue;
        }
        if (l.mode != SectorMode::cooked) {  // a raw layout must also show sync and mode in front of the descriptor
            std::array<std::uint8_t, 16> raw{};
            if (auto err = source->read(pvd_at, raw)) {
                return Unexpected<DiscError>{*err};
            }
            const unsigned want = l.mode == SectorMode::mode1_raw ? 1U : 2U;
            if (!std::equal(kSync.begin(), kSync.end(), raw.begin()) || raw[15] != want) {
                tried +=
                    std::format(" {}/{}: descriptor found but no sync/mode {};", to_string(l.mode), l.stride, want);
                continue;
            }
        }
        const DataTrack t{l.mode, l.stride, 0, sectors_in(source->size(), 0, l.stride)};
        OPENMOO2_LOG_DEBUG("formats", "{}: {} in sectors of {} bytes, {} sectors", log::untrusted(source->name()),
                           to_string(l.mode), l.stride, t.sectors);
        return DiscImage(std::move(source), t);
    }
    return fail(DiscErrorCode::not_a_volume, std::format("{}: not an ISO 9660 disc image (size {}); tried:{}",
                                                         source->name(), source->size(), tried));
}

// ---- cue sheet --------------------------------------------------------------------------------------------------

DiscResult<CueTrack> parse_cue(std::string_view text, std::string_view where) {
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);  // UTF-8 byte order mark
    }
    std::string current_file;
    bool have_file = false;
    CueTrack found;
    bool in_data_track = false;
    bool have_index = false;
    std::size_t line_no = 0;
    for (std::size_t pos = 0; pos <= text.size();) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view line = trim(text.substr(pos, end - pos));
        pos = end + 1;
        ++line_no;
        if (line.empty()) {
            continue;
        }
        const std::size_t sp = line.find_first_of(" \t");
        const std::string key = upper(sp == std::string_view::npos ? line : line.substr(0, sp));
        const std::string_view rest = sp == std::string_view::npos ? std::string_view{} : trim(line.substr(sp + 1));
        if (key == "FILE") {
            if (in_data_track) {
                break;  // the next file starts after the data track
            }
            std::string name;
            std::string_view type;
            if (!rest.empty() && rest.front() == '"') {
                const std::size_t close = rest.find('"', 1);
                if (close == std::string_view::npos) {
                    return fail(DiscErrorCode::bad_cue,
                                std::format("{}: line {}: unterminated quote in FILE", where, line_no));
                }
                name = std::string(rest.substr(1, close - 1));
                type = trim(rest.substr(close + 1));
            } else {
                const std::size_t cut = rest.find_last_of(" \t");
                name = std::string(cut == std::string_view::npos ? rest : trim(rest.substr(0, cut)));
                type = cut == std::string_view::npos ? std::string_view{} : trim(rest.substr(cut));
            }
            if (name.empty()) {
                return fail(DiscErrorCode::bad_cue, std::format("{}: line {}: FILE without a name", where, line_no));
            }
            if (!type.empty() && upper(type) != "BINARY") {
                return fail(DiscErrorCode::unsupported_format,
                            std::format("{}: line {}: FILE type '{}' is not supported (only BINARY images)", where,
                                        line_no, to_valid_utf8(type)));
            }
            current_file = std::move(name);
            have_file = true;
        } else if (key == "TRACK") {
            if (in_data_track) {
                break;  // the first data track is complete
            }
            const std::size_t cut = rest.find_first_of(" \t");
            const std::string mode = upper(cut == std::string_view::npos ? std::string_view{} : trim(rest.substr(cut)));
            if (mode == "AUDIO") {
                continue;
            }
            if (!have_file) {
                return fail(DiscErrorCode::bad_cue, std::format("{}: line {}: TRACK before any FILE", where, line_no));
            }
            if (mode == "MODE1/2048") {
                found.mode = SectorMode::cooked;
                found.sector_size = kUserSectorSize;
            } else if (mode == "MODE1/2352") {
                found.mode = SectorMode::mode1_raw;
                found.sector_size = kRawSectorSize;
            } else if (mode == "MODE2/2352") {
                found.mode = SectorMode::mode2_raw;
                found.sector_size = kRawSectorSize;
            } else {
                return fail(DiscErrorCode::unsupported_format,
                            std::format("{}: line {}: track mode '{}' is not supported (MODE1/2048, MODE1/2352 and "
                                        "MODE2/2352 are)",
                                        where, line_no, to_valid_utf8(mode)));
            }
            found.file = current_file;
            in_data_track = true;
        } else if (key == "INDEX" && in_data_track) {
            const std::size_t cut = rest.find_first_of(" \t");
            unsigned number = 0;
            std::uint64_t frames = 0;
            if (cut == std::string_view::npos || !parse_uint(rest.substr(0, cut), number) ||
                !parse_msf(trim(rest.substr(cut)), frames)) {
                return fail(DiscErrorCode::bad_cue,
                            std::format("{}: line {}: unreadable INDEX '{}' (expected 'INDEX nn mm:ss:ff')", where,
                                        line_no, to_valid_utf8(rest)));
            }
            if (number == 1) {
                found.index01_frames = frames;
                have_index = true;
            }
        }
    }
    if (!in_data_track) {
        return fail(DiscErrorCode::bad_cue,
                    std::format("{}: no data track (only audio tracks or no TRACK line)", where));
    }
    if (!have_index) {
        return fail(DiscErrorCode::bad_cue, std::format("{}: the data track has no INDEX 01", where));
    }
    OPENMOO2_LOG_DEBUG("formats", "{}: cue sheet, data track {} at frame {}", log::untrusted(where),
                       to_string(found.mode), found.index01_frames);
    return found;
}

// ---- MDS (Alcohol 120%) -----------------------------------------------------------------------------------------

namespace {

// Bounds-checked little-endian field reads. The first read outside the file records the error (with the field name)
// and every later read returns 0, so the caller checks once.
class MdsBytes {
public:
    MdsBytes(std::span<const std::uint8_t> bytes, std::string_view where) : d_(bytes), where_(where) {}

    template <class T>
    T get(std::uint64_t off, const char* field) {
        if (off > d_.size() || sizeof(T) > d_.size() - off) {
            if (!error_) {
                error_ = make_error(DiscErrorCode::unsupported_format,
                                    std::format("{}: field '{}' at offset {:#x} lies outside the file ({} bytes)",
                                                where_, field, off, d_.size()));
            }
            return 0;
        }
        std::uint64_t v = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            v |= static_cast<std::uint64_t>(d_[static_cast<std::size_t>(off) + i]) << (8 * i);
        }
        return static_cast<T>(v);
    }
    [[nodiscard]] const DiscStatus& error() const noexcept { return error_; }

private:
    std::span<const std::uint8_t> d_;
    std::string_view where_;
    DiscStatus error_{};
};

}  // namespace

DiscResult<MdsTrack> parse_mds(std::span<const std::uint8_t> bytes, std::string_view where) {
    static constexpr std::string_view kSignature = "MEDIA DESCRIPTOR";
    constexpr std::size_t kHeader = 0x58;
    if (bytes.size() < kHeader) {
        return fail(DiscErrorCode::unsupported_format,
                    std::format("{}: only {} bytes, too short for an MDS descriptor (header is {:#x})", where,
                                bytes.size(), kHeader));
    }
    if (!std::equal(kSignature.begin(), kSignature.end(), bytes.begin())) {
        return fail(DiscErrorCode::unsupported_format,
                    std::format("{}: offset 0: the signature is not 'MEDIA DESCRIPTOR'", where));
    }
    MdsBytes r(bytes, where);
    const unsigned major = r.get<std::uint8_t>(0x10, "version major");
    const unsigned minor = r.get<std::uint8_t>(0x11, "version minor");
    if (major != 1) {
        return fail(DiscErrorCode::unsupported_format,
                    std::format("{}: offset 0x10: MDS version {}.{} is not supported (1.x is)", where, major, minor));
    }
    const unsigned sessions = r.get<std::uint16_t>(0x14, "session count");
    if (sessions != 1) {
        return fail(
            DiscErrorCode::unsupported_format,
            std::format("{}: offset 0x14: {} sessions, only single-session images are supported", where, sessions));
    }
    const std::uint64_t session = r.get<std::uint32_t>(0x50, "session block offset");
    const unsigned blocks = r.get<std::uint8_t>(session + 10, "track block count");
    const std::uint64_t tracks = r.get<std::uint32_t>(session + 20, "track blocks offset");
    if (r.error()) {
        return Unexpected<DiscError>{*r.error()};
    }
    for (unsigned i = 0; i < blocks; ++i) {
        const std::uint64_t o = tracks + i * 80ULL;
        const unsigned mode = r.get<std::uint8_t>(o, "track mode");
        const unsigned point = r.get<std::uint8_t>(o + 4, "track point");
        if (r.error()) {
            return Unexpected<DiscError>{*r.error()};
        }
        if (point == 0 || point > 99 || mode == 0xA9) {
            continue;  // lead-in entries (0xA0..0xA2) and audio tracks
        }
        if (mode < 0xAA || mode > 0xAD) {
            return fail(DiscErrorCode::unsupported_format,
                        std::format("{}: offset {:#x}: track {} has the unknown mode {:#04x} (0xA9 audio, 0xAA "
                                    "mode 1, 0xAB-0xAD mode 2)",
                                    where, o, point, mode));
        }
        const std::uint64_t extra = r.get<std::uint32_t>(o + 12, "extra block offset");
        const unsigned stride = r.get<std::uint16_t>(o + 16, "sector size");
        MdsTrack t;
        t.file_offset = r.get<std::uint64_t>(o + 40, "start offset");
        t.sectors = r.get<std::uint32_t>(extra + 4, "track length");
        if (r.error()) {
            return Unexpected<DiscError>{*r.error()};
        }
        t.sector_size = stride;
        if (stride == kUserSectorSize) {
            t.mode = SectorMode::cooked;
        } else if (stride == kRawSectorSize || stride == kRawSectorSize + kSubchannelSize) {
            t.mode = mode == 0xAA ? SectorMode::mode1_raw : SectorMode::mode2_raw;
        } else {
            return fail(DiscErrorCode::unsupported_format,
                        std::format("{}: offset {:#x}: track {} has the sector size {} (2048, 2352 and 2448 are "
                                    "supported)",
                                    where, o + 16, point, stride));
        }
        OPENMOO2_LOG_DEBUG("formats", "{}: MDS track {} with {} sectors of {} bytes at offset {}",
                           log::untrusted(where), point, t.sectors, stride, t.file_offset);
        return t;
    }
    return fail(
        DiscErrorCode::unsupported_format,
        std::format("{}: no data track in the descriptor ({} track blocks at offset {:#x})", where, blocks, tracks));
}

// ---- opening ----------------------------------------------------------------------------------------------------

DiscResult<DiscImage> open_disc_image(const std::filesystem::path& path) {
    const std::string ext = extension_of(path);
    const std::string shown = path_text(path);
    OPENMOO2_LOG_DEBUG("formats", "opening disc image {}", log::path_str(path));
    // By extension: a cue sheet, an Alcohol pair, or a plain image whose sector layout is probed.
    if (ext == ".cue") {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec) {
            return fail(DiscErrorCode::io, std::format("{}: cannot get the file size: {}", shown, ec.message()));
        }
        if (size > kMaxCueBytes) {
            return fail(DiscErrorCode::bad_cue,
                        std::format("{}: {} bytes is too large for a cue sheet (limit {})", shown, size, kMaxCueBytes));
        }
        std::ifstream in(path, std::ios::binary);
        std::string text(static_cast<std::size_t>(size), '\0');
        if (!in || !in.read(text.data(), static_cast<std::streamsize>(text.size()))) {
            return fail(DiscErrorCode::io, std::format("{}: cannot read the cue sheet", shown));
        }
        const auto cue = parse_cue(text, shown);
        if (!cue) {
            return Unexpected<DiscError>{cue.error()};
        }
        const std::filesystem::path dir = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
        const std::string bin_name = base_name(cue->file);
        std::filesystem::path bin = dir / path_from_text(bin_name);
        if (std::error_code e1; !std::filesystem::is_regular_file(bin, e1)) {
            bin = dir / path_from_text(to_valid_utf8(bin_name));  // a sheet of an old Windows program (#1049)
        }
        if (std::error_code e2; !std::filesystem::is_regular_file(bin, e2)) {
            // The image may have been renamed after the sheet was written: the .bin with the sheet's stem fits.
            if (const auto alt = sibling(path, ".bin")) {
                bin = *alt;
            } else {
                return fail(DiscErrorCode::io,
                            std::format("{}: the cue sheet names '{}', which is not next to it (looked for '{}')",
                                        shown, to_valid_utf8(cue->file), path_text(bin)));
            }
        }
        auto source = open_file(bin);
        if (!source) {
            return Unexpected<DiscError>{source.error()};
        }
        const std::uint64_t offset = cue->index01_frames * cue->sector_size;
        const DataTrack t{cue->mode, cue->sector_size, offset, sectors_in((*source)->size(), offset, cue->sector_size)};
        if (t.sectors == 0) {
            return fail(DiscErrorCode::bad_cue,
                        std::format("{}: INDEX 01 at offset {:#x} lies beyond the end of '{}' ({} bytes)", shown,
                                    offset, path_text(bin), (*source)->size()));
        }
        return DiscImage(std::move(*source), t);
    }
    if (ext == ".mds" || ext == ".mdf") {
        const auto mdf_path = ext == ".mdf" ? std::optional(path) : sibling(path, ".mdf");
        const auto mds_path = ext == ".mds" ? std::optional(path) : sibling(path, ".mds");
        if (!mdf_path) {
            return fail(DiscErrorCode::io,
                        std::format("{}: the Alcohol descriptor has no .mdf data file next to it", shown));
        }
        auto source = open_file(*mdf_path);
        if (!source) {
            return Unexpected<DiscError>{source.error()};
        }
        if (!mds_path) {
            return sniff_disc_image(std::move(*source));  // data file alone: the layout is found by its descriptor
        }
        std::error_code ec;
        const auto size = std::filesystem::file_size(*mds_path, ec);
        if (ec) {
            return fail(DiscErrorCode::io,
                        std::format("{}: cannot get the file size: {}", path_text(*mds_path), ec.message()));
        }
        if (size > kMaxMdsBytes) {
            return fail(DiscErrorCode::unsupported_format,
                        std::format("{}: {} bytes is too large for an MDS descriptor (limit {})", path_text(*mds_path),
                                    size, kMaxMdsBytes));
        }
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        std::ifstream in(*mds_path, std::ios::binary);
        if (!in || !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
            return fail(DiscErrorCode::io, std::format("{}: cannot read the descriptor", path_text(*mds_path)));
        }
        const auto track = parse_mds(bytes, path_text(*mds_path));
        if (!track) {
            return Unexpected<DiscError>{track.error()};
        }
        const DataTrack t{track->mode, track->sector_size, track->file_offset,
                          sectors_in((*source)->size(), track->file_offset, track->sector_size)};
        if (t.sectors > kPvdSector) {
            DiscImage image(*source, t);
            std::array<std::uint8_t, kUserSectorSize> pvd{};
            if (!image.read_sector(kPvdSector, pvd) && is_pvd(pvd)) {
                return image;
            }
        }
        OPENMOO2_LOG_DEBUG("formats", "no volume where the descriptor says, probing the data file");
        // The descriptor's offset does not lead to a volume (a layout variant of the tool that wrote it): look at
        // the data file itself; the error then lists what was tried.
        return sniff_disc_image(std::move(*source));
    }
    if (ext == ".iso" || ext == ".bin" || ext == ".img" || ext == ".ccd") {
        std::filesystem::path file = path;
        if (ext == ".ccd") {
            const auto img = sibling(path, ".img");
            if (!img) {
                return fail(DiscErrorCode::io,
                            std::format("{}: the CloneCD control file has no .img next to it", shown));
            }
            file = *img;
        } else if (ext == ".bin") {
            if (const auto cue = sibling(path, ".cue")) {
                return open_disc_image(*cue);
            }
        }
        auto source = open_file(file);
        if (!source) {
            return Unexpected<DiscError>{source.error()};
        }
        return sniff_disc_image(std::move(*source));
    }
    return fail(
        DiscErrorCode::unsupported_format,
        std::format("{}: disc image type '{}' is not supported (ISO, BIN/CUE, IMG/CCD, MDS/MDF are); convert it or "
                    "copy the files of the disc into a folder",
                    shown, ext.empty() ? std::string("no extension") : ext));
}

}  // namespace openmoo2::formats
