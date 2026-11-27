#include "campaign_battle.hpp"

#include "terrain_combat.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace {

int clamp_permille(int v) { return std::clamp(v, 0, 1000); }

/// BL-1748 (MILITARY.md § The unit model, "The fight does not move"): a combatant's
/// REFERENCE men, milli. Every per-man number reads this, so a full unit of any class
/// fights as a 50-man unit did. No establishment recorded: its men are reference men
/// (men x 1000), and every sum below reduces to the arithmetic it always was.
int64_t ref_milli(const land_combatant& c)
{
    const int64_t men = std::max(0, c.men);
    return c.establishment > 0 ? men * k_land_reference_men * 1000 / c.establishment : men * 1000;
}

/// Reference milli-men ONE element of @p c stands for (1000 with no establishment).
int64_t element_ref_milli(const land_combatant& c)
{
    return c.establishment > 0 ? std::max<int64_t>(1, int64_t{k_land_reference_men} * 1000 / c.establishment)
                               : 1000;
}

/// Elements of @p c that @p hits_milli milli-hits kill at @p hp_cost milli-hits a
/// REFERENCE man (floor), and the milli-hits those elements cost (ceil, so the carry
/// never manufactures a hit).
int64_t elements_dead(const land_combatant& c, int64_t hits_milli, int64_t hp_cost, int64_t& spent)
{
    if (hits_milli <= 0) { spent = 0; return 0; }
    if (c.establishment <= 0)
    {
        const int64_t dead = hits_milli / hp_cost;
        spent = dead * hp_cost;
        return dead;
    }
    const int64_t den  = hp_cost * k_land_reference_men;
    const int64_t dead = hits_milli * c.establishment / den;
    spent = (dead * den + c.establishment - 1) / c.establishment;
    return dead;
}

