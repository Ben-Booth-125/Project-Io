#pragma once

#include "world.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

struct military_capability_params; // recipe_registry.hpp (BL-1455: the load-time step-off's walls)

// ---------------------------------------------------------------------------
// World snapshot -- the flat-binary save (BL-536)
// ---------------------------------------------------------------------------
// The whole-world serialiser BL-107 has been blocked on since 2026-07-05, where
// it is named as "a WORLD-SNAPSHOT flat-binary serialiser... no backlog item
// exists for it yet". This is that serialiser, and the magic + version header
// below is BL-107's design realised on the stream it was always about.
//
// It is the FOURTH stream in the project and the first that covers the world
// rather than one slice of it. The other three -- `history_log` (IOHL),
// `order_book` (IOOB) and `procurement` (IOPC) -- established the convention
// this follows: magic first, version second, and a mismatch REJECTED rather
// than reinterpreted as a changed struct layout.
//
// WHAT IS IN THE STREAM, in three buckets, because the second is the one that
// bites (docs/development/backlog.json BL-536):
//
//   1. SERIALISED -- every authoritative container on `world`, plus the
//      well-known entities, the belt, and every id counter INCLUDING the
//      allocator cursor (world::next_entity_id).
//   2. REBUILT, never read -- `body_tile_index`, `astar_cost_cache`,
//      `logistics_flood_fields`, `leg_flood_fields`, `leg_path_cache`, `body_port_tiles`
//      (BL-1186), `body_reach_cost`, `lp_anchor_fields`,
//      `body_market_index` and its two stamps, plus
//      `ai_decisions` and `current_day_tick`. Pure functions of what bucket 1
//      holds; writing them would only create a second thing to keep in
//      agreement. `clear_derived_state` is what a load calls.
//   3. NOT HERE -- the app-layer envelope (sim tick, world_params, the
//      generation report, the app histories, the ui_state slice). That lives
//      in `src/core/save_game.{hpp,cpp}`, deliberately: `world/*` stays SDL-
//      and UI-free, so the headless harness can exercise this half alone.
//
// The history log and the province partition are written by EMBEDDING the
// existing `write_history_log` / `read_history_log` pair whole, nested magic
// and all, rather than by re-writing their records here. Reuse over a second
// definition of intricate bytes (NR-512).
// ---------------------------------------------------------------------------

/// Leading magic identifying a world snapshot: the bytes 'I','O','S','V'.
/// `read_world_snapshot` rejects any stream not starting with exactly this,
/// rather than guessing at a layout (BL-107).
inline constexpr uint32_t world_save_magic =
    (uint32_t('I')) | (uint32_t('O') << 8) | (uint32_t('S') << 16) | (uint32_t('V') << 24);

/// Format version. BUMP THIS on any change to what is written or in what order
/// -- an added field, a reordered one, a widened enum, a change to
/// `resource_count`. `read_world_snapshot` rejects a mismatch rather than
/// attempting to reinterpret a differently-shaped record.
///
/// Broader versioning (migration, forward compatibility) stays deferred until
/// the data model stabilises, per docs/tech/TECH_FOUNDATIONS.md. For the
/// prototype, rejection IS the migration story.
///
/// Bumped to 2 by BL-546: `corp_reputation` (one float per pair) was replaced
/// in place by `sentiment` (two floats per pair, Access and Trust). A v1
/// snapshot's records are half the width, so every field after them would be
/// misread — which is exactly the case strict version equality exists for.
///
/// Bumped to 3 by Sprint N3 T2: `world::nation_budgets` (the persistent
/// per-nation weight map the national budget pass spends by) is written as a
/// new section directly after `nations`. A v2 stream has no such section, so
/// its `tile_to_nation` count would be read as the map's count and everything
/// after it misaligned; a v2 stream is therefore refused WHOLE, destination
/// untouched (that is the existing rejection contract, not a new one).
///
/// Bumped to 4 by BL-569 (province holder): `world::province_holder` (one
/// entity_id per province, positionally aligned with `provinces.provinces`)
/// is written as a new TRAILING section, directly after the embedded history
/// log + province partition stream (itself the previous last section). A v3
/// stream simply ends where this one continues, so it is refused whole on the
/// same strict-equality contract as every prior bump — there is no partial
/// read of a v3 stream as a v4 with an empty holder vector.
///
/// Bumped to 5 by BL-570 (condition_subject::province_held): NOT a new
/// trailing section this time — `condition` (condition_set.hpp) is a
/// FIXED-SIZE record embedded inside every law and every corp's embargo
/// condition_set (w_condition/r_condition), and it gained a new field
/// (`c.province`), so every condition record written by v4 is one field short
/// of a v5 record. A v4 stream is refused whole, on the same strict-equality
/// contract as every prior bump — reinterpreting it would misread whatever
/// bytes follow the first law's condition as that condition's province id.
///
/// Bumped to 6 by BL-571 (nation garrisons), landing the same Batch Delivery
/// wave as BL-570 above: `nation_component::capital_tile` (one entity_id) is
/// a new field IN THE MIDDLE of the existing per-nation record
/// (`w_nation`/`r_nation`), not a trailing section — every nation record
/// written before this item is one `w_id` short, so a v5 stream reads
/// misaligned from the first nation onward rather than merely truncated. The
/// same strict-equality contract refuses it whole. (BL-570 and BL-571 each
/// independently bumped to 5 in their own worktrees; integrating both landed
/// two new fields, so the version needed two bumps, not one — v5 exists only
/// as the intermediate BL-570-alone shape and was never itself released.)
///
/// Bumped to 7 by BL-572 (contract offers): `world::mercenary_offers` (open
/// mercenary-contract offers, one `mercenary_offer` record each) and
/// `world::next_offer_id` (its allocator cursor) are written as a new TRAILING
/// section, directly after `province_holder` (itself the previous last
/// section) — the same shape BL-569 used to add `province_holder` onto v3. A
/// v6 stream simply ends where this one continues, so it is refused whole on
/// the same strict-equality contract as every prior bump.
///
/// Bumped to 8 by BL-573 (contract record and verbs): `world::mercenary_contracts`
/// (accepted mercenary contracts, one `mercenary_contract` record each, fixed
/// at `mercenary_contract_max_units` committed-unit slots) and
/// `world::next_contract_id` (its allocator cursor) are written as a new
/// TRAILING section, directly after `mercenary_offers` (itself the previous
/// last section) — the same shape v7 used to add `mercenary_offers` onto v6.
/// A v7 stream simply ends where this one continues, so it is refused whole
/// on the same strict-equality contract as every prior bump.
///
/// Bumped to 9 by BL-585 (ancient goods append): four new `resource_type`
/// values (`ceramics`, `dressed_stone`, `planks`, `tools`) widen
/// `resource_count` 38 -> 42, which widens the length of EVERY per-resource
/// `std::array<T, resource_count>` in the stream (stockpiles, prices, tile
/// deposits, ...) rather than adding a trailing section — a structural
/// change, not an additive one. `max_resource` (this file's enum-ceiling
/// block) derives from `resource_count` automatically, so `r_enum` widens
/// with it; nothing else needs touching. A v8 stream's arrays are the wrong
/// length for a v9 reader, so it is refused whole on the same strict-equality
/// contract as every prior bump — there is no migration to write.
///
/// Bumped to 10 by BL-586 slice 2 (hides/fibre/leather/cloth/rigging): five
/// more new `resource_type` values widen `resource_count` 42 -> 47, the same
/// structural class of move as the v8 -> v9 bump above — every per-resource
/// array in the stream widens, not a trailing section. A v9 stream's arrays
/// are the wrong length for a v10 reader, so it is refused whole on the same
/// strict-equality contract as every prior bump.
///
/// Bumped to 11 by BL-612 (urban ground stamped): `world::land_use` (sparse
/// per-tile `land_use_component`, seeded at generation with the urban
/// footprints under population centres) is written as a new section directly
/// after `population_centre_name`. A v10 stream has no such section, so the
/// bytes where it would sit would be read as the nation store's count and
/// everything after it misaligned; a v10 stream is therefore refused whole,
/// destination untouched — the existing rejection contract.
///
/// Bumped to 12 by BL-611 (province centre anchor), landing the same wave as
/// BL-612 above (v11 exists only as the BL-612-alone shape, the BL-570/BL-571
/// precedent): `population_centre_component::province_anchor` is a new field
/// IN THE MIDDLE of the per-centre record (`w_popcentre`/`r_popcentre`), so
/// every centre record written before it is one field short and a v11 stream
/// reads misaligned from the first centre onward. Refused whole, same
/// strict-equality contract as every prior bump.
///
/// Bumped to 13 by BL-613 (qualification fraction): the nation record
/// (`w_nation` / `r_nation`) gains `nation_component::qualification` — one
/// float after `capital_tile`, in declaration order. A v12 stream simply
/// predates the field and has nowhere to source it from, so it is refused
/// whole on the same strict-equality contract as every prior bump. The reader
/// additionally refuses a non-finite or out-of-[0, 1] value: the writer
/// cannot have produced one, so the stream is corrupt rather than odd.
///
/// Bumped to 14 by BL-614 (wage competition): the building record
/// (`w_building` / `r_building`) gains `building_component::wage_bid` — one
/// float in declaration order, between `ai_cooldown` and
/// `recipe_switch_cooldown`. A v13 stream's building records are one f32 short, a MID-RECORD
/// gap, so it is refused whole on the same strict-equality contract as every
/// prior bump. The reader additionally refuses a non-finite or negative
/// value — the writer cannot have produced one.
/// (BL-613/BL-614 were authored as v11/v12 on their own branch and renumbered
/// to v13/v14 at the wave-1 integration, where BL-612/BL-611 held 11/12.)
///
/// Bumped to 15 by BL-624 (razed settlement tier): the population-centre
/// record (`w_popcentre` / `r_popcentre`) gains
/// `population_centre_component::razed` — one int after `province_anchor`, in
/// declaration order. A v14 stream's centre records are one field short, a
/// MID-RECORD gap, so it is refused whole on the same strict-equality
/// contract as every prior bump. The reader additionally refuses a value
/// other than 0/1 — the writer cannot have produced one.
///
/// Bumped 15 -> 17 by Sprint 20 wave 1, which landed TWO corporation-record
/// changes concurrently from separate worktrees. They are stacked here rather
/// than renumbered, because the constant is a strict-equality gate and never an
/// offset into anything, so intermediate numbers cost nothing:
///
/// **16 — BL-626 (quarterly return).** The corporation record (`w_corp` /
/// `r_corp`) gains `corporation_component::returns` — a count-prefixed run of
/// eleven-field `quarterly_return` records, appended after `produced_ever`, in
/// declaration order. An older stream's corporation records simply END there, so
/// every container written after the corporations reads misaligned from the first
/// one onward. The reader additionally refuses a non-finite figure and a run
/// longer than `k_quarterly_return_retention` — the writer, which trims to that
/// bound every tick, cannot have produced either.
///
/// **17 — BL-631 (ownership class).** The same record gains
/// `corporation_component::ownership_class` — one enum byte immediately after
/// `focus`, in declaration order. That is a MID-RECORD gap, so an older stream's
/// corp records misread every field from `starting_capital` onward. The reader
/// additionally refuses a value past `max_ownership` — the writer cannot have
/// produced one.
///
/// Both are refused whole on the same strict-equality contract as every prior
/// bump. Nothing in `tools/verify` asserts this value as a literal, by design:
/// the checks name it symbolically, which is the only reason the stack above
/// could be resolved at the merge without either slice's assertions breaking.
///
/// Bumped to 18 by BL-641 (building upkeep in goods): the building record
/// (`w_building` / `r_building`) gains
/// `building_component::supply_factor_permille` — one int in declaration order,
/// between `wage_bid` and `recipe_switch_cooldown`. That is a MID-RECORD gap, so
/// a v17 stream's building records misread `recipe_switch_cooldown` and every
/// field after them; refused whole on the same strict-equality contract as every
/// prior bump. The reader additionally refuses a value outside [0, 1000] — the
/// pass that writes it clamps to exactly that range, so the writer cannot have
/// produced one. Claimed through `tools/session/next_save_version.js --claim`
/// (docs/development/save_version_reservations.jsonl).
///
/// Bumped to 19 by BL-685 (exchange record): `world::exchanges` — the ring of
/// realised exchanges the clearing tick appends to (`exchange_record_ring`,
/// components.hpp; docs/economy/MARKETS.md § The exchange record) — is written
/// as a new TRAILING section, directly after `mercenary_contracts` (itself the
/// previous last section). Its wrap cursor and lifetime counter travel with the
/// rows for the same reason the id allocators do: a load that reset `next` to 0
/// would leave `oldest_first` reading the retained history shuffled at the wrap
/// point, and one that reset `total` would under-report a campaign's lifetime
/// trade count. Same shape as the v7/v8 additions, so a v18 stream simply ends
/// where this one continues and is refused whole on the same strict-equality
/// contract as every prior bump. Claimed through
/// `tools/session/next_save_version.js --claim`.
/// Bumped to 21 by BL-708 (power): `resource_type` gains `power` at the enum's
/// tail, so `resource_count` moves 47 -> 48 and EVERY per-resource array in the
/// stream — tile deposits, pools, market supply/demand/price/base_price, every
/// authored basket the reader reconstructs — changes length. That is the same
/// break BL-586's append was (v9 -> v10): a v20 stream's very first tile record
/// is short by one float and every byte after it misreads. Refused whole on the
/// strict-equality contract, exactly as every prior bump; there is no migration
/// and deliberately none, since the pre-bump stream cannot say what a tile's
/// `power` deposit was. Claimed through
/// `tools/session/next_save_version.js --claim`.
/// Bumped to 22 by BL-709 (construction becomes a sector): `resource_type` gains
/// `construction_capacity` at the enum's tail, so `resource_count` moves 48 -> 49
/// and every per-resource array in the stream changes length again — the exact
/// same break the v20 -> v21 append above describes, for the same reason and with
/// the same answer. Refused whole on the strict-equality contract; no migration,
/// and deliberately none. Claimed through
/// `tools/session/next_save_version.js --claim`.
/// Bumped to 23 by BL-644 (space_programme budget line): `budget_priority` gains
/// `space_programme` at the enum's tail, so `priority_count` moves 9 -> 10 and
/// the nation-budget record (`w_nation_budget` / `r_nation_budget`) — whose
/// weight vector is fixed-width, no count — widens by one float. A v22 stream's
/// budget records are each short by one float and every byte after the first
/// misreads; refused whole on the strict-equality contract, exactly as every
/// prior bump. No migration, and deliberately none: a pre-bump stream cannot
/// say what a nation's space weight was, and the scorer re-authors weights on
/// its own cadence anyway. Claimed through
/// `tools/session/next_save_version.js --claim`.
/// Bumped to 25 by BL-1003 (pools per market; v24 is claimed by BL-996 on an
/// unmerged branch, so it is skipped): `corp_body_pools` became
/// `corp_market_pools`, keyed (corp, market) — or (corp, body) on a body with
/// no market. The byte LAYOUT is unchanged (a pair of ids and a stockpile per
/// entry), and that is exactly why the bump is needed: a v23 stream would load
/// its body-keyed pools as orphan body-level pools on bodies that have markets,
/// which nothing would ever list, draw or absorb. Refused whole on the
/// strict-equality contract; no migration. Claimed through
/// `tools/session/next_save_version.js --claim`.
/// Bumped to 26 by BL-1101 (band from history): the top-level scalars gain
/// `world::campaign_band`, one byte directly after the allocator cursors, so
/// every byte from the first component store onward shifts by one and a v25
/// stream misreads its first body record. Refused whole on the strict-equality
/// contract; no migration, and deliberately none — a pre-bump world carried no
/// band at all (the app re-derived one from the epoch on every new game and
/// never on a load, which is the hole this field closes), so there is nothing
/// a v25 stream could say. Claimed through
/// `tools/session/next_save_version.js --claim`.
/// Bumped to 27 by BL-1099 (the firm's origin): the corp record gains two
/// int32 at its tail, after `returns` -- `corporation_component::founded_year`
/// and `::origin_region`, the year the Industrialisation span dates a charter
/// to and the settlement region of the centre that chartered it, which the
/// seat briefing's origin sentence reads (STARTUP.md § The seat). A v26 stream
/// is eight bytes short per corporation, so its next record misreads; refused
/// whole on the strict-equality contract, no migration (a pre-bump world's
/// firms had no origin to carry). Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 28 by BL-1098 (the sea-lane tier stamped): the tile record gains one
/// byte at its tail, after `height` -- `tile_component::lane_level`, the lane the
/// history's sea legs earned on each sea tile their water-only path crosses, which
/// traversal cost reads (LOGISTICS.md sec 4b). A v27 stream is one byte short per
/// tile, so its second tile misreads; refused whole on the strict-equality contract,
/// no migration (a pre-bump world stamped no lanes). Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 29 by BL-1125 (markets can die): `world::folded_markets`, the fold
/// map `market_for_tile` routes through (a folded market's catchment passes to
/// its absorber), is written as a new TRAILING section after the exchange ring.
/// A v28 stream simply ends where this one continues; refused whole on the
/// strict-equality contract. The reader refuses a record whose absorber is not
/// a standing market on its body, whose centre is not a tile on its body, or
/// whose own id is still a standing market. Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 30 by BL-1145 (a province's readers take its anchor; the review
/// fix): the battle record gains one id at its tail, after `withdraw_requested`
/// -- `active_battle::ground_tile`, the defender tile the resolver read its
/// terrain from at open, which the battle card frames. A v29 stream with a
/// live battle is eight bytes short per battle, so its next record misreads;
/// refused whole on the strict-equality contract, no migration (a pre-bump
/// battle recorded no ground). Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 32 by BL-1196 (households consume): the market record gains two
/// resource-indexed float arrays at its tail, after `inventory` --
/// `household_bid` and `household_fill`, the population channel's bid and what
/// it drew off the shelf at the last clear, which the growth gate reads before
/// the next clear. A v30 stream is 2 x resource_count floats short per market,
/// so its next market misreads; refused whole on the strict-equality contract,
/// no migration. (v31 is claimed by BL-1139, centres abandoned in play, on an
/// unmerged branch.) Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 33 by BL-1201 (orders are price floors): the sell-order record gains
/// one byte, `sell_order::empty_ticks`, after `resource` -- the run of clearing
/// ticks the order has had nothing to list, which closes it at
/// `sell_order_empty_close_ticks`. A v30 stream with a standing order is one byte
/// short per order; refused whole on the strict-equality contract, no migration.
/// (31 and 32 are claimed by in-flight branches -- BL-1139, BL-1196 -- and this
/// stacks above them.) Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 35 by the household-stack integration (BL-1196 households consume,
/// BL-1163 per-market growth gate, BL-1179 shelf spoilage) landing on top of
/// BL-1201: the stream now carries BOTH the market record's household_bid /
/// household_fill tail (BL-1196's 32) AND sell_order::empty_ticks (BL-1201's 33),
/// a layout neither 32 nor 33 describes. (34 was taken by an unclaimed throwaway
/// measurement branch.) Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 36 by BL-1203 (water reaches dry markets, the hauler's room): the
/// market record gains two resource-indexed float arrays at its tail, after
/// `household_fill` -- `household_weight` (the households' pre-elastic bid) and
/// `hauler_want` (the want the fair-price ceiling silenced), both written at the
/// clear and read by the NEXT tick's dispatch. A v35 stream is 2 x resource_count
/// floats short per market; refused whole on the strict-equality contract, no
/// migration. Claimed through `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 37 by BL-1206 (seat clean slate), stacked on BL-1203's 36: three
/// floats at three record tails -- `building_component::construction_paid` after
/// `recipe_switch_cooldown` (what run_construction has charged the site, the
/// seat's refund), `quarterly_return::refunds` after `book_value`, and
/// `corporation_component::refund_unbooked` and `refund_opening` after
/// `origin_region` (a refund credited at the seat, awaiting its return, and the
/// exact balance it was credited onto). A v36 stream is short by a float per
/// building and per return and two per corporation; refused whole on the
/// strict-equality contract, no migration. Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 38 by BL-1227 (idle mines, the unposted bid): the market record
/// gains two resource-indexed arrays at its tail, after `hauler_want` --
/// `unposted_bid` (float) and `unposted_bid_tick` (int32): the latest record of
/// a buyer that takes or wants goods without posting a bid, and the econ tick
/// it was recorded on, which the corp scorer's veto test reads for its
/// cadence. A v37 stream is 2 x resource_count values short per market;
/// refused whole on the strict-equality contract, no migration. Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 39 by BL-1217 D5 (opening stock held until a bid): a trailing
/// section after the fold map -- `world::opening_stock_held`, a (corp, pool key)
/// map of resource-indexed floats, the opening stock no market has yet bid for.
/// A v38 stream lacks the section; refused whole on the strict-equality
/// contract, no migration. Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 40 by BL-1217 (the dial's buyer signal), claimed past BL-1217
/// D5's 39 (opening stock held, another branch): the market record gains two
/// resource-indexed arrays at its tail, after `unposted_bid_tick` --
/// `dial_pool_draw` (float) and `dial_pool_draw_tick` (int32): what running
/// processors drew from their owners' pools and did not post as demand, and
/// the econ tick it was recorded on, which the background workforce dial reads
/// held for its cadence. A v38/v39 stream is 2 x resource_count values short
/// per market; refused whole on the strict-equality contract, no migration.
/// Claimed through `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 41 by sprint 50 PROPELLANT (propellant routes follow the body's air,
/// Ben 2026-10-09; PRODUCTION.md § Propellant Plant): the body record gains one
/// byte, `body_component::atmosphere` (an `atmosphere_class`), after
/// `mass_earths` -- the generated atmosphere, which gates the two propellant
/// recipes. A v38 stream is one byte short per body, so its next body misreads;
/// refused whole on the strict-equality contract, no migration. 39 (D5,
/// opening_stock_held) and 40 (D3, unposted_rate) are claimed by other sprint 50
/// branches; this stacks above them, and the integrator renumbers at the merge.
/// Bumped to 42 by BL-1195 (the convoy lane follows the legs it travels;
/// SUPPLY.md § Logistical cost): the convoy record gains three entity ids at its
/// tail, after `cost_paid` -- `origin_tile`, `port_a`, `port_b`, the intra-body
/// route's waypoints recorded at dispatch so position, vision, interdiction and
/// capture read the land -> port -> sea -> port -> land route the haul was priced
/// on. A v41 stream is three ids short per convoy; refused whole on the
/// strict-equality contract, no migration. Claimed through
/// `tools/session/next_save_version.js --kind world --claim`.
/// Bumped to 43 by BL-1217 G1b R2 (spare supply counts what households and the
/// background take, Ben 2026-10-09; AI_OPPONENT.md § 11): the market record
/// gains one resource-indexed float array at its tail, after
/// `dial_pool_draw_tick` -- `background_fill`, what the background channel drew
/// at the last clear, which the supply clause (input_reach.cpp) now reads
/// between clears. An older stream is resource_count floats short per market;
/// refused whole on the strict-equality contract, no migration. Claimed
/// through `tools/session/next_save_version.js --kind world --claim` (renumbered 45 -> 43 at the
/// sprint 50 integration, stacked on BL-1195's 42).
/// Bumped to 46 by BL-1265 (the shelf economy) and BL-1266 (trade core),
/// Ben 2026-10-10 (MARKETS.md § The shelf economy; TRADE.md): the
/// corporation pools, the held opening stock (v39), the market's dial
/// pool-draw register (v40) and the order book (sell and buy orders) are
/// gone; the order book's id slot carries `next_trade_id`, its vector slot the
/// manual trades (`standing_trade`), and the corporation record gains
/// `trade_reserve` and `trade_points` at its tail, the market record
/// `trade_lp_spare`, and the exchange row `side` and `parties`.
/// Bumped to 47 by BL-1273 (every nation holds a Digitisation tree state, a
/// research pool and a queue; RESEARCH.md, NR-1022/NR-1023): the per-corp
/// `earned_techs` set and `corp_modifiers` list are gone from the stream and
/// `world::nation_tech` takes their place beside the laws; the corporation
/// record loses its `science` float; and `condition_subject::science` is removed.
/// v47 carries both changes: the two branches claimed 46 and 47 in parallel and
/// met at the 2026-10-10 merge onto main. Every change is refused whole on the
/// strict-equality contract, no migration.
/// Bumped to 48 by BL-1296 (state industry; NATIONS.md § State industry, Ben
/// 2026-10-11/13): a TRAILING SECTION after the fold map -- each nation holding
/// state buildings (ascending id) with its `state_assets` in stored order, then
/// the ids of the buildings the funding gate idled (`state_idle`). Nothing else
/// in the stream moves, so v47 is a STRICT PREFIX of v48 and is the one older
/// version still read (`k_world_save_version_pre_state`, the envelope's
/// `save_game_version_prefix_compatible` precedent): a v47 world loads with no
/// state industry -- every major's strategic plants stay with the firms that
/// held them -- and its next save is a v48 stream with an empty section. Every
/// other version is refused whole.
/// Bumped to 49 by BL-1255 (railways; LOGISTICS.md § 4c, Ben 2026-10-13): a
/// TRAILING SECTION after state industry -- the rail track field (tile, owner)
/// ascending by tile, then each convoy riding a rail route as (id, boarding
/// station, alighting station), then the idle-track owners (`rail_idle`). Nothing else moves, so v48 is a STRICT PREFIX of
/// v49 and is read too (`k_world_save_version_pre_rail`), as a world with no rail;
/// v47 still reads (no state industry, no rail). Every other version is refused.
/// Bumped to 50 by BL-1309 (logistics one pool; LOGISTICS.md § Logistic Points,
/// Ben 2026-10-14): a TRAILING SECTION after rail -- each nation that has SET a
/// Logistic Point share rule (ascending id) as (id, state, champion, other).
/// Nothing else moves, so v49 is a STRICT PREFIX of v50 and is read too
/// (`k_world_save_version_pre_lp`), as a world where every nation shares by the
/// mechanical default; v48 and v47 still read. Every other version is refused.
/// Bumped to 51 by BL-1327 (space assets; SPACE_ASSETS.md, Ben 2026-10-15): a
/// TRAILING SECTION after the share rules -- every space asset, ascending id, as
/// (id, owner, class, body, slot, state, launch tick, arrival tick, upkeep,
/// unpaid quarters, launch cost). Nothing else moves, so v50 is a STRICT PREFIX of v51 and is
/// read too (`k_world_save_version_pre_space`), as a world with no space assets;
/// v49, v48 and v47 still read. Every other version is refused.
/// Bumped to 52 by BL-1335 (taxes and Discontent; NATIONS.md § Taxes and
/// Discontent, Ben 2026-10-16): a TRAILING SECTION after the space assets --
/// each nation whose tax state differs from the opening default (tier III,
/// Discontent 0), ascending id, as (id, u8 tier, f32 discontent); then each
/// corporation with any taxed quarterly return, ascending id, as (id, u32 n,
/// n x f32 — every return's `taxes`, filed order). Nothing else
/// moves, so v51 is a STRICT PREFIX of v52 and is read too
/// (`k_world_save_version_pre_tax`), as a world where every nation stands at
/// tier III with no Discontent; v50 down to v47 still read. Every other version
/// is refused.
/// Bumped to 53 by BL-1340 (a road is an edge; LOGISTICS.md § 4, Ben 2026-10-16): the
/// TILE RECORD changes shape — the one `road_level` byte becomes a u16 `road_edges`, a
/// tier per hex side at two bits each. THE FIRST BUMP THAT IS NOT A TRAILING SECTION
/// since v47, so v47-v52 are no longer strict prefixes of the current stream; they are
/// still read, through the tile record's own version branch, and MIGRATE: between each
/// pair of 4-cardinal neighbours that both carried a road, an edge at the LOWER of their
/// two tiers (`migrate_legacy_roads`). On load the mirror invariant is checked over the
/// whole field and the stream is refused whole if two halves of a crossing disagree.
///
/// Bumped to 54 by BL-1337 (return net crosses zero; FINANCE.md § The monthly return):
/// `quarterly_return::net` is a double, the exact balance delta. The record keeps its f32
/// slot (the double rounded to float), and a TRAILING SECTION after the returns' taxes
/// carries the exact figure for every corporation whose history holds any net the f32
/// slot does not carry exactly, ascending id, as (id, u32 n = its return count, n x f64 in
/// filed order).
///
/// THE TWO WERE WRITTEN ON SEPARATE BRANCHES and are stacked here in the order their own
/// notes asked for (sprint 56's integrator line: "v53 is claimed by BL-1340 on another
/// branch: the integrator stacks this section after that one and moves
/// `k_world_save_version_pre_net` to 53"). So v53 is the tile record's shape and v54 adds
/// the exact-net section on top of it: v53 is a STRICT PREFIX of v54 and is read as a
/// world whose nets are their f32 slots.
///
/// Bumped to 55 by BL-1404 (majors are a saved fact; NATION_GENERATION.md § The nation
/// count is a target): a TRAILING SECTION after the exact nets carries every nation whose
/// `is_major` is set, ascending id, as (u32 count, count x id). v54 is a STRICT PREFIX of
/// v55 and is read too (`k_world_save_version_pre_major`), its majors derived from its
/// champions (`mark_majors_from_champions`). Every version outside v47-v55 is refused whole.
///
/// Bumped to 56 by BL-1407 (corporation_component deleted; GLOSSARY.md § Corporation,
/// Ben 2026-10-23): THE STREAM CARRIES NO CORPORATION. The corporation store after
/// `tile_to_nation` is gone, and with it the corporation halves of the v52 tax
/// section and the v54 exact-net section; a TRAILING NATION-BOOKS SECTION after the
/// majors carries, for every nation with any, its trade reserve and points, its
/// unbooked refund and the treasury it was credited onto, and its quarterly returns
/// (each row's slots, its taxes, its exact double net). v54 and v55 are still read:
/// their corporation records are read into SCRATCH (`legacy_corp_record`), the fold's
/// rules run over them (`fold_legacy_firms`: buildings to their ground nation, money
/// and reserves to the home treasury, units, track, trades, convoys and routes to the
/// home nation, the seat to its nation), and they are discarded. v47-v53 likewise.
///
/// Bumped to 57 (Ben, 2026-10-24; PRODUCTION.md § Construction is measured in days):
/// CONSTRUCTION IS MEASURED IN DAYS. A TRAILING CONSTRUCTION-DAYS SECTION after the
/// nation books carries the world's one cursor (`construction_quarter_day`, i32) and,
/// for every building holding any construction-day state, ascending id, (id,
/// days_remaining, build_rate_permille, build_paid_days, build_day_milli,
/// completion_day, output_share_permille, milli-days of materials owed) as i32s, then
/// the credits paid at placement as an f32 — the last two Ben, 2026-10-25: credits up
/// front, materials in arrears. v56 is a STRICT PREFIX of v57 and
/// is read too (`k_world_save_version_pre_days`): its cursor reads 0 and each site's
/// days are derived from its ticks_remaining (x 90, less its construction_progress
/// fraction of a quarter) — `sync_construction_days`.
///
/// Bumped to 58 (BL-1421; MILITARY.md § The campaign force model): THE UNIT COMBAT
/// STATE. A TRAILING SECTION after the construction days carries every unit, ascending
/// id, as (id, establishment, readiness_permille, morale_permille) as i32s. v57 is a
/// STRICT PREFIX of v58 and is read too (`k_world_save_version_pre_combat`): its units
/// load with no establishment recorded and full readiness and morale.
///
/// Bumped to 59 (BL-1435, muster queue; MILITARY.md § The muster interface): A TRAILING
/// MUSTER SECTION after the unit combat state carries `next_muster_id` (u32) and the
/// queue in issue order, each as (id u32, base id, owner id, unit_type u16, days_total
/// i32, days_remaining i32). v58 is a STRICT PREFIX of v59 and is read too
/// (`k_world_save_version_pre_muster`), as a world with an empty queue.
///
/// Bumped to 60 (BL-1437, obsolete unit types): A TRAILING SECTION after the muster
/// queue carries every nation with obsolete-row flips, ascending id, as (id, u32
/// count, then count x u16 rows ascending). v59 is a STRICT PREFIX of v60 and is read
/// too (`k_world_save_version_pre_obsolete`), as a world where every nation reads the
/// defaults.
///
/// Bumped to 61 (refit to a newer type, Ben 2026-10-27; MILITARY.md § The muster
/// interface): A TRAILING SECTION after the obsolete flips carries every REFITTING unit,
/// ascending id, as (id, u16 target row, i32 days left), after a u32 count. v60 is a
/// STRICT PREFIX of v61 and is read too (`k_world_save_version_pre_refit`), as a world
/// where no unit refits.
///
/// Bumped to 62 (BL-1427, fronts; MILITARY.md § Fronts): A TRAILING SECTION after the
/// refits carries every unit with a front assignment, ascending id, as (id, key) after a
/// u32 count, then the stored front orders in (nation, key) order as (nation id, key id,
/// u8 order) after a u32 count. v61 is a STRICT PREFIX of v62 and is read too
/// (`k_world_save_version_pre_fronts`), as a world where no unit is assigned and every
/// front holds. Fronts themselves are derived, never saved.
///
/// Bumped to 63 (BL-1443, tile contact; MILITARY.md § Battles): a battle's identity is
/// its DEFENDED TILE, carried in the record's existing ground-tile slot (the province
/// slot keeps the tile's province). A TRAILING SECTION after the fronts carries each
/// battle's attacking stack, in battle order, as (u32 count, ids ascending) after a u32
/// battle count. v62 is a STRICT PREFIX of v63 and is read too
/// (`k_world_save_version_pre_tile`): an old battle, keyed by its province, is re-keyed
/// by its ground tile (or, with none, by its province id, which is the province's
/// lowest member tile), and has no attacking stack, so it advances no one. The march
/// order's province slot is written 0 and read past.
///
/// Bumped to 64 (BL-1434, unit designs; MILITARY.md § The kit): A TRAILING SECTION
/// after the attacking stacks carries, each after a u32 count: every nation with a
/// non-base design, ascending id, as (id, u32 n, n x u16 kit catalogue ids ascending);
/// every unit whose recorded design or refit design is not base kit, ascending id, as
/// (id, 3 x u8 kit variants, 3 x u8 refit variants); and every muster order whose
/// design is not base kit, in issue order, as (u32 order id, 3 x u8 variants). v63 is a
/// STRICT PREFIX of v64 and is read too (`k_world_save_version_pre_designs`), as a world
/// where every nation and every unit fields base kit.
///
/// Bumped to 65 (BL-1449, air combat; MILITARY.md § Air): A TRAILING SECTION after the
/// designs carries, each after a u32 count: every wing, ascending id, as (id, owner,
/// airbase, u16 roster row, i32 hp ppm, i32 morale, i32 supply, i32 muster days, 3 x u8
/// kit variants, u8 mission, u32 n, n x u32 provinces ascending); the superiority map in
/// key order as (u32 province, nation, i32 power); the reveal set in order as (viewer,
/// unit); the hit bank in unit order as (unit, i32 hp milli-hits, i32 readiness
/// milli-hits); every nation with an air design, ascending, as (id, u32 n, n x u16 air
/// kit ids ascending); and every building off full condition, ascending, as (id, i32
/// condition). v64 is a STRICT PREFIX of v65 and is read too
/// (`k_world_save_version_pre_air`), as a world with no air and every building whole.
///
/// Bumped to 66 (BL-1452, carried supplies; MILITARY.md § Carried supplies): A
/// TRAILING SECTION after the air carries,
/// after a u32 count, every unit whose carried stocks are not all full or whose
/// starvation carry is not zero, ascending id, as (id, i32 food, i32 ammunition,
/// i32 equipment, i32 carry, 3 x i32 sub-per-mille remainders, i32 road share) — stocks
/// and the share in [0, 1000], carry in [0, 180), remainders in [0, 1000000) and zero on
/// a full stock. v65 is a
/// STRICT PREFIX of v66 and is read too (`k_world_save_version_pre_supplies`), as is
/// v64 (`k_world_save_version_pre_air`): a world where every unit's stocks are full.
///
/// Bumped to 67 (BL-1453, land recon; MILITARY.md § Recon, § Battles): A TRAILING
/// SECTION after the carried supplies carries, after a u32 count, every unit off its
/// defaults, ascending id, as (id, i32 readiness carry, i32 men carry, i32
/// tile_since_day) — the sub-unit damage a weeks-long battle carries day to day and the
/// day the unit took its tile; then a u32 battle count and, per battle in order, the
/// attacker's recon stock (`active_battle::attacker_recon_milli`, i32 milli-points).
/// v66 is a STRICT PREFIX of v67 and is read too (`k_world_save_version_pre_battle_carry`),
/// as a world with every remainder 0, every unit on its tile since before any stamp and
/// every live battle's attacker fully seeing its defenders (`legacy_battle_recon_milli`).
///
/// Bumped to 68 (BL-1432 Alarm as sentiment, BL-1458 sentiment emitters;
/// RELATIONS.md § The substrate, § Who emits each factor): A TRAILING SECTION after
/// the battle carry carries, after a u32 count, every sentiment row whose Alarm is not
/// zero, ascending (observer, subject), as (observer, subject, f32 alarm) — each a row
/// the sentiment map earlier in the stream holds; then the emitters' gathered conduct:
/// a u32 count and each pending event in queue order as (observer, subject, u8 kind,
/// f32 magnitude) - both nations; a u32 count and each (shipper, receiver, f32 value)
/// of the trade landed since the last fold, ascending; and a u32 count and each
/// (shipper, receiver, u8 traded, u8 idle, u8 armed) trade streak, ascending. From v68 the sentiment
/// map may hold a row whose Access and Trust are both zero (its Alarm is not).
/// v67 is a STRICT PREFIX of v68 and is read too (`k_world_save_version_pre_alarm`), as
/// a world where every Alarm is 0 and nothing is pending.

