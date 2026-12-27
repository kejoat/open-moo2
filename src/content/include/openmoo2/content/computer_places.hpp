// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where a walk through the folders of this computer begins (#1800): its drives on Windows, elsewhere the root, the
// player's own folder and what is mounted. Nothing here touches a drive, so none has to answer.
#include <cstdint>
#include <filesystem>
#include <vector>

namespace openmoo2::content {

struct ComputerPlace {
    enum class Kind : std::uint8_t { drive, removable, network, disc, own_folder };
    Kind kind = Kind::drive;
    std::filesystem::path path{};
};
[[nodiscard]] std::vector<ComputerPlace> computer_places();

// While one is alive, Windows shows no box of its own when this thread looks into a drive without a medium.
class NoDriveBoxes {
public:
    NoDriveBoxes() noexcept;
    NoDriveBoxes(const NoDriveBoxes&) = delete;
    NoDriveBoxes& operator=(const NoDriveBoxes&) = delete;
    NoDriveBoxes(NoDriveBoxes&&) = delete;
    NoDriveBoxes& operator=(NoDriveBoxes&&) = delete;
    ~NoDriveBoxes();

private:
    [[maybe_unused]] std::uint32_t before_ = 0;  // Windows alone has such boxes
};

}  // namespace openmoo2::content
