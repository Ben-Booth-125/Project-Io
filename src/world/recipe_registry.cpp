#include "recipe_registry.hpp"

#include "resource_names.hpp"
#include "scripting/lua_state.hpp"

#include <sol/sol.hpp>

#include <algorithm> // std::find_if -- the march-days key check (BL-1445)
#include <tuple>     // BL-1868: the SHQ keys
#include <cmath>     // std::isfinite -- the nation_ai loader's own rejection (Sprint N3 T1)
#include <limits>
#include <utility>
#include <vector>
#include <stdexcept>
#include <string>

namespace {

/// Read a Lua {resource_name = qty} table into a resource-indexed array.
///
/// Quantities are validated as the values that land: a NaN weight passes a
/// `<= 0` guard at every basket injector (NaN compares false), so it would
/// flow straight into `market_component::demand` and from there into price
/// resolution. Reject, never clamp — the loader precedent (BL-647 review).
void read_resource_map(const sol::table& src, std::array<float, resource_count>& dst,
                       const std::string& context)
{
    for (const auto& kv : src)
    {
        const std::string rname = kv.first.as<std::string>();
        bool ok = false;
        const resource_type r = resource_names::resource_from_name(rname, ok);
        if (!ok)
            throw std::runtime_error("Unknown resource '" + rname + "' in " + context);
        const float qty = kv.second.as<float>();
        if (!std::isfinite(qty) || qty < 0.0f)
            throw std::runtime_error("Rejected quantity for '" + rname + "' in " + context
                                     + " (must be finite and >= 0)");
        dst[static_cast<std::size_t>(r)] = qty;
    }
}

/// BL-433: read an optional `era = "any"|"ancient"|"industrial"` field.
///
/// An UNKNOWN string throws rather than falling back to `any`. That is the point:
/// a silent fallback would let a typo ("industial") quietly re-admit a space-era
/// entry to the ancient roster, which is the exact defect this gate exists to
/// close. Absent is fine and means `any` — most entries are shared.
era_band read_era(const sol::table& entry, const std::string& context)
{
    sol::optional<std::string> e = entry["era"];
    if (!e)
        return era_band::any;
    if (*e == "any")        return era_band::any;
    if (*e == "ancient")    return era_band::ancient;
    if (*e == "industrial") return era_band::industrial;
    throw std::runtime_error("Unknown era '" + *e + "' in " + context
                             + " (expected any, ancient or industrial)");
}

/// BL-640: read an optional `baskets = { { era = "...", demand_basket = {...} }, ... }`
/// list of era-banded demand tranches onto @p dst, in authored order.
///
/// THE SAME MECHANISM RECIPES USE, not a parallel one: the band comes from
/// `read_era` above, so an unknown string ("industial") throws at load exactly as
/// it does on a recipe, and the mask applied later is `era_permits`.
///
/// STRICTER THAN A RECIPE IN ONE RESPECT, deliberately: `era` is REQUIRED on a
/// row here, where it is optional on a recipe. A recipe with no band is the
/// common case (most are shared); a row in `baskets` exists ONLY to carry a band,
/// so an absent one is a typo rather than an intent — the shared tranche is the
/// sibling `demand_basket` key, which is where a band-independent weight belongs.
/// A row with no `demand_basket` is rejected for the same reason: it asserts a
/// band and consumes nothing, which is never what was meant.
void read_era_baskets(const sol::table& tbl, std::vector<era_basket>& dst,
                      const std::string& context, bool may_gate = false)
{
    sol::optional<sol::table> rows = tbl["baskets"];
    if (!rows)
        return;
    for (std::size_t i = 1; i <= rows->size(); ++i)
    {
        const std::string rc = context + ".baskets[" + std::to_string(i) + "]";
        sol::optional<sol::table> row = (*rows)[i];
        if (!row)
            throw std::runtime_error("recipe_registry: " + rc + " is not a table");
        if (!(*row)["era"].valid())
            throw std::runtime_error("recipe_registry: " + rc + " has no era "
                                     "(a banded tranche must name its band; put a "
                                     "band-independent weight in demand_basket instead)");
        era_basket b;
        b.era = read_era(*row, rc);
        sol::optional<sol::table> basket = (*row)["demand_basket"];
        if (!basket)
            throw std::runtime_error("recipe_registry: " + rc + " has no demand_basket");
        read_resource_map(*basket, b.demand_basket, rc + ".demand_basket");
        // BL-1891: the gate, validated as the value that lands - refused, never defaulted.
        const sol::object mech = (*row)["mechanic"];
        const sol::object ms   = (*row)["min_scale"];
        const bool has_mech = mech.valid() && mech.get_type() != sol::type::lua_nil;
        const bool has_ms   = ms.valid() && ms.get_type() != sol::type::lua_nil;
        if ((has_mech || has_ms) && !may_gate)
            throw std::runtime_error("recipe_registry: " + rc + " is gated (mechanic/min_scale), "
                                     "and only economy.population_demand may gate a row");
        if (has_mech)
        {
            if (mech.get_type() != sol::type::string || mech.as<std::string>().empty())
                throw std::runtime_error("recipe_registry: " + rc + ".mechanic is not a non-empty string");
            b.mechanic = mech.as<std::string>();
        }
        if (has_ms)
        {
            const double v = ms.get_type() == sol::type::number ? ms.as<double>() : -1.0;
            if (!(v >= 1.0 && v <= 5.0) || v != static_cast<double>(static_cast<int>(v)))
                throw std::runtime_error("recipe_registry: " + rc + ".min_scale is not a centre scale 1..5");
            b.min_scale = static_cast<int>(v);
        }
        dst.push_back(std::move(b));
    }
}

/// Sprint N3 (NR-568): read an optional DECAY RATE, validated AS THE VALUE THAT
/// LANDS — a finite number in [0, 1] — and REJECTED at load otherwise, naming
/// the key. Never clamped: `decayed()` in sentiment.cpp does clamp a rate above
/// 1 as an in-process backstop, but an AUTHORED nonsense rate reaching that
/// clamp would be a silent reinterpretation, which is the thing the
/// untrusted-input rule (io-standing-rules § Determinism & data model) forbids.
/// Checked as a double BEFORE the narrowing cast, so a value that is finite as a
/// Lua number but would not be as a float (> FLT_MAX) is caught by the range
/// test rather than becoming +inf on the way in. A non-number under the key is
/// rejected too, not defaulted — a typo'd `"0.07"` is not an absence.
/// Absent is fine and keeps @p fallback (the inert zero today).
float read_unit_rate(const sol::table& tbl, const char* key, float fallback,
                     const std::string& context)
{
    const sol::object o = tbl[key];
    if (!o.valid() || o.get_type() == sol::type::none || o.get_type() == sol::type::lua_nil)
        return fallback;
    if (o.get_type() != sol::type::number)
        throw std::runtime_error(context + "." + key + " is not a number "
                                 "(expected a finite rate in [0, 1])");
    const double v = o.as<double>();
    if (!std::isfinite(v) || v < 0.0 || v > 1.0)
        throw std::runtime_error(context + "." + key + " = " + std::to_string(v)
                                 + " is not a finite rate in [0, 1]");
    return static_cast<float>(v);
}

/// BL-429: "food_rations_milled" -> "Food Rations Milled" — the pre-existing
/// Build-door title-casing (formerly `pretty_recipe` in selection_panel.cpp),
/// now the DEFAULT a recipe's `display_name` falls back to when none is
/// authored, so every recipe has a legible label without requiring one.
std::string title_case(const std::string& raw)
{
    std::string out = raw;
    bool at_start = true;
    for (char& ch : out)
    {
        if (ch == '_')
        {
            ch = ' ';
            at_start = true;
            continue;
        }
        if (at_start && ch >= 'a' && ch <= 'z')
            ch = static_cast<char>(ch - 'a' + 'A');
        at_start = false;
    }
    return out;
}

/// Sprint N3 T1: a STRICT numeric read for `economy.nation_ai`. Unlike the
/// `get_or` reads elsewhere in this loader -- which fall back to the default on
/// a wrong type and accept any double at all -- this one rejects, naming the
/// key: a non-number, a NaN, an infinity, or a value outside [lo, hi] throws.
/// The scorer these tune is replayable only if its constants are; a NaN that
/// slipped through `get_or` would make every weight it touches NaN, and
/// `nation_budget` would then normalise a vector of NaNs into a spend nobody
/// could reproduce from the authored file. Absent keeps the default.
void read_checked(const sol::table& tbl, const char* key, float& dst, double lo, double hi,
                  const std::string& context)
{
    const sol::object o = tbl[key];
    if (!o.valid() || o.get_type() == sol::type::lua_nil)
        return;
    if (o.get_type() != sol::type::number)
        throw std::runtime_error(context + "." + key + " must be a number");
    const double v = o.as<double>();
    if (!std::isfinite(v) || v < lo || v > hi)
        throw std::runtime_error(context + "." + key + " = " + std::to_string(v)
                                 + " is outside [" + std::to_string(lo) + ", "
                                 + std::to_string(hi) + "] or not finite");
    dst = static_cast<float>(v);
}

/// Integer twin of the above: rejects a fractional value as well as a
/// non-number or an out-of-range one, so `cadence_k = 2.5` does not silently
/// become 2.
void read_checked(const sol::table& tbl, const char* key, int& dst, int lo, int hi,
                  const std::string& context)
{
    const sol::object o = tbl[key];
    if (!o.valid() || o.get_type() == sol::type::lua_nil)
        return;
    if (o.get_type() != sol::type::number)
        throw std::runtime_error(context + "." + key + " must be an integer");
    const double v = o.as<double>();
    if (!std::isfinite(v) || v != std::floor(v) || v < lo || v > hi)
        throw std::runtime_error(context + "." + key + " = " + std::to_string(v)
                                 + " must be an integer in [" + std::to_string(lo) + ", "
                                 + std::to_string(hi) + "]");
    dst = static_cast<int>(v);
}

} // namespace

// --- load_from_lua -----------------------------------------------------------
// (recipe_count / recipe_at are now inline in the header so the SDL/Lua-free world
//  superset links without this translation unit — see recipe_registry.hpp.)

