#pragma once

#include "combat.hpp"
#include "components.hpp"
#include "entity.hpp"
#include "land_combat_stats.hpp" // BL-1421

#include <cstdint>
#include <vector>

// ---------------------------------------------------------------------------
// Campaign battle resolver (BL-315) — the SECOND combat path, deliberately.
//
// WHY THERE ARE TWO. combat.hpp's resolve_battle answers "region beats
// region, this year" in one scored evaluation, because the Era -1 sim runs
// millions of those and cannot afford a loop. This file answers a different
// question: two forces standing on a TILE, fought out over a short span, with
// a player watching who may pull out partway. Folding both into one function
// would either flatten the campaign fight into a dice roll or drag tile-grain,
// mid-fight state into a generation pass with no room for it. Ben ruled the
// two-path split 2026-08-13, overturning this item's own earlier
// engine-parity strand. Do not "unify" it back.
//
// NOTHING IS SHARED BUT THE TERRAIN TABLE (Ben, 2026-10-26; MILITARY.md § The
// campaign force model). A round here never calls resolve_battle. Each unit
// deals soft attack against the target's soft share and hard attack against its
// hard share; the target absorbs with defence or breakthrough, raised by
// terrain_defence; landed damage splits between men (HP) and readiness. A unit
// at readiness 0 leaves the fight. The 2026-08-13 reading that the two paths
// shared a calibration is overturned: they answer different questions with
// different models, and only terrain_combat's table is read by both.
//
// DETERMINISM. A battle carries NO RANDOMNESS (Ben, 2026-10-29): no draw, no
// swing, no per-battle roll. Every round is the deterministic arithmetic of the
// forces, the ground, the vision and the supply, so the same inputs fight the same
// battle every time. The seed folded from the battle's identity (participants +
// tile + tick + world seed) survives only to vary the dispatch wording. Nothing
// here depends on the iteration order of a container.
//
// HEADLESS. Pure world-layer: no SDL, no Lua, no rendering, no input.
// ---------------------------------------------------------------------------

/// What a battle is folded from to seed its stream. Every field must be stable
/// across a save/load round-trip — that is the whole replay guarantee. Note the
/// attacker/defender fields are NOT interchangeable: the roles are asymmetric
/// in the resolution, so they are asymmetric in the seed too.
struct campaign_battle_identity
{
    entity_id attacker      = null_entity; ///< Commanding force / corp entity.
    entity_id defender      = null_entity;
    /// THE DEFENDED TILE (Ben, 2026-10-27, overturning the 2026-08-19 province
    /// envelope): a battle is fought over the tile the defender stands on, which
    /// the attacker tried to step onto (MILITARY.md § Battles). It sits in the
    /// slot of the fold the province (and before it the tile index) held, same
    /// splitmix64 shape, role order preserved.
    entity_id tile          = null_entity;
    uint64_t  tick          = 0;           ///< Campaign tick the battle opened.
    uint32_t  world_seed    = 0;           ///< So two worlds with equal ids still differ.
};

/// Tuning for the campaign path, kept as data so changing the feel is a data
/// change rather than a code change (the corp_ai_params precedent). All
/// per-mille unless named otherwise.
struct campaign_battle_params
{
    // NO ROUND CAP (Ben, 2026-10-29: "Battles shouldn't have maximum durations.
    // They continue while one unit is trying to move and end when readiness runs
    // out. Some battles may easily take 90-180 days."). The `max_rounds` stalemate
    // that stood here (6) is gone: a fight ends only when a side is broken (no unit
    // of it left fighting) or a side withdraws. In the campaign a side leaves by
    // marching its units away, free (`*_withdrew` with no price, MILITARY.md
    // § Battles, "Breaking off"); the priced withdrawal below is a resolver
    // primitive the campaign no longer calls (retired, Ben 2026-11-27).

    // NO SWING (Ben, 2026-10-29: "Let's not add battle randomness ... remove the
    // swing too"; MILITARY.md § Battles). The per-round power swing (`swing_permille`
    // 600, a uniform draw in [400, 1600] per side per round) is gone with its two
    // draws: every round's hits are the deterministic arithmetic, so the same forces
    // on the same ground with the same supply fight the same battle. This overturns
    // NR-204 ("a narrower swing made the edge too safe").

    /// BL-1421: THE LAND ROUND. Hits are milli-hits, per man per round, on the
    /// scale of unit_roster.cpp's class table.
    ///
    /// Absorbed hits — those within the target's defence (or breakthrough) —
    /// land at this share; hits beyond it land in full. The gap is what makes
    /// attacking dear: infantry absorbs with defence when it holds and with its
    /// far smaller breakthrough when it goes forward.
    int absorbed_land_permille = 250;

