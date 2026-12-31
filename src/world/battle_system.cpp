#include "battle_system.hpp"
#include "war.hpp" // BL-1428: war_morale_ceiling (exhaustion moves morale)
#include "nation_tech.hpp" // BL-1966: land_tech_permille

#include "air_combat.hpp" // air_land_recon_milli: the air's recon over a battle (BL-1453)
#include "carried_supplies.hpp" // BL-1452: the round's supply term and the recovery step
#include "economy_system.hpp" // march_hop_cost: the march route is priced by the march (Ben, 2026-11-10)
#include "fronts.hpp" // BL-1502: occupy_on_entry, reanchor_fronts (the advance occupies)
#include "logistics.hpp" // road_edge_neighbour: the retreat step (BL-1421)
#include "placement_rules.hpp"
#include "province.hpp"
#include "recipe_registry.hpp"
#include "sentiment_emitters.hpp" // BL-1458: force_used
#include "stance.hpp"
#include "terrain_combat.hpp"
#include "unit_designs.hpp" // BL-1426: unit_land_class (artillery wears a bunker)
#include "unit_roster.hpp"
#include "world.hpp"

#include <algorithm>
#include <cmath> // std::lround: terrain stealth (BL-1453)
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// The ground (ruling 2; Ben, 2026-10-27)
// ---------------------------------------------------------------------------
// A battle is fought over ONE tile — the defended one — and reads that tile's
// terrain. The 2026-08-19 envelope picked the defender's best tile in a
// province; with the footprint now the tile, there is nothing to pick.
struct terrain_pick
{
    terrain_substrate sub     = terrain_substrate::sedimentary;
    terrain_cover     cov     = terrain_cover::grass;
    std::uint8_t      density = 150u;
    terrain_landform  lf      = terrain_landform::plains;
    entity_id         tile    = null_entity; ///< the defended tile (BL-1145: the card frames it)
    bool              found   = false;
};

terrain_pick tile_ground(const world& w, entity_id tile)
{
    terrain_pick g;
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return g;
    const tile_component& tc = tit->second;
    g.sub = tc.substrate; g.cov = tc.cover; g.density = tc.cover_density; g.lf = tc.landform;
    g.tile = tile;
    g.found = true;
    return g;
}


// ---------------------------------------------------------------------------
// Combatants (BL-1421)
// ---------------------------------------------------------------------------
// The resolver is world-free: it fights `land_combatant`s. This pass builds them
// from the units a battle snapshotted at open, steps, and writes men and
// readiness back. NO NEW DRAWS anywhere in this file — the battle's whole
// uncertainty budget stays inside step_campaign_battle's two.

/// A side's combatants, in the side's own (ascending unit id) order, every unit
/// with men standing.
///
/// With @p mil and @p ground given (BL-1455, terrain and the classes), each unit's
/// fight scale on the battle's ground - by its OWN class, either side, a road there
/// halving the debuff - is written into `land_combatant::terrain`, where the round
/// reads it beside morale and supply. Without them every unit fights at 1000.
/// @p attacking (BL-1966): the side opened the battle, so its attacking technology counts.
std::vector<land_combatant> build_combatants(const world& w, const std::vector<entity_id>& units,
                                             const military_capability_params* mil = nullptr,
                                             entity_id ground = null_entity,
                                             bool attacking = false)
{
    std::vector<land_combatant> out;
    out.reserve(units.size());
    const tile_component* ground_tc = nullptr;
    if (mil != nullptr && ground != null_entity)
        if (const auto git = w.tiles.find(ground); git != w.tiles.end())
            ground_tc = &git->second;
    for (const entity_id uid : units)
    {
        const auto it = w.units.find(uid);
        if (it == w.units.end() || it->second.count <= 0)
            continue;
        const unit_component& u = it->second;
        land_combatant c;
        c.unit      = uid;
        c.men       = u.count;
        c.establishment = unit_scale_establishment(u); // BL-1748: the class's scale, 0 = count is reference men
        c.readiness = std::clamp(u.readiness_permille, 0, 1000);
        c.morale    = std::clamp(u.morale_permille, 0, 1000);
        // BL-1452: the round reads the CARRIED stocks, not the supply factor (which
        // refills them): ammunition x equipment on every stat, hunger on the hits.
        c.supply    = carried_attack_permille(u);
        c.carried   = carried_combat_permille(u);
        c.stats     = unit_land_stats(u);
        c.tech      = land_tech_permille(w, u.owner, attacking); // BL-1966: the owner's technology
        c.ready_carry = std::max(0, u.battle_ready_carry); // BL-1453: the day-to-day remainders
        c.hp_carry    = std::max(0, u.battle_hp_carry);
        // BL-1749 (MILITARY.md § Battles, "Sub-units"): the class's sub-units, in step
        // with the unit as it stands now (a refit or a shelling since they were written).
        c.subunit_count = row_size(u.type).subunits;
        c.subs          = u.sub_units;
        reconcile_sub_units(c.subs, c.men, c.readiness, c.subunit_count, false);
        if (ground_tc != nullptr)
            c.terrain = terrain_fight_permille(terrain_class_effects_for_type(*mil, u.type, *ground_tc));
        // BL-1453 x BL-1455 (MILITARY.md § Terrain and the classes): the unit's stealth
        // on the tile IT stands, x its class's terrain stealth (infantry x1.5 in forest
        // and urban ground, x0.75 in the open). Integer, rounded to nearest.
        if (mil != nullptr)
            c.stats.stealth = static_cast<int>(
                std::lround(static_cast<double>(std::max(0, c.stats.stealth))
                            * static_cast<double>(unit_terrain_effects(w, *mil, u).stealth)));
        out.push_back(c);
    }
    return out;
}

/// Write a side's men and readiness back to its units. @return men removed.
/// CONSERVATION: the men the resolver removed are exactly the men the units
/// lose — the count is copied, never re-derived — so the pass cannot mint or
/// destroy men. `battle_engagement_harness` asserts it.
int write_back(world& w, const std::vector<land_combatant>& side, int64_t* personnel_lost = nullptr)
{
    // BL-1748: the losses are REFERENCE men (what sentiment and war exhaustion weigh), the
    // unit's count its class's elements. Summed in milli so a few riflemen still count.
    // BL-1750: @p personnel_lost, when given, gains the men the units lost as the player
    // counts them (`unit_personnel`) - what the battle viewer's figures say.
    int64_t removed_milli = 0;
    for (const land_combatant& c : side)
    {
        const auto it = w.units.find(c.unit);
        if (it == w.units.end())
            continue;
        const int64_t before = unit_reference_men_milli(it->second);
        const int64_t before_personnel = unit_personnel(it->second);
        it->second.count              = std::max(0, c.men);
        removed_milli += std::max<int64_t>(0, before - unit_reference_men_milli(it->second));
        if (personnel_lost != nullptr)
            *personnel_lost += std::max<int64_t>(0, before_personnel - unit_personnel(it->second));
        it->second.readiness_permille = std::clamp(c.readiness, 0, 1000);
        it->second.battle_ready_carry = static_cast<int32_t>(std::clamp<int64_t>(c.ready_carry, 0, 1 << 30));
        it->second.battle_hp_carry    = static_cast<int32_t>(std::clamp<int64_t>(c.hp_carry, 0, 1 << 30));
        if (c.subunit_count > 0) // BL-1749: the sub-units as the day left them
        {
            it->second.sub_units = c.subs;
            reconcile_sub_units(it->second.sub_units, it->second.count, it->second.readiness_permille,
                                c.subunit_count, false);
        }
    }
    return static_cast<int>(removed_milli / 1000);
}

/// True iff a side can START a fight: at least one unit with men and readiness.
/// A defender need only have men standing — spent defenders are overrun.
bool side_can_attack(const std::vector<land_combatant>& side)
{
    // Fighting AND able to hit: a side of `none`-class units (a ship ashore) has
    // nothing to attack with, and must not open a fight it can only lose.
    for (const land_combatant& c : side)
        if (land_combatant_fighting(c) && (c.stats.soft > 0 || c.stats.hard > 0))
            return true;
    return false;
}

bool side_has_men(const std::vector<land_combatant>& side)
{
    for (const land_combatant& c : side)
        if (c.men > 0)
            return true;
    return false;
}

void move_morale(world& w, const std::vector<entity_id>& units, int delta)
{
    for (const entity_id uid : units)
    {
        const auto it = w.units.find(uid);
        if (it != w.units.end())
            it->second.morale_permille = std::clamp(it->second.morale_permille + delta, 0, 1000);
    }
}

