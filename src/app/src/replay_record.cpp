// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's recording of a game (replay_record.hpp): the start state, then orders, turns and other changes as byte
// patches with check digests.
#include "openmoo2/app/replay_record.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <limits>
#include <string_view>
#include <tuple>
#include <utility>

#include "job_memory.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/pack.hpp"
#include "openmoo2/core/version.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/turn_calculation.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::app {
namespace {

// The record's magic and the limits a damaged or hostile record is held to.
constexpr std::string_view kMagic = "RPL1";
constexpr std::string_view kWideMagic = "RPL2";  // of a game for 13 empires; the rest is the same
// Of a game with more colony and ship slots (#1382): behind the star slots stand these two and whether it is wide.
constexpr std::string_view kRoomMagic = "RPL3";
// A long recording: parts of one of the three above, one behind the other, each with its size and its packed size (0 =
// it is not packed). Only these need it, so a program from before 2026-12-28 still reads every shorter one.
constexpr std::string_view kPackedMagic = "RPL4";
constexpr std::size_t kPackFrom = std::size_t{1} << 20U;  // so many bytes of entries are packed together
// Packed parts of one recording. This program writes some 130 at most; each costs far more memory than the three bytes
// it can have in a hostile file.
constexpr std::size_t kMostPacks = 1000;
constexpr std::size_t kMaxImage = std::size_t{4} << 20U;
constexpr std::size_t kMaxInTurn = 20'000;  // entries between two ends of a turn: far more than people give orders
constexpr std::uint64_t kMaxOptions = 1024;
constexpr std::uint64_t kAny = 0xFFFF'FFFF;
constexpr std::uint64_t kMaxEmpires = 16;
constexpr std::uint32_t kMaxStars = save::kMaxGameStarSlots;  // star numbers are bytes in the game's records
constexpr std::uint32_t kMaxPlanets = 5 * kMaxStars;
constexpr std::size_t kMaxText = 256;  // the program's version, the number of the rules, an id of a rule
constexpr std::size_t kMaxPrices = sim::kMostOrderText;
constexpr std::size_t kMaxHidden = save::kRemakeMaxTextSection;  // as the save's own section for them
constexpr std::size_t kGap = 6;  // shorter runs of equal bytes are cheaper to store than to skip

// Numbers are stored with 7 bits per byte, bytes and texts with their length first.
void put_number(ReplayBytes& out, std::uint64_t value) {
    while (value >= 0x80) {
        out.push_back(static_cast<std::uint8_t>(value | 0x80U));
        value >>= 7U;
    }
    out.push_back(static_cast<std::uint8_t>(value));
}

void put_bytes(ReplayBytes& out, std::span<const std::uint8_t> bytes) {
    put_number(out, bytes.size());
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void put_text(ReplayBytes& out, std::string_view text) {
    put_number(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}

// Reads with every length checked; after the first failure everything reads as zero.
class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> data) : data_(data) {}

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] bool at_end() const noexcept { return pos_ == data_.size(); }
    [[nodiscard]] std::size_t place() const noexcept { return pos_; }

    std::uint64_t number() {
        std::uint64_t value = 0;
        for (unsigned shift = 0; shift < 63; shift += 7) {
            const std::uint8_t b = byte();
            value |= std::uint64_t{b & 0x7FU} << shift;
            if (b < 0x80) {
                return value;
            }
        }
        ok_ = false;
        return 0;
    }
    // A field of at most `most`: anything larger is damage (and could not be written again as it was read).
    std::uint32_t upto(std::uint64_t most) {
        const std::uint64_t value = number();
        ok_ = ok_ && value <= most;
        return ok_ ? static_cast<std::uint32_t>(value) : 0;
    }
    std::uint8_t byte() {
        if (!ok_ || pos_ >= data_.size()) {
            ok_ = false;
            return 0;
        }
        return data_[pos_++];
    }
    std::span<const std::uint8_t> take(std::uint64_t size) {
        if (!ok_ || size > data_.size() - pos_) {
            ok_ = false;
            return {};
        }
        const auto out = data_.subspan(pos_, static_cast<std::size_t>(size));
        pos_ += static_cast<std::size_t>(size);
        return out;
    }
    ReplayBytes bytes() {
        const auto span = take(number());
        return {span.begin(), span.end()};
    }
    // A text of at most `most` bytes.
    std::string text(std::size_t most = kMaxText) {
        const auto span = take(upto(most));
        return {span.begin(), span.end()};
    }
    Sha256Digest digest() {
        Sha256Digest out{};
        const auto span = take(out.size());
        std::ranges::copy(span, out.begin());
        return out;
    }
    // Tables as a part has them: every number, whatever they are.
    ReplayTables tables() {
        ReplayTables t{.planet_slots = upto(kMaxPlanets),
                       .star_slots = upto(kMaxStars),
                       .wide = upto(1) != 0,
                       .colony_slots = upto(sim::kMostColonySlots),
                       .ship_slots = upto(sim::kMostShipSlots),
                       .image_size = upto(kMaxImage)};
        ok_ = ok_ && t.planet_slots >= save::kPlanetSlots && t.star_slots >= save::kStarSlots &&
              t.colony_slots >= save::kColonySlots && t.ship_slots >= save::kShipSlots;
        return t;
    }

private:
    std::span<const std::uint8_t> data_;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

// The tables of a game whose image has so many bytes.
ReplayTables tables_of(const save::SaveFile& game, std::size_t image_size) {
    const save::SaveLayout layout = save::SaveLayout::of(game);
    return {.planet_slots = static_cast<std::uint32_t>(layout.planet_slots),
            .star_slots = static_cast<std::uint32_t>(layout.star_slots),
            .wide = layout.wide,
            .colony_slots = static_cast<std::uint32_t>(layout.colony_slots),
            .ship_slots = static_cast<std::uint32_t>(layout.ship_slots),
            .image_size = static_cast<std::uint32_t>(image_size)};
}

// A turn that waits in the save brings the invaders' tables it began with, but only after the recording has begun.
bool turn_waits(const Session& session) {
    return session.sidecar && !session.sidecar->turn.empty();
}

// The lines about the orders of the running turn as an entry; no lines say that nothing is hidden any more.
ReplayEntry hidden_entry(const save::SaveFile& game, const std::vector<std::string>& lines) {
    ReplayEntry out{
        .kind = ReplayEntry::Kind::hidden, .stardate = save::full_stardate(game), .rng = game.header.rng_seed};
    for (const std::string& line : lines) {
        if (!out.data.empty()) {
            out.data.push_back('\n');
        }
        out.data.insert(out.data.end(), line.begin(), line.end());
    }
    return out;
}

// What the orders before this image hide (#1993): nothing in most games.
std::optional<ReplayEntry> hidden_at(const save::SaveFile& game) {
    const auto lines = save::before_orders_lines(game);
    return lines.empty() ? std::nullopt : std::optional{hidden_entry(game, lines)};
}

// The same behind a change that is no order of the recording, when it hides something else than before.
std::optional<ReplayEntry> hidden_since(const save::SaveFile& before, const save::SaveFile& now) {
    auto lines = save::before_orders_lines(now);
    return lines == save::before_orders_lines(before) ? std::nullopt : std::optional{hidden_entry(now, lines)};
}

// Only a Remake game can be recorded.
bool can_record(const Session& session) {
    return session.game_is_remake() && session.save && session.rules;
}

}  // namespace

