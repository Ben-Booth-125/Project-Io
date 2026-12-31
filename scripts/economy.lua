-- Project Io — economy.lua
-- Per-building-type economic constants and the global production thresholds for
-- the Layer 3 economy. Loaded at startup into the C++ recipe registry
-- (see src/world/recipe_registry.{hpp,cpp}).
--
-- Magnitudes are legible round defaults, iterated by playtest, not derived
-- (PRODUCTION.md / RESOURCES.md). They are deliberately easy to read in the
-- economy panel: a staffed mine moves ore in tens per tick, refined goods sell
-- for several times their inputs.

economy = {
    -- Two-threshold partial-run model for processing buildings, expressed as a
    -- fraction of a full run's input need that the corp pool must cover. A body
    -- WITH a market bypasses these entirely: the building runs a full batch,
    -- pool-first, auto-buying any shortfall (economy_system.cpp; PRODUCTION.md).
    -- The thresholds are the no-market fallback:
    --   pool coverage >= t_full          -> run full from the pool (self-sufficient)
    --   t_idle <= coverage < t_full      -> partial run, scaled to coverage
    --   coverage < t_idle                -> idle
    thresholds = {
        t_full = 1.0,
        t_idle = 0.2,
        -- BL-739: the idle-maintenance floor - the fraction of a building's
        -- maintenance constant charged even at workforce 0 or decommissioned.
        -- Was a hard-coded 0.30 (BL-049); measured at ~61% of the residual
        -- spawn deficit (material_floor, BL-635 diagnosis), trimmed to 0.15 on
        -- Ben's 2026-09-01 ruling. Non-zero deliberately: holding land is
        -- never free. The C++ default stays 0.30 so an unloaded registry runs
        -- the pre-BL-739 arithmetic.
        idle_maintenance_floor = 0.15,
    },

    -- BL-743 (Ben, 2026-09-01: "Yes to firm exit") — the insolvency wind-up.
    -- A corporation (never the player's) whose last N FILED quarters all
    -- closed below the floor is wound up: holdings demolished, pools and
    -- in-flight cargo dumped to market inventory (the conservation law),
    -- units disbanded, orders/quotes/battles cancelled, opinions dropped,
    -- the debt written off with the actor. Measured motivation: 57-59 of 89
    -- corps ended 30 years underwater and every one kept operating - exit is
    -- the market's own supply discipline. First-cut thresholds: three years
    -- of deep insolvency; the sweep battery owns tuning them.
    firm_exit = {
        balance_floor        = -666.666667,
        consecutive_quarters = 36, -- months (BL-1642: three years, was 12 quarters)
    },

    -- THE TICK IS A MONTH (Ben, 2026-11-11; BL-1642). Every per-tick figure in this
    -- file is authored PER MONTH, at a third of the per-quarter value it carried when
    -- the tick was a quarter, so a year's totals are unchanged; every count of ticks
    -- is a count of months (three times the old count). A comment below that still
    -- reasons in quarters reasons about the old figure, now restated per month.
    --
    -- Per building_type constants.
    --   base_rate   — extraction: output units per tick at richness 1, workforce 1.
    --                 processing: recipe batches per tick at workforce 1.
    --   maintenance — flat per-tick upkeep charged to the owning corp.
    --   base_wage   — wage per unit workforce per tick (wage = workforce * base_wage).
    --   build_cost  — one-off construction cost (used by the Layer 4 build UI).
    --   build_duration_days — DAYS the building spends under construction at full
    --                 supply before it produces anything (0 = instant). Construction
    --                 is measured in days (Ben, 2026-10-24; PRODUCTION.md): a building
    --                 finishes between quarters; 180 days = two quarters. Every type
    --                 scales together, anchored on a 120-day extraction site (Ben,
    --                 2026-11-05): time is not the opening's brake.
    -- MATERIAL COSTS: re-enabled 2026-07-06 (BL-095-lite). BL-044 originally gated
    -- these against the corp's own pool on the body (construction.cpp), which
    -- deadlocked a fresh start — a corp's steel surplus auto-sells each tick
    -- (market_clearing.cpp), so the pool never held enough to build. Construction
    -- now buys the material cost from the tile's local MARKET at its prevailing
    -- price, folded into the credit debit — the resource line is what the cash
    -- buys, not a pool gate. A depletable market stockpile (the fuller BL-095
    -- gate/charge model) is still open; this is the quick, playable interim.
    -- BUILD DURATION added 2026-07-06 (playtest patch): a headless spree check
    -- found the player could place a dozen-plus buildings in one instant burst
    -- with zero ticks elapsed — construction had no time cost at all, letting
    -- the small chartered-company layer outpace the automated population/
    -- substrate economy it's supposed to sit on top of (GENERATION_STRATEGY.md).
    -- BL-166 / BL-168: Hydroponics Bay and Fishing Wharf are the same generic
    -- processing_facility / extraction_site types as every other named building
    -- (Farm, Smelter, ...) — distinguished by recipe/target, not a new
    -- building_type — so they share the economics entries below rather than
    -- carrying their own. Placement (not economics) is what sets them apart
    -- (placement_rules.cpp): Hydroponics Bay only where the Farm's deposit was
    -- NOT seeded; Fishing Wharf only on a coastal tile.
    buildings = {
        extraction_site = {
            -- BL-436 calibration (2026-08-16). base_rate carries the SCALE of the
            -- economy; richness_reference below carries the RATIO to processing.
            -- Normalising richness fixed a 133:1 extraction:processing ratio but
            -- also cut absolute income ~53x, and the cost side (maintenance 5,
            -- wage 8, build_cost 100, starting capital) was tuned against the old
            -- inflated income — so every AI corp went bankrupt. Both producer
            -- base_rates scale x10 TOGETHER, restoring a workable scale without
            -- reopening the ratio: 200:80 is the same 2.5:1 as 20:8.
            --
            -- BL-744 (Ben, 2026-09-02, the recipe margin anchor): both producer
            -- base_rates DOUBLE together (40:16 is still 2.5:1), and extraction's
            -- fixed costs come down so the floor half of the anchor holds - at
            -- the price floor a site at typical staffing must still pay its
            -- wages and maintenance (PRODUCTION.md § The recipe margin anchor,
            -- M2). Ben's chosen lever was the fixed costs, not the raw prices:
            -- maintenance 5 -> 2, wage 8 -> 4. The rate doubling is what makes
            -- those numbers clear stone at 1.0 (5 x price at the floor against
            -- 4.5 of costs) without touching a raw price; it also halves the
            -- wage per unit. tools/verify/recipe_margin R3/R4 are the check.
            base_rate   = 6.666667, -- a month; halved so a nation needs more mines (Ben, 2026-12-28; was 13.333333)
            maintenance = 0.077778, -- /3 per month (was 2.0 a quarter, BL-1642)
            base_wage   = 0.155555, -- /3 per month (was 4.0 a quarter, BL-1642)
            build_cost  = 236.51,
            build_duration_days = 120,
            resource_costs = { steel = 7.0 }, -- was 20 (Ben, 2026-12-22: a third)
            -- A mine costs 265 at base prices, its steel included (Ben, 2026-12-28; was 200). A camp is
            -- 105-190, its basket included, and pays back in six years like the rest (Ben, 2026-12-24)
            -- (tools/session/building_price_rule.lua).
            credit_overrides = {
                stone = 104.22, -- a camp: 106
                timber = 174.33, -- a camp: 175
                sand = 104.56, -- a camp: 106
                clay = 129.56, -- a camp: 131
                peat = 129.90, -- a camp: 131
                hides = 185.81, -- a camp: 188
                fibre = 142.40, -- a camp: 144
            },

            -- BL-436: how a deposit's richness becomes an extraction RATE.
            --
            -- base_rate has always documented itself as "units/tick AT RICHNESS 1",
            -- but tile deposits are generated as QUANTITIES — measured mean 53.3,
            -- max 72,321 — and were multiplied in raw. A mine therefore ran at
            -- ~1067 units/tick against a processing facility's flat 8: a 133:1
            -- structural gap that no price or wage could offset, and the reason
            -- refining could not pay (tier_margin R6).
            --
            -- `reference` is the MEASURED mean richness, so a typical deposit lands
            -- at ~1.0 and a mine runs at roughly its authored base_rate. The band
            -- keeps a spectacular tile worth ~2x a poor one rather than ~200x.
            --
            -- The design statement: richness decides how LONG a deposit lasts, not
            -- how fast you can pull it out. Reserve still scales with raw richness
            -- (resource_remaining, seeded at generation), so a rich tile is still
            -- worth far more over its life — it simply cannot also run a thousand
            -- times faster. Set richness_reference = 0 to restore raw behaviour.
            -- ENABLED 2026-08-17 (BL-436, Ben's call), after sitting at 0 since
            -- 2026-08-16.
            --
            -- 24.9 is the measured MEDIAN deposit richness, not the mean. The
            -- promise above — "a typical tile lands at ~1.0" — is what this value
            -- has to deliver, and the mean does not deliver it: the distribution
            -- runs to 72,321, so its mean (53.34) sits at the 78th percentile.
            -- Referenced against the mean, the median tile ran at 0.47 and 18% of
            -- deposits clamped flat at the richness_min floor, halving raw supply
            -- across the whole map. Measured: tier_margin R6b prints the
            -- percentiles (p10 10.58 / p25 15.76 / MEDIAN 24.92 / p75 45.09 /
            -- p90 98.34 / p99 360.91) so this number can be re-derived rather
            -- than trusted.
            --
            -- The reason it was off is recorded rather than deleted, because the
            -- reason turned out to be wrong. The old note read: "every AI corp goes
            -- bankrupt with it on ... a scale sweep showed raising extraction income
            -- makes the collapse WORSE, because corps spend it on processors that
            -- lose more per tick at higher scale". That mechanism could not happen.
            -- The AI had no processing_facility build candidate at all until BL-439
            -- (2026-08-17), so no corp could spend income on a processor at any
            -- scale, and the sweep's causal chain had no link in the middle
            -- (NR-265/NR-266). Whatever it measured, it was not that.
            --
            -- Set to 0 to restore raw pre-BL-436 behaviour.
            richness_reference = 24.9,
            richness_min       = 0.25,
            richness_max       = 2.0,

            -- BL-590 (2026-08-24): per-named-building material overrides, keyed
            -- by TARGET resource — an ancient extraction site is a wooden dig
            -- shed or a quarry frame, not a steel-reinforced structure, so the
            -- five ancient-only targets override the type's steel=20 default.
            -- Absent target = the default above; every space-sourced/industrial
            -- target (iron_ore, coal, ...) is UNCHANGED, deliberately — the
            -- anachronism BL-590 exists to fix is the ANCIENT arc's, and an
            -- industrial mine genuinely does need steel reinforcement.
            material_overrides = {
                stone  = { timber = 12.0 },              -- a timber-framed quarry
                timber = { stone  = 6.0  },               -- an axe-and-saw camp needs a whetstone, not a shed
                sand   = { timber = 10.0 },
                clay   = { timber = 10.0 },
                peat   = { timber = 8.0  },
                -- BL-586 slice 2 (2026-08-24): hides and fibre join the same
                -- ancient-arc override, a fenced pasture/hunting camp and a
                -- marsh/grass field camp respectively, both timber-framed
                -- like the rest of this table rather than the type's steel
                -- default.
                hides  = { timber = 10.0 },
                fibre  = { timber = 8.0  },
            },
        },
        processing_facility = {
            -- BL-744 (Ben, 2026-09-02): base_rate 8 -> 16 (ruled), halving the
            -- wage per batch to 0.75 so it stops eating the whole authored
            -- margin; maintenance 10 -> 2 on the same lever Ben chose for
            -- extraction (NR-779) - at 10 the floor half of the anchor was
            -- pricing every cheap good off the factory's lights rather than its
            -- inputs (clean_water 3 -> 11.9 with it, 7.6 without). The
            -- 2026-09-01 ledger named maintenance as 80% of every credit
            -- leaving the field. recipe_margin R1/R2 are the check.
            base_rate   = 5.333333, -- /3 per month (was 16.0 a quarter, BL-1642)
            maintenance = 0.077778, -- /3 per month (was 2.0 a quarter, BL-1642)
            base_wage   = 0.466667, -- /3 per month (was 12.0 a quarter, BL-1642)
            build_cost  = 185.42,
            build_duration_days = 180,
            resource_costs = { steel = 8.0 }, -- was 25 (Ben, 2026-12-22: a third)
            -- THE BUILDING'S OWN CREDITS (Ben, 2026-11-25; PRODUCTION.md § What a building
            -- costs and earns): each product building's flat credits, so its whole bill (these
            -- plus the steel above at base) is the cost the rule gives it. Derived by
            -- tools/session/building_price_rule.lua, every recipe of a building at its anchor
            -- route's figure. An ancient recipe keeps the type's build_cost.
            credit_overrides = {
                steel = 469.58, -- Steel Mill: 485
                refined_fuel = 389.58, -- Fuel Refinery: 405
                food_rations = 334.58, -- Food Processor: 350
                hydroponics_bay = 179.58, -- Hydroponics Bay: 195
                steel_from_iron_nickel = 469.58, -- Steel Mill: 485
                propellant_atmospheric = 1184.58, -- Propellant Plant: 1200
                propellant_electrolysis = 1184.58, -- Propellant Plant: 1200
                silicon = 229.58, -- Silicon Works: 245
                refined_copper = 334.58, -- Copper Refinery: 350
                ree_alloy = 654.58, -- Rare Earth Refinery: 670
                machinery = 1184.58, -- Machine Works: 1200
                alloys = 1184.58, -- Alloy Works: 1200
                computers = 1084.58, -- Computer Works: 1100
                spacecraft_components = 2484.58, -- Spacecraft Assembly Plant: 2500
                clean_water = 179.58, -- Water Treatment Plant: 195
                consumer_goods = 1184.58, -- Consumer Goods Factory: 1200
                medical_supplies = 439.58, -- Pharmaceutical Lab: 455
                spacecraft_components_heavy = 2484.58, -- Spacecraft Assembly Plant: 2500
                computers_contact_grade = 1084.58, -- Computer Works: 1100
                steel_from_regolith = 469.58, -- Steel Mill: 485
                ordnance = 2484.58, -- Ordnance Works: 2500
                oil_power_plant = 209.58, -- Power Plant: 225
                coal_power_plant = 209.58, -- Power Plant: 225
                small_arms = 2484.58, -- Small Arms Works: 2500
                armoured_vehicles = 2484.58, -- Armoured Vehicle Works: 2500
                artillery_pieces = 2484.58, -- Artillery Works: 2500
                guided_weapons = 2484.58, -- Guided Weapons Works: 2500
                drones = 2484.58, -- Drone Works: 2500
                airframes = 2484.58, -- Airframe Works: 2500
                -- BL-1891 (Ben, 2026-12-12): the era goods' buildings, and each new method at
                -- its building's figure.
                batteries = 803.58, -- Battery Works: 819
                batteries_lithium = 803.58, -- Battery Works: 819
                solar_panels = 1184.58, -- Solar Panel Works: 1200
                consumer_goods_appliances = 1184.58, -- Consumer Goods Factory: 1200
                consumer_goods_computers = 1184.58, -- Consumer Goods Factory: 1200
                solar_array = 209.58, -- Power Plant: 225
                drones_battery_electric = 2484.58, -- Drone Works: 2500
                steel_computerised = 469.58, -- Steel Mill: 485
                refined_fuel_process_control = 389.58, -- Fuel Refinery: 405
                machinery_cnc = 1184.58, -- Machine Works: 1200
                alloys_computer_aided = 1184.58, -- Alloy Works: 1200
                medical_supplies_computational = 439.58, -- Pharmaceutical Lab: 455
                -- BL-1892 (Ben, 2026-12-12): the Data Centre, and each Applied AI method at its
                -- building's figure.
                intelligence = 1184.58, -- Data Centre: 1200
                steel_ai = 469.58, -- Steel Mill: 485
                refined_fuel_ai = 389.58, -- Fuel Refinery: 405
                machinery_ai = 1184.58, -- Machine Works: 1200
                alloys_ai = 1184.58, -- Alloy Works: 1200
                consumer_goods_ai = 1184.58, -- Consumer Goods Factory: 1200
                medical_supplies_ai = 439.58, -- Pharmaceutical Lab: 455
                silicon_ai = 229.58, -- Silicon Works: 245
                refined_copper_ai = 334.58, -- Copper Refinery: 350
                ree_alloy_ai = 654.58, -- Rare Earth Refinery: 670
                food_rations_ai = 334.58, -- Food Processor: 350
                clean_water_ai = 179.58, -- Water Treatment Plant: 195
                ordnance_ai = 2484.58, -- Ordnance Works: 2500
                computers_ai = 1084.58, -- Computer Works: 1100
                spacecraft_components_ai = 2484.58, -- Spacecraft Assembly Plant: 2500
                batteries_ai = 803.58, -- Battery Works: 819
                -- BL-1893 (Ben, 2026-12-12): the late chain's buildings, and each new method at
                -- its building's figure.
                superconductors = 1184.58, -- Superconductor Works: 1200
                helium_3 = 1253.58, -- Helium-3 Plant: 1269
                nanomaterials = 1184.58, -- Nanotube Works: 1200
                quantum_processors = 1184.58, -- Quantum Foundry: 1200
                fusion_cells = 1184.58, -- Fusion Cell Works: 1200
                computers_crystal_wafer = 1084.58, -- Computer Works: 1100
                batteries_solid_state = 803.58, -- Battery Works: 819
                intelligence_quantum = 1184.58, -- Data Centre: 1200
                solar_array_storage = 209.58, -- Power Plant: 225
                fusion_reactor = 209.58, -- Power Plant: 225
                spacecraft_components_nano = 2484.58, -- Spacecraft Assembly Plant: 2500
                antimatter = 1184.58, -- Antimatter Works: 1200 (BL-1894, the placeholder)
                rockets = 2484.58, -- Rocket Works: 2500 (BL-1922)
                engines = 1184.58, -- Engine Works: 1200 (BL-1867)
                automobiles = 1184.58, -- Automobile Works: 1200 (BL-1867)
                wind_turbine = 209.58, -- Power Plant: 225
                ship_hulls = 2484.58, -- Hull Works: 2500
            },

            -- BL-590 (2026-08-24): keyed by RECIPE — every industrial recipe is
            -- unchanged (still steel=25.0, the default above); the ancient
            -- roster's thirteen recipes each get a basket from goods the
            -- ancient arc actually makes. Grouped by what the building IS:
            material_overrides = {
                -- Fuel Production — a simple kiln, mostly timber.
                charcoal            = { timber = 10.0 },              -- Charcoal Burner
                peat_charcoal       = { timber = 6.0, stone = 3.0 },   -- Peat Kiln
                charcoal_from_kiln  = { timber = 8.0, stone = 4.0 },   -- Coking Kiln (BL-587)

                -- Metal Foundry — a masonry hearth, so stone-heavy. The Smithy's
                -- two recipes (steel/ordnance) share the SAME physical building
                -- (recipes.lua's own comment), so they carry the same basket.
                iron_blooms          = { stone = 15.0, timber = 5.0 }, -- Bloomery
                steel_from_blooms    = { stone = 15.0, timber = 5.0 }, -- Smithy (steel)
                ordnance_from_blooms = { stone = 15.0, timber = 5.0 }, -- Smithy (ordnance)
                toolmaker            = { stone = 12.0, timber = 10.0 }, -- Toolmaker (BL-586, deepest chain)

                -- Artisan Goods / Construction Materials — a clay-fired or
                -- timber workshop, cheap and light.
                trade_goods    = { clay = 8.0, timber = 4.0 },  -- Potter & Weaver
                glass          = { sand = 8.0, timber = 4.0 },  -- Glassworks
                ceramics_kiln  = { clay = 8.0, timber = 4.0 },  -- Potter's Kiln (BL-586)
                stonemason     = { timber = 8.0 },              -- Stonemason (BL-586)
                sawmill        = { stone = 6.0, timber = 4.0 }, -- Sawmill (BL-586) — cannot cost only its own output
                tannery        = { timber = 8.0, stone = 4.0 }, -- Tannery (BL-586 slice 2) — a timber-framed shed with stone-lined vats
                weaver         = { timber = 10.0 },             -- Weaver (BL-586 slice 2) — a simple loom shed

                -- Advanced Fabrication — the Shipwright is the roster's
                -- heaviest ancient facility (a slipway and yard), so it
                -- carries the biggest basket in this table even before
                -- BL-590's steel default would have.
                shipwright     = { timber = 14.0, stone = 6.0 }, -- Shipwright (BL-586 slice 2)

                -- Food Processing — a millstone needs stone.
                food_rations_milled = { stone = 10.0, timber = 4.0 }, -- Miller
            },
        },
        port = {
            base_rate   = 0.0,
            maintenance = 0.933333, -- /3 per month (was 8.0 a quarter, BL-1642)
            base_wage   = 0.233333, -- /3 per month (was 6.0 a quarter, BL-1642)
            build_cost  = 586.51,
            build_duration_days = 120,
            resource_costs = { steel = 7.0 }, -- was 20 (Ben, 2026-12-22: a third)
        },
        -- BL-433: the one building type that is unambiguously not ancient. Tagged
        -- `industrial` so a campaign opened at 0 CE never offers it — the roster is
        -- what the Build door reads, and an anachronism there reads as a bug in the
        -- product rather than as a parked feature. Every other type below is shared
        -- by both arcs and stays untagged (= "any").
        launchpad = {
            era         = "industrial",
            base_rate   = 0.0,
            maintenance = 4.083333, -- /3 per month (was 20.0 a quarter, BL-1642)
            base_wage   = 0.583333, -- /3 per month (was 15.0 a quarter, BL-1642)
            build_cost  = 2432.90,
            build_duration_days = 360,
            resource_costs = { steel = 17.0, refined_fuel = 20.0 }, -- was 50 (Ben, 2026-12-22: a third)
        },
        -- BL-1255 (LOGISTICS.md § 4c; PRODUCTION.md § Infrastructure buildings): the
        -- Railway Station — where goods board and leave the rail network. The port's
        -- shape on land: produces nothing, staffs at zero, a build cost and upkeep.
        -- Placement: a city tile touching track (placement_rules). State industry in
        -- a major. Industrial: rail does not exist in an ancient campaign.
        railway_station = {
            era         = "industrial",
            base_rate   = 0.0,
            maintenance = 0.525, -- /3 per month (was 6.0 a quarter, BL-1642)
            base_wage   = 0,
            build_cost  = 290.37,
            build_duration_days = 120,
            resource_costs = { steel = 5.0 }, -- was 15 (Ben, 2026-12-22: a third)
            requires_centre = true, -- a city tile; touching track is checked at the door
        },
        -- BL-149: Inland Logistics Hub — a land-mode convoy consolidator. Produces
        -- nothing (base_rate 0, like the port); its value is the logistics-node discount
        -- its tile confers on intra-body hauls that pass through it (see logistics.node_discount).
        -- Cheaper than a launchpad but dearer than a port, reflecting its network reach.
        inland_logistics_hub = {
            base_rate   = 0.0,
            maintenance = 0.466667, -- /3 per month (was 12.0 a quarter, BL-1642)
            base_wage   = 0.311111, -- /3 per month (was 8.0 a quarter, BL-1642)
            build_cost  = 134.58,
            build_duration_days = 180,
            resource_costs = { steel = 8.0 }, -- 25 (was 30): at 30 the steel alone topped the Depot's 150 (BL-1751); was 25 (Ben, 2026-12-22: a third)
        },
        -- BL-325 S1: Military Base — the unit muster building. Produces nothing
        -- (base_rate 0, staffs at zero like the port/hub); its value is where
        -- units are raised (hire moves onto it in BL-325 S2). Deliberately NOT a
        -- supply anchor: military reach IS the economic reach field (ruling 3),
        -- so a base extends nothing. Dearer than a hub (a garrison installation,
        -- not a waypoint), cheaper than a launchpad.
        -- BL-1463 (MILITARY.md § Recruits, Ben 2026-10-30): BASES CARRY NO UPKEEP. No
        -- maintenance and no wage of their own (was 15 / 10, airbase 20 / 10): the cost
        -- of a force is its units' upkeep and the people it takes.
        military_base = {
            base_rate   = 0.0,
            maintenance = 0,
            base_wage   = 0,
            build_cost  = 576.88,
            build_duration_days = 240,
            resource_costs = { steel = 12.0 }, -- was 35 (Ben, 2026-12-22: a third)
        },
        -- BL-1449 (MILITARY.md § Air, Ben 2026-10-28): Airbase — the one door an
        -- air wing is hired at, built on a nation's own ground as a military base
        -- is. Produces nothing, staffs at zero, no supply anchor. A first cut priced
        -- above the military base: a runway and hangars are more steel and more
        -- upkeep than a garrison.
        airbase = {
            base_rate   = 0.0,
            maintenance = 0, -- BL-1463: bases carry no upkeep (above)
            base_wage   = 0,
            build_cost  = 967.26,
            build_duration_days = 240,
            resource_costs = { steel = 17.0 }, -- was 50 (Ben, 2026-12-22: a third)
        },
        -- BL-1426 (MILITARY.md § Fortifications): Bunker - concrete on a tile. The
        -- owner's units defending its tile gain defence and hardness (the round's
        -- `bunker_*` params, campaign_battle.hpp), scaled by its condition, which
        -- artillery and strategic bombing wear down and the one repair pass mends.
        -- Produces nothing, staffs at zero. A first cut priced well under the
        -- military base: stone and a little steel, a short build, small upkeep.
        bunker = {
            base_rate   = 0.0,
            maintenance = 0.35, -- /3 per month (was 5.0 a quarter, BL-1642)
            base_wage   = 0,
            build_cost  = 191.98,
            build_duration_days = 60,
            resource_costs = { stone = 20.0, steel = 3.0 }, -- was 8 (Ben, 2026-12-22: a third)
        },
        -- BL-332: Research Institute — the dedicated tech-progress building.
        -- Same passive shape as military_base (base_rate 0, staffs at zero);
        -- its output is research points, each quarter, into the owning corp's
        -- home nation's pool (economy.research below, BL-1273), not a
        -- resource_type good. Priced like military_base — a garrison-grade
        -- installation, not a waypoint.
        research_institute = {
            base_rate   = 0.0,
            maintenance = 1.205556, -- /3 per month (was 15.0 a quarter, BL-1642)
            base_wage   = 0.388889, -- /3 per month (was 10.0 a quarter, BL-1642)
            build_cost  = 776.88,
            build_duration_days = 240,
            resource_costs = { steel = 12.0 }, -- was 35 (Ben, 2026-12-22: a third)
        },
        -- BL-1585 (SPACE_ASSETS.md § Astronauts): Astronaut Training Centre —
        -- turns its staffed workforce into astronauts each quarter, into its
        -- owner's pool up to a cap (the rate and cap are station_params'
        -- astronauts_per_centre / astronaut_cap_per_centre, stations.hpp).
        -- Produces no good. Staffed at construction like the research institute
        -- (construction_initial_workforce), counted only while staffed. A modest
        -- first cut priced as the institute: a campus and a centrifuge, not a
        -- launch site. Industrial: no astronaut exists in an ancient campaign.
        astronaut_training_centre = {
            era         = "industrial",
            base_rate   = 0.0,
            maintenance = 1.905556, -- /3 per month (was 15.0 a quarter, BL-1642)
            base_wage   = 0.388889, -- /3 per month (was 10.0 a quarter, BL-1642)
            build_cost  = 1176.88,
            build_duration_days = 240,
            resource_costs = { steel = 12.0 }, -- was 35 (Ben, 2026-12-22: a third)
        },
        -- BL-1599 (SPACE_FLEETS.md § Bombardment and fire at orbit): Orbital
        -- Defence Battery — fires each day at hostile units in its body's low
        -- orbit (its fire is space_battle_params' battery_firepower, scaled by
        -- its condition; space_bombard.hpp). Produces nothing and staffs at
        -- zero, as the bunker. Opened by the Early Space tree's Orbital Defence
        -- Battery mechanic. First cut priced above the bunker: a gun and its
        -- magazine; its maintenance stands in for the munitions it fires.
        orbital_defence_battery = {
            era         = "industrial",
            base_rate   = 0.0,
            maintenance = 7, -- /3 per month (was 20.0 a quarter, BL-1642)
            base_wage   = 0,
            build_cost  = 3961.82,
            build_duration_days = 240,
            resource_costs = { steel = 10.0, ordnance = 10.0 }, -- was 30 (Ben, 2026-12-22: a third)
        },
        -- BL-1643 (MILITARY.md § Missiles, Ben 2026-11-11): Missile Silo — the
        -- long-range launcher on the nation's own ground. Fires long-range and
        -- tactical nuclear missiles from the nation's magazine at 90 tiles, only
        -- while its condition stands above half (missile_params, missile_params.hpp).
        -- Produces nothing and staffs at zero, as the bunker; no research gates it
        -- (the 1960 standard fields one). A first cut priced in-band above the
        -- airbase (450, 240 days, steel 50) and the battery (400): a hardened shaft
        -- and its launch control are more concrete, steel and computers than a
        -- runway, and it takes longer to sink. Its maintenance (10) sits between the
        -- bunker's 5 and the battery's 20: it holds its missiles, it does not fire
        -- a daily round.
        missile_silo = {
            era         = "industrial",
            base_rate   = 0.0,
            maintenance = 5.25, -- /3 per month (was 10.0 a quarter, BL-1642)
            base_wage   = 0,
            build_cost  = 2909.63,
            build_duration_days = 300,
            resource_costs = { stone = 40.0, steel = 17.0, computers = 10.0 }, -- was 50 (Ben, 2026-12-22: a third)
        },
        -- BL-1776 (POPULATION.md § Promotion is a build, Ben 2026-11-25): Centre
        -- Works - raising a centre one tier, or founding a village. A site only:
        -- completing it promotes (or founds) and takes it down, so it carries no
        -- upkeep, no wage and no output. These are the VILLAGE-FOUNDING figures;
        -- each tier up multiplies the days, and with them the credits and goods
        -- (construction_site_multiplier: x1 village and town, x2 city, x4
        -- metropolis, x8 megacity). A first cut priced as the schooling basket's
        -- both-bands goods: timber and stone, so an ancient campaign can pay it.
        centre_works = {
            base_rate   = 0.0,
            maintenance = 0,
            base_wage   = 0,
            build_cost  = 158.28,
            build_duration_days = 90,
            resource_costs = { timber = 15.0, stone = 15.0 },
        },
        -- BL-615: Schooling — the education building any settlement can host.
        -- Same passive shape as research_institute (base_rate 0, staffs at
        -- zero); its qualification-raising effect is a separate seam
        -- (POPULATION.md § Qualification), not authored here. Priced at the
        -- port's grade — a civic building, not a garrison installation — and
        -- costed in timber/stone so the SAME basket is obtainable in both era
        -- bands (a steel line here would be BL-590's ancient-arc anachronism
        -- over again). PLACEMENT is what defines it: requires_centre, any
        -- stratum (POPULATION.md § Strata gate buildings).
        schooling = {
            base_rate   = 0.0,
            maintenance = 0.408333, -- /3 per month (was 8.0 a quarter, BL-1642)
            base_wage   = 0.233333, -- /3 per month (was 6.0 a quarter, BL-1642)
            build_cost  = 297.07,
            build_duration_days = 180,
            resource_costs = { timber = 12.0, stone = 8.0 },
            requires_centre = true,
        },
        -- BL-615: University — the schooling building's City-tier sibling:
        -- "you can't build a university in a town" (Ben, 2026-08-25).
        -- min_centre_scale 4 = City on the Outpost(1)..Metropolis(5) ladder.
        -- Dearer than a research_institute (a campus, not one institute),
        -- cheaper than a launchpad; stone-heavy for the same both-bands
        -- reason as the schooling basket.
        university = {
            base_rate   = 0.0,
            maintenance = 1.166667, -- /3 per month (was 18.0 a quarter, BL-1642)
            base_wage   = 0.466667, -- /3 per month (was 12.0 a quarter, BL-1642)
            build_cost  = 794.61,
            build_duration_days = 300,
            resource_costs = { stone = 30.0, timber = 12.0 },
            requires_centre  = true,
            min_centre_scale = 4,
        },
        -- BL-1266: Marketplace (TRADE.md § The Marketplace) —
        -- makes trade points for its owner each tick at its staffed rate
        -- (economy.trade.points below) and produces no good. Priced between a
        -- port and a logistics hub: a market hall and warehouses, a civic-grade
        -- building. Costed in timber/stone so the same basket is obtainable in
        -- both era bands (the schooling basket's reason). Its upkeep in fuel and
        -- building materials is in building_upkeep.goods below.
        planetary_marketplace = {
            base_rate   = 0.0,
            maintenance = 0.388889, -- /3 per month (was 10.0 a quarter, BL-1642)
            base_wage   = 0.311111, -- /3 per month (was 8.0 a quarter, BL-1642)
            build_cost  = 296.51,
            build_duration_days = 180,
            resource_costs = { timber = 14.0, stone = 10.0 },
        },
    },

    -- (BL-332's per-corp research accumulation rate lived here; BL-1273 moved
    -- research to the nation — see economy.research.)
    --
    -- BL-641: BUILDING UPKEEP IN GOODS — the Industry demand channel.
    --
    -- A unit pays upkeep in credits AND a goods vector (economy.military.
    -- unit_upkeep below); a building paid credits only. That asymmetry was an
    -- omission, not a design, and it is the largest single reason the goods
    -- roster has more producers than consumers: nothing in the world consumed
    -- on a scale that GROWS with the world. Closing it makes every firm a
    -- consumer, so the sink scales with how much industry exists rather than
    -- with an authored weight somebody has to maintain (MARKETS.md § Demand
    -- channels property 1; the design is FINANCE.md § Upkeep is credits AND
    -- goods — for buildings too).
    --
    -- THE SHAPE IS unit_upkeep's, on the other kind of asset. A per-type basket
    -- is drawn from the owner's pool on the building's own body in ascending
    -- building id — the order is load-bearing, because two buildings of one
    -- corp on one body draw the same stock and the order decides which goes
    -- short — and an unmet draw WEAKENS the building by the same subtraction an
    -- out-of-supply unit takes. It never destroys, idles or decommissions it: a
    -- factory short of its tools runs badly, it does not vanish.
    --
    -- ERA-BANDED, because MARKETS.md property 2 says demand is. An ancient
    -- workshop runs on tools and planks; an industrial one on machinery and
    -- computers. A basket under `any` applies in every campaign, one under a
    -- band only in that band, and a building's draw is the SUM of the baskets
    -- that apply — so a line common to both arcs is authored once.
    --
    -- A ZERO ENTRY IS SKIPPED EXACTLY AS AN ABSENT ONE (the BL-454 precedent).
    -- The shape landed with every rate at 0.0 and was proved bit-identical
    -- against econ_harness / econ_bankruptcy / econ_stability before a single
    -- number was authored; turning the sink on is therefore a DATA change and
    -- never a code change, and setting this whole table back to zero restores
    -- the pre-BL-641 economy exactly.
    --
    -- WHO DRAWS. Only a COMPLETED, non-decommissioned building. Under
    -- construction it is already bidding for materials through the Construction
    -- channel and charging operating goods too would count one building twice;
    -- decommissioned it is not operating at all.
    --
    -- MAGNITUDE, and it is derived rather than picked. The anchor is the
    -- building's OWN credit maintenance, which is the one figure in this file
    -- already denominated in "what it costs to keep this building standing for
    -- a tick". Target: the goods half is worth ROUGHLY HALF the credit half at
    -- authored base_price (world_gen.lua), so upkeep-in-goods is a real second
    -- cost without doubling the cost of owning anything. That is deliberately
    -- gentler than the unit vector's own 2x equipment:wage ratio — a regiment
    -- is mostly its equipment, a factory is mostly its wage bill — and it keeps
    -- BL-635's lesson in view: an upkeep line derived without checking it
    -- against what the asset earns is how upkeep came to be 90% of a spawning
    -- corp's outgoings.
    --
    -- Authored base_price, from scripts/world_gen.lua: tools 25.5, planks 4.3,
    -- machinery 22.0, computers 29.0.
    --
    --   extraction_site      maintenance 5.0  -> target ~2.5 of goods
    --     ancient : tools  0.07 x 25.5 = 1.785
    --               planks 0.15 x  4.3 = 0.645   total 2.43
    --       A dig shed wears out picks and props. Both are ancient-roster
    --       terminal goods with a producer (Toolmaker, Sawmill) and, before
    --       this, no consumer at all — tools and planks are literally two of
    --       the seven goods the 0 CE census reports as produced with no sink.
    --     industrial : machinery 0.11 x 22.0 = 2.42
    --       A mine is machinery, and one line reads better than three.
    --
    --   processing_facility  maintenance 10.0 -> target ~5.0 of goods
    --     ancient : tools  0.14 x 25.5 = 3.57
    --               planks 0.30 x  4.3 = 1.29    total 4.86
    --       EXACTLY twice the extraction site's basket, as its maintenance is
    --       exactly twice — one ratio, not two independently-picked numbers.
    --     industrial : machinery   0.15 x 22.0 = 3.30
    --                  computers 0.06 x 29.0 = 1.74   total 5.04
    --
    --   port / inland_logistics_hub / military_base / research_institute /
    --   schooling / university / launchpad: NOT AUTHORED, deliberately, and it
    --   is a scoping call rather than an oversight. Roads, ports and hubs kept
    --   standing are the INFRASTRUCTURE channel (BL-643), a different row of
    --   MARKETS.md's table with its own owner; a garrison's consumption is the
    --   Conflict channel's (BL-646); a research institute's is Research's
    --   (BL-645). Authoring them here would quietly claim three channels this
    --   item does not own. Extraction and processing ARE Industry — they are
    --   what "every firm" means — and they are 100% of the buildings any corp
    --   in the shipped world actually operates.
    --
    -- SUPPLY CURVE. The same numbers unit_upkeep uses, deliberately: one rule,
    -- one curve, two kinds of asset. decay 50 (5%/tick) means a fully-supplied
    -- building left unsupplied reaches zero output in 20 ticks (5 years at one
    -- tick/quarter) — long enough that one bad quarter is survivable, short
    -- enough that sustained neglect genuinely hollows a firm out. recovery 100
    -- is 2x the decay, so fixing a supply failure repairs faster than the
    -- failure did damage.
    --
    -- ===================================================================
    -- THE RATES SHIP AT ZERO. This is NOT the derivation above failing to
    -- be finished — it is what turning it on MEASURED, and the measurement
    -- says the sink cannot be switched on until its supply side exists.
    -- The derived figures are kept in the trailing comments so switching it
    -- on is four numbers, exactly as BL-635 kept unit_upkeep's pre-rescale
    -- values rather than rewriting them away.
    --
    -- WHAT WAS MEASURED. tools/verify/demand_census.exe --fast --band ancient,
    -- against docs/development/baseline_census_2026-08-26.txt:
    --
    --                        RATES OFF (baseline)   RATES ON (derived above)
    --   buildings                  584                    576
    --   ... complete & operating   227                     19
    --   ... under construction       0                     47
    --   units / heads         326 / 7690             309 / 6840
    --
    -- Turning the sink on collapsed the operating firm count by 92% over an
    -- 80-tick warm start. That is not a magnitude to be halved: HALVING IT
    -- ONLY DELAYS IT, because the cause is structural.
    --
    -- THE CAUSE, and it is the finding worth keeping. NOTHING IN THE SHIPPED
    -- ANCIENT WORLD PRODUCES TOOLS OR PLANKS — the census reports `produced`
    -- 0.0 for both, before and after. So every draw goes unmet, every tick;
    -- the supply factor decays 50/tick to zero inside 20 ticks; output goes
    -- to zero with it; the firm is then loss-making and BL-079's reflex tier
    -- idles it. The shortfall rule worked exactly as designed — it was fed a
    -- good nobody makes.
    --
    -- AND WHY NOBODY MAKES THEM WAS THE SAME LOOP, from the other end. The
    -- draw was a POOL draw (FINANCE.md's own shape, copied from
    -- run_unit_upkeep) and never reached `market_component::demand`. So
    -- wanting tools did not RAISE THE PRICE of tools, no rival ever scored
    -- building a Toolmaker, and the supply that would meet the draw was never
    -- induced. Tools and planks sat on the census's "produced in-band, NO
    -- market sink" list for exactly that reason.
    --
    -- BL-654 CLOSED THAT HALF (Ben's call, 2026-08-26, as the note above said
    -- it had to be). The draw is no longer pool-only: the pool is drawn first
    -- and the SHORTFALL IS BID on the local market and paid for, up to
    -- price_band.reservation_mult x base_price, above which the building
    -- declines to buy and the shortfall rule weakens it instead. One rule for
    -- every goods draw — run_unit_upkeep takes the identical path, not a
    -- second one. Wanting tools now prices tools.
    --
    -- THE RATES BELOW STILL SHIP AT ZERO, deliberately, and turning them on is
    -- a separate data change with its own measurement. BL-654 closed the
    -- PRICING half of the loop; the SUPPLY half — an ancient band that
    -- actually makes tools — has to follow the price signal before the draw
    -- can be met, and that takes ticks the harness has to be allowed to run.
    -- The shape is inert until then, with its ordering, its shortfall rule
    -- and its era bands all built and verified (tools/verify/building_upkeep).
    -- ===================================================================
    building_upkeep = {
        supply_decay_permille    = 17,   -- the ONE subtraction, per tick (month), on an unmet draw (50 a quarter / 3, rounded; BL-1642)
        supply_recovery_permille = 33,   -- regained per tick (month) while the draw is met (100 / 3, rounded)
        -- BL-746 (Ben, 2026-09-02, NR-782 (a)): the FLOOR. An unmet draw dims a
        -- building to half its nominal output and no further - PRODUCTION.md's
        -- "the lights go dim, not out", which at floor 0 the decay did not
        -- honour: every industrial building the power grid could not reach went
        -- dark exactly 20 ticks in (1000/50), 219 -> 40 active in one tick,
        -- measured on the campaign_lapse debt instrument. With the draws zeroed
        -- the same field was solvent and growing. Paired with the no-wire rule
        -- (economy_system.cpp § run_building_upkeep): a grid good is not drawn
        -- at all where the network does not reach.
        supply_floor_permille    = 500,

        -- BL-708 (2026-08-31) — POWER IS THE FIRST NON-ZERO ENTRY IN THIS TABLE,
        -- and the reason it can be is the reason PRODUCTION.md § Power gives:
        -- "Power is the first entry in that basket the world will actually make,
        -- because making it is profitable." The tools/machinery rates above sit
        -- at zero because the goods they name are produced 0.0 in band, so every
        -- draw went unmet and the firms collapsed 227 -> 19 (BL-641). Power has
        -- two authored generation recipes with a positive margin, so the draw
        -- induces the supply that answers it instead of starving against it.
        --
        -- THE SHORTFALL RULE IS UNCHANGED AND IS THE WHOLE SAFETY ARGUMENT: a
        -- building short of power SCALES ITS OUTPUT DOWN
        -- (`building_supply_scalar`), it is never idled. A firm on reduced
        -- output keeps bidding for fuel, and the generation that answers it gets
        -- built. Idling it would kill the buyer that induces the supply — which
        -- is precisely the mistake BL-641 measured.
        --
        -- INDUSTRIAL ONLY. The ancient rows stay at zero: there is no ancient
        -- power analogue by design, so the 0 CE band is arithmetically untouched
        -- by this item.
        --
        -- SIZING, first cut. 156 of 317 industrial-band buildings are eligible
        -- to draw, so ~0.3 each is roughly 50 power/tick demanded band-wide,
        -- against a single plant's output of order tens per tick — a handful of
        -- plants covers the map, which is the margin the induction needs. A
        -- processor draws more than a mine because it runs machinery rather than
        -- pumps, the same ordering the machinery/computers rows above assume.
        -- NR-600's first-cut-then-tune idiom: the SHAPE is the deliverable, the
        -- numbers are for playtest.
        --
        -- BL-709 authored construction capacity into this table at ZERO (a
        -- per-building maintenance draw measured as a cold-start cliff: operating
        -- firms 198 of 328 -> 33 of 317 on the ancient band). The rows are gone
        -- with the system (Ben, 2026-10-27, BL-1438 retire construction capacity).
        -- BL-738 (Ben, 2026-09-01: "Building should have upkeep too") — STAGE 1
        -- LANDED, MEASURED, AND WITHDRAWN THE SAME DAY, and the measurement is
        -- the record. Repair timber/stone rates (0.05/0.05 extraction,
        -- 0.08/0.08 processing, industrial band) were the met-on-day-1
        -- widening; a full campaign_lapse cell (seed 0, 120 measured quarters,
        -- tag after-fixes) against the baseline measured: extraction operating
        -- net -6.75 -> -31.29 cr/qtr, operating-positive corps 29 -> 16,
        -- valued production x1.05 -> x0.91. The COST side of the channel
        -- arrived; the INCOME side cannot yet — the state channels that would
        -- pay material suppliers are throttled by BL-741 (one nation in 43
        -- holds any treasury) and BL-742 (state purchases read pools that
        -- auto-surplus already swept to market). One clean positive stands:
        -- stone lifted off the floor (0.42x -> 1.38x base, floored markets
        -- 5 -> 2 of 9) — the price signal works; the money loop behind it is
        -- what is missing. STAGE 2 (same day): BL-741 (every nation levies its
        -- own jurisdiction) and BL-742 (state purchases fall back to market
        -- inventory) landed, so the income loop the withdrawal waited for
        -- exists — the rates return, same first-cut values, re-measured by the
        -- round-two campaign_lapse cell.
        goods = {
            -- Per month (BL-1642): a third of the per-quarter rates in the trailing comments.
            extraction_site = {
                ancient    = { tools = 0.0, planks = 0.0 }, -- derived 0.07 / 0.15 a quarter
                industrial = { machinery = 0.0, power = 0.083333, timber = 0.016667, stone = 0.016667 },  -- a quarter: power 0.25, timber/stone 0.05; derived machinery 0.11; power BL-708; repair BL-738 stage 2
            },
            processing_facility = {
                ancient    = { tools = 0.0, planks = 0.0 }, -- derived 0.14 / 0.30 a quarter
                industrial = { machinery = 0.0, computers = 0.0, power = 0.133333, timber = 0.026667, stone = 0.026667 }, -- a quarter: power 0.40, timber/stone 0.08; derived 0.15 / 0.06; power BL-708; repair BL-738 stage 2
            },
            -- BL-1266 (Ben, 2026-10-10): TRADE BUILDINGS CARRY AN UPKEEP OF FUEL
            -- AND BUILDING MATERIALS, bought off their own market's shelf like any
            -- upkeep; a trade building whose upkeep goes unmet that tick makes no
            -- trade points (TRADE.md § The Marketplace). Fuel is the
            -- band's bulk fuel (charcoal ancient, coal industrial — refined fuel was tried first and
            -- stood over the fair-price ceiling at every Marketplace's market on the 16-seed gate, so no
            -- trade building ever met its upkeep); building
            -- materials are the repair line's timber and stone. First cut, sized
            -- at roughly a fifth of each building's credit maintenance at authored
            -- base prices — proposed for Ben with the capacity table (BL-1270).
            -- Per month (BL-1642): a third of the per-quarter figures (the trailing sums are a quarter's).
            port = {
                ancient    = { charcoal = 0.033333, timber = 0.033333, stone = 0.033333 }, -- a quarter 0.10 each: 0.65 + 0.15 + 0.10 = 0.90
                industrial = { coal = 0.05, timber = 0.033333, stone = 0.033333 },       -- a quarter 0.15/0.10/0.10: 0.30 + 0.15 + 0.10 = 0.55
            },
            planetary_marketplace = {
                ancient    = { charcoal = 0.05, timber = 0.05, stone = 0.05 },           -- a quarter 0.15 each: 0.98 + 0.23 + 0.15 = 1.36
                industrial = { coal = 0.083333, timber = 0.05, stone = 0.05 },           -- a quarter 0.25/0.15/0.15: 0.50 + 0.23 + 0.15 = 0.88
            },
        },
    },

    -- ===================================================================
    -- BL-1266 — TRADE (docs/economy/TRADE.md). Trade is the only way goods
    -- move between markets (Ben, 2026-10-10).
    -- ===================================================================
    --
    -- points: trade points a trade building makes per tick. A Planetary
    --   Marketplace makes `planetary_marketplace` per unit of EFFECTIVE
    --   workforce (its staffed rate, as a processor's base_rate is its output
    --   per unit of effective workforce): staffed at the placement default 0.5
    --   it makes 10 points a tick. A Port makes `port` flat — it staffs at zero
    --   — at the lower rate the ruling names. Points are a rate: made and spent
    --   within the tick, never banked.
    --
    -- capacity: the units of a good ONE trade point moves per tick (TRADE.md
    --   § Trade capacity), authored per good; there is no formula behind the
    --   number. FIRST PROPOSAL (BL-1270, proposed by measurement, approved by
    --   Ben — not final): a point moves about 40 credits' worth of a good at
    --   authored base price, rounded, so a point moves many units of a bulk raw
    --   and few of a dense product. Grid goods (power, construction capacity)
    --   are never cargo and carry none.
    trade = {
        -- LOGISTICS.md § A shipment draws points again, "Points are drawn by value"
        -- (Ben, 2026-11-07): a shipment draws its cargo's authored base value over
        -- this many credits, a Logistic Point each. Calibrated on the SUMMED draw
        -- (Ben, 2026-11-08): all 64 majors' q20 shipments on the per-unit tree
        -- (build_payback_census, 16 seeds, rulings 1+2+3) drew 3,909.4 points for
        -- 3,909.4 units carrying 15,544.1 credits of base value; holding those
        -- units, 15,544.1 / 3,909.4 = 3.976 draws the same 3,909 by value.
        lp_value_per_point = 1.326667,
        -- Per month (BL-1642): a third of the quarter's 20 / 4.
        points = {
            planetary_marketplace = 2, -- Ben, 2026-12-24 (was 6.67): 2 a month each at the resting staffing
            port                  = 1.333333,
        },
        -- EVERY VALUE HALVED (Ben, 2026-12-22: "reduce the amount moved per trade point"); the
        -- "40 credits a point" above and the steel line's six read 20 and three.
        capacity = {
            -- bulk raws
            iron_ore = 8, coal = 10, petroleum = 5.5, silica = 10, copper_ore = 6.5,
            rare_earth_ore = 3.5, agricultural_produce = 6.5, water = 13.5,
            iron_nickel_ore = 6.5, platinum_group_metals = 0.5, regolith = 20,
            stone = 20, timber = 13.5, sand = 20, clay = 16.5, peat = 16.5,
            hides = 8, fibre = 15,
            -- endemic goods
            tobacco = 4, spices = 4, coffee = 4, furs = 4,
            -- processed goods
            -- steel: six a point (Ben, 2026-11-07, BL-1546; TRADE.md § The capacity table),
            -- set above the table's value line on purpose.
            charcoal = 3, iron_blooms = 0.8, trade_goods_misc = 2.5, steel = 3,
            refined_fuel = 1.3, food_rations = 1.5, propellant = 0.3, silicon = 2,
            refined_copper = 1.5, ree_alloy = 0.8, clean_water = 2.5,
            medical_supplies = 1.45, ceramics = 3, dressed_stone = 3.25, planks = 2.5,
            leather = 1.7, cloth = 3, rigging = 0.5,
            -- dense products
            machinery = 0.33, alloys = 0.235, computers = 0.5,
            spacecraft_components = 0.065, consumer_goods = 0.33, ordnance = 0.13,
            tools = 0.22,
            -- BL-1422: the kit goods by kind, dense products like ordnance; a
            -- vehicle is the bulkiest of them, a rifle crate the lightest.
            small_arms = 0.2, armoured_vehicles = 0.05, artillery_pieces = 0.075,
            guided_weapons = 0.1, drones = 0.15,
            airframes = 0.05, -- BL-1436: a hull is as bulky as a vehicle
            ship_hulls = 0.025, -- BL-1527: the bulkiest kit good there is
            -- BL-1891: the Digitisation age's era goods, dense products like consumer goods
            batteries = 0.33, solar_panels = 0.15,
            -- BL-1893: the late Early Space chain; chips light as computers, fuels as propellant
            orbital_crystals = 0.5, superconductors = 0.235, helium_3 = 0.3, nanomaterials = 0.235, quantum_processors = 0.5, fusion_cells = 0.3,
            antimatter = 0.5, -- BL-1894: the placeholder; a trace in a trap, light as chips
            rockets = 0.05, -- BL-1922: a whole rocket, as bulky as an airframe
            engines = 0.33, automobiles = 0.15, -- BL-1867: an engine rides as machinery, a car bulkier
        },
    },

    -- ===================================================================
    -- BL-708 (2026-08-31) — GRID GOODS.
    -- docs/economy/PRODUCTION.md § Power; docs/economy/LOGISTICS.md § 3a.
    -- ===================================================================
    --
    -- The two properties that separate a grid good from every other good in the
    -- roster, authored as DATA so no logic anywhere has to ask "is this power?".
    -- An absent table means no good is a grid good and no store is capped, which
    -- is the pre-BL-708 behaviour exactly.
    --
    -- `transmitted = true` says the good rides the ROAD NETWORK instead of a
    -- convoy. Two consequences, both already wired:
    --   * NEVER CARGO — price_convoy_leg refuses a leg for it, so auto-dispatch,
    --     the player's dispatch_convoy verb and the rival scorer's directed
    --     dispatch are all closed by one refusal at the one shared seam.
    --   * CONNECTION-GATED — it only moves to or from a tile the network
    --     reaches, and "reaches" is tile_reach_cost read as a BOOLEAN: finite
    --     connected, infinity not. No second graph; the multi-source Dijkstra
    --     the reach field already computes answers it. Latency is a flat ONE
    --     TICK regardless of distance, which is the tick the draw runs on, so
    --     there is nothing here to author for it.
    -- Gating BOTH the draw and the listing is what makes power's price REGIONAL
    -- BY CONSTRUCTION without any rule naming a region.
    --
    -- `stockpile_ceiling` is power's one genuinely novel property: its store is
    -- capped, so "a generator running into a full store is producing nothing
    -- anyone will ever buy". Applied where output accrues, per (corp, body) —
    -- the grain the pool is held at — so it is a statement about a corp's
    -- storage on a body, not about one plant's tank.
    --
    -- FIVE TIMES THE FIRST CUT (Ben, 2026-12-22: market stockpiles 5x larger): power was 400,
    -- intelligence 100. The reasoning below is the first cut's.
    -- 400 is ~8 ticks of one plant's output against a band-wide demand of ~50 a
    -- tick: generous enough that a plant serving a live region never throttles,
    -- tight enough that a plant with no buyers in reach stops within a few ticks
    -- instead of banking an unsellable mountain. First cut; retune by playtest.
    grid_goods = {
        power = { transmitted = true, stockpile_ceiling = 2000.0 },
        -- BL-1892 (Ben, 2026-12-12: "Grid good like power: never cargo, network-gated, capped
        -- store"; RESOURCES.md § Era goods): a Data Centre's intelligence. It does not cross
        -- markets as power does: an Applied AI method needs a Data Centre on its own market.
        -- 100 is a quarter of power's, as a Data Centre makes a quarter of a plant's volume;
        -- first cut.
        intelligence = { transmitted = true, stockpile_ceiling = 500.0 },

        -- RETIRED SLOT (BL-709 authored it; construction capacity retired, Ben
        -- 2026-10-27, BL-1438): nothing produces or draws it now. The row stays
        -- so an old save's leftover shelf stock can never be hauled as cargo;
        -- it spoils away (economy.shelf_spoilage below).
        construction_capacity = { transmitted = true, stockpile_ceiling = 150.0 },
    },

    -- BL-455 (2026-08-17) removed `military_points_per_base_tick` from here with
    -- the field it fed: it credited an accumulator that nothing in src/ ever
    -- read. `science_per_research_institute_tick` followed it with BL-1273
    -- (NR-1023, 2026-10-10): a research institute now adds research points to
    -- its owner's nation's pool (nation_tech.hpp, research_params), not to a
    -- per-corp accumulator.
    military = {
        -- BL-394: hire_unit's credit cost, debited from the corp's balance by
        -- apply_corp_command: cost = hire_base_cost + hire_cost_per_power *
        -- the roster row's power_mod. The base is a FLOOR — the cheapest
        -- roster rows carry an all-zero resource gate, so without it a seam
        -- player could raise an unlimited free army (found in play,
        -- 2026-08-13). Levy Spear (power 0) costs 40; Rifle Regiment
        -- (power 380) costs 230. First-cut authored constants; retune by
        -- playtest. Standing-force UPKEEP is deliberately absent — flagged to
        -- BL-377's contract loop, not decided here.
        hire_base_cost      = 240.0, -- x3 (Ben, 2026-12-22: units "3x more expensive"; air and sea too). Was 80.0: -- Ben 2026-11-19 playtest: x2, a large army was too quick to raise (was 120.0; 40.0 before BL-744)
        hire_cost_per_power = 2.8, -- x3 with it (was 0.933333)   -- same x2 (was 1.4; 0.5 before BL-744). Air and sea hire_cost x2 too

        -- BL-1463 (MILITARY.md § Recruits, Ben 2026-10-30): soldiers are RECRUITS, and
        -- bases make them. Each quarter a completed, running military base makes
        -- `land_per_base` land recruits and an airbase `air_per_base` air recruits, each
        -- one head taken from every town in the nation, in proportion to its people
        -- (Ben, 2026-12-20). They go to the nation's one land pool and one air pool. A hire spends its men (a land unit's
        -- establishment x recruits per element: 1000 for a rifle unit, 200 for a tank unit,
        -- BL-1748) or its crew (air.classes.*.crew); a unit below its
        -- full men refills from the land pool, each recruit costing `lp_per_recruit`
        -- Logistic Points at the unit's paying road, as its supply does. The same
        -- numbers are the C++ defaults (src/world/recruit_params.hpp).
        --   land_per_base 1000: one rifle unit's men a quarter (BL-1748, Ben 2026-11-25:
        --                     50 before, when a unit was 50 men), the muster queue's cadence.
        --   lp_per_recruit is read per REFERENCE man (unit_reference_per_element), so a
        --                     whole unit's refill costs the points it did at 50 men.
        --   air_per_base  20: a fighter wing's crew a quarter.
        --   lp_per_recruit 1: one point admits one unit of cargo (LOGISTICS.md); a
        --                     recruit is priced as one unit of it.
        --   sea_per_port  20: Ben, 2026-11-02 - a completed, running port makes sea
        --                     recruits into the nation's one sea pool.
        --                     20 matches an airbase; a ship's hire spends the pool.
        -- Per QUARTER (BL-1642: the tick is a month). Each month grants its share of
        -- the quarter's rate (quarter_count_this_tick: 20 -> 6, 7, 7), so a quarter makes
        -- exactly 1000 / 20 / 20.
        -- THE LIMIT IS A SHARE OF THE PEOPLE (Ben, 2026-12-20), per thousand: a theatre's
        -- men serving and recruits waiting together hold at most this much of the nation's
        -- total, and at it the bases make none. Land 20 is 2%: 100,000 men of five million,
        -- and a minor's 4,000-man opening army from 200,000 people. Air and sea hold their
        -- own, so a large army leaves crews to be found.
        recruits = {
            land_per_base  = 1000,
            air_per_base   = 20,
            sea_per_port   = 20,
            land_share_permille = 20,
            air_share_permille  = 1,
            sea_share_permille  = 1,
            lp_per_recruit = 1.0,
            -- Conscripts (Ben, 2026-12-29; MILITARY.md, Conscripts): a nation at war may call up one unit
            -- for each whole 1000 of this share of its people, at most the maximum.
            conscript_share_permille     = 35,
            conscript_units_max          = 30,
            -- Their combat stats against a rifle unit's, and what each of three techs adds.
            conscript_quality_permille   = 600,
            conscript_tech_permille      = 100,
            -- Readiness on the day they are raised, and the months of supply the SHQ holds for them.
            conscript_readiness_permille = 250,
            conscript_stock_months       = 3,
            conscript_muster_days        = 30, -- from the call-up until they stand (Ben, 2026-12-31)
        },

        -- BL-454: standing-force UPKEEP — what it costs to KEEP a unit, as
        -- against hire_* above, which is what it costs to raise one. Before
        -- this, `w.units` appeared in the economy, budget and construction
        -- systems exactly zero times: a regiment was debited once and was then
        -- free forever, while every building beside it paid maintenance and
        -- wages every tick.
        --
        -- Upkeep is credits AND military goods (Ben, 2026-08-17), so the cost
        -- is a VECTOR: a credit wage plus a set of {resource, qty} draws
        -- against the corp's pool on the unit's own body. When the goods do not
        -- arrive the unit WEAKENS rather than vanishing — one decay rule with
        -- two triggers (out of reach, or the draw went unmet), which is the
        -- same subtraction for the same reason.
        --
        -- BL-603 (UPKEEP_ZEROS, 2026-08-24): turned ON, first cut. NR-600 flags
        -- these numbers for Ben's calibration by playtest — this is a reasoned
        -- first cut against the BL-543 value anchor, not a final ruling.
        --
        -- BL-635 (spawn solvency, 2026-08-26): THE WHOLE VECTOR RESCALED BY
        -- 0.025. The derivation below is kept verbatim because it is still the
        -- shape of the thing and it is still internally consistent — what it
        -- got wrong is a UNIT, and reading it is how the unit error is seen.
        --
        -- WHAT WAS MEASURED. tools/verify/spawn_solvency.cpp, 8 seeds of the
        -- shipped 0 CE spawn, 80-tick warm start, per-flow attribution read off
        -- BL-626's filed quarterly returns: the seated corporation's operating
        -- outgoings were 667.5 cr/qtr against 21.2 cr/qtr of gross income, and
        -- UPKEEP WAS 600.0 OF THE 667.5 — 89.9% of everything the corp paid,
        -- and 28x everything it earned. Every swept seed was underwater by
        -- ~120,000 credits after the warm start.
        --
        -- THE UNIT ERROR, which is what makes this a defect rather than a
        -- taste. The derivation's closing claim is that "keeping a standing
        -- unit for a year costs meaningfully less than raising a fresh one",
        -- and it demonstrates that by comparing 24 (annualised
        -- credits_per_head) against 40 (hire_base_cost). Those are not the same
        -- quantity. credits_per_head is PER HEAD; hire_base_cost is PER UNIT,
        -- and a unit is `hire_batch_manpower` = 50 heads. In consistent units
        -- the old rate said a Levy Spear costs 40 credits to raise and
        -- 50 x 6.0 x 4 = 1,200 credits a year to keep — thirty times its own
        -- hire price, and sixty times an extraction site's entire annual
        -- maintenance (5.0/tick). The same 50x reaches the goods half: one
        -- ration per head per tick is 50 rations a quarter from ONE regiment,
        -- against a processing facility's whole output of 8 batches a tick.
        --
        -- THE FACTOR. Restore the derivation's OWN stated property in
        -- consistent units:
        --     4 ticks x 50 heads x credits_per_head  <  hire_base_cost (40)
        --     => credits_per_head < 0.2
        -- 0.15 is chosen with headroom below that edge, exactly as
        -- credits_per_head_per_power was chosen with headroom below its own —
        -- so a Levy Spear costs 40 to raise and 30 a year to keep. That is
        -- 0.15 / 6.0 = 0.025, and EVERY entry below is multiplied by it,
        -- credits and goods alike.
        --
        -- WHY UNIFORMLY. The anchor value_anchor.cpp asserts is a RATIO —
        -- SUM(goods_per_head[r] x base_price[r]) ~= 2 x wage_per_head — so
        -- scaling both halves by one factor leaves every roster row exactly
        -- where it was in the band. The relation is preserved, not weakened;
        -- what changed is the scale it is denominated in. The power bound
        -- rescales with it: (0.3005 x 0.667 - 0.15) / 420 = 0.00012, and
        -- 0.0001 keeps the same proportional headroom 0.004 kept below
        -- 0.004793.
        --
        -- WHAT IS LOST, said out loud: "one ration per head per tick" was the
        -- legible anchor for the food line and 0.025 rations per head is not
        -- legible at all. The legibility belonged to a per-head reading of a
        -- quantity the economy consumes per-BUILDING, which is the same
        -- mismatch this rescale corrects; recovering it means restating the
        -- goods draw per unit rather than per head, which is a design change
        -- and not this item's.
        --
        -- THE ANCHOR (NATIONS.md § 3, Ben 2026-08-22): "the equipment needed to
        -- sustain a unit costs about 2x their salary for that year", clarified
        -- to price the GOODS draw against the WAGE's flat term using authored
        -- base_price (world_gen.lua), never the resolved market price:
        --
        --     Σ ( goods_per_head[r] × base_price[r] )  ≈  2 × credits_per_head
        --
        -- An economy tick is one quarter, so the annual factor of 4 appears on
        -- both sides and cancels — the identity holds per-tick as written.
        --
        -- CREDITS. credits_per_head = 6.0 matches the lowest authored
        -- base_wage in this file (line 189, 6.0) — a token levy wage, the same
        -- floor a civilian worker draws, deliberately conservative for a first
        -- cut. credits_per_head_per_power adds a power-scaled top-up (the same
        -- "floor plus power-scaled component" shape BL-394 gave
        -- hire_cost_per_power) — BOUNDED, not picked freely: goods_per_head is
        -- ONE flat table for the whole roster (see GOODS below) while the wage
        -- is per-row, so tools/verify/value_anchor.cpp's R1/R5 rows require
        --     wage(row) = credits_per_head + credits_per_head_per_power × power_mod
        --     in  [ equip × 0.4, equip × 0.667 ]   (the ±25% band solved for wage)
        -- for EVERY row, equip = 12.02 (below). The roster's heaviest row
        -- (Mechanised Column, power_mod 420) is the binding case: solving
        -- wage(420) <= 12.02 × 0.667 = 8.013 gives
        --     credits_per_head_per_power <= (8.013 - 6.0) / 420 = 0.004793
        -- 0.004 is chosen with headroom below that edge (R5's own "measured
        -- off the edge, not on it") rather than at the limit — a Levy Spear
        -- (power_mod 0) pays 6.0/head/tick flat; a Rifle Regiment (power_mod
        -- 380) pays 6.0 + 380×0.004 = 7.52/head/tick; the heaviest row,
        -- Mechanised Column, pays 6.0 + 420×0.004 = 7.68/head/tick. Annualised
        -- (×4) that is 24 / 30.08 / 30.72 respectively — all well under their
        -- one-off hire_base_cost/hire_cost_per_power prices (40 / 230 / n/a),
        -- so keeping a standing unit for a year costs meaningfully less than
        -- raising a fresh one, as it should. VERIFIED: value_anchor's R1a
        -- passes at this rate (0/19 roster rows out of band; see harness
        -- output — before this bound was derived, an unbounded first guess of
        -- 0.02 put 10 of 19 rows outside the band, caught by that same row).
        --
        -- GOODS. The anchor target is 2 × credits_per_head's FLAT term = 12.0
        -- credits of goods value per head per tick (the power-scaled wage
        -- component has no goods counterpart — goods_per_head is one table,
        -- not per-class, per NATIONS.md's "a band, not an identity"). Split:
        --   food_rations_per_head = 1.0  -> 1.0 × 6.0  (base_price) =  6.00
        --   ordnance_per_head     = 0.14 -> 0.14 × 43.0 (base_price) =  6.02
        --                                                     total  = 12.02
        -- "one ration per head per tick" is the legible anchor for the food
        -- line; ordnance is sized to bring the pair to the 2x target (12.02 ≈
        -- 2 × 6.0). Both draw from resource_type::ordnance / food_rations
        -- (BL-457, BL-543).
        --
        -- SUPPLY CURVE. supply_decay_permille = 50 (5%/tick of the 0..1000
        -- factor): a fully-supplied unit left unsupplied reaches 0 supply in
        -- 20 ticks (5 years at one tick/quarter) — a long enough runway that
        -- one missed convoy isn't catastrophic, short enough that sustained
        -- neglect genuinely hollows a force out. supply_recovery_permille =
        -- 100, 2x the decay rate, so correcting a supply failure repairs
        -- faster than the failure itself did damage.
        --
        -- REACH. out_of_supply_reach = 24.0 reuses construction.max_logistics_
        -- reach (line 578) EXACTLY — not a new scale. MILITARY.md's own
        -- ruling is that economic reach IS military reach (one reach field,
        -- BL-325 S3), so the "how far is still reachable" number a building
        -- already answers is the same number a unit's supply line answers.
        unit_upkeep = {
            -- BL-635: every figure in this table is its pre-2026-08-26 value
            -- x 0.025. The old values are kept in the trailing comments so the
            -- rescale is one readable multiplication rather than a rewrite.
            -- BL-744 (NR-781, 2026-09-02): the recipe margin anchor repriced
            -- ordnance 43 -> 140.8 and food_rations 6 -> 13.6, so the goods
            -- half of a head's upkeep is 0.8328 cr/tick and the identity above
            -- solves the wage at 0.4164 (the draw is kept - it is the military
            -- terminal's demand - and the money side follows the price level).
            -- The per-power term is re-bounded the same way the derivation
            -- above bounds it: wage(420) <= 0.8328 x 0.667 = 0.5555 gives
            -- credits_per_head_per_power <= 0.000331; 0.00028 is chosen with
            -- headroom. hire_base_cost / hire_cost_per_power move by the same
            -- x2.776 so "a year's keep < a fresh hire" (4 x 50 x 0.4164 = 83.3
            -- < 120) still holds in consistent units.
            --
            -- BL-1191 (UPKEEP_RETUNE_STOPGAP, Ben's sprint 49 form, 2026-10-04):
            -- THE WHOLE VECTOR x 0.25 — a STOPGAP. The real fix is BL-1174
            -- (hiring answers a threat), which waits on its AI grant; until a
            -- firm's guard follows the hostility it faces, every firm fills the
            -- flat hire cap and pays for a guard nobody is threatening.
            --
            -- MEASURED (firm_attrition_trace, seeds 0/43/10, 400 play ticks, at
            -- the old rates): 505 of 539 firms ever armed; the credit half was
            -- a median 12.3% of a surviving firm's income (47.6 of 370.6 cr/
            -- tick) and 38% of an exiting firm's (30.0 of 68.7). Of 160
            -- insolvent exits, 92 had lifetime flows that netted non-negative
            -- WITHOUT upkeep — the guard was what tipped them. The goods half
            -- cost almost no money (it is mostly unfilled at the fair-price
            -- ceiling; corp units sat at ~100-250 permille supply).
            --
            -- THE TARGET: a full hire cap (3 Levy Spears, 150 heads) costs
            -- under 5% of a median surviving firm's income on the LEANEST
            -- measured seed (seed 10, 313.6 cr/tick): 313.6 x 0.05 / 150 =
            -- 0.1045 cr/head/tick. 0.4164 x 0.25 = 0.1041 sits just under it.
            --
            -- WHY UNIFORMLY, not the credit half alone: value_anchor R1 and
            -- upkeep_harness U1 hold the goods half at ~2x the wage at base
            -- price (NATIONS.md § 3), and FINANCE.md's retuning rule scales both
            -- halves by one factor. The per-power term and the goods draws take
            -- the same 0.25, so every roster row stays where it was in the
            -- band. A cheaper goods draw is also a draw the fair-price ceiling
            -- fills more often, so a guard is better fed, not only cheaper.
            -- "A year's keep < a fresh hire": 4 x 50 x 0.1041 = 20.8 < 120.
            -- BL-1642 (the tick is a month): every rate below is a third of its per-quarter
            -- figure, so a year's keep is unchanged ("a year's keep < a fresh hire" reads
            -- 12 x 50 x 0.0347 = 20.8 < 120 as before).
            -- UPKEEP DOUBLED, wage and goods alike (Ben, 2026-12-22): an army must want enough goods for
            -- the works that make them to run. The fills and the kit's wear in carried_supplies too.
            credits_per_head           = 0.032387, -- x0.35 with every price (Ben, 2026-12-24); 0.092534 before, and 0.046267    -- Ben 2026-11-19 playtest: x4 (was 0.0347), upkeep was near free. flat wage per head per tick (a quarter 0.1041; BL-1191 x0.25; was 0.4164; 0.15 before BL-744; 6.0 before BL-635)
            credits_per_head_per_power = 0.0000217467, -- x0.35 with it; 0.0000621334 before, and 0.0000310667 -- x4 with it (was 0.0000233). wage scaled by the roster row's power_mod (a quarter 0.00007; BL-1191 x0.25; was 0.00028)

            -- The goods half of the vector, per head per tick. ORDNANCE is the
            -- good (BL-457 added it as the roster's first terminal MILITARY
            -- good precisely so this draw could consume it); food_rations is
            -- the sanctioned second line. Both rescaled by the same 0.025, so
            -- value_anchor's equipment:wage ratio is untouched.
            goods_per_head = {
                ordnance     = 0.00233336, -- was 0.00116668 -- Ben 2026-11-19 playtest: x4 with the wage, so the value anchor holds (was 0.00029167). a quarter 0.000875 (BL-1191 x0.25; was 0.0035; 0.14 before BL-635)
                food_rations = 0.01666664, -- was 0.00833332 -- x4 with it (was 0.00208333). a quarter 0.00625 (BL-1191 x0.25; was 0.025; 1.0 before BL-635)
            },

            supply_decay_permille    = 17,   -- the ONE decay subtraction, per tick (month; 50 a quarter / 3, rounded)
            supply_recovery_permille = 33,   -- regained per tick while supplied (100 / 3, rounded)
            out_of_supply_reach      = 24.0, -- reach cost past which a unit is out of supply; <= 0 disables
        },

        -- BL-1445 (Ben, 2026-10-28; MILITARY.md § Marching): UNITS MARCH BY THE
        -- DAY, at their class's speed. The DAYS a unit takes to cross one plains
        -- tile (traversal cost 1.0), by LAND CLASS (unit_roster.hpp land_class).
        -- Terrain multiplies the days by the hop's traversal cost (mountain 2.0)
        -- and a road divides them by the road ladder's discount (track x0.67,
        -- road x0.50, highway x0.40 - logistics.cpp road_traversal_multiplier):
        -- the one hop price, edge_traversal_cost. Trucks and tracks are what make
        -- a force fast. The class's speed holds until kit changes it (BL-1436).
        -- Every entry must be a positive, finite number (the loader rejects
        -- anything else, and any key that names no class).
        march_days_per_tile = {
            infantry     = 3.0,  -- foot infantry
            motorised    = 1.0,
            mechanised   = 1.0,
            light_armour = 1.0,
            armour       = 1.5,  -- medium armour, the main battle tank line
            artillery    = 2.0,  -- towed artillery
            air_defence  = 1.5,
        },
        -- The same for a PRE-MODERN row (an Era -1 row declaring no land class),
        -- keyed by its cls: foot 3 like modern foot, horse twice as fast, ranged
        -- on foot, siege trains at foot pace. Naval has no entry: it cannot march
        -- on this land table (a sea unit moves under § The campaign force model).
        march_days_per_tile_by_cls = {
            infantry = 3.0,
            cavalry  = 1.5,
            ranged   = 3.0,
            siege    = 3.0,
        },

        -- BL-1452 (carried supplies; MILITARY.md § Carried supplies, Ben 2026-10-29): A
        -- UNIT CARRIES FOOD, AMMUNITION AND EQUIPMENT, each per-mille of full, drained
        -- once a DAY and refilled at its LOGISTIC POINT SHARE (Ben, 2026-10-29: only the
        -- road gap starves - an unpaid wage moves morale, never the stocks): share x
        -- (today's need + the restock below), capped at full. Per-mille of a full stock per day; integers in [0, 1000]
        -- (the loader rejects anything else, and any unknown key). FIRST CUT, argued:
        --   food 33: a full stock feeds a cut-off unit ~30 days (1000 / 33), a month of
        --     carried rations - long enough that a quarter's short grant bites inside
        --     the quarter, short enough that an army cut off for a season starves;
        --   ammunition 50 per day fighting: 20 days of fire from full, the day by which
        --     recon gives full vision (§ Recon), so an unsupplied stack runs dry about
        --     when a battle matures; the 20% floor keeps it fighting after;
        --   equipment 1 a day attrition, 10 per day fighting: a quarter in camp
        --     unsupplied wears a tenth of the kit; a battle wears it ten times faster.
        -- RESTOCK (Ben, 2026-10-29: "Delivery is share x (daily need + a restock rate);
        -- half cover then drains more slowly, full cover refills"): restock_permille
        -- of each stock's full daily rate rides on top of today's need, at the share.
        -- 500 (half): full cover refills an empty stock at half its rate a day (food
        -- 16.5/day, ~61 days from empty), and a stock spent at its full rate breaks
        -- even at 1000 / 1.5 = 667 permille cover; half cover now loses 8.25 food a day
        -- (a full stock lasts ~121 days) instead of 16.5.
        -- The hunger step (-15%), the ammunition floor (20%) and starvation's 180 days
        -- are the design's own numbers (carried_supplies.hpp), not rates.
        -- BL-1678 (Ben, 2026-11-19; MILITARY.md § Carried supplies, "The stocks are
        -- bought"): equipment wears 5% of full A MONTH (Ben, 2026-11-18: "5% of a unit's
        -- kit per month"; was 1 a day). FUEL is a fourth stock, carried only by a class its
        -- roster row gates on energy: 2 a day in camp (6% a month - its standing buy), 20
        -- more on a day on the march, 30 more on a day fighting. The FILLS are the goods
        -- one man's full stock takes, bought once a month off the shelf: food a month's
        -- ration (goods_per_head's), ammunition twelve months of the old training fire,
        -- fuel the energy axis's hire cost per man (hire_axis_cost 5 / 50 men).
        -- Equipment takes the man's kit (refill_goods_per_man), not authored here.
        carried_supplies = {
            food_per_day                  = 33,
            ammo_per_battle_day           = 50,
            equipment_attrition_per_month = 100, -- x2 (Ben, 2026-12-22), as the three fills below
            equipment_per_battle_day      = 10,
            restock_permille              = 500,
            fuel_per_day                  = 2,
            fuel_per_march_day            = 20,
            fuel_per_battle_day           = 30,
            food_fill_rations_per_head      = 0.00416666,
            ammo_fill_ordnance_per_head     = 0.007,
            fuel_fill_refined_fuel_per_head = 0.2,
        },

        -- BL-1868 (MARKETS.md § The one held stock, Ben 2026-12-18): a Strategic
        -- Headquarters at every market centre buys military goods onto a stockpile, toward a
        -- target per good and only under a price cap, faster the further under it. These are
        -- the DEFAULTS each nation opens with (the player then sets its own; a rival re-reads
        -- its own on its scorer's cadence, AI_OPPONENT.md § 11). In band, chosen by the build:
        --   default_months    a good's target over a nation's SHQs, in months of its units'
        --                     camp draw (ordnance: one full ammunition stock instead)
        --   default_cap_mult  the price cap, x base price; at base the intake buys 11/12 of the gap
        --   kit_reserve_*     the opening arms reserve, at the capital's SHQ (was on its shelf)
        --   opening_months    consumables laid on the SHQs at generation (NR-1440), so no
        --                     army opens hungry before the first intake
        --   handoff_months    the settle eats that stock, so at its end each nation's is topped
        --                     up to these months of consumables and the kit reserve, never cut
        shq = {
            default_months                = 6,
            default_cap_mult              = 12.0, -- was 3.0: with upkeep doubled, 4 of 26 minors could not buy their opening ration under it (2026-12-22)
           
            kit_reserve_small_arms        = 12,
            kit_reserve_armoured_vehicles = 8,
            kit_reserve_artillery_pieces  = 6,
            kit_reserve_refined_fuel      = 10, -- raises two vehicle units (Ben, 2026-12-28: fuel, not coal)
            opening_months                = 3,
            handoff_months                = 3,  -- the stock topped up to at the handoff (Ben, 2026-12-21)
            auto_months                   = 6,  -- the Goods tab's Auto button (Ben, 2026-12-19)
            auto_buy_months               = 2,
            -- Over ceil_mult: the dearest a good can post still buys (Ben, 2026-12-22)
            auto_cap_mult                 = 12.0, -- was 2.0
            auto_cap_mult_rations         = 12.0, -- was 3.0; -- rations alone
        },

        -- BL-1455 (Ben, 2026-10-29; MILITARY.md § Terrain and the classes): GROUND
        -- TREATS THE CLASSES DIFFERENTLY. A row per (land class, terrain). Terrain keys:
        -- mountain, canyon, rift (landforms); marsh, desert (the dunes cover), forest,
        -- urban, snow (covers). Effects, every one optional and neutral when absent:
        --   move                  x the march days of a hop onto the tile (>= 1)
        --   blocked_unless_roaded the class cannot ENTER the tile without a road on it
        --                         (a unit already there may leave)
        --   dismount              march at foot infantry's days there (carriers on high ground)
        --   fight                 x soft, hard, defence and breakthrough when the tile is the
        --                         battle ground, (0, 1]; a road there halves the debuff
        --   wear                  x the daily drain of carried equipment standing there (>= 1)
        --   stealth               x the unit's stealth standing there (> 0)
        -- A tile matching two rows (a forested mountain) takes the WORST of them per
        -- effect; rows never multiply. A pre-modern row (no land class) reads none of
        -- this. The loader rejects a non-finite or out-of-range number, a non-boolean
        -- flag, and any key naming no class, terrain or effect.
        -- WEAR: the doc names the cells, not the rate; 1.5 is the authored first cut,
        -- the same step as the move rows.
        terrain_class = {
            infantry = {
                forest = { stealth = 1.5 },
                urban  = { stealth = 1.5 },
            },
            motorised = {
                mountain = { dismount = true },
                canyon   = { dismount = true },
                rift     = { dismount = true },
                marsh    = { blocked_unless_roaded = true },
                desert   = { move = 1.25 },
                forest   = { move = 1.25 },
                snow     = { move = 1.25 },
            },
            mechanised = {
                mountain = { dismount = true },
                canyon   = { dismount = true },
                rift     = { dismount = true },
                marsh    = { blocked_unless_roaded = true },
                forest   = { move = 1.25 },
                urban    = { fight = 0.85 },
            },
            light_armour = {
                mountain = { blocked_unless_roaded = true, fight = 0.60 },
                canyon   = { blocked_unless_roaded = true },
                rift     = { blocked_unless_roaded = true },
                marsh    = { blocked_unless_roaded = true },
                desert   = { move = 1.25, wear = 1.5 },
                forest   = { fight = 0.75 },
                urban    = { fight = 0.70 },
                snow     = { move = 1.5 },
            },
            armour = { -- medium armour
                mountain = { blocked_unless_roaded = true, fight = 0.50 },
                canyon   = { blocked_unless_roaded = true, fight = 0.60 },
                rift     = { blocked_unless_roaded = true, fight = 0.60 },
                marsh    = { blocked_unless_roaded = true, fight = 0.50 },
                desert   = { blocked_unless_roaded = true, fight = 0.70 },
                forest   = { move = 1.5, fight = 0.70 },
                urban    = { fight = 0.60 },
                snow     = { move = 1.25 },
            },
            artillery = {
                mountain = { blocked_unless_roaded = true },
                canyon   = { blocked_unless_roaded = true },
                rift     = { blocked_unless_roaded = true },
                marsh    = { blocked_unless_roaded = true },
                desert   = { move = 1.25 },
                forest   = { move = 1.5 },
                urban    = { fight = 0.80 },
                snow     = { move = 1.5 },
            },
            air_defence = {
                mountain = { blocked_unless_roaded = true },
                canyon   = { blocked_unless_roaded = true },
                rift     = { blocked_unless_roaded = true },
                marsh    = { blocked_unless_roaded = true },
                desert   = { wear = 1.5 },
                snow     = { move = 1.25 },
            },
        },
        -- OPEN GROUND EXPOSES EVERYONE: plains or highland with no concealing cover
        -- (none, grass, salt, snow, dunes) multiplies every unit's stealth by this.
        terrain_open_ground_stealth = 0.75,

        -- BL-596 / BL-1352 / BL-1445: a UNIT'S SUPPLY draws Logistic Points, never its
        -- march (Ben, 2026-10-28: movement takes no Logistic Points; a march is paid in
        -- days). Once a quarter each unit requests the QUANTITY of its supplies - its
        -- upkeep goods (unit_upkeep.goods_per_head x heads, above) plus what an HP refill
        -- draws (BL-1463: recruits.lp_per_recruit per recruit refilled) - at the tile it stands on, routed from
        -- its own nation's sources like a building's request and served ahead of
        -- production (NR-917). There is no second rate to author: one point admits one
        -- unit of goods, as a shipment's cargo does (LOGISTICS.md settled rule 3).
        --
        -- RETIRED BY BL-1843 (LP cost model): a unit's supplies now pay the haul BILL
        -- (bill_unit_supplies; LOGISTICS.md § A unit pays its haul from the nearest road), and
        -- nothing reads this rate. It stays parsed until the registry header drops it (owed).
        -- PRICE (historical). active_lp_credit_per_unit_distance is argued against
        -- logistics.base_cost_per_unit_distance.land (0.02, below) rather
        -- than guessed - same "credits per unit-distance" shape the convoy
        -- layer already prices with, doubled to 0.04 for an army's escort and
        -- coordination overhead. BL-1445: it prices the ACTIVE draw, which is the
        -- supply draw now ("an army in the field is priced in credits by active
        -- LP", LOGISTICS.md): credits = this x the points a unit's supply request was
        -- granted, charged to its nation each quarter. A 50-head infantry unit asks
        -- 50 x (0.00625 + 0.000875) = 0.356 points a quarter, so 0.014 credits - the
        -- march's old per-tile charge (8.0 credits for 200 heads a plains tile) is gone
        -- with the march's draw.
        active_lp_credit_per_unit_distance = 0.013333,

        -- BL-1449 (MILITARY.md § Air, Ben 2026-10-28): the air theatre. A FIRST CUT,
        -- authored inside the doc's characterisation; the same numbers are the C++
        -- defaults (src/world/air_params.hpp), so a harness registry flies what the
        -- game flies. UNITS: `air` and `ad_attack` are milli-HP a day at full
        -- strength; `soft` / `hard` milli-hits a day on the land round's scale (an
        -- infantry man's soft attack is 60 a round); `strategic` building condition
        -- per-mille a day; `recon` per-mille added to its side's hits; `range` tiles
        -- in a straight line from the airbase to a province's nearest tile.
        -- A wing assigned N provinces spends a day across them: its attack and the
        -- fire it takes over each are 1/N of a day's.
        -- BL-1430 (MILITARY.md § Sea): the four ship classes. Attack is milli-HP a day;
        -- a viewer's detection D finds stealth S at D / (D + S) a day; range is steps over
        -- water from an own port; pace is per-mille of a day per tile. Equal to
        -- default_sea_params (sea_params.hpp). A first cut; the sprint's closing reading tunes it.
        sea = {
            patrol_detection_permille = 1500,
            raid_take_permille_per_day = 100,
            sea_hold_share_permille   = 600,
            landing_days              = 3,
            landing_penalty_days      = 5,
            landing_penalty_permille  = 500,
            morale_per_hp_permille    = 1000,
            dock_morale_per_day       = 10,
            resume_hp_permille        = 700,
            resume_morale_permille    = 600,
            refit_ppm_per_quarter     = 66667, -- per econ tick, a month (BL-1642: a third of the quarter's 200000; the key keeps its name)
            bomb_hp_per_hit_permille  = 10000,
            refit_goods               = { steel = 1.0, machinery = 0.333333 }, -- a month's full refit (a quarter 3.0 / 1.0, BL-1642)
            ship_upkeep_goods         = { refined_fuel = 1.333334 }, -- x2 (Ben, 2026-12-22); -- per ship per month (a quarter 2.0)
            classes = {
                submarine = {
                    hp = 60, attack = 3000, detection = 20, stealth = 600, range = 40,
                    days_per_tile_permille = 700, muster_days = 180, crew = 20, hire_cost = 2400.0,
                    hire_goods = { steel = 4.0, machinery = 3.0, computers = 2.0 },
                    missions = { "raid" },
                    targets = { "capital", "transport" },
                },
                destroyer = {
                    hp = 80, attack = 2000, detection = 200, stealth = 50, range = 25,
                    days_per_tile_permille = 400, muster_days = 180, crew = 30, hire_cost = 1800.0,
                    hire_goods = { steel = 5.0, machinery = 3.0, computers = 1.0 },
                    missions = { "patrol", "escort", "raid", "blockade" },
                    targets = { "submarine", "destroyer", "capital", "transport" },
                },
                capital = {
                    hp = 200, attack = 6000, detection = 50, stealth = 30, range = 30,
                    days_per_tile_permille = 500, muster_days = 360, crew = 100, hire_cost = 7000.0,
                    hire_goods = { steel = 14.0, alloys = 4.0, machinery = 6.0, computers = 2.0 },
                    missions = { "patrol", "escort", "raid", "blockade" },
                    targets = { "destroyer", "capital", "transport" },
                },
                transport = {
                    hp = 80, attack = 0, detection = 10, stealth = 30, range = 30,
                    days_per_tile_permille = 600, muster_days = 135, crew = 20, hire_cost = 1400.0,
                    capacity = 2,
                    hire_goods = { steel = 6.0, machinery = 2.0 },
                    missions = {},
                    targets = {},
                },
            },
        },

        air = {
            bombing_penalty_permille = 700, -- at share 0 a side's bombing lands at 30 %
            march_slow_permille      = 500, -- at share 0 a march step costs 1.5x
            reveal_share_permille    = 500, -- a share above this reveals the other side's units
            recon_cap_permille       = 500, -- recon raises a side's hits by at most +50 %
            ad_attack                = 1000, -- one air defence unit: 1 HP a day to each wing over it
            repair_permille_per_day  = 4,   -- a bombed building regains 0.4 % a day
            repair_goods_per_permille = { steel = 0.05, machinery = 0.02 },
            wing_upkeep_goods        = { refined_fuel = 0.666666 }, -- x2 (Ben, 2026-12-22); -- per wing per tick (month; a quarter 1.0), at its airbase
            classes = {
                fighter = {
                    hp = 100, air = 2000, superiority_permille = 1000, range = 15,
                    ad_vulnerability_permille = 700, muster_days = 135, hire_cost = 1800.0, crew = 20,
                    hire_goods = { alloys = 4.0, computers = 3.0, machinery = 2.0, refined_fuel = 2.0 },
                    missions = { "superiority" },
                },
                multirole = {
                    hp = 100, air = 1500, superiority_permille = 600, soft = 80, hard = 60,
                    range = 12, ad_vulnerability_permille = 1000, muster_days = 135, hire_cost = 2200.0, crew = 24,
                    hire_goods = { alloys = 4.0, computers = 3.0, machinery = 2.0, ordnance = 2.0 },
                    missions = { "tactical", "superiority" },
                },
                bomber = {
                    hp = 140, strategic = 12, superiority_permille = 0, range = 40,
                    ad_vulnerability_permille = 1600, muster_days = 180, hire_cost = 3200.0, crew = 40,
                    hire_goods = { alloys = 6.0, computers = 3.0, machinery = 3.0, ordnance = 3.0 },
                    missions = { "strategic" },
                },
                helicopter = {
                    hp = 60, soft = 50, hard = 120, superiority_permille = 0, range = 6,
                    ad_vulnerability_permille = 1300, muster_days = 90, hire_cost = 1000.0, crew = 12,
                    hire_goods = { alloys = 2.0, machinery = 2.0, computers = 1.0 },
                    missions = { "tactical" },
                },
                drone = {
                    hp = 40, soft = 40, hard = 40, recon = 150, superiority_permille = 0, range = 10,
                    ad_vulnerability_permille = 1200, has_morale = false, muster_days = 90, hire_cost = 800.0, crew = 6,
                    hire_goods = { computers = 2.0, alloys = 1.0 },
                    missions = { "tactical", "recon" },
                },
                recon = {
                    hp = 80, recon = 300, superiority_permille = 0, range = 20,
                    ad_vulnerability_permille = 800, muster_days = 135, hire_cost = 1600.0, crew = 30,
                    hire_goods = { alloys = 3.0, computers = 4.0 },
                    missions = { "recon" },
                },
            },
        },

        -- BL-1453 (MILITARY.md § Recon, Ben 2026-10-29): land recon. The ATTACKER's
        -- hits on a defending unit scale by min(1, its recon stock / the unit's
        -- stealth); the defender always hits in full. The stock opens at the recon of
        -- the attacker's units that faced the tile a whole day and grows every day by
        -- the recon of its units in the battle, its adjacent units and its air. Recon
        -- and stealth are per unit, from the class table and the kit (unit_roster.cpp,
        -- unit_designs.cpp: infantry recon 14, stealth 40). The air's share is below;
        -- the same numbers are the C++ defaults (land_recon_params.hpp).
        recon = {
            recon_wing_points  = 40,   -- a recon-class wing over the province: a light armour unit's worth
            wing_points        = 10,   -- any other wing active over it: an infantry unit's worth
            superiority_points = 20,   -- the side flying superiority there, x its share
        },
    },

    -- BL-350: the procurement/contract seam — "a build order placed with
    -- someone else", BL-095's shape with materials drawn against the
    -- SUPPLIER's market and the output delivered to the BUYER's pool.
    -- First-cut authored constants; retune by playtest.
    procurement = {
        deposit_fraction       = 0.25, -- debited at accept_quote; remainder paced across lead_time_ticks
        base_lead_ticks        = 6.0, -- months (BL-1642: two quarters)
        reputation_floor       = -5.0, -- request_quote declines below this; 0 for an unseen pair
        reputation_on_complete = 1.0,
        reputation_on_cancel   = -2.0,
        -- BL-392: what a commitment buys, and what the distance costs. The
        -- discount is asymptotic in the order size; the freight is paid to the
        -- supplier (a transfer), and only when the goods cross bodies.
        volume_discount_max           = 0.15,
        volume_discount_half_quantity = 100.0,
        offbody_freight_fraction      = 0.05,
    },

    -- BL-644: the space_programme budget line's purchase lumps — government
    -- satellite launches, the tenth budget line and space goods' first real
    -- buyer. A nation with weight on the line buys these quantities from a
    -- named supplier's pool at the supplier market's own price (procurement's
    -- basis — never an order on the open market), and the goods are CONSUMED:
    -- the satellite launched. Each lump is whole-or-nothing (NATIONS.md: state
    -- demand arrives in LUMPS), so these sizes set how much treasury a nation
    -- banks before a purchase fires — bigger lumps, rarer and louder state
    -- demand. First-cut figures sized against the recipe scale (both goods are
    -- produced ~1.0/tick per plant) and spacecraft_components' ~1.44 base
    -- price; retune by playtest. The loader rejects a non-finite or negative
    -- value by key; an absent key (or table) keeps the zero default, which
    -- derives no purchase at all.
    space_programme = {
        -- BL-1630: THE LUMPS ARE OFF (0). A launch is real now (BL-1582): it buys
        -- its lot off the home shelf and puts an asset in orbit. The lump bought
        -- the same goods off ANY shelf holding a whole one and consumed them with
        -- nothing launched, in the nation step BEFORE the space pick - so every
        -- lot a shelf gathered was eaten first (seed 0 with the standing bid on:
        -- 80 lumps bought 1983-2000 - 59 of propellant, 21 of components - and 0
        -- launches). The space programme buys its goods through its launches.
        -- Was 25 / 50.
        components_lump = 0.0, -- spacecraft_components per purchase
        propellant_lump = 0.0, -- propellant per purchase
        -- BL-1637 (SPACE_ASSETS.md § Boost): the standing launch-lot bid
        -- (BL-1630's standing_lots) is retired. A staffed pad is the space
        -- programme's goods buyer now: its daily intake draws components and
        -- propellant off its own market's shelf and banks them as boost
        -- (space_asset_params::boost_per_day, boost_cap).
    },

    -- BL-1335: taxes and Discontent (docs/politics/NATIONS.md § Taxes and
    -- Discontent, Ben 2026-10-16). Each quarter a nation takes rate_<tier> of
    -- the operating profit (money-loop income less every outflow, floored at 0)
    -- of each firm headquartered on its ground — a transfer into its treasury.
    -- Every nation opens at tier III, the neutral tier. pressure_<tier> is the
    -- Discontent added per quarter (negative ebbs); binary fractions so tier IV
    -- reaches the 0.5 bite threshold in exactly 8 quarters (two years) and
    -- tier V in 4. Above the threshold every building on the nation's ground
    -- loses max_penalty x (D - threshold) / (1 - threshold) of its output.
    -- ai_headroom: an AI nation never steps to a tier whose one-year
    -- projection carries Discontent past threshold - headroom. Loader bounds:
    -- rates, threshold, penalty, headroom finite in [0, 1]; pressures in [-1, 1].
    tax = {
        rate_1 = 0.00, rate_2 = 0.05, rate_3 = 0.10, rate_4 = 0.15, rate_5 = 0.20,
        -- Per month (BL-1642): a third of the quarter's pressures, so tier IV still
        -- reaches the bite threshold in two years (24 months) and tier V in one.
        pressure_1 = -0.041666667, pressure_2 = -0.020833333, pressure_3 = 0.0,
        pressure_4 = 0.020833333, pressure_5 = 0.041666667,
        bite_threshold = 0.5,
        max_penalty    = 0.15,
        ai_headroom    = 0.0625,
    },

    -- BL-1608 (rival far-space AI; AI_OPPONENT.md § 11, "Rival nations go to
    -- space as the player does", Ben 2026-11-10): the far-space pick's dials,
    -- read over the C++ defaults in nation_ai_params (nation_ai.hpp), so an
    -- absent key keeps them. Every other economy.nation_ai key stays at its
    -- struct default. Loader bounds: integers, rejected by name when outside.
    nation_ai = {
        -- Off-world bases a rival founds toward, by Lander. [0, 1024]
        far_space_bases_max            = 1,
        -- BL-1927: how much better another boost method or arrivals setting must read, as
        -- a share of the standing one, before a rival changes a pad. At base prices the
        -- nearest two methods stand 9.7% apart, so 0.08 still takes each step up, and a
        -- month's price noise inside it changes nothing. [0, 1]
        far_space_pad_switch_margin    = 0.08,
        -- BL-1929: a rival orders food and water to its own base once either would last less
        -- than the first figure beyond the flight, and enough of both to last the second.
        -- An order reaches the shelf about three months after it is set, and rations rot 9% a
        -- month; seven months for ten thousand people is about one rocket's payload. [0, 120]
        far_space_base_low_months      = 4,
        far_space_base_fill_months     = 7,
        -- Armed hulls a rival keeps per nation it is hostile to, and its
        -- ceiling in all: a war is the reason to raise one. [0, 1024]
        far_space_warships_per_hostile = 2,
        far_space_warships_max         = 6,
        -- NR-1206, GRANTED (Ben, 2026-11-10): 1 keeps a rival's off-world base
        -- province garrisoned as its capital's is (corp_ai.cpp, the fronts'
        -- keep-home rule). [0, 1]
        far_space_keep_base_home       = 1,
    },

    -- BL-643: network upkeep — the logistics_maintenance budget line's
    -- consumer and the Infrastructure demand channel (MARKETS.md). Each tick a
    -- nation's road/hub network bills stone and timber at these rates
    -- (per road tile by level; per active port / inland hub), bought from a
    -- named supplier's pool at the supplier market's own price and CONSUMED —
    -- the repairs go into the roadbed. UNLIKE space_programme the claim is
    -- pro-rata (upkeep is continuous, not lumpy): a share short of the bill
    -- buys the funded fraction, so an over-authored rate degrades to "spend
    -- the whole logistics share" and can never overdraw a treasury. First-cut
    -- figures aimed at the measured stone glut (floored in 6 of 9 markets,
    -- 2026-09-01) — a mid-size nation at ~200 road tiles bills tens of units
    -- per quarter; retune by playtest against demand_census. The loader
    -- rejects a non-finite or negative value by key; an absent key (or table)
    -- keeps the zero default, which derives no draw at all.
    -- NR-1072 (Ben, 2026-10-24): RE-RATED TO WHAT THE WORLD PRODUCES. Summed
    -- over a world the first-cut rates billed 2-4x the stone and timber dug
    -- (seed 0: 2383 stone / 1191 timber a tick against ~640 / ~580), so the
    -- network bought every shelf dry and every Marketplace and Port starved of
    -- its own upkeep. Every rate is a TENTH of the first cut: seed 0's bill is
    -- then ~37% of the stone and ~20% of the timber dug - a real demand, not a
    -- drain (in-band calibration, logged). A nation buys only from its own
    -- markets (network_upkeep.cpp).
    -- Per month (BL-1642): a third of each per-quarter rate in the trailing comments.
    network_upkeep = {
        stone_track    = 0.0016667, -- stone per Track tile per month (a quarter 0.005)
        stone_road     = 0.005,     -- ...per Road tile (0.015)
        stone_highway  = 0.0133333, -- ...per Highway tile (0.040)
        timber_track   = 0.0008333, -- timber per Track tile per month (0.0025)
        timber_road    = 0.0025,    -- ...per Road tile (0.0075)
        timber_highway = 0.0066667, -- ...per Highway tile (0.020)
        stone_hub      = 0.1666667, -- stone per active port / inland hub per month (0.5)
        timber_hub     = 0.0833333, -- timber per active port / inland hub per month (0.25)
    },

    -- BL-1273: the research dials (RESEARCH.md § What is open; the conversion is
    -- documented on research_params in src/world/nation_tech.hpp). A nation's RP
    -- per quarter = base + credit x spend + credit_sqrt x sqrt(spend) + per
    -- University + per institute, and the research line spends only what its
    -- queue still owes. The SHAPE is these dials: base + sqrt (Ben, 2026-10-10).
    -- 200 RP a cost unit: an age is ~80 years (Ben, 2026-10-10); harness R0 measures it. The
    -- loader rejects a negative or non-finite value by key.
    -- BL-1642 (Ben, 2026-11-11): the tick is a month, so every RP rate is a third of its
    -- per-quarter figure (sqrt term: 10 / sqrt(3), because the spend it reads is a third
    -- too) and the RP unit triples - research costs three times the 2026-10-10 price.
    -- BL-1650 (Ben, 2026-11-13; RESEARCH.md § Research points): RESEARCH IS FREE. Every
    -- nation earns a 100 RP base a month; a running institute adds 5% of it and a
    -- University 10%; no credit buys RP (both line terms 0, so the line spends nothing)
    -- and the economy source is retired (rp_per_economy_unit 0). The comments below
    -- record the superseded dials.
    -- Ben, 2026-12-02: the base is SIX TIMES 100. At 100 no rival held Rocketry before 2024
    -- or launched by 2040 (virtual playtest, 16 seeds); at 600 the first launch reads 1995,
    -- the first station 2005 and the median major holds half the tree by 2000. The two
    -- building shares keep their ruled 5% and 10% of the base.
    research = {
        base_rp_per_nation          = 600.0, -- a month (Ben, 2026-12-02; was 100)
        rp_per_research_credit      = 0.0,
        -- BL-1305 (sprint 53): 20 -> 10. Real treasuries (BL-1298) made the
        -- concave term outrun the band (median 14 quarters, p10 7); re-fit in band
        -- (nation_tech_harness R0, 16 seeds, 32 q): sqrt 20: p10 7 p50 14 p90 25 |
        -- 12: 11/18/27 | 10: 12/20/28 | 8: 14/22/28. Base 120 kept (Ben's).
        rp_per_research_credit_sqrt = 0.0, -- retired (Ben, 2026-11-13; was 10 / sqrt(3) a month)
        rp_per_university           = 60.0, -- 10% of the base a month (Ben, 2026-11-13; was 10 on the 100 base)
        rp_per_institute            = 30.0, -- 5% of the base a month (Ben, 2026-11-13; was 5 on the 100 base)
        -- Ben, 2026-12-10 (BL-1872): a node costs its TIER BASE x this unit - no ring
        -- multiplier, no price index. The age's cost units fell 1160 -> 398, so the unit
        -- rose 600 -> 1750 (x2.9) to keep the Digitisation age's length.
        rp_per_cost_unit            = 1750.0, -- (Ben, 2026-12-10; was 600, x3 of 200 on 2026-11-11)
        -- BL-1324 (rising tech prices; RESEARCH.md § Cost, Ben 2026-10-15): node
        -- prices rise through the age and RP grow with the economy. The price is
        -- calibrated to the MEDIAN nation's RP growth (nation_tech_harness --age 80,
        -- R4, 16 seeds): the median nation has no firms of its own, so it grows only
        -- through the research line, ~0.5% a year from 1970. Faster prices slow it.
        -- RETIRED (Ben, 2026-12-10, BL-1872): the cost no longer reads the index, so
        -- the dial is held at 0 and the index reads flat. Was 0.005.
        price_growth_per_year       = 0.0,
        rp_per_economy_unit         = 0.0,   -- retired (Ben, 2026-11-13; was 0.03 RP a tick per credit of filed income)
        -- BL-1612 (ERAS.md § Era 1 -> Era 2 gate, condition 3): the propellant a
        -- market on the home body must hold on its shelf before the Early Space
        -- tree opens to a nation.
        space_gate_min_propellant   = 1.0,
        -- BL-1606 (ERAS.md § Firsts): the one-time research grant, in RP, the
        -- first nation to do each space deed earns (first satellite,
        -- station core, off-world base, space convoy).
        -- 400 = two cost units at the age's opening price (rp_per_cost_unit),
        -- a bit over three quarters of base_rp_per_nation. Unmeasured first cut.
        space_first_grant_rp        = 3500.0, -- two cost units at the 1750 RP unit (BL-1872; was 1200 at 600)
    },

    -- BL-545/BL-546: the relational substrate's DECAY (sentiment.hpp). Each
    -- rate is the fraction of the remaining distance to neutral a dimension
    -- sheds per tick; the substrate was inert until this table existed.
    --
    -- Ben's ruling (NR-568, 2026-08-23): a cancellation is forgotten in NINE
    -- QUARTERS. One tick is one MONTH (BL-1642), so that is a HALF-LIFE of 27
    -- ticks, and the rate is authored from it rather than guessed:
    --
    --     rate = 1 - 2^(-1 / half_life_ticks) = 1 - 2^(-1/27) = 0.025345...
    --
    -- Authored as the RATE, not the half-life, because deriving it in-engine
    -- would put a std::pow on the tick (sentiment.hpp says why that is refused).
    -- Re-derive it from the line above if the ruling ever changes.
    --
    -- TRUST takes its own, slower half-life (Ben, 2026-11-03, NR-1129): 18
    -- quarters, 54 monthly ticks, 1 - 2^(-1/54) = 0.012754. At nine quarters no
    -- conduct between two nations reached the grievance edge; a betrayal is
    -- remembered longer than it is feared. A -2 Trust event is -1.0 within 5e-5
    -- after fifty-four ticks in float32, which the sentiment harness asserts.
    --
    -- Access decays at the SAME rate until something emits into it (BL-540 is
    -- the first nation->corp emitter); there is no separate ruling for it yet.
    -- The loader (recipe_registry.cpp) REJECTS either rate at load unless it is
    -- a finite number in [0, 1] — an authored rate is never clamped silently.
    --
    -- The factor weights are NOT authored here: contract_completed /
    -- contract_cancelled Trust weights are seeded from procurement's
    -- reputation_on_complete / reputation_on_cancel above (BL-546), and every
    -- other factor stays at zero until its emitter lands.
    --
    -- BL-573: contract_failed is the mercenary contract's own third terminal
    -- state (CONTRACTS.md § Q2 has no procurement analog to seed from, unlike
    -- the two above). Authored directly here at DOUBLE reputation_on_cancel's
    -- magnitude (-2.0) — a round, legible number that satisfies CONTRACTS.md's
    -- "failed... down hardest" ordering against contract_cancelled's "down,
    -- but less". Iterate by playtest; nothing else derives this figure.
    -- BL-628: the whole-firm buyout's price level (docs/economy/FINANCE.md
    -- § Whole-firm acquisition). The price is
    --
    --     max(0, book_value + multiple x trailing_net + balance)
    --
    -- where trailing_net is the mean filed `net` over the last EIGHT quarters
    -- (k_acquisition_trailing_quarters, components.hpp — a constant, because the
    -- window says how much history a price may read, which is a design statement
    -- rather than a price level).
    --
    -- One economy tick is one quarter, so `multiple = 8` is TWO YEARS of
    -- purchase against two years of observation: the buyer pays two years of
    -- what the last two years actually earned. Round and legible, and nothing
    -- else derives it — move it by playtest. It is authored here precisely so
    -- that tuning the acquisition market is a data change.
    --
    -- SIGNED and unclamped by design. A chronically loss-making firm prices
    -- BELOW its book value and should; the only floor is zero, and that floor is
    -- there because the price is a SINK (there is no modelled seller to pay a
    -- negative price to), not because book value is a redemption anyone could
    -- take — the prototype refunds nothing on demolition.
    --
    -- Rejected at load, never clamped, if it is not a finite number >= 0.
    acquisition = {
        multiple = 24.0, -- months of trailing net: two years (BL-1642; was 8 quarters)
    },

    sentiment = {
        -- BL-1642 (the tick is a month): the half-lives hold in calendar time, so they
        -- are counted in months - Trust 54 (18 quarters), Access and Alarm 27 (9).
        trust_decay_per_tick  = 0.012754, -- 54-month half-life: 1 - 2^(-1/54) (NR-1129's 18 quarters)
        access_decay_per_tick = 0.025345, -- 27-month half-life: 1 - 2^(-1/27)
        -- BL-1432 (RELATIONS.md § 6): Alarm, the third dimension, decays at the
        -- same nine-quarter half-life (1 - 2^(-1/9)); there is no separate ruling
        -- for it, so it takes the anchor the other two take.
        alarm_decay_per_tick  = 0.025345,
        -- BL-1432: a building whose authored build_cost reaches this is a LARGE
        -- SINGLE-SITE FACILITY for facility_visible. 450 picks the launchpad (500)
        -- and the airbase (450): the sites a rival cannot miss and has reason to
        -- fear. A university (400) is not. Calibration.
        alarm_large_facility_cost = 700.0,
        -- Every weight below is a FIRST CUT (BL-1458 / BL-1432, 2026-10-30): small,
        -- signed per RELATIONS.md § Who emits each factor, and calibration only.
        -- At a decay r a factor emitted EVERY tick at weight w and magnitude m
        -- settles at w*m/r; a one-off of weight w on Trust is half gone in fifty-four
        -- monthly ticks (eighteen quarters), on Access and Alarm in twenty-seven (nine).
        -- The Trust-negative weights are DOUBLED from the first cut (Ben, 2026-11-03,
        -- NR-1129): with them and the 18-quarter (54-month) Trust decay a sustained offence
        -- reaches the grievance edge (-15); at the first cut nothing passed -6.
        factors = {
            contract_failed = { trust = -8.0 },
            -- Magnitude: credits of cargo landed this tick between the pair, each
            -- way. 0.002 a credit: a pair landing 500 a quarter (~167 a month) settles
            -- near +13.2 Access and, at Trust's slower decay, near +26.1 Trust - the
            -- level is w x m / r, and both m and r are a month's (BL-1642).
            trade_conducted     = { access = 0.006, trust = 0.006, alarm = -0.006 },
            -- Lane W emits these from declare_war and the peace (BL-1459, BL-1428).
            hostility_declared  = { access = -5.0, trust = -10.0, alarm = 5.0 },
            war_declared        = { trust = -4.0, alarm = 3.0 },
            peace_concluded     = { trust = 3.0, alarm = -3.0 },
            province_ceded      = { access = -3.0, trust = -6.0, alarm = 3.0 }, -- per province
            friendship_accepted = { access = 5.0, trust = 5.0, alarm = -3.0 },
            -- Emitted when a nation enacts an embargo (embargo.cpp; RELATIONS.md § 3).
            embargo_imposed     = { access = -5.0, trust = -6.0 },
            -- Magnitude: men the observer lost. 1000 men lost is -4 Trust, +2 Alarm.
            force_used          = { trust = -0.004, alarm = 0.002 },
            -- Alarm's capability factors (§ 6) are emitted EVERY TICK, so each is
            -- authored as the Alarm it SETTLES AT per unit of magnitude
            -- (alarm_settles_at); the loader derives the per-tick weight as that
            -- level x alarm_decay_per_tick, so retuning the decay keeps the level.
            -- A subject's "Alarm toward you" nodes then scale the level (x0.99 for
            -- -1%), and its "decays N% faster" nodes divide it (x1.10 settles at
            -- 1/1.10 of it) — both by design.
            --   a technology's tell: per tell point (+10 settles at +10);
            technology_visible  = { alarm_settles_at = 1.0 },
            --   each large facility settles at +2 (the Nuclear Plant's "by 2");
            facility_visible    = { alarm_settles_at = 2.0 },
            --   each 1000 men on a shared front or inside the observer's ground: +1.
            border_force        = { alarm_settles_at = 1.0 },
            -- One-off, the tick a shipper stops landing cargo with the observer.
            trade_severed       = { alarm = 2.0 },
            -- Unrest has no store, so nothing emits this.
            unrest_visible      = { alarm = 0.0 },
            -- BL-1431 (MILITARY.md § Missiles): a tactical nuclear warhead fired,
            -- every other nation toward the firer, per warhead; the struck nation
            -- counts it twice (missile_params.hpp). SEVERE: +30 Alarm per observer
            -- is above the most one declaration of war can raise in any one row
            -- (war_declared 3 x 4.5 for eight goals x 2 on a border = 27).
            nuclear_used        = { trust = -15.0, alarm = 30.0 },
        },
    },

    -- A METHOD IS A BUILDING (Ben, 2026-12-17; PRODUCTION.md § Upgrades are buildings): no
    -- building switches its method, so BL-430's switch cost, its retool cooldown and the BL-079
    -- reflex switch are retired. What is left is the price of an upgrade: a building of its own,
    -- one tier above the method it names, and traded in for the tier below where one stands.
    recipe_switch = {
        -- An upgrade costs this times its tier below, credits and materials; built over a
        -- building of the tier below, that building's full cost comes off (a third is left).
        upgrade_build_mult = 1.5,
    },

    -- Player-placeable roads, now a three-tier ladder (BL-172; BL-147 shipped a single tier). A
    -- road is a per-tile mutation (raises tile.road_level, lowering its A* traversal cost), not a
    -- building — no maintenance/recipe, just an up-front placement cost. The tiers, by road_level:
    --   track (1)   — minor / low-throughput; traversal x0.67. The cheap reach investment.
    --   road (2)    — regular; traversal x0.50.
    --   highway (3) — high-throughput backbone; traversal x0.40 (diminishing returns).
    -- ("Throughput" is cost-discount, not a capacity cap — per-node capacity is out of prototype
    -- scope, SUPPLY.md.) Generation (BL-146/BL-172) lays Road/Highway between cities; the player
    -- places any tier and may upgrade in place. Cost mirrors a building's shape (credits +
    -- materials from the local market) but is far cheaper — a road tile is a small reach step.
    roads = {
        -- Credits tripled (Ben, 2026-12-10, BL-1869): 8.33/15/30 -> 25/45/90; steel unchanged.
        track   = { build_cost = 35.32, resource_costs = { steel = 3.0  } },
        road    = { build_cost = 65.64, resource_costs = { steel = 6.0  } },
        highway = { build_cost = 138.17, resource_costs = { steel = 14.0 } },
    },

    -- BL-365: the old BL-078 elastic nation-substrate model is GONE — the
    -- saturated background economy (GENERATION_STRATEGY.md) is now real
    -- background corporations (corporation_generation.cpp's
    -- generate_background_firms), producing and consuming through the normal
    -- recipe/workforce/market pipeline like any corp. What survives here is
    -- only the threshold the population-growth gate in
    -- run_economy_step still needs, to test whether a centre's consumption is
    -- broadly met before it levels up.
    population_growth = {
        -- BL-1163 (play villages decline): the gate's own demand_basket is
        -- RETIRED. The growth basket IS the household basket each centre bids
        -- (population_demand below: shared tranche + its band's tranche), read
        -- at the centre's own market as the share of that bid the last clear
        -- filled (POPULATION.md § Growth, decline and razing). Only the
        -- threshold stays here.
        -- POPULATION_GROWTH_RATE (Ben, 2026-11-10): the basket splits in two.
        -- The STAPLES (the shared tranche: food rations, agricultural produce,
        -- water) are the floor; the band's tranche above them is the bonus.
        growth_met_threshold = 0.50, -- staples fill a centre needs to grow
        -- Growth is an annual RATE, a quarter of it each quarter, anchored on
        -- Earth's history (POPULATION.md § Growth, decline and razing): the base
        -- falls in a line with the nation's qualification (the demographic
        -- transition), and the upper rungs' fill multiplies it.
        base_rate_raw       = 0.030, -- a year, at qualification 0 (Earth's late industrialisers)
        base_rate_qualified = 0.003, -- a year, at qualification 1 (the first industrialisers)
        consumer_bonus      = 0.50,  -- base x (1 + this x upper-rung fill)
        decline_rate        = 0.016, -- a year, below the staples or habitability floor (the old step's pace)
    },

    -- BL-617 (population migration; docs/economy/POPULATION.md § Migration).
    -- A deterministic monthly flow moves heads from low- toward high-
    -- attractiveness centres of ONE nation on each body (BL-1840, Ben
    -- 2026-12-06: no flow between nations, none from or to a stateless
    -- centre, each donor carrying its share of a head). First-cut-then-tune (NR-600):
    -- the shape is the design, every number here is a dial. The loader
    -- REJECTS out-of-range values (permille outside [0,1000], wage_weight
    -- non-finite/negative, selectivity below 1) rather than clamping.
    migration = {
        rate_permille         = 3.333333, -- share of a below-mean centre's heads seeking to move per month, the fraction of a head carried
        neutral_gate_permille = 250,  -- UNREAD since BL-1840 (no flow crosses a border); kept for the loader
        wage_weight           = 0.171429, -- 0.06 over the 0.35 every wage was cut to (Ben, 2026-12-24), so a wage draws as before: credits -> attractiveness on the clearing-wage signal
        qualified_selectivity = 1.5,  -- UNREAD since BL-1840 (qualification never moves); kept for the loader
    },

    -- BL-340/BL-365: background-industrial demand for the mid-chain processing
    -- goods real background firms alone would under-consume during the
    -- pre-game warm start / early game, before enough of them exist. Each
    -- market bids for the centres in its own catchment (BL-1226), so a body's
    -- pull is split across its markets, never granted whole to each.
    -- Deliberately excludes spacecraft_components — the militia's procurement
    -- contracts are that good's only intended buyer (BL-340).
    --
    -- BL-640 (2026-08-26): BANDED, NOT DELETED. All six goods are industrial —
    -- an ancient campaign could make none of them, and before this banding they
    -- were 79.8% of every modelled want at 0 CE. The whole basket therefore moves
    -- into an `industrial` row, so the pass injects nothing in the ancient band.
    -- It stays because it is still the stand-in for the Industry channel until
    -- BL-641 gives buildings a real upkeep goods vector; MARKETS.md property 1
    -- says a channel whose size is a constant is a stopgap, and this one is
    -- labelled one.
    background_demand = {
        -- No SHARED tranche: nothing this pass pulls is band-independent.
        demand_basket = {},
        baskets = {
            { era = "industrial", demand_basket = {
                silicon         = 0.20,
                refined_copper  = 0.20,
                ree_alloy       = 0.15,
                machinery       = 0.15,
                alloys          = 0.15,
                -- computers STAYS (2026-10-07, NR-981): the metropolis
                -- household rung that was to take it (BL-996) was cancelled
                -- unmerged, so this stopgap is still its only final buyer.
                computers     = 0.15,
                -- spacecraft_components intentionally absent — militia-only demand.
            } },
        },
        demand_elasticity = 0.80,
        elasticity_min     = 0.30,
        elasticity_max     = 2.50,
        demand_scale       = 0.333333, -- a month's demand: a third of the quarter's 1.00 (BL-1642)
        -- BL-1217 lever D (Ben, 2026-10-07: adopted): the basket DRAWS its bid
        -- off the market's shelf after the households' draw (no money moves,
        -- no ceiling). MARKETS.md step 3 / step 12.
        consumes           = true,
    },

    -- BL-368 (2026-08-11): the real per-centre population demand basket,
    -- generalising the BL-190 flat agricultural_produce-only stub. Same
    -- price-elastic shape as the substrate model above, but population is a
    -- pure CONSUMER — no supply term. DEMAND = pcc.scale × demand_scale ×
    -- basket[r] × elasticity(price). Read by inject_population_demand
    -- (market_clearing.cpp), called from clear_markets after its demand reset.
    --
    -- BL-640 (2026-08-26): THE BASKET IS ERA-BANDED, through the same `era`
    -- field and the same era_permits mask recipes have carried since BL-433.
    -- Recipes were banded; the baskets were not, so a basket authored in
    -- industrial goods left an ancient campaign wanting three things it could
    -- never make (clean_water, consumer_goods, medical_supplies — census:
    -- MARKETS.md § Demand channels, property 2 states the rule).
    --
    -- The split is by PRODUCIBILITY, not by taste. `demand_basket` below is the
    -- SHARED tranche: subsistence, which every band both wants and can supply
    -- (food_rations has an ancient recipe; agricultural_produce and water are
    -- deposits, band-independent by construction). Each `baskets` row is the
    -- band's own value chain on top of it.
    --
    -- THE TWO TRANCHE TOTALS WERE EQUAL IN UNITS (0.75 each), and BL-655 found
    -- that unit equality was measuring the wrong thing. A unit of ancient cloth
    -- (base 3.7) and a unit of industrial consumer goods (base 12.0) are not
    -- comparable quantities, so "0.75 = 0.75" made two very different costs of
    -- living look identical. Priced out at base_price — the only cross-band
    -- comparable measure the world has — the ancient household cost 3.12 credits
    -- per scale point against the industrial household's 6.15. HALF. The band was
    -- changing how much it costs to live, which is exactly what BL-640 said the
    -- band must NOT do.
    --
    -- SO THE INVARIANT IS RESTATED IN CREDITS, and it is the answer to
    -- POPULATION.md § Open items' "the cost of living — how much it costs a head
    -- to live". The two band tranches now cost the SAME at base price:
    --
    --     ancient    0.25x3.7 + 0.20x3.4 + 0.15x7.2 + 0.15x2.9      (cloth, ceramics,
    --              + 0.30x4.0 + 0.25x4.3 + 0.50x1.5  = 6.145 cr      leather, dressed stone,
    --                                                                charcoal, planks, timber)
    --     industrial 0.35x3.0 + 0.25x12.0 + 0.15x14.0 = 6.150 cr
    --
    -- 0.08% apart, and DERIVED from the industrial tranche rather than picked —
    -- re-derive if world_gen.lua's base_price table moves. Add the shared tranche
    -- (4.65 cr) and a head costs 10.80 credits per scale point to keep alive in
    -- either band. The UNIT totals are now 1.80 ancient against 0.75 industrial:
    -- an ancient household buys 2.4x as many things, each of them far cheaper,
    -- which is what a pre-industrial basket of bulk fuel and timber should look
    -- like next to a basket of medical supplies.
    --
    -- WHY THIS WAS RETUNED AT ALL (BL-655). Banding the baskets correctly took
    -- the generated world from 584 buildings / 104 corps to 261 / 64, because
    -- Pass 6 (CORPORATION_GENERATION.md § Pass 6) had been sizing background
    -- firms against a demand that included six industrial goods the ancient band
    -- structurally cannot produce. Ben's ruling: keep the fix, retune density up.
    -- The lever taken is THIS one — the world consumes more per head, so more
    -- firms are supported at the same ~90% coverage and prices hold. Pass 6's
    -- target fraction was deliberately NOT raised: that reaches the same count by
    -- making the world overproduce, and buys density with gluts.
    --
    -- ERA IS ONLY THE FIRST HALF of the ladder POPULATION.md § Population demand
    -- describes — era decides which value chain, STRATUM decides how far up it.
    -- The stratum half is not authored here: this pass still scales one basket
    -- by pcc.scale linearly. A future stratum gate is a second field on these
    -- same rows, not a second table.
    population_demand = {
        -- The SHARED (`any`) tranche: per-scale-point weight per resource, wanted
        -- in every band. Unlisted resources get 0.
        demand_basket = {
            food_rations          = 0.60, -- population primary (replaces the old flat agri stub)
            agricultural_produce  = 0.20, -- direct consumption, lighter than the processed staple
            water                 = 0.30, -- life support
        },
        baskets = {
            -- The ancient household. The terminal artisan goods the 0 CE roster
            -- ALREADY PRODUCES and, before this row, nobody bought: ceramics,
            -- dressed_stone and leather each sat in the census's
            -- "produced in-band, NO market sink" list. Cloth leads because
            -- clothing is the largest recurring artisan want; dressed stone is
            -- the household's share of building, distinct from BL-642's
            -- construction draw.
            --
            -- BL-655 added the FUEL AND TIMBER lines. They are not padding to
            -- reach a firm count: a pre-industrial household's largest recurring
            -- volume after food is what it burns, and this basket had no fuel
            -- line at all. charcoal is the worked fuel (a kiln's output, dearer
            -- than the wood it comes from); timber is the raw one — firewood,
            -- the poorest household's whole fuel bill — and is why timber is the
            -- second-heaviest line here by weight and one of the lightest by
            -- cost; planks are furniture, roofing and repair, the worked-wood
            -- counterpart to dressed_stone's worked stone.
            --
            -- WHAT WAS DELIBERATELY LEFT OUT, and it bounds this retune: `tools`
            -- and `trade_goods_misc` are both real ancient household goods, both
            -- produced in-band, and both currently RED in chain_depth's
            -- unsubstantiated list — naming either here would close a red and add
            -- another tranche of background firms. They are not named because
            -- another item already owns their buyer: BL-590 (a construction
            -- material draw) for tools, BL-647 (endemic luxury demand) for
            -- trade_goods_misc. Taking a good whose demand another item owns is
            -- how a tuning change quietly becomes someone else's design.
            { era = "ancient", demand_basket = {
                cloth         = 0.25,
                ceramics      = 0.20,
                leather       = 0.15,
                dressed_stone = 0.15,
                charcoal      = 0.30, -- the worked fuel: cooking and heat, every day
                planks        = 0.25, -- furniture, roofing, repair
                timber        = 0.50, -- firewood and unworked building wood; cheapest line, largest volume
            } },
            -- The industrial household: the BL-368 habitability tranche, moved
            -- here UNCHANGED in both membership and weight. Nothing about the
            -- industrial arc's demand is retuned by BL-640 — only the band it
            -- is confined to.
            { era = "industrial", demand_basket = {
                clean_water      = 0.35,
                consumer_goods   = 0.25,
                medical_supplies = 0.15,
            } },
            -- BL-1891 (Ben, 2026-12-12; POPULATION.md § Computers join the rungs): no
            -- household buys computers until its nation holds the Internet (Packet
            -- Networks); then every centre of scale 2 and up does. A GATED row: the
            -- registry keeps it out of its fold and the injector adds it per centre.
            -- Scale 2 and 0.30 (Ben, 2026-12-28: "increase the passive demand for computers on
            -- unlock"), was scale 3 and 0.15: a nation of towns had no home buyer at all.
            { era = "industrial", mechanic = "internet", min_scale = 2, demand_basket = {
                computers        = 0.30,
            } },
            -- BL-1867 (Ben, 2026-12-11; POPULATION.md, rungs 2 and 4): towns buy
            -- cars. Scale 2 and 0.25 (Ben, 2026-12-28: "and also for automobiles from the start of
            -- the game"), was scale 4 and 0.04: one centre in a whole world reached that rung, and
            -- it wanted a twentieth of a car a month. At 0.25 one works on 14 scale points of towns
            -- nets 10 to 17 a month, near a six-year payback; at 0.40, with computers at 0.50,
            -- households outbid the works for its computers and it stood idle.
            -- Scale 1 (Ben, 2026-12-28: "still extremely low"): in the March 1980 save 7 of 67 of the
            -- player's centres reached scale 2. Their markets' want at base price goes from about 2 to
            -- 6 cars a month, one works' output, and that works nets about 17 a month.
            { era = "industrial", min_scale = 1, demand_basket = {
                automobiles      = 0.25,
            } },
            { era = "industrial", min_scale = 4, demand_basket = {
                refined_fuel     = 0.20,
            } },
            -- Everyday luxuries (Ben, 2026-12-24: "widen the resources wanted by consumers to
            -- include things like tobacco and spices"; POPULATION.md, rungs 2 and 3): towns smoke,
            -- season and drink coffee, cities also buy furs - by HEADCOUNT, beside the
            -- wealth-scaled craving in endemic_demand. Gated rows, so a good that grows in one
            -- region never holds back a centre's growth, which reads the ungated basket alone.
            -- Weights: 0.25, the consumer goods line's. At 0.10 no nation grew any over six years
            -- (the glut forecast reads the local market's want alone); at 0.25 tobacco was grown;
            -- 0.50 and 1.00 added nothing more. First cuts.
            { era = "industrial", min_scale = 2, demand_basket = {
                tobacco          = 0.25,
                spices           = 0.25,
                coffee           = 0.25,
            } },
            { era = "industrial", min_scale = 3, demand_basket = {
                furs             = 0.25,
            } },
        },
        demand_elasticity = 0.80, -- exponent on (base_price / price); matches the substrate shape
        elasticity_min    = 0.30,
        elasticity_max    = 2.50,
        demand_scale      = 0.333333, -- a month's demand: a third of the quarter's 1.00 (BL-1642)
    },

    -- BL-647 (2026-09-01): ENDEMIC LUXURY DEMAND — the Endemic trade channel
    -- (docs/economy/MARKETS.md § Demand channels; the goods are
    -- docs/economy/RESOURCES.md § Mercantile). Tobacco, spices, coffee and furs
    -- were on the roster, extractable, priced — and wanted by nothing at all.
    -- This is the buyer they were authored for: a household pull that scales
    -- with a nation's WEALTH (treasury + positive corp balances domiciled
    -- there) rather than its headcount, flavoured per (nation, good) by a
    -- seeded campaign-fixed preference so different nations crave different
    -- luxuries. The asymmetry is the design, not a detail: it makes the trade
    -- route directional by construction — extract where it grows, sell where
    -- the money is. Read by inject_endemic_demand (market_clearing.cpp),
    -- called from clear_markets beside the two baskets above.
    --
    -- The basket lives in the SHARED tranche: luxuries are deposits, band-
    -- independent by construction (the same argument that puts
    -- agricultural_produce and water in population_demand's shared tranche) —
    -- the fur and spice trade is period in 0 CE and persists in 1960. A world
    -- only carries the luxuries its biosphere rolled (2-3 of the four); an
    -- absent one is priced nowhere and its weight is inert on that world.
    --
    -- WEIGHTS: spices and coffee lead — RESOURCES.md prices spices as the
    -- highest value-to-mass good of the set and coffee as the scarcest/widest-
    -- margin, so their craving weight matches their authored character; tobacco
    -- and furs are the bulkier, broader habits. wealth_scale converts credits
    -- of national wealth into demand units per basket-weight point: measured
    -- on the generated fallback-priced world (endemic_demand_harness E6,
    -- 2026-09-01), national wealth is a few thousand credits per nation, so
    -- 0.01 puts a wealthy nation's per-luxury pull in the single-digit units —
    -- visible beside a household staple line, nowhere near dominating it.
    endemic_demand = {
        demand_basket = {
            tobacco = 0.20,
            spices  = 0.30,
            coffee  = 0.30,
            furs    = 0.20,
        },
        demand_elasticity = 0.80, -- the population basket's elasticity shape, reused
        elasticity_min    = 0.30,
        elasticity_max    = 2.50,
        wealth_scale      = 0.01, -- credits of national wealth -> demand units a month (a quarter 0.01, BL-1642)
        preference_spread = 0.90, -- craving in [0.1, 1.9): near-ignore to near-double
    },

    -- BL-442 (2026-08-17): THE price band. A market price is anchored to its
    -- rarity-derived base_price and pushed by the tick's supply/demand ratio
    -- (damped sqrt elasticity), then clamped to this band and eased toward it by
    -- an EMA. Read by resolve_price (market_clearing.cpp) AND by the BL-181
    -- workforce auto-solver's forward price estimate (wf_target_price,
    -- economy_system.cpp) — until BL-442 those were two hand-synchronised
    -- constexpr copies of the same two numbers.
    --
    -- STEP 2 (2026-08-17): the CEILING is now DERIVED, not authored. Ben's
    -- requirement is that scarcity must price high enough to cross the margin for
    -- a nearby market, so inter-market trading exists from day 1. That makes the
    -- ceiling a function of the haulage the supply layer already charges:
    --
    --     ceil_mult * base_price  >  base_price + haulage_per_unit
    --     ceil_mult               >  1 + haulage_per_unit / base_price
    --
    -- MEASURED, not assumed (tools/verify/haulage_measure.cpp, 5 seeds of the real
    -- generated world): per-unit haulage from a market to its NEAREST market
    -- neighbour is median 0.70, p90 1.67, max 4.83 credits. The cheapest good
    -- carrying a base price is 0.60. The BINDING case — worst haul, cheapest
    -- good — is therefore
    --
    --     ceil > 1 + 4.83 / 0.60 = 9.06   ->  10.0, the next round number above it
    --
    -- SUPERSEDED (Ben, 2026-12-24): the ceiling is 5.0, authored below this figure. At 10 a
    -- seller into an empty market bought at base and sold near ten times it, and trades paid
    -- five times what they cost. The haulage below is an old measure: on today's router the
    -- worst nearest pair needs 1.69 (MARKETS.md § Where the ceiling comes from), so 5.0 covers it.
    --
    -- 4.0 satisfied only the MEDIAN neighbour pair (needs 2.16) and just barely
    -- the p90 (needs 3.79); it left the tail — the worst-connected market pair
    -- carrying the cheapest good — permanently unservable. 10.0 covers every
    -- nearest-neighbour pair measured, for every priced good.
    --
    -- The derivation is stated in full in docs/economy/MARKETS.md § The price band
    -- so it can be RE-DERIVED rather than trusted; re-run haulage_measure if the
    -- logistics costs, the map scale or the base-price table change.
    --
    -- THE FLOOR IS DELIBERATELY UNCHANGED. Ben's requirement derives a ceiling and
    -- says nothing about a floor. Lowering it would widen the arbitrage margin too,
    -- but only by cutting the revenue of producers already selling into a glut —
    -- the direction Sprint 19's falling numbers are already complaining about — and
    -- it would be an authored guess sitting next to a derived number, which is the
    -- exact confusion step 1 existed to remove.
    -- ===================================================================
    -- BL-654: THE BUYER'S RESERVATION CEILING lives in THIS family.
    --
    -- Ben's ruling, 2026-08-26: "Buy on the market, but at a threshold,
    -- buying is not allowed. This goes hand in hand with maximum and minimum
    -- prices for goods." It sits beside floor_mult / ceil_mult and not in
    -- upkeep because it is a statement about what a good is worth PAYING, not
    -- about who is buying — one number per world, read by every goods draw.
    --
    -- It is the exact mirror of the seller's floor_price (BL-386): both sides
    -- may decline a trade, neither may dictate one.
    --
    -- BL-1172 (Ben, 2026-10-03): "an army eats what its owner can buy at a
    -- FAIR price" (FINANCE.md § Standing-force upkeep). The ceiling is no
    -- longer derived to ADMIT what the draws were buying; it says what a
    -- buyer will pay, and above it the draw goes short and the shortfall rule
    -- weakens the unit IN PROPORTION to what it got. The old derivation
    -- (8.63 < mult < 10 -> 9.0, set so the dearest ration market still
    -- filled) is exactly what let upkeep goods be bought at ~3.5x (rations)
    -- and ~6x (ordnance) base and wind the field up (BL-1164, firm_attrition_
    -- trace: 211 -> 25 corps by tick 462 on seed 0).
    --
    --   reservation_mult = 2.0: a buyer pays up to TWICE what a good is worth
    --   at an even market (base). Dear, but a price a market that is being
    --   supplied reaches; dearer is heading for ceil_mult, the signal
    --   of a good nobody makes (MARKETS.md § Price resolution), and paying
    --   that is the insolvency the ruling exists to stop. Only 2.0 was
    --   measured; it is a first cut, and the trace is the tool to move it.
    --
    -- AND THE DRAW PAYS THE POSTED PRICE (Ben, 2026-10-03). A shelf draw
    -- checks the price standing on the shelf against this ceiling and is
    -- billed at that same price (components.hpp posted_price /
    -- shelf_admits; clear_markets) - never the price its own want resolves.
    --
    -- Read by EVERY goods draw: unit and building upkeep, processor inputs
    -- and construction (FINANCE.md § Standing-force upkeep). 0 switches the
    -- ceiling off: upkeep then never buys; processors and construction buy
    -- whatever the shelf holds, as before the ceiling existed.
    --
    -- RE-MEASURE RATHER THAN TRUST. Whenever base_price, ceil_mult or either
    -- upkeep basket changes, re-read demand_census R3 (what each good prices
    -- at) and firm_attrition_trace (what upkeep goods are PAID, and who
    -- survives) before moving this number.
    -- ===================================================================
    price_band = {
        floor_mult       = 0.25, -- lowest a price may fall, x base_price
        ceil_mult        = 5.0,  -- highest a price may rise, x base_price (Ben, 2026-12-24; was the derived 10, see above)
        -- RETIRED (Ben, 2026-12-11): "We already have maximum and minimum prices, if a
        -- building is not profitable, then it will hire fewer workers. I don't think we
        -- need a fair price ceiling." 0 is the authored OFF switch: every draw buys at
        -- the posted price, however dear, between floor_mult and ceil_mult. The notes
        -- above are the record of why it stood. Imports keep the price it gave them.
        reservation_mult = 0.0,
        import_mult      = 2.0,  -- an import's unit price, x base (MARKETS.md § An empty shelf imports)
        -- BL-1921: does the HOME WORLD, like every other body, import only what some
        -- building on it makes? FALSE: home imports freely (Ben, 2026-12-16, NR-1431;
        -- MARKETS.md § An empty shelf imports). No home building makes stone or timber,
        -- every industrial building's upkeep draws both, and a quarry costs timber while
        -- a timber camp costs stone, so TRUE stalls the home economy.
        -- Every other body keeps the rule at either value.
        imports_need_a_maker_at_home = false,
        -- BL-1172 (Ben, 2026-10-03, MARKETS.md § Price resolution): the shelf
        -- counts as supply only as far as it can sell — min(inventory, k x
        -- demand), k in econ ticks (one tick is a month, BL-1642; the sweeps
        -- below ran when a tick was a quarter). 0 = listings only.
        -- k = 0 BY MEASUREMENT (Ben, 2026-10-05, NR-972): with the shelf
        -- draining (households eat, BL-1196; it spoils, BL-1179), the sweep on
        -- market_viability's G5 row (seeds 0,43,10; pairs a market's
        -- households bid, play ticks 20-50, priced against a shelf >= 1 unit;
        -- water then perishable) read:
        --     k            0     1     2     4     8   | 0, no spoilage
        --     ceil+stocked 0.1%  0.0%  0.0%  0.0%  0.0% | 5.2%
        --     at ceiling   76.2% 76.6% 75.5% 76.1% 74.5% | 76.6%
        --     G3 firms     38.2% 21.3% 22.9% 22.9% 22.4% | 26.3%
        -- Spoilage alone takes the stocked-shelf ceiling to ~0, and every k
        -- above 0 cost firms; the remaining ceiling is EMPTY shelves, which no
        -- k reaches. Re-sweep once water is supplied (BL-1198, the Well).
        -- BL-1209 (Ben, 2026-10-07): the cap is now k x (demand + the want
        -- the ceiling silenced), and UNDER THAT RULE k = 1 (Ben, 2026-10-07,
        -- MARKETS.md § Price resolution). Swept at k = 0/1/2/4 on seeds
        -- 0/43/10/28/38 (market_viability, 400 ticks, pro-rata shelf on):
        --     k            0      1      2      4
        --     ceil+stocked 2.5%   0.0%   0.0%   0.0%
        --     G2 income    47.2%  50.8%  48.1%  51.6%
        --     G3 firms     88.9%  83.5%  83.5%  83.0%
        -- k = 1 is the smallest k that takes a consuming price at the ceiling
        -- against a stocked shelf to 0 and passes run-rate income.
        -- Every shelf opens the campaign at this many times what the settle left on it (Ben,
        -- 2026-12-22: "market stockpiles are too small across the board. They should be 5x
        -- larger"; MARKETS.md § The shelf economy).
        handoff_shelf_mult = 5.0,
        shelf_supply_ticks = 1, -- months (Ben, 2026-11-18: one month of demand; was 3, the quarter's k = 1 carried over by BL-1642)
    },

    -- ===================================================================
    -- BL-1179 (shelf spoilage) — MARKETS.md § The shelf spoils (settled
    -- 2026-10-05, NR-970). The share of each good on a market's SHELF that
    -- leaves it every economy tick (one tick = one quarter). Only the shelf
    -- spoils (a corp pool never does); nobody is charged (goods leave, no
    -- credits move). Applied after the households' draw, before the next read
    -- of the shelf's share of supply.
    --
    -- Every priced good carries a rate in (0, 1]; the loader REJECTS a zero,
    -- a negative, a rate above 1 and an unknown name (never clamps), and the
    -- app names any priced good missing here at campaign start.
    --
    -- FIRST CUTS, BY CLASS (then measured):
    --   perishable 0.25 / quarter — food, produce, clean water, medicine: two
    --              thirds of a shelf is gone within a year (half-life ~2.4 q).
    --   consumable 0.10 / quarter — fuels, power-adjacent stocks, consumer and
    --              organic goods: a third lost a year (half-life ~6.6 q).
    --   durable    0.02 / quarter — ores, metals, alloys, materials,
    --              components, and raw WATER (stored water does not rot like
    --              food; NR-972): ~8% a year (half-life ~34 q), never zero.
    -- ===================================================================
    -- PER MONTH (BL-1642): each rate is 1 - (1 - r_quarter)^(1/3), so a shelf loses the
    -- same share over a quarter as it did under the quarter tick: perishable 0.25 a
    -- quarter -> 0.091440 a month, consumable 0.10 -> 0.034511, durable 0.02 -> 0.006712.
    shelf_spoilage = {
        -- perishable
        agricultural_produce  = 0.091440,
        food_rations          = 0.091440,
        clean_water           = 0.091440,
        medical_supplies      = 0.091440,
        -- consumable: fuels and power-adjacent stocks
        coal                  = 0.034511,
        petroleum             = 0.034511,
        peat                  = 0.034511,
        refined_fuel          = 0.034511,
        charcoal              = 0.034511,
        propellant            = 0.034511,
        power                 = 0.034511,
        intelligence          = 0.034511, -- BL-1892: a grid good, as power
        construction_capacity = 0.034511, -- retired slot (BL-1438): spoils away any old-save stock
        -- consumable: consumer and organic goods
        consumer_goods        = 0.034511,
        tobacco               = 0.034511,
        spices                = 0.034511,
        coffee                = 0.034511,
        furs                  = 0.034511,
        hides                 = 0.034511,
        fibre                 = 0.034511,
        trade_goods_misc      = 0.034511,
        cloth                 = 0.034511,
        leather               = 0.034511,
        rigging               = 0.034511,
        -- durable: raw water (NR-972: stored water does not rot like food)
        water                 = 0.006712,
        -- durable: ores
        iron_ore              = 0.006712,
        silica                = 0.006712,
        copper_ore            = 0.006712,
        rare_earth_ore        = 0.006712,
        iron_nickel_ore       = 0.006712,
        platinum_group_metals = 0.006712,
        regolith              = 0.006712,
        -- durable: materials
        stone                 = 0.006712,
        timber                = 0.006712,
        sand                  = 0.006712,
        clay                  = 0.006712,
        ceramics              = 0.006712,
        dressed_stone         = 0.006712,
        planks                = 0.006712,
        -- durable: metals and alloys
        steel                 = 0.006712,
        iron_blooms           = 0.006712,
        silicon               = 0.006712,
        refined_copper        = 0.006712,
        ree_alloy             = 0.006712,
        alloys                = 0.006712,
        -- durable: components
        machinery             = 0.006712,
        computers           = 0.006712,
        spacecraft_components = 0.006712,
        ordnance              = 0.006712,
        tools                 = 0.006712,
        -- durable: the kit goods by kind (BL-1422)
        small_arms            = 0.006712,
        armoured_vehicles     = 0.006712,
        artillery_pieces      = 0.006712,
        guided_weapons        = 0.006712,
        drones                = 0.006712,
        airframes             = 0.006712, -- BL-1436
        ship_hulls            = 0.006712, -- BL-1527
        batteries             = 0.006712, -- BL-1891
        solar_panels          = 0.006712, -- BL-1891
        orbital_crystals      = 0.006712, -- BL-1893 (durable)
        superconductors       = 0.006712, -- BL-1893 (durable)
        helium_3              = 0.034511, -- BL-1893 (consumable)
        nanomaterials         = 0.006712, -- BL-1893 (durable)
        quantum_processors    = 0.006712, -- BL-1893 (durable)
        fusion_cells          = 0.034511, -- BL-1893 (consumable)
        antimatter            = 0.006712, -- BL-1894 (durable: held in its trap)
        rockets               = 0.006712, -- BL-1922 (durable)
        engines               = 0.006712, -- BL-1867 (durable)
        automobiles           = 0.006712, -- BL-1867 (durable)
    },

    -- ===================================================================
    -- BL-744 (Ben, 2026-09-02) — THE RECIPE MARGIN ANCHOR.
    -- docs/economy/PRODUCTION.md § The recipe margin anchor.
    -- ===================================================================
    --
    -- "The simplest way to do this is to ensure that all recipes (at base
    -- price) make a greater profit than marginal costs." Two halves, both read
    -- by tools/verify/recipe_margin at AUTHORING TIME against the three tables
    -- (recipes.lua, this file, world_gen.lua's base_price) — never against live
    -- resolved prices, which is BL-740's discipline applied to the whole roster:
    --
    --   M1  margin at base  >=  profit_over_marginal x marginal cost, per batch,
    --       marginal cost = inputs at base + base_wage / base_rate.
    --   M2  at the price FLOOR (price_band.floor_mult), a building staffed at
    --       typical_workforce still covers maintenance + goods upkeep + wages.
    --
    -- profit_over_marginal = 1.0 is Ben's sentence verbatim: profit at least
    -- equal to marginal cost, i.e. revenue at least twice it. It is DATA so the
    -- bar can move with a measurement rather than a re-edit of the harness;
    -- the harness prints the roster's count at 0 / 0.5 / 1 / 2 beside it.
    -- typical_workforce = 0.5 is what corporation_generation.cpp seeds every
    -- generated building with (default_workforce_assigned) — the staffing the
    -- world actually opens at, not a best case.
    --
    -- THE ANCHOR ROUTE AND THE ALTERNATES (NR-780, 2026-09-02). A good with
    -- several in-band routes is priced off its CHEAPEST route (lowest marginal
    -- cost per unit of primary output): that route must clear
    -- profit_over_marginal. Every other route must clear
    -- alternate_profit_over_marginal - 0.0 means "profitable at base", no
    -- more - and the floor half (M2) regardless, because the lights do not
    -- care which recipe is running. Demanding k = 1.0 of every route at ONE
    -- price would force every route to the same input cost, which erases the
    -- point of alternate methods (PRODUCTION.md § Alternate production
    -- methods): the easier route is meant to be easier.
    recipe_margin_anchor = {
        profit_over_marginal           = 1.0,
        alternate_profit_over_marginal = 0.0,
        typical_workforce              = 0.5,
        -- THE BUILDING RULE CAPS THE TOP TIERS (Ben, 2026-11-25; PRODUCTION.md § The recipe
        -- margin anchor): these goods are priced so their building earns twice its band's top
        -- (since 2026-12-24: a six-year payback), below what k = 1 would ask, so their anchor routes clear k_alt.
        -- tools/session/building_price_rule.lua derives the prices.
        rule_priced = {
            "machinery", "alloys", "consumer_goods", "propellant",
            "ordnance", "small_arms", "armoured_vehicles", "artillery_pieces", "guided_weapons",
            "drones", "airframes", "ship_hulls", "spacecraft_components",
            "solar_panels", -- BL-1891
            "intelligence", -- BL-1892
            "superconductors", "nanomaterials", "quantum_processors", "fusion_cells", -- BL-1893
            "antimatter", -- BL-1894
            "helium_3", -- the six-year payback prices it under k = 1 (Ben, 2026-12-24)
            "rockets", -- BL-1922
            "engines", "automobiles", -- BL-1867
        },
    },

    -- BL-263 (2026-08-11): spontaneous market emergence — a market appears the
    -- tick the first building completes on a body that has none, seeded from the
    -- home body's own prices rather than from nothing. See
    -- maybe_spawn_market (market_clearing.cpp) and
    -- docs/economy/MARKETS.md § Spontaneous market emergence.
    market_emergence = {
        price_distance_gain = 0.08, -- opening-price markup per AU from the home body
    },

    -- BL-095: construction is gated on local market supply. Each tick a build
    -- draws a quarter's share (90 / build_duration_days) of its materials as real market DEMAND (bids
    -- the price up, competes with population and other builds) and progresses at a
    -- rate set by how much of that need the market can supply:
    --   market supplies the full need   -> full speed (base build_duration_days)
    --   market supplies part            -> stretched, proportionally slower
    --   supplies less than 1/max_stretch -> paused until supply recovers
    -- so a starved build takes up to max_stretch × its base duration, then stalls.
    -- BL-1734 (Ben, 2026-11-22; FINANCE.md § Building operating cost): building profit is
    -- lowered across the board; with the construction curve below, a new building takes
    -- about twelve months of a major's net to afford from the opening. One scale on every
    -- type's `maintenance` below.
    operating_cost = {
        -- THE RUNNING COST: a share of its own authored credits a mine or works costs to run each
        -- month, on top of its type's maintenance. 0 (Ben, 2026-12-24): prices now carry the
        -- six-year payback (PRODUCTION.md § What a building costs and earns), and a flat charge on
        -- top of it tipped thin mines into loss. 0.005 before.
        running_cost_rate = 0.0,
        maintenance_mult = 2.0, -- the hybrid's profit half (Ben, 2026-11-22); x3 put 20 of 64 majors in the red
    },

    construction = {
        max_stretch = 10.0, -- longest a starved build stretches to (×base duration); below 1/max_stretch it pauses.

        -- THE OPENING COST CURVE (Ben, 2026-11-05 and 2026-11-07; PRODUCTION.md § What
        -- construction costs at the opening): a mine costs about six months of a major's
        -- net before research. What a LIVE build pays against the authored bills below;
        -- the extra lives mostly in materials, so a planned steel chain is the edge.
        -- Foundings stay on the authored bills: the curve never prices what ground opens with.
        -- BL-1734 (Ben, 2026-11-22): the hybrid's price half, x2.65 on both, so with
        -- maintenance x2 a mine costs about twelve months of opening net (was 2.0 / 4.75).
        credit_cost_mult   = 1.0,
        material_cost_mult = 1.0,

        -- BL-323 S2 — LOGISTICAL MAX BUILDING RANGE.
        -- The furthest a new building may sit from its nearest supply anchor (a
        -- city, a port, or an inland logistics hub), in the same weighted units
        -- the convoy A* pays: per-tile landform cost (plains 1.0 → mountain 2.0),
        -- discounted by road tier, averaged across each edge.
        --
        -- So ~24 means roughly two dozen tiles of easy roaded plains, or barely a
        -- dozen of trackless mountain. Remote ground is not forbidden — it is
        -- forbidden UNTIL you pay for a hub or a road to reach it, which is the
        -- decision the rule exists to create.
        --
        -- Negative disables the rule entirely (the pre-BL-323 behaviour).
        max_logistics_reach = 24.0,

        -- BL-323 S3 — BUILD TIME DEPENDS ON THE SITE. Three multipliers on the
        -- base build_duration_days, applied once at placement: landform reuses
        -- logistics.hpp's own cost function (no separate table to author here).
        --   site_time_reach_scale     — extra time (as a fraction of base) at the
        --     furthest placeable reach; 1.0 means a site right at the
        --     max_logistics_reach budget takes 2x base, one at an anchor takes 1x.
        --   site_time_stack_discount  — per-existing-building discount on a tile
        --     that already carries the same building type; 0.15 means the second
        --     site there takes 0.85x, the third 0.70x, ...
        --   site_time_stack_min       — floor on the stack discount.
        site_time_reach_scale    = 1.0,
        site_time_stack_discount = 0.15,
        site_time_stack_min      = 0.5,
        -- (No construction-capacity term: the system is retired - Ben,
        -- 2026-10-27, BL-1438 - and the two dials that stood here,
        -- capacity_per_build_tick and seed_capacity_per_building, are refused
        -- by name at load.)
    },
}

-- Logistics cost constants (BL-045 / BL-039 supply layer).
-- base_cost_per_unit_distance is multiplied by convoy distance × cargo_qty to
-- give the per-dispatch budget debit. Space is the most expensive, reflecting the
-- energy and infrastructure cost of leaving a gravity well.
--
-- BL-1194 (sea cheaper than highway; SUPPLY.md § Logistical cost, Ben 2026-09-15):
-- PER DISTANCE, A SEA LEG COSTS LESS THAN LAND ON A HIGHWAY. The rate is not the
-- per-tile cost on its own: the path a rate multiplies is terrain-weighted
-- (logistics.cpp tile_traversal_cost), and a water tile weighs 2.5 (sea_leg_cost)
-- against plains 1.0, while a Highway (road tier 3) cuts a land tile to x0.40.
-- Per tile, per unit:
--     land, plains, Highway   0.02  x 1.0 x 0.40 = 0.0080   (the ruling's yardstick)
--     land, plains, Road      0.02  x 1.0 x 0.50 = 0.0100
--     land, plains, no road   0.02  x 1.0        = 0.0200
--     sea, open water         0.002 x 2.5        = 0.0050   (< 0.0080: the ordering)
--     sea, on a sea lane      0.002 x 2.5 x 0.50 = 0.0025
-- The old 0.05 priced a sea tile at 0.125 - 15x a highway tile, 6x unroaded
-- plains - so a sea leg never won at any distance and BL-1186's port routes ran
-- only where no land path existed at all.
-- THE CROSSOVER (the design reading; re-state it whenever this rate, the 2.5
-- weight, the road multipliers or logistics.port_handling move). A sea route pays
-- handling twice (2 x 0.10 = 0.20 per unit), so it beats an equal-length land
-- haul once  0.20 / (land_tile - 0.0050)  tiles of sea are saved:
--     vs Highway  67 tiles | vs Road  40 tiles | vs Track (x0.67) 24 tiles |
--     vs unroaded plains  13 tiles  (against the 261-tile home circumference).
-- A short coastal hop still loses to a road; a long crossing wins. The BL-148
-- city discount on a land leg (up to 50%) can take a highway below the sea rate
-- again (0.0040): a road through cities is the one land haul sea never beats.
--
-- BL-1843 (LP cost model; LOGISTICS.md § Logistic Points): a SAME-BODY trade no
-- longer PAYS these rates, the port and station handling or the node discount -
-- it pays the Logistic Point bill. They still choose a convoy's legs and ports
-- (the router) and price the space lane. The bill's own constants - loading
-- 0.02, rate 0.01 per unit of effective distance, the port cut +400% and every
-- good's haul weight (RESOURCES.md § Haul weight) - are calibrated, BL-1843, and
-- live in src/world/lp_bill.{hpp,cpp} until the registry reads them from here.
logistics = {
    base_cost_per_unit_distance = {
        land  = 0.006667,
        sea   = 0.00066667,
        air   = 0.05,
        space = 0.333333,
    },

    -- BL-148 / BL-149: logistics-node discount. An intra-body convoy's haul cost is discounted
    -- for each logistics node its A* path crosses — population centres (BL-148, cities are free
    -- hubs) and player-built Inland Logistics Hubs (BL-149). A city discounts by its scale (tier
    -- 1–5); a hub by a flat amount. The total is capped so a route can never be free. Together
    -- with the generated road lattice (BL-146) this makes the world's cities a cheap network the
    -- specialist player plugs its remote extraction into.
    node_discount = {
        city_per_scale = 0.04, -- discount fraction per population-centre scale point on the path.
        hub            = 0.12, -- flat discount fraction per Inland Logistics Hub tile on the path.
        cap            = 0.50, -- ceiling on the summed node discount (fraction of the haul cost).
    },

    -- BL-995 (trade reaches for price; docs/economy/SUPPLY.md § A shipment): the
    -- auto-dispatch margin threshold. A (corp, market) pool's good is hauled to market d only
    -- when its net price there (price_d less the per-unit haul) beats the home price by more
    -- than dispatch_margin x home price. 0.05: a gap under 5% of the home price is noise —
    -- within one tick's price movement from a single clear — not a reason to move a cargo
    -- across a continent, and a haul chasing it would reverse on the next reprice. Never zero
    -- (the loader refuses a non-positive value and keeps the 0.05 default). First cut; measure.
    dispatch_margin = 0.05,

    -- BL-1186 (goods cross markets; docs/economy/SUPPLY.md § Logistical cost): the HANDLING
    -- fee, credits per unit of cargo at EACH port a cargo passes through -- at loading and
    -- again at unloading, independent of distance -- so a route with a sea leg pays it twice.
    -- It is what makes a short coastal hop lose to a road. 0.10 is a first cut: five plains
    -- tiles of land haul (5 x 0.02) per port, so a crossing pays ten tiles' worth to start.
    -- Measure; the loader refuses a negative or non-finite value and keeps 0.10.
    port_handling = 0.033333,

    -- BL-1255 (LOGISTICS.md § 4c, railways): a rail leg is priced per TRACK STEP
    -- (graded track: no terrain weight, no road discount), plus a handling fee at
    -- each station. SET BY MEASUREMENT (tools/verify/railway_harness --sweep,
    -- 2026-10-14, seeds 0-11, every ordered land pair of markets on the home body
    -- priced at one unit through price_market_leg). Pairs SERVED by a line (both
    -- centres within a land leg of path cost 15 of two joined stations), share on
    -- rail by all-road path cost at the chosen 0.0025 / 0.05:
    --     <10: 0/78   10-20: 6/83 (7%)   20-40: 24/37 (65%)   40-80: 14/14 (100%)
    -- and over EVERY land pair: <20 8/1030 (0.8%), 40-80 230/1051 (22%), 80-160
    -- 20/120 (17%) -- long hauls shift where a line serves them, short ones stay
    -- on the road. The neighbours: 0.0020/0.03 puts 9% of served <10 hauls on
    -- rail (short hauls detouring), 0.0035/0.05 leaves 57% of served 40-80 ones
    -- on the road. Against a Road (0.010 a plains tile) a step saves 0.0075, so
    -- the 0.10 of fees is repaid after ~13 tiles of line, before the station legs.
    -- Track: credits + steel per tile from the treasury, upkeep per tile per econ
    -- tick (Ben, 2026-10-13).
    -- RE-TUNED (sprint 53 economy pass): on seed 2 every 10-20 pair is served by a
    -- line and 36% of SHORT (<20) hauls rode rail at 0.0025 / 0.05. Fees up, step
    -- down keeps the rule (long shifts, short stays): railway_harness M, seeds
    -- 2 / 0 / 12 / 40, short-on-rail and long-on-rail:
    --   0.0025/0.05: 36.4% 89.7% | 4.8% | 3.7% | 0%   (before)
    --   0.0020/0.08: 13.6% 86.2% | 4.8% | 3.7% | 0%   (chosen: long 52 -> 50 of 58)
    --   0.0020/0.10:  9.1% 69.0% | 0%   | 0%   | 0%   (costs the long shift)
    --   0.0015/0.08 and 0.0018/0.07: 22.7% 86.2%
    rail = {
        cost_per_step         = 0.00066667,
        station_handling      = 0.026667,
        track_build_cost      = 13.5474,
        track_steel_per_tile  = 2.0,
        track_upkeep_per_tile = 0.009722, -- per tile per month (a quarter 0.25, BL-1642)
    },
}

print("[Lua] economy.lua loaded")