/// splitmix64 — the same shape as continents.cpp / creeds.cpp / body_names.cpp
/// use, kept local for the same reason they do: a battle's stream must not be
/// reachable from, or perturbable by, anything else in the world.
uint64_t splitmix64(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    uint64_t z = x;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

/// Men standing among a side's FIGHTING units.
int64_t fighting_men(const std::vector<land_combatant>& side)
{
    int64_t n = 0;
    for (const land_combatant& c : side)
        if (land_combatant_fighting(c))
            n += c.men;
    return n;
}

/// The men-weighted hardness of a side's fighting units, per-mille. A side with
/// none fighting is read as soft — its spent units are caught in the open.
int64_t side_hardness(const std::vector<land_combatant>& side)
{
    int64_t men = 0, hard = 0;
    for (const land_combatant& c : side)
        if (land_combatant_fighting(c))
        {
            men  += ref_milli(c); // BL-1748: weighted by reference men
            hard += ref_milli(c) * std::clamp(c.stats.hardness, 0, 1000);
        }
    return men > 0 ? hard / men : 0;
}

/// BL-1426: the men-weighted COVER of a side's fighting units, per-mille — the share
/// of their soft part a bunker screens from soft attack (`land_combatant::cover`).
/// Each unit's cover is held inside 1000 - its hardness, so hardness + cover <= 1000
/// for the side too. 0 for a side with no bunker, which leaves the round unchanged.
int64_t side_cover(const std::vector<land_combatant>& side)
{
    int64_t men = 0, cover = 0;
    for (const land_combatant& c : side)
        if (land_combatant_fighting(c))
        {
            men   += ref_milli(c); // BL-1748
            cover += ref_milli(c)
                   * std::clamp(c.cover, 0, 1000 - std::clamp(c.stats.hardness, 0, 1000));
        }
    return men > 0 ? cover / men : 0;
}

/// BL-1752 (MILITARY.md § Battles, "Sub-units"): a sub-unit stands in the LINE while it
/// has elements and readiness. Only the line fires, and only the line is fired at.
bool sub_in_line(const sub_unit_state& s) { return s.elements > 0 && s.pool > 0; }

/// The elements of @p c in its line: the ones that fire. All its men when it models no
/// sub-units, and none when it is spent.
int64_t line_elements(const land_combatant& c)
{
    if (!land_combatant_fighting(c))
        return 0;
    if (c.subs.empty())
        return c.men;
    int64_t e = 0;
    for (const sub_unit_state& s : c.subs)
        if (sub_in_line(s)) e += s.elements;
    return std::min<int64_t>(e, c.men);
}

/// Milli-hits ONE unit's whole men would deal against a target of @p target_hardness
/// and @p target_cover: men x (soft x (1 - h - cover) + hard x h), scaled by the unit's
/// morale, supply and ground. The cover takes soft fire away and gives none to hard
/// fire (BL-1426).
int64_t unit_hits(const land_combatant& c, int64_t target_hardness, int64_t target_cover)
{
    const int64_t soft_share = std::max<int64_t>(0, 1000 - target_hardness - std::max<int64_t>(0, target_cover));
    const int64_t per_man = (static_cast<int64_t>(std::max(0, c.stats.soft)) * soft_share
                           + static_cast<int64_t>(std::max(0, c.stats.hard)) * target_hardness) / 1000;
    return ref_milli(c) * per_man / 1000 // BL-1748: per reference man
         * clamp_permille(c.morale) / 1000 * clamp_permille(c.supply) / 1000
         * clamp_permille(c.terrain) / 1000; // BL-1455: the class's ground
}

/// Milli-hits a side deals: per unit, its line's share of `unit_hits`. A fallen-back
/// sub-unit fires nothing (Ben, 2026-11-27), so a thinning line fires less.
int64_t side_hits(const std::vector<land_combatant>& side, int64_t target_hardness, int64_t target_cover = 0)
{
    int64_t hits = 0;
    for (const land_combatant& c : side)
    {
        const int64_t line = line_elements(c);
        if (line <= 0 || c.men <= 0)
            continue;
        hits += unit_hits(c, target_hardness, target_cover) * line / c.men;
    }
    return hits;
}

/// Milli-hits a side can absorb: men x defence when it defends, men x
/// breakthrough when it attacks, scaled by the unit's carried ammunition and
/// equipment (BL-1452, `land_combatant::carried`).
int64_t side_absorb(const std::vector<land_combatant>& side, bool defending)
{
    int64_t absorb = 0;
    for (const land_combatant& c : side)
        if (land_combatant_fighting(c))
            absorb += ref_milli(c) // BL-1748: per reference man
                    * std::max(0, defending ? c.stats.defence : c.stats.breakthrough) / 1000
                    * clamp_permille(c.carried) / 1000
                    * clamp_permille(c.terrain) / 1000; // BL-1455: the class's ground
    return absorb;
}

/// BL-1453 retune (Ben, 2026-10-29: "a battle is weeks long, not days"): THE DAY'S
/// DAMAGE SCALE on @p landed milli-hits a side takes — `day_damage_permille`, raised
/// by the rout term when the dealer's raw hits @p dealt exceed the taker's own
/// @p taken by more than `rout_ratio_permille` (x (ratio / line)^3, capped).
int64_t day_scaled(int64_t landed, int64_t dealt, int64_t taken, const campaign_battle_params& p)
{
    if (landed <= 0)
        return landed;
    int64_t scale = std::max(0, p.day_damage_permille); // per-mille
    const int64_t line = std::max(1, p.rout_ratio_permille);
    if (dealt > 0)
    {
        // ratio x 1000 / line, per-mille; a taker who deals nothing is out-hit at the cap.
        const int64_t over = taken > 0 ? dealt * 1000 / taken * 1000 / line
                                       : std::numeric_limits<int64_t>::max() / 4;
        if (over > 1000)
        {
            const int64_t cap = std::max<int64_t>(1000, p.rout_cap_permille);
            const int64_t o = std::min<int64_t>(over, 100000); // keeps the cube in range
            const int64_t cube = std::min<int64_t>(o * o / 1000 * o / 1000, cap);
            scale = scale * cube / 1000;
        }
    }
    return landed * scale / 1000;
}

/// What actually lands of @p hits against @p absorb.
int64_t landed_hits(int64_t hits, int64_t absorb, const campaign_battle_params& p)
{
    const int64_t within = std::min(hits, absorb);
    const int64_t beyond = std::max<int64_t>(0, hits - absorb);
    return within * clamp_permille(p.absorbed_land_permille) / 1000 + beyond;
}

/// BL-1453: a target's weight in the split of a side's landed hits — its men x the
/// share of it the enemy sees, so every hit on a unit is scaled by its own visible
/// share (MILITARY.md § Recon). With every unit fully seen this is men x 1000, and
/// the split is the men-proportional one exactly.
/// BL-1749: hold a combatant's sub-units in step with its men and readiness (a caller
/// that models none is untouched).
void sync_subs(land_combatant& c)
{
    if (c.subunit_count > 0 || !c.subs.empty())
        reconcile_sub_units(c.subs, c.men, c.readiness, std::max(1, c.subunit_count), false);
}

int64_t seen_men(const land_combatant& c)
{
    return ref_milli(c) * clamp_permille(c.visible) / 1000; // BL-1748: reference men seen
}

/// Kill exactly @p to_remove men across @p targets (indices into @p side),
/// proportional to men seen (`seen_men`), floor shares first and the remainder one
/// man at a time in vector order — ascending unit id by the combatant contract.
/// Integer throughout, so the split cannot depend on a rounding mode. @return removed.
int64_t remove_men(std::vector<land_combatant>& side, const std::vector<std::size_t>& targets,
                   int64_t to_remove, bool by_seen = true)
{
    // BL-1453 (cold review): a WITHDRAWAL's price is split by plain men, never by what
    // the enemy sees — a side that leaves unseen still pays.
    if (!by_seen)
    {
        std::vector<land_combatant> plain = side;
        for (land_combatant& c : plain) c.visible = 1000;
        const int64_t removed = remove_men(plain, targets, to_remove, true);
        for (std::size_t k = 0; k < side.size(); ++k) side[k].men = plain[k].men;
        return removed;
    }
    // BL-1748: @p to_remove is REFERENCE men; each target's share lands as its own
    // ELEMENTS. With no establishment recorded an element is a reference man and this
    // is the men split it always was: floor shares, then one at a time in order.
    int64_t total = 0, weight = 0;
    for (const std::size_t k : targets)
    {
        total  += ref_milli(side[k]);
        weight += seen_men(side[k]);
    }
    if (to_remove <= 0 || total <= 0 || weight <= 0)
        return 0;
    int64_t left = std::min(to_remove * 1000, total); // reference milli-men to place

    std::vector<int64_t> hit(targets.size(), 0);
    for (std::size_t t = 0; t < targets.size(); ++t)
    {
        const land_combatant& c = side[targets[t]];
        const int64_t share = left * seen_men(c) / weight;           // reference milli-men
        hit[t] = std::min<int64_t>(share / element_ref_milli(c), c.men); // whole elements
    }
    for (std::size_t t = 0; t < targets.size(); ++t)
        left -= hit[t] * element_ref_milli(side[targets[t]]);
    // The remainder, one element at a time in vector order (ascending unit id), while
    // what is left still pays for that element. Bounded: each pass places one or stops.
    while (left > 0)
    {
        bool progressed = false;
        for (std::size_t t = 0; t < targets.size() && left > 0; ++t)
        {
            const land_combatant& c = side[targets[t]];
            const int64_t cost = element_ref_milli(c);
            if (hit[t] < c.men && seen_men(c) > 0 && left >= cost)
            {
                ++hit[t];
                left -= cost;
                progressed = true;
            }
        }
        if (!progressed)
            break;
    }
    int64_t removed = 0;
    for (std::size_t t = 0; t < targets.size(); ++t)
    {
        land_combatant& c = side[targets[t]];
        const int take = static_cast<int>(std::min<int64_t>(hit[t], c.men));
        c.men   -= take;
        removed += take;
    }
    return removed;
}

/// BL-1453 (MILITARY.md § Recon): THE VISIBLE-SHARE TERM. @p landed milli-hits on
/// @p side, scaled by the share of it the enemy sees — the men-weighted mean of its
/// units' `visible` over the units the hits fall on (`apply_landed`'s targets: the
/// fighting units, or every unit standing when none is). Each unit then takes its
/// share in proportion to its men seen, so every hit on a unit is scaled by its
/// own visible share. 1000 everywhere returns @p landed unchanged.
int64_t visible_landed(const std::vector<land_combatant>& side, int64_t landed)
{
    if (landed <= 0)
        return landed;
    bool any_fighting = false;
    for (const land_combatant& c : side)
        any_fighting = any_fighting || land_combatant_fighting(c);
    int64_t men = 0, seen = 0;
    for (const land_combatant& c : side)
        if (any_fighting ? land_combatant_fighting(c) : c.men > 0)
        {
            men  += ref_milli(c); // BL-1748: milli, so the old men x 1000
            seen += seen_men(c);
        }
    return men > 0 ? landed * seen / men : landed;
}

/// Land @p landed milli-hits on @p side. The HP share kills men across the
/// side's fighting units (or, if none is fighting, across every unit still
/// standing — the overrun); the rest spends each fighting unit's readiness by
/// its share of the hits (men seen). @p hp_scale_permille scales the men share
/// (an entrenched day's, `entrench_casualty_permille`).
///
/// THE CARRY (BL-1453, cold review): each unit's sub-unit remainder of readiness
/// and of men is carried in its `ready_carry` / `hp_carry` and added to the next
/// day's, so a side that lands any hits always wears the other down; nothing is
/// floored away and nothing is floored up.
void apply_landed(std::vector<land_combatant>& side, int64_t landed, int64_t hp_scale_permille,
                  const campaign_battle_params& p)
{
    if (landed <= 0)
        return;

    std::vector<std::size_t> fighting, standing;
    for (std::size_t k = 0; k < side.size(); ++k)
    {
        if (land_combatant_fighting(side[k])) fighting.push_back(k);
        if (side[k].men > 0)                  standing.push_back(k);
    }
    const bool overrun = fighting.empty();
    const std::vector<std::size_t>& targets = overrun ? standing : fighting;
    if (targets.empty())
        return;

    // The overrun: the hits land in full, as men, across every unit standing.
    if (overrun)
    {
        remove_men(side, targets, landed / std::max(1, p.hp_cost));
        for (const std::size_t k : targets)
            sync_subs(side[k]); // BL-1749: on its fallen-back sub-units, in index order
        return;
    }

    int64_t seen = 0;
    for (const std::size_t k : targets)
        seen += seen_men(side[k]);
    if (seen <= 0)
        return;
    const int64_t share      = clamp_permille(p.hp_share_permille);
    const int64_t ready_hits = landed * (1000 - share) / 1000;
    const int64_t hp_hits    = landed * share / 1000 * std::clamp<int64_t>(hp_scale_permille, 0, 1000) / 1000;
    const int64_t hp_cost    = std::max(1, p.hp_cost);

    // Readiness first, read against the men standing BEFORE this round's deaths,
    // so the two halves of the same hits are measured against the same force.
    for (const std::size_t k : targets)
    {
        land_combatant& c = side[k];
        const int64_t own  = ready_hits * seen_men(c) / seen;
        const int64_t cost = ref_milli(c) * std::max(1, p.readiness_cost) / 1000; // BL-1748
        const int64_t num  = own * 1000 + std::max<int64_t>(0, c.ready_carry);
        const int64_t loss = num / cost;
        c.ready_carry = num % cost;
        c.readiness   = static_cast<int>(std::max<int64_t>(0, c.readiness - loss));
        if (c.readiness == 0)
            c.ready_carry = 0; // spent: nothing left to carry against
        sync_subs(c); // BL-1749: the readiness lands front first, before the deaths do
    }
    for (const std::size_t k : targets)
    {
        land_combatant& c = side[k];
        const int64_t own  = hp_hits * seen_men(c) / seen + std::max<int64_t>(0, c.hp_carry);
        // BL-1748: read in reference men, landed as ELEMENTS (a tank unit's five
        // reference men are five tanks; a rifle unit's are a hundred men).
        int64_t spent = 0;
        const int64_t dead = std::min<int64_t>(elements_dead(c, own, hp_cost, spent), c.men);
        c.hp_carry = dead < c.men ? std::max<int64_t>(0, own - spent) : 0;
        c.men     -= static_cast<int>(dead);
        sync_subs(c); // BL-1749: the deaths land front first
    }
}

/// BL-1752 (MILITARY.md § Battles, "Sub-units", "The draw"): one value off the battle's
/// seed, the round, the firing side, the shooter and a redraw counter. Reads nothing else.
uint64_t shot_draw(uint64_t seed, int round, int side, entity_id unit, std::size_t sub, int redraw)
{
    uint64_t h = splitmix64(seed ^ 0x6A09E667F3BCC909ull);
    h = splitmix64(h ^ static_cast<uint64_t>(static_cast<uint32_t>(round)));
    h = splitmix64(h ^ (static_cast<uint64_t>(side) << 32));
    h = splitmix64(h ^ static_cast<uint64_t>(unit));
    h = splitmix64(h ^ static_cast<uint64_t>(sub));
    h = splitmix64(h ^ static_cast<uint64_t>(static_cast<uint32_t>(redraw)));
    return h;
}

/// One shot: a sub-unit of the firing side, and its share of the day's damage on the
/// enemy - readiness and deaths, each split exactly from the side's total.
struct land_shot
{
    entity_id   unit = null_entity;
    std::size_t sub  = 0;
    int64_t     raw  = 0; ///< what it fired, milli-hits
    int64_t     ready = 0; ///< milli-hits of readiness damage it carries
    int64_t     hp    = 0; ///< milli-hits of HP damage it carries
};

/// The firing side's shots, in ascending unit id then index order: every sub-unit in
/// the line, each firing its elements' share of its unit's hits.
std::vector<land_shot> side_shots(const std::vector<land_combatant>& side, int64_t target_hardness,
                                  int64_t target_cover)
{
    std::vector<land_shot> out;
    for (const land_combatant& c : side)
    {
        if (line_elements(c) <= 0 || c.men <= 0)
            continue;
        const int64_t h = unit_hits(c, target_hardness, target_cover);
        if (c.subs.empty())
        {
            out.push_back({ c.unit, 0, h, 0, 0 });
            continue;
        }
        for (std::size_t i = 0; i < c.subs.size(); ++i)
            if (sub_in_line(c.subs[i]))
                out.push_back({ c.unit, i, h * c.subs[i].elements / c.men, 0, 0 });
    }
    return out;
}

/// Split @p total over @p shots by what each fired: floor shares, then the remainder one
/// milli-hit at a time in shot order, so the shots carry exactly @p total.
void share_total(std::vector<land_shot>& shots, int64_t total, int64_t land_shot::*field)
{
    int64_t raw = 0;
    for (const land_shot& s : shots) raw += s.raw;
    if (total <= 0 || raw <= 0)
        return;
    int64_t left = total;
    for (land_shot& s : shots)
    {
        s.*field = total / raw * s.raw + (total % raw) * s.raw / raw;
        left    -= s.*field;
    }
    for (std::size_t i = 0; left > 0; i = (i + 1) % shots.size())
        if (shots[i].raw > 0) { ++(shots[i].*field); --left; }
}

/// Land @p shots on @p target. Each shot draws one sub-unit in the target's line, over
/// the whole side in ascending unit id then index order, each weighted by its reference
/// men seen - its elements x the element's reference men x its unit's visible share -
/// so a sub-unit is hit in proportion to the men in it the enemy sees (the old split by
/// `seen_men`, kept at the sub-unit grain; a unit half-seen is drawn half as often); it spends that
/// sub-unit's readiness, and redraws what is left once the sub-unit falls back. Its
/// deaths land on the sub-unit its readiness last reached, and redraw what that one
/// cannot hold.
void land_shots(std::vector<land_combatant>& target, const std::vector<land_shot>& shots,
                uint64_t seed, int round, int side_tag, const campaign_battle_params& p)
{
    const int64_t hp_cost = std::max(1, p.hp_cost);
    const int64_t r_cost  = std::max(1, p.readiness_cost);
    using slot = std::pair<std::size_t, std::size_t>;

    // The line, live: (combatant, sub) for every sub-unit holding it that is seen at all.
    const auto line = [&]() {
        std::vector<slot> l;
        for (std::size_t k = 0; k < target.size(); ++k)
            if (land_combatant_fighting(target[k]) && clamp_permille(target[k].visible) > 0)
                for (std::size_t i = 0; i < target[k].subs.size(); ++i)
                    if (sub_in_line(target[k].subs[i]))
                        l.emplace_back(k, i);
        return l;
    };
    // (cold review) THE OVERRUN of a breaking day: once the line is empty, what deaths are
    // left land on the sub-units still standing, rather than being dropped.
    const auto standing = [&]() {
        std::vector<slot> l;
        for (std::size_t k = 0; k < target.size(); ++k)
            for (std::size_t i = 0; i < target[k].subs.size(); ++i)
                if (target[k].subs[i].elements > 0)
                    l.emplace_back(k, i);
        return l;
    };
    const auto weight_of = [&](const slot& s) {
        const land_combatant& c = target[s.first];
        const int64_t seen = std::max<int64_t>(1, clamp_permille(c.visible));
        return int64_t{c.subs[s.second].elements} * element_ref_milli(c) * seen;
    };
    const auto lose_elements = [](sub_unit_state& s, int64_t d) {
        const int64_t e = s.elements;
        d = std::min(d, e);
        s.pool     = e - d > 0 ? static_cast<int32_t>(int64_t{s.pool} * (e - d) / e) : 0;
        s.elements = static_cast<uint16_t>(e - d);
    };

    for (const land_shot& shot : shots)
    {
        if (shot.ready <= 0 && shot.hp <= 0)
            continue;
        int redraw = 0;
        const auto pick = [&](const std::vector<slot>& l) {
            int64_t weight = 0;
            for (const slot& s : l) weight += weight_of(s);
            int64_t r = static_cast<int64_t>(shot_draw(seed, round, side_tag, shot.unit, shot.sub, redraw++)
                                             % static_cast<uint64_t>(std::max<int64_t>(1, weight)));
            for (const slot& s : l)
            {
                r -= weight_of(s);
                if (r < 0) return s;
            }
            return l.back();
        };
        std::vector<slot> l = line();
        if (l.empty())
            continue;
        slot at = pick(l);

        // READINESS: milli-hits x 10^6, so a remainder carries from one target to the next
        // whatever its unit's element; spent per element at `readiness_cost` per reference man.
        int64_t num = shot.ready * 1000 * 1000 + std::max<int64_t>(0, target[at.first].ready_carry);
        target[at.first].ready_carry = 0;
        for (int guard = 0; num > 0 && guard <= k_max_sub_units * 64; ++guard)
        {
            land_combatant& c = target[at.first];
            sub_unit_state& s = c.subs[at.second];
            const int64_t den  = element_ref_milli(c) * r_cost;
            const int64_t loss = num / den;
            if (loss < s.pool)
            {
                s.pool -= static_cast<int32_t>(loss);
                c.ready_carry += num - loss * den; // the start unit's was taken into num
                break;
            }
            num   -= int64_t{s.pool} * den;
            s.pool = 0; // falls back
            l = line();
            if (l.empty())
                break;
            at = pick(l);
        }

        // DEATHS: on the sub-unit the readiness last reached; what it cannot hold redraws.
        int64_t own = shot.hp + std::max<int64_t>(0, target[at.first].hp_carry);
        target[at.first].hp_carry = 0;
        for (int guard = 0; own > 0 && guard <= k_max_sub_units * 64; ++guard)
        {
            land_combatant& c = target[at.first];
            sub_unit_state& s = c.subs[at.second];
            int64_t spent = 0;
            const int64_t dead = elements_dead(c, own, hp_cost, spent);
            if (dead < s.elements)
            {
                lose_elements(s, dead);
                c.hp_carry += std::max<int64_t>(0, own - spent); // the start unit's was taken into own
                break;
            }
            // The milli-hits the whole sub-unit costs: its elements at the element price.
            const int64_t den = c.establishment > 0 ? hp_cost * k_land_reference_men : hp_cost;
            const int64_t per = c.establishment > 0 ? c.establishment : 1;
            own -= (int64_t{s.elements} * den + per - 1) / per;
            lose_elements(s, s.elements); // destroyed
            std::vector<slot> any = line();
            if (any.empty())
                any = standing(); // the line broke: the overrun takes the rest
            if (any.empty())
                break;
            at = pick(any);
        }
    }

    // The units' figures are their sub-units' own: elements summed, readiness read.
    for (land_combatant& c : target)
    {
        if (c.subs.empty())
            continue;
        int64_t e = 0;
        for (const sub_unit_state& s : c.subs) e += s.elements;
        c.men       = static_cast<int>(std::min<int64_t>(e, c.men));
        c.readiness = sub_units_readiness(c.subs);
        if (c.readiness == 0) c.ready_carry = 0;
        if (c.men == 0)       c.hp_carry    = 0;
    }
}

/// True iff any sub-unit of @p side holds the line.
bool side_has_line(const std::vector<land_combatant>& side)
{
    for (const land_combatant& c : side)
        if (land_combatant_fighting(c))
            for (const sub_unit_state& s : c.subs)
                if (sub_in_line(s)) return true;
    return false;
}

} // namespace