save::SaveLayout ReplayTables::layout() const noexcept {
    return {.planet_slots = planet_slots,
            .star_slots = star_slots,
            .wide = wide,
            .colony_slots = colony_slots,
            .ship_slots = ship_slots};
}

ReplayTables last_tables(const ReplayRecord& record) {
    ReplayTables out = record.tables;
    for (const ReplayEntry& e : record.entries) {
        if (e.kind == ReplayEntry::Kind::program) {
            if (const auto part = parse_replay_part(e.data)) {
                out = part->tables.value_or(out);
            }
        }
    }
    return out;
}

// The differences of two images of one size as runs of (bytes skipped, bytes).
ReplayBytes replay_patch(std::span<const std::uint8_t> from, std::span<const std::uint8_t> to) {
    ReplayBytes out;
    const std::size_t size = std::min(from.size(), to.size());
    std::size_t done = 0;  // the end of the run before
    std::size_t i = 0;
    while (i < size) {
        if (from[i] == to[i]) {
            ++i;
            continue;
        }
        std::size_t end = i + 1;
        for (std::size_t k = end; k < size && k < end + kGap; ++k) {
            if (from[k] != to[k]) {
                end = k + 1;
            }
        }
        put_number(out, i - done);
        put_bytes(out, to.subspan(i, end - i));
        done = i = end;
    }
    return out;
}

// Applies such a patch; false when it does not fit.
bool apply_replay_patch(ReplayBytes& image, std::span<const std::uint8_t> patch) {
    Reader in(patch);
    std::size_t at = 0;
    while (!in.at_end()) {
        const std::uint64_t skip = in.number();
        const auto run = in.take(in.number());
        if (!in.ok() || skip > image.size() - at || run.size() > image.size() - at - skip) {
            return false;
        }
        at += static_cast<std::size_t>(skip);
        std::ranges::copy(run, image.begin() + static_cast<std::ptrdiff_t>(at));
        at += run.size();
    }
    return true;
}

// The save as the bytes that are recorded; empty on failure.
ReplayBytes replay_image(const save::SaveFile& game) {
    auto bytes = save::serialize_save(game, "replay");
    if (!bytes) {
        OPENMOO2_LOG_WARN("app", "replay: {}", bytes.error().message);
        return {};
    }
    return {bytes->begin(), bytes->end()};
}

Sha256Digest replay_digest(std::span<const std::uint8_t> image) {
    Sha256 sha;
    sha.update(image);
    return sha.finish();
}

ReplayProgram read_replay_program(std::string_view text) {
    ReplayProgram out;
    // From the end: " turns 1", then " build 3f2a91c04d"; what is left is the version.
    const auto cut = [&text](std::string_view word) -> std::string_view {
        const std::size_t at = text.find(word);
        if (at == std::string_view::npos) {
            return {};
        }
        const std::string_view value = text.substr(at + word.size());
        text = text.substr(0, at);
        return value;
    };
    const std::string_view turns = cut(" turns ");
    if (std::from_chars(turns.data(), turns.data() + turns.size(), out.turns).ec != std::errc{}) {
        out.turns = 0;
    }
    out.build = cut(" build ");
    out.version = text;
    return out;
}

std::string this_replay_program() {
    return std::format("{} turns {}", full_version(), sim::kTurnCalculation);
}

ReplayBytes encode_replay_part(const ReplayPart& part) {
    ReplayBytes out;
    put_text(out, part.version);
    put_text(out, part.rules_hash);
    put_number(out, part.language);
    put_text(out, part.invader_prices);
    put_bytes(out, part.start);
    if (part.options || part.tables) {
        const std::vector<std::string> options = part.options.value_or(std::vector<std::string>{});
        put_number(out, options.size());
        for (const std::string& o : options) {
            put_text(out, o);
        }
    }
    if (part.tables) {
        const ReplayTables& t = *part.tables;
        for (const std::uint32_t n :
             {t.planet_slots, t.star_slots, t.wide ? 1U : 0U, t.colony_slots, t.ship_slots, t.image_size}) {
            put_number(out, n);
        }
    }
    return out;
}

