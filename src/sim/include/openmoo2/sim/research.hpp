// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Research system of 1.31 (docs/re/research.md, issue #121): cost and breakthrough chance of a field, the turn step of
// one player, completing fields and gaining techs, the AI's choice of the next target and the list the human choice
// dialog offers. Pure integer code in the original's arithmetic and order (`/` is C division, truncating toward zero),
// no I/O and no clock (ADR 0005). The state is the player record of the original's layout as bytes (record_table.hpp),
// so every field can be compared with the model (original/tools/research.py) byte for byte. A field is one research
// slot (ids 0..82), an app one concrete technology (ids 0..211); texts never appear, only ids.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {

// Game-wide switches the research code reads.
struct ResearchOptions {
    int tactical_combat_off = 0;  // only apps with the flag are available
    int invader_attacks = 0;      // race 13 attacks option: app 0x34 only available when set
    int civilization_level = 0;   // 0 pre-warp, 1 average, 2 advanced
    int difficulty = 0;           // 0 Tutor .. 4 Impossible
    std::int64_t stardate_x10 = 35000;
};

// The choices made for the game leave this app out for every empire: battles by hand off, or no attacks of race 13.
[[nodiscard]] bool left_out_of_game(const ResearchOptions& options, const ResearchRules& rules, int app) noexcept;
struct ResearchState;
// Whether this empire is never offered the app: the settings of the game leave it out, or its race has no use for it.
[[nodiscard]] bool never_offered(const ResearchState& state, const ResearchRules& rules, int player, int app);

// Whether a hidden technology can be drawn when the current offer goes away.
[[nodiscard]] bool can_reveal(const RecordTable& players, const ResearchOptions& options, const ResearchRules& rules,
                              int player, int field, int app);
// Keep the project or the first offer in each ordinary field of a campaign save. True if any duplicates were hidden.
[[nodiscard]] bool tidy_campaign_offers(RecordTable& players, int player, const ResearchRules& rules);

// Side effects of gaining techs that are not changes of the player record (the callers that own the colonies and the
// ship design lists handle them). `value` is the app or field id (0 when the kind has none).
enum class ResearchEffectKind : std::uint8_t {
    recalc_design_lists,
    all_colonies_update,
    recalc_colonies,
    extra_recalc,    // a starting field of a pre-warp game: the empire's designs are written anew (0x54FBF)
    reprice_designs  // fix.design.research_prices: only the prices of the stored designs, and only of a person
};
struct ResearchEffect {
    ResearchEffectKind kind{};
    int player = 0;
    int value = 0;
    friend bool operator==(const ResearchEffect&, const ResearchEffect&) = default;
};

// The tables the research routines work on.
struct ResearchState {
    RecordTable players{kPlayerRecord, kPlayerSlotCount};
    int num_players = 0;
    ResearchOptions options{};
    Rng rng{};
    std::vector<ResearchEffect> effects{};
    // Called where a gained app recomputes the design lists (the effect is recorded as well). The original updates the
    // empire's ship designs right there, before the rest of the gain (an AI draws its design rolls, then a
    // Random_research reveal draws): a caller that owns the designs sets it to keep that draw order (#192).
    std::function<void(int player)> on_design_lists{};
    // Called for the other kinds, inside the gain as well: the rest of the turn's step reads the new values.
    std::function<void(ResearchEffectKind kind, int player)> on_recalculation{};
};

// Whether the field gives all its technologies to everybody (the six fields a game begins with).
[[nodiscard]] bool field_gives_all(int field) noexcept;

// The three technologies every empire has from the beginning, whatever the level of the start: no field gives them.
[[nodiscard]] bool start_technology(int app) noexcept;
// The four that change the government with the gain, which nobody can take back.
[[nodiscard]] bool government_technology(int app) noexcept;

// The research rules on one ResearchState.
class Research {
public:
    // Both references must outlive the object.
    Research(ResearchState& state, const ResearchRules& rules) : s_(state), r_(rules) {}