void reconcile_sub_units(std::vector<sub_unit_state>& subs, int count, int readiness, int n, bool level)
{
    count     = std::max(0, count);
    readiness = std::clamp(readiness, 0, 1000);
    if (subs.empty())
    {
        const int k = std::clamp(n, 1, k_max_sub_units);
        subs.assign(static_cast<std::size_t>(k), sub_unit_state{});
        for (int i = 0; i < k; ++i)
            subs[static_cast<std::size_t>(i)].elements =
                static_cast<uint16_t>(std::min(65535, count / k + (i < count % k ? 1 : 0)));
        level = true;
    }
    const std::size_t m = subs.size();
    for (sub_unit_state& s : subs) // the pool never exceeds full readiness on what stands
        s.pool = std::clamp<int32_t>(s.pool, 0, 1000 * static_cast<int32_t>(s.elements));

    // ELEMENTS: lost front first, gained by the emptiest.
    int64_t have = 0;
    for (const sub_unit_state& s : subs) have += s.elements;
    int64_t lose = have - count;
    const bool elements_moved = have != count;
    while (lose > 0)
    {
        std::size_t k = m;
        for (std::size_t i = 0; i < m && k == m; ++i)
            if (subs[i].elements > 0 && subs[i].pool > 0) k = i; // the front
        for (std::size_t i = 0; i < m && k == m; ++i)
            if (subs[i].elements > 0) k = i;                     // none in the line
        if (k == m) break;
        // Each element lost takes the UNIT's readiness with it, so the unit's readiness
        // is what it was (what the sub-unit cannot pay is spent front first, below).
        // A sub-unit in the line takes deaths only until its readiness is gone (the death
        // that empties it included); the rest fall on the next in the line.
        const int64_t e = subs[k].elements;
        int64_t d = std::min(lose, e);
        if (subs[k].pool > 0 && readiness > 0)
            d = std::min<int64_t>(d, (int64_t{subs[k].pool} + readiness - 1) / readiness);
        subs[k].pool    -= static_cast<int32_t>(std::min<int64_t>(subs[k].pool, int64_t{readiness} * d));
        subs[k].elements = static_cast<uint16_t>(e - d);
        subs[k].pool     = std::min<int32_t>(subs[k].pool, 1000 * static_cast<int32_t>(subs[k].elements));
        lose -= d;
    }
    for (int64_t gain = count - have; gain > 0; --gain)
    {
        std::size_t k = 0;
        for (std::size_t i = 1; i < m; ++i)
            if (subs[i].elements < subs[k].elements) k = i;
        if (subs[k].elements == 65535) break;
        ++subs[k].elements;
    }

    // READINESS: the pools sum to readiness x elements standing.
    if (level)
    {
        for (sub_unit_state& s : subs)
            s.pool = readiness * static_cast<int32_t>(s.elements);
        return;
    }
    // BL-1752: the battle spends sub-units where its shots land, and writes the unit's
    // readiness as their reading (`sub_units_readiness`). That reading is not spread
    // back over them: only a readiness moved by something else (a recovery, a shelling)
    // is reconciled below.
    int64_t target = 0, pool = 0;
    for (const sub_unit_state& s : subs)
    {
        target += int64_t{readiness} * s.elements;
        pool   += s.pool;
    }
    // (cold review) Where elements moved, the excess over the target is still spent; but
    // a reading held up by the floor of 1 never rallies readiness out of nothing.
    if (sub_units_readiness(subs) == readiness && (!elements_moved || pool <= target))
        return;
    if (pool > target) // spent front first
    {
        int64_t spend = pool - target;
        for (std::size_t i = 0; i < m && spend > 0; ++i)
        {
            const int64_t take = std::min<int64_t>(spend, subs[i].pool);
            subs[i].pool -= static_cast<int32_t>(take);
            spend        -= take;
        }
    }
    else if (pool < target) // rallies: the rearmost fallen-back first, then from the back
    {
        int64_t give = target - pool;
        for (std::size_t i = m; i-- > 0;)
            if (subs[i].elements > 0 && subs[i].pool == 0)
            {
                const int64_t add = std::min<int64_t>(give, int64_t{1000} * subs[i].elements);
                subs[i].pool += static_cast<int32_t>(add);
                give         -= add;
                break;
            }
        for (std::size_t i = m; i-- > 0 && give > 0;)
        {
            const int64_t add = std::min<int64_t>(give, int64_t{1000} * subs[i].elements - subs[i].pool);
            subs[i].pool += static_cast<int32_t>(add);
            give         -= add;
        }
    }
}

