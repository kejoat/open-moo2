// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A made-up campaign for the tests of the scripts: knows two empires, writes down every command.
#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "openmoo2/scripting/campaign_api.hpp"

namespace openmoo2::scripting::test {

class FakeCampaign final : public CampaignAccess {
public:
    std::vector<Command> applied;
    std::map<std::string, std::int64_t> counters;
    mutable int questions = 0;
    std::string refuse;            // the reason every command is refused with, "" = accepted
    bool wrong_answers = false;    // answers of a kind the list does not allow
    bool throws = false;

    Expected<Value, std::string> ask(Function question, std::span<const Value> args) const override {
        ++questions;
        if (throws) {
            throw std::runtime_error("the game failed");
        }
        if (wrong_answers) {
            return Value{std::string("wrong")};
        }
        if (question == Function::counter) {
            const auto found = counters.find(std::get<std::string>(args[0]));
            return Value{found == counters.end() ? std::int64_t{0} : found->second};
        }
        if (question == Function::turn) {
            return Value{std::int64_t{7}};
        }
        if (question == Function::treasury) {
            const auto& who = std::get<std::string>(args[0]);
            if (who != "player" && who != "rival") {
                return Unexpected{std::string("no empire '" + who + "'")};
            }
            return Value{std::int64_t{120}};
        }
        return Unexpected{std::string("not known here")};
    }

    std::string refusal(const Command& /*command*/) const override { return refuse; }

    std::string apply(const Command& command) override {
        if (throws) {
            throw std::runtime_error("the game failed");
        }
        applied.push_back(command);
        if (command.function == Function::add) {
            counters[std::get<std::string>(command.args[0])] += std::get<std::int64_t>(command.args[1]);
        }
        return {};
    }
};

}  // namespace openmoo2::scripting::test