/// BL-1432: the first version carrying the Alarm / emitter section (see above).
inline constexpr uint32_t k_world_save_version_alarm = 68;

/// BL-1432: v67, a strict prefix of v68 (the Alarm section is v68's only addition).
inline constexpr uint32_t k_world_save_version_pre_alarm = 67;
///
/// Bumped to 69 (BL-1459 war record and declaration, BL-1428 war goals and peace;
/// RELATIONS.md § 7): A TRAILING SECTION after v68's Alarm section carries, each after
/// a u32 count: every open war in (declarer, defender) order as (declarer, defender, u8
/// answered, i32 opened tick, i32 opened day, i64 declarer men lost, i64 defender men
/// lost, f32 declarer exhaustion, f32 defender exhaustion, f32 declarer field days, f32
/// defender field days, u32 n + n x u32 declarer
/// goals, u32 m + m x u32 defender goals); every truce in canonical-pair order as (a, b,
/// i32 expiry tick); every pending peace offer in war-key order as (declarer, defender,
/// offerer, i32 tick, u8 kind, gainer, u32 n + n x u32 provinces); the closed-war
/// history in close order as (declarer, defender, i32 opened, i32 closed, u8 end,
/// gainer, i32 score, u32 n + n x u32 ceded); the province cessions in order as (from,
/// to, u32 province, i32 tick); and the residual exhaustion in nation order as (nation,
/// f32). v68 is a STRICT PREFIX of v69 and is read too (`k_world_save_version_pre_war`),
/// as a world with no wars; so is v67, with every Alarm 0 as well.
///
/// Bumped to 70 (BL-1418, an embargo bars a nation's goods; RELATIONS.md § 3): A
/// TRAILING SECTION after v69's war section carries every embargo in force,
/// `world::nation_embargoes`, after a u32 count, ascending as held, each as (author,
/// embargoed) — two distinct nations. The retired corp-keyed `corp_embargo_conditions`
/// keeps its mid-stream slot (after the procurement contracts) so the layout before
/// the tail is unchanged: a v70 writer writes it as an EMPTY store, and every reader
/// reads whatever an older stream holds there and DROPS it — the store was keyed by
/// the supplier corporation, corporations are retired, and nothing ever authored an
/// entry, so there is no nation pair to map one to. v69 is a STRICT PREFIX of v70 and
/// is read too (`k_world_save_version_pre_embargo`), as a world with no embargo; so is
/// every older version the reader already accepted.
///
/// Bumped to 71 (BL-1460 fix round, cession moves territory; RELATIONS.md § 7): A
/// TRAILING SECTION after v70's embargo section carries every nation's GENERATION
/// CAPITAL (`nation_component::generation_capital_tile`), after a u32 count equal to
/// the nation count, in ascending nation id, each as (nation, tile) — the tile null or
/// a tile in the stream. v70 is a STRICT PREFIX of v71 and is read too
/// (`k_world_save_version_pre_gen_capital`), each nation's generation capital then
/// equal to its `capital_tile` (exact: no stream before v69 held a cession).
///
/// Bumped to 72 (BL-1463, recruits; MILITARY.md § Recruits): A TRAILING SECTION after
/// v71's generation-capital section carries, after a u32 count, every nation holding
/// recruits, ascending id, as (id, i32 land pool, i32 air pool) — both in [0, 2^30], not
/// both 0; then, after a u32 count, every population centre with heads taken but not yet
/// off its thousands, ascending id, as (id, i32 carry in [1, 999]). v71 is a STRICT
/// PREFIX of v72 and is read too (`k_world_save_version_pre_recruits`), as a world whose
/// pools are empty and whose centres carry nothing; so is every older version the reader
/// already accepted.
///
/// Bumped to 73 (Ben, 2026-11-02, ports make sea recruits; MILITARY.md § Recruits): A
/// TRAILING SECTION after v72's recruits section carries, after a u32 count, every nation
/// holding sea recruits, ascending id, as (id, i32 sea pool in [1, 2^30]). v72 is a STRICT
/// PREFIX of v73 and is read too (`k_world_save_version_pre_sea_recruits`), as a world
/// whose sea pools are empty; so is every older version the reader already accepted.
/// Ben, 2026-11-02: the first version carrying the sea-recruits section (see above).
inline constexpr uint32_t k_world_save_version_sea_recruits = 73;