int sub_units_readiness(const std::vector<sub_unit_state>& subs)
{
    int64_t elements = 0, pool = 0;
    for (const sub_unit_state& s : subs)
    {
        elements += s.elements;
        pool     += std::max<int32_t>(0, s.pool);
    }
    if (elements <= 0 || pool <= 0)
        return 0;
    // At least 1 while any sub-unit holds the line: a unit is spent only when its line
    // is empty, never by a rounding.
    return static_cast<int>(std::clamp<int64_t>(pool / elements, 1, 1000));
}

int visible_share_permille(int64_t recon_milli, int target_stealth)
{
    if (target_stealth <= 0)
        return 1000;
    return static_cast<int>(std::clamp<int64_t>(std::max<int64_t>(0, recon_milli) / target_stealth, 0, 1000));
}

int side_readiness(const std::vector<land_combatant>& side)
{
    int64_t men = 0, ready = 0;
    for (const land_combatant& c : side)
        if (c.men > 0)
        {
            men   += ref_milli(c); // BL-1748: weighted by reference men
            ready += ref_milli(c) * clamp_permille(c.readiness);
        }
    return men > 0 ? static_cast<int>(ready / men) : 0;
}

void fortify_combatant(land_combatant& c, int condition_permille, const campaign_battle_params& p)
{
    const int64_t cond = clamp_permille(condition_permille);
    if (cond <= 0)
        return;
    const int64_t def = std::max(0, c.stats.defence);
    const int64_t add = def * std::max(0, p.bunker_defence_permille) / 1000 * cond / 1000;
    c.stats.defence = static_cast<int>(std::min<int64_t>(def + add, INT32_MAX));
    // THE CONCRETE SCREENS SOFT FIRE (see `land_combatant::cover`): the share of the
    // unit's soft part it covers, so hardness + cover stays inside 0..1000.
    const int64_t h = clamp_permille(c.stats.hardness);
    const int64_t cover = (1000 - h) * clamp_permille(p.bunker_hardness_permille) / 1000 * cond / 1000;
    c.cover = static_cast<int>(std::min<int64_t>(1000 - h, std::max(0, c.cover) + cover));
}