/// Where a retreating unit goes: ONE TILE AWAY FROM THE ENEMY (MILITARY.md § Land —
/// the unit's stats). Among the neighbours a march can step to — the four cardinal sides
/// a cost walk crosses (`hex_side_is_cardinal`), and a road diagonal where a road crosses
/// it (BL-1862) — land only and never
/// a tile ANOTHER NATION'S units stand on, whatever its stance (one nation per tile,
/// Ben 2026-10-27), preferring ground outside the battle's province, then the
/// unit's own nation's ground; ties to the lowest tile id.
/// `null_entity` if no neighbour qualifies — the unit stays where it is, out of the
/// fight.
/// With @p province_term false (`resolve_shared_tiles`: a step off a shared tile,
/// with no battle and so no province to leave) the province preference is dropped
/// and only the own-ground preference and the tie-break remain.
/// With @p mil given (BL-1455, terrain and the classes), a neighbour the unit's class
/// cannot enter - blocked unless roaded, with no road - is never the step.
entity_id retreat_tile(world& w, const unit_component& u, uint32_t province,
                       const std::set<entity_id>& foreign_tiles, bool province_term = true,
                       const military_capability_params* mil = nullptr,
                       const std::function<int(entity_id)>* tie = nullptr,
                       bool own_only = false)
{
    const auto here = w.tiles.find(u.position);
    if (here == w.tiles.end())
        return null_entity;
    const int row = here->second.grid_y;

    entity_id best      = null_entity;
    int       best_rank = -1;
    int       best_tie  = 0;
    for (int side = 0; side < 6; ++side)
    {
        if (!hex_side_is_cardinal(side, row) && road_tier_on_side(here->second, side) == 0)
            continue; // a cost walk's steps: the cardinal four, a diagonal only on a road (BL-1862)
        const entity_id n = road_edge_neighbour(w, u.position, side);
        if (n == null_entity || foreign_tiles.count(n) != 0)
            continue;
        const auto tit = w.tiles.find(n);
        if (tit == w.tiles.end() || !foot_step_open(here->second, tit->second, side))
            continue; // water, less a bridge from the side its road enters by (Ben, 2026-12-31)
        if (mil != nullptr && terrain_class_effects_for_type(*mil, u.type, tit->second).walled)
            continue; // a retreat never steps onto ground its class cannot enter
        if (own_only && w.tile_controller(n) != u.owner)
            continue; // Ben, 2026-11-27: a beaten unit falls back only onto its own nation's ground
        const auto nat  = w.tile_to_nation.find(n);
        const int  rank = (province_term && w.provinces.province_of(n) != province ? 2 : 0)
                        + (nat != w.tile_to_nation.end() && nat->second == u.owner ? 1 : 0);
        // @p tie (the withdrawal's walk home, BL-1460): among equal ranks, the lower
        // value first, then the lower tile id. Without it, the lower tile id alone.
        const int tv = tie != nullptr ? (*tie)(n) : 0;
        if (rank > best_rank || (rank == best_rank && (tv < best_tie || (tv == best_tie && n < best))))
        {
            best      = n;
            best_rank = rank;
            best_tie  = tv;
        }
    }
    return best;
}

/// THE LAST STAND (Ben, 2026-12-31; MILITARY.md § Battles, "Retreat"): mark each of
/// @p side's combatants with no tile of its own ground to fall back to (`retreat_tile`,
/// the retreat's own test). It fights on past its readiness, until it has no men. A unit
/// in the surf falls back on its transport and is never cornered. Read once a day.
/// @p held keeps each nation's foreign-held tiles for the day's pass, read on first use.
void mark_cornered(world& w, std::vector<land_combatant>& side, entity_id owner, uint32_t province,
                   const military_capability_params* mil, std::map<entity_id, std::set<entity_id>>& held)
{
    if (side.empty())
        return;
    auto hit = held.find(owner);
    if (hit == held.end())
        hit = held.emplace(owner, foreign_held_tiles(w, owner)).first;
    const std::set<entity_id>& foreign = hit->second;
    for (land_combatant& c : side)
    {
        const unit_component& u = w.units.at(c.unit);
        c.cornered = u.landing_ship == null_entity
                  && retreat_tile(w, u, province, foreign, true, mil, nullptr, true) == null_entity;
    }
}

/// Retreat every unit of @p units with men standing that is spent (readiness 0)
/// or, when @p all, every one of them: each moves one tile away from its enemies,
/// clears its order, loses morale ONCE, and leaves EVERY battle's unit list — a unit
/// in two fights retreats from both, not twice. Dead units stay listed for the upkeep
/// pass's orphan cleanup. The foreign-held tiles are read once, before anyone moves, so
/// the order units retreat in cannot change where they go (a side is one nation, so
/// its own units sharing a tile is a stack, never a breach). @return units retreated.
///
/// CORNERED (Ben, 2026-12-31): a spent unit with NO tile to fall back to does not leave.
/// It stays in its battles and fights on (`mark_cornered`). A unit in the surf (BL-1531)
/// falls back on its transport and is never cornered.
///
/// OWN GROUND, WALKED (Ben, 2026-11-27; MILITARY.md § Battles, Retreat): the step is only
/// onto a tile the unit's nation controls (owner or occupier), and it is not taken at once:
/// the unit is given a one-hop retreat order (`movement_order::retreat`), held out of today's
/// march (@p walking) and walked at its class's pace from tomorrow. Until it arrives it takes
/// no other order and joins no fight beside it; on the lost tile it can still be caught.
int retreat_side(world& w, std::vector<entity_id>& units, entity_id owner, uint32_t province,
                 bool all, const campaign_battle_params& p, const military_capability_params* mil,
                 std::vector<entity_id>* walking = nullptr)
{
    std::vector<entity_id> leaving;
    for (const entity_id uid : units)
    {
        const auto it = w.units.find(uid);
        if (it != w.units.end() && it->second.count > 0
            && (all || it->second.readiness_permille <= 0))
            leaving.push_back(uid);
    }
    if (leaving.empty())
        return 0;

    const std::set<entity_id> foreign = foreign_held_tiles(w, owner);
    std::set<entity_id> gone;
    for (const entity_id uid : leaving)
    {
        unit_component& u = w.units.at(uid);
        // BL-1531: a unit in the surf falls back on its transport, never along the shore.
        if (const entity_id to = u.landing_ship != null_entity ? null_entity
                                 : retreat_tile(w, u, province, foreign, true, mil, nullptr, true);
            to != null_entity)
        {
            movement_order mo;
            mo.dest       = to;
            mo.path       = { u.position, to };
            mo.next_index = 1;
            mo.progress   = 0.0f;
            mo.retreat    = true;
            u.order = std::move(mo);
            if (walking != nullptr)
                walking->push_back(uid); // walked from tomorrow, as an advance is
        }
        else if (u.landing_ship == null_entity)
            continue; // cornered: nowhere to fall back to, so it fights on
        gone.insert(uid);
        if (!u.order.retreat)
            u.order = movement_order{};
        u.morale_permille = std::clamp(u.morale_permille - p.morale_loss, 0, 1000);
        u.battle_ready_carry = 0; // BL-1453: out of the battle, no carry
        u.battle_hp_carry    = 0;
    }

    auto strip = [&](std::vector<entity_id>& v) {
        v.erase(std::remove_if(v.begin(), v.end(), [&](entity_id x) { return gone.count(x) != 0; }),
                v.end());
    };
    for (active_battle& other : w.battles)
    {
        strip(other.attacker_units);
        strip(other.defender_units);
    }
    strip(units); // a no-op when @p units is one of w.battles' own lists; kept for a caller's copy
    return static_cast<int>(gone.size());
}

/// The six hex neighbours of @p tile, ascending and unique — "adjacent" for the
/// join rule. All six sides, the same six a march crosses: a stack beside the
/// tile is beside it whichever way the grid runs.
std::vector<entity_id> hex_neighbours(const world& w, entity_id tile)
{
    std::vector<entity_id> out;
    for (int side = 0; side < 6; ++side)
        if (const entity_id n = road_edge_neighbour(w, tile, side); n != null_entity && n != tile)
            out.push_back(n);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

/// BL-1453 (MILITARY.md § Recon): THE STEALTH A DEFENDING UNIT PRESENTS — its kit
/// stealth x its class's terrain stealth on the tile it stands (BL-1455:
/// `unit_terrain_effects(...).stealth`), applied where the battle pass builds the
/// combatant (`build_combatants`, given the registry). Nothing else reads a target's
/// stealth.
int battle_target_stealth(const active_battle& b, const land_combatant& c)
{
    (void)b;
    return std::max(0, c.stats.stealth);
}

/// The most stealth any standing defender presents: the attacker's stock stops there.
int64_t recon_cap_milli(const active_battle& b, const std::vector<land_combatant>& def)
{
    int64_t cap = 0;
    for (const land_combatant& c : def)
        if (c.men > 0)
            cap = std::max<int64_t>(cap, battle_target_stealth(b, c));
    return cap * 1000;
}

} // namespace

namespace {

/// One unit's recovery step, written into @p morale and @p ready: morale a step toward
/// its supply, readiness a supply-scaled step toward its morale, never above it. The
/// one formula `recover_out_of_contact` applies and `recovery_pending` asks about.
void recovery_step(const unit_component& u, const campaign_battle_params& p, int& morale, int& ready)
{
    const int supply = std::clamp(u.supply_factor_permille, 0, 1000);
    morale = std::clamp(u.morale_permille, 0, 1000);
    if (morale < supply)      morale += std::min(p.morale_recovery_permille, supply - morale);
    else if (morale > supply) morale -= std::min(p.morale_recovery_permille, morale - supply);

    // BL-1452: a hungry unit recovers readiness 15% slower, and a starving one never
    // above its men over establishment (MILITARY.md § Carried supplies).
    const int ceiling = std::min(morale, carried_readiness_cap(u));
    ready = std::clamp(u.readiness_permille, 0, 1000);
    if (ready < ceiling)
        ready = std::min(ceiling, ready + p.readiness_recovery_permille * supply / 1000
                                              * carried_recovery_permille(u) / 1000);
    else
        ready = ceiling;
}

} // namespace