/// Ben, 2026-11-02: v72, a strict prefix of v73 (the sea section is v73's only addition).
inline constexpr uint32_t k_world_save_version_pre_sea_recruits = 72;

/// BL-1463: the first version carrying the recruits section (see above).
inline constexpr uint32_t k_world_save_version_recruits = 72;

/// BL-1463: v71, a strict prefix of v72 (the recruits section is v72's only addition).
inline constexpr uint32_t k_world_save_version_pre_recruits = 71;

/// Bumped to 74 (BL-1422, the kit goods by kind; MILITARY.md § Land — equipment, refit
/// and manpower): `resource_type` gains `small_arms`, `armoured_vehicles`,
/// `artillery_pieces`, `guided_weapons` and `drones` at the enum's tail, so
/// `resource_count` moves 49 -> 54 and EVERY per-resource array in the stream (tile
/// deposits, pools, stockpiles, market arrays, `produced_ever`, the unposted-bid ticks)
/// is five elements longer. Unlike the v21/v22 appends, the older streams STAY readable:
/// a stream before v74 is read and written with every array of `resource_count`
/// elements at `k_resource_count_pre_kit_goods` (49) wide (`bio::scoped_array_width`,
/// binary_io.hpp), the five new goods reading as zero everywhere. Nothing else moved.
///
/// Bumped to 75 (BL-1480 war loose ends; Ben, 2026-11-03, NR-1120; RELATIONS.md § 7
/// Peace): A TRAILING SECTION after v74's last section (the v73 sea pools) carries,
/// after a u32 count, every refused peace offer still cooling - `world::peace_refusals`
/// - ascending (offerer, receiver), as (offerer id, receiver id, i32 refusal tick >= 0),
/// each pair two distinct nations with an open war between them. v74 is a STRICT PREFIX
/// of v75 and is read too (`k_world_save_version_pre_refusals`), as a world with no
/// refusals; so is every older version the reader already accepted.
///
/// Bumped to 76 (BL-1436 kit in the age tree; Ben, 2026-11-03, kit tree form ruling 6):
/// `resource_type` gains `airframes` at the enum's tail, so `resource_count` moves
/// 54 -> 55 and EVERY per-resource array in the stream is one element longer. The older
/// streams stay readable as v74 made them: a v74 or v75 stream is read with every array
/// of `resource_count` elements 54 wide (`k_resource_count_pre_airframes`), an older one
/// 49 wide, airframes reading as zero. Nothing else moved: v75 is v76 one column narrower.
///
/// Bumped to 77 (BL-1470, sentiment contributors; RELATIONS.md § Where a grudge lands,
/// diplomacy.md § Nations): A TRAILING SECTION after v75's peace refusals carries the
/// sentiment table's provenance in `write_sentiment_provenance`'s layout — after a u32
/// count, every row with a live share, ascending (observer, subject), each a row the
/// sentiment map holds, as (observer, subject, u32 n in [1, 20], n x (u8 kind, f32
/// access, f32 trust, f32 alarm)) kinds strictly ascending, finite, no share all zero;
/// then, after a u32 count, every grudge seed record ascending, as (observer, subject,
/// i32 year, u8 cause kind, i32 score, u32 len <= 256, len bytes of region name). v76 is
/// a STRICT PREFIX of v77 and is read too (`k_world_save_version_pre_contributors`), as a
/// world whose rows name no contributor and no seeded war; so is every older version the
/// reader already accepted.
///
/// **78 (BL-1502, MILITARY.md § Occupation) — THE OCCUPATION LAYER.** Appended last: after
/// a u32 count, every occupied tile ascending as (tile, occupier). Each names a tile with
/// an owner, a nation of the stream that is not that owner, with an open war between the
/// two; refused whole otherwise. v77 is a STRICT PREFIX of v78 and is read too
/// (`k_world_save_version_pre_occupation`), as a world with no occupied tile.
///
/// **79 (BL-1504, MILITARY.md § Defend province) — THE DEFEND ORDERS.** Appended last: after
/// a u32 count, every defending unit ascending id as (unit, u32 province, post tile). Each
/// names a unit of the stream, a province of the stream and a tile of it. Refused whole
/// otherwise. v78 is a STRICT PREFIX of v79 and is read too, as no unit defending.
///
/// **80 (BL-1539, FINANCE.md § The monthly return) — THE RESEARCH BOOKS.** Appended last:
/// after a u32 count, every nation with an unbooked debit or a return that booked research,
/// ascending id, as (id, f64 research_unbooked, f64 upkeep_unbooked, u32 n = its return
/// count, n x f32 research in filed order). All finite and never negative. v79 is a STRICT
/// PREFIX of v80 and is read too (`k_world_save_version_pre_research_books`), as a world
/// whose returns booked none. Below v80 a building site's `days_remaining` is on the old
/// build days, so the reader rescales it (`rescale_site_days_to_research_books`).
///
/// **81 (BL-1430 sea theatre + BL-1527 ship kit, MILITARY.md § Sea) — THE NAVAL STREAM, written
/// on the naval branch off v79 and NOT on the line above: it carries no research books.**
/// `resource_type` gains `ship_hulls` at the enum's tail, so `resource_count` moves 55 -> 56 and
/// every per-resource array is one element longer. After the v79 sections: THE SHIPS (a u32
/// count, every ship ascending id; refused whole unless each names a nation, a port and a water
/// tile of the stream and every field is in its domain), then the live ship designs (a u32
/// count, each designed nation ascending as id, u32 n, n ascending u16 ship kit ids), the tiles
/// of the ports a blockade has closed (BL-1530: a u32 count, ascending ids, each a tile of the
/// stream), the surf (BL-1531) and last the sides' sightings (BL-1533: a u32 count, ascending
/// (viewer, ship) id pairs, each a nation of the stream and a ship of the stream it does not
/// own). The branch's own interim v80 (ships, 55 wide) collides with the v80 above and is NOT
/// read: it never left the branch.
///
/// **82 (POPULATION_GROWTH_RATE, POPULATION.md § Growth, decline and razing) — THE GROWTH
/// CARRY.** Appended after v80's sections: after a u32 count, every population centre with a
/// non-zero `growth_carry`, ascending id, as (id, f32 carry). Each names a centre of the
/// stream; the carry finite and in (0, 1). Refused whole otherwise. v80 is the STRICT PREFIX
/// read here (`k_world_save_version_pre_growth_carry`), as a world whose every carry is 0.
///
/// **83 (BL-1562, NATIONS.md § Elimination) — THE ENDED NATIONS.** Appended last, after the
/// v82 growth carry: after a u32 count, every ended nation strictly ascending id, each a
/// nation of the stream that owns no tile, fields no unit, holds no open war and keeps
/// nothing elimination clears. Refused whole otherwise. v82 is a STRICT PREFIX of v83 and is
/// read too (`k_world_save_version_pre_ended`), as a world in which no nation has ended; so
/// is v80. From v83 a war's defender row toward its declarer must stand (RELATIONS.md § 7,
/// Ben 2026-11-09: a declaration of war makes both sides hostile); an older stream's
/// unanswered war loads with both rows.
///
/// **88 (the naval merge) — EVERYTHING STACKED.** (84..87 are held by the in-flight
/// space-mechanics branch, which stacks on this when it merges.) Every per-resource array 56 wide; after the
/// v79 sections: v80's research books, then v81's naval sections (ships, ship designs, closed
/// ports, surf, sightings), then v82's growth carry, then v83's ended nations. The reader
/// accepts v80 (55 wide, none of the three), v81 (naval only), v82 (55 wide, carry), v83 (55
/// wide, carry, ended) and v88; each section a stream lacks reads as empty. The section
/// predicates below (`world_stream_has_*`) are the one place that says which stream holds what.
///
/// **89 (BL-1431, MILITARY.md § Missiles) — MISSILES.** Appended last, after v83's ended
/// nations: after a u32 count, each nation's MAGAZINE, nation strictly ascending, three i32
/// counts (short range, long range, tactical nuclear) each in [0, 64], not all zero, of a
/// live (not ended) nation of the stream; then after a u32 count, each air defence unit's
/// INTERCEPTORS, unit strictly ascending, an i32 in [1, 24], of a unit of the stream whose
/// owner is a nation and whose class is air defence. Refused whole otherwise. v88 is a
/// STRICT PREFIX of v89 and is read too (`k_world_save_version_pre_missiles`), as a world
/// with no magazine and no interceptor.
///
/// **THE SPACE-MECHANICS LINE (v81..v92, written on claude/space-mechanics-design off v80;
/// see the paragraphs below).** That branch numbered its own sections v81..v92 beside the
/// naval and missile line above, 55 wide, with v80's research books and none of v81's
/// naval sections, v82's carry, v83's ended nations or v89's missiles. Its v81, v82, v83,
/// v88 and v89 COLLIDE with the numbers above and are read as THIS line's streams, so a
/// space-line stream of those five versions can no longer be read (none left the branch
/// as a shipped save). Its v84..v87 and v90..v92 are unambiguous and ARE read, each section
/// a stream lacks reading as empty (`world_stream_is_space_line`).
///
/// **93 (the space-mechanics merge) — EVERYTHING STACKED.** Every per-resource array 56
/// wide; after v79's sections: v80's research books, v81's naval sections, v82's growth
/// carry, v83's ended nations, v89's missiles, THEN the space line's sections in the
/// space line's order - the stations (its v81), the Early Space tree (82), the space
/// nodes and pending orders (83), the space units (84), the space battles (85), survey
/// knowledge (86), the space convoys (87), debris (88), the bombard orders (89), the
/// off-world bases (90), the firsts (91) and the transit origins (92). The reader takes
/// every version listed above and the readable space-line versions; the section
/// predicates (`world_stream_has_*`) say which stream holds what.
///
/// **94 (BL-1641, PRODUCTION.md § One building per product) — ONE BUILDING PER
/// PRODUCT.** The layout of v93, unchanged: no section is added or moved. What changed
/// is what a world's buildings mean - a processing building makes one product, its
/// methods are upgrades or variants, and a stack runs one method - so a GAME save of
/// a world before it is refused whole, not migrated (Ben, 2026-11-11): the game's load
/// (`app::load_game_from`) asks `save_game_refusal_reason` first and refuses a world
/// stream below `k_world_save_version_one_product`, saying why. `read_save_game` and
/// `read_world_snapshot` still read v93 and every older stream they read, for the
/// verification producers; a bare world snapshot is not a save the game opens.
///
/// BL-1641: the first world stream of one building per product. A game save whose
/// world is older is refused at the game's load (`save_game_refusal_reason`).
inline constexpr uint32_t k_world_save_version_one_product = 94;

/// **95 (BL-1642, the tick is a month; Ben, 2026-11-11) - THE MONTHLY TICK.** No section
/// is added or moved; one record grows: each off-world base record (v90's section) carries
/// an i32 loss carry after unfed_quarters (16 bytes, not 12;
/// `world_stream_has_offworld_loss_carry`), so a base's shrink is carried between unfed
/// months. Otherwise v95's layout IS v94's (and v93's). What moved is MEANING - every count the stream holds
/// in econ ticks (the filed returns' window, cooldowns, lead times, unpaid and unfed
/// counts, truce and offer ticks, arrival ticks, the econ tick itself) counts months
/// where v94's and older counted quarters, and every per-tick figure is a month's. So a game save
/// (`read_save_game`, src/core) refuses any world stream below v95 whole, with no
/// migration (an old campaign's clock cannot be re-read at the new grain). This reader
/// still DECODES v94, v93 and the legacy streams, because the layout harness rows
/// (save_roundtrip) exercise the section readers through them; it is the game's door
/// that refuses them.
///
/// **96 (BL-1637; SPACE_ASSETS.md § Boost) - A PAD'S BANKED BOOST.** Appended last,
/// after a u32 count: every building with non-zero `boost`, ascending id, as (id, f32
/// boost) - 8 bytes. Each names a LAUNCHPAD; ids strictly ascending; the boost finite,
/// positive and at most `k_pad_boost_max`. Refused whole otherwise. v95 is a STRICT
/// PREFIX of v96 and is read too (`k_world_save_version_pre_launch_boost`), as a world
/// whose pads hold no boost (a game save of v95 opens; its pads bank from empty).
/// MERGE NOTE: a parallel lane's bump renumbers this block (this paragraph, the
/// constants below, the accepted-version line in `read_world_snapshot`, the tail table
/// and the one section at the end of the writer and reader).
///
/// **97 (BL-1706 wars draw in allies; RELATIONS.md § Joining a war) - THE SIDES.** No
/// trailing section: each open war's record in v69's war section GROWS, after its
/// defender goals, by (i64 declarer-side departed men lost, i64 defender-side departed
/// men lost; u32 n, n x joiner (nation, u8 side, u32 g + g x u32 goals, i64 men lost, f32
/// exhaustion, f32 field days, i32 joined tick); u32 r, r x join request (asker, u8 side,
/// u32 g + g x u32 goals, i32 tick); u32 f, f x join refusal (asker, i32 tick); u32 s, s x
/// separate peace offer (joiner, offerer, i32 tick, u8 kind, gainer, u32 g + g x u32
/// provinces))) - 32 bytes for a war with none. Joined there, before the refusals (v75),
/// the occupation (v78) and the ended nations (v83), which read "at war" across sides.
/// From v97 a leader's goal list may be empty and an answered defender's too (goals named
/// on a departed member's ground drop), and a closed war's ceded list may pass three (a
/// capitulation). v96 is read too (`k_world_save_version_pre_war_joiners`), as a world in
/// which no war has a joiner.

/// BL-1706: the first version whose war records carry their sides (see above).
inline constexpr uint32_t k_world_save_version_war_joiners = 97;

/// BL-1706: v96, the same layout less the per-war sides.
inline constexpr uint32_t k_world_save_version_pre_war_joiners = k_world_save_version_war_joiners - 1;

/// **98 (BL-1708; PROVINCES.md § A province's name) - PROVINCE NAMES.** Appended last,
/// after v96's pad boost (v97 adds no section): a u32 count, then every `world::province_name` entry in
/// ascending province id as (u32 id, string name). Each id names a province of the
/// stream's own partition; ids strictly ascending; each name 1..64 bytes. Refused
/// whole otherwise. v97 is a STRICT PREFIX of v98 and is read too
/// (`k_world_save_version_pre_province_names`), as a world with no stored names (a v96 stream as well) - its
/// provinces read their centre's name through `province_display_name`.

/// BL-1708: the first version carrying the province-name section (see above).
inline constexpr uint32_t k_world_save_version_province_names = 98;

/// BL-1708: v97, a strict prefix of v98.
inline constexpr uint32_t k_world_save_version_pre_province_names = k_world_save_version_province_names - 1;

/// BL-1708: the longest province name a stream may carry, in bytes.
inline constexpr uint32_t k_province_name_max_bytes = 64;

/// **99 (BL-1712, the tech tree trim; Ben, 2026-11-19) - THE TRIMMED TREE.** No section
/// is added or moved and no record grows: v99's layout IS v98's. What moved is MEANING -
/// the nation tech record's held bitset and queue name Digitisation nodes by store index
/// (`io::dg`), and the trim removed 81 nodes from the middle of the store, so every
/// index past the first removed node names a different node. A game save
/// (`read_save_game`, src/core) refuses any world stream below v99 whole, with no
/// migration (`save_game_refusal_reason` says why). The world reader still DECODES v98
/// and older for the layout harness rows; an old stream whose tech count exceeds this
/// tree is refused by `r_nation_tech` on its own terms.