int bunker_shelling_day(const std::vector<int>& artillery_attack_permille, const campaign_battle_params& p)
{
    int64_t loss = 0;
    for (const int a : artillery_attack_permille)
        loss += int64_t{std::max(0, p.bunker_shelling_permille)} * clamp_permille(a) / 1000;
    return static_cast<int>(std::min<int64_t>(loss, 1000));
}

bool battle_entrenched(int64_t a, int64_t b, const campaign_battle_params& params)
{
    if (a <= 0 || b <= 0)
        return false;
    const int64_t hi = std::max(a, b), lo = std::min(a, b);
    return hi * 1000 / lo <= std::max(1000, params.entrench_ratio_permille);
}

uint64_t campaign_battle_seed(const campaign_battle_identity& id)
{
    // Fold each field through its own mix so no two of them can cancel. The
    // attacker/defender pair is packed in role order, not sorted: swapping the
    // roles is a different battle and must be a different stream.
    uint64_t h = splitmix64(static_cast<uint64_t>(id.world_seed) * 0x9E3779B97F4A7C15ull);
    h = splitmix64(h ^ ((static_cast<uint64_t>(id.attacker) << 32) | static_cast<uint64_t>(id.defender)));
    // The DEFENDED TILE (2026-10-27), in the slot the province held — same mix,
    // same position, so the fold's shape is unchanged and only what it means moved.
    h = splitmix64(h ^ (static_cast<uint64_t>(id.tile) * 0xD1342543DE82EF95ull));
    h = splitmix64(h ^ id.tick);
    return h;
}