/// Out of contact, every unit recovers: readiness toward its morale (scaled by its
/// supply, never above it), morale toward its supply. Each unit's step reads only
/// itself, so the visit order cannot matter. A fully supplied unit at full
/// readiness and morale is untouched, so a world that never fights is unmoved.
/// DAILY (Ben, 2026-10-28): the daily military pass calls it once a day.
namespace
{
/// BL-1428 (RELATIONS.md § 7, MILITARY.md § Land — the unit's stats: morale is moved
/// by its nation's war exhaustion): the morale ceiling of each nation exhaustion
/// lowers, read once per pass. Empty — and so free — in a world with no war.
std::map<entity_id, int> exhaustion_ceilings(const world& w)
{
    std::map<entity_id, int> out;
    if (w.wars.empty() && w.war_exhaustion_residual.empty())
        return out;
    for (const auto& [nid, nc] : w.nations)
        if (const int c = war_morale_ceiling(w, nid); c < 1000)
            out.emplace(nid, c);
    return out;
}

/// Recovery's step, then the exhaustion ceiling over it (readiness never above morale).
void capped_recovery_step(const unit_component& u, const campaign_battle_params& p,
                          const std::map<entity_id, int>& ceil, int& morale, int& ready)
{
    recovery_step(u, p, morale, ready);
    if (const auto it = ceil.find(u.owner); it != ceil.end())
    {
        morale = std::min(morale, it->second);
        ready  = std::min(ready, morale);
    }
}
} // namespace

void recover_out_of_contact(world& w, const campaign_battle_params& p)
{
    const std::set<entity_id> in_contact = units_in_live_battles(w);
    const std::map<entity_id, int> ceil = exhaustion_ceilings(w);
    for (auto& [uid, u] : w.units)
    {
        if (u.count <= 0 || in_contact.count(uid) != 0)
            continue;
        int morale = 0, ready = 0;
        capped_recovery_step(u, p, ceil, morale, ready);
        u.morale_permille    = morale;
        u.readiness_permille = ready;
        // BL-1749 (MILITARY.md § Battles, "Sub-units"): out of contact every sub-unit
        // recovers and rejoins the line; a refit's recruits fill the emptiest.
        if (!u.sub_units.empty())
            reconcile_sub_units(u.sub_units, u.count, u.readiness_permille,
                                static_cast<int>(u.sub_units.size()), true);
    }
}

bool recovery_pending(const world& w, const campaign_battle_params& p)
{
    const std::set<entity_id> in_contact = units_in_live_battles(w);
    const std::map<entity_id, int> ceil = exhaustion_ceilings(w);
    for (const auto& [uid, u] : w.units) // a pure any-of: walk order cannot reach it
    {
        if (u.count <= 0 || in_contact.count(uid) != 0)
            continue;
        int morale = 0, ready = 0;
        capped_recovery_step(u, p, ceil, morale, ready);
        if (morale != u.morale_permille || ready != u.readiness_permille)
            return true;
    }
    return false;
}


battle_phase read_battle_phase(const active_battle& b, int attacker_swing, int defender_swing,
                               const campaign_battle_params& params)
{
    // Order matters: the later readings are the more urgent ones, so they win.
    if (b.state.end != campaign_battle_end::in_progress)
    {
        if (b.state.end == campaign_battle_end::attacker_withdrew
         || b.state.end == campaign_battle_end::defender_withdrew)
            return battle_phase::broke_off;
        return battle_phase::concluded;
    }

    // WAVERING is read against the authored readiness mark rather than a fixed
    // number, so the word stays true if it is ever tuned (BL-1421: the strength
    // reading is side readiness, and a side breaks only when none is left).
    // Near enough that leaving is the live question, which is the whole reason
    // the phase exists.
    if (b.state.attacker_strength_permille <= params.wavering_readiness
     || b.state.defender_strength_permille <= params.wavering_readiness)
        return battle_phase::wavering;

    // CRISIS is a big swing across this tick's batch on either side. Quoted
    // against the batch, not the round, because a surface speaks once per batch.
    const int worst = std::max(-attacker_swing, -defender_swing);
    if (worst >= 150)
        return battle_phase::crisis;

    // The opening is the first batch. After that both sides are committed —
    // which is a statement about the withdrawal price, not a mood: by round 4 the
    // per-round term alone has tripled.
    return (b.state.rounds_fought <= std::max(1, params.rounds_per_day))
               ? battle_phase::opening
               : battle_phase::committed;
}

bool battle_ground(const world& w, entity_id tile,
                   terrain_substrate& sub, terrain_cover& cov, std::uint8_t& density,
                   terrain_landform& lf)
{
    const terrain_pick g = tile_ground(w, tile);
    if (!g.found)
        return false;
    sub = g.sub; cov = g.cov; density = g.density; lf = g.lf;
    return true;
}

bool unit_in_battle(const world& w, entity_id unit)
{
    for (const active_battle& b : w.battles)
    {
        if (b.state.end != campaign_battle_end::in_progress)
            continue;
        if (std::find(b.attacker_units.begin(), b.attacker_units.end(), unit)
            != b.attacker_units.end())
            return true;
        if (std::find(b.defender_units.begin(), b.defender_units.end(), unit)
            != b.defender_units.end())
            return true;
    }
    return false;
}

const active_battle* find_battle(const world& w, entity_id corp, entity_id tile)
{
    for (const active_battle& b : w.battles)
        if (b.tile == tile && (b.attacker == corp || b.defender == corp))
            return &b;
    return nullptr;
}

const active_battle* first_battle_at(const world& w, entity_id tile)
{
    return first_battle_at(w, tile, w.player_entity); // BL-1899: the first seat
}

const active_battle* first_battle_in(const world& w, uint32_t province)
{
    return first_battle_in(w, province, w.player_entity); // BL-1899: the first seat
}

const active_battle* first_battle_at(const world& w, entity_id tile, entity_id viewer)
{
    const active_battle* fallback = nullptr;
    for (const active_battle& b : w.battles)
    {
        if (b.tile != tile)
            continue;
        if (b.attacker == viewer || b.defender == viewer)
            return &b;
        if (fallback == nullptr)
            fallback = &b;
    }
    return fallback;
}

const active_battle* first_battle_in(const world& w, uint32_t province, entity_id viewer)
{
    const active_battle* fallback = nullptr;
    for (const active_battle& b : w.battles)
    {
        if (b.province != province)
            continue;
        if (b.attacker == viewer || b.defender == viewer)
            return &b;                    // yours first — it is the one you can act on
        if (fallback == nullptr)
            fallback = &b;                // else the lowest in sorted order
    }
    return fallback;
}

std::set<entity_id> units_in_live_battles(const world& w)
{
    std::set<entity_id> out;
    for (const active_battle& b : w.battles)
    {
        if (b.state.end != campaign_battle_end::in_progress)
            continue;
        out.insert(b.attacker_units.begin(), b.attacker_units.end());
        out.insert(b.defender_units.begin(), b.defender_units.end());
    }
    return out;
}

std::set<entity_id> foreign_held_tiles(const world& w, entity_id owner)
{
    std::set<entity_id> out;
    for (const auto& [uid, u] : w.units) // a set: the walk order cannot matter
        if (u.count > 0 && u.position != null_entity && u.owner != owner)
            out.insert(u.position);
    return out;
}

std::function<bool(const tile_component&)> class_wall(const military_capability_params& mil,
                                                      uint16_t type)
{
    // NO BLOCKING ROW, NO WALL: an empty function, so march_path keeps its old fast
    // path (no avoiding search) for a class the ground never walls, and for every
    // class when no rows are loaded.
    const auto& table = unit_roster_table();
    if (type >= table.size() || table[type].land == k_land_class_from_cls)
        return {};
    const int ci = static_cast<int>(table[type].land);
    if (ci < 0 || ci >= land_class_count)
        return {};
    bool any = false;
    for (const terrain_class_row& r : mil.terrain.rows[static_cast<std::size_t>(ci)])
        any = any || r.blocked_unless_roaded;
    if (!any)
        return {};
    return [&mil, type](const tile_component& t) {
        return terrain_class_effects_for_type(mil, type, t).walled;
    };
}

std::function<bool(const tile_component&)> domain_wall(uint16_t type)
{
    const auto& rows = unit_roster_table();
    if (type >= rows.size())
        return {};
    const roster_row* row = &rows[type];
    return [row](const tile_component& t) { return tile_domain_blocks(*row, t); };
}

bool attacks_over_bridge(const world& w, entity_id from, entity_id onto)
{
    const auto deck = [&w](entity_id t) {
        const auto it = w.tiles.find(t);
        return it != w.tiles.end() && is_water(it->second.substrate) && tile_has_road(it->second);
    };
    return deck(from) || deck(onto);
}