/// BL-1712: the first stream of the trimmed Digitisation tree. Every game save below it
/// is refused (`read_save_game`).
inline constexpr uint32_t k_world_save_version_tree_trim = 99;
/// **100 (BL-1678; MILITARY.md § Carried supplies, "The stocks are bought") - THE UNIT
/// STOCKS.** Appended last, after v98's province names, after a u32 count: every land unit -
/// standing (`world::units`) or aboard a ship (`ship_component::aboard`) - whose fuel stock
/// or bought shares are off their defaults (`unit_stocks_bought_default`), ascending id, as
/// (id, i32 fuel_permille, i32 fuel_remainder, i32 food_bought, i32 ammo_bought, i32
/// equipment_bought, i32 fuel_bought, i32 food_owed, i32 ammo_owed, i32 equipment_owed, i32
/// fuel_owed) - 44 bytes. Untrusted: ids strictly ascending, each a unit in the stream, every
/// per-mille in [0, 1000], the remainder in [0, 10^6) and 0 on a full stock, each account in
/// [-10^8, 10^8] thousandths, no record at the defaults. Refused whole otherwise. v99 is a STRICT PREFIX
/// of v100 and is read too (`k_world_save_version_pre_unit_stocks`), as a world whose units
/// hold full fuel and bought every stock in full (v98 and older as well). A game save
/// of v99 still opens: the tree-trim door refuses below v99, not below v100.
/// **101 (BL-1737; MILITARY.md § Army groups) - THE ARMY GROUPS.** Appended last, after
/// v100's unit stocks, after a u32 count: every army group with at least one member, ascending
/// id, as (id, owner, u32 ordinal, u32 n, then n member unit ids ascending) - 16 + 4n bytes.
/// A member is a land unit standing (`world::units`) or aboard a ship. Untrusted: group ids
/// strictly ascending, none a unit; owner a nation; ordinal in [1, 99] and unique per owner;
/// n in [1, units]; each member a unit in the stream owned by the group's owner and in no
/// other group, ids strictly ascending; at most 99 groups an owner. Refused whole otherwise.
/// v100 is a STRICT PREFIX of v101 and is read too (`k_world_save_version_pre_army_groups`),
/// as a world with no army group (v99 and older as well).
/// **102 (BL-1748; MILITARY.md § The unit model) - A LAND UNIT IS SIZED BY ITS CLASS.**
/// Appended last, after v101's army groups, after a u32 count: the id of every land unit,
/// standing (`world::units`) or aboard a ship, whose count is in its class's elements
/// (`unit_component::class_sized`), ascending - 4 bytes each. Untrusted: ids strictly
/// ascending, each a land unit in the stream recording an establishment. Refused whole
/// otherwise. v101 is a STRICT
/// PREFIX of v102 and is read too (`k_world_save_version_pre_land_establishment`), as a
/// world whose units all count reference men - each fights and costs exactly as it did,
/// and reads "50 men" where a unit raised now reads its class's elements (v100 and older
/// as well). The recruit pools are not scaled.
/// **103 (BL-1749; MILITARY.md § Battles, "Sub-units") - A UNIT FIGHTS IN SUB-UNITS.**
/// Appended last, after v102's class-sized units. A u32 count, then every land unit holding
/// sub-unit state (`unit_component::sub_units`, standing or aboard), ascending by id: its
/// id, a u8 n, then n x (u16 elements, i32 pool). Then a u32 battle count equal to the
/// stream's battles, and per battle in stream order its day records (`active_battle::days`):
/// a u32 days, per day two i32 side readinesses, a u32 units, per unit its id, a u8 side and
/// the same n-prefixed sub-unit list. Untrusted: unit ids strictly ascending and in the
/// stream; n 1..64; each pool 0..1000 x its elements; readinesses 0..1000; sides 0 or 1;
/// at most 65536 days and 4096 units a day. Refused whole otherwise. v102 is a STRICT PREFIX
/// of v103 and is read too (`k_world_save_version_pre_sub_units`), as a world in which no
/// unit has fought in sub-units (each reads levelled at its class's count) and no battle has
/// a day record (v101 and older as well).
/// **104 (BL-1772; MILITARY.md § Occupation, Ben 2026-11-28) - TAKEN GROUND BELONGS TO THE
/// OCCUPIER.** No section is added: v78's occupation section now carries every occupied tile
/// ascending as (tile, RIGHTFUL owner), the tile's owner in the stream being its occupier.
/// Untrusted: each names a tile with an owner, a rightful owner that is a nation of the
/// stream other than that owner, with an open war between the two; refused whole otherwise.
/// v103 is read too (`k_world_save_version_pre_occupier_owns`), its pairs being (tile,
/// occupier) over a rightful owner's ground: the reader moves each such tile to its occupier
/// through `transfer_tiles` (war.hpp), buildings and all, as the occupation would today.
/// **105 (Ben, 2026-11-25; PRODUCTION.md § The build queue) - THE BUILD QUEUE.** Appended
/// last, after v103's sub-units (v104 adds no section), after a u32 count: every queued
/// build in issue order, as (nation, tile, u8 type, u8 target, u16 recipe, f32 escrow) -
/// 16 bytes. Untrusted: at most `k_build_queue_max` orders; each nation a nation and each
/// tile a tile in the stream; type a building type other than none; target a resource;
/// escrow finite and non-negative. Refused whole otherwise. v104 is a STRICT PREFIX of v105
/// and is read too (`k_world_save_version_pre_build_queue`), as a world with no order
/// queued (v103 and older as well).
/// **106 (BL-1801; SPACE_ASSETS.md § Orders and distance, Ben 2026-12-02, NR-1284) - SIGNAL
/// DELAY IS RETIRED.** No section is added or removed: v83's pending-order words (u32
/// `next_space_order_id`, u32 count) stay in place and are written ZERO, the queue being
/// gone. Untrusted: a v106 stream with either word non-zero is refused whole. v105 and every
/// older stream carrying v83's section is read too (`k_world_save_version_pre_signal_retired`):
/// its pending orders are validated exactly as before and then DROPPED - an order that was
/// waiting for a signal is not applied on load; the nation reissues it, and it lands at once.
/// **107 (BL-1802; FINANCE.md § The monthly return) - THE SPACE BOOKS.** Appended last, after
/// v105's build queue (v106 adds no section), after a u32 count: every nation whose unbooked
/// upkeep holds a space part (`nation_component::space_unbooked`), ascending id, as (id, f64
/// space_unbooked) - 12 bytes. Untrusted: ids strictly ascending, each a nation of the stream;
/// each value finite, positive and never more than that nation's `upkeep_unbooked` (it is a
/// part of it). Refused whole otherwise. v106 is a STRICT PREFIX of v107 and is read too
/// (`k_world_save_version_pre_space_books`), as a world whose unbooked upkeep splits out no
/// space part (v105 and older as well): the return books the same, the overview's Space
/// segment reads zero until the next month.
/// **108 (Ben, 2026-12-02; BL-1798 (prospecting rework); DISCOVERY.md § Mapping, then
/// prospecting) - PROSPECTED PROVINCES.** Prospecting's unit is the province. Appended last,
/// after v107's space books, after a u32 count equal to the v86 section's: for each survey
/// knowledge record, in the v86 section's order, (nation, body, u32 n, n x u32 province id) -
/// the province ids that nation has prospected on that body, strictly ascending, each a
/// TILE of that body (a province id is one of its tiles; an id an in-play merge retired stays
/// a tile). Untrusted: refused whole on a count or a key that differs from the v86 section's,
/// an id out of order, or an id that is no tile of the body. The v86 section keeps its
/// shape: its region bytes are written DERIVED (a region reads prospected when every tile
/// of it lies in a prospected province) and read only from an older stream. v107 is a
/// STRICT PREFIX of v108 and is read too (`k_world_save_version_pre_province_prospects`):
/// its region bytes convert - a province reads prospected when every tile of it lay in a
/// prospected region (v106 and older as well).
/// **109 (Ben, 2026-12-03; BL-1819 (space designer tidy); SPACE_FLEETS.md § A space unit
/// is raised to a design) - SPACE DESIGN LABELS.** Appended last, after v108's prospected
/// provinces, after a u32 count: every nation holding a label on a space design
/// (`world::space_design_labels`), ascending id, as (id, u32 m, m x (u8 hull, u8 obsolete,
/// u32 len, len bytes name)). Untrusted: ids strictly ascending, each a nation of the stream;
/// m 1..space_hull_count; hulls strictly ascending, each holding a saved design of that
/// nation in the stream; obsolete 0 or 1; the name legal (`space_design_name_ok`); no label
/// at its default (no name and not obsolete). Refused whole otherwise. v108 is a STRICT
/// PREFIX of v109 and is read too (`k_world_save_version_pre_design_labels`), as a world in
/// which no design is named or obsolete (v107 and older as well).
/// **110 (Ben, 2026-12-03; BL-1828 (space raise build time); SPACE_FLEETS.md § Raising and
/// launching) - SPACE HULLS UNDER CONSTRUCTION.** Appended last, after v109's design labels,
/// after a u32 count: every `world::space_raises` order, ascending unit id, as (id, owner, u8
/// hull, 6 x u8 design, u8 state, node body, u8 node kind, station, f32 propellant, f32 hull
/// points, i32 crew, f32 upkeep, site, i32 days left, i32 days total) - 53 bytes. Untrusted:
/// ids strictly ascending, none a live space unit's id; the owner a nation of the stream; the
/// design valid for its hull; the state idle (a pad raise: the node a body's low orbit, no
/// station, the site non-null) or docked (a yard raise: the station a station of the stream,
/// the owner's, at the node, and the site that station); propellant in [0, tank], hull points
/// in (0, max], crew in [0, the pool cap], upkeep finite and >= 0; days total in [1, 3650] and
/// days left in [0, days total]. Refused whole otherwise. v109 is a STRICT PREFIX of v110 and
/// is read too (`k_world_save_version_pre_space_raises`), as a world with nothing under
/// construction (v108 and older as well).
/// **111 (Ben, 2026-12-06; BL-1840 (migration own nation monthly); POPULATION.md
/// § Migration) - THE MIGRATION CARRY.** Appended last, after v110's raise queue, after a
/// u32 count: every population centre whose `migration_carry_ppb` is non-zero, ascending
/// id, as (id, u32 carry). Untrusted: ids strictly ascending, each a centre of the stream;
/// the carry in [1, 1e9). Refused whole otherwise. v110 is a STRICT PREFIX of v111 and is
/// read too (`k_world_save_version_pre_migration_carry`), as a world whose every carry is
/// 0 (v109 and older as well).
/// **112 (Ben, 2026-12-06; BL-1841 (markets found and close); MARKETS.md § Markets are
/// founded and closed) - THE CARVE PRICING.** Appended last, after v111's migration carry:
/// `world::carve_pricing`, how generation priced its carve markets, so a market opened
/// after the carve is priced the same way. The body id; when it is not null, a u32
/// resource count (must equal `resource_count`), that many f32 template base prices, a
/// u32 count and that many u8 endemic good ids, then f32 source price and f32 distance
/// gain. Untrusted: the body a body of the stream; every price finite and >= 0; the
/// endemic ids strictly ascending and below `resource_count`, at most `resource_count`
/// of them; both endemic figures finite and >= 0. Refused whole otherwise. v111 is a
/// STRICT PREFIX of v112 and is read too (`k_world_save_version_pre_carve_pricing`), as
/// a world with no carve pricing recorded: it founds no market (v110 and older as well).
///
/// **113 (BL-1891, Ben 2026-12-12, RESOURCES.md § Era goods) - THE ERA GOODS, batteries and solar
/// panels.** `resource_type` gains `batteries` and `solar_panels` at the enum's tail, so
/// `resource_count` moves 56 -> 58 and every per-resource array is two elements longer; the
/// carve pricing's resource count is the stream's width. No section is added. v112 is read too
/// (`k_world_save_version_pre_era_goods`), every per-resource array 56 wide
/// (`k_resource_count_pre_era_goods`), the new goods zero and repriced from the authored table
/// as the kit goods are.
///
/// **114 (BL-1892, Ben 2026-12-12, RESOURCES.md § Era goods) - THE ERA GOODS, intelligence.** `resource_type` gains
/// one value at the enum's tail, so `resource_count` moves 58 -> 59 and every per-resource
/// array grows; the carve pricing's resource count is the stream's width. No section is added.
/// v113 is read too (`k_world_save_version_pre_intelligence`), every per-resource array 58 wide (`k_resource_count_pre_intelligence`), the new
/// goods zero and repriced from the authored table as the kit goods are.
///
/// **115 (BL-1893, Ben 2026-12-12, RESOURCES.md § Era goods) - the late Early Space chain: orbital crystals, superconductors, helium-3, nanomaterials, quantum processors and fusion cells.** `resource_type` gains
/// 6 values at the enum's tail, so `resource_count` moves 59 -> 65 and every per-resource
/// array grows; the carve pricing's resource count is the stream's width. No section is added.
/// v114 is read too (`k_world_save_version_pre_late_chain`), every per-resource array 59 wide (`k_resource_count_pre_late_chain`), the new
/// goods zero and repriced from the authored table as the kit goods are.
///
/// **116 (BL-1894, Ben 2026-12-12, RESOURCES.md § Era goods) - antimatter.** `resource_type` gains
/// one value at the enum's tail, so `resource_count` moves 65 -> 66 and every per-resource
/// array grows; the carve pricing's resource count is the stream's width. No section is added.
/// v115 is read too (`k_world_save_version_pre_antimatter`), every per-resource array 65 wide (`k_resource_count_pre_antimatter`), the new
/// good zero and repriced from the authored table as the kit goods are.
/// BL-1894: the first version whose per-resource arrays are 66 wide.
inline constexpr uint32_t k_world_save_version_antimatter = 116;

/// BL-1894: v115, every per-resource array 65 wide; otherwise the v116 layout.
inline constexpr uint32_t k_world_save_version_pre_antimatter = k_world_save_version_antimatter - 1;

/// BL-1893: the first version whose per-resource arrays are 65 wide.
inline constexpr uint32_t k_world_save_version_late_chain = 115;

/// BL-1893: v114, every per-resource array 59 wide; otherwise the v115 layout.
inline constexpr uint32_t k_world_save_version_pre_late_chain = k_world_save_version_late_chain - 1;

/// BL-1892: the first version whose per-resource arrays are 59 wide.
inline constexpr uint32_t k_world_save_version_intelligence = 114;

/// BL-1892: v113, every per-resource array 58 wide; otherwise the v114 layout.
inline constexpr uint32_t k_world_save_version_pre_intelligence = k_world_save_version_intelligence - 1;

/// BL-1891: the first version whose per-resource arrays are 58 wide.
inline constexpr uint32_t k_world_save_version_era_goods = 113;

/// BL-1891: v112, every per-resource array 56 wide; otherwise the v113 layout.
inline constexpr uint32_t k_world_save_version_pre_era_goods = k_world_save_version_era_goods - 1;

/// **117 (BL-1899 (N seats); MULTIPLAYER_PRINCIPLES.md § Seats) - THE SEAT SET.** Appended
/// last, after v116's antimatter width: `world::extra_seats`, the seats past the first
/// (`player_entity`, written at the head as ever), as a u32 count then that many ids in
/// seat order. Zero in single player (4 bytes). Untrusted: the count at most
/// `k_max_seats - 1`; each id a nation of the stream, not null, not `player_entity`, and
/// no id twice. Refused whole otherwise. v116 is a STRICT PREFIX of v117 and is read too
/// (`k_world_save_version_pre_seats`), as a world with one seat or none (v111 and older
/// as well).
/// **118 (BL-1882 (per-seat views); MULTIPLAYER_PRINCIPLES.md § Preserve now 5 and 6) - EACH
/// SEAT'S OWN VIEWS.** No section is added: v117's seat set section GROWS. After the seat
/// ids, for each seat past the first in seat order, that seat's `world::seat_views` entry:
/// a u32 count of fog mirror records, each (u32 body, u8 `survey_phase`, i32
/// regions_total, i32 regions_done, i32 ticks_remaining), ascending body; then a u32 count
/// of glimpse stamps, each (u32 body, i32 day tick), ascending body. The first seat's views
/// stay where they always were (`body_component::survey`, `world::body_last_glimpse_tick`),
/// so a single-player v118 stream is byte-identical to v117 bar the version word.
/// Untrusted: every body a body of the stream, strictly ascending, each count at most the
/// stream's body count; a phase `hidden`, `scanning` or `surveyed` (never the retired
/// probe's byte); 0 <= regions_done <= regions_total <= the body's survey region count;
/// `ticks_remaining` `k_survey_ticks_orbit_mapped` while scanning, else 0; `surveyed`
/// with every region done. Refused whole otherwise. v117 is read too
/// (`k_world_save_version_pre_seat_views`), every seat past the first with no view of its
/// own yet - an old save's views load into the FIRST seat's slots, which is where they were.
///
/// BL-1882: the first version whose seat set section carries each seat's views.
inline constexpr uint32_t k_world_save_version_seat_views = 118;

/// BL-1882: v117, the seat set with no views.
inline constexpr uint32_t k_world_save_version_pre_seat_views = k_world_save_version_seat_views - 1;

/// **119 (BL-1880 (dropped-seat AI); MULTIPLAYER_PRINCIPLES.md § A dropped seat) - THE SEATS
/// HELD BY THE RIVAL LAYER.** Appended last, after the seat set (and v118's views): `world::rival_held_seats`,
/// the seats whose human has dropped, as a u32 count then that many ids, ascending. Zero
/// outside a drop (4 bytes). Untrusted: the count at most `k_max_seats - 1`; each id one of
/// the stream's `extra_seats`, strictly ascending (so no id twice). Refused whole otherwise.
/// v118 is a STRICT PREFIX of v119 and is read too (`k_world_save_version_pre_rival_held`),
/// as a world where no seat is held (v117 and older as well).
///
/// **120 (NR-1412; MULTIPLAYER_PRINCIPLES.md § A dropped seat) - THE RESEARCH QUEUES KEPT FOR
/// THE HELD SEATS.** Appended last, after v119's section: for each seat in `rival_held_seats`,
/// in that order, the queue its human left at the handover (`world::rival_held_research`):
/// a u32 count then that many u16 Digitisation node indices, then a u32 count then that many
/// u16 Early Space node indices. Nothing outside a drop (zero bytes). Untrusted: each count at
/// most its tree's `node_count`, each index below it. Refused whole otherwise. v119 is a
/// STRICT PREFIX of v120 and is read too (`k_world_save_version_pre_held_research`): each
/// held seat then keeps an empty queue, so its rejoin drops everything the layer queued.

/// NR-1412: the first version carrying the held seats' research queues (see above).
inline constexpr uint32_t k_world_save_version_held_research = 120;

/// NR-1412: v119, a strict prefix of v120.
inline constexpr uint32_t k_world_save_version_pre_held_research = k_world_save_version_held_research - 1;

/// **121 (Ben, 2026-12-12; BL-1885 (qualification ladder); POPULATION.md § Qualification) -
/// THE QUALIFICATION SCORE.** Appended last, after v120's held research queues: a u32 count, then
/// per nation in ascending id, (id, f32 `nation_component::qualification_score`, f32
/// `qualification_base`). Untrusted: ids strictly ascending, each a nation of the stream,
/// the count at most the stream's nations; each score either the unseeded sentinel (-1) or
/// finite and >= 0; each base finite and >= 0.
/// Refused whole otherwise. v120 is a STRICT PREFIX of v121 and is read too
/// (`k_world_save_version_pre_qualification_score`), as a world whose every score is
/// unseeded: the next economy step seeds it from the nation's qualification fraction
/// (v119 and older as well).

/// BL-1885: the first version carrying the qualification score section (see above).
inline constexpr uint32_t k_world_save_version_qualification_score = 121;

/// BL-1885: v120, a strict prefix of v121.
inline constexpr uint32_t k_world_save_version_pre_qualification_score = k_world_save_version_qualification_score - 1;

/// **122 (BL-1920, Ben 2026-12-15; TRADE.md § Trade between bodies: rockets) - ROCKETS.**
/// `resource_type` gains rockets at the enum's tail, so `resource_count` moves 66 -> 67 and every
/// per-resource array grows. Appended last, after v121's section:
///   - a u32 count of Launchpads with a rocket field off its default, ascending id, each
///     (id, f32 rockets, u8 one way 0/1, u8 boost method);
///   - u32 `next_rocket_id`;
///   - a u32 count of `rocket_orders`, ascending id, each (u32 id, nation, from pad, to pad,
///     u8 resource, f32 units a month, f32 units flown of it this month);
///   - a u32 count of `rocket_flights`, ascending id, each (u32 id, nation, u8 kind, u8 phase,
///     u8 one way, from pad, to pad, from body, to body, node (id, u8), next (id, u8), i32 hop
///     days, i32 colonists, tile, u32 cargo count, then per good (u8 resource, f32 qty, source
///     market, f32 cost)).
/// Untrusted: every pad a Launchpad of the stream; rockets in [0, `k_pad_rockets_max`]; ids
/// nonzero, strictly ascending and below the next id, none held by both maps; nations and bodies
/// the stream's; a named pad may since be gone, so only null is refused where one is required;
/// quantities finite, positive, at most `k_rocket_qty_max`; cargo goods distinct. Refused whole
/// otherwise. v121 is read too (`k_world_save_version_pre_rockets`): arrays 66 wide, no rocket.
/// BL-1924: the Hauler and Lander hulls retire at this version. A stream older than v122 is
/// converted once it has read whole (`retire_carrier_hulls`, offworld_base.hpp): colonists
/// aboard go to their nation's most populous home centre, the crews of those hulls (flying or
/// under construction) rejoin its astronaut pool, cargo aboard goes back on its source shelf,
/// and the designs, labels, units and raise orders of those hulls are dropped.
///
/// **123 (BL-1867, PRODUCTION.md § Extraction methods) - ENGINES AND AUTOMOBILES.**
/// `resource_type` gains two values at the enum's tail, so `resource_count` moves 67 -> 69 and
/// every per-resource array grows. No section is added: an extraction site's method is the
/// `recipe` field every building record already carries, `no_recipe` being a hand-dug site,
/// which is what every older site stores. v122 is read too (`k_world_save_version_pre_engines`),
/// every per-resource array 67 wide (`k_resource_count_pre_engines`), the two new goods zero and
/// repriced from the authored table as the kit goods are.
///
/// **124 (BL-1931, PRODUCTION.md § Upgrades are buildings) - UPGRADE SITES.**
/// A trailing section after the rockets: u32 count, then per building off the defaults its id
/// (ascending), `replaces` and `bill_permille`, 12 bytes. The building must be a works or a
/// mine; a replaced building still standing must be another of its type on the same tile, claimed once, and
/// the claimant still a site; the share is 1..1000. Refused whole otherwise. v123 is read too
/// (`k_world_save_version_pre_upgrade_sites`): its strict prefix, every building at the defaults.
/// BL-1931: the first version carrying upgrade sites (see above).
inline constexpr uint32_t k_world_save_version_upgrade_sites = 124;

/// BL-1931: v123, the v124 layout without the section.
inline constexpr uint32_t k_world_save_version_pre_upgrade_sites = k_world_save_version_upgrade_sites - 1;