std::optional<ReplayPart> parse_replay_part(std::span<const std::uint8_t> data) {
    Reader in(data);
    ReplayPart part;
    part.version = in.text();
    part.rules_hash = in.text();
    part.language = in.upto(kAny);
    part.invader_prices = in.text(kMaxPrices);
    part.start = in.bytes();
    if (in.ok() && !in.at_end()) {
        const std::uint32_t options = in.upto(kMaxOptions);
        part.options.emplace();
        for (std::uint32_t n = 0; n < options && in.ok(); ++n) {
            part.options->push_back(in.text());
        }
    }
    if (in.ok() && !in.at_end()) {
        part.tables = in.tables();
        if (part.start.empty()) {
            return std::nullopt;  // other tables without the game in them
        }
    }
    return in.ok() && in.at_end() ? std::optional{std::move(part)} : std::nullopt;
}

std::vector<std::string> hidden_lines(const ReplayEntry& entry) {
    std::vector<std::string> out;
    if (entry.kind != ReplayEntry::Kind::hidden) {
        return out;
    }
    for (auto at = entry.data.begin(); at != entry.data.end();) {
        const auto end = std::find(at, entry.data.end(), std::uint8_t{'\n'});
        out.emplace_back(at, end);
        at = end == entry.data.end() ? end : end + 1;
    }
    return out;
}

namespace {

// Everything of a recording before the number of its entries.
ReplayBytes beginning_of(const ReplayRecord& r) {
    const bool room = r.tables.colony_slots != save::kColonySlots || r.tables.ship_slots != save::kShipSlots;
    const std::string_view magic = room ? kRoomMagic : r.tables.wide ? kWideMagic : kMagic;
    ReplayBytes out(magic.begin(), magic.end());
    put_text(out, r.version);
    put_text(out, r.rules_hash);
    put_number(out, r.language);
    put_number(out, r.options.size());
    for (const std::string& o : r.options) {
        put_text(out, o);
    }
    put_number(out, r.tables.planet_slots);
    put_number(out, r.tables.star_slots);
    if (room) {
        put_number(out, r.tables.colony_slots);
        put_number(out, r.tables.ship_slots);
        out.push_back(r.tables.wide ? 1 : 0);
    }
    put_number(out, r.tables.image_size);
    put_bytes(out, r.start);
    put_text(out, r.invader_prices);
    return out;
}

void put_entry(ReplayBytes& out, const ReplayEntry& e) {
    out.push_back(static_cast<std::uint8_t>(e.kind));
    put_number(out, e.stardate);
    put_number(out, e.rng);
    put_bytes(out, e.data);
    if (e.kind == ReplayEntry::Kind::turn || e.kind == ReplayEntry::Kind::taken) {
        put_number(out, e.options);
        put_number(out, static_cast<std::uint64_t>(std::int64_t{e.council_winner} + 1));
        out.push_back(e.over ? 1 : 0);
        put_text(out, e.invader_prices);
        out.insert(out.end(), e.after.begin(), e.after.end());
    }
}

// How many bytes put_number and put_entry write.
std::size_t size_of(std::uint64_t value) noexcept {
    std::size_t out = 1;
    for (; value >= 0x80; value >>= 7U) {
        ++out;
    }
    return out;
}
std::size_t size_of(const ReplayEntry& e) noexcept {
    std::size_t out = 1 + size_of(e.stardate) + size_of(e.rng) + size_of(e.data.size()) + e.data.size();
    if (e.kind == ReplayEntry::Kind::turn || e.kind == ReplayEntry::Kind::taken) {
        out += size_of(e.options) + size_of(static_cast<std::uint64_t>(std::int64_t{e.council_winner} + 1)) + 1 +
               size_of(e.invader_prices.size()) + e.invader_prices.size() + e.after.size();
    }
    return out;
}

// Whether a reader takes so many entries: in all, and between two ends of a turn.
bool readable(std::span<const ReplayEntry> entries, std::span<const ReplayEntry> added) noexcept {
    std::size_t in_turn = 0;
    const auto takes = [&in_turn](const ReplayEntry& e) {
        const bool turn = e.kind == ReplayEntry::Kind::turn || e.kind == ReplayEntry::Kind::taken;
        in_turn = turn ? 0 : in_turn + 1;
        return in_turn <= kMaxInTurn;
    };
    return entries.size() + added.size() <= kMostReplayEntries && std::ranges::all_of(entries, takes) &&
           std::ranges::all_of(added, takes);
}

std::shared_ptr<const ReplayPack> packed(const ReplayBytes& bytes, std::size_t entries) {
    return std::make_shared<const ReplayPack>(
        ReplayPack{.entries = entries, .size = bytes.size(), .bytes = pack_bytes(bytes)});
}

Unexpected<std::string> damaged(std::string_view what) {
    return Unexpected<std::string>{std::format("the recording is damaged ({})", what)};
}

// Where the parts of a recording lie in its bytes.
struct ReplayPlaces {
    std::size_t count = 0;            // the number of its entries, behind the beginning
    std::vector<std::size_t> ends{};  // of the number, then of each entry
};

}  // namespace