    /// The share of landed damage that kills men (HP); the rest spends
    /// readiness. Readiness takes the larger share, so most fights end in a
    /// retreat rather than a death — which is how real units fail.
    int hp_share_permille = 300;

    /// Milli-hits of HP damage that kill one man.
    int hp_cost = 400;

    /// Milli-hits of readiness damage, per man, that spend a unit's whole
    /// readiness.
    int readiness_cost = 185;

    /// A BATTLE IS WEEKS LONG, NOT DAYS (Ben, 2026-10-29; MILITARY.md § Battles).
    /// One term on the damage a side takes in a day, applied to the landed hits after
    /// the visible share, so men and readiness slow together and a battle kills the
    /// same share of its men it always did, over more days:
    ///
    ///   day_damage_permille — every day's landed damage x this. At 125 (1/8) a
    ///     parity fight of base infantry, which the round once spent in about seven
    ///     days, runs about forty (move_by_days D6; 167 measured 29.8, the low edge).
    ///
    /// NO ROUT TERM (Ben, 2026-11-27, retired): an uneven fight is quicker only because
    /// the larger side fires more. Measured in campaign_battle_harness C4 and C10a and
    /// move_by_days_harness D6.
    int day_damage_permille = 125;

    /// FLANKING (Ben, 2026-11-27; MILITARY.md § Battles, "Flanking"): while the attack
    /// holds two or more edges of the defended tile, the readiness its fire spends on
    /// the defender is x this. Readiness only, never deaths; it does not stack.
    int flank_readiness_permille = 1300;

    /// LIKE FORCES ENTRENCH (Ben, 2026-10-29; MILITARY.md § Battles). When neither side
    /// out-hits the other by more than `entrench_ratio_permille` (raw hits, the ground
    /// included), the battle is DUG IN for that day: the day's landed damage KILLS fewer
    /// men - its men share is scaled by `entrench_casualty_permille` (dug-in troops lose
    /// cohesion, not lives); the readiness share lands in full. Leaving the band leaves
    /// entrenchment the same day.
    /// NO READINESS RECOVERS IN A BATTLE (Ben, 2026-11-27, retiring the dug-in recovery
    /// of 2026-10-29): stocks refill in the fight, readiness only out of contact. So no
    /// fight holds forever: a parity fight is fought out in some fifty days (day_damage
    /// 125, base infantry spending about 20 readiness a day), and supply decides it
    /// through the fire it keeps up (`land_combatant::supply`, `carried`).
    int entrench_ratio_permille    = 1250;
    int entrench_casualty_permille = 100;

    /// How much the battle ground's terrain_defence divides the ATTACKER's hits:
    /// hits x 1000 / (1000 + terrain_defence x this / 1000). At 1000 a mountain
    /// (terrain_defence 1000) halves them.
    int terrain_attack_scale = 1000;

    /// A BRIDGE FAVOURS THE DEFENDER (Ben, 2026-12-31): a unit attacking off a bridge, or onto
    /// one, fights at this many thousandths of its strength, on top of the ground's own.
    int bridge_attack_permille = 400;

    /// Side readiness (the strength reading) at or below which the phase reads
    /// WAVERING. A reading only — no unit breaks on it.
    int wavering_readiness = 300;

    /// Morale a battle's winners gain, and its losers (and every unit that
    /// retreats) lose, per-mille (battle_system.cpp).
    int morale_win  = 50;
    int morale_loss = 100;

    /// Out of contact, PER DAY (Ben, 2026-10-28: readiness and morale recover daily,
    /// on the day step with the march and the battles): readiness regained (scaled by
    /// supply, never above morale), and the most morale moves toward the unit's
    /// supply. RAISED FOR ATTRITION (Ben, 2026-11-27): readiness recovers only out of a
    /// battle, so a beaten line must come back quickly for a war to be a long contest of
    /// attrition rather than a spiral of lost fights - a spent unit at full supply is fit
    /// again in five days, and a lost battle's morale (100) is regained in four.
    int readiness_recovery_permille = 200;
    int morale_recovery_permille    = 25;

