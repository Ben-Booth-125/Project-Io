#pragma once

// ---------------------------------------------------------------------------
// BL-1463 — recruits (MILITARY.md § Recruits, Ben 2026-10-30)
// ---------------------------------------------------------------------------
// SOLDIERS ARE RECRUITS, AND BASES MAKE THEM. Each quarter every completed, running
// `military_base` makes `land_per_base` LAND recruits and every `airbase`
// `air_per_base` AIR recruits (economy.military.recruits, recruit_params.hpp). There is
// no other source. The tick is a month (BL-1642): each month grants its share of the
// quarter's rate (`quarter_count_this_tick`), so three months make the rate exactly.
//
//   * FROM THE WHOLE NATION (Ben, 2026-12-20). A month's recruits are taken from every
//     population centre on the nation's ground on its home body, each giving in proportion
//     to its heads (whole heads, the odd ones to the largest remainders, ties to the lowest
//     id). A head comes off the centre's thousands through its carry
//     (`population_centre_component::recruit_heads_taken`), so the count is exact.
//   * ONE POOL PER THEATRE PER NATION, the base's OWNER's (`owner_nation_of`), wherever
//     the base stands (`nation_component::land_recruits` / `air_recruits`).
//   * THE LIMIT IS A SHARE OF THE PEOPLE (Ben, 2026-12-20), not of what the bases make:
//     a theatre's men serving and recruits waiting together hold at most its authored share
//     (`land_share_permille`...) of the nation's total - the people in its towns and every
//     man it has under arms. At the limit its bases make none. It stops intake only: a
//     nation over it is never cut, and recruits no more until its losses or its growth make
//     room. Drawing moves a man from the towns to the pool, so it never moves the limit.
//   * A HIRE SPENDS ITS MEN (`hire_unit_recruits`, a land unit's `hire_batch_manpower`)
//     or ITS CREW (`wing_crew`); the seam refuses a hire the pool cannot fill before any
//     money moves (`rejected_no_recruits`).
//   * LOSSES REFILL FROM THE POOL, PAID IN LOGISTIC POINTS. A land unit below its
//     establishment plans to draw what it lacks from its nation's land pool (ascending
//     unit id, while the pool lasts: `plan_recruit_refills`). The plan's recruits x
//     `lp_per_recruit` join the unit's supply request (`collect_supply_claims`), paid at
//     its haul (the nearest road within 6 tiles, BL-1843) exactly as its supply is; the unit receives its
//     planned recruits x the share it was granted (`apply_recruit_refills`). Past the
//     6-tile reach the share is 0 and nothing refills.
//   * PORTS MAKE SEA RECRUITS (Ben, 2026-11-02). Every completed, running `port` makes
//     `sea_per_port` SEA recruits a quarter, from the nation's centres exactly as a
//     base does, into the nation's one sea pool (`nation_component::sea_recruits`),
//     under its own share of the people. Nothing spends the sea pool until ships
//     are raised: no hire, no refill and no refund touches it, so it fills and stops.
//
// DETERMINISM. Nations, bases, centres and units are walked in ascending id; all of it is
// integer arithmetic save the LP need, which is the resolver's own float path. No RNG.
// HEADLESS. Pure world layer: no SDL, no Lua.
// ---------------------------------------------------------------------------

#include "components.hpp" // resource_count, unit_component

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct world;
struct lp_tick;
struct population_centre_component;
struct muster_order;
class recipe_registry;

/// The three theatres a pool belongs to.
enum class recruit_theatre : uint8_t
{
    land = 0, ///< military_base -> land_recruits
    air  = 1, ///< airbase       -> air_recruits
    sea  = 2, ///< port          -> sea_recruits (Ben, 2026-11-02); `hire_ship` spends it
};

/// The land recruits a hire of land roster row @p row spends: its men at muster.
int hire_unit_recruits(uint16_t row);

/// The air recruits a hire of air roster row @p row spends: its class's crew. 0 for an
/// unknown row (the seam refuses it on its own check first).
int wing_crew(const recipe_registry& reg, uint16_t row);