void recipe_registry::load_from_lua(lua_state& lua)
{
    sol::state& s = lua.state();

    // --- recipes (scripts/recipes.lua must have run) ---
    sol::optional<sol::table> recipes_tbl = s["recipes"];
    if (!recipes_tbl)
        throw std::runtime_error("recipe_registry: global 'recipes' table not found "
                                 "(was scripts/recipes.lua loaded?)");

    m_recipes.clear();
    for (std::size_t i = 1; i <= recipes_tbl->size(); ++i)
    {
        sol::optional<sol::table> entry = (*recipes_tbl)[i];
        if (!entry)
            throw std::runtime_error("recipe_registry: recipe entry " + std::to_string(i)
                                     + " is not a table");

        recipe r;
        r.name = entry->get_or<std::string>("name", "");

        sol::optional<sol::table> inputs  = (*entry)["inputs"];
        sol::optional<sol::table> outputs = (*entry)["outputs"];
        if (inputs)  read_resource_map(*inputs,  r.inputs,  "recipe '" + r.name + "' inputs");
        if (outputs) read_resource_map(*outputs, r.outputs, "recipe '" + r.name + "' outputs");

        r.era = read_era(*entry, "recipe '" + r.name + "'"); // BL-433

        // BL-429: named-building identity. Falls back to a title-cased `name`
        // when the author didn't give the recipe a building name of its own.
        r.display_name = entry->get_or<std::string>("display_name", "");
        r.display_authored = !r.display_name.empty();
        if (r.display_name.empty())
            r.display_name = title_case(r.name);

        // BL-434: sub-facility kind. Falls back to the struct default "General"
        // (not "") when absent — see recipe_registry.hpp's field comment for why
        // an empty string is not the fallback.
        r.group = entry->get_or<std::string>("group", "General");
        // One building per product (Ben, 2026-11-11): the method's relation to its
        // building's other methods. Validated against the whole roster below.
        r.variant_of = entry->get_or<std::string>("variant_of", "");
        r.upgrade_of = entry->get_or<std::string>("upgrade_of", "");

        // BL-615: per-recipe stratum-gate radius (the heavy processor class).
        // Absent = 0 = ungated. A negative value is authored nonsense and is
        // rejected at load rather than clamped — the same refuse-don't-coerce
        // contract every other malformed-data path here holds.
        r.centre_proximity_radius = entry->get_or("centre_proximity_radius", 0);
        if (r.centre_proximity_radius < 0)
            throw std::runtime_error("recipe_registry: recipe '" + r.name
                                     + "' has a negative centre_proximity_radius");
        // BL-613: qualified-labour requirement — a fraction by contract, so it
        // rides the same validated [0, 1] reader the sentiment decay rates use
        // (reject, never clamp; absent means 0, ordinary labour only).
        r.qualified_workforce =
            read_unit_rate(*entry, "qualified_workforce", 0.0f, "recipe '" + r.name + "'");
        // BL-1885 (qualification ladder): the two upper tiers, the same reader,
        // and the three together are at most 1 (refused, never rescaled).
        r.advanced_workforce =
            read_unit_rate(*entry, "advanced_workforce", 0.0f, "recipe '" + r.name + "'");
        r.expert_workforce =
            read_unit_rate(*entry, "expert_workforce", 0.0f, "recipe '" + r.name + "'");
        if (r.qualified_workforce + r.advanced_workforce + r.expert_workforce > 1.0f + 1e-6f)
            throw std::runtime_error("recipe_registry: recipe '" + r.name
                                     + "' asks for more than all of its labour qualified"
                                       " (qualified_workforce + advanced_workforce + expert_workforce > 1)");

        // Propellant routes follow the body's air (Ben, 2026-10-09). Absent =
        // any; an unknown string is authored nonsense and rejected at load.
        {
            const std::string air = entry->get_or<std::string>("air", "any");
            if (air == "any")             r.air = recipe_air::any;
            else if (air == "atmosphere") r.air = recipe_air::atmosphere;
            else if (air == "airless")    r.air = recipe_air::airless;
            else
                throw std::runtime_error("recipe_registry: recipe '" + r.name + "' has unknown air '"
                                         + air + "' (any | atmosphere | airless)");
        }

        // BL-1604: the mechanic key the recipe's ground must hold (absent = none).
        r.mechanic = entry->get_or<std::string>("mechanic", "");

        // A retired slot (Ben, 2026-10-27, BL-1438): kept so stored recipe ids
        // never shift; it must name no inputs and no outputs — a retired row
        // that still trades is authored nonsense, refused rather than ignored.
        r.retired = entry->get_or("retired", false);
        r.research_opened = entry->get_or("research_opened", false);
        if (r.retired)
            for (std::size_t k = 0; k < resource_count; ++k)
                if (r.inputs[k] != 0.0f || r.outputs[k] != 0.0f)
                    throw std::runtime_error("recipe_registry: retired recipe '" + r.name
                                             + "' must author no inputs and no outputs");

        // BL-1867: an extraction method. Refused, never coerced: it names no outputs, its
        // multiplier is finite and at least the root's 1, the root draws nothing at 1, and
        // an upgrade both draws a good and yields more.
        r.extraction = entry->get_or("extraction", false);
        read_checked(*entry, "output_multiplier", r.output_multiplier, 1.0, 100.0,
                     "recipe '" + r.name + "'");
        if (!r.extraction && r.output_multiplier != 1.0f)
            throw std::runtime_error("recipe_registry: recipe '" + r.name
                                     + "' authors output_multiplier but is no extraction method");
        if (r.extraction)
        {
            bool draws = false;
            for (std::size_t k = 0; k < resource_count; ++k)
            {
                if (r.outputs[k] != 0.0f)
                    throw std::runtime_error("recipe_registry: extraction method '" + r.name
                                             + "' must author no outputs");
                draws = draws || r.inputs[k] > 0.0f;
            }
            const bool root = r.upgrade_of.empty();
            if (r.retired || !r.variant_of.empty() || root == draws
                || root != (r.output_multiplier == 1.0f))
                throw std::runtime_error("recipe_registry: extraction method '" + r.name
                                         + "' must be a root that draws nothing at x1, or an"
                                           " upgrade that draws a good and yields more");
        }

        m_recipes.push_back(std::move(r));
    }

    // ONE BUILDING PER PRODUCT (Ben, 2026-11-11; PRODUCTION.md § One building per
    // product). Refused at load, never coerced:
    //   (1) a building (`group`) makes ONE product — every live recipe in it shares
    //       its primary output;
    //   (2) `upgrade_of` / `variant_of` name a live recipe of the same building, never
    //       both on one row, and a variant never names an upgrade;
    //   (3) every pair of a building's methods a nation could run side by side (their
    //       bands overlap and their airs do not exclude each other) is TAGGED: at most
    //       one of them is the untagged root. Propellant's air pair is a precondition,
    //       not a choice, so (3) does not ask it.
    {
        std::map<std::string, std::size_t> product_of; // group -> first recipe's index
        for (std::size_t i = 0; i < m_recipes.size(); ++i)
        {
            const recipe& r = m_recipes[i];
            if (r.retired)
                continue;
            const auto [it, fresh] = product_of.emplace(r.group, i);
            if (!fresh && m_recipes[it->second].extraction != r.extraction) // BL-1867
                throw std::runtime_error("recipe_registry: building '" + r.group
                                         + "' mixes extraction methods and processing recipes");
            if (!fresh && primary_output_resource(m_recipes[it->second]) != primary_output_resource(r))
                throw std::runtime_error("recipe_registry: building '" + r.group + "' makes two products ('"
                                         + m_recipes[it->second].name + "' and '" + r.name
                                         + "'); one building makes one product");
            if (!r.upgrade_of.empty() && !r.variant_of.empty())
                throw std::runtime_error("recipe_registry: recipe '" + r.name
                                         + "' is tagged both upgrade_of and variant_of");
            for (const std::string* tag : {&r.upgrade_of, &r.variant_of})
            {
                if (tag->empty())
                    continue;
                const recipe* base = nullptr;
                for (const recipe& o : m_recipes)
                    if (o.name == *tag)
                        base = &o;
                if (base == nullptr || base->retired || base->group != r.group || base == &r)
                    throw std::runtime_error("recipe_registry: recipe '" + r.name + "' names '" + *tag
                                             + "', which is not another method of its building '"
                                             + r.group + "'");
                if (tag == &r.variant_of && !base->upgrade_of.empty())
                    throw std::runtime_error("recipe_registry: recipe '" + r.name
                                             + "' is a variant of an upgrade ('" + *tag + "')");
            }
        }
        const auto bands_overlap = [](era_band a, era_band b) {
            return a == era_band::any || b == era_band::any || a == b;
        };
        const auto airs_meet = [](recipe_air a, recipe_air b) {
            return a == recipe_air::any || b == recipe_air::any || a == b;
        };
        for (std::size_t i = 0; i < m_recipes.size(); ++i)
            for (std::size_t j = i + 1; j < m_recipes.size(); ++j)
            {
                const recipe& a = m_recipes[i];
                const recipe& b = m_recipes[j];
                if (a.retired || b.retired || a.group != b.group)
                    continue;
                if (!a.upgrade_of.empty() || !a.variant_of.empty()
                    || !b.upgrade_of.empty() || !b.variant_of.empty())
                    continue;
                if (bands_overlap(a.era, b.era) && airs_meet(a.air, b.air))
                    throw std::runtime_error("recipe_registry: '" + a.name + "' and '" + b.name
                                             + "' are two untagged methods of '" + a.group
                                             + "'; tag one `upgrade_of` or `variant_of` the other");
            }
    }

    // BL-433: a fresh load starts band-agnostic. The caller (app::load_economy)
    // sets the campaign's band immediately after; a harness that never sets one
    // keeps the full roster, which is what R3 asserts.
    m_era = era_band::any;
    rebuild_allowed();

    // --- economy constants (scripts/economy.lua must have run) ---
    sol::optional<sol::table> econ = s["economy"];
    if (!econ)
        throw std::runtime_error("recipe_registry: global 'economy' table not found "
                                 "(was scripts/economy.lua loaded?)");

    sol::optional<sol::table> thr = (*econ)["thresholds"];
    if (thr)
    {
        m_t_full = thr->get_or("t_full", 1.0f);
        m_t_idle = thr->get_or("t_idle", 0.2f);
        // BL-739: validated as the value that lands — a floor outside [0, 1]
        // is rejected, never clamped (the loader precedent).
        const float floor = thr->get_or("idle_maintenance_floor", m_idle_maintenance_floor);
        if (!std::isfinite(floor) || floor < 0.0f || floor > 1.0f)
            throw std::runtime_error("economy.thresholds.idle_maintenance_floor must be "
                                     "finite and in [0, 1]");
        m_idle_maintenance_floor = floor;
    }

    // BL-365 population-growth gate (economy.population_growth). Scalars fall
    // back to the struct defaults so a partial table still loads. This is the
    // surviving remnant of the old BL-078 substrate model (see growth_params).
    sol::optional<sol::table> growth = (*econ)["population_growth"];
    if (growth)
    {
        growth_params gp;
        // BL-1163: `demand_basket` here is RETIRED — the growth basket is the
        // household basket (population_demand). A leftover table is refused
        // rather than silently ignored, so nobody tunes a list nothing reads.
        if (sol::optional<sol::table> retired = (*growth)["demand_basket"]; retired)
            throw std::runtime_error("recipe_registry: economy.population_growth.demand_basket is retired "
                                     "(BL-1163) - the growth basket is economy.population_demand's");
        gp.growth_met_threshold = growth->get_or("growth_met_threshold", gp.growth_met_threshold);
        gp.base_rate_raw        = growth->get_or("base_rate_raw", gp.base_rate_raw);
        gp.base_rate_qualified  = growth->get_or("base_rate_qualified", gp.base_rate_qualified);
        gp.consumer_bonus       = growth->get_or("consumer_bonus", gp.consumer_bonus);
        gp.decline_rate         = growth->get_or("decline_rate", gp.decline_rate);
        // POPULATION_GROWTH_RATE: refused, never clamped (the authored-rate rule).
        // An annual rate is a share of heads in [0, 0.25]: above a quarter a
        // year no human population has sustained, and the dial is a typo.
        const auto in_range = [](float v, float lo, float hi) {
            return std::isfinite(v) && v >= lo && v <= hi;
        };
        if (!in_range(gp.growth_met_threshold, 0.0f, 1.0f))
            throw std::runtime_error("recipe_registry: economy.population_growth.growth_met_threshold "
                                     "must be finite and in [0, 1]");
        if (!in_range(gp.base_rate_raw, 0.0f, 0.25f) || !in_range(gp.base_rate_qualified, 0.0f, 0.25f)
            || !in_range(gp.decline_rate, 0.0f, 0.25f))
            throw std::runtime_error("recipe_registry: economy.population_growth base_rate_raw, "
                                     "base_rate_qualified and decline_rate must be finite and in [0, 0.25]");
        if (!in_range(gp.consumer_bonus, 0.0f, 4.0f))
            throw std::runtime_error("recipe_registry: economy.population_growth.consumer_bonus "
                                     "must be finite and in [0, 4]");
        m_growth = gp;
    }

    // BL-617 population-migration rates (economy.migration). Validated, never
    // clamped (the authored-rate rule the sentiment decay reader set): a
    // permille outside [0, 1000], a non-finite/negative wage weight, or a
    // selectivity below 1 (which would make emigration RAISE the origin
    // nation's qualification — the design inverted) is refused outright.
    sol::optional<sol::table> migr = (*econ)["migration"];
    if (migr)
    {
        migration_params mp;
        mp.rate_permille         = migr->get_or("rate_permille",         mp.rate_permille);
        mp.neutral_gate_permille = migr->get_or("neutral_gate_permille", mp.neutral_gate_permille);
        mp.wage_weight           = migr->get_or("wage_weight",           mp.wage_weight);
        mp.qualified_selectivity = migr->get_or("qualified_selectivity", mp.qualified_selectivity);
        if (!std::isfinite(mp.rate_permille) || mp.rate_permille < 0.0f || mp.rate_permille > 1000.0f)
            throw std::runtime_error("economy.migration.rate_permille must be in [0, 1000]");
        if (mp.neutral_gate_permille < 0 || mp.neutral_gate_permille > 1000)
            throw std::runtime_error("economy.migration.neutral_gate_permille must be in [0, 1000]");
        if (!std::isfinite(mp.wage_weight) || mp.wage_weight < 0.0f)
            throw std::runtime_error("economy.migration.wage_weight must be finite and >= 0");
        if (!std::isfinite(mp.qualified_selectivity) || mp.qualified_selectivity < 1.0f)
            throw std::runtime_error("economy.migration.qualified_selectivity must be finite and >= 1");
        m_migration = mp;
    }

    // BL-368 population-demand model (economy.population_demand). Scalars fall
    // back to the struct defaults so a partial table still loads.
    sol::optional<sol::table> pop_demand = (*econ)["population_demand"];
    if (pop_demand)
    {
        population_demand_params pd;
        sol::optional<sol::table> pd_basket = (*pop_demand)["demand_basket"];
        if (pd_basket)
            read_resource_map(*pd_basket, pd.demand_basket, "economy.population_demand.demand_basket");
        pd.demand_elasticity = pop_demand->get_or("demand_elasticity", pd.demand_elasticity);
        pd.elasticity_min    = pop_demand->get_or("elasticity_min",    pd.elasticity_min);
        pd.elasticity_max    = pop_demand->get_or("elasticity_max",    pd.elasticity_max);
        pd.demand_scale      = pop_demand->get_or("demand_scale",      pd.demand_scale);
        // BL-640: the era-banded tranches beside the shared basket above.
        read_era_baskets(*pop_demand, pd.baskets, "economy.population_demand", true); // BL-1891: may gate
        set_population_demand(pd); // folds the tranches under the current band
    }

    // BL-340/BL-365 background-industrial-demand model (economy.background_demand).
    // Scalars fall back to the struct defaults so a partial table still loads.
    sol::optional<sol::table> bg_demand = (*econ)["background_demand"];
    if (bg_demand)
    {
        background_demand_params bd;
        sol::optional<sol::table> bd_basket = (*bg_demand)["demand_basket"];
        if (bd_basket)
            read_resource_map(*bd_basket, bd.demand_basket, "economy.background_demand.demand_basket");
        bd.demand_elasticity = bg_demand->get_or("demand_elasticity", bd.demand_elasticity);
        bd.elasticity_min    = bg_demand->get_or("elasticity_min",    bd.elasticity_min);
        bd.elasticity_max    = bg_demand->get_or("elasticity_max",    bd.elasticity_max);
        bd.demand_scale      = bg_demand->get_or("demand_scale",      bd.demand_scale);
        // BL-1217 lever D: absent -> false -> the basket bids only (today).
        {
            const sol::object c = (*bg_demand)["consumes"];
            if (c.valid() && c.get_type() != sol::type::lua_nil)
            {
                if (c.get_type() != sol::type::boolean)
                    throw std::runtime_error("economy.background_demand.consumes: "
                                             "must be a boolean");
                bd.consumes = c.as<bool>();
            }
        }
        read_era_baskets(*bg_demand, bd.baskets, "economy.background_demand"); // BL-640
        set_background_demand(bd);
    }

    // BL-647 endemic-luxury-demand model (economy.endemic_demand). The basket
    // and era rows reuse the two siblings' readers; the scalars are VALIDATED
    // AS THE VALUES THAT LAND and REJECTED out of range rather than clamped —
    // a wealth-scaled channel tuned by a NaN or a negative spread is a channel
    // nobody can replay (the read_checked / read_unit_rate precedent).
    sol::optional<sol::table> en_demand = (*econ)["endemic_demand"];
    if (en_demand)
    {
        endemic_demand_params ed;
        sol::optional<sol::table> ed_basket = (*en_demand)["demand_basket"];
        if (ed_basket)
            read_resource_map(*ed_basket, ed.demand_basket, "economy.endemic_demand.demand_basket");
        read_checked(*en_demand, "demand_elasticity", ed.demand_elasticity, 0.0, 10.0,
                     "economy.endemic_demand");
        read_checked(*en_demand, "elasticity_min", ed.elasticity_min, 0.0, 100.0,
                     "economy.endemic_demand");
        read_checked(*en_demand, "elasticity_max", ed.elasticity_max, 0.0, 100.0,
                     "economy.endemic_demand");
        if (ed.elasticity_min > ed.elasticity_max)
            throw std::runtime_error("economy.endemic_demand: elasticity_min "
                                     "exceeds elasticity_max");
        read_checked(*en_demand, "wealth_scale", ed.wealth_scale, 0.0, 1.0,
                     "economy.endemic_demand");
        ed.preference_spread = read_unit_rate(*en_demand, "preference_spread",
                                              ed.preference_spread,
                                              "economy.endemic_demand");
        read_era_baskets(*en_demand, ed.baskets, "economy.endemic_demand");
        set_endemic_demand(ed);
    }

    // BL-442 price band (economy.price_band) — authored once here, read by BOTH
    // resolve_price (market_clearing.cpp) and wf_target_price (economy_system.cpp).
    sol::optional<sol::table> price_band = (*econ)["price_band"];
    if (price_band)
    {
        price_band_params pb;
        pb.floor_mult = price_band->get_or("floor_mult", pb.floor_mult);
        pb.ceil_mult  = price_band->get_or("ceil_mult",  pb.ceil_mult);
        // BL-654: the buyer's reservation ceiling, in the same authored family.
        // Absent -> 0.0 -> no goods draw ever buys, the pre-BL-654 behaviour.
        pb.reservation_mult = price_band->get_or("reservation_mult", pb.reservation_mult);
        pb.import_mult      = price_band->get_or("import_mult", pb.import_mult);
        // BL-1921: true or false, nothing else - Lua reads 0 as true, so a number here
        // would quietly mean the opposite of what it says.
        {
            const sol::object dial = (*price_band)["imports_need_a_maker_at_home"];
            if (dial.valid() && dial.get_type() != sol::type::lua_nil)
            {
                if (dial.get_type() != sol::type::boolean)
                    throw std::runtime_error("economy.price_band.imports_need_a_maker_at_home must be true or false");
                pb.imports_need_a_maker_at_home = dial.as<bool>();
            }
        }
        // BL-1172: the shelf's share of supply, in ticks of demand. Absent ->
        // 0 -> listings only, the price law before the ruling.
        pb.shelf_supply_ticks = price_band->get_or("shelf_supply_ticks", pb.shelf_supply_ticks);
        pb.handoff_shelf_mult = price_band->get_or("handoff_shelf_mult", pb.handoff_shelf_mult);
        if (!std::isfinite(pb.handoff_shelf_mult) || pb.handoff_shelf_mult < 1.0f || pb.handoff_shelf_mult > 1000.0f)
            throw std::runtime_error("economy.price_band.handoff_shelf_mult must be between 1 and 1000");
        m_price_band = pb;
    }

    // BL-1179 shelf spoilage (economy.shelf_spoilage) — MARKETS.md § The shelf
    // spoils. Keyed by RESOURCE NAME; an unknown name throws (read_resource_map's
    // contract, by hand here because the range differs). Each rate is validated
    // AS THE VALUE THAT LANDS: a finite number in (0, 1], checked as a double
    // before the narrowing cast. ZERO IS REJECTED, not read as "no spoilage":
    // the ruling is that every good spoils, durables slowest "but never zero",
    // so an authored 0 is an authoring error. Reject, never clamp. Absent table
    // = no good spoils (the pre-BL-1179 shelf), the price_band tolerance.
    // Present but NOT a table (e.g. `shelf_spoilage = 0.1`) is refused, not
    // read as absent: sol::optional<sol::table> would come back empty and
    // silently disable spoilage. Only a truly absent key means no spoilage.
    {
        const sol::object spoil_obj = (*econ)["shelf_spoilage"];
        if (spoil_obj.valid() && spoil_obj.get_type() != sol::type::lua_nil
            && spoil_obj.get_type() != sol::type::table)
            throw std::runtime_error("economy.shelf_spoilage is present but not a table "
                                     "(expected { <resource> = <rate in (0, 1]>, ... }; omit it for no spoilage)");
    }
    sol::optional<sol::table> spoil = (*econ)["shelf_spoilage"];
    if (spoil)
    {
        std::array<float, resource_count> rates = {};
        for (const auto& kv : *spoil)
        {
            const std::string rkey = kv.first.as<std::string>();
            bool ok = false;
            const resource_type rt = resource_names::resource_from_name(rkey, ok);
            if (!ok)
                throw std::runtime_error("Unknown resource '" + rkey + "' in economy.shelf_spoilage");
            if (kv.second.get_type() != sol::type::number)
                throw std::runtime_error("economy.shelf_spoilage." + rkey
                                         + " is not a number (expected a rate in (0, 1])");
            const double v = kv.second.as<double>();
            if (!std::isfinite(v) || v <= 0.0 || v > 1.0)
                throw std::runtime_error("economy.shelf_spoilage." + rkey + " = " + std::to_string(v)
                                         + " is not a finite rate in (0, 1] (a good never spoils at zero)");
            rates[static_cast<std::size_t>(rt)] = static_cast<float>(v);
        }
        m_shelf_spoilage = rates;
    }

    // BL-708 grid goods (economy.grid_goods) — docs/economy/PRODUCTION.md § Power,
    // docs/economy/LOGISTICS.md § 3a.
    //
    // ABSENT TABLE = no good is a grid good and no store is capped = the
    // pre-BL-708 behaviour exactly, the same tolerance economy.price_band's
    // reservation_mult and economy.building_upkeep's rates both carry.
    //
    // Keyed by RESOURCE NAME, and an unknown name THROWS rather than being
    // skipped — read_resource_map's own contract, applied here by hand because
    // the value is a sub-table rather than a number. A typo'd `powr` would
    // otherwise author a grid rule nothing ever reads, which is the
    // silent-nothing this authoring seam must not do.
    sol::optional<sol::table> grid = (*econ)["grid_goods"];
    if (grid)
    {
        grid_goods_params gg;
        for (const auto& kv : *grid)
        {
            const std::string rkey = kv.first.as<std::string>();
            bool ok = false;
            const resource_type rt = resource_names::resource_from_name(rkey, ok);
            if (!ok)
                throw std::runtime_error("recipe_registry: economy.grid_goods names an unknown "
                                         "resource '" + rkey + "'");
            const std::size_t ri = static_cast<std::size_t>(rt);

            sol::table row = kv.second.as<sol::table>();
            gg.is_grid[ri] = row.get_or("transmitted", false);
            const float ceiling = row.get_or("stockpile_ceiling", 0.0f);
            // Rejected by name rather than clamped — the untrusted-input rule at
            // the authoring boundary. A negative ceiling would make every store
            // permanently over-full and silently stop every generator in the
            // world; a non-finite one would poison the min() that applies it.
            if (!std::isfinite(ceiling) || ceiling < 0.0f)
                throw std::runtime_error("recipe_registry: economy.grid_goods." + rkey
                                         + ".stockpile_ceiling must be finite and >= 0");
            gg.stockpile_ceiling[ri] = ceiling;
        }
        m_grid_goods = gg;
    }

    // BL-263 spontaneous-market-emergence tunables (economy.market_emergence).
    sol::optional<sol::table> market_emergence = (*econ)["market_emergence"];
    if (market_emergence)
    {
        market_emergence_params me;
        me.price_distance_gain = market_emergence->get_or("price_distance_gain", me.price_distance_gain);
        m_market_emergence = me;
    }

    // BL-095 construction-gate (economy.construction).
    sol::optional<sol::table> construction = (*econ)["construction"];
    if (construction)
    {
        construction_params cp;
        cp.max_stretch = construction->get_or("max_stretch", cp.max_stretch);
        cp.credit_cost_mult = construction->get_or("credit_cost_mult", cp.credit_cost_mult);
        cp.material_cost_mult = construction->get_or("material_cost_mult", cp.material_cost_mult);
        if (!(cp.credit_cost_mult > 0.0f) || !(cp.material_cost_mult > 0.0f))
            throw std::runtime_error("economy.construction cost multipliers must be > 0");
        m_has_cost_curve = cp.credit_cost_mult != 1.0f || cp.material_cost_mult != 1.0f;
        cp.max_logistics_reach = construction->get_or("max_logistics_reach", cp.max_logistics_reach);
        cp.site_time_reach_scale = construction->get_or("site_time_reach_scale", cp.site_time_reach_scale);
        cp.site_time_stack_discount = construction->get_or("site_time_stack_discount", cp.site_time_stack_discount);
        cp.site_time_stack_min = construction->get_or("site_time_stack_min", cp.site_time_stack_min);
        // BL-709's construction-capacity dials are RETIRED (Ben, 2026-10-27,
        // BL-1438 retire construction capacity): refused by name, as
        // `demand_basket` is, so a stale authoring fails loudly, never unread.
        for (const char* key : { "capacity_per_build_tick", "seed_capacity_per_building" })
        {
            const sol::object o = (*construction)[key];
            if (o.valid() && o.get_type() != sol::type::lua_nil)
                throw std::runtime_error(std::string("recipe_registry: economy.construction.") + key
                                         + " is retired (BL-1438: construction capacity retired,"
                                           " Ben 2026-10-27) - remove it");
        }
        m_construction = cp;
    }

    // BL-1734 (Ben, 2026-11-22; FINANCE.md § Building operating cost): one authored
    // scale on every building type's maintenance constant, so building profit is
    // lower across the board and a new building takes about a year of net to afford.
    float maintenance_mult = 1.0f;
    if (sol::optional<sol::table> op = (*econ)["operating_cost"])
    {
        maintenance_mult = op->get_or("maintenance_mult", 1.0f);
        if (!(maintenance_mult > 0.0f) || !std::isfinite(maintenance_mult))
            throw std::runtime_error("economy.operating_cost.maintenance_mult must be > 0");
        const float rate = op->get_or("running_cost_rate", 0.0f);
        if (!(rate >= 0.0f && rate <= 1.0f)) // false for NaN too
            throw std::runtime_error("economy.operating_cost.running_cost_rate must be in [0, 1]");
        m_running_cost_rate = rate;
    }

    sol::optional<sol::table> buildings = (*econ)["buildings"];
    if (buildings)
    {
        struct named_type { const char* key; building_type type; };
        const named_type types[] = {
            { "extraction_site",      building_type::extraction_site },
            { "processing_facility",  building_type::processing_facility },
            { "port",                 building_type::port },
            { "launchpad",            building_type::launchpad },
            { "inland_logistics_hub", building_type::inland_logistics_hub }, // BL-149
            { "military_base",        building_type::military_base },        // BL-325 S1
            { "research_institute",   building_type::research_institute },   // BL-332
            { "schooling",            building_type::schooling },            // BL-615
            { "university",           building_type::university },           // BL-615
            { "planetary_marketplace", building_type::planetary_marketplace }, // BL-1266
            { "railway_station",      building_type::railway_station },      // BL-1255
            { "airbase",              building_type::airbase },              // BL-1449
            { "bunker",               building_type::bunker },               // BL-1426
            { "astronaut_training_centre", building_type::astronaut_training_centre }, // BL-1585
            { "orbital_defence_battery", building_type::orbital_defence_battery }, // BL-1599
            { "missile_silo", building_type::missile_silo }, // BL-1643
            { "centre_works", building_type::centre_works }, // BL-1776
        };
        for (const named_type& nt : types)
        {
            sol::optional<sol::table> b = (*buildings)[nt.key];
            if (!b)
                continue;
            building_economics e;
            e.base_rate   = b->get_or("base_rate",   0.0f);
            e.maintenance = b->get_or("maintenance", 0.0f) * maintenance_mult; // BL-1734
            e.base_wage   = b->get_or("base_wage",   0.0f);
            e.build_cost  = b->get_or("build_cost",  0.0f);
            // Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md
            // § Construction is measured in days): authored as
            // `build_duration_days`, held here in quarters (days / 90) for every
            // reader that paces or prices a build by the quarter. An un-migrated
            // table's `build_duration_ticks` (quarters) still reads.
            e.build_duration_ticks = b->get_or("build_duration_ticks", 0.0f);
            if (const float days = b->get_or("build_duration_days", 0.0f); days > 0.0f)
                e.build_duration_ticks = days / static_cast<float>(k_construction_quarter_days);
            // BL-436: richness -> rate conversion. Absent reference = 0 keeps the
            // raw pre-BL-436 behaviour, so an un-migrated economy.lua is unchanged.
            e.richness_reference   = b->get_or("richness_reference", 0.0f);
            e.richness_min         = b->get_or("richness_min", 0.25f);
            e.richness_max         = b->get_or("richness_max", 2.0f);
            // Optional resource material cost (BL-044).
            sol::optional<sol::table> rcosts = (*b)["resource_costs"];
            if (rcosts)
            {
                read_resource_map(*rcosts, e.resource_build_cost,
                                  std::string("buildings.") + nt.key + ".resource_costs");
                m_authored_type_cost[static_cast<std::size_t>(nt.type)] = e.resource_build_cost;
                for (float& v : e.resource_build_cost) v *= m_construction.material_cost_mult;
            }
            e.era = read_era(*b, std::string("buildings.") + nt.key); // BL-433

            // BL-615 stratum placement gate (POPULATION.md § Strata gate
            // buildings). All three fields optional; the defaults gate nothing.
            // Out-of-range values are REJECTED at load, never clamped — the
            // scale ladder is 1..5, so a min_centre_scale outside [0,5] names
            // a stratum that does not exist.
            e.gate.requires_centre = b->get_or("requires_centre", false);
            e.gate.min_centre_scale = b->get_or("min_centre_scale", 0);
            if (e.gate.min_centre_scale < 0 || e.gate.min_centre_scale > 5)
                throw std::runtime_error(std::string("recipe_registry: buildings.") + nt.key
                                         + ".min_centre_scale is outside the 0-5 stratum ladder");
            e.gate.centre_proximity_radius = b->get_or("centre_proximity_radius", 0);
            if (e.gate.centre_proximity_radius < 0)
                throw std::runtime_error(std::string("recipe_registry: buildings.") + nt.key
                                         + ".centre_proximity_radius is negative");

            m_building_econ[static_cast<std::size_t>(nt.type)] = e;

            // Per-building flat credits (Ben, 2026-11-25; PRODUCTION.md § What a building
            // costs and earns): an extraction target or a processing recipe may carry its own
            // credit figure, so each product building lands in its family's band. Keyed as
            // material_overrides is; an unknown name or a non-finite or negative figure throws.
            if (sol::optional<sol::table> credits = (*b)["credit_overrides"])
            {
                if (nt.type != building_type::extraction_site
                    && nt.type != building_type::processing_facility)
                    throw std::runtime_error(std::string("recipe_registry: buildings.") + nt.key
                                             + ".credit_overrides is only read on extraction_site"
                                               " and processing_facility");
                for (const auto& kv : *credits)
                {
                    const std::string key = kv.first.as<std::string>();
                    const sol::optional<float> v = kv.second.as<sol::optional<float>>();
                    if (!v || !std::isfinite(*v) || *v < 0.0f)
                        throw std::runtime_error(std::string("recipe_registry: buildings.") + nt.key
                                                 + ".credit_overrides." + key
                                                 + " must be a finite number >= 0");
                    if (nt.type == building_type::extraction_site)
                    {
                        bool ok = false;
                        const resource_type target = resource_names::resource_from_name(key, ok);
                        if (!ok)
                            throw std::runtime_error("recipe_registry: buildings.extraction_site."
                                                     "credit_overrides has an unknown target '" + key + "'");
                        m_extraction_credit_overrides[target] = *v;
                    }
                    else
                    {
                        const std::uint16_t rid = recipe_id(key);
                        if (rid == no_recipe)
                            throw std::runtime_error("recipe_registry: buildings.processing_facility."
                                                     "credit_overrides names an unknown recipe '" + key + "'");
                        m_processing_credit_overrides[rid] = *v;
                    }
                }
            }

            // BL-590: per-named-building material overrides, authored beside the
            // type's own resource_costs. extraction_site is keyed by target
            // resource NAME; processing_facility by recipe NAME (resolved to an
            // id here, while m_recipes is already loaded — recipes load before
            // economy constants, see this function's own top). An unrecognised
            // name throws the same as resource_costs' own read_resource_map does
            // — this seam must not silently drop a typo'd override.
            sol::optional<sol::table> overrides = (*b)["material_overrides"];
            if (overrides && nt.type == building_type::extraction_site)
            {
                for (const auto& kv : *overrides)
                {
                    const std::string key = kv.first.as<std::string>();
                    bool ok = false;
                    const resource_type target = resource_names::resource_from_name(key, ok);
                    if (!ok)
                        throw std::runtime_error("recipe_registry: buildings.extraction_site."
                                                 "material_overrides has an unknown target '"
                                                 + key + "'");
                    sol::table entry = kv.second.as<sol::table>();
                    std::array<float, resource_count> cost{};
                    read_resource_map(entry, cost,
                                      "buildings.extraction_site.material_overrides." + key);
                    m_authored_extraction_overrides[target] = cost;
                    for (float& v : cost) v *= m_construction.material_cost_mult;
                    m_extraction_material_overrides[target] = cost;
                }
            }
            // The curve's own materials (Ben, 2026-11-07), added to a target's live bill: what
            // reaches the camps, whose authored baskets are too cheap for any scale to matter.
            if (sol::optional<sol::table> extra = (*b)["curve_materials"]; extra && nt.type == building_type::extraction_site)
            {
                for (const auto& kv : *extra)
                {
                    const std::string key = kv.first.as<std::string>();
                    bool ok = false;
                    const resource_type target = resource_names::resource_from_name(key, ok);
                    if (!ok)
                        throw std::runtime_error("recipe_registry: buildings.extraction_site."
                                                 "curve_materials has an unknown target '" + key + "'");
                    sol::table entry = kv.second.as<sol::table>();
                    std::array<float, resource_count> add{};
                    read_resource_map(entry, add, "buildings.extraction_site.curve_materials." + key);
                    const auto it = m_extraction_material_overrides.find(target);
                    if (it == m_extraction_material_overrides.end())
                        throw std::runtime_error("recipe_registry: curve_materials." + key
                                                 + " names a target with no material override");
                    for (std::size_t r = 0; r < resource_count; ++r)
                    {
                        it->second[r] += add[r];
                        // The curve's materials are a curve on their own: with both
                        // multipliers at 1 the live row still differs from the authored
                        // one, so the settle must be put back on the authored bill.
                        if (add[r] != 0.0f)
                            m_has_cost_curve = true;
                    }
                }
            }
            else if (overrides && nt.type == building_type::processing_facility)
            {
                for (const auto& kv : *overrides)
                {
                    const std::string key = kv.first.as<std::string>();
                    const std::uint16_t rid = recipe_id(key);
                    if (rid == no_recipe)
                        throw std::runtime_error("recipe_registry: buildings.processing_facility."
                                                 "material_overrides names an unknown recipe '"
                                                 + key + "'");
                    sol::table entry = kv.second.as<sol::table>();
                    std::array<float, resource_count> cost{};
                    read_resource_map(entry, cost,
                                      "buildings.processing_facility.material_overrides." + key);
                    m_authored_processing_overrides[rid] = cost;
                    for (float& v : cost) v *= m_construction.material_cost_mult;
                    m_processing_material_overrides[rid] = cost;
                }
            }
        }
    }

    // BL-332 research accumulation rate (economy.military). BL-455 removed
    // military_points_per_base_tick; an economy.lua still carrying the key is
    // simply ignored, which is the same tolerance every other get_or here has.
    sol::optional<sol::table> military = (*econ)["military"];
    if (military)
    {
        military_capability_params mp;
        // BL-394: hire_unit's credit cost (floor + power-scaled component).
        mp.hire_base_cost      = military->get_or("hire_base_cost",      mp.hire_base_cost);
        mp.hire_cost_per_power = military->get_or("hire_cost_per_power", mp.hire_cost_per_power);

        // BL-454: standing-force upkeep (economy.military.unit_upkeep). Absent
        // table = every rate zero = the pre-BL-454 arithmetic, unchanged.
        sol::optional<sol::table> upk = (*military)["unit_upkeep"];
        if (upk)
        {
            unit_upkeep_params up;
            up.credits_per_head           = upk->get_or("credits_per_head",           up.credits_per_head);
            up.credits_per_head_per_power = upk->get_or("credits_per_head_per_power", up.credits_per_head_per_power);
            up.supply_decay_permille      = upk->get_or("supply_decay_permille",      up.supply_decay_permille);
            up.supply_recovery_permille   = upk->get_or("supply_recovery_permille",   up.supply_recovery_permille);
            up.out_of_supply_reach        = upk->get_or("out_of_supply_reach",        up.out_of_supply_reach);
            // The goods half of the cost VECTOR, authored as an ordinary
            // {resource_name = qty} table so naming the good (ordnance, rations)
            // is a data change and never a code change.
            sol::optional<sol::table> goods = (*upk)["goods_per_head"];
            if (goods)
                read_resource_map(*goods, up.goods_per_head, "military.unit_upkeep.goods_per_head");
            mp.upkeep = up;
        }

        // BL-1445 (move by days; MILITARY.md § Marching): DAYS PER PLAINS TILE, by land
        // class (`march_days_per_tile`) and, for pre-modern rows, by cls
        // (`march_days_per_tile_by_cls`). Absent table = every class at 0 = no unit can
        // march — the seam still accepts march_unit and stores the path. A PRESENT entry
        // must be a positive, finite number of days, and every key must name a class:
        // a zero, a negative, an infinity, a NaN, a non-number or a typo'd key throws,
        // naming it, rather than being read as "cannot march" (the untrusted-input rule:
        // an authored nonsense speed is never silently reinterpreted). Checked as a
        // double before the narrowing cast, so a value finite in Lua but not as a float
        // is caught too.
        const auto read_days = [](const sol::table& tbl, const std::string& context,
                                  const std::vector<std::pair<const char*, std::size_t>>& keys,
                                  float* dst) {
            for (const auto& kv : tbl)
            {
                if (kv.first.get_type() != sol::type::string)
                    throw std::runtime_error(context + " has a non-string key");
                const std::string key = kv.first.as<std::string>();
                const auto it = std::find_if(keys.begin(), keys.end(),
                                             [&](const auto& k) { return key == k.first; });
                if (it == keys.end())
                    throw std::runtime_error("Unknown class '" + key + "' in " + context);
                if (kv.second.get_type() != sol::type::number)
                    throw std::runtime_error(context + "." + key + " must be a number of days");
                const double v = kv.second.as<double>();
                if (!std::isfinite(v) || v <= 0.0 || v > 1.0e6)
                    throw std::runtime_error(context + "." + key + " = " + std::to_string(v)
                                             + " is not a positive, finite number of days");
                dst[it->second] = static_cast<float>(v);
            }
        };
        if (sol::optional<sol::table> days = (*military)["march_days_per_tile"])
            read_days(*days, "military.march_days_per_tile",
                      { { "infantry",      static_cast<std::size_t>(land_class::infantry) },
                        { "motorised",     static_cast<std::size_t>(land_class::motorised) },
                        { "mechanised",    static_cast<std::size_t>(land_class::mechanised) },
                        { "light_armour",  static_cast<std::size_t>(land_class::light_armour) },
                        { "armour",        static_cast<std::size_t>(land_class::armour) },
                        { "artillery",     static_cast<std::size_t>(land_class::artillery) },
                        { "air_defence",   static_cast<std::size_t>(land_class::air_defence) } },
                      mp.march_days_per_land_class.data());
        if (sol::optional<sol::table> days = (*military)["march_days_per_tile_by_cls"])
            read_days(*days, "military.march_days_per_tile_by_cls",
                      { { "infantry", static_cast<std::size_t>(unit_class::infantry) },
                        { "cavalry",  static_cast<std::size_t>(unit_class::cavalry) },
                        { "ranged",   static_cast<std::size_t>(unit_class::ranged) },
                        { "siege",    static_cast<std::size_t>(unit_class::siege) } },
                      mp.march_days_per_cls.data());

        // BL-1452 (carried supplies): the daily stock rates. Untrusted authored data:
        // every key must name a rate and every value be an integer number of per-mille
        // in [0, 1000] — a typo, a fraction, a negative or a non-number throws, naming
        // it, rather than being read as some other rate.
        if (sol::optional<sol::table> cs = (*military)["carried_supplies"])
        {
            const std::string ctx = "military.carried_supplies";
            const std::vector<std::pair<const char*, int*>> keys = {
                { "food_per_day",                &mp.supplies.food_per_day },
                { "ammo_per_battle_day",         &mp.supplies.ammo_per_battle_day },
                { "equipment_attrition_per_month", &mp.supplies.equipment_attrition_per_month },
                { "equipment_per_battle_day",    &mp.supplies.equipment_per_battle_day },
                { "restock_permille",            &mp.supplies.restock_permille },
                { "fuel_per_day",                &mp.supplies.fuel_per_day },
                { "fuel_per_march_day",          &mp.supplies.fuel_per_march_day },
                { "fuel_per_battle_day",         &mp.supplies.fuel_per_battle_day },
            };
            // BL-1678: the goods one man's full stock takes - a quantity, not a rate, so
            // its own check: finite and >= 0, else a throw naming it.
            const std::vector<std::pair<const char*, float*>> fills = {
                { "food_fill_rations_per_head",      &mp.supplies.food_fill_rations_per_head },
                { "ammo_fill_ordnance_per_head",     &mp.supplies.ammo_fill_ordnance_per_head },
                { "fuel_fill_refined_fuel_per_head", &mp.supplies.fuel_fill_refined_fuel_per_head },
            };
            for (const auto& kv : *cs)
            {
                if (kv.first.get_type() != sol::type::string)
                    throw std::runtime_error(ctx + " has a non-string key");
                const std::string key = kv.first.as<std::string>();
                if (const auto fi = std::find_if(fills.begin(), fills.end(),
                                                 [&](const auto& k) { return key == k.first; });
                    fi != fills.end())
                {
                    if (kv.second.get_type() != sol::type::number)
                        throw std::runtime_error(ctx + "." + key + " must be a number");
                    const double f = kv.second.as<double>();
                    if (!std::isfinite(f) || f < 0.0 || f > 1000.0)
                        throw std::runtime_error(ctx + "." + key + " = " + std::to_string(f)
                                                 + " is not a finite quantity in [0, 1000]");
                    *fi->second = static_cast<float>(f);
                    continue;
                }
                const auto it = std::find_if(keys.begin(), keys.end(),
                                             [&](const auto& k) { return key == k.first; });
                if (it == keys.end())
                    throw std::runtime_error("Unknown rate '" + key + "' in " + ctx);
                if (kv.second.get_type() != sol::type::number)
                    throw std::runtime_error(ctx + "." + key + " must be a number");
                const double v = kv.second.as<double>();
                if (!std::isfinite(v) || v < 0.0 || v > 1000.0 || v != std::floor(v))
                    throw std::runtime_error(ctx + "." + key + " = " + std::to_string(v)
                                             + " is not an integer per-mille in [0, 1000]");
                *it->second = static_cast<int>(v);
            }
        }

        // BL-1868 (MARKETS.md § The one held stock): the SHQ's default intake. Untrusted
        // authored data: every key must name a field and every value be a finite number
        // in its range - an unknown key or a bad value throws, naming it.
        if (sol::optional<sol::table> sq = (*military)["shq"])
        {
            const std::string ctx = "military.shq";
            const std::vector<std::tuple<const char*, float*, double>> keys = {
                { "default_months",                &mp.shq.default_months, 120.0 },
                { "default_cap_mult",              &mp.shq.default_cap_mult, 100.0 },
                { "auto_months",                   &mp.shq.auto_months, 1200.0 },
                { "auto_buy_months",               &mp.shq.auto_buy_months, 1200.0 },
                { "auto_cap_mult",                 &mp.shq.auto_cap_mult, 100.0 },
                { "auto_cap_mult_rations",         &mp.shq.auto_cap_mult_rations, 100.0 },
                { "kit_reserve_small_arms",        &mp.shq.kit_reserve_small_arms, 1.0e6 },
                { "kit_reserve_armoured_vehicles", &mp.shq.kit_reserve_armoured_vehicles, 1.0e6 },
                { "kit_reserve_artillery_pieces",  &mp.shq.kit_reserve_artillery_pieces, 1.0e6 },
                { "kit_reserve_refined_fuel",      &mp.shq.kit_reserve_refined_fuel, 1.0e6 },
                { "opening_months",                &mp.shq.opening_months, 120.0 },
                { "handoff_months",                &mp.shq.handoff_months, 120.0 },
            };
            for (const auto& kv : *sq)
            {
                if (kv.first.get_type() != sol::type::string)
                    throw std::runtime_error(ctx + " has a non-string key");
                const std::string key = kv.first.as<std::string>();
                const auto it = std::find_if(keys.begin(), keys.end(),
                                             [&](const auto& k) { return key == std::get<0>(k); });
                if (it == keys.end())
                    throw std::runtime_error("Unknown key '" + key + "' in " + ctx);
                if (kv.second.get_type() != sol::type::number)
                    throw std::runtime_error(ctx + "." + key + " must be a number");
                const double v = kv.second.as<double>();
                if (!std::isfinite(v) || v < 0.0 || v > std::get<2>(*it))
                    throw std::runtime_error(ctx + "." + key + " = " + std::to_string(v)
                                             + " is out of range");
                *std::get<1>(*it) = static_cast<float>(v);
            }
        }

        // BL-1455 (terrain and the classes; MILITARY.md § Terrain and the classes): a row
        // per (land class, terrain), checked as the march days are - every key must name
        // a class, a terrain or an effect; every number must be finite and in its domain;
        // every flag a boolean. A bad cell THROWS, naming it, never clamps or drops (the
        // authoring boundary's untrusted-input rule). Absent = every cell neutral.
        const sol::object tc_obj = (*military)["terrain_class"];
        if (tc_obj.valid() && tc_obj.get_type() != sol::type::lua_nil
            && tc_obj.get_type() != sol::type::table)
            throw std::runtime_error("military.terrain_class must be a table of class rows");
        if (sol::optional<sol::table> tc = (*military)["terrain_class"])
        {
            const std::vector<std::pair<const char*, std::size_t>> classes = {
                { "infantry",     static_cast<std::size_t>(land_class::infantry) },
                { "motorised",    static_cast<std::size_t>(land_class::motorised) },
                { "mechanised",   static_cast<std::size_t>(land_class::mechanised) },
                { "light_armour", static_cast<std::size_t>(land_class::light_armour) },
                { "armour",       static_cast<std::size_t>(land_class::armour) },
                { "artillery",    static_cast<std::size_t>(land_class::artillery) },
                { "air_defence",  static_cast<std::size_t>(land_class::air_defence) } };
            const std::vector<std::pair<const char*, std::size_t>> terrains = {
                { "mountain", static_cast<std::size_t>(class_terrain::mountain) },
                { "canyon",   static_cast<std::size_t>(class_terrain::canyon) },
                { "rift",     static_cast<std::size_t>(class_terrain::rift) },
                { "marsh",    static_cast<std::size_t>(class_terrain::marsh) },
                { "desert",   static_cast<std::size_t>(class_terrain::desert) },
                { "forest",   static_cast<std::size_t>(class_terrain::forest) },
                { "urban",    static_cast<std::size_t>(class_terrain::urban) },
                { "snow",     static_cast<std::size_t>(class_terrain::snow) } };
            const auto find_key = [](const std::vector<std::pair<const char*, std::size_t>>& keys,
                                     const std::string& key) {
                return std::find_if(keys.begin(), keys.end(),
                                    [&](const auto& k) { return key == k.first; });
            };
            const std::string base = "military.terrain_class";
            for (const auto& ckv : *tc)
            {
                if (ckv.first.get_type() != sol::type::string)
                    throw std::runtime_error(base + " has a non-string key");
                const std::string ckey = ckv.first.as<std::string>();
                const auto cit = find_key(classes, ckey);
                if (cit == classes.end())
                    throw std::runtime_error("Unknown class '" + ckey + "' in " + base);
                if (ckv.second.get_type() != sol::type::table)
                    throw std::runtime_error(base + "." + ckey + " must be a table of terrain rows");
                const sol::table crow = ckv.second.as<sol::table>();
                for (const auto& tkv : crow)
                {
                    const std::string cctx = base + "." + ckey;
                    if (tkv.first.get_type() != sol::type::string)
                        throw std::runtime_error(cctx + " has a non-string key");
                    const std::string tkey = tkv.first.as<std::string>();
                    const auto tit = find_key(terrains, tkey);
                    if (tit == terrains.end())
                        throw std::runtime_error("Unknown terrain '" + tkey + "' in " + cctx);
                    if (tkv.second.get_type() != sol::type::table)
                        throw std::runtime_error(cctx + "." + tkey + " must be a table of effects");
                    const std::string ctx = cctx + "." + tkey;
                    terrain_class_row row;
                    const sol::table cell = tkv.second.as<sol::table>();
                    for (const auto& ekv : cell)
                    {
                        if (ekv.first.get_type() != sol::type::string)
                            throw std::runtime_error(ctx + " has a non-string key");
                        const std::string ekey = ekv.first.as<std::string>();
                        const auto number = [&](double lo, bool lo_open, double hi) {
                            if (ekv.second.get_type() != sol::type::number)
                                throw std::runtime_error(ctx + "." + ekey + " must be a number");
                            const double v = ekv.second.as<double>();
                            const bool below = lo_open ? !(v > lo) : !(v >= lo);
                            if (!std::isfinite(v) || below || v > hi)
                                throw std::runtime_error(ctx + "." + ekey + " = " + std::to_string(v)
                                                         + " is outside " + (lo_open ? "(" : "[")
                                                         + std::to_string(lo) + ", "
                                                         + std::to_string(hi) + "]");
                            return static_cast<float>(v);
                        };
                        const auto flag = [&]() {
                            if (ekv.second.get_type() != sol::type::boolean)
                                throw std::runtime_error(ctx + "." + ekey + " must be a boolean");
                            return ekv.second.as<bool>();
                        };
                        if (ekey == "move")                       row.move = number(1.0, false, 10.0);
                        else if (ekey == "blocked_unless_roaded") row.blocked_unless_roaded = flag();
                        else if (ekey == "dismount")
                        {
                            // Only infantry carriers dismount (Ben, 2026-10-29): a dismount
                            // on any other class names a vehicle with no men to leave it.
                            row.dismount = flag();
                            if (row.dismount && cit->second != static_cast<std::size_t>(land_class::motorised)
                                && cit->second != static_cast<std::size_t>(land_class::mechanised))
                                throw std::runtime_error(ctx + ".dismount: only motorised and mechanised "
                                                         "infantry dismount");
                        }
                        else if (ekey == "fight")                 row.fight = number(0.0, true, 1.0);
                        else if (ekey == "wear")                  row.wear = number(1.0, false, 10.0);
                        else if (ekey == "stealth")
                        {
                            row.stealth     = number(0.0, true, 10.0);
                            row.has_stealth = true;
                        }
                        else
                            throw std::runtime_error("Unknown effect '" + ekey + "' in " + ctx);
                    }
                    mp.terrain.rows[cit->second][tit->second] = row;
                }
            }
        }
        {
            const sol::object og = (*military)["terrain_open_ground_stealth"];
            if (og.valid() && og.get_type() != sol::type::lua_nil)
            {
                if (og.get_type() != sol::type::number)
                    throw std::runtime_error("military.terrain_open_ground_stealth must be a number");
                const double v = og.as<double>();
                if (!std::isfinite(v) || !(v > 0.0) || v > 10.0)
                    throw std::runtime_error("military.terrain_open_ground_stealth = " + std::to_string(v)
                                             + " is outside (0, 10]");
                mp.terrain.open_ground_stealth = static_cast<float>(v);
            }
        }

        // BL-596 / BL-1352: the PRICE of an active march. The per-anchor CAPACITY
        // rate that stood beside it is retired with the per-anchor pool itself
        // (recipe_registry.hpp); an unread `active_lp_per_anchor_tick` left in
        // economy.lua is ignored, as any unread key is.
        mp.active_lp_credit_per_unit_distance =
            military->get_or("active_lp_credit_per_unit_distance", mp.active_lp_credit_per_unit_distance);

        // BL-1449 (MILITARY.md § Air): economy.military.air. Absent = the C++
        // defaults (which equal the shipped Lua). Every class named must be one of
        // the six, every mission one of the four; an out-of-domain number THROWS,
        // never clamps (the authoring boundary's untrusted-input rule).
        sol::optional<sol::table> air = (*military)["air"];
        if (air)
        {
            air_params ap = mp.air;
            const auto bad = [](const std::string& what) {
                throw std::runtime_error("recipe_registry: economy.military.air." + what);
            };
            const auto read_int = [&](sol::table& t, const char* key, int lo, int hi, int& out,
                                      const std::string& where) {
                out = t.get_or(key, out);
                if (out < lo || out > hi)
                    bad(where + key + " is outside [" + std::to_string(lo) + ", "
                        + std::to_string(hi) + "]");
            };
            sol::table at = *air;
            read_int(at, "bombing_penalty_permille", 0, 1000, ap.bombing_penalty_permille, "");
            read_int(at, "march_slow_permille", 0, 5000, ap.march_slow_permille, "");
            read_int(at, "reveal_share_permille", 0, 1000, ap.reveal_share_permille, "");
            read_int(at, "recon_cap_permille", 0, 5000, ap.recon_cap_permille, "");
            read_int(at, "ad_attack", 0, 1000000, ap.ad_attack, "");
            read_int(at, "repair_permille_per_day", 0, 1000, ap.repair_permille_per_day, "");
            if (sol::optional<sol::table> rg = at["repair_goods_per_permille"])
            {
                ap.repair_goods_per_permille = {};
                read_resource_map(*rg, ap.repair_goods_per_permille,
                                  "military.air.repair_goods_per_permille");
            }
            if (sol::optional<sol::table> ug = at["wing_upkeep_goods"])
            {
                ap.wing_upkeep_goods = {};
                read_resource_map(*ug, ap.wing_upkeep_goods, "military.air.wing_upkeep_goods");
            }
            static const char* const k_class_keys[air_class_count] = {
                "fighter", "multirole", "bomber", "helicopter", "drone", "recon",
            };
            static const char* const k_mission_keys[air_mission_count] = {
                "none", "superiority", "tactical", "strategic", "recon",
            };
            if (sol::optional<sol::table> classes = at["classes"])
            {
                for (const auto& kv : *classes)
                {
                    const std::string key = kv.first.as<std::string>();
                    int ci = -1;
                    for (int i = 0; i < air_class_count; ++i)
                        if (key == k_class_keys[i]) ci = i;
                    if (ci < 0)
                        bad("classes names an unknown class '" + key + "'");
                    sol::table t = kv.second.as<sol::table>();
                    air_class_stats& c = ap.cls[static_cast<std::size_t>(ci)];
                    const std::string where = "classes." + key + ".";
                    read_int(t, "hp", 1, 100000, c.hp, where);
                    read_int(t, "air", 0, 1000000, c.air, where);
                    read_int(t, "superiority_permille", 0, 1000, c.superiority_permille, where);
                    read_int(t, "soft", 0, 1000000, c.soft, where);
                    read_int(t, "hard", 0, 1000000, c.hard, where);
                    read_int(t, "strategic", 0, 1000, c.strategic, where);
                    read_int(t, "recon", 0, 5000, c.recon, where);
                    read_int(t, "range", 0, 100000, c.range, where);
                    read_int(t, "ad_vulnerability_permille", 0, 10000, c.ad_vulnerability_permille, where);
                    read_int(t, "muster_days", 1, 3650, c.muster_days, where);
                    read_int(t, "crew", 0, 100000, c.crew, where); // BL-1463: the air recruits a hire spends
                    c.has_morale = t.get_or("has_morale", c.has_morale);
                    c.hire_cost  = t.get_or("hire_cost", c.hire_cost);
                    if (!std::isfinite(c.hire_cost) || c.hire_cost < 0.0f)
                        bad(where + "hire_cost is not a finite non-negative number");
                    if (sol::optional<sol::table> hg = t["hire_goods"])
                    {
                        c.hire_goods = {};
                        read_resource_map(*hg, c.hire_goods, "military.air." + where + "hire_goods");
                    }
                    if (sol::optional<sol::table> ms = t["missions"])
                    {
                        c.missions = 0;
                        for (const auto& mkv : *ms)
                        {
                            const std::string mk = mkv.second.as<std::string>();
                            int mi = -1;
                            for (int i = 1; i < air_mission_count; ++i)
                                if (mk == k_mission_keys[i]) mi = i;
                            if (mi < 0)
                                bad(where + "missions names an unknown mission '" + mk + "'");
                            c.missions = static_cast<uint8_t>(c.missions
                                | air_mission_bit(static_cast<air_mission>(mi)));
                        }
                    }
                }
            }
            mp.air = ap;
        }

        // BL-1430 (MILITARY.md § Sea): economy.military.sea. Absent = the C++ defaults
        // (which equal the shipped Lua). Every class named must be one of the four, every
        // mission and target one the theatre has; an out-of-domain number THROWS, never
        // clamps (the authoring boundary's untrusted-input rule).
        sol::optional<sol::table> sea = (*military)["sea"];
        if (sea)
        {
            sea_params ap = mp.sea;
            const auto bad = [](const std::string& what) {
                throw std::runtime_error("recipe_registry: economy.military.sea." + what);
            };
            const auto read_int = [&](sol::table& t, const char* key, int lo, int hi, int& out,
                                      const std::string& where) {
                out = t.get_or(key, out);
                if (out < lo || out > hi)
                    bad(where + key + " is outside [" + std::to_string(lo) + ", "
                        + std::to_string(hi) + "]");
            };
            sol::table at = *sea;
            read_int(at, "patrol_detection_permille", 0, 10000, ap.patrol_detection_permille, "");
            read_int(at, "raid_take_permille_per_day", 0, 1000, ap.raid_take_permille_per_day, "");
            read_int(at, "sea_hold_share_permille", 1, 1000, ap.sea_hold_share_permille, "");
            read_int(at, "landing_days", 1, 3650, ap.landing_days, "");
            read_int(at, "landing_penalty_days", 0, 3650, ap.landing_penalty_days, "");
            read_int(at, "landing_penalty_permille", 0, 1000, ap.landing_penalty_permille, "");
            read_int(at, "morale_per_hp_permille", 0, 10000, ap.morale_per_hp_permille, "");
            read_int(at, "dock_morale_per_day", 0, 1000, ap.dock_morale_per_day, "");
            read_int(at, "resume_hp_permille", 0, 1000, ap.resume_hp_permille, "");
            read_int(at, "resume_morale_permille", 0, 1000, ap.resume_morale_permille, "");
            read_int(at, "refit_ppm_per_quarter", 0, k_ship_hp_full, ap.refit_ppm_per_quarter, "");
            read_int(at, "bomb_hp_per_hit_permille", 0, 1000000, ap.bomb_hp_per_hit_permille, "");
            if (sol::optional<sol::table> rg = at["refit_goods"])
            {
                ap.refit_goods = {};
                read_resource_map(*rg, ap.refit_goods, "military.sea.refit_goods");
            }
            if (sol::optional<sol::table> ug = at["ship_upkeep_goods"])
            {
                ap.ship_upkeep_goods = {};
                read_resource_map(*ug, ap.ship_upkeep_goods, "military.sea.ship_upkeep_goods");
            }
            static const char* const k_class_keys[ship_class_count] = {
                "submarine", "destroyer", "capital", "transport",
            };
            static const char* const k_mission_keys[sea_mission_count] = {
                "none", "patrol", "escort", "raid", "blockade",
            };
            if (sol::optional<sol::table> classes = at["classes"])
            {
                for (const auto& kv : *classes)
                {
                    const std::string key = kv.first.as<std::string>();
                    int ci = -1;
                    for (int i = 0; i < ship_class_count; ++i)
                        if (key == k_class_keys[i]) ci = i;
                    if (ci < 0)
                        bad("classes names an unknown class '" + key + "'");
                    sol::table t = kv.second.as<sol::table>();
                    ship_class_stats& c = ap.cls[static_cast<std::size_t>(ci)];
                    const std::string where = "classes." + key + ".";
                    read_int(t, "hp", 1, 100000, c.hp, where);
                    read_int(t, "attack", 0, 1000000, c.attack, where);
                    read_int(t, "detection", 0, 100000, c.detection, where);
                    read_int(t, "stealth", 0, 100000, c.stealth, where);
                    read_int(t, "range", 0, 100000, c.range, where);
                    read_int(t, "days_per_tile_permille", 1, 100000, c.days_per_tile_permille, where);
                    read_int(t, "break_hp_permille", 0, 1000, c.break_hp_permille, where);
                    read_int(t, "break_morale_permille", 0, 1000, c.break_morale_permille, where);
                    read_int(t, "muster_days", 1, 3650, c.muster_days, where);
                    read_int(t, "crew", 0, 100000, c.crew, where);
                    read_int(t, "capacity", 0, 1000, c.capacity, where); // BL-1531
                    c.hire_cost = t.get_or("hire_cost", c.hire_cost);
                    if (!std::isfinite(c.hire_cost) || c.hire_cost < 0.0f)
                        bad(where + "hire_cost is not a finite non-negative number");
                    if (sol::optional<sol::table> hg = t["hire_goods"])
                    {
                        c.hire_goods = {};
                        read_resource_map(*hg, c.hire_goods, "military.sea." + where + "hire_goods");
                    }
                    if (sol::optional<sol::table> ms = t["missions"])
                    {
                        c.missions = 0;
                        for (const auto& mkv : *ms)
                        {
                            const std::string mk = mkv.second.as<std::string>();
                            int mi = -1;
                            for (int i = 1; i < sea_mission_count; ++i)
                                if (mk == k_mission_keys[i]) mi = i;
                            if (mi < 0)
                                bad(where + "missions names an unknown mission '" + mk + "'");
                            c.missions = static_cast<uint8_t>(c.missions
                                | sea_mission_bit(static_cast<sea_mission>(mi)));
                        }
                    }
                    if (sol::optional<sol::table> ts = t["targets"])
                    {
                        c.targets = 0;
                        for (const auto& tkv : *ts)
                        {
                            const std::string tk = tkv.second.as<std::string>();
                            int ti = -1;
                            for (int i = 0; i < ship_class_count; ++i)
                                if (tk == k_class_keys[i]) ti = i;
                            if (ti < 0)
                                bad(where + "targets names an unknown class '" + tk + "'");
                            c.targets = static_cast<uint8_t>(c.targets
                                | ship_class_bit(static_cast<ship_class>(ti)));
                        }
                    }
                }
            }
            mp.sea = ap;
        }

        // BL-1463 (MILITARY.md § Recruits): economy.military.recruits. Absent = the C++
        // defaults (which equal the shipped Lua). Every key must be one of the seven;
        // a count must be an integer in [0, k_recruit_rate_max = 1000], the LP cost finite in [0, 1000].
        // A bad value THROWS, never clamps (the authoring boundary's untrusted-input rule).
        {
            const sol::object ro = (*military)["recruits"];
            if (ro.valid() && ro.get_type() != sol::type::lua_nil)
            {
                if (ro.get_type() != sol::type::table)
                    throw std::runtime_error("military.recruits must be a table");
                const std::string ctx = "military.recruits";
                recruit_params rp = mp.recruits;
                for (const auto& kv : ro.as<sol::table>())
                {
                    if (kv.first.get_type() != sol::type::string)
                        throw std::runtime_error(ctx + " has a non-string key");
                    const std::string key = kv.first.as<std::string>();
                    if (kv.second.get_type() != sol::type::number)
                        throw std::runtime_error(ctx + "." + key + " must be a number");
                    const double v = kv.second.as<double>();
                    if (key == "land_per_base" || key == "air_per_base" || key == "sea_per_port")
                    {
                        if (!std::isfinite(v) || v < 0.0 || v > static_cast<double>(k_recruit_rate_max) || v != std::floor(v))
                            throw std::runtime_error(ctx + "." + key + " = " + std::to_string(v)
                                                     + " is not an integer in [0, " + std::to_string(k_recruit_rate_max) + "]");
                        (key == "land_per_base" ? rp.land_per_base
                         : key == "air_per_base" ? rp.air_per_base : rp.sea_per_port) = static_cast<int>(v);
                    }
                    else if (key == "land_share_permille" || key == "air_share_permille" || key == "sea_share_permille")
                    {
                        if (!std::isfinite(v) || v < 0.0 || v > static_cast<double>(k_recruit_share_max_permille) || v != std::floor(v))
                            throw std::runtime_error(ctx + "." + key + " = " + std::to_string(v)
                                                     + " is not an integer in [0, " + std::to_string(k_recruit_share_max_permille) + "]");
                        (key == "land_share_permille" ? rp.land_share_permille
                         : key == "air_share_permille" ? rp.air_share_permille : rp.sea_share_permille) = static_cast<int>(v);
                    }
                    else if (key.rfind("conscript_", 0) == 0)
                    {
                        int* const at = key == "conscript_share_permille"     ? &rp.conscript_share_permille
                                      : key == "conscript_quality_permille"   ? &rp.conscript_quality_permille
                                      : key == "conscript_tech_permille"      ? &rp.conscript_tech_permille
                                      : key == "conscript_readiness_permille" ? &rp.conscript_readiness_permille
                                      : key == "conscript_units_max"          ? &rp.conscript_units_max
                                      : key == "conscript_stock_months"       ? &rp.conscript_stock_months
                                      : key == "conscript_muster_days"        ? &rp.conscript_muster_days
                                                                              : nullptr;
                        if (at == nullptr)
                            throw std::runtime_error("Unknown key '" + key + "' in " + ctx);
                        const int top = at == &rp.conscript_units_max      ? k_conscript_units_limit
                                      : at == &rp.conscript_stock_months   ? k_conscript_months_limit
                                                                           : k_recruit_share_max_permille;
                        if (!std::isfinite(v) || v < 0.0 || v > static_cast<double>(top) || v != std::floor(v))
                            throw std::runtime_error(ctx + "." + key + " = " + std::to_string(v)
                                                     + " is not an integer in [0, " + std::to_string(top) + "]");
                        *at = static_cast<int>(v);
                    }
                    else if (key == "lp_per_recruit")
                    {
                        if (!std::isfinite(v) || v < 0.0 || v > 1000.0)
                            throw std::runtime_error(ctx + ".lp_per_recruit = " + std::to_string(v)
                                                     + " is outside [0, 1000]");
                        rp.lp_per_recruit = static_cast<float>(v);
                    }
                    else
                        throw std::runtime_error("Unknown key '" + key + "' in " + ctx);
                }
                mp.recruits = rp;
            }
        }

        // BL-1453 (MILITARY.md § Recon): economy.military.recon. Absent = the C++
        // defaults (which equal the shipped Lua). An out-of-domain number THROWS,
        // never clamps.
        if (sol::optional<sol::table> recon = (*military)["recon"])
        {
            land_recon_params rp = mp.recon;
            sol::table rt = *recon;
            const auto read_int = [&](const char* key, int lo, int hi, int& out) {
                out = rt.get_or(key, out);
                if (out < lo || out > hi)
                    throw std::runtime_error(std::string("recipe_registry: economy.military.recon.")
                                             + key + " is outside [" + std::to_string(lo) + ", "
                                             + std::to_string(hi) + "]");
            };
            read_int("recon_wing_points", 0, 100000, rp.recon_wing_points);
            read_int("wing_points", 0, 100000, rp.wing_points);
            read_int("superiority_points", 0, 100000, rp.superiority_points);
            mp.recon = rp;
        }

        m_military = mp;
    }

    // BL-641 building upkeep in goods (economy.building_upkeep).
    //
    // ABSENT TABLE = every rate zero = the pre-BL-641 arithmetic, unchanged —
    // the same tolerance economy.military.unit_upkeep's own absent-table case
    // has, and the property R4 rests on: the shape lands inert and turning the
    // sink on is a data change.
    //
    // Two levels of key, both of them named rather than positional: a building
    // type, then an era band. An unknown building-type key or an unknown band
    // key THROWS rather than being skipped — a typo'd `procesing_facility`
    // would otherwise author a basket nothing ever draws, which is precisely
    // the silent-nothing this seam must not do (read_resource_map's own
    // unknown-resource contract, one level up).
    sol::optional<sol::table> bupk = (*econ)["building_upkeep"];
    if (bupk)
    {
        struct named_type { const char* key; building_type type; };
        const named_type upkeep_types[] = {
            { "extraction_site",      building_type::extraction_site },
            { "processing_facility",  building_type::processing_facility },
            { "port",                 building_type::port },
            { "launchpad",            building_type::launchpad },
            { "inland_logistics_hub", building_type::inland_logistics_hub },
            { "military_base",        building_type::military_base },
            { "research_institute",   building_type::research_institute },
            { "schooling",            building_type::schooling },
            { "university",           building_type::university },
            { "planetary_marketplace", building_type::planetary_marketplace }, // BL-1266
            { "railway_station",      building_type::railway_station },      // BL-1255
            { "airbase",              building_type::airbase },              // BL-1449
            { "bunker",               building_type::bunker },               // BL-1426
            { "astronaut_training_centre", building_type::astronaut_training_centre }, // BL-1585
            { "orbital_defence_battery", building_type::orbital_defence_battery }, // BL-1599
            { "missile_silo", building_type::missile_silo }, // BL-1643
            { "centre_works", building_type::centre_works }, // BL-1776
        };
        struct named_band { const char* key; era_band band; };
        const named_band bands[] = {
            { "any",        era_band::any },
            { "ancient",    era_band::ancient },
            { "industrial", era_band::industrial },
        };

        building_upkeep_params bp;
        bp.supply_decay_permille =
            bupk->get_or("supply_decay_permille",    bp.supply_decay_permille);
        bp.supply_recovery_permille =
            bupk->get_or("supply_recovery_permille", bp.supply_recovery_permille);
        bp.supply_floor_permille =
            bupk->get_or("supply_floor_permille", bp.supply_floor_permille);
        if (bp.supply_floor_permille < 0 || bp.supply_floor_permille > 1000)
            throw std::runtime_error("recipe_registry: building_upkeep.supply_floor_permille "
                                     "must be in [0, 1000] (BL-746)");
        // Both are per-mille of a 0..1000 factor, so the honest domain is
        // [0, 1000]. Rejected by name rather than clamped, the untrusted-input
        // rule applied at the authoring boundary (economy.acquisition's
        // precedent below): a negative decay would HEAL an unsupplied building
        // and a decay above 1000 is not a rate at all.
        if (bp.supply_decay_permille < 0 || bp.supply_decay_permille > 1000)
            throw std::runtime_error("recipe_registry: building_upkeep.supply_decay_permille "
                                     "is outside [0, 1000]");
        if (bp.supply_recovery_permille < 0 || bp.supply_recovery_permille > 1000)
            throw std::runtime_error("recipe_registry: building_upkeep.supply_recovery_permille "
                                     "is outside [0, 1000]");

        sol::optional<sol::table> goods = (*bupk)["goods"];
        if (goods)
        {
            for (const auto& kv : *goods)
            {
                const std::string tkey = kv.first.as<std::string>();
                const named_type* nt = nullptr;
                for (const named_type& cand : upkeep_types)
                    if (tkey == cand.key) { nt = &cand; break; }
                if (nt == nullptr)
                    throw std::runtime_error("recipe_registry: building_upkeep.goods names an "
                                             "unknown building type '" + tkey + "'");

                sol::table per_band = kv.second.as<sol::table>();
                for (const auto& bkv : per_band)
                {
                    const std::string bkey = bkv.first.as<std::string>();
                    const named_band* nb = nullptr;
                    for (const named_band& cand : bands)
                        if (bkey == cand.key) { nb = &cand; break; }
                    if (nb == nullptr)
                        throw std::runtime_error("recipe_registry: building_upkeep.goods." + tkey
                                                 + " names an unknown era band '" + bkey
                                                 + "' (expected any, ancient or industrial)");
                    read_resource_map(bkv.second.as<sol::table>(),
                                      bp.goods[static_cast<std::size_t>(nt->type)]
                                              [static_cast<std::size_t>(nb->band)],
                                      "building_upkeep.goods." + tkey + "." + bkey);
                }
            }
        }
        m_building_upkeep = bp;
    }

    // BL-1266 trade (economy.trade; TRADE.md). ABSENT TABLE = no building makes
    // trade points and no good has capacity, so no trade ever ships. A negative
    // or non-finite rate is refused by name (the authoring boundary's rule).
    sol::optional<sol::table> trade = (*econ)["trade"];
    if (trade)
    {
        trade_params tp;
        sol::optional<sol::table> pts = (*trade)["points"];
        if (pts)
        {
            tp.marketplace_points = pts->get_or("planetary_marketplace", tp.marketplace_points);
            tp.port_points        = pts->get_or("port",                  tp.port_points);
        }
        tp.lp_value_per_point = trade->get_or("lp_value_per_point", tp.lp_value_per_point);
        if (!(std::isfinite(tp.lp_value_per_point) && tp.lp_value_per_point >= 0.0f))
            throw std::runtime_error("recipe_registry: trade.lp_value_per_point must be finite and >= 0");
        if (!(std::isfinite(tp.marketplace_points) && tp.marketplace_points >= 0.0f)
            || !(std::isfinite(tp.port_points) && tp.port_points >= 0.0f))
            throw std::runtime_error("recipe_registry: trade.points must be finite and >= 0");
        sol::optional<sol::table> cap = (*trade)["capacity"];
        if (cap)
            read_resource_map(*cap, tp.capacity, "trade.capacity");
        for (std::size_t r = 0; r < resource_count; ++r)
            if (!(std::isfinite(tp.capacity[r]) && tp.capacity[r] >= 0.0f))
                throw std::runtime_error("recipe_registry: trade.capacity must be finite and >= 0");
        m_trade = tp;
    }

    // BL-350 procurement/contract tunables (economy.procurement).
    sol::optional<sol::table> procurement = (*econ)["procurement"];
    if (procurement)
    {
        procurement_params pp;
        pp.deposit_fraction        = procurement->get_or("deposit_fraction",        pp.deposit_fraction);
        pp.base_lead_ticks         = procurement->get_or("base_lead_ticks",         pp.base_lead_ticks);
        pp.reputation_floor        = procurement->get_or("reputation_floor",        pp.reputation_floor);
        pp.reputation_on_complete  = procurement->get_or("reputation_on_complete",  pp.reputation_on_complete);
        pp.reputation_on_cancel    = procurement->get_or("reputation_on_cancel",    pp.reputation_on_cancel);
        // BL-392 commitment terms.
        pp.volume_discount_max            = procurement->get_or("volume_discount_max",            pp.volume_discount_max);
        pp.volume_discount_half_quantity  = procurement->get_or("volume_discount_half_quantity",  pp.volume_discount_half_quantity);
        pp.offbody_freight_fraction       = procurement->get_or("offbody_freight_fraction",       pp.offbody_freight_fraction);
        m_procurement = pp;
    }

    // BL-628 whole-firm acquisition (economy.acquisition).
    //
    // One key, read through `read_checked` and REJECTED by name on violation
    // rather than clamped — the seam's untrusted-input rule applied at the
    // authoring boundary, as economy.nation_ai already does. The domain is the
    // honest one: a multiple is a count of quarters' earnings, so it is
    // non-negative and finite; the upper bound is left open because a high
    // multiple is a tuning choice, not a malformed value. A NEGATIVE multiple
    // would invert the profit term (a profitable firm made cheap by its own
    // earnings) and is refused rather than accepted as an exotic setting.
    sol::optional<sol::table> acquisition_tbl = (*econ)["acquisition"];
    if (acquisition_tbl)
    {
        acquisition_params ap = m_acquisition;
        read_checked(*acquisition_tbl, "multiple", ap.multiple,
                     0.0, std::numeric_limits<double>::infinity(), "economy.acquisition");
        m_acquisition = ap;
    }

    // BL-545/BL-546 relational substrate (economy.sentiment).
    //
    // The two `contract_*` Trust weights are SEEDED FROM PROCUREMENT FIRST, so
    // a build that authors `procurement` and nothing else keeps exactly the
    // reputation behaviour it had before the migration. `economy.sentiment`,
    // where it exists, then overrides — a factor row it does not name keeps the
    // seeded (or zero) value, so authoring one weight cannot silently zero the
    // rest.
    //
    // The factor table is read AS A LOOP OVER THE ROSTER, never ten branches:
    // `sentiment_factor_names` is indexed by the kind, so naming a new factor
    // costs an enumerator and a string and nothing here changes.
    seed_procurement_sentiment(m_sentiment, m_procurement);
    sol::optional<sol::table> sentiment_tbl = (*econ)["sentiment"];
    if (sentiment_tbl)
    {
        sentiment_params sp = m_sentiment;
        // The two rates are validated as the value that lands (finite, in
        // [0, 1]) and REJECTED at load otherwise — see read_unit_rate. NR-568
        // authored them at 1 - 2^(-1/9) (a nine-quarter half-life).
        sp.access_decay_per_tick = read_unit_rate(*sentiment_tbl, "access_decay_per_tick",
                                                  sp.access_decay_per_tick, "economy.sentiment");
        sp.trust_decay_per_tick  = read_unit_rate(*sentiment_tbl, "trust_decay_per_tick",
                                                  sp.trust_decay_per_tick,  "economy.sentiment");
        // BL-1432: Alarm's rate, validated the same way (finite, in [0, 1]).
        sp.alarm_decay_per_tick  = read_unit_rate(*sentiment_tbl, "alarm_decay_per_tick",
                                                  sp.alarm_decay_per_tick,  "economy.sentiment");
        sp.neutral_epsilon       = sentiment_tbl->get_or("neutral_epsilon",       sp.neutral_epsilon);
        sp.limit                 = sentiment_tbl->get_or("limit",                 sp.limit);
        sp.band_edge_near        = sentiment_tbl->get_or("band_edge_near",        sp.band_edge_near);
        sp.band_edge_far         = sentiment_tbl->get_or("band_edge_far",         sp.band_edge_far);
        // BL-1432: the large-facility threshold, a credit figure - rejected at
        // load unless finite and non-negative, never clamped.
        {
            const double v = sentiment_tbl->get_or("alarm_large_facility_cost",
                                                   static_cast<double>(sp.alarm_large_facility_cost));
            if (!std::isfinite(v) || v < 0.0 || v > 1.0e30)
                throw std::runtime_error("economy.sentiment.alarm_large_facility_cost = "
                                         + std::to_string(v) + " is not a finite cost >= 0");
            sp.alarm_large_facility_cost = static_cast<float>(v);
        }

        sol::optional<sol::table> factors = (*sentiment_tbl)["factors"];
        if (factors)
        {
            for (std::size_t i = 0; i < sentiment_factor_count; ++i)
            {
                sol::optional<sol::table> row = (*factors)[sentiment_factor_names[i]];
                if (!row)
                    continue;
                sp.factors[i].access = row->get_or("access", sp.factors[i].access);
                sp.factors[i].trust  = row->get_or("trust",  sp.factors[i].trust);
                sp.factors[i].alarm  = row->get_or("alarm",  sp.factors[i].alarm); // BL-1432
                // BL-1432: a factor emitted EVERY TICK (Alarm's capability factors)
                // is authored as the Alarm it SETTLES AT per unit of magnitude, and
                // its per-tick weight derived here as level x alarm_decay_per_tick:
                // decay-then-fold has v = v(1 - r) + r L as its fixed point v = L, so
                // retuning the decay keeps the authored level true. Rejected unless
                // finite; authoring both keys on one row is refused as ambiguous.
                const sol::object settles = (*row)["alarm_settles_at"];
                if (settles.valid() && settles.get_type() != sol::type::lua_nil)
                {
                    const std::string at = std::string("economy.sentiment.factors.")
                                         + sentiment_factor_names[i] + ".alarm_settles_at";
                    if (settles.get_type() != sol::type::number)
                        throw std::runtime_error(at + " is not a number");
                    const double level = settles.as<double>();
                    if (!std::isfinite(level) || std::fabs(level) > 1.0e6)
                        throw std::runtime_error(at + " = " + std::to_string(level)
                                                 + " is not a finite Alarm level");
                    const sol::object direct = (*row)["alarm"];
                    if (direct.valid() && direct.get_type() != sol::type::lua_nil)
                        throw std::runtime_error(at + " and .alarm are both authored");
                    sp.factors[i].alarm = static_cast<float>(level * sp.alarm_decay_per_tick);
                }
            }
        }

        m_sentiment = sp;
    }

    // BL-542 nation-scorer tunables (economy.nation_ai), Sprint N3 T1.
    //
    // Field by field over the struct's own defaults, so authoring one number
    // does not zero the rest. Every key is range-checked through `read_checked`
    // and rejected by name on violation -- never clamped. The domain is the
    // honest one: `cadence_k` is a modulus (>= 1); every float is a scale,
    // weight, floor or bias the scorer only ever multiplies or divides by, and
    // none has a negative meaning (the divisors already substitute 1.0 for a
    // non-positive value in nation_ai.cpp, so the reject here is the loud
    // version of a guard the scorer carries quietly). Upper bound is left open
    // except for the four [0, 1] fractions.
    sol::optional<sol::table> nation_ai_tbl = (*econ)["nation_ai"];
    if (nation_ai_tbl)
    {
        const std::string ctx = "economy.nation_ai";
        const double      inf = std::numeric_limits<double>::infinity();
        nation_ai_params  np  = m_nation_ai;
        const sol::table& t   = *nation_ai_tbl;

        read_checked(t, "cadence_k", np.cadence_k, 1, 1048576, ctx);

        read_checked(t, "lack_scale",  np.lack_scale,  0.0, inf, ctx);
        read_checked(t, "price_floor", np.price_floor, 0.0, inf, ctx);
        read_checked(t, "niche_scale", np.niche_scale, 0.0, inf, ctx);
        read_checked(t, "gap_scale",   np.gap_scale,   0.0, inf, ctx);

        read_checked(t, "force_scale",         np.force_scale,         0.0, inf, ctx);
        read_checked(t, "hostility_amplifier", np.hostility_amplifier, 0.0, inf, ctx);
        read_checked(t, "deterrence_scale",    np.deterrence_scale,    0.0, inf, ctx);
        read_checked(t, "threat_scale",        np.threat_scale,        0.0, inf, ctx);

        read_checked(t, "niche_grudge_bias",        np.niche_grudge_bias,        0.0, 1.0, ctx);
        read_checked(t, "conflict_grudge_bias",     np.conflict_grudge_bias,     0.0, 1.0, ctx);
        read_checked(t, "grudge_border_saturation", np.grudge_border_saturation, 0.0, inf, ctx);
        read_checked(t, "grudge_border_weight",     np.grudge_border_weight,     0.0, inf, ctx);
        read_checked(t, "grudge_posture_weight",    np.grudge_posture_weight,    0.0, inf, ctx);

        read_checked(t, "base_weight",       np.base_weight,       0.0, inf, ctx);
        read_checked(t, "niche_charters",    np.niche_charters,    0.0, inf, ctx);
        read_checked(t, "niche_works",       np.niche_works,       0.0, inf, ctx);
        read_checked(t, "niche_logistics",   np.niche_logistics,   0.0, inf, ctx);
        read_checked(t, "gap_exploration",   np.gap_exploration,   0.0, inf, ctx);
        read_checked(t, "gap_academic",      np.gap_academic,      0.0, inf, ctx);
        read_checked(t, "calm_schooling",    np.calm_schooling,    0.0, inf, ctx);
        read_checked(t, "calm_academic",     np.calm_academic,     0.0, inf, ctx);
        read_checked(t, "calm_works",        np.calm_works,        0.0, inf, ctx);
        read_checked(t, "calm_space",        np.calm_space,        0.0, inf, ctx);
        read_checked(t, "threat_contracted", np.threat_contracted, 0.0, inf, ctx);
        read_checked(t, "threat_reserve",    np.threat_reserve,    0.0, inf, ctx);
        read_checked(t, "threat_milres",     np.threat_milres,     0.0, inf, ctx);

        read_checked(t, "base_reserve",       np.base_reserve,       0.0, 1.0, ctx);
        read_checked(t, "calm_reserve_bonus", np.calm_reserve_bonus, 0.0, 1.0, ctx);

        // BL-1608 the far-space pick's dials (nation_ai.hpp § The far-space pick).
        read_checked(t, "far_space_bases_max",            np.far_space_bases_max,            0, 1024, ctx);
        read_checked(t, "far_space_pad_switch_margin",    np.far_space_pad_switch_margin,    0.0, 1.0, ctx); // BL-1927
        read_checked(t, "far_space_base_low_months",      np.far_space_base_low_months,      0, 120, ctx); // BL-1929
        read_checked(t, "far_space_base_fill_months",     np.far_space_base_fill_months,     0, 120, ctx); // BL-1929
        read_checked(t, "far_space_warships_per_hostile", np.far_space_warships_per_hostile, 0, 1024, ctx);
        read_checked(t, "far_space_warships_max",         np.far_space_warships_max,         0, 1024, ctx);
        read_checked(t, "far_space_keep_base_home",       np.far_space_keep_base_home,       0, 1, ctx);

        m_nation_ai = np;
    }

    // BL-644 space-programme purchase lumps (economy.space_programme). The same
    // strict read as nation_ai above, and for the same reason: the lump sizes
    // feed a deterministic per-tick derivation, so a NaN here would be a spend
    // nobody can replay. Absent table (or key) keeps the zero defaults — an
    // unauthored world derives no state purchase.
    sol::optional<sol::table> space_tbl = (*econ)["space_programme"];
    if (space_tbl)
    {
        const std::string      ctx = "economy.space_programme";
        const double           inf = std::numeric_limits<double>::infinity();
        space_programme_params sp  = m_space_programme;
        const sol::table&      t   = *space_tbl;

        read_checked(t, "components_lump", sp.components_lump, 0.0, inf, ctx);
        read_checked(t, "propellant_lump", sp.propellant_lump, 0.0, inf, ctx);

        m_space_programme = sp;
    }

    // BL-1335 the tax tiers and Discontent dials (economy.tax; NATIONS.md
    // § Taxes and Discontent). The strict read: every value finite and in its
    // range, rejected by key otherwise; an absent table (or key) keeps the
    // tax_params default. Flat keys (rate_1..rate_5, pressure_1..pressure_5) so
    // each is one checked number.
    sol::optional<sol::table> tax_tbl = (*econ)["tax"];
    if (tax_tbl)
    {
        const std::string ctx = "economy.tax";
        tax_params        tp  = m_tax;
        const sol::table& t   = *tax_tbl;
        static const char* const k_rate[k_tax_tier_count] = {"rate_1", "rate_2", "rate_3", "rate_4", "rate_5"};
        static const char* const k_press[k_tax_tier_count] = {"pressure_1", "pressure_2", "pressure_3",
                                                              "pressure_4", "pressure_5"};
        for (int i = 0; i < k_tax_tier_count; ++i)
        {
            read_checked(t, k_rate[i],  tp.rate[static_cast<std::size_t>(i)],     0.0, 1.0, ctx);
            read_checked(t, k_press[i], tp.pressure[static_cast<std::size_t>(i)], -1.0, 1.0, ctx);
        }
        read_checked(t, "bite_threshold", tp.bite_threshold, 0.0, 1.0, ctx);
        read_checked(t, "max_penalty",    tp.max_penalty,    0.0, 1.0, ctx);
        read_checked(t, "ai_headroom",    tp.ai_headroom,    0.0, 1.0, ctx);

        m_tax = tp;
    }

    // BL-743 firm-exit trigger (economy.firm_exit). Strict read: the trigger
    // erases actors, so a NaN threshold would be a wind-up nobody can replay.
    // Absent table keeps the inert defaults — an unauthored world never exits
    // a firm.
    sol::optional<sol::table> exit_tbl = (*econ)["firm_exit"];
    if (exit_tbl)
    {
        const std::string ctx = "economy.firm_exit";
        firm_exit_params  fe  = m_firm_exit;
        const sol::table& t   = *exit_tbl;

        read_checked(t, "balance_floor", fe.balance_floor,
                     -std::numeric_limits<double>::infinity(), 0.0, ctx);
        read_checked(t, "consecutive_quarters", fe.consecutive_quarters,
                     0, 40, ctx); // 40 = the return-retention cap

        m_firm_exit = fe;
    }

    // BL-643 network-upkeep material rates (economy.network_upkeep). The same
    // strict read as space_programme above, and for the same reason: these
    // rates feed a deterministic per-tick derivation, so a NaN here would be a
    // draw nobody can replay. Absent table (or key) keeps the zero defaults —
    // an unauthored world derives no upkeep draw.
    sol::optional<sol::table> net_tbl = (*econ)["network_upkeep"];
    if (net_tbl)
    {
        const std::string     ctx = "economy.network_upkeep";
        const double          inf = std::numeric_limits<double>::infinity();
        network_upkeep_params np  = m_network_upkeep;
        const sol::table&     t   = *net_tbl;

        read_checked(t, "stone_track",    np.stone_per_level[0],  0.0, inf, ctx);
        read_checked(t, "stone_road",     np.stone_per_level[1],  0.0, inf, ctx);
        read_checked(t, "stone_highway",  np.stone_per_level[2],  0.0, inf, ctx);
        read_checked(t, "timber_track",   np.timber_per_level[0], 0.0, inf, ctx);
        read_checked(t, "timber_road",    np.timber_per_level[1], 0.0, inf, ctx);
        read_checked(t, "timber_highway", np.timber_per_level[2], 0.0, inf, ctx);
        read_checked(t, "stone_hub",      np.stone_per_hub,       0.0, inf, ctx);
        read_checked(t, "timber_hub",     np.timber_per_hub,      0.0, inf, ctx);

        m_network_upkeep = np;
    }

    // BL-1273 the research dials (economy.research; RESEARCH.md § What is
    // open). The network_upkeep discipline: a non-finite or negative value is
    // rejected by key; an absent key (or table) keeps the research_params
    // default. The RP unit must be positive — a zero unit makes every node free.
    sol::optional<sol::table> res_tbl = (*econ)["research"];
    if (res_tbl)
    {
        const std::string ctx = "economy.research";
        // BL-1324 review: every rate has a FINITE ceiling, so no finite double
        // narrows to a float infinity; out of range is rejected by key.
        constexpr double  k_dial_max = 1.0e6;
        research_params   rp  = m_research;
        const sol::table& t   = *res_tbl;

        read_checked(t, "base_rp_per_nation",          rp.base_rp_per_nation,          0.0, k_dial_max, ctx);
        read_checked(t, "rp_per_research_credit",      rp.rp_per_research_credit,      0.0, k_dial_max, ctx);
        read_checked(t, "rp_per_research_credit_sqrt", rp.rp_per_research_credit_sqrt, 0.0, k_dial_max, ctx);
        read_checked(t, "rp_per_university",           rp.rp_per_university,           0.0, k_dial_max, ctx);
        read_checked(t, "rp_per_institute",            rp.rp_per_institute,            0.0, k_dial_max, ctx);
        read_checked(t, "rp_per_cost_unit",            rp.rp_per_cost_unit,            1e-3, k_dial_max, ctx);
        // BL-1324: the price index's yearly growth (capped at 10 in the index
        // arithmetic; bounded here so a typo cannot run it away) and the economy term.
        read_checked(t, "price_growth_per_year",       rp.price_growth_per_year,       0.0,   1.0, ctx);
        read_checked(t, "rp_per_economy_unit",         rp.rp_per_economy_unit,         0.0, k_dial_max, ctx);
        // BL-1612: the gate into space's propellant threshold (ERAS.md condition 3).
        read_checked(t, "space_gate_min_propellant",   rp.space_gate_min_propellant,   0.0, k_dial_max, ctx);
        // BL-1606: the space firsts' one-time research grant (ERAS.md § Firsts).
        read_checked(t, "space_first_grant_rp",        rp.space_first_grant_rp,        0.0, k_dial_max, ctx);

        m_research = rp;
    }

    // BL-430 player-facing recipe-switch cost/cooldown (economy.recipe_switch).
    sol::optional<sol::table> recipe_switch = (*econ)["recipe_switch"];
    if (recipe_switch)
    {
        recipe_switch_params rs;
        rs.upgrade_build_mult = recipe_switch->get_or("upgrade_build_mult", rs.upgrade_build_mult);
        // Refused, never clamped: a cost is a finite non-negative figure.
        // An upgrade costs MORE than the building it replaces, or the trade-in would cover it all.
        if (!(rs.upgrade_build_mult > 1.0f) || !(rs.upgrade_build_mult <= 100.0f))
            throw std::runtime_error("recipe_registry: economy.recipe_switch.upgrade_build_mult must be above 1 (100 at most)");
        // cross_group_multiplier retired (BL-434 retraction, 2026-08-16): cross-group
        // switching is refused outright now, not priced — see recipe_switch_params.
        m_recipe_switch = rs;
    }

    // Road-placement cost per tier (economy.roads.{track,road,highway}, BL-172; BL-147 shipped a
    // single `local` tier). Same shape as a building's cost (flat credits + market-bought
    // materials) but paid up front at placement. Tier index 0..2 = Track/Road/Highway.
    sol::optional<sol::table> roads = (*econ)["roads"];
    if (roads)
    {
        static constexpr const char* kTierKey[3] = { "track", "road", "highway" };
        for (std::uint8_t tier = 1; tier <= 3; ++tier)
        {
            sol::optional<sol::table> t = (*roads)[kTierKey[tier - 1]];
            if (!t)
                continue;
            road_economics re = m_road_econ[tier - 1]; // keep the struct default as the fallback
            re.build_cost = t->get_or("build_cost", re.build_cost);
            sol::optional<sol::table> rcosts = (*t)["resource_costs"];
            if (rcosts)
                read_resource_map(*rcosts, re.resource_build_cost,
                                  std::string("roads.") + kTierKey[tier - 1] + ".resource_costs");
            m_road_econ[tier - 1] = re;
        }
    }

    // --- logistics costs (scripts/economy.lua global 'logistics') ---
    sol::optional<sol::table> logistics = s["logistics"];
    if (logistics)
    {
        sol::optional<sol::table> costs = (*logistics)["base_cost_per_unit_distance"];
        if (costs)
        {
            struct named_mode { const char* key; convoy_mode mode; };
            const named_mode modes[] = {
                { "land",  convoy_mode::land  },
                { "sea",   convoy_mode::sea   },
                { "air",   convoy_mode::air   },
                { "space", convoy_mode::space },
            };
            for (const named_mode& nm : modes)
            {
                sol::optional<float> v = (*costs)[nm.key];
                if (v)
                    m_logistics_costs[static_cast<std::size_t>(nm.mode)] = *v;
            }
        }

        // BL-148/149 logistics-node discount (logistics.node_discount). Partial table falls
        // back to the struct defaults (which mirror economy.lua).
        sol::optional<sol::table> nd = (*logistics)["node_discount"];
        if (nd)
        {
            logistics_node_params p;
            p.city_discount_per_scale = nd->get_or("city_per_scale", p.city_discount_per_scale);
            p.hub_discount            = nd->get_or("hub",            p.hub_discount);
            p.discount_cap            = nd->get_or("cap",            p.discount_cap);
            m_logistics_nodes = p;
        }

        // BL-995: the auto-dispatch margin threshold (logistics.dispatch_margin).
        // SUPPLY.md: "never zero" — a non-finite or non-positive value is not a
        // threshold, so it is refused and the struct default stands.
        sol::optional<float> margin = (*logistics)["dispatch_margin"];
        if (margin && std::isfinite(*margin) && *margin > 0.0f)
            m_dispatch_margin = *margin;

        // BL-1186: the per-unit port handling fee (logistics.port_handling). Zero is a
        // legal (free) fee; a non-finite or negative one is not a price and is refused.
        sol::optional<float> handling = (*logistics)["port_handling"];
        if (handling && std::isfinite(*handling) && *handling >= 0.0f)
            m_port_handling = *handling;

        // BL-1255: the railway's prices (logistics.rail). Each field independently:
        // a non-finite or negative value is not a price, refused, default kept.
        sol::optional<sol::table> rail = (*logistics)["rail"];
        if (rail)
        {
            const auto take = [&](const char* key, float& dst) {
                sol::optional<float> v = (*rail)[key];
                if (v && std::isfinite(*v) && *v >= 0.0f)
                    dst = *v;
            };
            take("cost_per_step",         m_rail.cost_per_step);
            take("station_handling",      m_rail.station_handling);
            take("track_build_cost",      m_rail.track_build_cost);
            take("track_steel_per_tile",  m_rail.track_steel_per_tile);
            take("track_upkeep_per_tile", m_rail.track_upkeep_per_tile);
        }
    }
}