    // ---- cost, chance, estimates (docs/re/research.md section 3.1) ----
    // Cost of a field (0 for a field <= 0); a repeatable field costs `hyper_step` more per completion so far.
    [[nodiscard]] int field_cost(int player, int field) const;
    // Percent chance 0..100 of completing from the points `acc` collected including this turn; 0 when they do not
    // exceed the cost. A wrapped 32-bit product can make the original's result negative; that is kept unless
    // `whole_numbers` (the Remake, ResearchRules::whole_numbers).
    [[nodiscard]] static int breakthrough_chance(std::int64_t acc, std::int64_t cost,
                                                 bool whole_numbers = false) noexcept;
    // Turns shown for the current target: -1 never, 0 already done; nullopt when the original would not terminate
    // within `limit` steps.
    [[nodiscard]] std::optional<int> turns_until(int player, std::int64_t limit = 1'000'000) const;
    // The same estimate for any cost: `acc` points collected, `rp` a turn; -1 = never. `exact` =
    // fix.ui.research_turns: the original counts the turn that passes the cost, but not its chance.
    [[nodiscard]] static std::optional<int> expected_turns(std::int64_t acc, int cost, int rp, bool exact = false,
                                                           std::int64_t limit = 1'000'000,
                                                           bool whole_numbers = false) noexcept;
    // Statistic stored at player +0x224: cost of the known techs.
    [[nodiscard]] int known_cost(int player) const;
    // Can the player still obtain app `app` (trade, steal, gift)?
    [[nodiscard]] bool may_get(int player, int app) const;

    // ---- completing fields and gaining techs (section 3.2, 3.3); false = the original would not terminate ----
    // Completes field `f` (unless `keep` and nothing was counted yet) and moves on along the chain while the new
    // current field has no selectable app and is below 0x4B.
    [[nodiscard]] bool advance_chain(int player, int f, int keep);
    // Random_research race: when field `f` has no selectable app left, one hidden app of it becomes selectable (one
    // draw per hidden candidate). With ResearchRules::repeat_each_tech never one that is of no use to the race.
    void reveal_app(int player, int f);
    // An app becomes known (research, trade, theft, gifts, events); keeps the research target consistent.
    [[nodiscard]] bool gain_app(int player, int app);
    // Star special 10 (ancient artifacts): one technology, in a quarter of the cases two, from the apps of the empire's
    // current research fields that it may get, each picked by a draw among the candidates (reservoir pick), gained at
    // once. Only the draws and the gain are ported; the news message is not.
    // Returns the two technology bytes of the summary's record: the last gained one, then the first of two (0 = none).
    std::array<int, 2> artifact_technologies(int player);
    // The two halves of it for a caller that has to run the design update between the gains (the original updates
    // the AI's designs inside every gain: `artifact_count` draws how many, `artifact_gain_one` picks and gains one).
    [[nodiscard]] int artifact_count();
    bool artifact_gain_one(int player, int* gained = nullptr);
    // A field is researched: repeatable fields only count up, others complete and give the target app (or every
    // selectable app for Free_research players and the special fields). With ResearchRules::repeat_each_tech an
    // ordinary field gives the target app, stays open while another app of it is left, and the player has no target
    // then.
    [[nodiscard]] bool complete_field(int player, int f, int every);
    // An open field that was finished on the map before of a campaign (#2488): it is finished here, too, and the next
    // one of the chain opens. Its technologies come by themselves, but for the fields that give all of them. A
    // repeatable field gets `levels` completions, never fewer than it has.
    [[nodiscard]] bool bring_field(int player, int f, int levels, bool behind = false);
    // What stays of `points` when field `f` is done: with ResearchRules::keep_surplus those beyond its cost, else 0.
    [[nodiscard]] std::int32_t surplus_after(int player, int f, std::int32_t points) const;
    // ---- what a campaign locks (#2502) ----
    // Locks a technology for the player or frees it. A locked one is not on offer and comes from nobody; one that is
    // known stays known. A field that is held shut by locks alone is passed over and is not finished; when one of its
    // technologies is free again it opens, also behind the point the branch has reached. A target that is locked is
    // given up, its points stay. false = the original would not terminate.
    [[nodiscard]] bool lock_app(int player, int app, bool locked);
    // The player does not know the technology any more; its field opens again.
    [[nodiscard]] bool take_app(int player, int app);
    // One turn of research of one player: collects the points and draws once when a target is set. nullopt = the
    // original would not terminate; otherwise true on a breakthrough, which takes all points; with
    // ResearchRules::keep_surplus only the cost of the field, the rest counts for the next one. With
    // ResearchRules::repeat_each_tech every breakthrough of an ordinary field leaves no target.
    [[nodiscard]] std::optional<bool> check_breakthrough(int player);