/// @p nation's pool in @p t (0 for no such nation).
int recruit_pool(const world& w, entity_id nation, recruit_theatre t);

/// The recruits @p nation's running bases of theatre @p t make a quarter at the authored
/// rate.
int recruit_quarter_output(const world& w, const recipe_registry& reg, entity_id nation,
                           recruit_theatre t);

/// The heads in the towns @p nation recruits from: the live centres on its own ground, on its
/// home body.
int64_t nation_people_heads(const world& w, entity_id nation);

/// The men @p nation has serving in theatre @p t, its pool apart: land units standing and
/// mustering, or the crews of its wings (less those a damaged wing has lost) or ships.
int64_t recruits_serving(const world& w, const recipe_registry& reg, entity_id nation, recruit_theatre t);

/// The most the pool takes in: theatre @p t's share of the nation's total (its towns' people,
/// its pools and every man serving) less the men of @p t serving. 0 when they already fill it.
int recruit_cap(const world& w, const recipe_registry& reg, entity_id nation, recruit_theatre t);

// --- Conscripts (Ben, 2026-12-29; MILITARY.md § Conscripts) -----------------------------------

/// Is @p nation a party to an open war, on either side?
bool nation_at_war(const world& w, entity_id nation);

/// The most conscript units @p nation may have standing: a whole unit for each 1000 of the authored
/// share of its people (its towns' and its conscripts' own men), at most the authored maximum.
int conscript_limit(const world& w, const recipe_registry& reg, entity_id nation);

/// The conscript units @p nation has, ashore or aboard.
int conscripts_serving(const world& w, entity_id nation);

/// The conscript units @p nation has called up that do not stand yet (Ben, 2026-12-31).
int conscripts_mustering(const world& w, entity_id nation);

/// Those serving and those mustering: what counts against the limit.
int conscripts_called(const world& w, entity_id nation);

/// What its conscripts fight at, in thousandths of a regular rifle unit: the authored base and
/// a step for each of the three training techs it holds; at most 1000.
int conscript_quality_permille(const world& w, const recipe_registry& reg, entity_id nation);

/// The land roster row a conscript unit is, or 0xFFFF when the table has none: the rifle unit.
uint16_t conscript_row();

/// One province's part of a call-up.
struct conscript_share
{
    uint32_t  province = 0;
    entity_id tile     = null_entity; ///< The town they muster at: the province's largest.
    int       units    = 0;
};

/// The goods one conscript unit is raised with: a full load of food, ammunition and kit.
std::array<float, resource_count> conscript_fill_goods(const world& w, const recipe_registry& reg, entity_id nation);

/// The whole units the nation's capital SHQ holds those goods for (Ben, 2026-12-31); 0 with no SHQ.
int conscripts_supplied(const world& w, const recipe_registry& reg, entity_id nation);

/// The units a call-up would raise now, province by province (ascending id), each in proportion to
/// the people of its towns. Never more than `conscripts_supplied`. A province with another nation's unit on its town gives none.
/// @p most caps the units (0 = no cap).
std::vector<conscript_share> conscript_plan(const world& w, const recipe_registry& reg, entity_id nation, int most = 0);

/// Call up the plan: the men leave each province's towns and their goods the capital's SHQ today, and
/// the units stand at its largest town, fully supplied, `conscript_muster_days` later. Returns the units raised.
/// @p most caps them (0 = no cap).
int raise_conscripts(world& w, const recipe_registry& reg, entity_id nation, int most = 0);

/// A fresh conscript unit of @p nation, less its place: what one would eat is read off it.
unit_component conscript_unit(entity_id nation);

/// Send every conscript unit @p nation has ashore home: the units disband and their living men return
/// to its towns. Returns the units sent (Ben, 2026-12-31).
int send_conscripts_home(world& w, const recipe_registry& reg, entity_id nation);

/// The day's conscripts: a call-up comes a day nearer and stands when done, research reaches those standing, and those of an unseated nation at peace go home (a seat disbands its own),
/// their living men back to its towns. Returns the units sent home.
int run_conscripts_day(world& w, const recipe_registry& reg);