// The record as bytes, with the digest of the last state.
ReplayBytes encode_replay(const ReplayRecord& r, const Sha256Digest& end) {
    ReplayBytes out = beginning_of(r);
    put_number(out, r.entries.size());
    for (const ReplayEntry& e : r.entries) {
        put_entry(out, e);
    }
    out.insert(out.end(), end.begin(), end.end());
    return out;
}

// One that is not packed. `places` (when given) gets where its parts lie.
static Expected<ReadReplay, std::string> parse_plain(std::span<const std::uint8_t> bytes, ReplayPlaces* places) {
    if (bytes.size() > kMostReplayBytes) {
        return damaged("size");
    }
    Reader in(bytes);
    const auto magic = in.take(kMagic.size());
    const bool wide = in.ok() && std::ranges::equal(magic, kWideMagic);
    const bool room = in.ok() && std::ranges::equal(magic, kRoomMagic);
    if (!in.ok() || (!wide && !room && !std::ranges::equal(magic, kMagic))) {
        if (in.ok() && magic[3] > kPackedMagic[3] && magic[3] <= '9' &&
            std::ranges::equal(magic.first(3), kMagic.substr(0, 3))) {
            return Unexpected<std::string>{"the recording was written by a newer version of OpenMOO2"};
        }
        return damaged("start");
    }
    ReadReplay out;
    out.record.tables.wide = wide;
    ReplayRecord& r = out.record;
    r.version = in.text();
    r.rules_hash = in.text();
    r.language = in.upto(kAny);
    const std::uint64_t options = in.number();
    if (options > kMaxOptions) {
        return damaged("options");
    }
    for (std::uint64_t n = 0; n < options && in.ok(); ++n) {
        r.options.push_back(in.text());
    }
    r.tables.planet_slots = in.upto(kMaxPlanets);
    r.tables.star_slots = in.upto(kMaxStars);
    if (room) {
        r.tables.colony_slots = in.upto(sim::kMostColonySlots);
        r.tables.ship_slots = in.upto(sim::kMostShipSlots);
        r.tables.wide = in.byte() != 0;
        if (r.tables.colony_slots < save::kColonySlots || r.tables.ship_slots < save::kShipSlots) {
            return damaged("tables");
        }
    }
    r.tables.image_size = in.upto(kMaxImage);
    r.start = in.bytes();
    r.invader_prices = in.text(kMaxPrices);
    if (places != nullptr) {
        places->count = in.place();
    }
    const std::uint64_t count = in.number();
    if (!in.ok() || count > kMostReplayEntries) {
        return damaged("header");
    }
    if (places != nullptr) {
        places->ends.push_back(in.place());
    }
    std::size_t in_turn = 0;
    for (std::uint64_t n = 0; n < count && in.ok(); ++n) {
        ReplayEntry e;
        const std::uint8_t kind = in.byte();
        if (kind > static_cast<std::uint8_t>(ReplayEntry::Kind::hidden)) {
            return damaged("entry kind");
        }
        e.kind = static_cast<ReplayEntry::Kind>(kind);
        e.stardate = in.upto(kAny);
        e.rng = in.upto(kAny);
        e.data = in.bytes();
        if (e.kind == ReplayEntry::Kind::order && e.data.size() > sim::kMostOrderText) {
            return damaged("order");
        }
        if (e.kind == ReplayEntry::Kind::hidden && e.data.size() > kMaxHidden) {
            return damaged("hidden orders");
        }
        if (e.kind == ReplayEntry::Kind::turn || e.kind == ReplayEntry::Kind::taken) {
            e.options = static_cast<std::uint16_t>(in.upto(0xFFFF));
            e.council_winner = static_cast<std::int32_t>(in.upto(kMaxEmpires)) - 1;  // 0 = none
            e.over = in.byte() != 0;
            e.invader_prices = in.text(kMaxPrices);
            e.after = in.digest();
            in_turn = 0;
        } else if (++in_turn > kMaxInTurn) {
            return damaged("entries of a turn");
        }
        if (in.ok() && e.kind == ReplayEntry::Kind::jobs &&
            !jobs_from_text(std::string{e.data.begin(), e.data.end()})) {
            return damaged("job values");
        }
        if (in.ok() && e.kind == ReplayEntry::Kind::program && !parse_replay_part(e.data)) {
            return damaged("program");
        }
        r.entries.push_back(std::move(e));
        if (places != nullptr) {
            places->ends.push_back(in.place());
        }
    }
    out.end = in.digest();
    if (!in.ok() || !in.at_end()) {
        return damaged("length");
    }
    return out;
}

Expected<ReadReplay, std::string> parse_replay(std::span<const std::uint8_t> bytes) {
    Reader in(bytes);
    if (!std::ranges::equal(in.take(kPackedMagic.size()), kPackedMagic)) {
        return parse_plain(bytes, nullptr);
    }
    // All parts unpacked are a recording as before.
    struct Part {
        std::size_t begin = 0, end = 0;
        std::span<const std::uint8_t> packed{};
    };
    ReplayBytes plain;
    std::vector<Part> parts;
    while (!in.at_end()) {
        const std::uint64_t size = in.number();
        const std::uint64_t packed_size = in.number();
        const std::size_t begin = plain.size();
        if (!in.ok() || size == 0 || size > kMostReplayBytes - begin) {
            return damaged("size of a part");
        }
        const auto part = in.take(packed_size == 0 ? size : packed_size);
        if (!in.ok()) {
            return damaged("a part is cut off");
        }
        if (packed_size == 0) {
            plain.insert(plain.end(), part.begin(), part.end());
        } else if (parts.size() == kMostPacks) {
            return damaged("number of packed parts");
        } else if (unpack_bytes(part, static_cast<std::size_t>(size), plain)) {
            parts.push_back({.begin = begin, .end = plain.size(), .packed = part});
        } else {
            return damaged("a packed part");
        }
    }
    ReplayPlaces places;
    auto out = parse_plain(plain, &places);
    if (!out) {
        return out;
    }
    // The parts are kept as they are, when they are the beginning and then whole entries without a gap.
    std::size_t entries = 0;
    for (const Part& p : parts) {
        const bool first = out->packs.empty();
        if (first ? p.begin != 0 || p.end != places.count : p.begin != places.ends[entries]) {
            break;
        }
        if (!first) {
            const auto end = std::ranges::lower_bound(places.ends, p.end);
            if (end == places.ends.end() || *end != p.end) {
                break;
            }
            entries = static_cast<std::size_t>(end - places.ends.begin());
        }
        out->packs.push_back(std::make_shared<const ReplayPack>(
            ReplayPack{.entries = entries, .size = p.end - p.begin, .bytes = {p.packed.begin(), p.packed.end()}}));
    }
    return out;
}