    // ---- choices (section 4) ----
    // Apps a player may pick as the next target: state 1, in a researchable field below 0x4B (with Tactical Combat off
    // only apps with the flag). This is the list the AI picks from.
    [[nodiscard]] std::vector<int> selectable_apps(int player) const;
    // Choice when nothing is selectable: a repeatable field's app by weight, one draw of 20.
    [[nodiscard]] int hyper_app();
    // Highest tier among the known apps 0..0x4A of one kind.
    [[nodiscard]] int own_best_tier(int player, int kind) const;
    // The 12 values (best tier of the OTHER players per kind) the value routine reads, computed before each choice.
    [[nodiscard]] std::array<int, 12> rival_tiers(int player) const;
    // Value of selectable app `app` for the AI (0 = not wanted).
    [[nodiscard]] std::uint32_t tech_value(int player, int app, const std::array<int, 12>& rival) const;
    // The AI's pick of the next research app (weights, speed scaling, personality threshold, roulette). The research
    // total of PLAYER 0 is used for every AI (a quirk of the original, kept). nullopt = the original would not return.
    [[nodiscard]] std::optional<int> ai_choose_target_app(int player);
    // Start-of-turn check of the AI: when its target field is done or a tech was gained, clear the flag and pick a new
    // target. nullopt = the original would not return; true when a pick was made.
    [[nodiscard]] std::optional<bool> ai_select_target(int player);
    // What the human choice dialog lists: per column in screen order the first researchable field of its chain that is
    // not the current target, with its selectable apps (a placeholder app 0 when none, the one app of a repeatable
    // field). nullopt = a chain does not end.
    struct HumanChoice {
        int column = 0;
        int field = 0;
        std::vector<int> apps{};
    };
    [[nodiscard]] std::optional<std::vector<HumanChoice>> human_choices(int player) const;

private:
    // Helpers of the field choice.
    [[nodiscard]] int tier_of_field(int f) const {
        return f < 0 || f >= kResearchFields ? 0 : r_.field_tier[static_cast<std::size_t>(f)];
    }
    [[nodiscard]] int kind_bonus(int player, int kind, int app, int w) const;
    void set_u8(int p, int off, int v) { s_.players.w8(p, off, v); }
    [[nodiscard]] bool is_special_field(int f) const;
    // The branch of the field with locks in it: its first field with something on offer is open, those before it are
    // finished, or shut when only locks hold them. Without a further field its endless levels are open, unless locked.
    [[nodiscard]] bool settle_branch(int player, int field);
    // Field `f` gives this player its apps one after the other (ResearchRules::repeat_each_tech).
    [[nodiscard]] bool gives_one_by_one(int player, int f) const;
    // An app the player's race never gets at the start of a game (its government, no pollution, no food).
    [[nodiscard]] bool race_excludes(int player, int a) const;
    // New race picks in the middle of a game: with ResearchRules::repeat_each_tech takes what the race has no use for
    // any more out of the open fields, or they would stay open until it is paid for. A target among it is given up, the
    // points stay. false = the original would not terminate.
    [[nodiscard]] bool drop_excluded(int player);
    void effect(ResearchEffectKind kind, int player, int value) {
        s_.effects.push_back({kind, player, value});
        if (kind == ResearchEffectKind::recalc_design_lists && s_.on_design_lists) {
            s_.on_design_lists(player);
        } else if (kind != ResearchEffectKind::recalc_design_lists && s_.on_recalculation) {
            s_.on_recalculation(kind, player);
        }
    }
    // Fields of the player record.
    [[nodiscard]] int u8(int p, int off) const { return s_.players.u8(p, off); }
    [[nodiscard]] int field_state(int p, int f) const { return s_.players.u8(p, 0xC4 + f); }
    [[nodiscard]] int app_state(int p, int a) const { return s_.players.u8(p, 0x117 + a); }
    [[nodiscard]] int research_total(int p) const { return s_.players.i16(p, 0xAC); }
    [[nodiscard]] int accumulated(int p) const { return static_cast<std::int32_t>(s_.players.u32(p, 0x1EB)); }

    ResearchState& s_;
    const ResearchRules& r_;
};

}  // namespace openmoo2::sim