/// What a seat's capital SHQ holds on top of its targets for the conscripts it may raise: the first
/// food and kit of those not yet raised, and for all of them one load of ammunition and the authored
/// months of food and kit.
std::array<float, resource_count> conscript_reserve_goods(const world& w, const recipe_registry& reg, entity_id nation);

/// The heads @p p can still give: its population in heads less its carry; 0 once razed.
int64_t centre_heads_available(const population_centre_component& p);

/// The words a refused hire shows: "Needs 400 recruits; the pool holds 120".
std::string recruit_shortfall_text(int need, int held);

/// One nation's quarter, as `run_recruitment` made it.
struct recruitment_row
{
    entity_id nation     = null_entity;
    int       land_made  = 0; ///< land recruits into the pool this quarter
    int       air_made   = 0; ///< air recruits into the pool this quarter
    int       land_short = 0; ///< land recruits the bases' rate asked that the towns could not give
    int       air_short  = 0;
    int       sea_made   = 0; ///< sea recruits into the pool this quarter (ports)
    int       sea_short  = 0;
};

struct recruitment_tick
{
    std::vector<recruitment_row> nations; ///< ascending nation id, every nation with a running base or port
    int64_t heads_taken = 0;              ///< heads taken from population centres, world-wide
    int     centres_lost_thousand = 0;    ///< times a centre's population fell by one (thousand)
};

/// The quarter's recruitment (see the file comment). Run once per economy tick.
recruitment_tick run_recruitment(world& w, const recipe_registry& reg);

/// One land unit's refill this quarter: what it lacks, as far as its pool reaches.
struct recruit_refill
{
    entity_id unit    = null_entity;
    entity_id nation  = null_entity;
    int       planned = 0; ///< recruits it would draw at a whole share
};

struct lp_route_cache;

/// The quarter's refill plan: every living land unit of a nation below its establishment,
/// ascending unit id, each planned min(what it lacks, what its nation's land pool has
/// left after the units before it, and - BL-1423 - the men its nation's shelves hold the
/// equipment for after the units before it). Units planning nothing are left out.
///
/// BL-1843 (LP cost model; MILITARY.md § Land: "receives the whole recruits its granted
/// share pays for, each with his equipment"): THE PURSE ROOM IS PLANNED AS THE BILL SPENDS
/// IT. Walking every unit in ascending id - the bill's own order - each unit's supplies'
/// haul is set aside first, then each recruit planned takes his kit (at the highest posted
/// price) AND his haul (`refill_haul_weight_per_recruit` at the unit's quote,
/// `lp_quote_unit`) together. A unit past its roads is planned on its kit alone; the bill
/// grants it no recruit (share 0).
/// Pure but for the route cache (@p routes, else a local one). Deterministic.
std::vector<recruit_refill> plan_recruit_refills(world& w, const recipe_registry& reg,
                                                 lp_route_cache* routes = nullptr);

/// BL-1843: ONE recruit's refill of @p u as the bill sees it: his quantity (the authored
/// `lp_per_recruit` per reference man, plus his kit's goods) in @p qty_out, and his haul
/// weight (the man at `lp_recruit_haul_weight`, his kit at its goods' weights) returned.
float refill_haul_weight_per_recruit(const world& w, const recipe_registry& reg, const unit_component& u,
                                     float* qty_out = nullptr);

/// BL-1843: what @p per (one recruit's goods) costs @p nation at the highest price its
/// shelves post for each good - the bound a refill plans and buys against.
float refill_kit_cost(const world& w, entity_id nation, const std::array<float, resource_count>& per);

/// The Logistic Points @p r's plan asks: planned x `lp_per_recruit`.
float recruit_refill_lp_need(const recipe_registry& reg, const recruit_refill& r);