    /// WITHDRAWAL COST. Disengaging is a first-class verb, not a failure state,
    /// but it is never free — otherwise committing force carries no risk and
    /// the fight is a coin flip you can always re-toss. The cost has three
    /// terms, and the second and third are what make late withdrawal dear:
    ///   base        — the flat price of turning your back at all;
    ///   per_round   — every round already fought adds to it (a force in
    ///                 contact cannot simply walk away);
    ///   pursuit     — a share of how far BEHIND the withdrawing side is, so
    ///                 breaking off while losing badly is where armies die.
    /// Note the rounds already fought have ALSO cost their own attrition, so
    /// the total price of a late withdrawal compounds twice over.
    ///
    /// THE PER-ROUND TERM IS CAPPED (BL-1453 fix round, 2026-10-29). With no round
    /// cap a battle can run 90-180 days, and 25 a round uncapped would reach the
    /// side's whole force by day 40. It grows 25 a round to `withdraw_per_round_cap`
    /// 250 (day 10) and holds there, so the first ten days price as they always did
    /// and the dearest exit — 20 + 250 + a pursuit of at most 400 — is 670 per-mille
    /// of the leaving side's men: a late exit stays dear and never takes them all.
    ///
    /// RE-CUT FOR WEEKS-LONG BATTLES (BL-1453 retune, 2026-10-29): 6 a round to the
    /// cap of 250 (day 42, about a parity battle's length), so a break-off in the
    /// first week of a forty-day fight is cheap and one at its end is dear. The
    /// dearest exit is still 20 + 250 + 400 = 670 per-mille of the leaving side's men.
    int withdraw_base_permille          = 20;
    int withdraw_per_round_permille     = 6;
    int withdraw_per_round_cap_permille = 250;
    int withdraw_pursuit_scale          = 400;

    /// PACING IS BY THE DAY (Ben, 2026-10-28; MILITARY.md § Battles ruling 3,
    /// BL-1445 move by days): rounds fought per DAY. Battles step every day, from
    /// the daily military pass (`run_military_day`), and contact is checked every
    /// day, so the day a march meets a hostile stack is the day its battle opens.
    ///
    /// One round a day, with no cap on the rounds: a battle runs until a side is
    /// broken or withdraws (move_by_days_harness D6 measures the days by force
    /// ratio). The round's damage is unchanged - its scale was already a day's
    /// fighting once a round is a day. Withdrawal is honoured at the day boundary,
    /// so a commander has a decision every day of the fight. Was `rounds_per_tick
    /// = 3` (two economy ticks, 180 days, to a stalemate).
    int rounds_per_day = 1;

    /// BL-1426: THE BUNKER (MILITARY.md § Fortifications). Units defending a tile
    /// that carries their own nation's completed bunker fight from concrete, each
    /// term scaled by the bunker's condition (`fortify_combatant`):
    ///   bunker_defence_permille  — added to the unit's defence, per-mille of it: at
    ///     300 and full condition a defence of 90 absorbs as 117. Was 500 (first cut);
    ///     Ben, 2026-11-03 (NR-1124): +30%, so a supplied 2:1 attack breaks a bunker
    ///     slowly and artillery shortens it (the target: battle_engagement_harness B23i, B23j).
    ///   bunker_hardness_permille — the share of the unit's SOFT part the concrete
    ///     makes hard to soft attack (`land_combatant::cover`): (1000 - h) x this /
    ///     1000. At 300 base infantry (hardness 0) takes soft fire on 700 of itself. Was
    ///     400 (first cut), which alone held a supplied 2:1 past day 400; Ben,
    ///     2026-11-03, chose 300 so the B23i target holds (taken on day 96).
    ///     Hardness plus cover stays inside 0..1000. It screens soft fire only: read
    ///     as plain hardness it would open the unit to hard fire, and armour (hard
    ///     140 over soft 100) would land 1.8x its open-ground hits on a bunker
    ///     (campaign_battle_harness C8 measured it before this was settled).
    ///   bunker_shelling_permille — condition each fighting ARTILLERY unit of the
    ///     attacker takes off the bunker per day, scaled by its carried attack
    ///     (`bunker_shelling_day`). At 12, three batteries strip a bunker in about a
    ///     month; the quarter's repair pass (air_params::repair_permille_per_day, 4)
    ///     mends it more slowly than one battery wears it.
    /// Shelling is the first cut kept (Ben, 2026-11-03); all three are
    /// measured in campaign_battle_harness C8.
    int bunker_defence_permille  = 300;
    int bunker_hardness_permille = 300;
    int bunker_shelling_permille = 12;
};

/// Which side is breaking off. `none` means fight it out.
enum class withdrawing_side : uint8_t
{
    none     = 0,
    attacker = 1,
    defender = 2,
};

/// How the fight ended. Withdrawal is its own end state rather than a flavour
/// of defeat — the whole point is that pulling out is a decision, not a loss.
enum class campaign_battle_end : uint8_t
{
    in_progress       = 0, ///< Only seen on a live campaign_battle_state.
    attacker_broken   = 1, ///< No attacking unit is left fighting (all spent or dead).
    defender_broken   = 2,
    attacker_withdrew = 3,
    defender_withdrew = 4,
    /// PRODUCED BY NOTHING since 2026-10-29 (Ben: battles have no maximum duration;
    /// the `max_rounds` stalemate is gone). Kept so a saved battle or dispatch that
    /// ended on it still reads; never renumber.
    stalemate         = 5,
};