bool tile_domain_blocks(const roster_row& row, const tile_component& t)
{
    const bool land_row = (row.domains & domain_bit(traversal_domain::land)) != 0;
    traversal_domain d = traversal_domain::land;
    if (is_open_ocean(t.substrate))
        d = traversal_domain::open_ocean;
    else if (is_water(t.substrate))
        d = traversal_domain::coastal_water;
    // A BRIDGE IS A ROAD (Ben, 2026-10-17; LOGISTICS.md § 4): a roaded water tile is
    // crossed as land by a land class - the road lifts the domain wall as it lifts the
    // class's terrain wall (`class_wall`, blocked unless roaded). A naval row still
    // reads the water under it.
    if (d != traversal_domain::land && land_row && tile_has_road(t))
        d = traversal_domain::land;
    // A LAND UNIT MARCHES ON LAND (Ben, 2026-11-09; MILITARY.md § Domains and traversal):
    // no coast or lake tile, its own included, so a campaign march never reads ownership.
    // The owned-water case in `row_can_traverse` is not asked here; a naval row needs no
    // permission either way.
    return !row_can_traverse(row, d, /*owned_by_mover=*/false);
}

std::function<bool(const tile_component&)>
march_wall(uint16_t type, const std::function<bool(const tile_component&)>& class_wall_fn)
{
    std::function<bool(const tile_component&)> dom = domain_wall(type);
    if (!class_wall_fn)
        return dom;
    if (!dom)
        return class_wall_fn;
    return [dom, class_wall_fn](const tile_component& t) { return dom(t) || class_wall_fn(t); };
}

std::function<bool(const tile_component&)>
border_wall(world& w, uint16_t type, entity_id owner, entity_id from, entity_id dest,
            const std::function<bool(const tile_component&)>& wall, entity_id assume_hostile)
{
    const auto& rows = unit_roster_table();
    const auto fit = w.tiles.find(from);
    if (type >= rows.size() || fit == w.tiles.end()
        || (rows[type].domains & domain_bit(traversal_domain::land)) == 0)
        return wall;
    // Asked once a nation: a search touches thousands of tiles and a handful of nations.
    std::vector<std::pair<entity_id, bool>> open = { { null_entity, true }, { owner, true } };
    for (const entity_id t : { from, dest })
        open.emplace_back(w.tile_controller(t), true);
    if (assume_hostile != null_entity)
        open.emplace_back(assume_hostile, true);
    const entity_id body = fit->second.body;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return wall;
    const int gw = bit->second.grid_width;
    return [&w, wall, owner, body, gw, open](const tile_component& t) mutable {
        if (wall && wall(t))
            return true;
        const std::vector<entity_id>& grid = body_tile_grid(w, body);
        const std::size_t i = static_cast<std::size_t>(t.grid_y) * static_cast<std::size_t>(gw)
                            + static_cast<std::size_t>(t.grid_x);
        if (t.body != body || i >= grid.size())
            return false;
        const entity_id holder = w.tile_controller(grid[i]);
        for (const auto& [n, is_open] : open)
            if (n == holder)
                return !is_open;
        open.emplace_back(holder, is_hostile(w, owner, holder) || are_friends(w, owner, holder));
        return !open.back().second;
    };
}

terrain_class_effect unit_terrain_effects(const world& w, const military_capability_params& mil,
                                          const unit_component& u)
{
    const auto it = w.tiles.find(u.position);
    if (it == w.tiles.end())
        return terrain_class_effect{};
    return terrain_class_effects_for_type(mil, u.type, it->second);
}

std::vector<entity_id> march_path(world& w, entity_id body, entity_id from, entity_id dest,
                                  const std::set<entity_id>& blocked,
                                  const std::function<bool(const tile_component&)>* wall,
                                  const military_capability_params* mil,
                                  const unit_component* walker)
{
    std::vector<entity_id> path;
    // BL-1455: a destination the class cannot enter is no destination at all.
    const bool walls = wall != nullptr && static_cast<bool>(*wall);
    const auto walled = [&](entity_id t) {
        if (!walls)
            return false;
        const auto it = w.tiles.find(t);
        return it != w.tiles.end() && (*wall)(it->second);
    };
    if (walls && dest != from && walled(dest))
        return path;
    if (mil != nullptr && walker != nullptr)
    {
        const uint16_t type = walker->type;
        const entity_id owner = walker->owner;
        const hop_price_fn price = [&w, mil, type, owner](entity_id a, const tile_component& at,
                                                         entity_id b, const tile_component& bt) {
            return march_hop_cost(w, *mil, type, owner, a, at, b, bt);
        };
        const logistics_path p = intra_body_path_priced(w, body, from, dest, blocked,
                                                        walls ? wall : nullptr, price);
        if (p.reachable && !p.tiles.empty())
        {
            path = p.tiles;
            if (path.front() != from)
                std::reverse(path.begin(), path.end());
        }
        return path;
    }
    {
        const logistics_path& p = intra_body_path(w, body, from, dest);
        if (p.reachable && !p.tiles.empty())
        {
            path = p.tiles; // copied before any call that could touch the cache
            if (path.front() != from)
                std::reverse(path.begin(), path.end());
        }
    }
    bool clear = !path.empty();
    for (std::size_t i = 1; clear && i + 1 < path.size(); ++i)
        clear = blocked.count(path[i]) == 0 && !walled(path[i]);
    if (clear || (blocked.empty() && !walls))
        return path;

    const logistics_path p = intra_body_path_avoiding(w, body, from, dest, blocked,
                                                      walls ? wall : nullptr);
    path.clear();
    if (p.reachable && !p.tiles.empty())
    {
        path = p.tiles;
        if (path.front() != from)
            std::reverse(path.begin(), path.end());
    }
    return path;
}

bool join_tile_battle(world& w, entity_id tile, entity_id attacker, entity_id defender,
                      const std::vector<entity_id>& units)
{
    for (active_battle& b : w.battles)
    {
        if (b.tile != tile || b.attacker != attacker || b.defender != defender
            || b.state.end != campaign_battle_end::in_progress)
            continue;
        for (std::vector<entity_id>* list : {&b.attacker_units, &b.attacking_units})
        {
            list->insert(list->end(), units.begin(), units.end());
            std::sort(list->begin(), list->end());
            list->erase(std::unique(list->begin(), list->end()), list->end());
        }
        return true;
    }
    return false;
}

bool open_tile_battle(world& w, int tick, entity_id tile, entity_id attacker, entity_id defender,
                      const std::vector<entity_id>& attacking_units, const land_recon_params& rp)
{
    if (attacker == defender || w.tiles.find(tile) == w.tiles.end())
        return false;
    // Already fighting over this tile? A pair fights at most one battle per tile
    // at a time, in EITHER role order.
    for (const active_battle& b : w.battles)
    {
        if (b.tile != tile)
            continue;
        if ((b.attacker == attacker && b.defender == defender)
         || (b.attacker == defender && b.defender == attacker))
            return false;
    }

    const std::set<entity_id> busy = units_in_live_battles(w);
    const std::vector<entity_id> beside = hex_neighbours(w, tile);
    const auto adjacent = [&](entity_id t) {
        return std::binary_search(beside.begin(), beside.end(), t);
    };

    std::vector<entity_id> stack; // the attacking stack, ascending
    for (const entity_id uid : attacking_units)
    {
        const auto it = w.units.find(uid);
        if (it != w.units.end() && it->second.owner == attacker && it->second.count > 0
            && it->second.position != null_entity && busy.count(uid) == 0)
            stack.push_back(uid);
    }
    std::sort(stack.begin(), stack.end());
    stack.erase(std::unique(stack.begin(), stack.end()), stack.end());
    if (stack.empty())
        return false;

    // Each side, ascending unit id. The defending stack on the tile fights whatever
    // else it is in; a stack beside the tile joins only if it is in no live battle.
    std::vector<entity_id> ids;
    ids.reserve(w.units.size());
    for (const auto& kv : w.units)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    std::vector<entity_id> attacker_units, defender_units;
    for (const entity_id uid : ids)
    {
        const unit_component& u = w.units.at(uid);
        if (u.count <= 0 || u.position == null_entity)
            continue;
        // A retreating unit, or one breaking off a battle, joins no fight beside it.
        const bool leaving = u.order.retreat || u.order.leaving != null_entity;
        if (u.owner == attacker)
        {
            if (std::binary_search(stack.begin(), stack.end(), uid)
                || (adjacent(u.position) && busy.count(uid) == 0 && !leaving))
                attacker_units.push_back(uid);
        }
        else if (u.owner == defender)
        {
            if (u.position == tile || (adjacent(u.position) && busy.count(uid) == 0 && !leaving))
                defender_units.push_back(uid);
        }
    }
    bool held = false;
    for (const entity_id uid : defender_units)
        held = held || w.units.at(uid).position == tile;
    if (!held)
        return false; // nobody of the defender's stands on the tile: nothing to attack

    // A spent attacker starts nothing; a defender need only have men standing.
    const std::vector<land_combatant> atk = build_combatants(w, attacker_units);
    const std::vector<land_combatant> def = build_combatants(w, defender_units);
    if (!side_can_attack(atk) || !side_has_men(def))
        return false;

    const terrain_pick g = tile_ground(w, tile);

    campaign_battle_identity id;
    id.attacker   = attacker;
    id.defender   = defender;
    id.tile       = tile;
    id.tick       = static_cast<uint64_t>(tick);
    // `world` carries no seed of its own; the partition's is the campaign seed it
    // was built from and is stable for the world's lifetime.
    id.world_seed = w.provinces.seed;

    active_battle nb;
    nb.tile            = tile;
    nb.province        = w.provinces.province_of(tile);
    nb.attacker        = attacker;
    nb.defender        = defender;
    nb.attacker_units  = attacker_units;
    nb.defender_units  = defender_units;
    nb.ground_tile     = tile;
    nb.attacking_units = stack;
    nb.state = begin_campaign_battle(id, atk, def, g.sub, g.cov, g.density, g.lf);

    // BL-1453 (MILITARY.md § Recon): THE OPENING. The attacker's recon stock starts at
    // the recon of its own units on tiles adjacent to the defended tile (joined or not),
    // each counted only if it took its tile before today: ONLY HASTE ATTACKS BLIND.
    // The defender needs none: it hits in full.
    {
        int64_t milli = 0;
        for (const auto& [uid, u] : w.units) // a sum: walk order cannot reach it
            if (u.owner == attacker && u.count > 0 && u.tile_since_day < tick
                && std::binary_search(beside.begin(), beside.end(), u.position))
                milli += int64_t{std::max(0, unit_land_stats(u).recon)} * 1000;
        // Not capped here: the opening's combatants carry no terrain stealth (no registry
        // at open), and the daily growth stops at the stealthiest defender it sees.
        nb.attacker_recon_milli = static_cast<int32_t>(std::clamp<int64_t>(milli, 0, 1 << 30));
    }
    (void)rp; // the opening reads no rate: the stock is the units' recon

    w.battles.push_back(std::move(nb));
    std::sort(w.battles.begin(), w.battles.end(), battle_order_less);
    return true;
}

