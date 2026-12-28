-- Project Io — recipes.lua
-- Processing recipes for the Layer 3 economy. Loaded at startup into the C++
-- recipe registry (see src/world/recipe_registry.{hpp,cpp}).
--
-- Each recipe is { name, inputs, outputs } where inputs/outputs map a resource
-- name (matching the resource_type enum in components.hpp) to a per-batch
-- quantity. Recipes support multiple inputs and outputs and reagents (an input
-- that yields no separate product — e.g. coal in the full steel recipe).
--
-- The recipe's **id** is its 0-based index in this list. A building stores that
-- id in building_component.recipe; keep the order stable so authored ids hold.
--
-- BL-433: an optional `era` field ("any" | "ancient" | "industrial") says which
-- product a recipe belongs to. Absent means "any" — shared by both arcs. The
-- registry MASKS on it rather than removing, precisely so the ids above stay
-- stable across bands; see recipe_registry.hpp § BL-433 era band. An unknown
-- string is a load-time error, not a silent fallback.
--
-- BL-434 / BL-1641: the `group` field names the PRODUCT BUILDING a recipe is a
-- method of ("Steel Mill", "Power Plant", ...). One building per product (Ben,
-- 2026-11-11): every recipe of a group makes the same primary output, and the
-- loader refuses a group that makes two. A group's methods are tagged:
--   upgrade_of = "<recipe>"  the deeper method of that base, or its own inputs and one more good for more out, a step one way (an extraction
--                            method's goes both ways and costs nothing: Ben, 2026-12-16);
--   variant_of = "<recipe>"  the same product from other raws, both ways;
--   neither                  the group's root method.
-- See docs/economy/PRODUCTION.md § The product buildings and § Upgrades and variants.
--
-- The ancient roster is deliberately thin right now — steel, food_rations and
-- refined_copper are the only untagged processing chains — because tagging is
-- all this item does. Filling it out is BL-429 (ancient building roster), which
-- is the next item in Sprint 17.
-- Magnitudes are legible round defaults, iterated by playtest (PRODUCTION.md).

recipes = {
    -- id 0 — Smelter: iron ore + coal (reagent) -> steel. Coal joined the
    -- priced set at BL-340 (world_gen.lua's base_price), closing the gap
    -- between this recipe and PRODUCTION.md's Smelter table, which always
    -- named coal as a reagent — and giving coal a consumer, per the
    -- admission rule (BL-340) rather than leaving it an orphan raw.
    --
    -- BL-429: tagged `industrial`. Coal-fired direct smelting is the industrial
    -- route; the ancient arc reaches steel through the bloomery chain at the end
    -- of this file (timber -> charcoal -> blooms -> steel). This retag is what
    -- gives the ancient economy any DEPTH at all — measured before it, ancient max
    -- chain depth was 1, meaning one layer above raws and nothing beyond.
    {
        name    = "steel",
        era     = "industrial", -- BL-429
        group   = "Steel Mill", -- BL-1641: the product building
        inputs  = { iron_ore = 2.0, coal = 1.0 },
        outputs = { steel = 1.0 },
        -- BL-615: the heavy processor class — a steel mill must sit NEAR a
        -- population centre ("you can't build a steel mill far from a
        -- population centre", Ben, 2026-08-25). 6 grid steps: a quarter of
        -- the 24-cost logistics reach budget over plains, so the mill rule
        -- binds visibly tighter than reach without demanding co-location —
        -- POPULATION.md § Strata gate buildings.
        centre_proximity_radius = 6,
        qualified_workforce = 0.10, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- id 1 — Refinery: petroleum -> refined fuel.
    {
        name    = "refined_fuel",
        era     = "industrial", -- BL-433
        group   = "Fuel Refinery", -- BL-1641: the product building
        inputs  = { petroleum = 2.0 },
        outputs = { refined_fuel = 1.0 },
        qualified_workforce = 0.10, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- id 2 — Food Processor: agricultural produce -> food rations.
    {
        name    = "food_rations",
        group   = "Food Processor", -- BL-1641: the product building
        inputs  = { agricultural_produce = 2.0 },
        outputs = { food_rations = 1.0 },
    },

    -- id 3 — Hydroponics Bay (BL-166): a processing_facility that produces
    -- agricultural_produce from refined inputs instead of a terrain deposit,
    -- feeding the same Food Processor -> Food rations chain the Farm feeds.
    -- No "energy" resource_type exists in the prototype set, so the recipe uses
    -- water (life-support/irrigation analog) plus steel (the structural good the
    -- bay itself is built from) as its two inputs.
    {
        name    = "hydroponics_bay",
        era     = "industrial", -- BL-433
        group   = "Hydroponics Bay", -- BL-1641: the product building
        inputs  = { water = 1.5, steel = 0.5 },
        -- BL-744 (2026-09-02): one batch grows 5 units, not 1. At 1 unit the
        -- bay sold 3.0 of produce for 9.0 of water and steel - the only recipe
        -- in the roster that lost money BEFORE wages - and no price could fix
        -- it, since produce is a raw priced by the Farm. Intensive growing is
        -- the point of the bay; the yield is what makes it a method.
        outputs = { agricultural_produce = 5.0 },
    },

    -- id 4 — Smelter, second recipe (BL-323 S1, PRODUCTION.md): metallic-asteroid
    -- feedstock needs no carbon addition (already reduced), so this is single-input
    -- like id 0's steel recipe but with no coal reagent.
    {
        name    = "steel_from_iron_nickel",
        era     = "industrial", -- BL-433
        group   = "Steel Mill", -- BL-1641: the product building
        variant_of = "steel", -- BL-1641: same product, other raws, both ways
        inputs  = { iron_nickel_ore = 2.0 },
        outputs = { steel = 1.0 },
        centre_proximity_radius = 6, -- BL-615: heavy processor class — see the steel recipe's note.
    },

    -- id 5 — Chemical Plant, ATMOSPHERE route (BL-308, Era 0). PRODUCTION.md
    -- § Propellant Plant: on a body with an atmosphere the plant separates its own
    -- liquid oxygen cryogenically from the local air, so the oxidiser costs no
    -- stockpiled input (energy only, abstracted into the rate). Refined fuel is
    -- therefore the whole authored input. Liquid oxygen is folded into the
    -- recipe rather than given a resource_type — nothing else would ever hold it.
    {
        name    = "propellant_atmospheric",
        era     = "industrial", -- BL-433
        group   = "Propellant Plant", -- BL-1641: the product building
        inputs  = { refined_fuel = 2.0 },
        outputs = { propellant = 1.0 },
        air     = "atmosphere", -- runs only under air (Ben, 2026-10-09; PRODUCTION.md § Propellant Plant)
    },

    -- id 6 — Chemical Plant, AIRLESS route (BL-308, Era 1). No atmosphere to
    -- separate, so the oxidiser comes from water electrolysis; the fuel half is
    -- shipped in or synthesised locally. This is the in-situ propellant loop
    -- PRODUCTION.md names as the defining Era 1 logistical problem: it costs
    -- water the body has, plus refined fuel it usually does not.
    --
    -- NOTE ON IDS: these were authored as 4 and 5 on a branch that predated the
    -- Smelter's id-4 steel recipe, and renumbered to 5 and 6 at merge. Recipe ids
    -- are POSITIONAL — `building_component::active_recipe_index` and
    -- `recipe_registry::recipe_at` both index this array — so appending is the
    -- only safe way to add one, and inserting would silently repoint every saved
    -- selection.
    {
        name    = "propellant_electrolysis",
        era     = "industrial", -- BL-433
        group   = "Propellant Plant", -- BL-1641: the product building
        inputs  = { water = 3.0, refined_fuel = 1.0 },
        outputs = { propellant = 1.0 },
        air     = "airless",    -- runs only on an airless body (Ben, 2026-10-09)
        -- BL-1604 (ERAS.md § The propellant loop): this route IS the Electrolysis
        -- Plant, and runs only on the ground of a nation holding the Early Space
        -- tree's Electrolysis Plants (its `electrolysis_plant` mechanic key).
        mechanic = "electrolysis_plant",
    },

    -- BL-340 (2026-08-11) — the processing-chain roster. Every value here
    -- passes the admission rule (PRODUCTION.md / this item): consumed by an
    -- authored recipe below, or terminal (spacecraft_components — the
    -- militia's procurement contract object, BL-350; no background demand).
    -- Building types stay recipes on the generic processing_facility, per
    -- the shipped five — no new building_type enum values.

    -- id 7 — Refinery: silica -> silicon.
    {
        name    = "silicon",
        era     = "industrial", -- BL-433
        group   = "Silicon Works", -- BL-1641: the product building
        inputs  = { silica = 2.0 },
        outputs = { silicon = 1.0 },
        qualified_workforce = 0.15, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- id 8 — Smelter: copper ore -> refined copper.
    --
    -- BL-649/NR-675 (Ben, 2026-08-26): tagged `industrial`. It carried NO era
    -- field, so it defaulted to `any` and a copper smelter ran at 0 CE — 4,523
    -- units on the default seed, paid for by background_demand — while every
    -- sibling refining recipe in this group is tagged `industrial`. Ben ruled it
    -- an oversight rather than a deliberate ancient exception. The ancient arc
    -- reaches metal through the bloomery chain (timber -> charcoal -> blooms),
    -- which is the same shape BL-429 gave steel.
    {
        name    = "refined_copper",
        era     = "industrial", -- NR-675
        group   = "Copper Refinery", -- BL-1641: the product building
        inputs  = { copper_ore = 2.0 },
        outputs = { refined_copper = 1.0 },
        qualified_workforce = 0.10, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- id 9 — Refinery: rare earth ore -> REE alloy.
    {
        name    = "ree_alloy",
        era     = "industrial", -- BL-433
        group   = "Rare Earth Refinery", -- BL-1641: the product building
        inputs  = { rare_earth_ore = 2.0 },
        outputs = { ree_alloy = 1.0 },
        qualified_workforce = 0.15, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- BL-613 / BL-1885 (qualification ladder, POPULATION.md § Qualification):
    -- `qualified_workforce` is the fraction of a recipe's labour that must be
    -- qualified at the TECHNICAL tier; `advanced_workforce` and `expert_workforce`
    -- name the two upper tiers (the three together at most 1). Each head draws
    -- its tier's weight (1, 2, 3) from the nation's qualification score a month.
    -- A ladder that follows chain depth (Ben, 2026-12-12): the opening's
    -- mid-chain processors want a technical share, the deep fabricators more,
    -- and computers and spacecraft assembly add an advanced share beside
    -- it. The expert tier waits for the later ages' goods. First-cut values,
    -- tune-not-restructure (NR-600).
    -- Every recipe without the field runs on ordinary labour alone.

    -- id 10 — Fabricator: steel + refined copper -> machinery. The
    -- Fabricator's alternative path to alloys (id 11) — a real choice
    -- between the two rather than a forced chain.
    {
        name    = "machinery",
        era     = "industrial", -- BL-433
        group   = "Machine Works", -- BL-1641: the product building
        inputs  = { steel = 1.0, refined_copper = 1.0 },
        outputs = { machinery = 1.0 },
        qualified_workforce = 0.25, -- BL-613: depth-3 fabrication
    },

    -- id 11 — Fabricator: steel + REE alloy -> alloys.
    {
        name    = "alloys",
        era     = "industrial", -- BL-433
        group   = "Alloy Works", -- BL-1641: the product building
        inputs  = { steel = 1.0, ree_alloy = 1.0 },
        outputs = { alloys = 1.0 },
        qualified_workforce = 0.25, -- BL-613: depth-3 fabrication
    },

    -- id 12 — Computer Works: silicon + refined copper + REE alloy -> computers.
    {
        name    = "computers",
        era     = "industrial", -- BL-433
        group   = "Computer Works", -- BL-1641: the product building
        upgrade_of = "computers_contact_grade", -- BL-1641: the deeper method, one way
        inputs  = { silicon = 1.0, refined_copper = 1.0, ree_alloy = 0.5 },
        outputs = { computers = 1.0 },
        qualified_workforce = 0.20, -- BL-1885: chain-depth ladder (Ben, 2026-12-12) (was 0.35)
        advanced_workforce = 0.15, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- id 13 — Assembly Plant: alloys + computers -> spacecraft components.
    -- Terminal good; BL-365 gives it deliberately NO background demand so
    -- the militia's BL-350 contracts are its only buyer.
    {
        name    = "spacecraft_components",
        era     = "industrial", -- BL-433
        group   = "Spacecraft Assembly Plant", -- BL-1641: the product building
        -- Alloys 4 -> 3 (Ben, 2026-12-09, NR-1342): at 4 the route sat at its own
        -- break-even and set the components price; at 3 both routes clear a margin
        -- at the price the building price rule cuts off the heavy route.
        inputs  = { alloys = 3.0, computers = 2.0 },
        outputs = { spacecraft_components = 2.0 },
        qualified_workforce = 0.25, -- BL-1885: chain-depth ladder (Ben, 2026-12-12) (was 0.50)
        advanced_workforce = 0.25, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- BL-368 (2026-08-11) — the habitability tranche (RESOURCES.md § Habitability
    -- goods). Recipe quantities are first-cut, legible defaults per the item's
    -- own design note ("an implementation-time tuning value... matching how
    -- every other recipe in the prototype is handled"), not a design commitment.
    -- All three run on the generic processing_facility, per the shipped set —
    -- no new building_type enum values.

    -- id 14 — Water Treatment Plant: water -> clean water.
    {
        name    = "clean_water",
        era     = "industrial", -- BL-433
        group   = "Water Treatment Plant", -- BL-1641: the product building
        inputs  = { water = 2.0 },
        outputs = { clean_water = 1.0 },
    },

    -- id 15 — Consumer Goods Factory: food rations + steel -> consumer goods.
    -- "Refined goods (various)" in RESOURCES.md; steel stands in as the one
    -- already-shipped refined industrial input.
    {
        name    = "consumer_goods",
        era     = "industrial", -- BL-433
        group   = "Consumer Goods Factory", -- BL-1641: the product building
        inputs  = { food_rations = 1.0, steel = 1.0 },
        outputs = { consumer_goods = 1.0 },
    },

    -- id 16 — Pharmaceutical Lab: water + agricultural produce -> medical
    -- supplies. RESOURCES.md names "chemical + agricultural" inputs; no
    -- standalone chemical resource_type exists in the prototype set, so water
    -- stands in as the process input, mirroring hydroponics_bay's own
    -- water-as-process-input precedent (id 3 above).
    {
        name    = "medical_supplies",
        era     = "industrial", -- BL-433
        group   = "Pharmaceutical Lab", -- BL-1641: the product building
        inputs  = { water = 1.0, agricultural_produce = 1.0 },
        outputs = { medical_supplies = 1.0 },
        qualified_workforce = 0.30, -- BL-613: pharma is skilled work
    },

    -- =====================================================================
    -- BL-429 — the ANCIENT chain. Appended (never inserted): a recipe's id is
    -- its index here and building_component.recipe stores it, so inserting
    -- would repoint every existing building.
    --
    -- The admission rule (BL-340) applied to the ancient tier: every one of
    -- these consumes a raw that already had deposits, extraction rules and —
    -- until this item — no price and no consumer. Nothing new was added to
    -- resource_type; these are the orphans BL-286 left, given consumers.
    --
    -- The chain is deliberately LAYERED, because chain depth is the growth
    -- track (BL-428): timber -> charcoal -> blooms -> steel is four rungs, so
    -- an ancient corp's reach grows as it builds rather than as a counter ticks.
    -- =====================================================================

    -- id 17 — Charcoal Burner: timber -> charcoal. The ancient fuel step, and
    -- the reason a forest tile is worth holding. Lossy on purpose (3 -> 1): a
    -- burn drives off most of the mass, which is what makes charcoal dearer
    -- per unit than the timber it came from.
    {
        name         = "charcoal",
        display_name = "Charcoal Burner", -- BL-429 slice 2
        era          = "ancient",
        group        = "Charcoal Works", -- BL-1641: the product building
        -- BL-744 (2026-09-02): 3.0 -> 1.5 timber per charcoal. The Peat Kiln
        -- is the cheapest charcoal route and sets the price; at 3.0 timber the
        -- Burner could not cover its fixed cost at the floor (M2).
        inputs       = { timber = 1.5 },
        outputs      = { charcoal = 1.0 },
    },

    -- id 18 — Bloomery: iron ore + charcoal -> iron blooms. The ancient world's
    -- only route to worked iron; no coal, no blast furnace.
    {
        name         = "iron_blooms",
        display_name = "Bloomery", -- BL-429 slice 2
        era          = "ancient",
        group        = "Bloomery", -- BL-1641: the product building
        inputs       = { iron_ore = 2.0, charcoal = 1.0 },
        outputs      = { iron_blooms = 1.0 },
    },

    -- id 19 — Smithy: blooms + charcoal -> steel. The ancient counterpart of
    -- id 0, which is now `industrial`. Same terminal good by a longer road:
    -- depth 3 here against depth 1 there, which is precisely the difference
    -- between the two arcs' industry.
    {
        name         = "steel_from_blooms",
        display_name = "Smithy", -- BL-429 slice 2
        era          = "ancient",
        group        = "Steel Mill", -- BL-1641: the product building
        upgrade_of   = "steel_bloomery", -- BL-1641: the deeper method, one way
        -- BL-744 (Ben, 2026-09-02, overturning NR-778): the ancient chain to
        -- steel is DEPTH ONE - the Bloomery at the end of this file smelts ore
        -- and timber straight to steel and is the band's anchor route. The
        -- Smithy stays as the deeper ALTERNATE (blooms + charcoal), held to
        -- "profitable at base" plus the floor half; at 2 blooms + 1 charcoal it
        -- consumed 55 of inputs for a 16 steel and could not be. A bloom is a
        -- consolidated lump, not a unit of steel, so the ratio is authored by
        -- what the route must clear rather than by a mass balance.
        inputs       = { iron_blooms = 0.4, charcoal = 0.2 },
        outputs      = { steel = 1.0 },
    },

    -- id 20 — Potter/Weaver: clay + timber -> trade goods. Gives BL-286's
    -- placeholder luxury a producer, and clay its first consumer. Timber is
    -- the kiln's fuel, not a component.
    {
        name         = "trade_goods",
        display_name = "Potter & Weaver", -- BL-429 slice 2
        era          = "ancient",
        group        = "Trade Goods Workshop", -- BL-1641: the product building
        inputs       = { clay = 2.0, timber = 1.0 },
        outputs      = { trade_goods_misc = 1.0 },
    },

    -- id 21 — Miller: agricultural produce + stone -> food rations. The ancient
    -- route to the same good id 2 makes, and stone's first consumer (millstones
    -- wear out). Shallower than the chain above on purpose: food should not be
    -- gated behind an industry, or an ancient start cannot feed itself.
    {
        name         = "food_rations_milled",
        display_name = "Miller", -- BL-429 slice 2
        era          = "ancient",
        group        = "Food Processor", -- BL-1641: the product building
        variant_of   = "food_rations", -- BL-1641: same product, other raws, both ways
        inputs       = { agricultural_produce = 2.0, stone = 1.0 },
        outputs      = { food_rations = 1.0 },
    },

    -- BL-429 slice 2 (2026-08-15) — closing R6, the two raws slice 1 recorded as
    -- "still orphaned": sand and peat were priced but consumed by nothing. Both
    -- were extractable in the tile-generation sense (sand already in
    -- placement_rules::k_extractable, peat's deposits authored in
    -- tile_generation.cpp but never added to k_extractable — a real gap, closed
    -- alongside this recipe) but had no building to place on them.

    -- id 22 — Glassworks: sand -> trade goods. A second, independent producer of
    -- trade_goods_misc alongside the Potter/Weaver — precedented by industrial
    -- `steel` already having three (coal-smelter, iron-nickel, bloomery route):
    -- distinct raws feeding a shared terminal good is an ordinary multi-producer
    -- economy fact, not BL-430's alternate-METHOD feature (one building offering
    -- interchangeable recipes for the same output).
    {
        name         = "glass",
        display_name = "Glassworks", -- BL-429 slice 2
        era          = "ancient",
        group        = "Trade Goods Workshop", -- BL-1641: the product building
        variant_of   = "trade_goods", -- BL-1641: same product, other raws, both ways
        inputs       = { sand = 2.0 },
        outputs      = { trade_goods_misc = 1.0 },
    },

    -- id 23 — Peat Kiln: peat -> charcoal. Peat as the poorer, cheaper
    -- pre-industrial fuel (world_gen.lua prices it below timber) beside the
    -- Charcoal Burner's wood route — the same "more than one raw reaches this
    -- good" shape as id 22 above, not a tuned alternate method.
    {
        name         = "peat_charcoal",
        display_name = "Peat Kiln", -- BL-429 slice 2
        era          = "ancient",
        group        = "Charcoal Works", -- BL-1641: the product building
        variant_of   = "charcoal", -- BL-1641: same product, other raws, both ways
        inputs       = { peat = 2.0 },
        outputs      = { charcoal = 1.0 },
    },

    -- =====================================================================
    -- NR-257 (2026-08-16) — consumers for the three one-directional orphans
    -- chain_depth's R1 row found: machinery, platinum_group_metals and
    -- regolith were each obtainable and consumed by nothing.
    --
    -- APPENDED, not inserted, per id 6's note: recipe ids are POSITIONAL and
    -- inserting would silently repoint every saved building's selection.
    --
    -- Each is authored with inputs DISJOINT from its output's existing
    -- recipes, so chain_depth's R2 classifies it as a supply route (a second
    -- raw reaching a good) rather than an interchangeable method to be
    -- price-compared. That is the honest classification, not a way around the
    -- guard: all three are gated on reaching a PLACE — the belt, an airless
    -- body — rather than on picking the cheaper of two options at one building.
    -- =====================================================================

    -- id 24 — Assembly Plant, HEAVY route: machinery + steel -> spacecraft
    -- components. The crude counterpart to id 13's alloys + computers: more
    -- structural mass and worked machinery, none of the refined-computers
    -- chain. This is machinery's first consumer — before it, the Fabricator
    -- produced machinery and nothing in the roster wanted any.
    {
        name         = "spacecraft_components_heavy",
        display_name = "Heavy Assembly Plant",
        era          = "industrial",
        group        = "Spacecraft Assembly Plant", -- BL-1641: the product building
        variant_of   = "spacecraft_components", -- BL-1641: same product, other raws, both ways
        inputs       = { machinery = 4.0, steel = 4.0 },
        outputs      = { spacecraft_components = 2.0 },
        qualified_workforce = 0.25, -- BL-1885: chain-depth ladder (Ben, 2026-12-12) (was 0.40)
        advanced_workforce = 0.15, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- id 25 — Computer Works, CONTACT-GRADE route: platinum group metals ->
    -- computers. PGM are catalytic and contact metals (RESOURCES.md), and at
    -- base_price 40 this is a deliberately EXPENSIVE premium route rather than
    -- a cheap bypass of id 12's silicon + copper + REE chain.
    --
    -- A REAL TENSION, recorded rather than papered over: world_gen.lua tags PGM
    -- "terminal: the belt's high-value trade good", so its documented role was
    -- to be SOLD, not consumed. This gives it a consumer per Ben's instruction
    -- (NR-257 option D) without displacing that role — selling to the belt
    -- market stays the obvious use, and this is the route for a corp that would
    -- rather refine its own than ship it out.
    {
        name         = "computers_contact_grade",
        display_name = "Contact-Grade Computer Works",
        era          = "industrial",
        group        = "Computer Works", -- BL-1641: the product building
        inputs       = { platinum_group_metals = 0.5 },
        outputs      = { computers = 1.0 },
        qualified_workforce = 0.20, -- BL-1885: chain-depth ladder (Ben, 2026-12-12) (was 0.35)
        advanced_workforce = 0.15, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- id 26 — Smelter, IN-SITU route: regolith -> steel. Regolith reduction on
    -- an airless body, which is exactly the "in-situ build mass" role
    -- RESOURCES.md already gives it. Deliberately poor grade — 12 regolith per
    -- steel against id 0's 2 iron ore — because regolith is abundant (present
    -- on every tile of every airless body, deposits 20-50) and the point is
    -- that you can build FROM WHERE YOU ARE, not that it is efficient.
    --
    -- THE RATIO IS TIED TO regolith's base_price (0.6, world_gen.lua, NR-257)
    -- and cannot be read without it. At 12 the basket costs 7.2 against steel's
    -- 8.0 — clearing 0.8, thinner than the Smelter's 1.0 and the iron-nickel
    -- route's 2.0, so this is the worst of the three industrial steel routes as
    -- intended. It was authored at 8 while regolith was unpriced; pricing the
    -- good at anything low enough to mean "high mass, low unit value" would
    -- have made 8:1 the MOST profitable steel in the game. Change either number
    -- and check the other.
    {
        name         = "steel_from_regolith",
        display_name = "In-Situ Smelter",
        era          = "industrial",
        group        = "Steel Mill", -- BL-1641: the product building
        variant_of   = "steel", -- BL-1641: same product, other raws, both ways
        -- BL-744 (2026-09-02): 12 -> 8.5 regolith per unit. Regolith rose
        -- 0.6 -> 1.0 so an off-world site pays its lights at the floor
        -- (NR-779), and at 12 units this alternate no longer did (M2).
        inputs       = { regolith = 8.5 },
        outputs      = { steel = 1.0 },
    },

    -- id 27 — Fabricator: steel + machinery -> ordnance (BL-457). The MILITARY
    -- terminal good, and the roster's first one: until this recipe the chain
    -- terminated only in spacecraft_components, so the "trade coloured by
    -- military use" half of the 2026-08-10 refocus had no object to trade.
    --
    -- Sits at the same depth as alloys (id 11) and computers (id 12) — one
    -- step below the Assembly Plant — deliberately, so BL-428's chain-depth gate
    -- treats it as a real growth-track object rather than something a starting
    -- corp can make on tick one. It draws machinery, which gives that good a
    -- second consumer beside id 24's heavy spacecraft route.
    --
    -- A QUARTER BATCH (Ben, 2026-12-22: reduce the output of arms factories): was steel 2.0 +
    -- machinery 2.0 -> 2.0. Every arms works below runs a quarter of its old batch, inputs and
    -- outputs, and its good's base_price rose so the building's net is unchanged
    -- (tools/session/building_price_rule.lua's rule).
    --
    -- PRICE IS DERIVED, NOT PICKED. The processing roster prices an output at a
    -- strikingly tight markup over its input basket: machinery 1.419, alloys
    -- 1.417, computers 1.415, spacecraft_components 1.443. Inputs here cost
    -- steel 8.0 + machinery 22.0 = 30.0, so base_price 43.0 (world_gen.lua) is
    -- a ratio of 1.433 — inside the observed band rather than beside it. Change
    -- either input quantity and re-derive rather than leaving the price to drift.
    --
    -- NO ANCIENT ROUTE HERE. An iron_blooms + charcoal path is a real idea and
    -- belongs with BL-429's ancient roster, not smuggled in beside an
    -- industrial-era recipe.
    {
        name    = "ordnance",
        era     = "industrial", -- BL-433
        group   = "Ordnance Works", -- BL-1641: the product building
        inputs  = { steel = 0.5, machinery = 0.5 },
        outputs = { ordnance = 0.5 },
        qualified_workforce = 0.25, -- BL-613: same depth tier as machinery/alloys
    },

    -- id 28 — Smithy, ANCIENT ordnance route (BL-460): iron_blooms + charcoal
    -- -> ordnance. The route id 27's own comment named and deliberately left
    -- out ("belongs with BL-429's ancient roster, not smuggled in beside an
    -- industrial-era recipe") — that deferral shipped without a tracking item,
    -- so the ancient campaign (epoch_year = 0, the shipped default) drew a good
    -- it could never make: BL-454's unit upkeep is band-independent (units
    -- exist in both arcs), but ordnance's only producer was industrial-only.
    --
    -- SAME SMITHY AS id 19 by name, now the Ordnance Works product building (BL-1641) —
    -- the task explicitly asks to reuse the roster rather than invent a
    -- fourth ancient metalworking building. The Smithy already turns
    -- iron_blooms + charcoal into steel; this is BL-430's alternate-recipe
    -- mechanic doing exactly what it exists for — one built facility,
    -- switchable between its steel and ordnance recipes.
    --
    -- SAME QUANTITIES AS id 19's steel recipe (2 iron_blooms + 1 charcoal),
    -- deliberately: this is the identical basket the Smithy already draws,
    -- not a retuned one, so the switch between "make steel" and "make
    -- ordnance" is a straight recipe swap rather than a new resourcing
    -- decision. Ordnance's base_price (43.0, world_gen.lua, BL-457) is
    -- already authored and unchanged by this recipe.
    {
        name    = "ordnance_from_blooms",
        display_name = "Smithy", -- same building as id 19
        era     = "ancient",
        group   = "Ordnance Works", -- BL-1641: the product building
        inputs  = { iron_blooms = 2.0, charcoal = 1.0 },
        outputs = { ordnance = 1.0 },
    },

    -- =====================================================================
    -- BL-587 (2026-08-23) — the roster's first GENUINE interchangeable
    -- methods. chain_depth's R2 buckets every prior same-output sibling pair
    -- as a supply route (disjoint raws) or a named precondition; the
    -- "methods" bucket that BL-430's alternate-production-methods ruling
    -- describes was EMPTY. These two share an input with an existing sibling
    -- (so R2 actually compares them) and trade BL-430's chain-depth axis: a
    -- deeper method that needs a good not yet reached, in exchange for a
    -- cheaper input basket once it is. Neither dominates its sibling — R2
    -- checks this mechanically, not just by inspection.
    -- =====================================================================

    -- id 29 — Coking Kiln: a second route to charcoal, sharing `timber` with
    -- id 17's Charcoal Burner (so R2 actually compares them, unlike the
    -- Peat Kiln's disjoint raw). Reagent `iron_blooms` (a small, non-fuel
    -- quantity — tongs and tools, not stock) needs the Bloomery already
    -- built, so this route is DEEPER (required depth 2, against the
    -- Charcoal Burner's 0) but its reference cost is lower per batch. Early
    -- game runs the Charcoal Burner because nothing else exists yet; once a
    -- corp has smelted its first blooms, the Kiln becomes the cheaper way to
    -- keep making charcoal — the trade-off is about WHEN it opens, not
    -- whether it is stronger.
    {
        name         = "charcoal_from_kiln",
        display_name = "Coking Kiln",
        era          = "ancient",
        group        = "Charcoal Works", -- BL-1641: the product building
        upgrade_of   = "charcoal", -- BL-1641: the deeper method, one way
        -- BL-744 (2026-09-02): timber 1.5 -> 0.8, blooms 0.1 -> 0.05. The kiln
        -- is the deeper charcoal method; at the old quantities its inputs
        -- exceeded the Peat Kiln's price and it failed the floor half (M2).
        inputs       = { timber = 0.8, iron_blooms = 0.05 },
        outputs      = { charcoal = 1.0 },
    },

    -- id 30 — Bessemer Converter: a second route to industrial steel,
    -- sharing both `iron_ore` and `coal` with id 0's Smelter. Reagent
    -- `machinery` (required depth 2) puts this route below the Smelter's
    -- shallow one (required depth 0) on the same growth-track logic as id
    -- 29 above — a corp needs an existing machine-tool chain before it can
    -- build the converter that then makes its own steel cheaper. The
    -- industrial arc's counterpart to the ancient Kiln, on the same axis.
    {
        name         = "steel_bessemer",
        display_name = "Bessemer Converter",
        era          = "industrial",
        group        = "Steel Mill", -- BL-1641: the product building
        upgrade_of   = "steel", -- BL-1641: the deeper method, one way
        -- BL-744 (2026-09-02): machinery 0.15 -> 0.05 per unit. The converter
        -- saves coal for capital; at 0.15 the capital share alone (8.3 at
        -- machinery's anchored price) exceeded the whole steel price.
        inputs       = { iron_ore = 1.5, coal = 0.5, machinery = 0.05 },
        outputs      = { steel = 1.0 },
        centre_proximity_radius = 6, -- BL-615: heavy processor class — see the steel recipe's note.
        qualified_workforce = 0.15, -- BL-613: the latest steel method wants some specialists; the plain Smelter wants none
    },

    -- =====================================================================
    -- BL-585/BL-586 (2026-08-24) — the wide ancient roster's first slice:
    -- four named buildings on EXISTING raws (clay, stone, timber,
    -- iron_blooms), no new deposit or extraction target. `hides` and its
    -- leather/cloth consumers are a later slice — they need a new
    -- extractable raw with real tile-generation deposits, deliberately not
    -- attempted here (components.hpp's enum comment names the deferral).
    --
    -- PRICE IS DERIVED, NOT PICKED, same method id 27's comment states: the
    -- processing roster prices an output at ~1.42x its input basket
    -- (ordnance's own ratio, 1.433). Every base_price below in world_gen.lua
    -- follows that ratio; re-derive rather than hand-tuning if an input
    -- quantity changes.
    -- =====================================================================

    -- id 31 — Potter's Kiln: clay -> ceramics. Clay's SECOND consumer
    -- (alongside id 20's Potter & Weaver, which uses clay for
    -- trade_goods_misc) — a distinct terminal good, not an alternate method:
    -- the two recipes share clay but produce different outputs, so
    -- chain_depth's R2 never even pairs them (its grouping key is primary
    -- output resource, not input).
    {
        name         = "ceramics_kiln",
        display_name = "Potter's Kiln",
        era          = "ancient",
        group        = "Potter's Kiln", -- BL-1641: the product building
        inputs       = { clay = 2.0 },
        outputs      = { ceramics = 1.0 },
    },

    -- id 32 — Stonemason: stone -> dressed_stone. Stone's second consumer
    -- (alongside id 21's Miller, which uses stone as a millstone reagent) —
    -- a terminal good sold to the market, same shape as ceramics above.
    {
        name         = "stonemason",
        display_name = "Stonemason",
        era          = "ancient",
        group        = "Stonemason", -- BL-1641: the product building
        inputs       = { stone = 2.0 },
        outputs      = { dressed_stone = 1.0 },
    },

    -- id 33 — Sawmill: timber -> planks. Timber's third consumer (alongside
    -- id 17's Charcoal Burner and id 20's Potter & Weaver). Unlike those
    -- two, planks is NOT terminal — it feeds the Toolmaker below, so the
    -- Sawmill is the roster's first ancient building whose whole purpose is
    -- an intermediate rather than a sale.
    {
        name         = "sawmill",
        display_name = "Sawmill",
        era          = "ancient",
        group        = "Sawmill", -- BL-1641: the product building
        inputs       = { timber = 2.0 },
        outputs      = { planks = 1.0 },
    },

    -- id 34 — Toolmaker: iron_blooms + planks -> tools. Required depth is
    -- max(depth(blooms)=2, depth(planks)=1) = 2, so depth(tools) = 1+2 = 3 —
    -- TIED with the ancient ceiling (steel_from_blooms, ordnance_from_blooms),
    -- not past it (chain_depth's D6 confirms: ancient max stays 3). Still the
    -- roster's first chain that needs BOTH a smelted good and a milled one at
    -- once — proof depth composes ACROSS chains, not just within one — which
    -- is worth keeping even though it does not raise the ceiling. Terminal
    -- for now (sold to the market); BL-590 gives it a construction-material
    -- consumer later.
    {
        name         = "toolmaker",
        display_name = "Toolmaker",
        era          = "ancient",
        group        = "Toolmaker", -- BL-1641: the product building
        inputs       = { iron_blooms = 1.5, planks = 1.0 },
        outputs      = { tools = 1.0 },
    },

    -- =====================================================================
    -- BL-586 slice 2 (2026-08-24) — the three chains slice 1 deliberately
    -- deferred (components.hpp's enum comment names the deferral): all three
    -- need a new extractable raw with real tile-generation deposits.
    -- `hides` is ENDEMIC (Ben's ruling: lat/sector-restricted, richness-scored,
    -- like furs — NOT the plain cover-based ambient mechanic timber/clay use);
    -- `fibre` is the ordinary case, grown by the SAME cover-based ambient/
    -- biotic mechanic agricultural_produce uses (tile_generation.cpp).
    --
    -- PRICE IS DERIVED, NOT PICKED, same method as the block above: ~1.433x
    -- markup over the input basket (id 27 ordnance's own ratio). Re-derive
    -- rather than hand-tuning if an input quantity changes.
    -- =====================================================================

    -- id 35 — Tannery: hides -> leather. Hides' only consumer; leather is
    -- TERMINAL — sold to the market, reprocessed by nothing, same shape as
    -- ceramics/dressed_stone above.
    {
        name         = "tannery",
        display_name = "Tannery",
        era          = "ancient",
        group        = "Tannery", -- BL-1641: the product building
        inputs       = { hides = 2.0 },
        outputs      = { leather = 1.0 },
    },

    -- id 36 — Weaver: fibre -> cloth. Fibre's only consumer. Unlike leather,
    -- cloth is NOT terminal — it feeds the Shipwright below, the roster's
    -- second intermediate-only ancient output (alongside planks).
    {
        name         = "weaver",
        display_name = "Weaver",
        era          = "ancient",
        group        = "Weaver", -- BL-1641: the product building
        inputs       = { fibre = 2.0 },
        outputs      = { cloth = 1.0 },
    },

    -- id 37 — Shipwright: planks + cloth -> rigging. Required depth is
    -- max(depth(planks)=1, depth(cloth)=1) = 1, so depth(rigging) = 1+1 = 2 —
    -- past the flat depth-1 ceiling every other slice-2 chain sits at, and
    -- the design's own "every chain should reach depth 2 or better" bar.
    -- `rigging` is the chosen name for the design table's "terminal trade
    -- good": ropework/cordage/tackle, a genuine ancient-craft good a
    -- shipyard plausibly makes, in the same generic-material-noun register
    -- as ceramics/dressed_stone/tools (never a proper noun). Terminal — sold
    -- to the market, reprocessed by nothing.
    {
        name         = "shipwright",
        display_name = "Shipwright",
        era          = "ancient",
        group        = "Shipwright", -- BL-1641: the product building
        inputs       = { planks = 1.5, cloth = 1.0 },
        outputs      = { rigging = 1.0 },
    },

    -- ======================================================================
    -- BL-708 (2026-08-31) — GENERATION. docs/economy/PRODUCTION.md § Power.
    -- ======================================================================
    --
    -- Two routes, one product, INDUSTRIAL BAND ONLY (Ben, 2026-08-31: "the
    -- ancient band gets no power analogue" — charcoal already carries real
    -- household demand there and is not an orphan).
    --
    -- WHY THESE TWO FUELS. `coal` and `petroleum` are the census's named
    -- orphans: on the 0 CE band both have NO structural sink at all, and on the
    -- 1960 band petroleum produced 6169.9 against observed demand 0.000. A
    -- generator gives them an endpoint that is ALWAYS on, and — because the
    -- plant buys its fuel as an ordinary processing input while every building
    -- buys the power as an upkeep bid — BOTH links of `fuel -> power ->
    -- consumed` price on the market. Neither is a pool draw, so neither severs
    -- the chain (MARKETS.md property 3, satisfied twice over).
    --
    -- "Generation is a business, not a cost centre" (PRODUCTION.md § Power), so
    -- both routes carry the roster's own ~1.433x markup over their input basket
    -- — the SAME derivation the BL-585/BL-586 ancient prices used, not a picked
    -- number. Against `power`'s base price of 1.45 (world_gen.lua):
    --
    --   oil-fired  : 1.0 petroleum @ 3.5 = 3.50 in;  3.5 power @ 1.45 = 5.075 out  (1.450x)
    --   coal-fired : 1.5 coal      @ 2.0 = 3.00 in;  3.0 power @ 1.45 = 4.350 out  (1.450x)
    --
    -- IDENTICAL MARGIN, DIFFERENT SIZE, and that pairing is deliberate. Equal
    -- markup is what stops either route being quietly the better business, so
    -- which fuel a region burns is decided by what its ground carries and what
    -- its market charges. The oil plant is simply the LARGER unit — 3.5 power a
    -- batch against 3.0 — and that is what the pre-game seeder's gap scorer
    -- (`best_recipe_for_gaps`, corporation_generation.cpp) reads when it picks a
    -- recipe to fill a shortfall: it ranks on output quantity, so it provisions
    -- a new region with oil plants first. That ordering matters because it is
    -- the only one the shipped world can actually run — `petroleum` is produced
    -- in real quantity on the industrial band while `coal` is produced 0.0, so a
    -- seeder that reached for the coal route first would build plants with no
    -- fuel to burn. The coal route is the one a player or a rival switches to
    -- where the ground favours it.
    --
    -- Note what this does NOT do: it does not make oil cheaper. Both routes
    -- clear the same 1.450x, so the choice stays a question about geology.
    --
    -- Re-derive both if a base price in world_gen.lua moves.
    --
    -- DEPTH. depth(coal) = depth(petroleum) = 0 (both are dug), so
    -- depth(power) = 1. Power is NOT terminal — it is consumed by the
    -- building-upkeep draw (economy.building_upkeep.goods), which is a named
    -- actor in exactly the sense `ordnance` is, so it needs no orphan exemption.
    {
        name         = "oil_power_plant",
        display_name = "Oil-Fired Power Plant",
        era          = "industrial",
        group        = "Power Plant", -- BL-1641: the product building
        inputs       = { petroleum = 1.0 },
        outputs      = { power = 3.5 },
        qualified_workforce = 0.15, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    {
        name         = "coal_power_plant",
        display_name = "Coal-Fired Power Plant",
        era          = "industrial",
        group        = "Power Plant", -- BL-1641: the product building
        variant_of   = "oil_power_plant", -- BL-1641: same product, other raws, both ways
        inputs       = { coal = 1.5 },
        outputs      = { power = 3.0 },
        qualified_workforce = 0.10, -- BL-1885: chain-depth ladder (Ben, 2026-12-12)
    },

    -- ======================================================================
    -- RETIRED SLOTS: THE CONSTRUCTION SECTOR'S FIVE PRODUCTION METHODS.
    -- BL-709 (2026-08-31) authored them; Ben retired the whole construction-
    -- capacity system on 2026-10-27 (BL-1438 retire construction capacity;
    -- docs/economy/PRODUCTION.md § Construction as a rate): "We are going to
    -- retire that system, and it will hopefully make building smoother."
    -- ======================================================================
    --
    -- A recipe's id is its index in this table and that id is STORED in every
    -- processing building, so a retired method cannot be deleted without
    -- repointing every later recipe in every save. The five rows stay as SLOTS:
    -- `retired = true`, no inputs, no outputs (the loader refuses a retired row
    -- that names either). Nothing browses them - no Build door, no scorer, no
    -- seeder, no default - and a yard an old save still holds is idle at the
    -- production pass: it draws nothing and makes nothing. The names stay,
    -- because `recipe_id` looks a stored recipe up by name.
    { name = "timber_frame_construction",       display_name = "Timber Frame Yard (retired)",       group = "Construction", era = "ancient",    retired = true },
    { name = "stone_and_brick_construction",    display_name = "Stone and Brick Yard (retired)",    group = "Construction", era = "ancient",    retired = true },
    { name = "iron_frame_construction",         display_name = "Iron Frame Yard (retired)",         group = "Construction", era = "industrial", retired = true },
    { name = "steel_frame_construction",        display_name = "Steel Frame Yard (retired)",        group = "Construction", era = "industrial", retired = true },
    { name = "reinforced_concrete_construction", display_name = "Reinforced Concrete Yard (retired)", group = "Construction", era = "industrial", retired = true },

    -- BL-744 (Ben, 2026-09-02, overturning NR-778): THE ANCIENT CHAIN TO STEEL
    -- IS DEPTH ONE. Under the recipe margin anchor every processing stage at
    -- least doubles the value it takes in, so a three-stage route (timber ->
    -- charcoal -> blooms -> steel) priced ancient steel at 113 against the
    -- industrial band's 14, and the two bands could not share a price table.
    -- Ben's call was ONE table and a shorter chain rather than banded prices:
    -- the Bloomery smelts ore and timber straight to steel (the timber is the
    -- charcoal, burned in place), so steel's cheapest ancient route is one step
    -- above raws and its price is set here. The Smithy (steel_from_blooms) is
    -- now the deeper alternate. Appended, never inserted - ids are indices.
    {
        name         = "steel_bloomery",
        display_name = "Bloomery Furnace",
        era          = "ancient",
        group        = "Steel Mill", -- BL-1641: the product building
        inputs       = { iron_ore = 2.0, timber = 1.5 },
        outputs      = { steel = 1.0 },
        centre_proximity_radius = 6, -- the heavy processor class, as the steel recipe
    },

    -- =====================================================================
    -- BL-1422 (MILITARY.md § Land — equipment, refit and manpower; Ben,
    -- 2026-10-27): THE KIT GOODS, BY KIND. "Six goods, by kind, not by
    -- generation: small arms, armoured vehicles, artillery pieces, guided
    -- weapons and drones, with the existing computers." Computers already
    -- has its Computer Works; these five are the Arms Works, one recipe each,
    -- APPENDED (a recipe's id is its index and is stored in every building).
    --
    -- The inputs are docs/research/MILITARY_KIT.md § 3's proposal: small arms
    -- and artillery pieces from steel + machinery, armoured vehicles from steel
    -- + machinery + alloys, guided weapons from computers + ordnance, drones
    -- from computers + alloys. Same depth tier as ordnance (id 27) and the
    -- same qualified share, so they are a growth-track object, not a tick-one
    -- build. Industrial band: the kit is 1960 and later.
    --
    -- PRICES ARE DERIVED (world_gen.lua base_price): what each route needs
    -- under the recipe margin anchor (PRODUCTION.md; tools/verify/recipe_margin).
    -- Nothing in generation asks for them until a kit item is researched and a
    -- unit draws it, so generation charters no Arms Works on its own.
    {
        name         = "small_arms",
        display_name = "Small Arms Works",
        era          = "industrial",
        group        = "Small Arms Works", -- BL-1641: the product building
        inputs       = { steel = 0.5, machinery = 0.25 },
        outputs      = { small_arms = 0.5 },
        qualified_workforce = 0.25,
    },
    {
        name         = "armoured_vehicles",
        display_name = "Armoured Vehicle Works",
        era          = "industrial",
        group        = "Armoured Vehicle Works", -- BL-1641: the product building
        inputs       = { steel = 1.0, machinery = 0.5, alloys = 0.5 },
        outputs      = { armoured_vehicles = 0.5 },
        qualified_workforce = 0.25,
    },
    {
        name         = "artillery_pieces",
        display_name = "Artillery Works",
        era          = "industrial",
        group        = "Artillery Works", -- BL-1641: the product building
        inputs       = { steel = 1.0, machinery = 0.5 },
        outputs      = { artillery_pieces = 0.5 },
        qualified_workforce = 0.25,
    },
    {
        name         = "guided_weapons",
        display_name = "Guided Weapons Works",
        era          = "industrial",
        group        = "Guided Weapons Works", -- BL-1641: the product building
        inputs       = { computers = 0.5, ordnance = 0.25 },
        outputs      = { guided_weapons = 0.5 },
        qualified_workforce = 0.25,
    },
    {
        name         = "drones",
        display_name = "Drone Works",
        era          = "industrial",
        group        = "Drone Works", -- BL-1641: the product building
        inputs       = { computers = 0.5, alloys = 0.25 },
        outputs      = { drones = 0.5 },
        qualified_workforce = 0.25,
    },
    -- BL-1436 (Ben, 2026-11-03, kit tree form ruling 6): THE SIXTH KIT GOOD,
    -- airframes - every manned aircraft's hull (a drone's airframe is drones').
    -- From alloys, machinery and computers (MILITARY_KIT.md § 8.5, Q6 A).
    -- APPENDED, as the five before it; same Arms Works group and tier.
    {
        name         = "airframes",
        display_name = "Airframe Works",
        era          = "industrial",
        group        = "Airframe Works", -- BL-1641: the product building
        inputs       = { alloys = 0.5, machinery = 0.25, computers = 0.25 },
        outputs      = { airframes = 0.5 },
        qualified_workforce = 0.25,
    },

    -- WIND (Ben, 2026-11-05; PRODUCTION.md § Wind): a power building that burns no
    -- fuel. Appended here and not beside the plants, because a recipe's id is its
    -- index and that id is stored in every processing building.
    --
    -- Its output is sized so it earns between the two fuel routes, not above them: at
    -- power's base price of 2.60, 2.0 power is 5.20 a batch with nothing to buy,
    -- against the oil plant's 5.60 and the coal plant's 4.80 after fuel. Lower output
    -- is the price of no fuel bill, and it clears the fixed cost at the floor
    -- (recipe_margin M2 needs 1.78 or more). Re-derive it if a base price moves.
    --
    -- `research_opened` keeps it off the list generation walks, so the seeder never
    -- sees it and no nation opens with one. Opened by Wind Power (DG-PR-EN-W).
    {
        name         = "wind_turbine",
        display_name = "Wind Turbine",
        era          = "industrial",
        group        = "Power Plant", -- BL-1641: the product building
        variant_of   = "oil_power_plant", -- BL-1641: same product, other raws, both ways
        outputs      = { power = 2.0 },
        research_opened = true,
    },
    -- BL-1527 (MILITARY.md § Sea, Ben 2026-11-05): THE SEVENTH KIT GOOD, ship hulls -
    -- what every later ship hull item draws. From steel, alloys and machinery.
    -- APPENDED, as the six before it, after main's wind turbine (the naval merge: a recipe's
    -- id is its index, and the turbine was on main first); same Arms Works group and tier.
    {
        name         = "ship_hulls",
        display_name = "Hull Works",
        era          = "industrial",
        group        = "Hull Works", -- BL-1641: the product building
        inputs       = { steel = 0.5, alloys = 0.25, machinery = 0.25 },
        outputs      = { ship_hulls = 0.5 },
        qualified_workforce = 0.25,
    },
    -- ===== ERA GOODS, the Digitisation age (Ben, 2026-12-12; BL-1891 INTERNET_BATTERIES_SOLAR) =====
    -- RESOURCES.md § Era goods; PRODUCTION.md § Era goods' buildings and methods. Appended:
    -- a recipe's id is its index and is stored in every processing building.
    --
    -- BATTERIES. Lead-acid cells are open in 1960 and feed one narrow use, the Appliance
    -- Line. Lithium-ion (Energy Security) is the Battery Works' upgrade and opens the
    -- battery-electric drone. Qualification tags (the ladder branch maps them):
    -- the precision tier, qualified_workforce 0.35.
    {
        name         = "batteries",
        display_name = "Lead-Acid Cells",
        era          = "industrial",
        group        = "Battery Works",
        inputs       = { refined_copper = 0.5, steel = 0.5 },
        outputs      = { batteries = 1.0 },
        qualified_workforce = 0.25,
    },
    {
        name         = "batteries_lithium",
        display_name = "Lithium-Ion Cells",
        era          = "industrial",
        group        = "Battery Works",
        variant_of   = "batteries", -- level with lead-acid: chain_depth R8b
        inputs       = { ree_alloy = 0.5, refined_copper = 0.5, refined_fuel = 0.25 },
        outputs      = { batteries = 2.5 },
        qualified_workforce = 0.35,
        research_opened = true, -- Energy Security (DG-PR-EN-M)
    },
    -- The Appliance Line: lead-acid's narrow use, open from the start. Radios, torches and
    -- appliances in the household's consumer goods.
    {
        name         = "consumer_goods_appliances",
        display_name = "Appliance Line",
        era          = "industrial",
        group        = "Consumer Goods Factory",
        -- A VARIANT, level with the root route, its basket costing the root's to the digit at
        -- chain_depth R2's reference prices (food 0.75 + steel 8 + batteries 0.25 = 9.00), so
        -- neither dominates. 1.1, not more: open from the start, it must not undercut the
        -- root route that prices consumer goods (building_price_rule.lua; k = 0.70 at base).
        variant_of   = "consumer_goods",
        inputs       = { food_rations = 0.75, steel = 1.0, batteries = 0.25 },
        outputs      = { consumer_goods = 1.1 },
    },
    -- SOLAR (Wind Power, DG-PR-EN-W): the Solar Panel Works, and the Solar Array, power with
    -- no fuel chain - panels as they wear and batteries as its night storage.
    {
        name         = "solar_panels",
        display_name = "Solar Panel Works",
        era          = "industrial",
        group        = "Solar Panel Works",
        inputs       = { silicon = 2.0, refined_copper = 0.5 },
        outputs      = { solar_panels = 1.0 },
        qualified_workforce = 0.35,
        research_opened = true,
    },
    {
        name         = "solar_array",
        display_name = "Solar Array",
        era          = "industrial",
        group        = "Power Plant",
        upgrade_of   = "wind_turbine",
        inputs       = { solar_panels = 0.05, batteries = 0.1 },
        outputs      = { power = 3.0 },
        research_opened = true,
    },
    -- Battery-electric drones (Energy Security): a better battery use.
    {
        name         = "drones_battery_electric",
        display_name = "Battery-Electric Drones",
        era          = "industrial",
        group        = "Drone Works",
        variant_of   = "drones", -- level: batteries are no deeper than computers
        inputs       = { computers = 0.5, alloys = 0.125, batteries = 0.25 },
        outputs      = { drones = 0.75 },
        qualified_workforce = 0.25,
        research_opened = true,
    },
    -- THE INTERNET (Packet Networks, DG-NE-MK-B): six computer-using methods, each the
    -- building's deepest method so far plus computers, for more output per batch.
    {
        name         = "steel_computerised",
        display_name = "Computerised Mill",
        era          = "industrial",
        group        = "Steel Mill",
        upgrade_of   = "steel_bessemer", -- one path (Ben, 2026-12-28): the Bessemer plus computers
        inputs       = { iron_ore = 1.5, coal = 0.5, machinery = 0.05, computers = 0.02 },
        outputs      = { steel = 1.25 },
        qualified_workforce = 0.2,
        centre_proximity_radius = 6,
        research_opened = true,
    },
    {
        name         = "refined_fuel_process_control",
        display_name = "Process-Controlled Refinery",
        era          = "industrial",
        group        = "Fuel Refinery",
        upgrade_of   = "refined_fuel",
        inputs       = { petroleum = 2.0, computers = 0.03 },
        outputs      = { refined_fuel = 1.25 },
        qualified_workforce = 0.1,
        research_opened = true,
    },
    {
        name         = "machinery_cnc",
        display_name = "CNC Machine Shop",
        era          = "industrial",
        group        = "Machine Works",
        upgrade_of   = "machinery", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { steel = 1.0, refined_copper = 1.0, computers = 0.1 },
        outputs      = { machinery = 1.3 },
        qualified_workforce = 0.3,
        research_opened = true,
    },
    {
        name         = "alloys_computer_aided",
        display_name = "Computer-Aided Alloying",
        era          = "industrial",
        group        = "Alloy Works",
        upgrade_of   = "alloys", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { steel = 1.0, ree_alloy = 1.0, computers = 0.1 },
        outputs      = { alloys = 1.3 },
        qualified_workforce = 0.3,
        research_opened = true,
    },
    {
        name         = "consumer_goods_computers",
        display_name = "Consumer Computers Line",
        era          = "industrial",
        group        = "Consumer Goods Factory",
        upgrade_of   = "consumer_goods_appliances", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { food_rations = 0.75, steel = 1.0, batteries = 0.25, computers = 0.15 },
        outputs      = { consumer_goods = 1.5 },
        qualified_workforce = 0.2,
        research_opened = true,
    },
    {
        name         = "medical_supplies_computational",
        display_name = "Computational Pharmacy",
        era          = "industrial",
        group        = "Pharmaceutical Lab",
        upgrade_of   = "medical_supplies", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { water = 1.0, agricultural_produce = 1.0, computers = 0.02 },
        outputs      = { medical_supplies = 1.3 },
        qualified_workforce = 0.35,
        research_opened = true,
    },
    -- ===== ERA GOODS, the Early Space age (Ben, 2026-12-12; BL-1892 INTELLIGENCE_APPLIED_AI) =====
    -- RESOURCES.md § Era goods; PRODUCTION.md § Era goods' buildings and methods. Appended.
    --
    -- THE DATA CENTRE (Data Centres, ES-PR-OA-A): intelligence from computers and grid power.
    -- Intelligence is a grid good (economy.grid_goods): never cargo, network-gated, capped.
    {
        name         = "intelligence",
        display_name = "Data Centre",
        era          = "industrial",
        group        = "Data Centre",
        inputs       = { computers = 0.25 },
        outputs      = { intelligence = 1.0 },
        qualified_workforce = 0.4,
        research_opened = true,
    },
    -- APPLIED AI (ES-PR-OA-B): fifteen methods, each its building's Internet or deepest open
    -- method plus intelligence 0.1, for 1.3 times the output. A building whose market has no
    -- intelligence on its shelf runs short, as on any input.
    {
        name         = "steel_ai",
        display_name = "AI-Run Mill",
        era          = "industrial",
        group        = "Steel Mill",
        upgrade_of   = "steel_computerised", -- one path (Ben, 2026-12-28): the Computerised Mill plus intelligence
        inputs       = { iron_ore = 1.5, coal = 0.5, machinery = 0.05, computers = 0.02, intelligence = 0.1 },
        outputs      = { steel = 1.625 },
        qualified_workforce = 0.3,
        research_opened = true,
        centre_proximity_radius = 6,
    },
    {
        name         = "refined_fuel_ai",
        display_name = "AI-Run Refinery",
        era          = "industrial",
        group        = "Fuel Refinery",
        upgrade_of   = "refined_fuel_process_control",
        inputs       = { petroleum = 2.0, computers = 0.03, intelligence = 0.1 },
        outputs      = { refined_fuel = 1.625 },
        qualified_workforce = 0.2,
        research_opened = true,
    },
    {
        name         = "machinery_ai",
        display_name = "AI-Run Machine Shop",
        era          = "industrial",
        group        = "Machine Works",
        upgrade_of   = "machinery_cnc",
        inputs       = { steel = 1.0, refined_copper = 1.0, computers = 0.1, intelligence = 0.1 },
        outputs      = { machinery = 1.69 },
        qualified_workforce = 0.4,
        research_opened = true,
    },
    {
        name         = "alloys_ai",
        display_name = "AI-Designed Alloying",
        era          = "industrial",
        group        = "Alloy Works",
        upgrade_of   = "alloys_computer_aided",
        inputs       = { steel = 1.0, ree_alloy = 1.0, computers = 0.1, intelligence = 0.1 },
        outputs      = { alloys = 1.69 },
        qualified_workforce = 0.4,
        research_opened = true,
    },
    {
        name         = "consumer_goods_ai",
        display_name = "AI-Run Consumer Line",
        era          = "industrial",
        group        = "Consumer Goods Factory",
        upgrade_of   = "consumer_goods_computers", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { food_rations = 0.75, steel = 1.0, batteries = 0.25, computers = 0.15, intelligence = 0.1 },
        outputs      = { consumer_goods = 1.95 },
        qualified_workforce = 0.3,
        research_opened = true,
    },
    {
        name         = "medical_supplies_ai",
        display_name = "AI Drug Discovery",
        era          = "industrial",
        group        = "Pharmaceutical Lab",
        upgrade_of   = "medical_supplies_computational", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { water = 1.0, agricultural_produce = 1.0, computers = 0.02, intelligence = 0.1 },
        outputs      = { medical_supplies = 1.69 },
        qualified_workforce = 0.45,
        research_opened = true,
    },
    {
        name         = "silicon_ai",
        display_name = "AI-Run Silicon Works",
        era          = "industrial",
        group        = "Silicon Works",
        upgrade_of   = "silicon",
        inputs       = { silica = 2.0, intelligence = 0.1 },
        outputs      = { silicon = 1.3 },
        qualified_workforce = 0.2,
        research_opened = true,
    },
    {
        name         = "refined_copper_ai",
        display_name = "AI-Run Copper Refinery",
        era          = "industrial",
        group        = "Copper Refinery",
        upgrade_of   = "refined_copper",
        inputs       = { copper_ore = 2.0, intelligence = 0.1 },
        outputs      = { refined_copper = 1.3 },
        qualified_workforce = 0.2,
        research_opened = true,
    },
    {
        name         = "ree_alloy_ai",
        display_name = "AI-Run Separation",
        era          = "industrial",
        group        = "Rare Earth Refinery",
        upgrade_of   = "ree_alloy",
        inputs       = { rare_earth_ore = 2.0, intelligence = 0.1 },
        outputs      = { ree_alloy = 1.3 },
        qualified_workforce = 0.2,
        research_opened = true,
    },
    {
        name         = "food_rations_ai",
        display_name = "AI-Run Food Processing",
        era          = "industrial",
        group        = "Food Processor",
        upgrade_of   = "food_rations", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { agricultural_produce = 2.0, intelligence = 0.1 },
        outputs      = { food_rations = 1.3 },
        qualified_workforce = 0.2,
        research_opened = true,
    },
    {
        name         = "clean_water_ai",
        display_name = "AI-Run Water Treatment",
        era          = "industrial",
        group        = "Water Treatment Plant",
        upgrade_of   = "clean_water",
        inputs       = { water = 2.0, intelligence = 0.1 },
        outputs      = { clean_water = 1.3 },
        qualified_workforce = 0.2,
        research_opened = true,
    },
    {
        name         = "ordnance_ai",
        display_name = "AI-Run Ordnance Line",
        era          = "industrial",
        group        = "Ordnance Works",
        upgrade_of   = "ordnance", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { steel = 0.5, machinery = 0.5, intelligence = 0.025 },
        outputs      = { ordnance = 0.65 },
        qualified_workforce = 0.35,
        research_opened = true,
    },
    {
        name         = "computers_ai",
        display_name = "AI-Designed Chips",
        era          = "industrial",
        group        = "Computer Works",
        upgrade_of   = "computers",
        inputs       = { silicon = 1.0, refined_copper = 1.0, ree_alloy = 0.5, intelligence = 0.1 },
        outputs      = { computers = 1.3 },
        qualified_workforce = 0.45,
        research_opened = true,
    },
    {
        name         = "spacecraft_components_ai",
        display_name = "AI-Designed Assembly",
        era          = "industrial",
        group        = "Spacecraft Assembly Plant",
        upgrade_of   = "spacecraft_components", -- the base's own inputs and one more good (Ben, 2026-12-28)
        inputs       = { alloys = 3.0, computers = 2.0, intelligence = 0.1 },
        outputs      = { spacecraft_components = 2.6 },
        qualified_workforce = 0.6,
        research_opened = true,
    },
    {
        name         = "batteries_ai",
        display_name = "AI-Designed Cells",
        era          = "industrial",
        group        = "Battery Works",
        upgrade_of   = "batteries_lithium",
        inputs       = { ree_alloy = 0.5, refined_copper = 0.5, refined_fuel = 0.25, intelligence = 0.1 },
        outputs      = { batteries = 3.25 },
        qualified_workforce = 0.45,
        research_opened = true,
    },
    -- ===== ERA GOODS, the late Early Space chain (Ben, 2026-12-12; BL-1893 LATE_EARLY_SPACE_CHAIN) =====
    -- RESOURCES.md § Era goods; PRODUCTION.md § Era goods' buildings and methods. Appended.
    -- One chain off the homeworld: each link pulls a different off-world raw. Every method is
    -- opened by research (an unlock_recipe row), so generation places none of them.
    --
    -- THE NEW PRODUCT BUILDINGS.
    {
        name         = "superconductors",
        display_name = "Superconductor Works",
        era          = "industrial",
        group        = "Superconductor Works",
        inputs       = { ree_alloy = 1.0, platinum_group_metals = 0.25 },
        outputs      = { superconductors = 1.0 },
        qualified_workforce = 0.4,
        research_opened = true, -- Superconductors (ES-PR-AP-A)
    },
    {
        name         = "helium_3",
        display_name = "Helium-3 Plant",
        era          = "industrial",
        group        = "Helium-3 Plant",
        -- Helium-3 is a by-product of regolith processing, not a deposit layer: the plant
        -- sieves twenty of regolith for one of helium-3 and keeps the iron as steel.
        inputs       = { regolith = 20.0 },
        outputs      = { helium_3 = 1.0, steel = 0.5 },
        qualified_workforce = 0.3,
        research_opened = true, -- Regolith Volatiles (ES-PR-AP-B1)
    },
    {
        name         = "nanomaterials",
        display_name = "Nanotube Works",
        era          = "industrial",
        group        = "Nanotube Works",
        -- Iron-nickel ore is the catalyst the tubes grow on.
        inputs       = { refined_fuel = 1.0, iron_nickel_ore = 0.5 },
        outputs      = { nanomaterials = 1.0 },
        qualified_workforce = 0.4,
        research_opened = true, -- Carbon Nanotubes (ES-PR-AP-C)
    },
    {
        name         = "quantum_processors",
        display_name = "Quantum Foundry",
        era          = "industrial",
        group        = "Quantum Foundry",
        inputs       = { orbital_crystals = 1.0, superconductors = 0.5, computers = 0.5 },
        outputs      = { quantum_processors = 1.0 },
        qualified_workforce = 0.5,
        research_opened = true, -- Quantum Computing (ES-PR-OA-C)
    },
    {
        name         = "fusion_cells",
        display_name = "Fusion Cell Works",
        era          = "industrial",
        group        = "Fusion Cell Works",
        inputs       = { helium_3 = 0.5, superconductors = 0.5 },
        outputs      = { fusion_cells = 1.0 },
        qualified_workforce = 0.5,
        research_opened = true, -- Helium-3 Fusion (ES-PR-AP-B)
    },
    -- THE METHODS OPENED ON EXISTING BUILDINGS.
    {
        name         = "computers_crystal_wafer",
        display_name = "Crystal-Wafer Computers",
        era          = "industrial",
        group        = "Computer Works",
        upgrade_of   = "computers_contact_grade", -- crystals read as raw to the depth test (station-made), so level with `computers`
        inputs       = { orbital_crystals = 0.25, silicon = 0.5, refined_copper = 1.0, ree_alloy = 0.5 },
        outputs      = { computers = 2.0 },
        qualified_workforce = 0.5,
        -- Industrial Robotics (DG-PR-PC-C), the node that fits the Microgravity factory that
        -- grows the crystals: the method is open wherever the crystals can be.
        research_opened = true,
    },
    {
        name         = "batteries_solid_state",
        display_name = "Solid-State Cells",
        era          = "industrial",
        group        = "Battery Works",
        upgrade_of   = "batteries_lithium",
        inputs       = { nanomaterials = 0.1, ree_alloy = 0.5, refined_copper = 0.5 },
        outputs      = { batteries = 5.0 },
        qualified_workforce = 0.4,
        research_opened = true, -- Solid-State Electrolytes (ES-PR-AP-C2)
    },
    {
        name         = "intelligence_quantum",
        display_name = "Quantum Data Centre",
        era          = "industrial",
        group        = "Data Centre",
        upgrade_of   = "intelligence",
        inputs       = { quantum_processors = 0.05, computers = 0.1 },
        outputs      = { intelligence = 3.0 },
        qualified_workforce = 0.5,
        research_opened = true, -- Quantum Computing (ES-PR-OA-C)
    },
    {
        name         = "solar_array_storage",
        display_name = "Storage Solar Array",
        era          = "industrial",
        group        = "Power Plant",
        upgrade_of   = "wind_turbine", -- level with `solar_array` (required depth 2), so it upgrades the turbine
        inputs       = { solar_panels = 0.05, batteries = 0.3 },
        outputs      = { power = 6.0 },
        research_opened = true, -- Solid-State Electrolytes (ES-PR-AP-C2)
    },
    {
        name         = "fusion_reactor",
        display_name = "Fusion Reactor",
        era          = "industrial",
        group        = "Power Plant",
        upgrade_of   = "coal_power_plant",
        inputs       = { fusion_cells = 0.05 },
        outputs      = { power = 12.0 },
        qualified_workforce = 0.5,
        research_opened = true, -- Helium-3 Fusion (ES-PR-AP-B)
    },
    {
        name         = "spacecraft_components_nano",
        display_name = "Nanocomposite Assembly",
        era          = "industrial",
        group        = "Spacecraft Assembly Plant",
        variant_of   = "spacecraft_components", -- nanomaterials sit at depth 2 like computers: level
        inputs       = { nanomaterials = 0.5, alloys = 1.0, computers = 2.0 },
        outputs      = { spacecraft_components = 3.0 },
        qualified_workforce = 0.55,
        research_opened = true, -- Carbon Nanotubes (ES-PR-AP-C)
    },

    -- BL-1894 (Ben, 2026-12-12; RESOURCES.md § Era goods): ANTIMATTER, the Era 3 placeholder.
    -- The recipe names a mechanic key no tree carries (`nation_has_mechanic` reads an unnamed
    -- key CLOSED), so no ground may place or run it until Era 3 has a node that does. It is
    -- not research_opened: no node names it, and the key is the lock. chain_depth exempts its
    -- good as a placeholder rather than an unwanted one.
    {
        name         = "antimatter",
        display_name = "Antimatter Works",
        era          = "industrial",
        group        = "Antimatter Works",
        inputs       = { fusion_cells = 4.0 },
        outputs      = { antimatter = 0.05 },
        qualified_workforce = 0.5,
        mechanic     = "antimatter_containment",
    },

    -- BL-1922 (Ben, 2026-12-15; TRADE.md § The rocket is a good): THE ROCKET WORKS. Opened by
    -- Rocketry's own mechanic key, so no ground places or runs one before its nation may
    -- launch. A batch is a tenth of a rocket: at full staff one works finishes about one every
    -- two months (Ben, 2026-12-25: "about 0.5 per month", its profit kept). The inputs are cut
    -- until a batch at base prices earns what the 0.4 batch did, so a rocket costs no more. Every Launchpad with room in its store buys it.
    {
        name         = "rockets",
        display_name = "Rocket Works",
        era          = "industrial",
        group        = "Rocket Works",
        inputs       = { spacecraft_components = 0.35, alloys = 0.35, machinery = 0.175, computers = 0.175 },
        outputs      = { rockets = 0.1 },
        qualified_workforce = 0.55,
        mechanic     = "space_dispatch",
    },

    -- BL-1867 (Ben, 2026-12-11; RESOURCES.md § Engines and automobiles): the industrial band's
    -- machine good, whose buyers are Mechanised extraction sites and the Automobile Works,
    -- and the car the top stratum buys.
    {
        name         = "engines",
        display_name = "Engine Works",
        era          = "industrial",
        group        = "Engine Works",
        inputs       = { steel = 1.0, machinery = 1.0, refined_copper = 1.0 },
        outputs      = { engines = 1.0 },
        qualified_workforce = 0.35,
    },
    {
        name         = "automobiles",
        display_name = "Automobile Works",
        era          = "industrial",
        group        = "Automobile Works",
        inputs       = { engines = 1.0, steel = 1.0, computers = 0.5 },
        outputs      = { automobiles = 1.0 },
        qualified_workforce = 0.45,
    },

    -- BL-1867 (Ben, 2026-12-11; PRODUCTION.md § Extraction methods): THE EXTRACTION METHODS.
    -- `extraction = true` marks a method of the extraction site, not a processing recipe: it
    -- authors no outputs (a site makes its tile's good), `inputs` are PER UNIT OF OUTPUT, and
    -- `output_multiplier` is the yield over the hand rate at full supply, on the same labour.
    -- The browse lists never hold one, so no Build door, seeder or scorer can read it as a
    -- works. A site storing no recipe runs the root; the root's own id is never stored.
    {
        name         = "extraction_hand",
        display_name = "Hand",
        group        = "Extraction Site",
        extraction   = true,
        output_multiplier = 1.0,
    },
    {
        name         = "extraction_tooled",
        display_name = "Tooled",
        era          = "ancient",
        group        = "Extraction Site",
        upgrade_of   = "extraction_hand",
        extraction   = true,
        output_multiplier = 1.5,
        inputs       = { tools = 0.002 },
    },
    {
        name         = "extraction_mechanised",
        display_name = "Mechanised",
        era          = "industrial",
        group        = "Extraction Site",
        upgrade_of   = "extraction_hand",
        extraction   = true,
        output_multiplier = 2.0,
        -- Set against the import price (MARKETS.md § An empty shelf imports, about 3x base): a step
        -- fed only by imports costs half of what it adds on coal, the cheapest fuel ore, at base.
        -- At 0.002 / 0.01 it cost more than it added on coal and iron, so no mine went first.
        -- Raised by 1.7 when a mine's output was halved (Ben, 2026-12-28), which keeps that half.
        inputs       = { engines = 0.0017, refined_fuel = 0.0068 },
        research_opened = true, -- Offshore Drilling (DG-PR-EX-A; Ben, 2026-12-15)
    },
}

print(string.format("[Lua] recipes.lua loaded  recipe_count=%d", #recipes))