void ReplayRecorder::reset() noexcept {
    record_.reset();
    packs_.clear();
    left_out_ = told_ = false;
    anchor_.reset();
    player_fresh_ = false;
    player_jobs_.reset();
    own_tables_ = false;
    screen_order_.reset();
}

// Begins a new recording at the current state.
void ReplayRecorder::start(const Session& session) {
    const ReplayBytes image = replay_image(*session.save);
    if (image.empty()) {
        OPENMOO2_LOG_DEBUG("app", "replay: no image of the game, nothing is recorded");
        return;
    }
    ReplayRecord r;
    r.version = this_replay_program();
    r.rules_hash = rules_identity(session).rules_hash;
    if (session.assets) {
        r.language = static_cast<std::uint32_t>(session.assets->language());
    }
    r.options = sim::saved_options(sim::rule_option_registry(),
                                   session.sidecar ? session.sidecar->options : std::vector<std::string>{});
    r.tables = tables_of(*session.save, image.size());
    r.start = replay_patch(ReplayBytes(image.size(), 0), image);
    if (session.invader_prices) {
        r.invader_prices = format_invader_prices(*session.invader_prices);
    }
    if (auto hidden = hidden_at(*session.save)) {
        r.entries.push_back(std::move(*hidden));  // it begins inside a turn
    }
    record_ = std::move(r);
    screen_order_.reset();
    packs_.clear();
    left_out_ = told_ = false;
    player_fresh_ = true;
    OPENMOO2_LOG_DEBUG("app", "replay: a recording starts, image {} bytes", r.tables.image_size);
    anchor_ = session.save;
}

// Goes on with the recording a save brought, when it ends with that very game.
void ReplayRecorder::load(const Session& session, std::span<const std::uint8_t> bytes) {
    reset();
    if (!can_record(session)) {
        return;
    }
    if (!bytes.empty()) {
        auto read = parse_replay(bytes);
        if (!read) {
            OPENMOO2_LOG_WARN("app", "replay: {}; the recording is given up", read.error());
        } else if (const ReplayBytes image = replay_image(*session.save);
                   replay_digest(image) != read->end ||
                   last_tables(read->record) != tables_of(*session.save, image.size())) {
            OPENMOO2_LOG_WARN("app", "replay: the recording ends with another game; it is given up");
        } else {
            OPENMOO2_LOG_DEBUG("app", "replay: the save's recording goes on, {} entries", read->record.entries.size());
            record_ = std::move(read->record);
            packs_ = std::move(read->packs);
            if (packs_.size() > kMostPacks / 2) {
                packs_.clear();  // not from this program: packed anew, so there is room for all that come
            }
            anchor_ = session.save;
            const bool unsaved = !rule_option_on(session, "fix.invaders.tables_in_save");
            own_tables_ = unsaved;
            take_over(session);
            own_tables_ = own_tables_ || (unsaved && turn_waits(session));
            pack_old();
            return;
        }
    }
    if (session.comforts.replays) {
        start(session);
        own_tables_ = turn_waits(session) && !rule_option_on(session, "fix.invaders.tables_in_save");
    }
}

// Who recorded last, and is it another program than this one?
void ReplayRecorder::take_over(const Session& session) {
    ReplayPart last{.version = record_->version, .rules_hash = record_->rules_hash, .language = record_->language};
    for (const ReplayEntry& e : record_->entries) {
        if (auto part = e.kind == ReplayEntry::Kind::program ? parse_replay_part(e.data) : std::nullopt) {
            last = std::move(*part);
        }
    }
    ReplayPart here{
        .version = this_replay_program(),
        .rules_hash = rules_identity(session).rules_hash,
        .language = session.assets ? static_cast<std::uint32_t>(session.assets->language()) : last.language};
    if (last.version == here.version && last.rules_hash == here.rules_hash && last.language == here.language) {
        return;
    }
    const bool otherwise = read_replay_program(last.version).turns != sim::kTurnCalculation;
    const bool new_start = otherwise || last.rules_hash != here.rules_hash || last.language != here.language;
    if (new_start) {
        begin_anew(session, here);
    }
    OPENMOO2_LOG_INFO("app", "replay: recorded so far by {}, now by {}{}", log::untrusted(last.version), here.version,
                      !new_start  ? ""
                      : otherwise ? "; turns are calculated differently, it can be watched anew from here"
                                  : "; other rule tables or data, it can be watched anew from here");
    add_part(session, here);
}