// ---- BL-1423: a refill draws EQUIPMENT as well as men -----------------------------
// MILITARY.md § Land — equipment, refit and manpower: "a wounded unit regains HP by
// drawing equipment off the shelf and men from its nation's recruit pool. A unit whose
// kit cannot be bought, or whose pool is empty, stays wounded." HP is men (`count`
// against `establishment`), so each man regained is one recruit AND one man's share of
// what the unit was raised with: its recorded design's kit goods plus its row's gated
// hire goods (each gated axis at the candidate a hire would take, `hire_axis_cost`), over the
// `hire_batch_manpower` men a hire raises. Bought off the nation's shelves at the posted
// price, from its purse room, as a hire buys. CONSERVATION: the men a unit regains equal
// the recruits its pool gives, and the goods drawn equal those men x the per-man basket.

/// The goods ONE man of @p u is refilled with (see above). All zero for an unknown row.
std::array<float, resource_count> refill_goods_per_man(const world& w, const unit_component& u);

/// The goods a refill drew this quarter, for the report and the conservation harness.
struct refit_tally
{
    int men = 0;            ///< men regained world-wide (== recruits drawn from the land pools)
    int short_of_goods = 0; ///< recruits granted that stayed in the pool for want of kit
    std::array<float, resource_count> goods{}; ///< goods bought off the shelves, per resource
};

/// Deliver @p plan at the shares @p lp granted: each unit receives the WHOLE recruits the
/// resolver granted it (`lp_supply_row::recruits_delivered`, floor(planned x share /
/// 1000)), taken from its pool, AS FAR AS ITS EQUIPMENT CAN BE BOUGHT (BL-1423): the men
/// it regains are bounded by what its nation's shelves and purse room supply of
/// `refill_goods_per_man`, and those goods are bought. A recruit with no kit stays in
/// the pool. Returns the recruits delivered (men regained) world-wide; @p tally, when
/// given, receives the men and goods.
int apply_recruit_refills(world& w, const std::vector<recruit_refill>& plan, const lp_tick& lp,
                          refit_tally* tally = nullptr);

// ---- Wings refill too (Ben, 2026-10-31) ---------------------------------------
// A wing below full HP draws AIR recruits from its nation's air pool, paid in Logistic
// Points at its paying road (its airbase's tile, the nearest road within 6 tiles, BL-1843) as a
// land refill is, none past the 6-tile reach. HP maps to crew by the class's crew table:
// each recruit restores k_wing_hp_full / crew of HP, so a wing missing a share s of its
// HP plans ceil(s x crew) recruits - never 0 while it is below full, so a wing can always
// come back whole - and the last of them tops it up exactly to full.

/// One wing's refill this quarter.
struct wing_refill
{
    entity_id wing    = null_entity;
    entity_id nation  = null_entity;
    entity_id tile    = null_entity; ///< its airbase's tile, where the request is routed from
    int       planned = 0;           ///< air recruits it would draw at a whole share
    int       lacks   = 0;           ///< ceil(missing HP share x crew): the recruits that make it whole
};

/// The quarter's wing refill plan: every flying (mustered), living wing of a nation below
/// full HP whose airbase stands, ascending wing id, each planned min(ceil(missing HP share
/// x crew), what its nation's air pool has left after the wings before it). Pure.
std::vector<wing_refill> plan_wing_refills(const world& w, const recipe_registry& reg);

/// BL-1551 / BL-1843: the goods ONE air recruit of @p wg brings - its class's kit and hire
/// goods over the class's crew. All zero for an unknown type or a crew of 0.
std::array<float, resource_count> wing_refill_goods_per_recruit(const recipe_registry& reg, const air_wing& wg);

/// Deliver @p plan at what @p lp granted, in whole recruits: a wing receiving d of its
/// planned p regains d x full / crew HP, or exactly to full when d makes it whole; its air pool
/// gives d. Returns the air recruits delivered world-wide.
int apply_wing_refills(world& w, const recipe_registry& reg, const std::vector<wing_refill>& plan,
                       const lp_tick& lp);

// ---- A dropped muster refunds its men (Ben, 2026-10-31) -------------------------

/// A muster order dropped unraised (its base lost, demolished or decommissioned) returns
/// the recruits its hire spent to its nation's land pool. Uncapped by the pool's cap - a
/// refund never discards - and bounded only by the save's pool ceiling. Credits are not
/// refunded. Returns the recruits returned.
int refund_muster_recruits(world& w, const muster_order& m);