int open_tile_battles(world& w, int tick, std::vector<tile_attack> attacks, const land_recon_params& rp)
{
    std::sort(attacks.begin(), attacks.end(), [](const tile_attack& a, const tile_attack& b) {
        if (a.tile != b.tile) return a.tile < b.tile;
        if (a.attacker != b.attacker) return a.attacker < b.attacker;
        if (a.defender != b.defender) return a.defender < b.defender;
        return a.unit < b.unit;
    });
    int opened = 0;
    for (std::size_t i = 0; i < attacks.size();)
    {
        std::size_t j = i;
        std::vector<entity_id> stack;
        while (j < attacks.size() && attacks[j].tile == attacks[i].tile
               && attacks[j].attacker == attacks[i].attacker
               && attacks[j].defender == attacks[i].defender)
            stack.push_back(attacks[j++].unit);
        // BL-1752 (MILITARY.md § Battles, "Units join and leave one at a time"): an attack
        // onto a tile this pair is already fighting over JOINS that battle - every unit of
        // the group out of every other battle, with readiness left - instead of opening a
        // second one (which the pair rule would refuse, handing the order back daily).
        bool joined = false;
        for (const active_battle& b : w.battles)
            if (b.tile == attacks[i].tile && b.attacker == attacks[i].attacker
                && b.defender == attacks[i].defender && b.state.end == campaign_battle_end::in_progress)
            {
                // Busy means in ANOTHER battle (cold review): a unit beside the tile that
                // joined on the opening day may still join the attacking stack.
                std::set<entity_id> busy;
                for (const active_battle& o : w.battles)
                    if (&o != &b && o.state.end == campaign_battle_end::in_progress)
                    {
                        busy.insert(o.attacker_units.begin(), o.attacker_units.end());
                        busy.insert(o.defender_units.begin(), o.defender_units.end());
                    }
                std::vector<entity_id> in;
                for (const entity_id uid : stack)
                    if (const auto uit = w.units.find(uid);
                        uit != w.units.end() && uit->second.owner == attacks[i].attacker
                        && uit->second.count > 0 && uit->second.readiness_permille > 0
                        && uit->second.position != null_entity && busy.count(uid) == 0)
                        in.push_back(uid);
                joined = !in.empty()
                      && join_tile_battle(w, attacks[i].tile, attacks[i].attacker, attacks[i].defender, in);
                break;
            }
        const bool ok = joined
            || open_tile_battle(w, tick, attacks[i].tile, attacks[i].attacker, attacks[i].defender, stack, rp);
        if (ok && !joined)
            ++opened;
        // An order is spent only by the battle it opens: every unit of this group the
        // opened battle does not hold as its attacking stack (all of them on a refusal)
        // gets its registered order back. A pair fights at most one battle per tile,
        // so the one matching (tile, attacker, defender) is the battle just opened.
        const active_battle* nb = nullptr;
        if (ok)
            for (const active_battle& b : w.battles)
                if (b.tile == attacks[i].tile && b.attacker == attacks[i].attacker
                    && b.defender == attacks[i].defender)
                    nb = &b;
        for (std::size_t k = i; k < j; ++k)
        {
            const bool taken = nb != nullptr
                && std::find(nb->attacking_units.begin(), nb->attacking_units.end(), attacks[k].unit)
                       != nb->attacking_units.end();
            const auto uit = w.units.find(attacks[k].unit);
            if (!taken && uit != w.units.end() && uit->second.order.dest == null_entity)
                uit->second.order = attacks[k].order;
        }
        i = j;
    }
    return opened;
}

shared_tile_fix resolve_shared_tiles(world& w, const military_capability_params* mil)
{
    shared_tile_fix out;
    // tile -> standing units there, ascending id (the map and the sorted walk).
    std::vector<entity_id> ids;
    ids.reserve(w.units.size());
    for (const auto& kv : w.units)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    std::map<entity_id, std::vector<entity_id>> on_tile;
    for (const entity_id uid : ids)
    {
        const unit_component& u = w.units.at(uid);
        if (u.count > 0 && u.position != null_entity)
            on_tile[u.position].push_back(uid);
    }

    std::set<entity_id> doomed;
    bool occupation_batch = false;
    for (const auto& [tile, here] : on_tile)
    {
        const entity_id keeper = w.units.at(here.front()).owner; // the lowest-id unit's nation
        bool shared = false;
        for (const entity_id uid : here)
            shared = shared || w.units.at(uid).owner != keeper;
        if (!shared)
            continue;
        ++out.tiles;
        for (const entity_id uid : here)
        {
            unit_component& u = w.units.at(uid);
            if (u.owner == keeper)
                continue;
            // Read as the world stands NOW: earlier step-offs count, so no step lands a
            // second nation anywhere.
            const std::set<entity_id> foreign = foreign_held_tiles(w, u.owner);
            const entity_id to = retreat_tile(w, u, 0, foreign, false, mil);
            if (to != null_entity)
            {
                u.position       = to;
                u.order          = movement_order{};
                u.tile_since_day = w.current_day_tick; // BL-1453: it came onto this tile now
                (void)occupy_on_entry(w, u.owner, u.type, to, occupation_batch); // BL-1502
                ++out.stepped;
            }
            else
            {
                doomed.insert(uid);
                u.count = 0; // out of every later tile's occupancy until it is erased below
            }
        }
    }
    if (occupation_batch)
        reanchor_fronts(w);

    if (!doomed.empty())
    {
        const auto strip = [&](std::vector<entity_id>& v) {
            v.erase(std::remove_if(v.begin(), v.end(), [&](entity_id x) { return doomed.count(x) != 0; }),
                    v.end());
        };
        for (active_battle& b : w.battles)
        {
            strip(b.attacker_units);
            strip(b.defender_units);
            strip(b.attacking_units);
        }
        for (const entity_id uid : doomed)
        {
            w.units.erase(uid);
            w.forget_air_unit(uid); // BL-1449
        }
        out.disbanded = static_cast<int>(doomed.size());
    }
    return out;
}

int withdraw_units(world& w, const std::vector<entity_id>& units, const std::vector<uint32_t>& leave,
                   int day, const military_capability_params* mil, int* stuck)
{
    if (stuck != nullptr)
        *stuck = 0;
    if (units.empty() || leave.empty())
        return 0;
    std::vector<entity_id> ids = units;
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    const auto in_leave = [&](entity_id tile) {
        const uint32_t p = w.provinces.province_of(tile);
        return p != 0 && std::binary_search(leave.begin(), leave.end(), p);
    };

    std::set<entity_id> moved;
    bool occupation_batch = false; // BL-1502: an owner walking home frees what it walks on
    for (const entity_id uid : ids)
    {
        const auto uit = w.units.find(uid);
        if (uit == w.units.end() || uit->second.count <= 0 || uit->second.position == null_entity
            || uit->second.landing_ship != null_entity) // BL-1531: it goes home by its transport
            continue;
        unit_component& u = uit->second;
        // THE WALK HOME: equal-rank steps break toward the neighbour nearest (in hex
        // steps) to any tile of the unit's own nation's ground on its body.
        std::vector<entity_id> home;
        if (const auto nit = w.nations.find(u.owner); nit != w.nations.end())
        {
            const auto here = w.tiles.find(u.position);
            for (const entity_id t : nit->second.tiles)
                if (const auto tt = w.tiles.find(t);
                    tt != w.tiles.end() && here != w.tiles.end() && tt->second.body == here->second.body)
                    if (const auto own = w.tile_to_nation.find(t);
                        own != w.tile_to_nation.end() && own->second == u.owner
                        && !w.tile_occupied(t)) // BL-1772: taken ground is not home
                        home.push_back(t);
        }
        const std::function<int(entity_id)> homeward = [&](entity_id n) {
            int best = std::numeric_limits<int>::max();
            for (const entity_id t : home)
            {
                const int d = air_tile_distance(w, n, t);
                if (d >= 0 && d < best)
                    best = d;
            }
            return best;
        };
        std::set<entity_id> visited;
        bool stepped = false;
        for (int step = 0; step < k_withdraw_max_steps && in_leave(u.position); ++step)
        {
            // Read as the world stands NOW (earlier steps count), plus every tile this
            // walk has left, so the walk cannot cycle.
            std::set<entity_id> barred = foreign_held_tiles(w, u.owner);
            barred.insert(visited.begin(), visited.end());
            const entity_id to =
                retreat_tile(w, u, w.provinces.province_of(u.position), barred, true, mil, &homeward);
            if (to == null_entity)
                break;
            visited.insert(u.position);
            u.position = to;
            stepped    = true;
            (void)occupy_on_entry(w, u.owner, u.type, to, occupation_batch);
        }
        if (stuck != nullptr && in_leave(u.position))
            ++*stuck;
        if (!stepped)
            continue;
        u.order              = movement_order{};
        u.tile_since_day     = day; // BL-1453: it came onto this tile on the peace's day
        u.battle_ready_carry = 0;
        u.battle_hp_carry    = 0;
        moved.insert(uid);
    }
    if (occupation_batch)
        reanchor_fronts(w);
    if (moved.empty())
        return 0;
    const auto strip = [&](std::vector<entity_id>& v) {
        v.erase(std::remove_if(v.begin(), v.end(), [&](entity_id x) { return moved.count(x) != 0; }),
                v.end());
    };
    for (active_battle& b : w.battles)
    {
        strip(b.attacker_units);
        strip(b.defender_units);
        strip(b.attacking_units);
    }
    return static_cast<int>(moved.size());
}