void ReplayRecorder::begin_anew(const Session& session, ReplayPart& here) {
    save::SaveFile game = *session.save;
    (void)save::mend_links(game, false);  // the file as it was read may name what is not there; nobody plays that
    if (session.names_in && session.program_is_remake()) {  // its names are in other signs (#2149); Classic keeps them
        turn_names(game, *session.names_in, names_language(session));
    }
    const ReplayBytes image = replay_image(game);
    here.start = replay_patch(ReplayBytes(image.size(), 0), image);
    if (session.invader_prices) {
        here.invader_prices = format_invader_prices(*session.invader_prices);
    }
    player_fresh_ = true;  // whoever plays it takes this image
    own_tables_ = false;   // and these tables
    // What follows goes on from this image: with the old names a part with longer tables (lengthen) would have them.
    anchor_ = std::make_shared<const save::SaveFile>(std::move(game));
}

void ReplayRecorder::add_part(const Session& session, const ReplayPart& here) {
    record_->entries.push_back({.kind = ReplayEntry::Kind::program,
                                .stardate = save::full_stardate(*session.save),
                                .rng = session.save->header.rng_seed,
                                .data = encode_replay_part(here)});
    if (auto hidden = here.start.empty() ? std::nullopt : hidden_at(*anchor_)) {
        record_->entries.push_back(std::move(*hidden));
    }
}

void ReplayRecorder::rules_changed(const Session& session) {
    catch_up(session);  // what the change has put right in the game
    if (!record_) {
        return;
    }
    ReplayPart here{
        .version = this_replay_program(),
        .rules_hash = rules_identity(session).rules_hash,
        .language = session.assets ? static_cast<std::uint32_t>(session.assets->language()) : 0,
        .options = sim::saved_options(sim::rule_option_registry(),
                                      session.sidecar ? session.sidecar->options : std::vector<std::string>{})};
    begin_anew(session, here);
    player_jobs_.reset();
    add_part(session, here);
    OPENMOO2_LOG_DEBUG("app", "replay: the rules changed, the recording begins anew at entry {}",
                       record_->entries.size());
}

// A loaded game may get longer tables (#1789). The recording goes on with them: a part of its own holds the game in
// them, so everything before it can still be watched.
std::optional<ReplayRecorder::Longer> ReplayRecorder::lengthen(const Session& session, const save::SaveFile& anchor,
                                                               std::size_t image_size) const {
    auto longer = std::make_shared<save::SaveFile>(anchor);
    if (!save::give_planets_room(*longer)) {
        return std::nullopt;
    }
    (void)save::mend_links(*longer, false);  // as the loaded game: nobody plays an image that names what is not there
    const ReplayBytes image = replay_image(*longer);
    if (image.empty() || image.size() != image_size) {
        return std::nullopt;
    }
    ReplayPart here{
        .version = this_replay_program(),
        .rules_hash = rules_identity(session).rules_hash,
        .language = session.assets ? static_cast<std::uint32_t>(session.assets->language()) : 0,
        .options = sim::saved_options(sim::rule_option_registry(),
                                      session.sidecar ? session.sidecar->options : std::vector<std::string>{}),
        .tables = tables_of(*longer, image.size())};
    here.start = replay_patch(ReplayBytes(image.size(), 0), image);
    if (session.invader_prices) {
        here.invader_prices = format_invader_prices(*session.invader_prices);
    }
    ReplayEntry part{.kind = ReplayEntry::Kind::program,
                     .stardate = save::full_stardate(*longer),
                     .rng = longer->header.rng_seed,
                     .data = encode_replay_part(here)};
    auto hidden = hidden_at(*longer);
    return Longer{.game = std::move(longer), .part = std::move(part), .hidden = std::move(hidden)};
}

// Records changes made outside of orders and turns since the last entry.
void ReplayRecorder::catch_up(const Session& session) {
    if (!can_record(session)) {
        reset();
        return;
    }
    if (!record_) {
        if (session.comforts.replays) {
            start(session);
        }
        return;
    }
    if (anchor_ == session.save) {
        return;
    }
    ReplayBytes from = replay_image(*anchor_);
    const ReplayBytes to = replay_image(*session.save);
    if (from.size() != to.size() && !to.empty()) {
        if (auto longer = lengthen(session, *anchor_, to.size())) {
            record_->entries.push_back(std::move(longer->part));
            if (longer->hidden) {
                record_->entries.push_back(std::move(*longer->hidden));
            }
            OPENMOO2_LOG_DEBUG("app", "replay: the game has longer tables from entry {} on", record_->entries.size());
            anchor_ = std::move(longer->game);
            from = replay_image(*anchor_);
            player_fresh_ = true;  // whoever plays it takes that image and its invaders' tables
            own_tables_ = false;
            player_jobs_.reset();
        }
    }
    if (from.size() != to.size() || to.empty()) {
        start(session);
        return;
    }
    if (ReplayBytes patch = replay_patch(from, to); !patch.empty()) {
        OPENMOO2_LOG_TRACE("app", "replay: change of {} bytes", patch.size());
        record_->entries.push_back({.kind = ReplayEntry::Kind::change,
                                    .stardate = save::full_stardate(*session.save),
                                    .rng = session.save->header.rng_seed,
                                    .data = std::move(patch)});
        player_fresh_ = true;
    }
    if (auto hidden = hidden_since(*anchor_, *session.save)) {
        record_->entries.push_back(std::move(*hidden));
    }
    anchor_ = session.save;
}