/// One round's public record — what a watching player is shown, and what a
/// commander reads before deciding whether to pull out.
struct campaign_battle_round
{
    int round = 0;                    ///< 1-based.
    int attacker_power = 0;           ///< Milli-hits that side LANDED this round (BL-1421).
    int defender_power = 0;
    battle_result round_winner = battle_result::defender_victory; ///< More landed; defender on a tie.
    int attacker_strength_permille = 0; ///< Side readiness AFTER this round (`side_readiness`).
    int defender_strength_permille = 0;
};

/// The result of a whole campaign battle.
///
/// Losses are per-mille fractions of each side's OWN committed count, exactly
/// as battle_outcome's are — this resolver never mutates a unit_component, so
/// applying the fraction to real units is the caller's job.
struct campaign_battle_outcome
{
    campaign_battle_end end = campaign_battle_end::stalemate;

    /// Who held the field. On a withdrawal the side that stayed holds it, even
    /// if it was losing on points — ground is held by whoever is still on it.
    battle_result result = battle_result::defender_victory;

    int rounds_fought = 0;

    int attacker_losses_permille = 0; ///< 1000 - final strength.
    int defender_losses_permille = 0;
    int attacker_strength_permille = 0; ///< What marched away, 0..1000.
    int defender_strength_permille = 0;

    /// How lopsided the finish was, 0..1000, from the final strength gap.
    int decisiveness = 0;

    /// The folded stream seed, carried out for logging and replay diffing.
    uint64_t stream_seed = 0;

    std::vector<campaign_battle_round> rounds;
};

/// One unit in a land fight (BL-1421). The resolver is world-free, so the
/// caller builds these from `unit_component`s, steps, and writes `men` and
/// `readiness` back. A vector of these is ALWAYS in ascending unit id: the
/// men-loss remainder is handed out in vector order.
struct land_combatant
{
    entity_id         unit      = null_entity;
    int               men       = 0;    ///< HP: ELEMENTS fit to fight (men, tanks, guns). Mutated by the round.
    /// BL-1748 (MILITARY.md § The unit model): the unit's CLASS's establishment, the elements
    /// per 50 reference men (`unit_scale_establishment`). The round reads `men` as REFERENCE
    /// men (men x k_land_reference_men / establishment) and lands deaths as elements. 0 (a
    /// caller that records none): men ARE reference men, and the round is exactly what it was.
    int               establishment = 0;
    int               readiness = 1000; ///< Per-mille. Mutated by the round; 0 = out of the fight.
    int               morale    = 1000; ///< Per-mille. Scales the hits this unit deals.
    /// Per-mille. Scales the hits this unit deals: its CARRIED SUPPLIES' term on
    /// attack (BL-1452, `carried_attack_permille` — ammunition x equipment, with the
    /// flat hunger step), not the network's supply factor, which only refills them.
    int               supply    = 1000;
    /// Per-mille. Scales the hits this unit ABSORBS (defence / breakthrough): its
    /// carried ammunition x equipment (BL-1452, `carried_combat_permille`).
    int               carried   = 1000;
    /// Per-mille. BL-1455 (terrain and the classes): the unit's class's fight scale on
    /// the battle ground, a road there halving the debuff (`terrain_fight_permille`).
    /// Scales its soft and hard hits AND its defence and breakthrough. 1000 = no effect.
    int               terrain   = 1000;
    /// Per-mille. BL-1966 (MILITARY.md § Technology and strength): what the owner's held nodes
    /// put on this unit, on the hits it deals and the hits it absorbs. May pass 1000. Set by the
    /// caller (`land_tech_permille`); 1000 = no effect.
    int               tech      = 1000;
    land_combat_stats stats{};          ///< unit_land_stats(), resolved at build.
    /// BL-1453 (MILITARY.md § Recon): the share of THIS unit the enemy side sees,
    /// per-mille — every hit landed on it is scaled by it. Set by the caller before
    /// each round (`visible_share_permille`); 1000 (fully seen) for a caller that
    /// models no recon, which leaves the round exactly as it was.
    int               visible   = 1000;
    /// BL-1453 (cold review): the sub-unit remainders carried day to day - readiness
    /// in (milli-hits x 10^6) against one element's reference milli-men x readiness_cost
    /// (BL-1752: one sub-unit pool point), men in milli-hits against hp_cost. Built from and written back to the unit (`unit_component::
    /// battle_ready_carry` / `battle_hp_carry`, saved).
    int64_t           ready_carry = 0;
    int64_t           hp_carry    = 0;
    /// BL-1426 (MILITARY.md § Fortifications): THE BUNKER'S HARDNESS, per-mille — the
    /// share of this unit's soft part that concrete makes hard to SOFT attack. It
    /// takes the attacker's soft fire away and, unlike the unit's own hardness, does
    /// not open it to hard fire: concrete never lets a tank hit infantry harder than
    /// in the open. Held inside 1000 - stats.hardness. Set by `fortify_combatant` on a
    /// defender; 0 elsewhere, which leaves the round exactly as it was.
    int               cover       = 0;
    /// BL-1749 (MILITARY.md § Battles, "Sub-units"): the unit's class's sub-unit count,
    /// and its sub-units in line order, held in step with `men` and `readiness` by the
    /// round (`reconcile_sub_units`). 0: the caller models none, and the round is
    /// exactly what it was - the sub-units only say where the day's totals land.
    int                         subunit_count = 0;
    std::vector<sub_unit_state> subs;
    /// THE LAST STAND (Ben, 2026-12-31; MILITARY.md § Battles, "Retreat"): the unit has no
    /// ground to fall back to. Set by the caller each day. It is in the fight while it has
    /// men: with its line empty, every sub-unit left stands again at no readiness, fires as
    /// the line does, and takes in men every hit it has no readiness to spend on.
    bool                        cornered = false;
};

