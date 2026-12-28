// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Reader and writer of the original save format (1.31 `SAVEn.GAM`, 208,000 bytes; spec: docs/re/formats/save.md).
//
// Layout (all little-endian, offsets from the file start):
//   header 0x25D | colonies 250 x 0x169 | u16 planet count | planets 360 x 0x11 | u16 star count | stars 72 x 0x71 |
//   unknown gap | u16 player count | players 8 x 0xEA9 | u16 ship count | ships 500 x 0x81 | tail (rest of the file)
//
// Every record has named fields (own names) and keeps all of its bytes in `raw`; serialize() starts from `raw` and
// writes the named fields over it, so everything not named yet (and a file read and written unchanged) is reproduced
// byte for byte. A string field is only rewritten when its value changed.
//
// No I/O in the parser (works on a byte span); read_save_file()/write_save_file() are the thin file helpers. All reads
// are bounds checked; errors are values (Expected), never exceptions or undefined behaviour.
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/record_bytes.hpp"
#include "openmoo2/sim/empire_fields.hpp"

namespace openmoo2::save {

using Bytes = std::vector<std::uint8_t>;

// An original save has 208,000 bytes; a file of another program may have some more, but not this many (#1061).
inline constexpr std::uint64_t kMaxOriginalFile = 1024 * 1024;
inline constexpr std::size_t kColonySlots = 250;
inline constexpr std::size_t kPlanetSlots = 360;
inline constexpr std::size_t kStarSlots = 72;
inline constexpr std::size_t kPlayerSlots = 8;
// Entries and bits per empire in what follows the ship table (marks, message shares). Those of the empires 8 to 12 are
// in SaveFile::wide_tail (tail_values.hpp).
inline constexpr std::size_t kTailEmpires = 8;
// A Remake game for more than 8 empires has 13 player slots and wide records (docs/design/more-empires.md).
inline constexpr std::size_t kWidePlayerSlots = sim::wide::kSlots;
inline constexpr std::size_t kShipSlots = 500;
// The most star slots a game can have: star numbers are bytes in the records (0xFF = none), so a larger Remake galaxy
// (#163) has at most 254 stars plus the free map point record.
inline constexpr std::size_t kMaxGameStarSlots = 255;

inline constexpr std::size_t kHeaderSize = 0x25D;
inline constexpr std::size_t kColonySize = 0x169;
inline constexpr std::size_t kPlanetSize = 0x11;
inline constexpr std::size_t kStarSize = 0x71;
inline constexpr std::size_t kPlayerSize = 0xEA9;
inline constexpr std::size_t kShipSize = 0x81;

inline constexpr std::size_t kColonyOffset = 0x25D;
inline constexpr std::size_t kPlanetCountOffset = 0x162E7;
inline constexpr std::size_t kPlanetOffset = 0x162E9;
inline constexpr std::size_t kStarCountOffset = 0x17AD1;
inline constexpr std::size_t kStarOffset = 0x17AD3;
inline constexpr std::size_t kStarGapOffset = 0x19A9B;
inline constexpr std::size_t kPlayerCountOffset = 0x1AA0C;
inline constexpr std::size_t kPlayerOffset = 0x1AA0E;
inline constexpr std::size_t kShipCountOffset = 0x21F56;
inline constexpr std::size_t kShipOffset = 0x21F58;
inline constexpr std::size_t kTailOffset = 0x31B4C;      // end of the ship table = the smallest valid file
inline constexpr std::size_t kStandardSize = 208000;     // every 1.31 save seen so far
inline constexpr std::size_t kReservedOffset = 0x32898;  // from here to the end: read by the original and thrown away

inline constexpr std::uint8_t kColonyFreeOwner = 0xFF;
inline constexpr std::uint8_t kShipFreeMode = 5;

// Stable identifiers (to_string); they appear in the JSON output of openmoo2-tool.
enum class SaveErrorCode : std::uint8_t {
    too_short,            // fewer bytes than the end of the ship table
    count_out_of_range,   // a table count is larger than the table
    bad_table_size,       // serialising: a table does not have its fixed number of slots
    io,                   // the file could not be read or written
    unknown_field,        // a region, index or field name that the layout does not have
    value_out_of_range,   // a value (number or text) that does not fit its field
    not_original_layout,  // writing for the original: the save is not a 1.31 file the original would load
    remake_save,          // a Remake save (remake_save.hpp) that cannot be read or does not fit the simulation
    newer_program,        // a Remake save with parts this program does not know: written by a newer one
    held,                 // the file or its sidecar is there and cannot be read now: another program has it for itself
    path_too_long,        // its sidecar is there and its path is too long for this system to open
};
// Why a save is refused.
[[nodiscard]] std::string_view to_string(SaveErrorCode code) noexcept;

struct SaveError {
    SaveErrorCode code = SaveErrorCode::io;
    std::string file{};        // name as given by the caller
    std::uint64_t offset = 0;  // byte offset in the file where the problem was found
    std::string message{};     // complete text: file, offset and the values involved
};

// Text fields hold the bytes as they are in the file (Latin-1), up to the first NUL.
struct SaveHeader {
    std::uint32_t header_u32_0 = 0;
    std::string description{};       // 37 bytes at +4: "<leader>, <race>, <n> colony"
    std::uint16_t stardate_x10 = 0;  // 35000 = stardate 3500.0
    std::uint8_t save_counter = 0;   // slot index of the last save
    std::uint32_t rng_seed = 0;      // the generator state, restored by the game on load
    std::uint16_t colony_slot_high_water = 0;
    std::array<std::uint8_t, kHeaderSize> raw{};
    friend bool operator==(const SaveHeader&, const SaveHeader&) = default;
};

// The named fields of one slot of each table (meanings: docs/re/formats/save.md).
struct Colony {
    std::uint8_t owner = kColonyFreeOwner;
    std::uint16_t planet = 0;
    std::uint8_t population = 0;
    std::array<std::uint32_t, 16> pop_job{};
    std::array<std::uint16_t, 8> growth_acc_race{};
    std::array<std::int16_t, 8> growth_race{};
    std::uint8_t age_turns = 0;
    std::uint16_t food = 0;
    std::uint16_t industry = 0;
    std::uint16_t research = 0;
    std::uint16_t bc_gross = 0;
    std::int16_t bc_net_negated = 0;
    std::array<std::int16_t, 8> queue{};
    RecordBytes<kColonySize, sim::wide::kColony> raw{};
    [[nodiscard]] bool used() const noexcept { return owner != kColonyFreeOwner; }
    friend bool operator==(const Colony&, const Colony&) = default;
};

struct Planet {
    std::uint16_t colony = 0;  // colony index, 0xFFFF none
    std::uint8_t star = 0;
    std::uint8_t orbit = 0;
    std::uint8_t kind = 0;
    std::uint8_t size = 0;
    std::uint8_t gravity = 0;
    std::uint8_t unk7 = 0;
    std::uint8_t type = 0;
    std::uint8_t scenery = 0;
    std::uint8_t richness = 0;
    std::uint8_t base_food = 0;
    std::uint8_t terraform = 0;
    std::uint8_t size_value = 0;
    std::uint8_t constructed = 0;
    std::uint8_t special = 0;
    std::uint8_t unk16 = 0;
    std::array<std::uint8_t, kPlanetSize> raw{};
    friend bool operator==(const Planet&, const Planet&) = default;
};

struct Star {
    std::string name{};
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t size = 0;
    std::uint8_t unk20 = 0;
    std::uint8_t color = 0;
    std::array<std::uint16_t, 5> orbit{};  // planet numbers, 0xFFFF empty
    RecordBytes<kStarSize, sim::wide::kStar> raw{};
    friend bool operator==(const Star&, const Star&) = default;
};

struct Player {
    std::string leader{};
    std::string race{};
    std::uint32_t treasury_bc = 0;
    std::uint16_t population_total = 0;
    std::uint16_t food_produced = 0;
    std::uint16_t industry_total = 0;
    std::uint16_t research_total = 0;
    std::uint16_t bc_gross = 0;
    std::int16_t food_net = 0;
    std::uint16_t bc_net = 0;
    std::uint16_t bc_upkeep = 0;
    std::uint32_t research_accumulated = 0;
    std::uint16_t research_target = 0;
    std::uint8_t food_deficit_turns = 0;
    RecordBytes<kPlayerSize, sim::wide::kPlayer> raw{};
    friend bool operator==(const Player&, const Player&) = default;
};

struct Ship {
    std::string name{};
    std::uint8_t owner = 0;
    std::uint8_t mode = kShipFreeMode;  // 0 orbit, 1 transit, 2 move ordered, 5 free slot, 6 queued
    std::uint16_t star_or_trip = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t trip_turns = 0;
    std::uint8_t trip_turns_left = 0;
    std::array<std::uint8_t, kShipSize> raw{};
    [[nodiscard]] bool used() const noexcept { return mode != kShipFreeMode; }
    friend bool operator==(const Ship&, const Ship&) = default;
};

struct SaveFile;

// Where the tables sit in the flat image of a SaveFile. An original file has the 1.31 slot counts. A game of a larger
// Remake galaxy (#163, docs/design/large-galaxies.md) has more star and planet slots: its image exists only in memory
// (the program saves such a game in the Remake format, remake_save.hpp), and every offset from the star count on moves
// by the extra bytes. The same for a game with 13 empires (`wide`): 13 player slots, wide star, player and colony
// records, and the values of the empires 8 to 12 at the very end. A game with room for more ships (#1382,
// opt.newgame.room_for_ships) has more colony and ship slots, too.
struct SaveLayout {
    std::size_t planet_slots = kPlanetSlots;
    std::size_t star_slots = kStarSlots;
    bool wide = false;  // for 13 empires
    std::size_t colony_slots = kColonySlots;
    std::size_t ship_slots = kShipSlots;