campaign_battle_state begin_campaign_battle(const campaign_battle_identity&    id,
                                            const std::vector<land_combatant>& attacker,
                                            const std::vector<land_combatant>& defender,
                                            terrain_substrate                  terrain_sub,
                                            terrain_cover                      terrain_cov,
                                            std::uint8_t                       terrain_density,
                                            terrain_landform                   terrain_lf)
{
    auto mean_supply = [](const std::vector<land_combatant>& side) {
        int64_t sum = 0;
        for (const land_combatant& c : side) sum += clamp_permille(c.supply);
        return side.empty() ? 1000 : static_cast<int>(sum / static_cast<int64_t>(side.size()));
    };

    campaign_battle_state st;
    st.terrain_sub     = terrain_sub;
    st.terrain_cov     = terrain_cov;
    st.terrain_density = terrain_density;
    st.terrain_lf      = terrain_lf;
    st.battle_season   = season::summer; // read by nothing since BL-1421; kept for the stream shape
    st.attacker_supply = mean_supply(attacker);
    st.defender_supply = mean_supply(defender);
    st.attacker_strength_permille = side_readiness(attacker);
    st.defender_strength_permille = side_readiness(defender);
    st.stream_seed     = campaign_battle_seed(id);
    st.rng_state       = st.stream_seed;
    st.end             = campaign_battle_end::in_progress;
    return st;
}

namespace {
/// The round's raw hits, both sides, from the state before it (the ground included).
/// THE GROUND DIVIDES THE ATTACKER'S HITS: x 1000 / (1000 + terrain_defence x scale /
/// 1000), so at the default scale a mountain halves them. On the hits rather than the
/// absorb, so the ground counts in every fight — a raise to the absorb would matter only
/// where hits already exceed it.
void round_raw_hits(const campaign_battle_state& st, const std::vector<land_combatant>& attacker,
                    const std::vector<land_combatant>& defender, const campaign_battle_params& params,
                    int64_t& atk_hits, int64_t& def_hits)
{
    const int64_t terrain_d = terrain_defence(st.terrain_sub, st.terrain_cov,
                                              st.terrain_density, st.terrain_lf);
    const int64_t ground = 1000 + std::max<int64_t>(0, terrain_d) * params.terrain_attack_scale / 1000;
    atk_hits = side_hits(attacker, side_hardness(defender), side_cover(defender)) * 1000 / ground;
    def_hits = side_hits(defender, side_hardness(attacker));
}
} // namespace