/// BL-1749: where a sub-unit stands - in the line (readiness above zero), fallen back
/// (no readiness, still with its unit and still firing) or destroyed (no elements).
enum class sub_unit_line : uint8_t
{
    in_line     = 0,
    fallen_back = 1,
    destroyed   = 2,
};

inline sub_unit_line sub_unit_status(const sub_unit_state& s)
{
    return s.elements == 0 ? sub_unit_line::destroyed
         : s.pool > 0      ? sub_unit_line::in_line
                           : sub_unit_line::fallen_back;
}

/// A sub-unit's readiness, per-mille (its pool over its elements; 0 when destroyed).
inline int sub_unit_readiness(const sub_unit_state& s)
{
    return s.elements > 0 ? static_cast<int>(s.pool / s.elements) : 0;
}

/// BL-1749 (MILITARY.md § Battles, "Sub-units"): bring @p subs into step with a unit of
/// @p count elements at @p readiness per-mille. Pure, integer, no draw.
///   - EMPTY: @p n sub-units (at least 1, at most `k_max_sub_units`), the elements split evenly, the
///     remainder to the lowest indices, levelled.
///   - ELEMENTS LOST fall front first: the lowest-index sub-unit in the line, then the next;
///     with none in the line, the lowest-index one standing. Each takes the UNIT's readiness
///     with it, so the unit's readiness is unchanged by its deaths. ELEMENTS GAINED (a refit) go to the emptiest, ties to the lowest index.
///   - READINESS: the pools sum to exactly @p readiness x @p count. An excess is spent front
///     first; a shortfall RALLIES - the highest-index fallen-back sub-unit first, to full,
///     then the rest from the back. @p level instead sets every sub-unit to @p readiness
///     (out of contact, every sub-unit recovers and rejoins the line).
void reconcile_sub_units(std::vector<sub_unit_state>& subs, int count, int readiness, int n, bool level);

/// BL-1752: a unit's readiness as its sub-units hold it - their pools' mean over their
/// elements, floored, and at least 1 while any sub-unit stands in the line. 0 when the
/// line is empty. A readiness equal to this is the sub-units' own, and reconciling with
/// it leaves their spread alone.
int sub_units_readiness(const std::vector<sub_unit_state>& subs);

/// BL-1749: one unit in one day's record - its side (0 attacker, 1 defender) and its
/// sub-units as the day ended.
struct battle_day_unit
{
    entity_id                   unit = null_entity;
    uint8_t                     side = 0;
    std::vector<sub_unit_state> subs;
    bool operator==(const battle_day_unit& o) const { return unit == o.unit && side == o.side && subs == o.subs; }
};

/// BL-1749: the day record's bounds - at most this many days a battle, units a day. The
/// recorder stops at them and the v103 reader refuses past them.
inline constexpr std::size_t k_battle_day_max_days  = std::size_t{1} << 16;
inline constexpr std::size_t k_battle_day_max_units = std::size_t{1} << 12;
/// The most sub-units a unit may hold (a class's count is at most ten).
inline constexpr int k_max_sub_units = 64;

/// BL-1749 (MILITARY.md § Battles, "Sub-units", the day's record): what the battle viewer
/// draws for one day fought - every unit's sub-units and each side's readiness after the
/// day's damage, before the day's retreats.
struct battle_day_record
{
    int32_t                      attacker_readiness = 0;
    int32_t                      defender_readiness = 0;
    /// BL-1750 (SELECTION.md § The battle viewer): the day's last round was fought
    /// ENTRENCHED (`campaign_round_entrenched`) - the viewer's dug-in shading.
    uint8_t                      entrenched = 0;
    /// BL-1750: each side's men lost since the battle opened, as the player counts them
    /// (`unit_personnel`, the sum the viewer's header shows) - NOT the dispatch's
    /// `*_men_lost`, which are reference men for sentiment. Summed day by day.
    int32_t                      attacker_lost = 0;
    int32_t                      defender_lost = 0;
    std::vector<battle_day_unit> units;
    bool operator==(const battle_day_record& o) const
    {
        return attacker_readiness == o.attacker_readiness && defender_readiness == o.defender_readiness
            && entrenched == o.entrenched && attacker_lost == o.attacker_lost
            && defender_lost == o.defender_lost && units == o.units;
    }
};