/// **125 (BL-1868 (MILITARY_STANDING_WANTS); MARKETS.md § The one held stock) - THE SHQ
/// STOCKPILES.** Appended last, after v124's upgrade sites: a u32 count of `world::shqs` records,
/// ascending site id, each (site - the nation's capital tile, or its base's on another world (NR-1452) - nation, u8 settled 0/1, u8 good count, then per good ascending
/// (u8 resource, f32 stock, f32 target, f32 cap, f32 intake, f32 drawn, f32 drawn_last,
/// f32 limit: -1 none)) - only the goods with any figure nonzero or a limit set; then (BL-1940) a u32
/// count of `world::shq_supply_units`, ascending nation id, each (nation, u32 units). Untrusted: site ids strictly ascending, each a
/// tile of the stream; each nation a nation of the stream; goods strictly ascending, each a
/// military good (`shq_good`); every figure finite and >= 0, target, cap and limit at most 1e7,
/// a limit may be exactly -1; supply nations strictly ascending, of the stream, units at most 10000.
/// Refused whole otherwise. v124 is a STRICT PREFIX of v125 and is read too
/// (`k_world_save_version_pre_shq`), as a world with no SHQ record: the next `sync_shqs`
/// stands an empty one at each capital (no stock, unsettled: a rival's takes the default
/// settings at its first intake pass, a player's waits for its player).
///
/// **128 (Ben, 2026-12-28; SPACE_ASSETS.md § The orbital market, § The Dock) - ORBITAL MARKETS.**
/// (126 and 127 are claimed by another branch.) Appended last, after v125's SHQ stockpiles: a u32
/// count of `world::orbital_markets`, ascending body id, each (body, then per good of
/// `k_orbital_goods` in order: f32 base price, price, stock, monthly use, the month's buying,
/// monthly deliveries);
/// a u32 count of `world::station_dock_used`, ascending, each (station, f32); a u32 count of
/// `world::orbital_sales`, ascending, each (nation, f32); and a u32 count of the flights with a
/// station on their way, ascending, each (flight id, u8 flags: 1 to_station, 2 relayed; relay
/// id); then a u32 count of `world::rocket_holds`, ascending, each (nation, market, u32 good, f32
/// left, f32 a month, source market). Untrusted: ids strictly ascending, a body, nation or flight of the stream; figures finite
/// and >= 0; a lander never has a station. Refused whole otherwise. v125 is a STRICT PREFIX of
/// v128 and is read too (`k_world_save_version_pre_orbital`): the next month opens the markets.
/// Every stream's retired station modules are converted as it is read (`retire_station_modules`,
/// stations.hpp): a Fuel depot becomes a Dock, the others leave their slots empty.
///
/// **129 (Ben, 2026-12-29; SPACE_ASSETS.md § The station) - STATION PARTS FITTED BY THE DAY.**
/// Appended last: a u32 count of the assets with `space_asset::fit_days` above zero, ascending,
/// each (asset id, i32 days). Untrusted: a station part of the stream, in transit or being
/// moved, not lost; days in [1, k_station_fit_days_max]. Then THE CONSCRIPTS (MILITARY.md
/// § Conscripts): a u32 count, then ascending each (unit id, i32 thousandths of a regular's
/// strength in [1, 1000]) of a class-sized unit ashore or aboard. Refused whole otherwise. v128 is a STRICT
/// PREFIX and is read too: its parts land at their month's close, as they were launched to.
///
/// **130 (Ben, 2026-12-31; MILITARY.md § Conscripts) - CONSCRIPTS CALLED UP.** Appended last: a u32
/// count of `world::conscript_musters` in issue order, each (nation id, u32 province, tile id, i32
/// units, i32 days left). Untrusted: a nation and a tile of the stream; units and days in
/// [1, k_conscript_units_limit]. Refused whole otherwise. v129 is a STRICT PREFIX and is read too:
/// nothing is under way in it.
///
/// **131 (BL-1968, NATION_DEED_RECORD; RESEARCH.md § Quests key the next age) - THE DEED
/// RECORD.** Appended last, after v130's call-ups: a u32 count of `world::nation_deeds`
/// records that hold anything, ascending nation id, each (nation, u8 counter count, that many u16
/// months in a row, u32 marks). Untrusted: ids strictly ascending, each a nation of the stream; the
/// counter count at most this build's; months at most 1200; no unknown mark bit; no empty record.
/// Refused whole otherwise. v130 is a STRICT PREFIX of v131 and is read too
/// (`k_world_save_version_pre_deeds`): every record empty, so every run starts at 0. The branch wrote it
/// as v128 until the merge of 2026-12-31; no such stream is read.
inline constexpr uint32_t world_save_version = 131;

/// BL-1968: the first version carrying the deed record (see above).
inline constexpr uint32_t k_world_save_version_deeds = 131;

/// BL-1968: v130, a strict prefix of v131.
inline constexpr uint32_t k_world_save_version_pre_deeds = 130;

/// BL-1968: the longest run a stream may carry, months.
inline constexpr uint16_t k_deed_months_max = 1200;

/// The first version carrying the call-ups (see above).
inline constexpr uint32_t k_world_save_version_conscript_musters = 130;

/// The first version carrying the fitting days (see above).
inline constexpr uint32_t k_world_save_version_fit_days = 129;

/// The most days one part may have left: ten years.
inline constexpr int32_t k_station_fit_days_max = 3600;

/// The first version carrying the orbital markets (see above).
inline constexpr uint32_t k_world_save_version_orbital = 128;

/// v125, the v128 layout without the section.
inline constexpr uint32_t k_world_save_version_pre_orbital = 125;

/// BL-1868: the first version carrying the SHQ stockpile section (see above).
inline constexpr uint32_t k_world_save_version_shq = 125;

/// BL-1868: v124, a strict prefix of v125.
inline constexpr uint32_t k_world_save_version_pre_shq = k_world_save_version_shq - 1;

/// BL-1867: the first version whose per-resource arrays are 69 wide.
inline constexpr uint32_t k_world_save_version_engines = 123;

/// BL-1867: v122, every per-resource array 67 wide; otherwise the v123 layout.
inline constexpr uint32_t k_world_save_version_pre_engines = k_world_save_version_engines - 1;

/// BL-1920: the first version carrying rockets (see above), 67 wide.
inline constexpr uint32_t k_world_save_version_rockets = 122;

/// BL-1920: v121, 66 wide, no rocket section.
inline constexpr uint32_t k_world_save_version_pre_rockets = k_world_save_version_rockets - 1;

/// BL-1880: the first version carrying the rival-held seats section (see above).
inline constexpr uint32_t k_world_save_version_rival_held = 119;

/// BL-1880: v118, a strict prefix of v119.
inline constexpr uint32_t k_world_save_version_pre_rival_held = k_world_save_version_rival_held - 1;

/// BL-1899: the first version carrying the seat set section (see above).
inline constexpr uint32_t k_world_save_version_seats = 117;

/// BL-1899: v116, a strict prefix of v117.
inline constexpr uint32_t k_world_save_version_pre_seats = k_world_save_version_seats - 1;

/// BL-1841: the first version carrying the carve pricing section (see above).
inline constexpr uint32_t k_world_save_version_carve_pricing = 112;

/// BL-1841: v111, a strict prefix of v112.
inline constexpr uint32_t k_world_save_version_pre_carve_pricing = k_world_save_version_carve_pricing - 1;

/// BL-1840: the first version carrying the migration carry section (see above).
inline constexpr uint32_t k_world_save_version_migration_carry = 111;

/// BL-1840: v110, a strict prefix of v111.
inline constexpr uint32_t k_world_save_version_pre_migration_carry = k_world_save_version_migration_carry - 1;

/// BL-1828: the first version carrying the space raise queue section (see above).
inline constexpr uint32_t k_world_save_version_space_raises = 110;

/// BL-1828: v109, a strict prefix of v110.
inline constexpr uint32_t k_world_save_version_pre_space_raises = k_world_save_version_space_raises - 1;

/// BL-1819: the first version carrying the space design labels section (see above).
inline constexpr uint32_t k_world_save_version_design_labels = 109;

/// BL-1819: v108, a strict prefix of v109.
inline constexpr uint32_t k_world_save_version_pre_design_labels = k_world_save_version_design_labels - 1;

/// BL-1802: the first version carrying the space-books section (see above).
inline constexpr uint32_t k_world_save_version_space_books = 107;

/// BL-1802: v106, a strict prefix of v107.
inline constexpr uint32_t k_world_save_version_pre_space_books = k_world_save_version_space_books - 1;

/// BL-1801: the first version whose v83 order-queue words are always zero (see above).
inline constexpr uint32_t k_world_save_version_signal_retired = 106;

/// BL-1801: v105, whose v83 section may still carry pending orders.
inline constexpr uint32_t k_world_save_version_pre_signal_retired = k_world_save_version_signal_retired - 1;

/// BL-1798: the first version carrying the prospected provinces section (see above).
inline constexpr uint32_t k_world_save_version_province_prospects = 108;

/// BL-1798: v107, a strict prefix of v108 - prospecting was by region.
inline constexpr uint32_t k_world_save_version_pre_province_prospects = k_world_save_version_province_prospects - 1;

/// BL-1772: the first version in which an occupier owns the ground it took (see above).
inline constexpr uint32_t k_world_save_version_occupier_owns = 104;

/// BL-1772: v103, whose occupation pairs name the occupier over the owner's ground.
inline constexpr uint32_t k_world_save_version_pre_occupier_owns = k_world_save_version_occupier_owns - 1;

/// BL-1637: the first version carrying the pad-boost section (see above).
inline constexpr uint32_t k_world_save_version_launch_boost = 96;

/// BL-1678: the first version carrying the unit stocks section (see above).
inline constexpr uint32_t k_world_save_version_unit_stocks = 100;

/// BL-1678: v99, a strict prefix of v100.
inline constexpr uint32_t k_world_save_version_pre_unit_stocks = k_world_save_version_unit_stocks - 1;

/// BL-1737: the first version carrying the army groups section (see above).
inline constexpr uint32_t k_world_save_version_army_groups = 101;

/// BL-1737: v100, a strict prefix of v101.
inline constexpr uint32_t k_world_save_version_pre_army_groups = k_world_save_version_army_groups - 1;

/// BL-1748: the first version whose land units are sized by class (see above).
inline constexpr uint32_t k_world_save_version_land_establishment = 102;

/// BL-1748: v101, a strict prefix of v102 - no land unit counts its class's elements.
inline constexpr uint32_t k_world_save_version_pre_land_establishment = k_world_save_version_land_establishment - 1;

/// BL-1749: the first version carrying the sub-unit section (see above).
inline constexpr uint32_t k_world_save_version_sub_units = 103;

/// BL-1749: v102, a strict prefix of v103 - no unit has fought in sub-units.
inline constexpr uint32_t k_world_save_version_pre_sub_units = k_world_save_version_sub_units - 1;
/// The build queue (Ben, 2026-11-25): the first version carrying its section (see above).
inline constexpr uint32_t k_world_save_version_build_queue = 105;

/// The build queue: v104, a strict prefix of v105.
inline constexpr uint32_t k_world_save_version_pre_build_queue = k_world_save_version_build_queue - 1;

/// The build queue: the most orders a stream may carry (a guard on untrusted input, far
/// above any order a player gives).
inline constexpr uint32_t k_build_queue_max = 65536;

/// BL-1637: v95, a strict prefix of v96.
inline constexpr uint32_t k_world_save_version_pre_launch_boost = k_world_save_version_launch_boost - 1;

/// BL-1642: the first stream whose econ ticks are months. Every game save below it is
/// refused (`read_save_game`).
inline constexpr uint32_t k_world_save_version_monthly = 95;

/// The space-mechanics merge: the first version stacking the naval/missile line and the
/// space line.
inline constexpr uint32_t k_world_save_version_space_merge = 93;

/// Is @p version one of the space-mechanics line's own streams this build still reads?
/// v84..v87 and v90..v92 (its v81..v83, v88 and v89 collide with this line's).
inline constexpr bool world_stream_is_space_line(uint32_t version)
{
    return (version >= 84 && version <= 87) || (version >= 90 && version <= 92);
}

/// Does a world stream of @p version carry the space-line section the space line
/// introduced at its version @p first? Every v93-on stream; a readable space-line stream
/// from @p first on.
inline constexpr bool world_stream_has_space_section(uint32_t version, uint32_t first)
{
    return version >= k_world_save_version_space_merge
        || (world_stream_is_space_line(version) && version >= first);
}

/// BL-1431: the first version carrying the missile section.
inline constexpr uint32_t k_world_save_version_missiles = 89;

/// BL-1431: v88, a strict prefix of v89.
inline constexpr uint32_t k_world_save_version_pre_missiles = 88;

/// The space merge: v89, this line's last stream before the space sections joined it.
inline constexpr uint32_t k_world_save_version_pre_space_merge = 89;

/// Does a world stream of @p version carry the v89 missile section? v89 on (not the
/// space line).
inline constexpr bool world_stream_has_missiles(uint32_t version)
{
    return version >= k_world_save_version_missiles && !world_stream_is_space_line(version);
}

/// BL-1431: how many sentiment factor kinds a stream of @p version can name. v89 added
/// `nuclear_used` (kind 20); an older stream naming it was not written by any build.
inline constexpr std::size_t world_stream_sentiment_kinds(uint32_t version)
{
    return world_stream_has_missiles(version) ? sentiment_factor_count : 20;
}

/// The naval merge: the first version stacking every section, 56 wide.
inline constexpr uint32_t k_world_save_version_stacked = 88;

/// POPULATION_GROWTH_RATE: the first version carrying the growth-carry section.
inline constexpr uint32_t k_world_save_version_growth_carry = 82;

/// POPULATION_GROWTH_RATE: the version before it on this line, a strict prefix of it.
inline constexpr uint32_t k_world_save_version_pre_growth_carry = 80;

/// BL-1562: the first version carrying the ended-nations section (see above).
inline constexpr uint32_t k_world_save_version_ended = 83;

/// BL-1562: v82, a strict prefix of v83.
inline constexpr uint32_t k_world_save_version_pre_ended = k_world_save_version_growth_carry;

/// ---- THE SPACE-MECHANICS LINE, as that branch wrote it (its own numbering; see v93) ----
/// **81 (BL-1583 station model, BL-1585 astronauts; SPACE_ASSETS.md § Space stations,
/// § Astronauts) — THE STATIONS.** `space_asset_class` gains `station_core` (4), read in
/// the v51 asset section from v81 only; `building_type` gains `astronaut_training_centre`
/// (14). Appended last, each after a u32 count: (1) every station ascending id, as (id,
/// owner, core, node body, u8 node kind, u8 level, u32 n = width x height, n x slot id);
/// (2) every asset whose station fields differ from the defaults, ascending id, as (id,
/// station, i32 slot, u8 module, i32 crew, i32 refit_done_tick); (3) every nation holding
/// templates, ascending, as (id, u32 m, m x (str name, u8 level, u32 n, n x u8 kind)),
/// names strictly ascending; (4) every nation with astronauts, ascending, as (id, i32
/// count in [1, k_astronaut_pool_max]). Cross-checked whole: a station's core is its own
/// station_core asset at its node, centred; each slot names a live module of the station
/// at that index; a live module or truss names a live station; refused whole otherwise.
/// v80 is a STRICT PREFIX of v81 and is read too (`k_world_save_version_pre_stations`),
/// as a world with no station, no template and empty pools.
///
/// **82 (BL-1612, RESEARCH.md / ERAS.md § Far-space technology) — THE EARLY SPACE
/// TREE.** Appended last, after a u32 count: every nation whose tech state holds an
/// Early Space node or queues one, ascending id, as (id, u32 node count, ceil(count /
/// 32) x u32 held words, u32 n, n x u16 queued node). Each names a nation with a
/// nation_tech entry; count <= this build's `io::es::node_count`, no bit past it,
/// every queued node in the tree, queued once and not held, the record not empty.
/// Refused whole otherwise. v81 is a STRICT PREFIX of v82 and is read too
/// (`k_world_save_version_pre_early_space`), as a world with no Early Space progress.
///
/// MERGE NOTE (BL-1612): this lane's bump is the ONE block here - the doc paragraph
/// above, `world_save_version`, the two `k_world_save_version_*early_space` constants
/// below, the one accepted-version line in `read_world_snapshot`, and the one section
/// at the end of the writer and of the reader. A parallel bump renumbers these only.
/// **83 (BL-1581 orbital slots, BL-1586 satellite roles, BL-1587 signal delay;
/// SPACE_ASSETS.md § The orbital graph, § Satellites, § Signal delay) — THE SPACE NODES
/// AND THE PENDING ORDERS.** Appended last: (1) after a u32 count equal to the asset
/// store's size, every asset ascending id as (id, node body, u8 node kind, u8 role); (2)
/// u32 `next_space_order_id`, then after a u32 count every pending order in queue order as
/// (u32 id, i32 due tick, nation, u8 verb, u8 cls, u8 role, node body, u8 node kind,
/// subject, i32 slot, i32 slot_to, u8 module, str name, u8 layout level, u32 n, n x u8
/// layout kind). Cross-checked whole: a node names the asset's own body and agrees with
/// its legacy slot (surface node <-> surface slot); a live station part sits at its
/// station's node; a role is in range and `none` for every non-satellite; an order's ids
/// strictly ascend below `next_space_order_id`, its nation is a nation, its verb one the
/// signal delays, every enum in range, its name at most 64 bytes, its layout at most a
/// 9x7 grid, its due tick non-negative, at most 4096 orders (v106 retires the queue: its
/// words are then always zero, and an older stream's orders are dropped on read). Refused whole
/// otherwise. v82 is a STRICT PREFIX of v83 and is read too, as is v81
/// (`k_world_save_version_pre_space_nodes`), its nodes DERIVED (a station part at its
/// station's node, a surface asset at its body's surface, any other at its body's low
/// orbit), every role `none` and the queue empty.
///
/// ---- MERGE NOTE (sprint 65): the version number, its constants and the reader's
/// accepted-version list are kept together here and in ONE comment-marked spot of
/// world_save.cpp (`k_world_save_version_pre_space_nodes`). A parallel bump (BL-1612)
/// renumbers by appending after this one.
///
/// ===== BEGIN BL-1594 / BL-1595 VERSION BUMP (space units) — ONE BLOCK ===========
/// **84 (BL-1594 designs, BL-1595 movement; SPACE_FLEETS.md) — THE SPACE UNITS.**
/// Appended last, each after a u32 count: (1) every nation holding a space-unit design,
/// ascending id, as (id, u32 m, m x (u8 hull, 6 x u8 item))), hulls strictly ascending;
/// (2) every space unit ascending id, as (id, owner, u8 hull, 6 x u8 item, u8 state,
/// node body, u8 node kind, dest body, u8 dest kind, i32 days_remaining, station, f32
/// propellant, f32 cargo, f32 hull_points, i32 crew, f32 upkeep, i32 unpaid_quarters);
/// (3) every station with Fuel-depot stock, ascending id, as (id, f32 stock). Each
/// design is a well-formed design of its hull (`evaluate_space_design(...).valid`); a
/// unit names a nation, a node of a non-star body, its state consistent (in transit:
/// days >= 1 and a valid dest unlike its node; otherwise days 0 and dest == node;
/// docked: a station of its owner at its node; otherwise no station; landed: a Lander
/// at a surface; idle: an orbital node), propellant in [0, tank], cargo in [0, cap],
/// hull points in (0, max], crew in [0, pool max], upkeep finite >= 0, unpaid in
/// [0, k_space_quarters_to_loss_ceiling); a stock names a live station, finite, in
/// (0, k_space_depot_stock_max]. Refused whole otherwise. v83 is a STRICT PREFIX of
/// v84 and is read too (`k_world_save_version_pre_space_units`), as a world with no
/// designs, no units and empty depots. MERGE NOTE: a parallel lane's bump renumbers
/// this block (the paragraph, the two constants below, the accepted-version line in
/// `read_world_snapshot`, and the one section at the end of the writer and reader).

/// BL-1594: the first version carrying the space-unit section (see above).
inline constexpr uint32_t k_world_save_version_space_units = 84;

/// BL-1594: v83, a strict prefix of v84.
inline constexpr uint32_t k_world_save_version_pre_space_units = k_world_save_version_space_units - 1;
/// ===== END BL-1594 / BL-1595 VERSION BUMP ======================================

/// ===== BEGIN BL-1597 VERSION BUMP (space battles) — ONE BLOCK ===================
/// **85 (BL-1597; SPACE_FLEETS.md § Battles) — THE SPACE BATTLES.** Appended last,
/// after the space units: u32 `next_space_battle_id`, then after a u32 count every
/// battle ascending id as (u32 id, node body, u8 node kind, u8 state, i32 opened_tick,
/// i32 days, f32 mass_destroyed, 2 x side (nation, i32 units_lost, i32 crew_lost, i32
/// modules_lost, i32 stations_lost, f32 damage_landed, u8 end), u32 n, n x withdrawal
/// (unit, dest body, u8 dest kind), u32 m, m x (module, f32 damage)). Cross-checked
/// whole: ids strictly ascend below `next_space_battle_id`, at most
/// `k_space_battles_max`; the node a non-star body's, every enum in range; the two
/// nations distinct, ascending, both nations; every tally >= 0, every float finite
/// >= 0; an OPEN battle has both ends `holding` and is the only open one for its
/// (node, pair); a DECIDED one has at least one end not `holding`; a PEACE one both
/// `holding`; only an open battle carries withdrawals or module damage; a withdrawal
/// names a unit, ascending, its dest a valid node unlike the battle's, and the unit,
/// when it still exists (upkeep may have lost it), is one side's, at the node, not in
/// transit (a surface dest for a Lander only); a damage row names a module, ascending,
/// its damage in (0, 1e9], and the module, when it still exists and is not lost, is a
/// Defence module of a station of one side at the node. Refused whole otherwise. v84 is a STRICT PREFIX of v85 and is read too
/// (`k_world_save_version_pre_space_battles`), as a world with no battles. MERGE NOTE:
/// a parallel lane's bump renumbers this block (the paragraph, the version, the two
/// constants below, the accepted-version line in `read_world_snapshot`, and the one
/// section at the end of the writer and reader).

/// BL-1597: the first version carrying the space-battle section (see above).
inline constexpr uint32_t k_world_save_version_space_battles = 85;