    // The layout of a SaveFile's tables (their sizes).
    [[nodiscard]] static SaveLayout of(const SaveFile& save) noexcept;
    [[nodiscard]] bool original() const noexcept { return original_galaxy() && !wide && !more_room(); }
    [[nodiscard]] bool original_galaxy() const noexcept {
        return planet_slots == kPlanetSlots && star_slots == kStarSlots;
    }
    // More colony or ship slots than the original's.
    [[nodiscard]] bool more_room() const noexcept { return colony_slots != kColonySlots || ship_slots != kShipSlots; }
    [[nodiscard]] std::size_t player_slots() const noexcept { return wide ? kWidePlayerSlots : kPlayerSlots; }
    [[nodiscard]] std::size_t colony_size() const noexcept { return wide ? sim::wide::kColony : kColonySize; }
    [[nodiscard]] std::size_t star_size() const noexcept { return wide ? sim::wide::kStar : kStarSize; }
    [[nodiscard]] std::size_t player_size() const noexcept { return wide ? sim::wide::kPlayer : kPlayerSize; }
    [[nodiscard]] std::size_t wide_tail_size() const noexcept;  // SaveFile::wide_tail
    // A 1.31 file offset in this layout, moved by what the tables before it have more than the original's.
    [[nodiscard]] std::size_t at(std::size_t original_offset) const noexcept {
        std::size_t o = original_offset;
        if (original_offset >= kPlanetCountOffset) {
            o += colony_slots * colony_size() - kColonySlots * kColonySize;
        }
        if (original_offset >= kStarCountOffset) {
            o += (planet_slots - kPlanetSlots) * kPlanetSize;
        }
        if (original_offset >= kStarGapOffset) {
            o += star_slots * star_size() - kStarSlots * kStarSize;
        }
        if (original_offset >= kShipCountOffset) {
            o += player_slots() * player_size() - kPlayerSlots * kPlayerSize;
        }
        if (original_offset >= kTailOffset) {
            o += (ship_slots - kShipSlots) * kShipSize;
        }
        return o;
    }
    [[nodiscard]] std::size_t star_count_offset() const noexcept { return at(kStarCountOffset); }
    [[nodiscard]] std::size_t star_offset() const noexcept { return at(kStarOffset); }
    [[nodiscard]] std::size_t star_gap_offset() const noexcept { return at(kStarGapOffset); }
    [[nodiscard]] std::size_t tail_offset() const noexcept { return at(kTailOffset); }
};

// What a campaign notes beside the records (sim/campaign_marks.hpp): the marks of the ship and the player table. Not a
// part of the image; the Remake save keeps them in its section MISN. Both are empty without a campaign.
struct CampaignMarks {
    std::vector<std::uint32_t> ships{};
    std::vector<std::uint32_t> players{};
    [[nodiscard]] bool empty() const noexcept { return ships.empty() && players.empty(); }
    friend bool operator==(const CampaignMarks&, const CampaignMarks&) = default;
};

// A ship that an order of its owner has taken off the map in this turn, as it was before (before_orders.hpp, #1617).
// Not a part of the image: the slot in the table is free there, or a ship in work has it.
struct GoneShip {
    std::uint16_t slot = 0;
    Ship record{};
    friend bool operator==(const GoneShip&, const GoneShip&) = default;
};
// What others can see of a colony, or what the program works out for them from it (the limit of its people), as it was
// before an order of its owner in this turn.
struct ColonyBefore {
    std::uint16_t slot = 0;
    std::vector<std::uint32_t> people{};  // the words of the colony's list, one per inhabitant
    std::uint64_t buildings = 0;          // bit n = the building with the number n stands
    friend bool operator==(const ColonyBefore&, const ColonyBefore&) = default;
};
// The turns left of a ship under way as somebody sees them while they differ from the game's own (#2099, #2114): an
// order has been held back, so `empire`, who gave it, reads `turns`; or it counts at once and everybody else does.
struct HeldTurns {
    std::uint16_t slot = 0;
    std::uint8_t empire = 0;
    std::uint8_t turns = 0;
    bool others = false;  // true: the others read `turns`, false: the empire itself
    friend bool operator==(const HeldTurns&, const HeldTurns&) = default;
};
// Several people at one computer: what the orders of this turn have changed at once and the others must not see yet.
// Empty again when the turn has run.
struct BeforeOrders {
    std::vector<GoneShip> ships{};
    std::vector<ColonyBefore> colonies{};
    std::vector<HeldTurns> turns{};
    friend bool operator==(const BeforeOrders&, const BeforeOrders&) = default;
};

// A whole save in memory: header, the tables with all their slots, their counts and the parts kept as bytes.
struct SaveFile {
    SaveHeader header{};
    std::vector<Colony> colonies{};  // kColonySlots, or more (SaveLayout)
    std::uint16_t planet_count = 0;
    std::vector<Planet> planets{};  // kPlanetSlots
    std::uint16_t star_count = 0;
    std::vector<Star> stars{};  // kStarSlots
    Bytes star_gap{};           // 0x19A9B..0x1AA0C, not described yet
    std::uint16_t player_count = 0;
    std::vector<Player> players{};  // kPlayerSlots, kWidePlayerSlots in a game for 13 empires
    std::uint16_t ship_count = 0;
    std::vector<Ship> ships{};  // kShipSlots, or more (SaveLayout)
    Bytes tail{};               // everything after the ship table, not described yet
    Bytes wide_tail{};          // a game for 13 empires: what `tail` has no place for (tail_values.hpp), else empty
    CampaignMarks campaign_marks{};
    BeforeOrders before_orders{};  // several people at one computer only