bool campaign_round_entrenched(const campaign_battle_state&       st,
                               const std::vector<land_combatant>& attacker,
                               const std::vector<land_combatant>& defender,
                               const campaign_battle_params&      params)
{
    int64_t a = 0, d = 0;
    round_raw_hits(st, attacker, defender, params, a, d);
    return battle_entrenched(a, d, params);
}

bool step_campaign_battle(campaign_battle_state&        st,
                          std::vector<land_combatant>&  attacker,
                          std::vector<land_combatant>&  defender,
                          const campaign_battle_params& params,
                          bool                          defender_flanked)
{
    if (st.end != campaign_battle_end::in_progress)
        return false;

    // BL-1752: every unit fights as sub-units; one that records none is held as one.
    for (auto* side : {&attacker, &defender})
        for (land_combatant& c : *side)
            if (c.subs.empty() && c.men > 0)
                reconcile_sub_units(c.subs, c.men, c.readiness, 1, false);

    // THE ONLY DRAW (Ben, 2026-11-27, overturning 2026-10-29's none): each shot's target.

    // BOTH SIDES' HITS FROM THE STATE BEFORE THE ROUND, applied together: neither
    // side's losses this round weaken what it deals this round (`round_raw_hits`).
    int64_t atk_hits = 0, def_hits = 0;
    round_raw_hits(st, attacker, defender, params, atk_hits, def_hits);
    // The rout and entrenchment terms read the raw hits (the ground included).
    const int64_t atk_raw = atk_hits;
    const int64_t def_raw = def_hits;
    // LIKE FORCES ENTRENCH (Ben, 2026-10-29): near parity the day's damage drops
    // further, and each side recovers from its supplies after it (below).
    const bool dug_in = battle_entrenched(atk_raw, def_raw, params);
    const int64_t casualties = dug_in ? std::clamp(params.entrench_casualty_permille, 0, 1000) : 1000;
    // The day's landed damage per side, as before: the visible share of the side hit included.
    const int64_t on_def = day_scaled(visible_landed(defender, landed_hits(atk_hits, side_absorb(defender, true), params)),
                                      atk_raw, def_raw, params);
    const int64_t on_atk = day_scaled(visible_landed(attacker, landed_hits(def_hits, side_absorb(attacker, false), params)),
                                      def_raw, atk_raw, params);

    const bool atk_could_fight = fighting_men(attacker) > 0;
    const bool def_could_fight = fighting_men(defender) > 0;

    // Both sides' shots from the state BEFORE the round, so neither side's losses this
    // round weaken what it fires this round. A side with no line is overrun instead.
    // Each side's damage is split exactly as `apply_landed` splits it, readiness and
    // deaths, then shared over the shots by what each fired.
    const int64_t flank = defender_flanked ? std::max(1000, params.flank_readiness_permille) : 1000;
    const int64_t share = clamp_permille(params.hp_share_permille);
    const auto shots_on = [&](const std::vector<land_combatant>& firing, int64_t landed, int64_t hardness,
                              int64_t cover, int64_t ready_scale) {
        std::vector<land_shot> s = side_shots(firing, hardness, cover);
        const int64_t seen = landed;
        share_total(s, seen * (1000 - share) / 1000 * ready_scale / 1000, &land_shot::ready);
        share_total(s, seen * share / 1000 * casualties / 1000, &land_shot::hp);
        return s;
    };
    const std::vector<land_shot> atk_shots =
        shots_on(attacker, on_def, side_hardness(defender), side_cover(defender), flank);
    const std::vector<land_shot> def_shots =
        shots_on(defender, on_atk, side_hardness(attacker), 0, 1000);
    const int round = st.rounds_fought + 1;
    if (side_has_line(defender))
        land_shots(defender, atk_shots, st.stream_seed, round, 0, params);
    else
        apply_landed(defender, on_def, casualties, params);
    if (side_has_line(attacker))
        land_shots(attacker, def_shots, st.stream_seed, round, 1, params);
    else
        apply_landed(attacker, on_atk, casualties, params);

    // ENTRENCHED RECOVERY: every unit still fighting after the day's damage regains
    // its supplies' share of readiness, never above its morale. Per round, a day's
    // worth spread over `rounds_per_day`. A spent unit (readiness 0) is out of the
    // fight and recovers nothing here.
    if (dug_in)
    {
        const int rpd = std::max(1, params.rounds_per_day);
        for (auto* side : {&attacker, &defender})
            for (land_combatant& c : *side)
                if (land_combatant_fighting(c) && c.readiness < c.morale)
                {
                    c.readiness = std::min(clamp_permille(c.morale),
                                           c.readiness + std::max(0, c.entrench_recovery) / rpd);
                    sync_subs(c); // BL-1749: the recovery rallies the rearmost fallen-back first
                }
    }

    st.attacker_strength_permille = side_readiness(attacker);
    st.defender_strength_permille = side_readiness(defender);
    ++st.rounds_fought;

    campaign_battle_round rec;
    rec.round                      = st.rounds_fought;
    rec.attacker_power             = static_cast<int>(std::min<int64_t>(on_def, INT32_MAX));
    rec.defender_power             = static_cast<int>(std::min<int64_t>(on_atk, INT32_MAX));
    rec.round_winner               = on_def > on_atk ? battle_result::attacker_victory
                                                     : battle_result::defender_victory;
    rec.attacker_strength_permille = st.attacker_strength_permille;
    rec.defender_strength_permille = st.defender_strength_permille;
    st.rounds.push_back(rec);

    // A side breaks when no unit of it is left fighting — checked AFTER the
    // round, so a side that breaks still took (and dealt) the round's damage. A
    // side that could not fight at the start of the round is broken by it. Both
    // at once is decided in the defender's favour, as every tie on both paths.
    const bool atk_broken = !atk_could_fight || fighting_men(attacker) == 0;
    const bool def_broken = !def_could_fight || fighting_men(defender) == 0;

    // NO ROUND CAP (Ben, 2026-10-29): nothing else ends a fight here. A side breaks
    // or withdraws (withdraw_campaign_battle); `stalemate` is produced by nothing.
    if (atk_broken)                     st.end = campaign_battle_end::attacker_broken;
    else if (def_broken)                st.end = campaign_battle_end::defender_broken;

    return st.end == campaign_battle_end::in_progress;
}