/// BL-1597: v84, a strict prefix of v85.
inline constexpr uint32_t k_world_save_version_pre_space_battles = k_world_save_version_space_battles - 1;
/// ===== END BL-1597 VERSION BUMP ================================================
/// ===== BEGIN BL-1600 VERSION BUMP (mapping then prospecting) — ONE BLOCK ========
/// **86 (BL-1600; DISCOVERY.md § Mapping, then prospecting) — SURVEY KNOWLEDGE.**
/// Appended last, after a u32 count: every (nation, body) record of
/// `world::survey_knowledge`, keys strictly ascending, as (nation, body, i32
/// regions_total, i32 regions_mapped, regions_total x u8 prospected). Each names a
/// nation and a body survey knowledge applies to (`survey_knowledge_applies`: not the
/// star, not the home world, a grid); regions_total equals the body's
/// `survey_region_count`; regions_mapped in [1, regions_total]; each prospected byte
/// 0 or 1, and 1 only below regions_mapped. Refused whole otherwise. v85 is a STRICT
/// PREFIX of v86 and is read too (`k_world_save_version_pre_prospecting`), as a world
/// nobody has mapped off the home world. MERGE NOTE: a parallel lane's bump renumbers
/// this block (this paragraph, `world_save_version`, the two constants below, the
/// accepted-version line in `read_world_snapshot`, and the one section at the end of
/// the writer and reader).
inline constexpr uint32_t k_world_save_version_prospecting = 86;

/// BL-1600: v85, a strict prefix of v86.
inline constexpr uint32_t k_world_save_version_pre_prospecting = k_world_save_version_prospecting - 1;
/// ===== END BL-1600 VERSION BUMP ================================================
/// ===== BEGIN BL-1596 VERSION BUMP (space convoys) — ONE BLOCK ===================
/// **87 (BL-1596; SPACE_FLEETS.md § Space convoys) — THE CARGO ABOARD.** Appended
/// last, after a u32 count: every `space_haul` ascending unit id, as (unit id, owner,
/// u8 phase, u8 cargo good, src_market, u32 convoy, dest_market, target body, u8
/// target kind, home body, u8 home kind) — 32 bytes. Each names a live space unit of
/// its owner (a nation); a carrier (Hauler or Lander); a good in range; a live source
/// market; nodes of non-star bodies. HELD: cargo aboard > 0, convoy 0, no destination.
/// OUTBOUND: a Hauler with cargo > 0, a live destination market, its convoy a live,
/// unarrived SPACE convoy of the owner at speed 0 carrying exactly the cargo aboard to
/// that market and named by no other record, target and home both low orbits.
/// RETURNING: a Hauler with no cargo, convoy 0, a live destination market, target ==
/// home, a low orbit. Refused whole otherwise. (Cargo with no record is inert mass, as
/// a v86 stream's staged cargo reads.) BL-1923: from v122 the count is always 0, and every
/// record read is DROPPED: an outbound record's convoy lands at its destination market at once,
/// and the unit stays with nothing aboard. v86 is a STRICT PREFIX of v87 and is read too
/// (`k_world_save_version_pre_space_convoys`), as a world with nothing aboard.
/// MERGE NOTE: a parallel lane's bump renumbers this block (this paragraph, the three
/// constants below, the accepted-version line in `read_world_snapshot`, and the one
/// section at the end of the writer and reader).

/// BL-1596: the first version carrying the space-convoy section (see above).
inline constexpr uint32_t k_world_save_version_space_convoys = 87;

/// BL-1596: v86, a strict prefix of v87.
inline constexpr uint32_t k_world_save_version_pre_space_convoys = k_world_save_version_space_convoys - 1;
/// ===== END BL-1596 VERSION BUMP =================================================
/// ===== BEGIN BL-1598 VERSION BUMP (debris) — ONE BLOCK ===========================
/// **88 (BL-1598; SPACE_ASSETS.md § Debris, SPACE_FLEETS.md § Battles) — DEBRIS AND
/// THE STALL.** Appended last, three lists each after a u32 count: (1) every debris
/// level ascending node, as (body, u8 kind, f32 level) — 9 bytes; (2) every space
/// asset with wear above zero ascending id, as (id, f32 wear) — 8 bytes; (3) every
/// battle with quiet days above zero ascending id, as (u32 id, i32 quiet_days) — 8
/// bytes. A level names an orbital node (not a surface) of a non-star body, nodes
/// strictly ascending, at most `k_space_debris_nodes_max`, finite in
/// (`k_space_debris_floor`, `k_space_debris_max`]; a wear names a satellite or
/// station core, ids strictly ascending, finite in (0, 1); a quiet count names an
/// OPEN battle, ids strictly ascending, in [1, `k_space_battle_stall_max`]. The
/// space-battle section accepts the `standoff` state (3) from this version on (both
/// ends holding, nothing withdrawing, no module damage). Refused whole otherwise. v87
/// is a STRICT PREFIX of v88 and is read too (`k_world_save_version_pre_debris`), as a
/// world with no debris, no wear and no quiet days. MERGE NOTE: a parallel lane's bump
/// renumbers this block (this paragraph, `world_save_version`, the two constants
/// below, the accepted-version line in `read_world_snapshot`, and the one section at
/// the end of the writer and reader).

/// BL-1598: the first version carrying the debris section (see above).
inline constexpr uint32_t k_world_save_version_debris = 88;

/// BL-1598: v87, a strict prefix of v88.
inline constexpr uint32_t k_world_save_version_pre_debris = k_world_save_version_debris - 1;
/// ===== END BL-1598 VERSION BUMP =================================================
/// ===== BEGIN BL-1599 VERSION BUMP (blockade and bombardment) — ONE BLOCK ========
/// **89 (BL-1599; SPACE_FLEETS.md § Bombardment and fire at orbit) — THE STANDING
/// BOMBARD ORDERS.** Appended last, after a u32 count: every `space_bombard_order`
/// ascending unit id, as (unit id, u8 kind, u32 target) — 9 bytes. Each names a live
/// space unit whose owner is a nation; the kind in range; the target non-zero. (The
/// target's existence and hostility are re-read each day, which drops an order whose
/// target is gone, so the stream does not require them.) Blockade is derived and the
/// battery is a building in the building store: neither adds bytes. Refused whole
/// otherwise. v88 is a STRICT PREFIX of v89 and is read too
/// (`k_world_save_version_pre_space_bombard`), as a world with no orders. The
/// building-type gate now admits `orbital_defence_battery` (no older writer can name
/// it; the BL-1426 precedent). MERGE NOTE: a parallel lane's bump renumbers this block (this
/// paragraph, the three constants below, the accepted-version line in
/// `read_world_snapshot`, and the one section at the end of the writer and reader).

/// BL-1599: the first version carrying the bombard-order section (see above).
inline constexpr uint32_t k_world_save_version_space_bombard = 89;

/// BL-1599: v88, a strict prefix of v89.
inline constexpr uint32_t k_world_save_version_pre_space_bombard = k_world_save_version_space_bombard - 1;
/// ===== END BL-1599 VERSION BUMP =================================================
/// ===== BEGIN BL-1601 VERSION BUMP (off-world bases) — ONE BLOCK =================
/// **90 (BL-1601; NATIONS.md § Off-world bases) — BASES AND COLONISTS.** Appended
/// last: a u32 count, then every `world::offworld_bases` record ascending centre id
/// as (centre, i32 founded_tick, i32 unfed_quarters) — 12 bytes; then a u32 count,
/// then every `world::space_colonists` entry of a LIVE unit ascending unit id as
/// (unit, i32 colonists) — 8 bytes. A base names a live population centre on a
/// tile of a non-star body other than the home world; founded_tick >= 0;
/// unfed_quarters in [0, k_offworld_unfed_max]. A colonist entry names a live
/// Lander, carrying 1 .. its design's passenger berths. Refused whole otherwise. From v122
/// the colonist count is always 0 (BL-1924: nobody rides aboard a unit) and any other is
/// refused; an older stream's colonists are put home on load (the v122 paragraph).
/// Everything else a base is — its ground, its centre, its market, its provinces —
/// rides the stores that already carry them. v89 is a STRICT PREFIX of v90 and is
/// read too (`k_world_save_version_pre_offworld_bases`), as a world with no base and
/// nobody aboard. MERGE NOTE: a parallel lane's bump renumbers this block (this
/// paragraph, the three constants below, the accepted-version line in
/// `read_world_snapshot`, and the one section at the end of the writer and reader).

/// BL-1601: the first version carrying the off-world base section (see above).
inline constexpr uint32_t k_world_save_version_offworld_bases = 90;

/// BL-1601: v89, a strict prefix of v90.
inline constexpr uint32_t k_world_save_version_pre_offworld_bases = k_world_save_version_offworld_bases - 1;
/// ===== END BL-1601 VERSION BUMP =================================================
/// ===== BEGIN BL-1606 VERSION BUMP (space firsts) — ONE BLOCK ====================
/// **91 (BL-1606; ERAS.md § Firsts) — THE FIRSTS TAKEN.** Appended last, after a u32
/// count: every `world::space_firsts` record ascending kind, as (u8 kind, nation,
/// i32 day_tick) — 9 bytes. At most `space_first_kind_count` records; kinds strictly
/// ascending and in range; each names a nation in the stream's nation store; the
/// day tick >= 0. Refused whole otherwise. The grant rides the research pool and the
/// entry the history log, both already saved. v90 is a STRICT PREFIX of v91 and is
/// read too (`k_world_save_version_pre_space_firsts`), as a world where no first is
/// taken. MERGE NOTE: a parallel lane's bump renumbers this block (this paragraph,
/// `world_save_version`, the two constants below, the accepted-version line in
/// `read_world_snapshot`, and the one section at the end of the writer and reader).

/// BL-1606: the first version carrying the space-firsts section (see above).
inline constexpr uint32_t k_world_save_version_space_firsts = 91;

/// BL-1606: v90, a strict prefix of v91.
inline constexpr uint32_t k_world_save_version_pre_space_firsts = k_world_save_version_space_firsts - 1;
/// ===== END BL-1606 VERSION BUMP =================================================
/// ===== BEGIN BL-1614 VERSION BUMP (space transit segment) — ONE BLOCK ===========
/// **92 (BL-1614; CIRCUMPLANETARY.md, the transit segment) — WHERE A TRANSIT LEFT
/// FROM.** Appended last, after a u32 count: every space asset with a recorded
/// transit origin ascending id, as (id, origin body, u8 origin kind, i32 depart
/// tick) — 13 bytes. Each names an asset IN TRANSIT; ids strictly ascending; the
/// origin body a non-star body and its kind in range; the origin not the asset's
/// own node; the depart tick in [launch_tick, arrival_tick]. Refused whole
/// otherwise. v91 is a STRICT PREFIX of v92 and is read too
/// (`k_world_save_version_pre_transit_origin`), as a world with no origins recorded
/// (the canvas then draws a travelling asset dimmed at its destination, as before).
/// MERGE NOTE: a parallel lane's bump renumbers this block (this paragraph, the
/// three constants below, the accepted-version line in `read_world_snapshot`, and
/// the one section at the end of the writer and reader).

/// BL-1614: the first version carrying the transit-origin section (see above).
inline constexpr uint32_t k_world_save_version_transit_origin = 92;

/// BL-1614: v91, a strict prefix of v92.
inline constexpr uint32_t k_world_save_version_pre_transit_origin = k_world_save_version_transit_origin - 1;
/// ===== END BL-1614 VERSION BUMP =================================================

/// BL-1612: the first version carrying the Early Space tree section (see above).
inline constexpr uint32_t k_world_save_version_early_space = 82;

/// BL-1612: v81, a strict prefix of v82.
inline constexpr uint32_t k_world_save_version_pre_early_space = k_world_save_version_early_space - 1;

/// BL-1581: the first version carrying the space-node / pending-order section (written after the Early Space section).
inline constexpr uint32_t k_world_save_version_space_nodes = 83;

/// BL-1581: v82, a strict prefix of v83.
inline constexpr uint32_t k_world_save_version_pre_space_nodes = k_world_save_version_space_nodes - 1;

/// BL-1583: the first version carrying the station section (see above).
inline constexpr uint32_t k_world_save_version_stations = 81;

/// BL-1583: v80, a strict prefix of v81.
inline constexpr uint32_t k_world_save_version_pre_stations = k_world_save_version_stations - 1;

/// The space merge: which stream carries which space-line section (each keyed by the
/// space-line version that introduced it). Every v93-on stream carries them all; a
/// readable space-line stream (v84..v87, v90..v92) carries those up to its own version.
inline constexpr bool world_stream_has_stations(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_stations); }
inline constexpr bool world_stream_has_early_space(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_early_space); }
inline constexpr bool world_stream_has_space_nodes(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_space_nodes); }
inline constexpr bool world_stream_has_space_units(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_space_units); }
inline constexpr bool world_stream_has_space_battles(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_space_battles); }
inline constexpr bool world_stream_has_prospecting(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_prospecting); }
inline constexpr bool world_stream_has_space_convoys(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_space_convoys); }
inline constexpr bool world_stream_has_debris(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_debris); }
inline constexpr bool world_stream_has_space_bombard(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_space_bombard); }
inline constexpr bool world_stream_has_offworld_bases(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_offworld_bases); }
/// BL-1642: from v95 each off-world base record carries its loss carry (i32
/// loss_carry_milli in [0, 1000)) after unfed_quarters - 16 bytes, not 12.
inline constexpr bool world_stream_has_offworld_loss_carry(uint32_t v) { return v >= k_world_save_version_monthly && !world_stream_is_space_line(v); }
inline constexpr bool world_stream_has_space_firsts(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_space_firsts); }
inline constexpr bool world_stream_has_transit_origin(uint32_t v) { return world_stream_has_space_section(v, k_world_save_version_transit_origin); }
/// BL-1637: from v96 the stream ends with the pad-boost section.
inline constexpr bool world_stream_has_launch_boost(uint32_t v) { return v >= k_world_save_version_launch_boost && !world_stream_is_space_line(v); }
/// BL-1706: from v97 each war record carries its sides (joiners, requests, refusals,
/// separate offers).
inline constexpr bool world_stream_has_war_joiners(uint32_t v) { return v >= k_world_save_version_war_joiners && !world_stream_is_space_line(v); }
/// BL-1708: from v98 the stream carries the province-name section.
inline constexpr bool world_stream_has_province_names(uint32_t v) { return v >= k_world_save_version_province_names && !world_stream_is_space_line(v); }
/// BL-1678: from v100 the stream ends with the unit stocks section.
inline constexpr bool world_stream_has_unit_stocks(uint32_t v) { return v >= k_world_save_version_unit_stocks && !world_stream_is_space_line(v); }
/// BL-1737: from v101 the stream ends with the army groups section.
inline constexpr bool world_stream_has_army_groups(uint32_t v) { return v >= k_world_save_version_army_groups && !world_stream_is_space_line(v); }
inline constexpr bool world_stream_has_class_sized(uint32_t v) { return v >= k_world_save_version_land_establishment && !world_stream_is_space_line(v); }
/// BL-1749: from v103 the stream ends with the sub-unit section.
inline constexpr bool world_stream_has_sub_units(uint32_t v) { return v >= k_world_save_version_sub_units && !world_stream_is_space_line(v); }
/// The build queue (Ben, 2026-11-25): from v105 the stream ends with the build queue section.
inline constexpr bool world_stream_has_build_queue(uint32_t v) { return v >= k_world_save_version_build_queue && !world_stream_is_space_line(v); }
/// BL-1801: from v106 the v83 section's order-queue words are always zero (signal delay retired).
inline constexpr bool world_stream_signal_retired(uint32_t v) { return v >= k_world_save_version_signal_retired && !world_stream_is_space_line(v); }
/// BL-1802: from v107 the stream ends with the space-books section.
inline constexpr bool world_stream_has_space_books(uint32_t v) { return v >= k_world_save_version_space_books && !world_stream_is_space_line(v); }
/// BL-1798: from v108 the stream ends with the prospected provinces section.
inline constexpr bool world_stream_has_province_prospects(uint32_t v) { return v >= k_world_save_version_province_prospects && !world_stream_is_space_line(v); }
/// BL-1819: the space design labels section.
inline constexpr bool world_stream_has_design_labels(uint32_t v) { return v >= k_world_save_version_design_labels && !world_stream_is_space_line(v); }
/// BL-1828: the space raise queue section.
inline constexpr bool world_stream_has_space_raises(uint32_t v) { return v >= k_world_save_version_space_raises && !world_stream_is_space_line(v); }
/// BL-1840: the migration carry section.
inline constexpr bool world_stream_has_migration_carry(uint32_t v) { return v >= k_world_save_version_migration_carry && !world_stream_is_space_line(v); }
/// BL-1841: the carve pricing section.
inline constexpr bool world_stream_has_carve_pricing(uint32_t v) { return v >= k_world_save_version_carve_pricing && !world_stream_is_space_line(v); }
/// BL-1885: the qualification score section.
inline constexpr bool world_stream_has_qualification_score(uint32_t v) { return v >= k_world_save_version_qualification_score && !world_stream_is_space_line(v); }

/// BL-1899: the seat set section.
inline constexpr bool world_stream_has_seats(uint32_t v) { return v >= k_world_save_version_seats && !world_stream_is_space_line(v); }
/// BL-1882: the seat set section carries each seat's views.
inline constexpr bool world_stream_has_seat_views(uint32_t v) { return v >= k_world_save_version_seat_views && !world_stream_is_space_line(v); }
/// BL-1880: the rival-held seats section.
inline constexpr bool world_stream_has_rival_held(uint32_t v) { return v >= k_world_save_version_rival_held && !world_stream_is_space_line(v); }
/// BL-1931: the upgrade sites section.
inline constexpr bool world_stream_has_upgrade_sites(uint32_t v) { return v >= k_world_save_version_upgrade_sites && !world_stream_is_space_line(v); }
/// BL-1920: the rockets section.
inline constexpr bool world_stream_has_rockets(uint32_t v) { return v >= k_world_save_version_rockets && !world_stream_is_space_line(v); }
/// BL-1968: the deed record section.
inline constexpr bool world_stream_has_deeds(uint32_t v) { return v >= k_world_save_version_deeds && !world_stream_is_space_line(v); }
/// BL-1868: the SHQ stockpile section.
inline constexpr bool world_stream_has_shq(uint32_t v) { return v >= k_world_save_version_shq && !world_stream_is_space_line(v); }
/// Ben, 2026-12-28: the orbital markets section.
inline constexpr bool world_stream_has_fit_days(uint32_t v) { return v >= k_world_save_version_fit_days && !world_stream_is_space_line(v); }
inline constexpr bool world_stream_has_conscript_musters(uint32_t v) { return v >= k_world_save_version_conscript_musters && !world_stream_is_space_line(v); }
inline constexpr bool world_stream_has_orbital(uint32_t v) { return v >= k_world_save_version_orbital && !world_stream_is_space_line(v); }
/// NR-1412: the held seats' research queues section.
inline constexpr bool world_stream_has_held_research(uint32_t v) { return v >= k_world_save_version_held_research && !world_stream_is_space_line(v); }

/// BL-1539: the first version carrying the research-books section (see above).
inline constexpr uint32_t k_world_save_version_research_books = 80;

/// BL-1539: the version before it, a strict prefix of it.
inline constexpr uint32_t k_world_save_version_pre_research_books =
    k_world_save_version_research_books - 1;

/// BL-1527: the naval stream - ship hulls' column, the ships and the ship design section.
inline constexpr uint32_t k_world_save_version_ship_kit = 81;

/// BL-1527: v80, one column narrower and no naval section.
inline constexpr uint32_t k_world_save_version_pre_ship_kit = 80;

/// BL-1430: the first version carrying the ship section (the naval stream, v81).
inline constexpr uint32_t k_world_save_version_ships = k_world_save_version_ship_kit;

/// BL-1430: v79, the stream the naval branch wrote its sections after.
inline constexpr uint32_t k_world_save_version_pre_ships = 79;

/// Does a world stream of @p version carry the v80 research-books section? Every version from
/// v80 on except the naval branch's v81, which was written off v79.
inline constexpr bool world_stream_has_research_books(uint32_t version)
{
    return version >= k_world_save_version_research_books && version != k_world_save_version_ship_kit;
}

/// Does a world stream of @p version carry the naval sections (ships, designs, closed ports,
/// surf, sightings) and ship hulls' column? v81 and v88 on; v82 and v83 do not, nor the
/// space line (55 wide, no naval section).
inline constexpr bool world_stream_has_naval(uint32_t version)
{
    return (version == k_world_save_version_ship_kit || version >= k_world_save_version_stacked)
        && !world_stream_is_space_line(version);
}

/// Does a world stream of @p version carry the v82 growth carry? v82 on (v81 is below it;
/// not the space line).
inline constexpr bool world_stream_has_growth_carry(uint32_t version)
{
    return version >= k_world_save_version_growth_carry && !world_stream_is_space_line(version);
}

