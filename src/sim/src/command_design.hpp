// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ship design orders of the command layer (commands_design.cpp; not part of the public interface).
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim::cmd {

[[nodiscard]] CommandResult store_design_order(TurnState& ts, const TurnRules& rules, PlayerId player,
                                               const StoreDesign& order);

// The refit with a design of its own: why it is not allowed, and its way into the empire's scratch slot. `players` and
// `ships` are the tables the build queue order has lent to the economy shell.
[[nodiscard]] std::optional<std::string> check_refit_design(const RecordTable& players, const RecordTable& ships,
                                                            const TurnState& ts, const DesignRules& rules, int player,
                                                            int ship, const DesignSpec& spec);
// The design a ship was chosen with before its slot got another one: why no slot of the empire can have held it. Looser
// than the check of BUILD: the computer players' routine, which makes the first designs, takes arcs, shots and
// modifications the design screen does not offer.
[[nodiscard]] std::optional<std::string> check_kept_design(const RecordTable& players, const TurnState& ts,
                                                           const DesignRules& rules, int player,
                                                           const DesignRecordBytes& design);
// Writes the 99 bytes into a design slot (0..5) of an empire.
void put_design(RecordTable& players, int player, int slot, const DesignRecordBytes& design);

// Puts a design into a slot of an empire until the end of the block; without a design nothing happens.
class DesignLoan {
public:
    DesignLoan(RecordTable& players, int player, int slot, const DesignRecordBytes* design);
    ~DesignLoan();
    DesignLoan(const DesignLoan&) = delete;
    DesignLoan& operator=(const DesignLoan&) = delete;
    DesignLoan(DesignLoan&&) = delete;
    DesignLoan& operator=(DesignLoan&&) = delete;

private:
    RecordTable* players_ = nullptr;  // null = nothing to give back
    int player_ = 0;
    int slot_ = 0;
    DesignRecordBytes own_{};
};

// The 99 bytes as one word of the order's text (two hexadecimal digits each) and back.
[[nodiscard]] std::string record_to_text(const DesignRecordBytes& design);
[[nodiscard]] std::optional<DesignRecordBytes> record_from_text(std::string_view text);

void store_refit_design(RecordTable& players, const RecordTable& ships, const TurnState& ts, const DesignRules& rules,
                        int player, int ship, const DesignSpec& spec);

}  // namespace openmoo2::sim::cmd