// Writes the job values down when a player of the recording would have others here.
void ReplayRecorder::jobs(const Session& session, const sim::JobMemory& before, bool fresh,
                          const sim::JobMemory& after) {
    if (!can_record(session) || !record_) {
        return;
    }
    const bool same = player_fresh_ ? fresh : player_jobs_ == before;
    if (!same) {
        const std::string text = jobs_text(before);
        OPENMOO2_LOG_TRACE("app", "replay: job values recorded, entry {}: {}", record_->entries.size(), text);
        record_->entries.push_back({.kind = ReplayEntry::Kind::jobs,
                                    .stardate = save::full_stardate(*session.save),
                                    .rng = session.save->header.rng_seed,
                                    .data = {text.begin(), text.end()}});
    }
    player_fresh_ = false;
    player_jobs_ = after;
}

void ReplayRecorder::screen_order(const sim::Command& command) {
    if (!record_) {
        screen_order_.reset();
        return;
    }
    if (screen_order_ && screen_order_->player == command.player && screen_order_->after == record_->entries.size()) {
        record_->entries.resize(screen_order_->before);
        player_fresh_ = screen_order_->fresh;
        player_jobs_ = screen_order_->jobs;
        anchor_ = screen_order_->anchor_before;
        *screen_order_->replaced = true;
    }
    screen_order_ = {.player = command.player,
                     .before = record_->entries.size(),
                     .anchor_before = anchor_,
                     .replaced = std::make_shared<bool>(false),
                     .fresh = player_fresh_,
                     .jobs = player_jobs_};
}

// Records one order.
void ReplayRecorder::ordered(const Session& session, const sim::Command& command) {
    if (!can_record(session) || !record_) {
        return;
    }
    const std::string text = sim::to_text(command);
    if ((anchor_ && !anchor_->campaign_marks.empty()) || text.size() > sim::kMostOrderText) {
        // What a campaign holds (a treaty that is locked) counts in an order and is not in the image a player of the
        // recording has. And who plays a recording takes no text as long as that of a list with very many refits
        // (#1332). So the next step records what the order left, as a change.
        OPENMOO2_LOG_TRACE("app", "replay: order of {} characters, recorded as a change", text.size());
        player_fresh_ = false;
        player_jobs_.reset();
        screen_order_.reset();
        return;
    }
    OPENMOO2_LOG_TRACE("app", "replay: order recorded, entry {}", record_->entries.size());
    record_->entries.push_back({.kind = ReplayEntry::Kind::order,
                                .stardate = save::full_stardate(*session.save),
                                .rng = session.save->header.rng_seed,
                                .data = {text.begin(), text.end()}});
    anchor_ = session.save;
    if (screen_order_ && std::holds_alternative<sim::OpenBuildScreen>(command.order)) {
        screen_order_->after = record_->entries.size();
    }
}

// Records a turn: its entry from the turn run plus the digest of the state after.
void ReplayRecorder::turned(const Session& session, ReplayEntry entry, const save::SaveFile& before) {
    if (!can_record(session) || !record_) {
        return;
    }
    const ReplayBytes to = replay_image(*session.save);
    entry.stardate = save::full_stardate(before);
    entry.rng = session.save->header.rng_seed;
    if (std::exchange(own_tables_, false) && entry.kind == ReplayEntry::Kind::turn) {
        OPENMOO2_LOG_DEBUG("app", "replay: the first turn after a load is kept as it was, for the invaders' tables");
        entry.kind = ReplayEntry::Kind::taken;
        if (session.invader_prices) {
            entry.invader_prices = format_invader_prices(*session.invader_prices);
        }
    }
    if (entry.kind == ReplayEntry::Kind::taken) {
        entry.data = replay_patch(replay_image(before), to);
        player_fresh_ = true;  // it is taken as an image
    }
    entry.after = replay_digest(to);
    OPENMOO2_LOG_DEBUG("app", "replay: turn of stardate {} recorded, kind {}", entry.stardate,
                       static_cast<int>(entry.kind));
    record_->entries.push_back(std::move(entry));
    anchor_ = session.save;
    pack_old();
}

void ReplayRecorder::pack_old() {
    const std::vector<ReplayEntry>& all = record_->entries;
    std::size_t begin = packs_.empty() ? 0 : packs_.back()->entries;
    std::size_t rest = 0;  // bytes of the entries from `begin` on
    for (std::size_t n = begin; n < all.size(); ++n) {
        rest += size_of(all[n]);
    }
    if (packs_.empty() && rest >= kPackFrom) {
        packs_.push_back(packed(beginning_of(*record_), 0));
    }
    while (rest >= kPackFrom) {
        ReplayBytes part;
        std::size_t n = begin;
        for (; n < all.size() && part.size() < kPackFrom; ++n) {
            put_entry(part, all[n]);
            rest -= size_of(all[n]);
        }
        packs_.push_back(packed(part, n));
        OPENMOO2_LOG_DEBUG("app", "replay: entries {} to {} are packed, {} bytes as {}", begin, n - 1, part.size(),
                           packs_.back()->bytes.size());
        begin = n;
    }
}

bool ReplayRecorder::fits() const noexcept {
    if (!record_) {
        return true;
    }
    // As encode() adds it up. Without packed parts it is far below the limit.
    const std::vector<ReplayEntry>& all = record_->entries;
    std::size_t size = size_of(all.size()) + std::tuple_size_v<Sha256Digest>;
    for (const auto& p : packs_) {
        size += p->size;
    }
    for (std::size_t n = packs_.empty() ? 0 : packs_.back()->entries; n < all.size(); ++n) {
        size += size_of(all[n]);
    }
    return size <= kMostReplayBytes && readable(all, {});
}

bool ReplayRecorder::outgrown() noexcept {
    return !told_ && (left_out_ || !fits()) && !std::exchange(told_, true);
}