/// Does a world stream of @p version carry the v83 ended nations? v83 on (not the space
/// line).
inline constexpr bool world_stream_has_ended(uint32_t version)
{
    return version >= k_world_save_version_ended && !world_stream_is_space_line(version);
}

/// BL-1504: the first version carrying the defend-order section.
inline constexpr uint32_t k_world_save_version_defend = 79;

/// BL-1504: v78, a strict prefix of v79.
inline constexpr uint32_t k_world_save_version_pre_defend = 78;

/// BL-1502: the first version carrying the occupation section (see above).
inline constexpr uint32_t k_world_save_version_occupation = 78;

/// BL-1502: v77, a strict prefix of v78.
inline constexpr uint32_t k_world_save_version_pre_occupation = 77;

/// BL-1470: the first version carrying the sentiment-provenance section (see above).
inline constexpr uint32_t k_world_save_version_contributors = 77;

/// BL-1470: v76, a strict prefix of v77 (the provenance section is v77's only addition).
inline constexpr uint32_t k_world_save_version_pre_contributors = 76;

/// BL-1436: the first version whose per-resource arrays are 55 wide.
inline constexpr uint32_t k_world_save_version_airframes = 76;

/// BL-1436: v75, every per-resource array 54 wide; otherwise the v76 layout.
inline constexpr uint32_t k_world_save_version_pre_airframes = 75;

/// The per-resource array width a world stream of @p version carries.
inline constexpr std::size_t world_stream_resource_width(uint32_t version)
{
    return version < 74 ? k_resource_count_pre_kit_goods
         : version < 76 ? k_resource_count_pre_airframes
         : !world_stream_has_naval(version) ? k_resource_count_pre_ship_hulls // v76..v80, v82, v83: 55
         : version < k_world_save_version_era_goods ? k_resource_count_pre_era_goods // v81, v88..v112: 56
         : version < k_world_save_version_intelligence ? k_resource_count_pre_intelligence // v113: 58
         : version < k_world_save_version_late_chain ? k_resource_count_pre_late_chain // v114: 59
         : version < k_world_save_version_antimatter ? k_resource_count_pre_antimatter // v115: 65
         : version < k_world_save_version_rockets ? k_resource_count_pre_rockets // v116..v121: 66
         : version < k_world_save_version_engines ? k_resource_count_pre_engines // BL-1920: v122: 67
                                                    : resource_count; // BL-1867: v123 on, 69
}

/// BL-1480: the first version carrying the peace-refusals section (see above).
inline constexpr uint32_t k_world_save_version_refusals = 75;

/// BL-1480: v74, a strict prefix of v75 (the refusals section is v75's only addition).
inline constexpr uint32_t k_world_save_version_pre_refusals = 74;

/// BL-1422: the first version whose per-resource arrays are 54 wide.
inline constexpr uint32_t k_world_save_version_kit_goods = 74;

/// BL-1422: v73, every per-resource array 49 wide; otherwise the v74 layout.
inline constexpr uint32_t k_world_save_version_pre_kit_goods = 73;

/// BL-1460: the first version carrying the generation-capital section (see above).
inline constexpr uint32_t k_world_save_version_gen_capital = 71;

/// BL-1460: v70, a strict prefix of v71 (the generation-capital section is v71's only addition).
inline constexpr uint32_t k_world_save_version_pre_gen_capital = 70;

/// BL-1418: the first version carrying the embargo section (see above).
inline constexpr uint32_t k_world_save_version_embargo = 70;

/// BL-1418: v69, a strict prefix of v70 (the embargo section is v70's only addition).
inline constexpr uint32_t k_world_save_version_pre_embargo = 69;

/// BL-1459: the first version carrying the war section (see above).
inline constexpr uint32_t k_world_save_version_war = 69;

/// BL-1459: v68, a strict prefix of v69 (the war section is v69's only addition).
inline constexpr uint32_t k_world_save_version_pre_war = 68;

/// v65, a strict prefix of v66 (the carried-supplies section is v66's only addition).
inline constexpr uint32_t k_world_save_version_pre_supplies = 65;

/// v64, a strict prefix of v65 (the air section is v65's only addition).
inline constexpr uint32_t k_world_save_version_pre_air = 64;

/// BL-1453: the first version carrying the battle-carry section (see above).
inline constexpr uint32_t k_world_save_version_battle_carry = 67;

/// BL-1453: v66, a strict prefix of v67 (the battle-carry section is v67's only addition).
inline constexpr uint32_t k_world_save_version_pre_battle_carry = 66;

/// v63, a strict prefix of v64 (the designs section is v64's only addition).
inline constexpr uint32_t k_world_save_version_pre_designs = 63;

/// v62, a strict prefix of v63 (the attacking-stack section is v63's only addition).
inline constexpr uint32_t k_world_save_version_pre_tile = 62;

/// v61, a strict prefix of v62 (the fronts section is v62's only addition).
inline constexpr uint32_t k_world_save_version_pre_fronts = 61;

/// v60, a strict prefix of v61 (the refit section is v61's only addition).
inline constexpr uint32_t k_world_save_version_pre_refit = 60;

/// v59, a strict prefix of v60 (the obsolete-flips section is v60's only addition).
inline constexpr uint32_t k_world_save_version_pre_obsolete = 59;

/// v58, a strict prefix of v59 (the muster section is v59's only addition).
inline constexpr uint32_t k_world_save_version_pre_muster = 58;

/// v57, a strict prefix of v58 (the unit combat-state section is v58's only addition).
inline constexpr uint32_t k_world_save_version_pre_combat = 57;

/// v56, a strict prefix of v57 (the construction-days section is v57's only addition).
inline constexpr uint32_t k_world_save_version_pre_days = 56;

/// BL-1407: v55 — the last stream with corporation records; read and folded on load.
inline constexpr uint32_t k_world_save_version_pre_books = 55;

/// BL-1404: v54, a strict prefix of v55 (the majors' section is v55's only addition).
inline constexpr uint32_t k_world_save_version_pre_major = 54;

/// BL-1337: v53, a strict prefix of v54 (the exact-net section is v54's only addition).
/// Moved from 52 to 53 on integration, because v53 carries BL-1340's tile record and this
/// section stacks after it.
inline constexpr uint32_t k_world_save_version_pre_net = 53;

/// BL-1340: v52 — the last stream with one road tier a TILE. Not a prefix of v53 (the
/// tile record itself changed shape); read through the tile record's version branch and
/// migrated to edges on load. v51 down to v47 read the same way.
inline constexpr uint32_t k_world_save_version_pre_road_edges = 52;

/// BL-1335: v51, a strict prefix of v52 (the tax section is v52's only addition).
inline constexpr uint32_t k_world_save_version_pre_tax = 51;

/// BL-1327: v50, a strict prefix of v51 (the space-asset section is v51's only addition).
inline constexpr uint32_t k_world_save_version_pre_space = 50;

/// BL-1309: v49, a strict prefix of v50 (the share-rule section is v50's only addition).
inline constexpr uint32_t k_world_save_version_pre_lp = 49;

/// BL-1255: v48, a strict prefix of v49 (the rail section is v49's only addition).
inline constexpr uint32_t k_world_save_version_pre_rail = 48;

/// BL-1296: the one predecessor `read_world_snapshot` still accepts -- v47, a
/// strict prefix of v48 (the state-industry section is v48's only addition).
inline constexpr uint32_t k_world_save_version_pre_state = 47;

/// Write @p w as a complete world snapshot.
///
/// Writes magic + version, then every serialised container in a fixed order.
/// Derived caches are skipped (see `clear_derived_state`).
///
/// Never fails by return value -- an unwritable stream surfaces through the
/// stream's own state, which the caller in `save_game.cpp` checks once for the
/// whole file rather than per field.
///
/// @param w   World to serialise.
/// @param out Destination stream, opened binary.
void write_world_snapshot(const world& w, std::ostream& out);

/// BL-1340, VERIFICATION ONLY: @p w written as a PRE-v53 stream — the old tile record,
/// one road tier a tile (the max over its sides), every other section exactly as
/// `write_world_snapshot` writes it. The game never writes an old version; this exists so
/// the migration path has a producer a harness can call (tools/verify/road_edges.cpp).
void write_world_snapshot_pre_road_edges(const world& w, std::ostream& out);

/// BL-1335: the byte length of the v52 tax section `write_world_snapshot`
/// writes for @p w (the nation rows and the returns' taxes) — what a harness
/// cuts off a v52 stream to make the v51 prefix.
std::size_t world_save_tax_section_bytes(const world& w);

/// BL-1337: the byte length of the v54 exact-net section `write_world_snapshot`
/// writes for @p w — what a harness cuts off a v54 stream to make the v52
/// prefix. Every older prefix is cut through it too (after the v55 majors' section,
/// which follows it — BL-1404).
std::size_t world_save_net_section_bytes(const world& w);

/// BL-1404: the byte length of the v55 majors' section `write_world_snapshot` writes
/// for @p w — the LAST section; a harness cuts it off a v55 stream to make the v54 prefix.
std::size_t world_save_major_section_bytes(const world& w);

/// BL-1407: the byte length of the v56 nation-books section `write_world_snapshot`
/// writes for @p w — the LAST section of a v56 stream.
std::size_t world_save_books_section_bytes(const world& w);

/// BL-1453: the byte length of the v67 battle-carry section `w` writes — 4 + 16 per
/// unit off its defaults (a carry or a tile day) + 4 + 4 per battle. For the harnesses
/// that measure an older stream as today's less its later sections.
std::size_t world_save_battle_carry_section_bytes(const world& w);

/// BL-1432 (v68): the bytes the Alarm / emitter section takes for @p w, the stream's
/// LAST section - four counts, then 12 an Alarm row, 13 a pending event, 12 a landed
/// pair and 11 a trade streak. For harnesses that address a section from the tail.
std::size_t world_save_alarm_section_bytes(const world& w);

/// BL-1459: the byte length of the v69 war section `w` writes — 24 for six empty
/// counts, plus each record's length. The LAST section of a v69 stream.
std::size_t world_save_war_section_bytes(const world& w);
/// BL-1706 (v97): the sides blocks inside the war records, which v69..v96 lack.
std::size_t world_save_war_sides_bytes(const world& w);

/// BL-1418: the byte length of the v70 embargo section `w` writes — 4 for the count
/// plus 8 an embargo. The last section of a v70 stream.
std::size_t world_save_embargo_section_bytes(const world& w);

/// BL-1460: the byte length of the v71 generation-capital section `w` writes — 4 for
/// the count plus 8 a nation. The LAST section of a v71 stream.
std::size_t world_save_gen_capital_section_bytes(const world& w);

/// BL-1463: the byte length of the v72 recruits section `w` writes — 4 + 12 per nation
/// holding recruits + 4 + 8 per centre carrying heads. For the harnesses that measure an
/// older stream as today's less its later sections.
std::size_t world_save_recruits_section_bytes(const world& w);

/// Ben, 2026-11-02: the byte length of the v73 sea-recruits section `w` writes — 4 + 8
/// per nation holding sea recruits. The LAST section of a v73 stream.
std::size_t world_save_sea_recruits_section_bytes(const world& w);

/// BL-1480: the byte length of the v75 peace-refusals section `w` writes - 4 + 12 per
/// refusal. The LAST section of a v75 stream.
std::size_t world_save_refusals_section_bytes(const world& w);

/// BL-1470: the byte length of the v77 sentiment-provenance section `w` writes - 8, plus
/// 12 + 13 per share for each row with shares, plus 21 + the name for each seed record.
/// The LAST section of a v77 stream.
std::size_t world_save_contributors_section_bytes(const world& w);

/// BL-1502: the bytes v78's occupation section takes for @p w: the count and 8 per tile.
std::size_t world_save_occupation_section_bytes(const world& w);

/// BL-1504: the bytes v79's defend-order section takes for @p w: the count and 12 a unit.
std::size_t world_save_defend_section_bytes(const world& w);

/// BL-1539: the byte length of the v80 research-books section `w` writes - 4, plus 24 +
/// 4 per return for each nation it lists.
std::size_t world_save_research_books_section_bytes(const world& w);

/// POPULATION_GROWTH_RATE: the byte length of the v82 growth-carry section `w` writes -
/// 4, plus 8 for each centre with a non-zero carry.
std::size_t world_save_growth_carry_section_bytes(const world& w);

/// BL-1583: the byte length of the v81 station section `w` writes. The last section
/// of a v81 stream (v82's space-node section follows it).
std::size_t world_save_station_section_bytes(const world& w);

/// BL-1612: the byte length of the v82 Early Space section `w` writes - 4, plus, per
/// nation with progress, 4 + 4 + 4 x ceil(node_count / 32) + 4 + 2 per queued node.
/// The last section of a v82 stream (v83 appends the space-node section).
std::size_t world_save_early_space_section_bytes(const world& w);
/// BL-1581: the byte length of the v83 space-node / pending-order section `w` writes.
/// The last section of a v83 stream (v84 appends the space-unit section).
std::size_t world_save_space_node_section_bytes(const world& w);

/// BL-1594: the byte length of the v84 space-unit section `w` writes - 4 + per design
/// nation (8 + 7 per design), 4 + 58 per unit, 4 + 8 per stocked station. The last
/// section of a v84 stream (v85 appends the space-convoy section).
std::size_t world_save_space_unit_section_bytes(const world& w);

/// BL-1600: the byte size of the v86 survey-knowledge section (v87 appends the space convoys).
std::size_t world_save_prospecting_section_bytes(const world& w);
/// BL-1596: the byte length of the v87 space-convoy section `w` writes: its count alone,
/// always 0 (BL-1923).
std::size_t world_save_space_convoy_section_bytes(const world& w);
/// BL-1601: the byte length of the v88 off-world base section `w` writes - 4 + 12 per
/// base (16 from v95, BL-1642: the loss carry), 4 + 8 per colonist entry of a live unit.
/// The one-argument form measures today's stream; the other a stream of `version`.
std::size_t world_save_offworld_base_section_bytes(const world& w);
std::size_t world_save_offworld_base_section_bytes(const world& w, uint32_t version);
/// BL-1606: VERIFICATION ONLY - the v90 stream shape (no space-firsts section).
void write_world_snapshot_pre_space_firsts(const world& w, std::ostream& out);
/// BL-1606: the byte length of the v91 space-firsts section `w` writes - 4 + 9 per
/// first taken. The LAST section of a v91 stream.
std::size_t world_save_space_firsts_section_bytes(const world& w);

/// BL-1599: VERIFICATION ONLY - the v87 stream shape (no bombard-order section).
void write_world_snapshot_pre_space_bombard(const world& w, std::ostream& out);
/// BL-1599: the byte length of the v88 bombard-order section `w` writes - 4 + 9 per
/// order. The LAST section of a v88 stream.
std::size_t world_save_space_bombard_section_bytes(const world& w);

/// BL-1614: VERIFICATION ONLY - the v89 stream shape (no transit-origin section).
void write_world_snapshot_pre_transit_origin(const world& w, std::ostream& out);
/// BL-1614: the byte length of the v90 transit-origin section `w` writes - 4 + 13 per
/// asset with a recorded origin. The LAST section of a v90 stream.
std::size_t world_save_transit_origin_section_bytes(const world& w);

/// BL-1637, VERIFICATION ONLY: the v95 stream shape - no pad-boost section.
void write_world_snapshot_pre_launch_boost(const world& w, std::ostream& out);

/// BL-1637: the v96 section's bytes (4 + 8 per pad holding boost).
std::size_t world_save_launch_boost_section_bytes(const world& w);

/// BL-1708, VERIFICATION ONLY: the v97 stream shape - no province-name section.
void write_world_snapshot_pre_province_names(const world& w, std::ostream& out);

/// BL-1708: the v98 section's bytes (4 + per name 4 + 4 + its length).
std::size_t world_save_province_names_section_bytes(const world& w);

/// BL-1678, VERIFICATION ONLY: the v99 stream shape - no unit stocks section.
void write_world_snapshot_pre_unit_stocks(const world& w, std::ostream& out);

/// BL-1678: the v100 section's bytes (4 + 44 per unit, standing or aboard, off the defaults).
std::size_t world_save_unit_stocks_section_bytes(const world& w);

/// BL-1737, VERIFICATION ONLY: the v100 stream shape - no army groups section.
void write_world_snapshot_pre_army_groups(const world& w, std::ostream& out);

/// BL-1748, VERIFICATION ONLY: the v101 stream shape - no class-sized section.
void write_world_snapshot_pre_land_establishment(const world& w, std::ostream& out);

/// BL-1748: the v102 section's bytes (4 + 4 per class-sized land unit, standing or aboard).
std::size_t world_save_class_sized_section_bytes(const world& w);

/// BL-1749, VERIFICATION ONLY: the v102 stream shape - no sub-unit section.
void write_world_snapshot_pre_sub_units(const world& w, std::ostream& out);

/// BL-1749: the v103 section's bytes (8, + per unit holding sub-units 5 + 6n, + per battle
/// 4, per day 12, per unit in it 6 + 6n).
std::size_t world_save_sub_unit_section_bytes(const world& w);

/// BL-1737: the v101 section's bytes (4 + per group with a member 16 + 4 per member).
std::size_t world_save_army_group_section_bytes(const world& w);

/// The build queue, VERIFICATION ONLY: the v101 stream shape - no build queue section.
void write_world_snapshot_pre_build_queue(const world& w, std::ostream& out);

/// The build queue: the v102 section's bytes (4 + 16 per order).
std::size_t world_save_build_queue_section_bytes(const world& w);

/// BL-1802, VERIFICATION ONLY: the v106 stream shape - no space-books section.
void write_world_snapshot_pre_space_books(const world& w, std::ostream& out);

/// BL-1802: the v107 section's bytes (4 + 12 per nation with a space part).
std::size_t world_save_space_books_section_bytes(const world& w);
/// BL-1798, VERIFICATION ONLY: the v107 stream shape - no prospected provinces section.
void write_world_snapshot_pre_province_prospects(const world& w, std::ostream& out);

/// BL-1798: the v108 section's bytes (4 + per survey knowledge record 12 + 4 per province).
std::size_t world_save_province_prospects_section_bytes(const world& w);

/// BL-1819, VERIFICATION ONLY: the v108 stream shape - no space design labels section.
void write_world_snapshot_pre_design_labels(const world& w, std::ostream& out);

/// BL-1819: the v109 section's bytes (4 + per nation 8 + per label 6 + its name).
std::size_t world_save_design_labels_section_bytes(const world& w);

/// BL-1828, VERIFICATION ONLY: the v109 stream shape - no space raise queue section.
void write_world_snapshot_pre_space_raises(const world& w, std::ostream& out);

/// BL-1828: the v110 section's bytes (4 + 53 per hull under construction).
std::size_t world_save_space_raises_section_bytes(const world& w);

/// BL-1840, VERIFICATION ONLY: the v110 stream shape - no migration carry section.
void write_world_snapshot_pre_migration_carry(const world& w, std::ostream& out);

/// BL-1840: the v111 section's bytes (4 + 8 per centre with a non-zero carry).
std::size_t world_save_migration_carry_section_bytes(const world& w);

/// BL-1841, VERIFICATION ONLY: the v111 stream shape - no carve pricing section.
void write_world_snapshot_pre_carve_pricing(const world& w, std::ostream& out);

/// BL-1841: the v112 section's bytes (4; with a body, + 4 + 4 per resource + 4 + 1 per
/// endemic good + 8).
std::size_t world_save_carve_pricing_section_bytes(const world& w);

/// BL-1885, VERIFICATION ONLY: the v120 stream shape - no qualification score section.
void write_world_snapshot_pre_qualification_score(const world& w, std::ostream& out);

/// BL-1885: the v121 section's bytes (4 + 12 per nation).
std::size_t world_save_qualification_score_section_bytes(const world& w);

/// BL-1899, VERIFICATION ONLY: the v116 stream shape - no seat set section.
void write_world_snapshot_pre_seats(const world& w, std::ostream& out);

/// BL-1899: the v117 section's bytes (4 + 4 per seat past the first), BL-1882 (v118): plus,
/// per seat past the first, 4 + 17 per fog mirror record + 4 + 8 per glimpse stamp.
std::size_t world_save_seats_section_bytes(const world& w);

/// BL-1882, VERIFICATION ONLY: the v117 stream shape - the seat set with no views.
void write_world_snapshot_pre_seat_views(const world& w, std::ostream& out);

/// BL-1880, VERIFICATION ONLY: the v118 stream shape - no rival-held seats section.
void write_world_snapshot_pre_rival_held(const world& w, std::ostream& out);

/// BL-1880: the v119 section's bytes (4 + 4 per seat held by the rival layer).
std::size_t world_save_rival_held_section_bytes(const world& w);

/// NR-1412, VERIFICATION ONLY: the v119 stream shape - no held seats' research queues.
void write_world_snapshot_pre_held_research(const world& w, std::ostream& out);