entity_id tile_bunker(const world& w, entity_id tile, entity_id owner)
{
    const auto nit = w.nations.find(owner);
    if (tile == null_entity || nit == w.nations.end())
        return null_entity;
    entity_id best = null_entity;
    for (const entity_id bid : nit->second.state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end() || bit->second.type != building_type::bunker
            || bit->second.tile != tile || bit->second.ticks_remaining > 0 || bit->second.decommissioned)
            continue;
        if (best == null_entity || bid < best)
            best = bid;
    }
    return best;
}

entity_id fortify_defenders(const world& w, const active_battle& b, std::vector<land_combatant>& def,
                            const campaign_battle_params& p)
{
    const entity_id bunker = tile_bunker(w, b.tile, b.defender);
    if (bunker == null_entity)
        return null_entity;
    const int cond = w.buildings.at(bunker).condition_permille;
    for (land_combatant& c : def)
        if (const auto uit = w.units.find(c.unit); uit != w.units.end() && uit->second.position == b.tile)
            fortify_combatant(c, cond, p); // a unit joined from an adjacent tile stands in the open
    return bunker;
}

int battle_day(const active_battle& b, const campaign_battle_params& p)
{
    return std::max(0, b.state.rounds_fought) / std::max(1, p.rounds_per_day) + 1;
}

namespace {

/// The kit term: the recon of a side's FIGHTING combatants, milli-points.
int64_t fighting_recon_milli(const std::vector<land_combatant>& side)
{
    int64_t milli = 0;
    for (const land_combatant& c : side)
        if (land_combatant_fighting(c))
            milli += int64_t{std::max(0, c.stats.recon)} * 1000;
    return milli;
}

/// The adjacency and air terms, milli-points: what the side's nation adds to the
/// battle beyond the units fighting it.
int64_t support_recon_milli(const world& w, const recipe_registry& reg, const active_battle& b,
                            bool attacker_side)
{
    const std::vector<entity_id>& ids = attacker_side ? b.attacker_units : b.defender_units;
    const entity_id nation = attacker_side ? b.attacker : b.defender;
    int64_t milli = 0;
    // Its nation's other units beside the defended tile, joined or not.
    const std::vector<entity_id> beside = hex_neighbours(w, b.tile);
    for (const auto& [uid, u] : w.units) // a sum: walk order cannot reach it
    {
        if (u.owner != nation || u.count <= 0
            || !std::binary_search(beside.begin(), beside.end(), u.position)
            || std::find(ids.begin(), ids.end(), uid) != ids.end())
            continue;
        milli += int64_t{std::max(0, unit_land_stats(u).recon)} * 1000;
    }
    // Its air over the province.
    milli += air_land_recon_milli(w, reg, b.province, nation);
    return milli;
}

} // namespace

int64_t battle_side_recon_milli(const world& w, const recipe_registry& reg, const active_battle& b,
                                bool attacker_side)
{
    return fighting_recon_milli(build_combatants(w, attacker_side ? b.attacker_units : b.defender_units))
         + support_recon_milli(w, reg, b, attacker_side);
}

namespace {

/// BL-1453 (MILITARY.md § Recon): every combatant's `visible` before a round. The
/// attacker's hits on a defending unit scale by min(1, its recon stock / the unit's
/// stealth); the attacker's units are fully seen — the defender's hits are always full.
void set_battle_vision(const active_battle& b, std::vector<land_combatant>& atk,
                       std::vector<land_combatant>& def)
{
    for (land_combatant& c : def)
        c.visible = visible_share_permille(b.attacker_recon_milli, battle_target_stealth(b, c));
    for (land_combatant& c : atk)
        c.visible = 1000;
}

/// BL-1453: THE DAY'S GROWTH, after the round — the attacker's stock grows by the
/// recon of its fighting units, its own units adjacent to the defended tile (counted
/// at once, nothing stored) and its air over the province, until it covers the
/// stealthiest defender.
void grow_recon(const world& w, const recipe_registry& reg, active_battle& b,
                const std::vector<land_combatant>& atk, const std::vector<land_combatant>& def)
{
    const int64_t gain = fighting_recon_milli(atk) + support_recon_milli(w, reg, b, true);
    const int64_t cap  = std::min<int64_t>(recon_cap_milli(b, def), INT32_MAX);
    b.attacker_recon_milli = static_cast<int32_t>(
        std::clamp<int64_t>(int64_t{b.attacker_recon_milli} + gain, 0, std::max<int64_t>(cap, b.attacker_recon_milli)));
}

} // namespace