/// BL-1453 (MILITARY.md § Recon, Ben 2026-10-29): THE VISIBLE SHARE of a defending
/// unit, per-mille — min(1, the attacker's recon stock / the unit's stealth), the stock
/// in milli-points. A target with no stealth is fully seen. The attacker's units are
/// always fully seen: the defender's hits are always full.
int visible_share_permille(int64_t recon_milli, int target_stealth);

/// Still in the fight: men standing and readiness left, or men standing and nowhere to
/// fall back to (`land_combatant::cornered`).
inline bool land_combatant_fighting(const land_combatant& c)
{
    return c.men > 0 && (c.readiness > 0 || c.cornered);
}

/// A cornered unit whose line is empty: it fights on at no readiness, to the last man.
inline bool land_combatant_last_stand(const land_combatant& c)
{
    if (!c.cornered || c.men <= 0)
        return false;
    if (c.subs.empty())
        return c.readiness <= 0;
    for (const sub_unit_state& s : c.subs)
        if (s.elements > 0 && s.pool > 0)
            return false;
    return true;
}

/// A side's STRENGTH READING since BL-1421: its men-weighted mean readiness,
/// per-mille, over combatants with men standing (0 when none). What the card,
/// the phase, the dispatch and the withdrawal price read.
int side_readiness(const std::vector<land_combatant>& side);

/// BL-1426 (MILITARY.md § Fortifications): raise a DEFENDING combatant by the bunker
/// on its tile at @p condition_permille (0..1000; 0 or below changes nothing). Its
/// defence gains `bunker_defence_permille` of itself and `bunker_hardness_permille` of
/// its soft share is screened from soft attack (`land_combatant::cover`), each scaled
/// by the condition; hardness plus cover stays in 0..1000. Integer, pure. Called by
/// the caller before each round; never on an attacker.
void fortify_combatant(land_combatant& c, int condition_permille, const campaign_battle_params& p = {});

/// BL-1426: the condition one day of shelling takes off a bunker — the sum over the
/// attacker's fighting artillery of `bunker_shelling_permille` x that unit's carried
/// attack (per-mille). @p artillery_attack_permille holds one entry per firing unit.
int bunker_shelling_day(const std::vector<int>& artillery_attack_permille,
                        const campaign_battle_params& p = {});

/// A battle in progress. THE SPAN IS MODELLED EXPLICITLY: a caller steps this
/// round by round, so the withdrawal window is a real window rather than a
/// parameter pretending to be one. The UI drives it a round at a time; a
/// headless caller runs resolve_campaign_battle below.
///
/// Everything mutable to the fight lives here, including the rng state, so
/// stepping is a pure function of (state, params).
struct campaign_battle_state
{
    // CARRIED FOR THE STREAM SHAPE ONLY since BL-1421. The land round reads its
    // forces from the caller's combatants, not from these stacks, and reads no
    // doctrine or season; the fields stay so a saved battle keeps its v57 shape.
    // begin_campaign_battle leaves the stacks empty.
    std::vector<army_stack_entry> attacker;
    std::vector<army_stack_entry> defender;
    doctrine_row attacker_doctrine{};
    doctrine_row defender_doctrine{};

    // The three tile axes (BL-519). The defaults are the BL-519 spelling of the
    // old `grassland` default, not a new one: grass on sedimentary ground at the
    // density decompose_biome grades a grassland to.
    terrain_substrate   terrain_sub     = terrain_substrate::sedimentary;
    terrain_cover       terrain_cov     = terrain_cover::grass;
    std::uint8_t        terrain_density = 150u;
    terrain_landform    terrain_lf      = terrain_landform::plains;
    season              battle_season = season::summer;
    int attacker_supply = 1000; ///< Mean supply at open, for the record; the round reads each unit's.
    int defender_supply = 1000;

    int attacker_strength_permille = 1000; ///< `side_readiness`, refreshed after every round.
    int defender_strength_permille = 1000;

    /// UNUSED since 2026-10-29 (battles carry no randomness, so no step draws).
    /// Still set to `stream_seed` at open, hashed and saved in the battle section, so an
    /// older save loads and the battle record's layout is unchanged. Nothing advances or
    /// reads it.
    uint64_t rng_state  = 0;
    /// The folded seed. No longer drives any draw; still read by the dispatch text,
    /// which folds it with the round index to vary wording (battle_dispatch_text.cpp).
    uint64_t stream_seed = 0;

