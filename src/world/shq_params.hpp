#pragma once

// BL-1868 (MILITARY_STANDING_WANTS; MARKETS.md § The one held stock, Ben 2026-12-18) -
// the authored numbers of a Strategic Headquarters' DEFAULT intake. The design settles
// the mechanism (a target and a price cap per good per SHQ, buying faster the further
// under the cap); these are only the defaults a nation opens with, and what a rival's
// scorer re-reads its own settings from (AI_OPPONENT.md § 11, 2026-12-18). Authored under
// `economy.military.shq` in scripts/economy.lua; the defaults here are the authored values
// so a Lua-free harness registry behaves as the game does.
struct shq_params
{
    /// A good's default target: this many months of what its
    /// units draw of it at their camp drain (`carried_month_drain`), their kit's wear included.
    float default_months = 6.0f;
    /// A good's default price cap, x its base price. The intake buys the whole gap at a price
    /// of nothing and none at the cap, so at the base price it buys (1 - 1/mult) of the gap.
    float default_cap_mult = 12.0f;
    /// Each kit good's default target also holds this many units at the capital's SHQ - the
    /// opening's arms reserve, kept topped up (`seed_arms_reserve` lays it down at generation).
    float kit_reserve_small_arms       = 12.0f;
    float kit_reserve_armoured_vehicles = 8.0f;
    float kit_reserve_artillery_pieces  = 6.0f;
    /// Refined fuel on top of the army's draw: two vehicle units' raising (`hire_axis_cost` each).
    /// A nation with no vehicles draws no fuel, so without it none could raise its first.
    float kit_reserve_refined_fuel      = 10.0f;
    /// The opening's months of consumables (rations, ordnance, refined fuel) laid on the SHQ
    /// at generation beside the arms reserve, so no army opens hungry. NR-1440: the opening
    /// reserve opens on the SHQ stockpiles.
    float opening_months = 3.0f;
    /// THE HANDOFF FLOOR (Ben, 2026-12-21): the settle eats the opening stock, so at its end
    /// every nation's stock is topped up to this many months of each consumable and to the
    /// kit reserve, never cut. `shq_handoff_floor`.
    float handoff_months = 3.0f;
    /// The Goods tab's AUTO button (Ben, 2026-12-19), for each good the army draws: this many
    /// months held, at most this many months bought in one, and the cap x the good's base price.
    /// Rations take their own cap: an army goes hungry where food is scarce and dear.
    float auto_months     = 6.0f;
    float auto_buy_months = 2.0f;
    float auto_cap_mult   = 12.0f;
    float auto_cap_mult_rations = 12.0f;
};
