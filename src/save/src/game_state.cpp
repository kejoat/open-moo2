#include "openmoo2/save/game_state.hpp"

#include <algorithm>
#include <format>

namespace openmoo2::save {
namespace {

SaveError error(SaveErrorCode code, std::string_view file, std::uint64_t offset, const std::string& detail) {
    return {.code = code,
            .file = std::string{file},
            .offset = offset,
            .message = std::format("{}: at offset 0x{:X}: {}", file, offset, detail)};
}

// Reads from the tail by file offset; the caller has checked that the tail reaches kGalaxyBlockEnd.
std::uint8_t u8_at(const SaveFile& s, std::size_t file_offset) {
    return s.tail[file_offset - kTailOffset];
}
std::uint16_t u16_at(const SaveFile& s, std::size_t file_offset) {
    return static_cast<std::uint16_t>(u8_at(s, file_offset) | (u8_at(s, file_offset + 1) << 8));
}

}  // namespace

Expected<GalaxyBlock, SaveError> read_galaxy_block(const SaveFile& save, std::string_view name) {
    if (save.file_size() < kGalaxyBlockEnd) {
        return Unexpected{error(SaveErrorCode::too_short, name, save.file_size(),
                                std::format("the file has {} bytes; the galaxy block needs {} (a 1.31 save has {})",
                                            save.file_size(), kGalaxyBlockEnd, kStandardSize))};
    }
    GalaxyBlock b;
    b.current_player = u16_at(save, kCurrentPlayerOffset);
    b.whole_galaxy_scale = u16_at(save, kWholeGalaxyScaleOffset);
    b.zoom_cap = static_cast<std::int16_t>(u16_at(save, kZoomCapOffset));
    b.galaxy_width = u16_at(save, kGalaxyWidthOffset);
    b.galaxy_height = u16_at(save, kGalaxyHeightOffset);
    for (std::size_t i = 0; i < b.nebulae.size(); ++i) {
        const std::size_t at = kNebulaOffset + i * kNebulaRecordSize;
        b.nebulae[i] = {.x = u16_at(save, at), .y = u16_at(save, at + 2), .kind = u8_at(save, at + 4)};
    }
    b.nebula_count = u8_at(save, kNebulaCountOffset);
    b.view_scale = u16_at(save, kViewScaleOffset);
    b.view_x = static_cast<std::int16_t>(u16_at(save, kViewScaleOffset + 2));
    b.view_y = static_cast<std::int16_t>(u16_at(save, kViewScaleOffset + 4));
    if (b.nebula_count > sim::kMaxNebulae) {
        return Unexpected{
            error(SaveErrorCode::count_out_of_range, name, kNebulaCountOffset,
                  std::format("nebula count {} is larger than the {} slots", b.nebula_count, sim::kMaxNebulae))};
    }
    return b;
}

Expected<sim::GameState, SaveError> to_game_state(const SaveFile& save, std::string_view name) {
    auto block = read_galaxy_block(save, name);
    if (!block) {
        return Unexpected{block.error()};
    }
    sim::GameState g;
    g.stardate_x10 = save.header.stardate_x10;
    g.current_player = block->current_player;
    g.galaxy.width = block->galaxy_width;
    g.galaxy.height = block->galaxy_height;
    const std::size_t stars = std::min<std::size_t>(save.star_count, save.stars.size());
    for (std::size_t i = 0; i < stars; ++i) {
        const Star& s = save.stars[i];
        const std::size_t at = kStarOffset + i * kStarSize;
        if (s.size >= sim::kStarSizes) {
            return Unexpected{
                error(SaveErrorCode::count_out_of_range, name, at + 0x13,
                      std::format("star {} ('{}'): size {} (0..{} allowed)", i, s.name, s.size, sim::kStarSizes - 1))};
        }
        if (s.color >= sim::kStarClasses) {
            return Unexpected{error(SaveErrorCode::count_out_of_range, name, at + 0x16,
                                    std::format("star {} ('{}'): spectral class {} (0..{} allowed)", i, s.name, s.color,
                                                sim::kStarClasses - 1))};
        }
        std::uint8_t colony_owners = 0;
        for (const std::uint16_t planet : s.orbit) {
            if (planet >= save.planets.size() || save.planets[planet].colony >= save.colonies.size()) {
                continue;
            }
            const Colony& colony = save.colonies[save.planets[planet].colony];
            if (colony.used() && colony.owner < sim::kMaxPlayers) {
                colony_owners = static_cast<std::uint8_t>(colony_owners | (1U << colony.owner));
            }
        }
        g.galaxy.stars.push_back({.name = s.name,
                                  .x = s.x,
                                  .y = s.y,
                                  .size = s.size,
                                  .spectral = static_cast<sim::StarClass>(s.color),
                                  .owner = s.unk20,
                                  .explored_by = s.raw[kStarExploredOffset],
                                  .colony_owners = colony_owners});
    }
    const std::size_t empires = std::min<std::size_t>(save.players.size(), sim::kMaxPlayers);
    for (std::size_t i = 0; i < empires; ++i) {
        const auto& raw = save.players[i].raw;
        std::uint8_t known = 0;
        for (std::size_t n = 0; n < sim::kMaxPlayers; ++n) {
            if (raw[kPlayerKnownOffset + n] != 0) {
                known = static_cast<std::uint8_t>(known | (1U << n));
            }
        }
        g.empires.push_back({.colour = raw[kPlayerColourOffset], .known = known});
    }
    for (std::size_t i = 0; i < block->nebula_count; ++i) {
        const NebulaRecord& n = block->nebulae[i];
        if (n.kind >= sim::kNebulaKinds) {
            return Unexpected{
                error(SaveErrorCode::count_out_of_range, name, kNebulaOffset + i * kNebulaRecordSize + 4,
                      std::format("nebula {}: kind {} (0..{} allowed)", i, n.kind, sim::kNebulaKinds - 1))};
        }
        g.galaxy.nebulae.push_back({.x = n.x, .y = n.y, .kind = n.kind});
    }
    return g;
}

}  // namespace openmoo2::save