battle_tick run_battles(world& w, const recipe_registry& reg, int tick)
{
    battle_tick out;
    // The resolver's tuning is campaign_battle_params, not the registry; the registry
    // supplies the class terrain rows (BL-1455): the fight scale and the retreat's walls,
    // and land recon's rates (BL-1453, the air's share of the attacker's recon).
    const campaign_battle_params params{};
    bool occupation_batch = false; // BL-1502: the fronts re-anchor once, after the pass
    std::map<entity_id, std::set<entity_id>> held; // foreign-held tiles per nation (mark_cornered)

    // `tick` is today's day stamp: a battle's seed was folded when it opened, and the
    // day stamps the tiles units retreat or advance onto (BL-1453).

    // -----------------------------------------------------------------------
    // 2. STEP — `rounds_per_day` rounds a day (ruling 3, Ben 2026-10-28)
    // -----------------------------------------------------------------------
    // `w.battles` is kept sorted, so this walk is order-independent even though
    // discovery joined against unordered containers.
    for (active_battle& b : w.battles)
    {
        if (b.state.end != campaign_battle_end::in_progress)
            continue;

        // BL-1752 (MILITARY.md § Battles, "Units join and leave one at a time"): A DEFENDER
        // JOINS BY ARRIVING. Every unit of the defending nation with men standing on the
        // defended tile is in the defence, so one that marched there since joins it today.
        {
            std::vector<entity_id> arrived;
            for (const auto& [uid, u] : w.units)
                if (u.owner == b.defender && u.count > 0 && u.readiness_permille > 0 && u.position == b.tile
                    && !u.order.retreat && u.order.leaving != b.tile // breaking off, not rejoining
                    && std::find(b.defender_units.begin(), b.defender_units.end(), uid) == b.defender_units.end())
                    arrived.push_back(uid);
            if (!arrived.empty())
            {
                b.defender_units.insert(b.defender_units.end(), arrived.begin(), arrived.end());
                std::sort(b.defender_units.begin(), b.defender_units.end());
                b.defender_units.erase(std::unique(b.defender_units.begin(), b.defender_units.end()),
                                       b.defender_units.end());
            }
        }

        // BL-1753 (MILITARY.md § Battles, "Flanking"): THE EDGES THE ATTACK HOLDS, read
        // today from where its units in the fight stand. Two or more flank the defender.
        bool flanked = false;
        {
            std::set<int> edges;
            for (const entity_id uid : b.attacker_units)
                if (const auto uit = w.units.find(uid); uit != w.units.end() && uit->second.count > 0)
                    for (int side = 0; side < 6; ++side)
                        if (const entity_id n = road_edge_neighbour(w, b.tile, side);
                            n != null_entity && n != b.tile && n == uit->second.position)
                        {
                            edges.insert(side);
                            break;
                        }
            flanked = edges.size() >= 2;
        }

        // The side's units AS THEY STAND NOW: men lost, readiness spent and supply
        // moved since the last batch all carry into this one.
        // BL-1455: each unit's fight scale on the battle ground (the defended tile).
        std::vector<land_combatant> atk = build_combatants(w, b.attacker_units, &reg.military(), b.tile, /*attacking=*/true);
        std::vector<land_combatant> def = build_combatants(w, b.defender_units, &reg.military(), b.tile);
        mark_cornered(w, atk, b.attacker, b.province, &reg.military(), held);
        mark_cornered(w, def, b.defender, b.province, &reg.military(), held);

        // BL-1531 (MILITARY.md § Sea, landings): the first days of a landing, the attackers
        // still in the surf fight at the authored penalty, on the terrain scale's own arithmetic.
        if (const sea_params& sp = reg.military().sea; battle_day(b, params) <= sp.landing_penalty_days)
            for (land_combatant& c : atk)
                if (w.units.at(c.unit).landing_ship != null_entity)
                    c.terrain = c.terrain * sp.landing_penalty_permille / 1000;

        // A BRIDGE FAVOURS THE DEFENDER (Ben, 2026-12-31; MILITARY.md § Battles): the same
        // arithmetic, for every attacker whose way in is a bridge. One in the surf came by sea.
        for (land_combatant& c : atk)
            if (const unit_component& u = w.units.at(c.unit);
                u.landing_ship == null_entity && attacks_over_bridge(w, u.position, b.tile))
                c.terrain = c.terrain * std::clamp(params.bridge_attack_permille, 0, 1000) / 1000;

        // BL-1426 (MILITARY.md § Fortifications): the defender's own bunker on the
        // defended tile raises the defence and hardness of the defending units ON
        // that tile, by today's condition. Read once a day, before the rounds;
        // artillery wears it after them (below), so today's shelling counts from
        // tomorrow.
        const entity_id bunker = fortify_defenders(w, b, def, params);

        const int before_a = b.state.attacker_strength_permille;
        const int before_d = b.state.defender_strength_permille;
        const int rounds_before = b.state.rounds_fought;

        // WITHDRAWAL IS HONOURED AT THE TICK BOUNDARY, before the next round
        // batch — that is what makes the window a real window. The price is the
        // resolver's own three-term cost, charged in men; this pass adds no
        // second rule.
        withdrawing_side left = withdrawing_side::none;
        // BREAKING OFF (Ben, 2026-11-27; MILITARY.md § Battles, "Breaking off"): a side whose
        // last unit has marched out of the fight has left the field, free - no price, no
        // rounds. The side that stayed holds it: a defender gone forfeits the tile, and the
        // attacking stack advances as on any won field.
        // (The priced withdrawal is RETIRED, Ben 2026-11-27: this is how a side leaves.)
        {
            if (!side_has_men(atk))
                left = withdrawing_side::attacker;
            else if (!side_has_men(def))
                left = withdrawing_side::defender;
            if (left != withdrawing_side::none)
            {
                b.state.end = left == withdrawing_side::attacker ? campaign_battle_end::attacker_withdrew
                                                                 : campaign_battle_end::defender_withdrew;
                ++out.withdrew;
            }
        }

        const int budget = std::max(1, params.rounds_per_day);
        bool dug_in_today = false; // BL-1750: the day's last round, for the day record
        while (b.state.end == campaign_battle_end::in_progress
               && b.state.rounds_fought - rounds_before < budget)
        {
            // BL-1453: the round fights on what each side has SEEN so far; the day's
            // gain is added after it, so tomorrow sees more.
            set_battle_vision(b, atk, def);
            dug_in_today = campaign_round_entrenched(b.state, atk, def, params);
            step_campaign_battle(b.state, atk, def, params, flanked);
            grow_recon(w, reg, b, atk, def);
        }
        const int fought = b.state.rounds_fought - rounds_before;
        if (fought > 0)
        {
            ++out.stepped;
            out.rounds += fought;
        }

        // BL-1426: THE ATTACKER'S ARTILLERY WEARS THE BUNKER — each of its units
        // still fighting after the day, by its carried attack, once per day fought.
        if (bunker != null_entity && fought > 0)
        {
            std::vector<int> guns; // ascending unit id, the combatant contract
            for (const land_combatant& c : atk)
                if (land_combatant_fighting(c))
                    if (const auto uit = w.units.find(c.unit);
                        uit != w.units.end() && unit_land_class(uit->second) == land_class::artillery)
                        guns.push_back(c.supply);
            if (!guns.empty())
            {
                building_component& bk = w.buildings.at(bunker);
                const int lost = std::min(std::max(0, bk.condition_permille),
                                          bunker_shelling_day(guns, params) * fought);
                bk.condition_permille -= lost;
                out.bunker_condition_lost += lost;
            }
        }

        // -------------------------------------------------------------------
        // 3. PER-UNIT HITS, then RETREATS
        // -------------------------------------------------------------------
        // Men and readiness land on the units as the batch fought them, so a
        // battle weakens units while it runs — which is what makes a mid-fight
        // withdrawal a real decision.
        int64_t men_a = 0, men_d = 0; // BL-1750: personnel, for the day record
        const int lost_a = write_back(w, atk, &men_a);
        const int lost_d = write_back(w, def, &men_d);
        out.losses += lost_a + lost_d;

        // BL-1749 (MILITARY.md § Battles, "Sub-units", the day's record): every unit's
        // sub-units and each side's readiness as the day's damage left them, before the
        // day's retreats - what the battle viewer draws for this day.
        if (fought > 0 || left != withdrawing_side::none)
        {
            battle_day_record day;
            day.attacker_readiness = side_readiness(atk);
            day.defender_readiness = side_readiness(def);
            day.entrenched         = (fought > 0 && dug_in_today) ? 1u : 0u; // BL-1750
            // The men the player counts (the viewer's header sums the same), not the
            // reference men sentiment weighs: a 1000-man unit's 588 riflemen read 588.
            const auto add = [](int32_t prior, int64_t today) {
                return static_cast<int32_t>(std::min<int64_t>(int64_t{prior} + today, std::numeric_limits<int32_t>::max()));
            };
            day.attacker_lost      = add(b.days.empty() ? 0 : b.days.back().attacker_lost, men_a);
            day.defender_lost      = add(b.days.empty() ? 0 : b.days.back().defender_lost, men_d);
            for (const auto& [side, tag] : { std::pair{ &atk, uint8_t{0} }, std::pair{ &def, uint8_t{1} } })
                for (const land_combatant& c : *side)
                    if (!c.subs.empty() && day.units.size() < k_battle_day_max_units)
                        day.units.push_back({ c.unit, tag, c.subs });
            if (b.days.size() < k_battle_day_max_days) // the v103 reader's bounds, kept by the writer
                b.days.push_back(std::move(day));
        }
        // A spent unit leaves the fight one tile away from its enemies; a side that
        // withdrew leaves whole. A cornered one - spent with no tile to step to - stays
        // and fights on until it has no men (Ben, 2026-12-31).
        retreat_side(w, b.attacker_units, b.attacker, b.province,
                     left == withdrawing_side::attacker, params, &reg.military(), &out.advancing);
        retreat_side(w, b.defender_units, b.defender, b.province,
                     left == withdrawing_side::defender, params, &reg.military(), &out.advancing);
        // THE WAY OUT CLOSED TODAY: a side broke on units that had ground to fall back to
        // this morning and have none now (another battle's move took it). They are cornered,
        // so the fight is not over.
        if (left == withdrawing_side::none)
        {
            const auto stands = [&](const std::vector<entity_id>& units) {
                for (const entity_id uid : units)
                    if (const auto it = w.units.find(uid); it != w.units.end() && it->second.count > 0)
                        return true;
                return false;
            };
            if ((b.state.end == campaign_battle_end::attacker_broken && stands(b.attacker_units))
                || (b.state.end == campaign_battle_end::defender_broken && stands(b.defender_units)))
                b.state.end = campaign_battle_end::in_progress;
        }
        // BL-1458 (RELATIONS.md § Who emits): force_used, the side that lost
        // men toward the other, magnitude the men lost. Queued, folded at the
        // next tick's fold.
        note_battle_losses(w, b.attacker, b.defender, lost_a, lost_d);

        // The strength reading follows the units STILL IN the fight, so the next
        // withdrawal price and phase are read against the force that is there, not
        // against the spent units that just left it. A concluded battle keeps the
        // reading its last round ended on — that is what decided its field.
        if (b.state.end == campaign_battle_end::in_progress)
        {
            b.state.attacker_strength_permille = side_readiness(build_combatants(w, b.attacker_units));
            b.state.defender_strength_permille = side_readiness(build_combatants(w, b.defender_units));
        }

        if (b.state.end != campaign_battle_end::in_progress)
        {
            ++out.concluded;
            // BL-1453: the battle is over - every unit in it leaves carrying nothing.
            for (const auto* side : {&b.attacker_units, &b.defender_units})
                for (const entity_id uid : *side)
                    if (const auto it = w.units.find(uid); it != w.units.end())
                    {
                        it->second.battle_ready_carry = 0;
                        it->second.battle_hp_carry    = 0;
                    }
        }

        // BL-1453 (cold review): the phase YESTERDAY, read off the round records the
        // way `read_battle_phase` reads today (wavering, a crisis swing of 150, the
        // opening day, committed), so a dispatch is newsworthy only on a change.
        const auto phase_after_round = [&](int k) { // k: 0-based round index
            const campaign_battle_round& r = b.state.rounds[static_cast<std::size_t>(k)];
            if (r.attacker_strength_permille <= params.wavering_readiness
                || r.defender_strength_permille <= params.wavering_readiness)
                return battle_phase::wavering;
            const int pa = k > 0 ? b.state.rounds[static_cast<std::size_t>(k - 1)].attacker_strength_permille : 1000;
            const int pd = k > 0 ? b.state.rounds[static_cast<std::size_t>(k - 1)].defender_strength_permille : 1000;
            if (std::max(pa - r.attacker_strength_permille, pd - r.defender_strength_permille) >= 150)
                return battle_phase::crisis;
            return (k + 1 <= std::max(1, params.rounds_per_day)) ? battle_phase::opening
                                                                 : battle_phase::committed;
        };

        // -------------------------------------------------------------------
        // 3b. THE DISPATCH RECORD (BL-468 / BL-469)
        // -------------------------------------------------------------------
        // Emitted HERE, before the retire pass below erases a concluded battle.
        // That ordering is the whole reason this is a report rather than a read:
        // the aftermath line — who held the field and what it cost — is the one a
        // player most needs, and it describes a record that no longer exists by
        // the time any surface runs.
        //
        // Nothing here consumes a draw. The text is a pure function of this record
        // plus the battle's own stream seed, so the dispatch layer cannot move the
        // simulation however it is written.
        if (fought > 0 || b.state.end != campaign_battle_end::in_progress || lost_a || lost_d)
        {
            const int swing_a = b.state.attacker_strength_permille - before_a;
            const int swing_d = b.state.defender_strength_permille - before_d;

            battle_dispatch d;
            d.tile     = b.tile;
            d.province = b.province;
            d.attacker = b.attacker;
            d.defender = b.defender;
            d.phase    = read_battle_phase(b, swing_a, swing_d, params);
            // Newsworthy: the opening day, the end, or a phase unlike yesterday's.
            const int n = static_cast<int>(b.state.rounds.size());
            d.newsworthy = rounds_before == 0 || b.state.end != campaign_battle_end::in_progress
                        || fought <= 0 || n - fought - 1 < 0
                        || phase_after_round(n - 1) != phase_after_round(n - fought - 1);
            d.rounds_fought    = b.state.rounds_fought;
            d.rounds_this_tick = fought;
            d.attacker_strength_permille = b.state.attacker_strength_permille;
            d.defender_strength_permille = b.state.defender_strength_permille;
            d.attacker_swing_permille = swing_a;
            d.defender_swing_permille = swing_d;
            d.attacker_men_lost = lost_a;
            d.defender_men_lost = lost_d;
            d.end               = b.state.end;
            d.stream_seed       = b.state.stream_seed;
            if (b.state.end != campaign_battle_end::in_progress)
                d.days = b.days; // BL-1749: a concluded battle's record reaches the viewer
            if (b.state.end == campaign_battle_end::attacker_withdrew)
                d.withdrew = withdrawing_side::attacker;
            else if (b.state.end == campaign_battle_end::defender_withdrew)
                d.withdrew = withdrawing_side::defender;
            // WHO HOLDS THE FIELD: the resolver's own rule, read through
            // campaign_battle_result so the dispatch and the resolver cannot
            // disagree about who won.
            if (b.state.end != campaign_battle_end::in_progress)
                d.field_held_by = campaign_battle_result(b.state).result == battle_result::attacker_victory
                                      ? b.attacker : b.defender;

            // BL-569 (province holder): a DECISIVE close moves the holder to
            // whoever field_held_by already names — every ending except
            // stalemate (which nothing produces since 2026-10-29; a loaded
            // pre-ruling one is still left alone), mirroring MILITARY.md. Reuses
            // `province_partition::find` (province.hpp) to translate the
            // province id into `province_holder`'s positional index; a world
            // whose holder vector was never seeded (empty, or a fixture that
            // skipped generation) is left untouched rather than indexed
            // out of bounds.
            if (b.state.end != campaign_battle_end::in_progress
                && b.state.end != campaign_battle_end::stalemate)
            {
                // A battle is one tile now (Ben, 2026-10-27): the holder moves only
                // when the beaten side has NO unit left standing anywhere in the
                // province. Winning one tile against a nation with other stacks in
                // the province takes the tile, not the province.
                const entity_id loser = (d.field_held_by == b.attacker) ? b.defender : b.attacker;
                bool loser_remains = false;
                for (const auto& [uid, u] : w.units) // a pure any-of: walk order cannot reach it
                    if (u.owner == loser && u.count > 0
                        && w.provinces.province_of(u.position) == b.province)
                    {
                        loser_remains = true;
                        break;
                    }
                if (const province* pr = w.provinces.find(b.province); pr != nullptr && !loser_remains)
                {
                    const auto idx = static_cast<std::size_t>(pr - w.provinces.provinces.data());
                    if (idx < w.province_holder.size())
                        w.province_holder[idx] = d.field_held_by;
                }

                // MORALE ON THE RESULT (MILITARY.md § Land — the unit's stats): the
                // field's holders gain, the units the other side still has in the
                // fight lose. Units that retreated already paid their loss.
                const bool atk_won = (d.field_held_by == b.attacker);
                move_morale(w, atk_won ? b.attacker_units : b.defender_units,  params.morale_win);
                move_morale(w, atk_won ? b.defender_units : b.attacker_units, -params.morale_loss);

                // THE ADVANCE (Ben, 2026-10-27): when the attacker holds the field, the
                // stack whose march made the attack steps onto the defended tile — the
                // units of it still in the fight and standing. Joined stacks stay where
                // they stood. Never onto a tile another nation still holds.
                // THE ADVANCE IS A MARCH (Ben, 2026-11-25; MILITARY.md § Battles, "The
                // field"): the stack is given the one hop as an ordinary order, walked at
                // its class's pace from tomorrow (`battle_tick::advancing` holds it out of
                // today's march), and the march rules - occupation on entry, a stack that
                // steps there first - apply to it. A unit in the surf of a contested
                // landing (BL-1531) still comes ashore at once: it stands on its ship's
                // water tile, and its step is the landing, not a march.
                if (atk_won && !b.attacking_units.empty())
                {
                    // A PUSH KEEPS ITS LINE (Ben, 2026-11-27; MILITARY.md § Fronts): a unit
                    // assigned to a front advances only onto supported ground - the tile
                    // touching at least 2 its nation controls - as its push targets only
                    // such ground. Otherwise it holds the field from where it stood. A unit
                    // on a hand march advances as before.
                    const bool supported = push_tile_supported(w, b.attacker, b.tile);
                    bool foreign = false;
                    // A unit walking a retreat off the tile does not hold it (Ben, 2026-11-27):
                    // the advance is ordered, and its march waits for the tile to clear.
                    for (const auto& [uid, u] : w.units) // a test, so the walk order cannot matter
                        foreign = foreign || (u.count > 0 && u.position == b.tile && u.owner != b.attacker
                                              && !u.order.retreat && u.order.leaving != b.tile);
                    if (!foreign)
                        for (const entity_id uid : b.attacking_units)
                        {
                            if (std::find(b.attacker_units.begin(), b.attacker_units.end(), uid)
                                == b.attacker_units.end())
                                continue; // it retreated: it is not the one who took the tile
                            const auto it = w.units.find(uid);
                            if (it == w.units.end() || it->second.count <= 0)
                                continue;
                            if (!supported && it->second.front != null_entity)
                                continue; // a front unit holds short of unsupported ground
                            // BL-1455: never onto ground the unit's class cannot enter (its
                            // march refused such a tile, so this guards a road lost mid-fight).
                            if (const auto tt = w.tiles.find(b.tile); tt != w.tiles.end()
                                && terrain_class_effects_for_type(reg.military(), it->second.type,
                                                                  tt->second).walled)
                                continue;
                            if (it->second.landing_ship == null_entity
                                && it->second.position != b.tile && it->second.position != null_entity)
                            {
                                movement_order mo;
                                mo.dest       = b.tile;
                                mo.path       = { it->second.position, b.tile };
                                mo.next_index = 1;
                                mo.progress   = 0.0f;
                                it->second.order = std::move(mo);
                                out.advancing.push_back(uid);
                                continue;
                            }
                            it->second.position       = b.tile;
                            it->second.order          = movement_order{};
                            it->second.tile_since_day = tick; // BL-1453: it advanced today
                            it->second.landing_ship   = null_entity; // BL-1531: ashore
                            // BL-1502 (MILITARY.md § Occupation): the won tile is occupied.
                            (void)occupy_on_entry(w, it->second.owner, it->second.type, b.tile,
                                                  occupation_batch);
                        }
                }
            }

            out.dispatches.push_back(d);
        }
    }

    if (occupation_batch)
        reanchor_fronts(w); // BL-1502: the won tiles moved the fronts

    // -----------------------------------------------------------------------
    // 4. RETIRE
    // -----------------------------------------------------------------------
    // The trace is discarded with the record: it is retained only for the span
    // of the fight, so nothing but the record itself ever crosses a tick
    // boundary. Zero-count units are NOT disbanded here — the one orphan cleanup
    // (`disband_orphaned_units`) does it, run by the daily military pass straight
    // after this one (BL-1445: the same day), and a second disband mechanism is
    // exactly what BL-467's aftermath note rules out.
    w.battles.erase(
        std::remove_if(w.battles.begin(), w.battles.end(),
                       [](const active_battle& b) {
                           return b.state.end != campaign_battle_end::in_progress;
                       }),
        w.battles.end());

    // RECOVERY (BL-1421) is not a step of this pass: the daily military pass calls
    // `recover_out_of_contact` after the day's march (Ben, 2026-10-28: daily).

    return out;
}