    // The same game, value for value: an order that changed nothing leaves such a save (#1919).
    friend bool operator==(const SaveFile&, const SaveFile&) = default;

    // Bytes of the flat image (a 1.31 file's size; larger for a larger Remake galaxy, SaveLayout).
    [[nodiscard]] std::uint64_t file_size() const noexcept;
    // The end of the tail in 1.31 offsets: what the readers of tail fields compare their 1.31 offsets with.
    [[nodiscard]] std::uint64_t original_end() const noexcept { return kTailOffset + tail.size(); }
};

// The whole date (stardate x 10) of a save. It has 32 bits; the header's field holds the low 16, the two bytes behind
// it in the record the rest (#1464).
[[nodiscard]] inline std::uint32_t full_stardate(const SaveFile& save) noexcept {
    constexpr std::size_t kHighAt = 0x2B;
    const std::uint32_t high =
        std::uint32_t{save.header.raw[kHighAt]} | (std::uint32_t{save.header.raw[kHighAt + 1]} << 8U);
    return (high << 16U) | save.header.stardate_x10;
}
// Writes the whole date: into the record, which some readers ask, and its low half into the header's field.
inline void set_full_stardate(SaveFile& save, std::uint32_t stardate_x10) noexcept {
    constexpr std::size_t kLowAt = 0x29;
    save.header.stardate_x10 = static_cast<std::uint16_t>(stardate_x10 & 0xFFFFU);
    for (std::size_t i = 0; i < 4; ++i) {
        save.header.raw[kLowAt + i] = static_cast<std::uint8_t>((stardate_x10 >> (8 * i)) & 0xFFU);
    }
}

// One named field of a record, for dumps: a number (all integers, signed ones as such) or a text.
struct FieldValue {
    std::string name{};  // array elements get their index appended: "queue3"
    std::int64_t number = 0;
    std::string text{};  // Latin-1 bytes; valid when is_text
    bool is_text = false;
    bool is_hex = false;  // the text is a hex string of raw bytes (also is_text)
};
// The named fields of a record with their current values.
[[nodiscard]] std::vector<FieldValue> describe(const SaveHeader& r);
[[nodiscard]] std::vector<FieldValue> describe(const Colony& r);
[[nodiscard]] std::vector<FieldValue> describe(const Planet& r);
[[nodiscard]] std::vector<FieldValue> describe(const Star& r);
[[nodiscard]] std::vector<FieldValue> describe(const Player& r);
[[nodiscard]] std::vector<FieldValue> describe(const Ship& r);

// `name` appears in the error messages. Any file of at least kTailOffset bytes is accepted; the rest is `tail`.
// `layout` = the slot counts of the image (the original's unless an in-memory image of a larger galaxy is read back).
[[nodiscard]] Expected<SaveFile, SaveError> parse_save(std::span<const std::uint8_t> data,
                                                       std::string_view name = "<memory>", SaveLayout layout = {});
// Writes the file back; byte-identical for an unmodified result of parse_save(). Fails (bad_table_size,
// count_out_of_range, value_out_of_range) with the record, field and value when something cannot be written: a text
// longer than its field or with a NUL inside, a table with the wrong number of slots (star and planet tables may be
// larger than the original's, SaveLayout; check_original_layout refuses those), wide records in a game for 8 empires or
// the other way round, a count above its table.
[[nodiscard]] Expected<Bytes, SaveError> serialize_save(const SaveFile& save, std::string_view name = "<memory>");

// What the original 1.31 needs to load a file: exactly kStandardSize bytes, format version kFormatVersion, counts
// within their tables, a description that fits (not_original_layout / count_out_of_range / value_out_of_range, with
// the offset and values). parse_save() and serialize_save() accept more (any file from the end of the ship table).
inline constexpr std::uint32_t kFormatVersion = 0xE0;
// Whether a file that begins with `head` (its first kOriginalHeadSize bytes, less when it is shorter) is a save of the
// original: long enough for the version and the name, with the format version its loader insists on.
inline constexpr std::size_t kOriginalHeadSize = 0x29;
[[nodiscard]] bool is_original_save(std::span<const std::uint8_t> head) noexcept;
// Gives the save of an original file the original's size (#993). A file that is only cut in the reserved block at its
// end lacks nothing and gets zeros there. False = it has another size for another reason, and its game could never be
// saved again: what stands in it is not known (the community 1.50 line changed the layout with the size).
[[nodiscard]] bool give_standard_size(SaveFile& save);
// An error when the save has more stars, planets or empires than the original's.
[[nodiscard]] std::optional<SaveError> check_original_layout(const SaveFile& save, std::string_view name = "<memory>");
// check_original_layout() + serialize_save(): the bytes of a file the original loads.
[[nodiscard]] Expected<Bytes, SaveError> serialize_original_save(const SaveFile& save,
                                                                 std::string_view name = "<memory>");

// Reads the whole file and parses it as an original save.
[[nodiscard]] Expected<SaveFile, SaveError> read_save_file(const std::filesystem::path& path);
// Writes `path` completely; the input folder's files are never touched by the reader.
[[nodiscard]] Expected<std::uint64_t, SaveError> write_save_file(const std::filesystem::path& path,
                                                                 const SaveFile& save);
// As write_save_file(), but only a save that check_original_layout() accepts, and through a temporary file in the same
// folder that replaces `path` at the end (a failed write never leaves half a save behind).
[[nodiscard]] Expected<std::uint64_t, SaveError> write_original_save_file(const std::filesystem::path& path,
                                                                          const SaveFile& save);

}  // namespace openmoo2::save