    int rounds_fought = 0;
    campaign_battle_end end = campaign_battle_end::in_progress;

    std::vector<campaign_battle_round> rounds;
};

// ---------------------------------------------------------------------------
// The world-held record (BL-467)
// ---------------------------------------------------------------------------

/// One battle in progress, as `world` holds it.
///
/// WHY THIS IS A RECORD AND NOT A CALL. Until BL-467 both resolvers were pure
/// functions with no production caller — the military layer could COMPUTE a fight
/// but could not HAVE one, because nothing owned a fight between ticks. This
/// struct is that ownership: it is what makes a battle a thing in the world with
/// a duration, rather than an answer somebody computed.
///
/// IDENTITY is (tile, attacker, defender), the tile being the DEFENDED one
/// (Ben, 2026-10-27). A nation pair fights at most one battle per tile at a time
/// — a third nation attacking the same tile opens its own battle rather than
/// joining or splitting this one.
struct active_battle
{
    entity_id tile     = null_entity;  ///< The defended tile: identity and ground (MILITARY.md § Battles).
    /// The province `tile` lies in, DERIVED at open (and read from the stream on
    /// load) — kept for the province holder, the dispatch text and the card,
    /// which still speak of provinces. Never part of the identity.
    uint32_t  province = 0;
    entity_id attacker = null_entity;  ///< The nation whose attack opened it.
    entity_id defender = null_entity;

    /// Participating unit ids per side, ASCENDING. Ascending because the
    /// per-unit loss remainder is assigned by ascending entity id, so the order
    /// is load-bearing rather than cosmetic (see distribute_losses).
    std::vector<entity_id> attacker_units;
    std::vector<entity_id> defender_units;

    /// The ground the fight is ON: the defended tile, always equal to `tile`
    /// (ruling 2 since 2026-10-27). Kept as its own field because the battle card
    /// frames it and the stream has carried it since world_save_version 30; the
    /// identity tile is SAVED in this slot (v63), so a pre-v63 battle's key is
    /// its ground tile.
    entity_id ground_tile = null_entity;

    /// THE ATTACKING STACK, ascending: the units whose march made the attack. A
    /// subset of `attacker_units` — the rest joined from adjacent tiles. When the
    /// attacker holds the field these advance onto `tile`; joined stacks stay
    /// (Ben, 2026-10-27). Saved (world_save_version 63); empty for a pre-v63
    /// battle, which therefore advances no one.
    std::vector<entity_id> attacking_units;

    /// The resolver's own state: strengths, the stream, rounds fought, and the
    /// per-round trace. Held whole rather than copied field-by-field so the
    /// campaign resolver stays the single source of what a round does.
    campaign_battle_state state;

    /// BL-1453 (MILITARY.md § Recon): THE ATTACKER'S RECON STOCK, milli-points — one per
    /// battle, every defending unit's stealth compared against it. Opened at the recon
    /// of the attacker's units that faced the tile a whole day, grown after every day's
    /// round by the recon of its units in the battle, its adjacent units and its air,
    /// until it covers the stealthiest defender. Saved (world_save_version 67).
    int32_t attacker_recon_milli = 0;

    /// RETIRED (Ben, 2026-11-27): nothing sets it, and an older save's value is
    /// dropped on load. Kept so the save layout reads unchanged.
    /// A withdrawal asked for since the last round batch, honoured at the TICK
    /// BOUNDARY before the next one. Held here rather than applied on request
    /// because that delay IS the withdrawal window — applying it the instant it
    /// is asked for would make breaking off free of the round you are already in.
    /// Cleared once honoured.
    withdrawing_side withdraw_requested = withdrawing_side::none;

    /// BL-1749 (MILITARY.md § Battles, "Sub-units"): ONE RECORD PER DAY FOUGHT, oldest
    /// first - the battle viewer's history. Saved (the v103 section); not hashed (it is a
    /// display buffer, as `state.rounds` is); erased with the battle.
    std::vector<battle_day_record> days;
};

/// Ordering for `world::battles` — (tile, attacker, defender), ascending.
/// The container is kept sorted by this so a walk over live battles is
/// order-independent, which matters because the corp and unit containers the
/// battles were discovered from are UNORDERED.
inline bool battle_order_less(const active_battle& a, const active_battle& b)
{
    if (a.tile != b.tile) return a.tile < b.tile;
    if (a.attacker != b.attacker) return a.attacker < b.attacker;
    return a.defender < b.defender;
}

/// BL-1453: is a fight in which one side deals @p a raw hits and the other @p b
/// ENTRENCHED — neither out-hitting the other by more than `entrench_ratio_permille`?
/// Two sides that deal nothing are not (a fight with no hits has nothing to dig in
/// against; it runs until the attacker withdraws).
bool battle_entrenched(int64_t a, int64_t b, const campaign_battle_params& params = {});