/// NR-1412: the v120 section's bytes (per held seat, 8 + 2 per queued entry).
std::size_t world_save_held_research_section_bytes(const world& w);

/// BL-1920, VERIFICATION ONLY: the v121 stream shape - arrays 66 wide, no rockets section.
void write_world_snapshot_pre_rockets(const world& w, std::ostream& out);

/// BL-1931, VERIFICATION ONLY: the v123 stream shape - no upgrade sites.
void write_world_snapshot_pre_upgrade_sites(const world& w, std::ostream& out);

/// BL-1931: the v124 trailing section's bytes.
std::size_t world_save_upgrade_sites_section_bytes(const world& w);

/// BL-1920: the v122 trailing section's bytes.
std::size_t world_save_rockets_section_bytes(const world& w);

/// BL-1868, VERIFICATION ONLY: the v124 stream shape - no SHQ section.
void write_world_snapshot_pre_shq(const world& w, std::ostream& out);

/// BL-1868: the v125 trailing section's bytes (4, then per record 10 + 29 per good written; 4, then 8 per supply figure).
std::size_t world_save_shq_section_bytes(const world& w);

/// VERIFICATION ONLY: the v125 stream shape - no orbital section.
void write_world_snapshot_pre_orbital(const world& w, std::ostream& out);

/// The bytes the v128 orbital section takes for @p w.
std::size_t world_save_orbital_section_bytes(const world& w);

/// VERIFICATION ONLY: the v128 stream shape - no fitting days.
void write_world_snapshot_pre_fit_days(const world& w, std::ostream& out);

/// VERIFICATION ONLY: the v129 stream shape - no call-ups.
void write_world_snapshot_pre_conscript_musters(const world& w, std::ostream& out);

/// The bytes the v130 call-up section takes for @p w.
std::size_t world_save_conscript_musters_section_bytes(const world& w);

/// The bytes the v129 fitting section takes for @p w.
std::size_t world_save_fit_days_section_bytes(const world& w);

/// BL-1968, VERIFICATION ONLY: the v130 stream shape - no deed record.
void write_world_snapshot_pre_deeds(const world& w, std::ostream& out);
/// BL-1968: the v131 trailing section's bytes.
std::size_t world_save_deeds_section_bytes(const world& w);

/// BL-1920: what widening the arrays from v121's 66 to today's width adds, the section apart.
std::size_t world_save_rocket_width_bytes(const world& w);

/// BL-1632: the byte lengths of the v57..v66 trailing sections `w` writes, each
/// mirroring its writer block field for field - the construction days (v57), the unit
/// combat state (v58), the muster queue (v59), the obsolete-row flips (v60), the refits
/// (v61), the fronts (v62), the attacking stacks (v63), the designs (v64), the air (v65,
/// pruned exactly as written) and the carried supplies (v66). VERIFICATION ONLY.
std::size_t world_save_days_section_bytes(const world& w);
std::size_t world_save_combat_section_bytes(const world& w);
std::size_t world_save_muster_section_bytes(const world& w);
std::size_t world_save_obsolete_section_bytes(const world& w);
std::size_t world_save_refit_section_bytes(const world& w);
std::size_t world_save_fronts_section_bytes(const world& w);
std::size_t world_save_stacks_section_bytes(const world& w);
std::size_t world_save_designs_section_bytes(const world& w);
std::size_t world_save_air_section_bytes(const world& w);
std::size_t world_save_supplies_section_bytes(const world& w);

/// BL-1632 (stale tail harnesses): the total bytes of every section today's writer
/// (`write_world_snapshot`) appends AFTER the section introduced at @p version, in
/// writer order - so the section introduced at version v starts at
/// `stream.size() - world_save_tail_bytes_after(v - 1, w)`. Summed from the per-section
/// `world_save_*_section_bytes` functions (never measured off a written stream, so a
/// harness comparing an older writer's stream against it is not tautological). Covers
/// every trailing section from the v52 tax rows to the newest (v92 transit origins); a
/// version that introduced no trailing section (v53, v54, v74, v76) adds nothing.
/// @p version must be at least 51 (`k_world_save_version_pre_tax`); a new trailing
/// section must be added to its table, or every tail-addressing harness drifts again.
/// VERIFICATION ONLY.
///
/// The space merge: @p version is in THIS line's numbering (v80 research books, v81 the
/// naval sections, v82 carry, v83 ended, v89 missiles), and every space-line section
/// follows them in today's writer, so it is counted after any of them. A space-line
/// section's tail is `world_save_space_tail_bytes_after`.
std::size_t world_save_tail_bytes_after(int version, const world& w);

/// The space merge: the bytes today's writer appends AFTER the space-line section the
/// space line introduced at its version @p space_version (81 stations .. 92 transit
/// origins; 80 counts every space section). The space line's own numbering, which
/// collides with this line's at 81..83, 88 and 89. VERIFICATION ONLY.
std::size_t world_save_space_tail_bytes_after(int space_version, const world& w);

/// VERIFICATION ONLY (the space merge): the v89 stream shape - every naval and missile
/// section, no space-line section.
void write_world_snapshot_pre_space_merge(const world& w, std::ostream& out);

/// VERIFICATION ONLY (the space merge): the bytes today's stream carries that a readable
/// space-line stream (v84..v87, v90..v92) of the same world does not - ship hulls' column
/// and the naval, growth-carry, ended-nation and missile sections. A harness comparing a
/// space-line stream's length against today's adds it.
std::size_t world_save_space_line_gap_bytes(const world& w);

/// THE SPACE MERGE: `write_world_snapshot_pre_early_space`, `_pre_space_nodes`,
/// `_pre_space_units`, `_pre_space_bombard` and `_pre_offworld_bases` name space-line shapes
/// (v81, v82, v83, v88, v89) whose numbers collide with this line's; each now writes v89
/// (`write_world_snapshot_pre_space_merge`), the nearest readable stream without its section.

/// VERIFICATION ONLY (the space merge): the space line's v92 stream shape - 55 wide, the
/// research books then every space-line section, none of the naval, carry, ended or
/// missile sections.
void write_world_snapshot_space_v92(const world& w, std::ostream& out);

/// BL-1422, widened by BL-1436: the bytes ALL SEVEN kit goods' extra elements add to
/// every per-resource array of the stream `w` writes - the widening from 49 to today's
/// width: (the v74 stream less the v73 stream, the five goods) plus
/// `world_save_airframes_bytes` and `world_save_ship_hulls_bytes`. A harness comparing a pre-v74 stream's
/// length against today's adds it.
std::size_t world_save_kit_goods_bytes(const world& w);

/// BL-1436: the bytes airframes' one extra element adds to every per-resource array of
/// the stream `w` writes - the v76 stream less the v75 stream, which differ in nothing
/// else. A harness comparing a v74 or v75 stream's length against today's adds it.
std::size_t world_save_airframes_bytes(const world& w);

/// BL-1407 — ONE CORPORATION RECORD OF A PRE-v56 STREAM, field for field in the
/// order the retired `w_corp` wrote it. The loader reads them into scratch and
/// folds them away (`fold_legacy_firms`); the verification writer below writes
/// them so a harness can produce a real v54 / v55 stream. Never world state.
struct legacy_corp_record
{
    std::string                       name;
    entity_id                         home_nation      = null_entity;
    industrial_focus                  focus            = industrial_focus::extraction;
    uint8_t                           ownership        = 2; ///< the retired class byte (0..2)
    float                             starting_capital = 0.0f;
    float                             balance          = 0.0f;
    bool                              is_player        = false;
    bool                              is_background    = false;
    std::vector<entity_id>            assets;
    entity_id                         hq_building      = null_entity;
    float                             influence_range  = 0.0f;
    std::array<bool, resource_count>  produced_ever{};
    std::vector<quarterly_return>     returns;
    int32_t                           founded_year     = 0;
    int32_t                           origin_region    = -1;
    float                             refund_unbooked  = 0.0f;
    float                             refund_opening   = 0.0f;
    float                             trade_reserve    = 0.0f;
    float                             trade_points     = 0.0f;
};

/// BL-1407, VERIFICATION ONLY: @p w written as a PRE-v56 stream at @p version
/// (47..55) carrying @p corps as its corporation store (and their halves of the
/// tax and exact-net sections), every other section exactly as the writer writes
/// it at that version. The game never writes an old version; this exists so the
/// v54/v55 reader and its fold have a real producer (tools/verify/save_roundtrip).
void write_world_snapshot_legacy(const world& w,
                                 const std::map<entity_id, legacy_corp_record>& corps,
                                 std::ostream& out, uint32_t version);

/// VERIFICATION ONLY (Ben, 2026-10-24): @p w written as a v56 stream — today's stream
/// less the construction-days section — so the v56 reader (days derived from ticks)
/// has a real producer (tools/verify/save_roundtrip). The game never writes it.
void write_world_snapshot_pre_days(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1421): @p w written as a v57 stream — today's stream less the
/// unit combat-state section — so the v57 reader has a real producer
/// (tools/verify/save_roundtrip). The game never writes it.
void write_world_snapshot_pre_combat(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1435): @p w written as a v58 stream — today's stream less the
/// muster section — so the v58 reader has a real producer. The game never writes it.
void write_world_snapshot_pre_muster(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1437): @p w written as a v59 stream, less the obsolete-flips
/// section. The game never writes it.
void write_world_snapshot_pre_obsolete(const world& w, std::ostream& out);

/// VERIFICATION ONLY (refit, 2026-10-27): @p w written as a v60 stream, less the refit
/// section. The game never writes it.
void write_world_snapshot_pre_refit(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1427): @p w written as a v61 stream, less the fronts section.
/// The game never writes it.
void write_world_snapshot_pre_fronts(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1443): @p w written as a v62 stream, less the attacking-stack
/// section. The game never writes it.
void write_world_snapshot_pre_tile(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1434): @p w as a v63 stream — no designs section.
void write_world_snapshot_pre_designs(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1449): the v64 stream shape, with no air section.
void write_world_snapshot_pre_air(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1452): @p w as a v65 stream — no carried-supplies section.
void write_world_snapshot_pre_supplies(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1453): @p w as a v66 stream — no battle-carry section.
void write_world_snapshot_pre_battle_carry(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1432): the v67 stream shape - no Alarm section, and only the
/// sentiment rows whose Access or Trust is not zero (an Alarm-only row has no v67 form).
void write_world_snapshot_pre_alarm(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1459): @p w as a v67 stream — no war section.
void write_world_snapshot_pre_war(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1418): @p w as a v69 stream — no embargo section.
void write_world_snapshot_pre_embargo(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1460): @p w as a v70 stream — no generation-capital section.
void write_world_snapshot_pre_gen_capital(const world& w, std::ostream& out);

/// BL-1422, VERIFICATION ONLY (save_roundtrip): the v73 stream - every per-resource
/// array 49 wide, the kit goods dropped - so the narrowed reader has a producer.
void write_world_snapshot_pre_kit_goods(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1463): the v71 stream shape — no recruits section.
void write_world_snapshot_pre_recruits(const world& w, std::ostream& out);

/// VERIFICATION ONLY (Ben, 2026-11-02): the v72 stream shape — no sea-recruits section.
void write_world_snapshot_pre_sea_recruits(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1480): the v74 stream shape - no peace-refusals section.
void write_world_snapshot_pre_refusals(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1436): the v75 stream shape - every per-resource array 54 wide,
/// airframes dropped - so the narrowed reader has a producer.
void write_world_snapshot_pre_airframes(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1470): the v76 stream shape - no sentiment-provenance section.
void write_world_snapshot_pre_contributors(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1502): the v77 stream shape, no occupation section.
void write_world_snapshot_pre_occupation(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1772): the v103 stream shape, each occupied tile back on its
/// rightful owner's books and its pair naming the occupier.
void write_world_snapshot_pre_occupier_owns(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1504): the v78 stream shape, no defend-order section.
void write_world_snapshot_pre_defend(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1539): the v79 stream shape - no research-books section.
void write_world_snapshot_pre_research_books(const world& w, std::ostream& out);

/// VERIFICATION ONLY (POPULATION_GROWTH_RATE): the v80 stream shape - no growth-carry section.
void write_world_snapshot_pre_growth_carry(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1562): the v82 stream shape - no ended-nations section.
void write_world_snapshot_pre_ended(const world& w, std::ostream& out);

/// BL-1562: the bytes v83's ended-nations section takes for @p w: the count and 4 a nation.
std::size_t world_save_ended_section_bytes(const world& w);

/// VERIFICATION ONLY (BL-1431): the v88 stream shape - no missile section.
void write_world_snapshot_pre_missiles(const world& w, std::ostream& out);

/// BL-1431: the bytes v89's missile section takes for @p w: two counts, 16 a magazine,
/// 8 an interceptor stock.
std::size_t world_save_missile_section_bytes(const world& w);
/// VERIFICATION ONLY (BL-1430): the v79 stream shape - no ship section.
void write_world_snapshot_pre_ships(const world& w, std::ostream& out);

/// BL-1430: the bytes the naval sections take (ships through sightings) - the v81 tail, and in a
/// v88 stream the run between the research books and the growth carry.
std::size_t world_save_ships_section_bytes(const world& w);

/// VERIFICATION ONLY (BL-1527): the v80 stream shape - every per-resource array 55 wide, no
/// naval section (and no carry or ended section) - so the narrowed reader has a producer.
void write_world_snapshot_pre_ship_kit(const world& w, std::ostream& out);

/// VERIFICATION ONLY (the naval merge): the naval branch's v81 stream shape - 56 wide, the
/// naval sections after v79's, no research books, carry or ended section.
void write_world_snapshot_naval_v81(const world& w, std::ostream& out);

/// VERIFICATION ONLY (the naval merge): the v83 stream shape - 55 wide, no naval section.
void write_world_snapshot_pre_stacked(const world& w, std::ostream& out);

/// BL-1527: the bytes ship hulls' one extra element adds to every per-resource array of the
/// stream `w` writes. A harness comparing a pre-v81 stream's length against today's adds it.
std::size_t world_save_ship_hulls_bytes(const world& w);

/// BL-1891, VERIFICATION ONLY: the v112 stream shape - every per-resource array 56 wide.
void write_world_snapshot_pre_era_goods(const world& w, std::ostream& out);

/// BL-1891: the bytes v113's two new columns add over v112 (the carve pricing's two new
/// prices excluded: world_save_carve_pricing_section_bytes counts them at today's width).
/// Not a trailing section, so not in world_save_tail_bytes_after: a sum sizing a v88..v112 stream
/// against today's adds it (world_save_ship_hulls_bytes, sizing v83 and older, already does).
std::size_t world_save_era_goods_bytes(const world& w);

/// BL-1867, VERIFICATION ONLY: the v122 stream shape - every per-resource array 67 wide.
void write_world_snapshot_pre_engines(const world& w, std::ostream& out);

/// BL-1867, VERIFICATION ONLY: the bytes v123's two new per-resource columns add to @p w's
/// stream over a 67-wide one (`world_save_rocket_width_bytes`, from v121, counts them too).
std::size_t world_save_engines_bytes(const world& w);

/// BL-1894, VERIFICATION ONLY: the v115 stream shape - every per-resource array 65 wide.
void write_world_snapshot_pre_antimatter(const world& w, std::ostream& out);

/// BL-1893, VERIFICATION ONLY: the v114 stream shape - every per-resource array 59 wide.
void write_world_snapshot_pre_late_chain(const world& w, std::ostream& out);

/// BL-1892, VERIFICATION ONLY: the v113 stream shape - every per-resource array 58 wide.
void write_world_snapshot_pre_intelligence(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1583): the v80 stream shape - no station section.
void write_world_snapshot_pre_stations(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1612): the v81 stream shape - no Early Space section.
void write_world_snapshot_pre_early_space(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1581): the v82 stream shape - no space-node section.
void write_world_snapshot_pre_space_nodes(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1594): the v83 stream shape - no space-unit section.
void write_world_snapshot_pre_space_units(const world& w, std::ostream& out);

/// VERIFICATION ONLY (BL-1597): the v84 stream shape - no space-battle section.
void write_world_snapshot_pre_space_battles(const world& w, std::ostream& out);

/// BL-1597: the byte length of the v85 space-battle section `w` writes - 8, plus per
/// battle 80 + 9 per withdrawal + 8 per damaged module. The last section of a v85 stream (v86 appends survey knowledge).
std::size_t world_save_space_battle_section_bytes(const world& w);
/// VERIFICATION ONLY (BL-1600): write the v85 shape - no survey-knowledge section.
void write_world_snapshot_pre_prospecting(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1596): the v86 stream shape - no space-convoy section.
void write_world_snapshot_pre_space_convoys(const world& w, std::ostream& out);
/// VERIFICATION ONLY (BL-1598): the v87 stream shape - no debris section.
void write_world_snapshot_pre_debris(const world& w, std::ostream& out);
/// BL-1598: the byte length of the v88 debris section `w` writes - 12, plus 9 per
/// debris node, 8 per worn asset, 8 per battle with quiet days. The last section.
std::size_t world_save_debris_section_bytes(const world& w);
/// VERIFICATION ONLY (BL-1601): the v89 stream shape - no off-world base section.
void write_world_snapshot_pre_offworld_bases(const world& w, std::ostream& out);

/// BL-1453: the recon stock a battle loaded from a pre-v67 stream is given — enough to
/// see every defending unit in full (twice the stealthiest defender's kit stealth, in
/// milli-points: headroom over any terrain multiplier), so a fight already in progress
/// is not blinded by the load.
int32_t legacy_battle_recon_milli(const world& w, const active_battle& b);

/// Read a world snapshot written by `write_world_snapshot` into @p w.
///
/// ATOMIC ON FAILURE. The stream is read into a scratch `world` and moved into
/// @p w only once every field has been read successfully, so a wrong magic, a
/// mismatched version, a corrupt length prefix or a truncated tail leaves @p w
/// EXACTLY as it was. A caller never has to distinguish "failed cleanly" from
/// "failed halfway".
///
/// On success the derived caches are already cleared, so the first read of any
/// of them rebuilds against the loaded world.
///
/// @param w  Destination world, untouched unless the whole read succeeds.
/// @param in Source stream, opened binary.
/// @param mil BL-1455 (terrain and the classes): the class terrain rows, when the
///            caller holds a registry. A pre-v63 stream's shared tiles step their units
///            off by the retreat rule (`resolve_shared_tiles`), and with the rows given
///            no unit steps onto a tile its class cannot enter. Null = no class walls.
/// @return   True if the snapshot was read whole; false on any rejection.
///
/// @p base_price (BL-1422): the authored market base prices - world_gen.lua's
/// `kepler_market.base_price`, the one table generation prices every market from. A
/// stream before v74 predates the five kit goods, so its markets read them at base
/// price 0, which is UNBUYABLE (MARKETS.md § What trades); given the table, every
/// market of such a stream has the kit goods' base price (and its resolved price, 0 in
/// the stream) set from it, exactly as generation would have. Null leaves them 0 - a
/// caller with no authored table (a Lua-free harness) gets the stream as written.
bool read_world_snapshot(world& w, std::istream& in, const military_capability_params* mil = nullptr,
                         const std::array<float, resource_count>* base_price = nullptr);

/// BL-1422: the kit goods (small arms ... drones), in enum order; BL-1436 appends the
/// sixth, airframes; BL-1527 the seventh, ship hulls.
inline constexpr resource_type k_kit_goods[] = {
    resource_type::small_arms, resource_type::armoured_vehicles, resource_type::artillery_pieces,
    resource_type::guided_weapons, resource_type::drones, resource_type::airframes,
    resource_type::ship_hulls,
};

/// BL-1422: set every market's kit-goods base price (and a zero resolved price) from
/// @p base_price, where the stream left it 0. What `read_world_snapshot` does for a
/// pre-v81 stream (a pre-v74 stream lacks all seven; a v74/v75 one lacks two; a v76..v80 one lacks ship hulls).
void reauthor_kit_goods_prices(world& w, const std::array<float, resource_count>& base_price);

/// Drop every derived cache on @p w so the next read of each rebuilds.
///
/// Called by `read_world_snapshot` on success. Exposed because the round-trip
/// harness asserts the rebuild produces identical contents, which means it
/// needs to clear a freshly-generated world the same way a load does.
///
/// Clears: `body_tile_index`, `astar_cost_cache`, `logistics_flood_fields`, the BL-1186 leg
/// caches (`leg_flood_fields`, `leg_path_cache`, `body_port_tiles`), `body_reach_cost`,
/// `lp_anchor_fields`, `body_market_index` (and its count/cursor stamps), `ai_decisions`, and
/// `current_day_tick`.
///
/// @param w World whose caches are dropped.
void clear_derived_state(world& w);