int withdrawal_cost_permille(const campaign_battle_state& st, withdrawing_side side,
                             const campaign_battle_params& params)
{
    if (side == withdrawing_side::none)
        return 0;
    const bool attacker_leaving = (side == withdrawing_side::attacker);
    const int own   = attacker_leaving ? st.attacker_strength_permille : st.defender_strength_permille;
    const int enemy = attacker_leaving ? st.defender_strength_permille : st.attacker_strength_permille;

    // The three terms of the cost, per the header's contract. Both the
    // per-round and the pursuit term grow as the fight runs on, and the rounds
    // already fought have separately cost their own attrition — so a late
    // break-off is dear twice over. Nothing here is clamped to produce that
    // ordering; it falls out of the shape.
    const int behind = std::max(0, enemy - own);
    // The per-round term holds at its cap (BL-1453 fix round): a battle has no
    // round cap now, and an uncapped term would reach the whole force.
    const int64_t per_round = std::min<int64_t>(
        int64_t{st.rounds_fought} * params.withdraw_per_round_permille,
        std::max(0, params.withdraw_per_round_cap_permille));
    return clamp_permille(static_cast<int>(params.withdraw_base_permille + per_round +
                                           behind * params.withdraw_pursuit_scale / 1000));
}

int withdraw_campaign_battle(campaign_battle_state&        st,
                             withdrawing_side              side,
                             std::vector<land_combatant>&  leaving,
                             const campaign_battle_params& params)
{
    if (st.end != campaign_battle_end::in_progress || side == withdrawing_side::none)
        return 0;

    const int parting = withdrawal_cost_permille(st, side, params);

    // The parting cost lands IN MEN (BL-1421), on every unit still standing.
    std::vector<std::size_t> standing;
    int64_t men = 0;
    for (std::size_t k = 0; k < leaving.size(); ++k)
        if (leaving[k].men > 0)
        {
            standing.push_back(k);
            men += ref_milli(leaving[k]); // BL-1748: reference milli-men
        }
    const int removed = static_cast<int>(remove_men(leaving, standing, men * parting / 1000 / 1000, false));
    for (const std::size_t k : standing)
        sync_subs(leaving[k]); // BL-1749

    const bool attacker_leaving = (side == withdrawing_side::attacker);
    if (attacker_leaving) st.attacker_strength_permille = side_readiness(leaving);
    else                  st.defender_strength_permille = side_readiness(leaving);

    st.end = attacker_leaving ? campaign_battle_end::attacker_withdrew
                              : campaign_battle_end::defender_withdrew;
    return removed;
}

campaign_battle_outcome campaign_battle_result(const campaign_battle_state& st)
{
    campaign_battle_outcome out;
    out.end                        = st.end;
    out.rounds_fought              = st.rounds_fought;
    out.attacker_strength_permille = st.attacker_strength_permille;
    out.defender_strength_permille = st.defender_strength_permille;
    out.attacker_losses_permille   = 1000 - st.attacker_strength_permille;
    out.defender_losses_permille   = 1000 - st.defender_strength_permille;
    out.stream_seed                = st.stream_seed;
    out.rounds                     = st.rounds;

    // Who holds the ground. A withdrawal hands the field to whoever stayed,
    // even if they were losing on points — ground is held by being on it.
    switch (st.end)
    {
        case campaign_battle_end::attacker_broken:
        case campaign_battle_end::attacker_withdrew:
            out.result = battle_result::defender_victory;
            break;
        case campaign_battle_end::defender_broken:
        case campaign_battle_end::defender_withdrew:
            out.result = battle_result::attacker_victory;
            break;
        default:
            // Read mid-fight (or a pre-2026-10-29 stalemate): the side with more
            // readiness left holds, defender on an exact tie.
            out.result = st.attacker_strength_permille > st.defender_strength_permille
                             ? battle_result::attacker_victory
                             : battle_result::defender_victory;
            break;
    }

    const int hi = std::max(st.attacker_strength_permille, st.defender_strength_permille);
    const int lo = std::min(st.attacker_strength_permille, st.defender_strength_permille);
    out.decisiveness = hi > 0 ? clamp_permille((hi - lo) * 1000 / hi) : 1000;

    return out;
}

campaign_battle_outcome resolve_campaign_battle(const campaign_battle_identity& id,
                                                std::vector<land_combatant>     attacker,
                                                std::vector<land_combatant>     defender,
                                                terrain_substrate               terrain_sub,
                                                terrain_cover                   terrain_cov,
                                                std::uint8_t                    terrain_density,
                                                terrain_landform                terrain_lf,
                                                withdrawing_side                withdrawer,
                                                int                             withdraw_after_round,
                                                const campaign_battle_params&   params,
                                                std::vector<land_combatant>*    attacker_out,
                                                std::vector<land_combatant>*    defender_out,
                                                int                             round_budget)
{
    campaign_battle_state st = begin_campaign_battle(id, attacker, defender, terrain_sub,
                                                     terrain_cov, terrain_density, terrain_lf);

    const bool scripted = (withdrawer != withdrawing_side::none) && (withdraw_after_round > 0);

    while (st.end == campaign_battle_end::in_progress && st.rounds_fought < std::max(1, round_budget))
    {
        // The window is checked BEFORE each round, so "withdraw after round N"
        // means N rounds were actually fought — the same instant a watching
        // player would get the choice.
        if (scripted && st.rounds_fought >= withdraw_after_round)
        {
            withdraw_campaign_battle(st, withdrawer,
                                     withdrawer == withdrawing_side::attacker ? attacker : defender,
                                     params);
            break;
        }
        step_campaign_battle(st, attacker, defender, params);
    }

    if (attacker_out) *attacker_out = attacker;
    if (defender_out) *defender_out = defender;
    return campaign_battle_result(st);
}