// The recording to write into a save, brought up to the written state.
ReplayBytes ReplayRecorder::encode(const Session& session, const save::SaveFile& written, const Mark* until) const {
    if (!can_record(session) || !record_) {
        return {};
    }
    const std::vector<ReplayEntry>& all = record_->entries;
    const Mark place = until != nullptr ? place_of(*until) : Mark{};
    until = until != nullptr ? &place : nullptr;
    if (until != nullptr && (until->entries > all.size() || !until->anchor)) {
        until = nullptr;  // as back_to: no place of this recording
    }
    const std::size_t entries = until != nullptr ? until->entries : all.size();
    const ReplayBytes to = replay_image(written);
    // Marks made since the last step and the name of the save go with it, without changing the recorder.
    std::vector<ReplayEntry> added;
    const save::SaveFile& anchor = until != nullptr ? *until->anchor : *anchor_;
    ReplayBytes from = replay_image(anchor);
    std::shared_ptr<const save::SaveFile> lengthened;
    if (from.size() != to.size() && !to.empty()) {  // loaded, and saved before anything was done
        if (auto longer = lengthen(session, anchor, to.size())) {
            from = replay_image(*longer->game);
            added.push_back(std::move(longer->part));
            if (longer->hidden) {
                added.push_back(std::move(*longer->hidden));
            }
            lengthened = std::move(longer->game);
        }
    }
    if (from.size() != to.size() || to.empty()) {
        return {};
    }
    if (ReplayBytes patch = replay_patch(from, to); !patch.empty()) {
        added.push_back({.kind = ReplayEntry::Kind::change,
                         .stardate = save::full_stardate(written),
                         .rng = written.header.rng_seed,
                         .data = std::move(patch)});
    }
    if (auto hidden = hidden_since(lengthened ? *lengthened : anchor, written)) {
        added.push_back(std::move(*hidden));
    }
    // The packed parts up to that place, then the entries behind them.
    const auto unusable = std::ranges::find_if(packs_, [&](const auto& p) { return p->entries > entries; });
    const std::span<const std::shared_ptr<const ReplayPack>> packs(packs_.begin(), unusable);
    ReplayBytes number;
    put_number(number, entries + added.size());
    ReplayBytes tail;
    for (std::size_t n = packs.empty() ? 0 : packs.back()->entries; n < entries; ++n) {
        put_entry(tail, all[n]);
    }
    for (const ReplayEntry& e : added) {
        put_entry(tail, e);
    }
    const Sha256Digest end = replay_digest(to);
    tail.insert(tail.end(), end.begin(), end.end());
    ReplayBytes out;
    std::size_t size = number.size() + tail.size();
    if (packs.size() < 2) {  // short: as every program reads it
        out = beginning_of(*record_);
        size += out.size();
        out.insert(out.end(), number.begin(), number.end());
        out.insert(out.end(), tail.begin(), tail.end());
    } else {
        const auto put_part = [&out](std::size_t whole, std::size_t packed_size, const ReplayBytes& bytes) {
            put_number(out, whole);
            put_number(out, packed_size);
            out.insert(out.end(), bytes.begin(), bytes.end());
        };
        std::size_t room = 64 + tail.size();
        for (const auto& p : packs) {
            room += p->bytes.size() + 16;
        }
        out.reserve(room);
        out.assign(kPackedMagic.begin(), kPackedMagic.end());
        for (std::size_t k = 0; k < packs.size(); ++k) {
            size += packs[k]->size;
            put_part(packs[k]->size, packs[k]->bytes.size(), packs[k]->bytes);
            if (k == 0) {
                put_part(number.size(), 0, number);
            }
        }
        put_part(tail.size(), 0, tail);
    }
    if (size > kMostReplayBytes || !readable(std::span(all).first(entries), added)) {
        // No load would take it, and it would only cost the game its room in the file.
        OPENMOO2_LOG_WARN("app",
                          "replay: a recording of {} bytes and {} entries is too large for a save (at most {} "
                          "and {}, and {} entries between two ends of a turn) and is left out",
                          size, entries + added.size(), kMostReplayBytes, kMostReplayEntries, kMaxInTurn);
        left_out_ = true;
        return {};
    }
    return out;
}

// mark() and back_to(): an undone order leaves the recording too.
ReplayRecorder::Mark ReplayRecorder::mark() const {
    Mark out{.entries = record_ ? record_->entries.size() : 0, .anchor = anchor_};
    if (record_ && screen_order_ && screen_order_->after == out.entries) {
        out.before = screen_order_->before;
        out.anchor_before = screen_order_->anchor_before;
        out.replaced = screen_order_->replaced;
    }
    return out;
}

// Another order stands where the last entry of the mark was: the place before both. What the order had left is then
// recorded as a change.
ReplayRecorder::Mark ReplayRecorder::place_of(const Mark& mark) {
    if (!mark.replaced || !*mark.replaced) {
        return mark;
    }
    return {.entries = mark.before, .anchor = mark.anchor_before};
}

void ReplayRecorder::back_to(const Mark& to) {
    const Mark mark = place_of(to);
    if (!record_ || mark.entries > record_->entries.size() || !mark.anchor) {
        return;
    }
    OPENMOO2_LOG_TRACE("app", "replay: back to {} entries", mark.entries);
    record_->entries.resize(mark.entries);
    while (!packs_.empty() && packs_.back()->entries > mark.entries) {
        packs_.pop_back();
    }
    left_out_ = false;  // it is shorter now
    screen_order_.reset();
    anchor_ = mark.anchor;
    player_fresh_ = false;
    player_jobs_.reset();
}

}  // namespace openmoo2::app