/// BL-1750: would the NEXT round of @p st, between these sides as they stand, be fought
/// entrenched? The round's own test (`step_campaign_battle` reads it through this), so the
/// day record's dug-in flag cannot drift from what the round did.
bool campaign_round_entrenched(const campaign_battle_state&       st,
                               const std::vector<land_combatant>& attacker,
                               const std::vector<land_combatant>& defender,
                               const campaign_battle_params&      params = {});

/// Fold @p id into the battle's stream seed. Exposed so a caller can log it
/// and so a harness can assert that two different identities really do produce
/// different streams.
uint64_t campaign_battle_seed(const campaign_battle_identity& id);

/// Open a battle over two sides' combatants (each ascending by unit id).
/// Nothing is resolved yet — round 1 happens on the first step_campaign_battle
/// call, which is what gives a commander a window at all.
campaign_battle_state begin_campaign_battle(const campaign_battle_identity&    id,
                                            const std::vector<land_combatant>& attacker,
                                            const std::vector<land_combatant>& defender,
                                            terrain_substrate                  terrain_sub,
                                            terrain_cover                      terrain_cov,
                                            std::uint8_t                       terrain_density,
                                            terrain_landform                   terrain_lf);

/// Fight one round over @p attacker and @p defender, mutating their men and
/// readiness in place. Both sides' hits are computed from the state BEFORE the
/// round and applied together. A side with no unit fighting at the start of a
/// round deals nothing and absorbs nothing — its spent units are overrun, the
/// enemy's hits landing on them in full — and is broken. Returns false once the
/// battle is over (@p st.end set), at which point further calls are no-ops.
/// BL-1752 (Ben, 2026-11-27): the side totals are the deterministic arithmetic of its
/// inputs; the one draw is where each sub-unit's shot lands, off @p st.stream_seed, the
/// round and the shooter, so a replay fights the same battle. @p defender_flanked: the
/// attack holds two or more edges of the defended tile, and the readiness its fire
/// spends on the defender costs `flank_readiness_permille`.
bool step_campaign_battle(campaign_battle_state&        st,
                          std::vector<land_combatant>&  attacker,
                          std::vector<land_combatant>&  defender,
                          const campaign_battle_params& params = {},
                          bool                          defender_flanked = false);

/// Break off. The withdrawing side pays the three-term parting cost IN MEN —
/// `quote_withdrawal`'s total, per-mille of its standing men, floor shares then
/// the remainder in vector order — and the fight ends; the side that stayed
/// holds the field. @p leaving is the withdrawing side's combatants. Consumes no
/// draws — disengaging is a decision, not another gamble. A no-op on an
/// already-finished battle or on withdrawing_side::none. @return men removed.
int withdraw_campaign_battle(campaign_battle_state&        st,
                             withdrawing_side              side,
                             std::vector<land_combatant>&  leaving,
                             const campaign_battle_params& params = {});

/// The parting cost, per-mille, that withdraw_campaign_battle charges @p side:
/// base + rounds fought x per-round + pursuit x how far behind, clamped.
int withdrawal_cost_permille(const campaign_battle_state& st, withdrawing_side side,
                             const campaign_battle_params& params = {});

/// Read the finished (or in-progress) state as an outcome record.
campaign_battle_outcome campaign_battle_result(const campaign_battle_state& st);

/// Run a battle to conclusion with a SCRIPTED withdrawal plan — the headless
/// and AI-side path, and the one a harness drives. @p withdraw_after_round is
/// 1-based and means "fight that many rounds, then break off"; pass <= 0 (or
/// withdrawing_side::none) to fight it out.
///
/// This is a convenience wrapper over begin/step/withdraw and adds no rules of
/// its own, so a scripted run and a player-driven one resolve identically.
///
/// @p attacker and @p defender are taken by value and fought on copies; pass
/// out-params to read the men and readiness each side ended on.
///
/// @p round_budget (BL-1453): a battle has no maximum duration, and an entrenched
/// fully supplied pair holds by design, so this headless runner stops after that
/// many rounds and returns the fight as it stands (`end` in_progress). A harness
/// budget, never a game rule.
campaign_battle_outcome resolve_campaign_battle(const campaign_battle_identity& id,
                                                std::vector<land_combatant>     attacker,
                                                std::vector<land_combatant>     defender,
                                                terrain_substrate               terrain_sub,
                                                terrain_cover                   terrain_cov,
                                                std::uint8_t                    terrain_density,
                                                terrain_landform                terrain_lf,
                                                withdrawing_side                withdrawer = withdrawing_side::none,
                                                int                             withdraw_after_round = 0,
                                                const campaign_battle_params&   params = {},
                                                std::vector<land_combatant>*    attacker_out = nullptr,
                                                std::vector<land_combatant>*    defender_out = nullptr,
                                                int                             round_budget = 3650);
