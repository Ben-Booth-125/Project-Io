# Headless verification harnesses

C++ harnesses that verify pure `world/*` logic without the SDL/Lua/ImGui stack
(see memory `reference_headless_build`). They live outside `src/` so the CMake
`GLOB_RECURSE` does not pull them into the real build.

These are the cases behind the **`verifier-headless`** skill
(`.claude/skills/verifier-headless/`) — run them through it rather than re-deriving
the build commands. Adding a `tools/verify/*.cpp` here and naming it in that skill
is how a new headless check becomes a permanent, reusable asset.

Compile and run from the repo root, after sourcing the VS BuildTools `vcvars64`.

**Prefer the CMake target where one exists.** The hand-written `cl` recipes below name their
translation units explicitly, and that list **drifts stale as `world/*` grows** — a harness that
link-fails with `LNK2019` usually needs a TU added here, not a code fix (grep `src/world/*.cpp`
for the unresolved symbol's definition). The CMake tree cannot drift, because it globs:

```bat
cmake --build build --target <harness_name>
.\build\<harness_name>.exe
```

`price_band_harness` (BL-442) is CMake-only for a second reason: it is a **live-Lua** harness
(it links `recipe_registry.cpp` + `lua_state.cpp` + `lua54` on top of `io_world_obj`, and is
hand-declared in `CMakeLists.txt`), because its P2 row asks what the shipped
`scripts/economy.lua` actually delivers. Run it from the repo root — P2 writes a probe script
to `build_gen/verify/`, and the Lua loads are relative paths.

`haulage_measure` (BL-442 step 2) is CMake-only and live-Lua for the same reason, and must also
run from the repo root. It is the harness that *derives* the price ceiling `price_band_harness`
guards the plumbing of: it measures the per-unit haulage between adjacent markets in the real
generated world and prints the `ceil_mult` that follows. Report-only apart from a vacuity guard —
re-run it and re-derive `economy.price_band.ceil_mult` whenever the logistics cost table, the map
scale, or the `base_price` table changes.

`agent_seam_harness` (BL-412) is CMake-only for a third reason: it links two **`src/core`** TUs
the world superset deliberately excludes — `agent_protocol.cpp` (the `--serve` line protocol,
shared with `run_serve`) and `agent_seam.cpp` (the rendered app's loopback listener + tick-boundary
drain) — plus `ws2_32` on Windows. Still SDL/Lua/ImGui-free; it proves the live agent control
seam's two contracts headless (socket schedule ≡ in-process schedule by `state_hash`, transcript
replays to the same hash; out-of-domain commands rejected whole with the hash untouched).

**`node tools/verify/build_harness.js <name> [--run] [--debug] [--clean]`** is the CMake-free
route for any world-superset harness: it derives its TU list by globbing `src\world\*.cpp` minus
the sol2/Lua TUs, exactly as `io_world_obj` does, so unlike the hand-written `cl` recipes below it
**cannot drift stale**. The world set compiles **once per configuration** into
`build_gen\verify\_world\<release|debug>\` and every harness links the cached objects (BL-960); a
TU recompiles only when its source or a header under `src\` is newer, and `--clean` drops the
cache. Output lands in `build_gen\verify\<name>.exe`. Use it when a worktree has no configured
`build\` tree and a full CMake configure (SDL + Lua FetchContent) is not worth paying for one
harness. (`build_gen_harness.bat`, which this replaced, no longer exists.)

`road_reach_census` (Sprint B2) is the road-network reach instrument: it counts, over the 8-seed
census set, how many nations end generation with **no roaded tile in their territory**, splits that
count by whether the nation has a single population centre, and asserts the no-ocean-roads
invariant plus determinism (identical `road_level` field *and* `state_hash` across two generations
of one seed). Report-first — the road-less count is a number to watch, not a pinned band. Re-run it
after any change to `road_generation.cpp`, to nation/population placement, or to the logistics
traversal costs the road MST is laid out against.

`road_cache_audit` GATES the road lay's narrow cache clear (`invalidate_logistics_caches_after_road`,
and the market catchment's in-place repair in `attraction_field`). It drives the
`rival_road_census` loop with a hook armed on every road lay that rebuilds every cached flood field,
pair path, reach field, power grid and catchment raster from scratch (the catchment against the serial
reference) and counts any that differ bit for bit; it prints the end state hash, so a run with
`--no-audit` must print the same one. Live Lua: `bash tools/verify/build_lua_harness.sh
road_cache_audit`, then `build_gen/verify/road_cache_audit.exe --seeds 0,46 --months 60` (about ten
minutes a seed). Re-run it after any change to what a flood, the reach field or the catchment reads,
or to anything that mutates tiles or the anchor set without `invalidate_logistics_caches`.

`route_repair_audit` GATES the Logistic Point route field's repair (`build_centre_route_field`,
@p prior): chains of repairs on small random bodies, each compared bit for bit with a full build,
while roads are laid and cut, ground changes, hubs open, shut and are refused, and the cover and
pricing move. No Lua: `node tools/verify/build_harness.js route_repair_audit --run` (seconds). Re-run
it after any change to the field's walks, their tie order or the step table. A repair that differs is
a broken save or replay, so a mismatch is never tolerable.

`sea_leg_census` (Sprint B2, the BL-188 un-parking decision) is the **sea-mode** instrument, and
the counterpart to the road census above: where that one measures the land raster, this measures
what `logistics_path::crosses_ocean` — a single boolean over the whole route — actually selects.
Over every reachable market pair on every body it reports S1 the share of routes in sea mode and
how much of such a route is *really* water, S2 which water kind flipped the bit (BL-516 made water
three things; `crosses_ocean` still reads the undifferentiated `is_water`, so a lake can flip a
route to sea mode), and S3 the money delta between the whole-route sea rate the supply layer
charges today and a per-leg split. Report-first: S1–S3 print distributions, and only the vacuity
guard and a determinism row assert. It measures the shipped `scripts/economy.lua` rates by
restating them as constants — it is deliberately Lua-free — so **if `logistics.base_cost_per_unit_distance`
moves, move `kLandRate`/`kSeaRate` with it**. Re-run it before touching BL-188, the convoy mode
selection, or the sea/land logistics rates.

`tile_height_retention` (BL-517) guards the retained per-tile heightmap. Its assertions are shaped
around the item's negative scope — height must be **captured**, never recomputed: H1 asserts every
`tile_component::height` is bit-identical to `generation_record::height`, H3 that the value is the
same when generation is asked for **no** record (the shipped path passes none), H4 that composition,
landform and deposits stay byte-identical across two same-seed runs (the capture perturbed no RNG
draw order), and H5 that landform is still **not** a function of height. It also prints the measured
`sizeof(tile_component)` and the field's real byte cost. Re-run it after any change to Pass 1 or to
the tile assembly block in `tile_generation.cpp`.

Use that route for anything linking the world superset — `world_audit`, `ai_skill_harness`,
`history_ladder_harness`, **`settlement_harness`**, `data_creep_harness`,
`trade_routes_harness`, **`nation_tech_harness`** (BL-1273: every nation's Digitisation tree
state — accrual, the queue, the save seam, a 16-seed campaign run; BL-1324's rising prices
in R5, and `--age 80 --age-only` runs R4, the 80-year per-decade pacing table; it replaced
`tech_gate_harness`, `tech_effect_union_harness` and `military_capability_harness`), **`province_partition_harness`** (BL-466 — the
province partition's invariants plus the three serialisation-seam properties over the HISTORY-LOG
stream: the pre-BL-466 stream is a byte-exact prefix, an older stream still loads, and the round
trip is bit-identical) — and for `font_glyph_harness`, which links ImGui and is hand-declared in
`CMakeLists.txt` above the glob. These have deliberately **no** `cl` recipe below: writing one
would be inventing a TU list with a short shelf life — which is exactly how `trade_routes_harness`
stopped linking when BL-170 landed rivers (fixed 2026-08-02 by deleting its hand-declaration, not
by patching its list). The recipes that remain are the small, stable-link harnesses where the
`cl` line is genuinely quicker than a CMake configure.

**Output goes to `build_gen\verify\` — never `%TEMP%`, never the repo root.** Every recipe below
passes both `/Fe:` (exe) and `/Fo:` (objects, trailing `\` required); `cl` defaults both to the
current directory, so dropping either scatters artifacts across the tree. Keep the harness's
**full name** in the output path — an abbreviated `hlh.exe` or `ct.exe` is unidentifiable later
and reads as malware to a virus scanner. `%TEMP%` is banned outright: unsigned exes in
user-writable staging are exactly the shape of a dropper, and excluding `%TEMP%` from a scanner
to quieten the warning would blind it to real threats. Nothing here dirties `git status` —
`.gitignore` covers `build_gen/` outright, plus `*.exe` / `*.obj` / `*.pdb` by extension.

```bat
:: Layer 3 economy logic: production -> market clearing -> budget, including
:: supply/demand price resolution and deposit-depletion taper/exhaustion.
cl /nologo /std:c++20 /EHsc /I src tools\verify\econ_harness.cpp ^
   src\world\world.cpp src\world\economy_system.cpp ^
   src\world\market_clearing.cpp src\world\budget_system.cpp ^
   /Fo:build_gen\verify\econ_harness\ /Fe:build_gen\verify\econ_harness.exe
.\build_gen\verify\econ_harness.exe

:: Multi-tick economy stability — runs the loop 100 ticks on a small fixed world
:: and asserts price-band, finiteness, monotonic reserve, and bounded balances.
cl /nologo /std:c++20 /EHsc /I src tools\verify\econ_stability.cpp ^
   src\world\world.cpp src\world\economy_system.cpp ^
   src\world\market_clearing.cpp src\world\budget_system.cpp ^
   /Fo:build_gen\verify\econ_stability\ /Fe:build_gen\verify\econ_stability.exe
.\build_gen\verify\econ_stability.exe

:: Building upkeep in goods (BL-641) — the Industry demand channel. A building's
:: upkeep is credits AND a goods vector, as a unit's already is: a per-type,
:: era-banded basket drawn from the owner's pool on the building's own body in
:: ascending building id, with an unmet draw WEAKENING the building by the same
:: subtraction an out-of-supply unit takes and never destroying it. Relations,
:: not magnitudes — the authored rates are not pinned here. Prefer
::   cmd //c tools\verify\build_harness.bat building_upkeep
cl /nologo /std:c++20 /EHsc /I src tools\verify\building_upkeep.cpp ^
   src\world\world.cpp src\world\economy_system.cpp ^
   src\world\market_clearing.cpp src\world\budget_system.cpp ^
   /Fo:build_gen\verify\building_upkeep\ /Fe:build_gen\verify\building_upkeep.exe
.\build_gen\verify\building_upkeep.exe

:: Resource-chain roster (BL-340) — every one of the seven new goods (silicon,
:: refined_copper, ree_alloy, machinery, alloys, computers,
:: spacecraft_components) is produced (a building's output_quantity > 0 at
:: least once) and priced off the 4x band ceiling, over an 80-tick rollout on
:: a hand-built three-extractor + seven-processor chain.
cl /nologo /std:c++20 /EHsc /I src tools\verify\resource_chain_harness.cpp ^
   src\world\world.cpp src\world\economy_system.cpp ^
   src\world\market_clearing.cpp src\world\budget_system.cpp ^
   /Fo:build_gen\verify\resource_chain_harness\ /Fe:build_gen\verify\resource_chain_harness.exe
.\build_gen\verify\resource_chain_harness.exe

:: (military_capability_harness retired with BL-1273: the per-corp `science`
:: accumulator it tested is gone; research institutes feed the nation's pool,
:: covered by nation_tech_harness — `node tools/verify/build_harness.js nation_tech_harness`.)

:: (law_harness, law_author_harness and procurement_harness retired with BL-1407:
:: the levy on a corporation and the procurement contract between firms went with
:: the corporation. The import tariff, the one surviving law effect, is covered by
:: money_conservation below.)

:: The Sprint D4 import tariff (BL-1407: BL-392's procurement half retired with
:: the corporation). Every credit the tariff debits from the shipping nation
:: arrives in the enacting nation's treasury, and with no tariff law enacted
:: the world is bit-identical to a control carrying no law record.
::
:: NOTE ON WHAT IT DOES *NOT* CLAIM: the wider economy is not a closed system —
:: the market is a buyer of last resort and pays sellers with nobody's money —
:: so the conservation spans are run against the seam in isolation, or against a
:: law-free control world. See the harness's own header comment.
::
:: A batch wrapper lives at build_money_conservation.bat (repo root) for the
:: same reason run_harness.bat does.
cl /nologo /std:c++20 /EHsc /I src tools\verify\money_conservation.cpp ^
   src\world\world.cpp src\world\economy_system.cpp ^
   src\world\market_clearing.cpp src\world\budget_system.cpp ^
   src\world\corp_command.cpp src\world\construction.cpp src\world\placement_rules.cpp ^
   src\world\condition_set.cpp src\world\survey_system.cpp src\world\logistics.cpp ^
   src\world\unit_roster.cpp src\world\law.cpp src\world\building_profit.cpp ^
   src\world\corp_ai.cpp src\world\stance.cpp src\world\supply_system.cpp ^
   src\world\nation_tech.cpp src\world\nation_deeds.cpp src\world\river_generation.cpp ^
   /Fo:build_gen\verify\money_conservation\ /Fe:build_gen\verify\money_conservation.exe
.\build_gen\verify\money_conservation.exe

:: Corp stance (BL-448) — the directed hostility map + canonicalised friendship
:: map + pending-offer table, and the four corp_command verbs that mutate them
:: (declare_hostile / offer_friendship / accept_friendship / return_to_neutral).
:: Asserts directed hostility (not reciprocal), symmetric accepted friendship,
:: a pending offer never reading as a stance, declare_hostile atomically
:: dissolving an existing friendship, return_to_neutral's unilateral/
:: direction-scoped rules, rejections mutating nothing, and determinism across
:: both independent world construction and sequence replay. In-memory only —
:: this project has no save-format serialiser to round-trip through yet.
cl /nologo /std:c++20 /EHsc /I src tools\verify\stance_determinism.cpp ^
   src\world\world.cpp src\world\corp_command.cpp src\world\construction.cpp ^
   src\world\placement_rules.cpp src\world\condition_set.cpp src\world\survey_system.cpp ^
   src\world\logistics.cpp src\world\unit_roster.cpp src\world\economy_system.cpp ^
   src\world\market_clearing.cpp src\world\budget_system.cpp src\world\supply_system.cpp ^
   src\world\stance.cpp src\world\nation_tech.cpp src\world\nation_deeds.cpp src\world\river_generation.cpp ^
   src\world\building_profit.cpp src\world\corp_ai.cpp src\world\law.cpp ^
   src\world\orbital_system.cpp ^
   /Fo:build_gen\verify\stance_determinism\ /Fe:build_gen\verify\stance_determinism.exe
.\build_gen\verify\stance_determinism.exe

:: World audit — Kepler biome balance (S2) + extraction placement (S1) +
:: deposit-reserve seeding (resource_remaining = richness x reserve factor).
cl /nologo /std:c++20 /EHsc /I src tools\verify\world_audit.cpp ^
   src\world\world.cpp src\world\tile_generation.cpp src\world\nation_generation.cpp ^
   src\world\corporation_generation.cpp src\world\placement_rules.cpp ^
   src\world\population_generation.cpp src\world\hard_coded_world.cpp ^
   src\world\orbital_system.cpp src\world\city_names.cpp src\world\planetology.cpp ^
   src\world\road_generation.cpp src\world\logistics.cpp ^
   /Fo:build_gen\verify\world_audit\ /Fe:build_gen\verify\world_audit.exe
.\build_gen\verify\world_audit.exe

:: Layer 4 player construction — construct_building validation, build-cost spend,
:: component authoring, the insufficient-funds / unknown-corp/tile guards, and
:: (BL-166/BL-168) Hydroponics Bay / Fishing Wharf placement + recipe resolution.
:: construction.cpp pulls in market_clearing.cpp -> economy_system.cpp, which
:: pulls in the rest of the non-Lua world/* superset transitively (corp_ai,
:: corp_command, survey_system, ...) — this drifted stale once (this recipe
:: previously listed only world/construction/placement_rules and link-failed);
:: it is now the full world/*.cpp set minus the sol2/Lua-dependent TUs
:: (recipe_registry.cpp, works_registry.cpp, world_gen_config.cpp).
cl /nologo /std:c++20 /EHsc /I src tools\verify\construction_harness.cpp ^
   src\world\budget_system.cpp src\world\building_profit.cpp src\world\chemistry_tables.cpp ^
   src\world\city_names.cpp src\world\construction.cpp src\world\continents.cpp ^
   src\world\corp_ai.cpp src\world\corp_command.cpp src\world\corporation_generation.cpp ^
   src\world\creeds.cpp src\world\economy_system.cpp src\world\hard_coded_world.cpp ^
   src\world\history_ladder.cpp src\world\logistics.cpp src\world\market_clearing.cpp ^
   src\world\nation_generation.cpp src\world\orbital_system.cpp src\world\placement_rules.cpp ^
   src\world\planetology.cpp src\world\population_generation.cpp src\world\road_generation.cpp ^
   src\world\supply_system.cpp src\world\survey_system.cpp src\world\terrain_combat.cpp ^
   src\world\tile_generation.cpp src\world\world.cpp ^
   /Fo:build_gen\verify\construction_harness\ /Fe:build_gen\verify\construction_harness.exe
.\build_gen\verify\construction_harness.exe

:: Supply layer — advance_convoys (R1), logistics constants (R4), dispatch_convoys
:: gate check + balance debit + pool debit (R5, R6), credit_arrived_convoys pool +
:: market supply injection (R7, R8), econ-tick orbital purity (BL-354).
:: BL-039 / BL-038 / BL-045 / BL-354.
cl /nologo /std:c++20 /EHsc /I src tools\verify\supply_advance.cpp ^
   src\world\world.cpp src\world\supply_system.cpp ^
   src\world\orbital_system.cpp ^
   /Fo:build_gen\verify\supply_advance\ /Fe:build_gen\verify\supply_advance.exe
.\build_gen\verify\supply_advance.exe

:: Sea-mode Port gate (BL-602): price_convoy_leg refuses sea mode unless an
:: active Port sits at BOTH the source anchor and destination market centre,
:: driven through the real dispatch_convoy corp_verb (corp_command.cpp).
:: Easiest via the one-line builder (needs the world-superset TU set):
::   node tools/verify/build_harness.js sea_port_gate --run

:: Stratum placement gates (BL-615, POPULATION.md § Strata gate buildings):
:: can_place_in_world's placement_gate axis — university refused below a City
:: centre (needs_centre / centre_too_small distinct), schooling refused outside
:: any centre, a heavy processor recipe refused beyond its authored
:: centre_proximity_radius (far_from_centre, cylinder-wrapped), the empty gate
:: gating nothing, recipe_registry::placement_gate_for's per-named-building
:: resolution, and construct_building enforcing the gate itself.
:: Needs the world-superset TU set — use the one-line builder:
::   node tools/verify/build_harness.js stratum_gate_harness --run

:: Population dynamics (Sprint 19 wave 2 — BL-616 centre promotion/decline,
:: BL-617 population migration; POPULATION.md § Growth, decline and razing /
:: § Migration): promotion fires deterministically at the sustained window (P1),
:: decline shrinks/demotes and floors at scale 1 — never destroys (P2), the
:: raze_centre corp_verb through apply_corp_command with its occupation
:: precondition (P3), migration flows low->high attractiveness and replays
:: identically (M1), the nation-grain stance gate (friendly/neutral/hostile)
:: and qualified-head conservation with brain drain (M2/M3).
:: Needs the world-superset TU set — use the one-line builder:
::   node tools/verify/build_harness.js population_dynamics --run

:: Population MVP + workforce-pool step 2 — population centres on Kepler (R3),
:: agricultural demand from pop (R4), agglomeration workforce contention (R5 / BL-042 R1).
:: Also covers population-dynamic R2 (hab scalar) and R3 (growth level-up).
:: Note: recipe_registry.cpp is excluded — its Lua dependency is not needed here.
cl /nologo /std:c++20 /EHsc /I src tools\verify\population_mvp.cpp ^
   src\world\world.cpp src\world\tile_generation.cpp src\world\nation_generation.cpp ^
   src\world\corporation_generation.cpp src\world\placement_rules.cpp ^
   src\world\population_generation.cpp src\world\hard_coded_world.cpp ^
   src\world\orbital_system.cpp src\world\economy_system.cpp ^
   src\world\market_clearing.cpp src\world\budget_system.cpp ^
   /Fo:build_gen\verify\population_mvp\ /Fe:build_gen\verify\population_mvp.exe
.\build_gen\verify\population_mvp.exe

:: Population demand ordering (BL-190 fix, 2026-07-31) — inject_population_demand
:: unit routing (R1); the demand survives clear_markets' per-tick reset into the
:: cleared state price resolution reads (R2); stale pre-clearing demand is erased
:: while the injection lands (R3). Links the full SDL/Lua-free world superset
:: (every src\world\*.cpp except the sol2 TUs (recipe_registry, works_registry, world_gen_config)).
:: (List current as of 2026-07-31; if it drifts, mirror CMakeLists' IO_WORLD_SOURCES glob.)
cl /nologo /std:c++20 /EHsc /I src tools\verify\population_demand_harness.cpp ^
   src\world\budget_system.cpp src\world\building_profit.cpp src\world\chemistry_tables.cpp ^
   src\world\city_names.cpp src\world\construction.cpp src\world\continents.cpp ^
   src\world\corp_ai.cpp src\world\corp_command.cpp src\world\corporation_generation.cpp ^
   src\world\economy_system.cpp src\world\hard_coded_world.cpp src\world\history_ladder.cpp ^
   src\world\logistics.cpp src\world\market_clearing.cpp src\world\nation_generation.cpp ^
   src\world\orbital_system.cpp src\world\placement_rules.cpp src\world\planetology.cpp ^
   src\world\population_generation.cpp src\world\road_generation.cpp src\world\supply_system.cpp ^
   src\world\survey_system.cpp src\world\terrain_combat.cpp src\world\tile_generation.cpp ^
   src\world\world.cpp ^
   /Fo:build_gen\verify\population_demand_harness\ /Fe:build_gen\verify\population_demand_harness.exe
.\build_gen\verify\population_demand_harness.exe
```

```bat
:: Survey system (BL-067) — cost/duration vs size+distance, deterministic raster
:: region partition + reveal order, home starts surveyed, concurrent surveys
:: advance independently, dispatch guards + upfront debit.
cl /nologo /std:c++20 /EHsc /I src tools\verify\survey_harness.cpp ^
   src\world\world.cpp src\world\survey_system.cpp ^
   /Fo:build_gen\verify\survey_harness\ /Fe:build_gen\verify\survey_harness.exe
.\build_gen\verify\survey_harness.exe
```

On Linux (the primary dev target), the same harness builds via CMake
(`cmake --build build --target survey_harness`) or directly:
`g++ -std=c++20 -I src tools/verify/survey_harness.cpp src/world/world.cpp src/world/survey_system.cpp -o build_gen/verify/survey_harness`.

```bat
:: Visibility model (BL-068) — read-side ownership accessors: owner_corp_of resolves
:: a building to its owning corporation (null when unowned); is_player_owned is the
:: single uniform rival branch point.
cl /nologo /std:c++20 /EHsc /I src tools\verify\visibility_harness.cpp ^
   src\world\world.cpp ^
   /Fo:build_gen\verify\visibility_harness\ /Fe:build_gen\verify\visibility_harness.exe
.\build_gen\verify\visibility_harness.exe
```

On Linux: `cmake --build build --target visibility_harness` or
`g++ -std=c++20 -I src tools/verify/visibility_harness.cpp src/world/world.cpp -o build_gen/verify/visibility_harness`.

```bat
:: Population legibility (BL-069) — regression guard: workforce_efficiency reproduces
:: the prior inline economy_system curve bit-identically across [0,1]. Header-only.
cl /nologo /std:c++20 /EHsc /I src tools\verify\workforce_harness.cpp ^
   /Fo:build_gen\verify\workforce_harness\ /Fe:build_gen\verify\workforce_harness.exe
.\build_gen\verify\workforce_harness.exe
```

On Linux: `cmake --build build --target workforce_harness` or
`g++ -std=c++20 -I src tools/verify/workforce_harness.cpp -o build_gen/verify/workforce_harness`.

```bat
:: Corp AI stage A (BL-202) — the corp-command seam (R1: seam-only mutation,
:: rejected commands mutate nothing, byte-identical decision logs), the scored
:: utility layer (R2: hysteresis, cooldown, action budget, solvency gate,
:: player never commanded), and the visibility-honest state export (R3).
:: Repo-root build_corp_ai.bat wraps this compile+run.
cl /nologo /std:c++20 /EHsc /I src tools\verify\corp_ai_harness.cpp ^
   src\world\world.cpp src\world\economy_system.cpp src\world\market_clearing.cpp ^
   src\world\budget_system.cpp src\world\building_profit.cpp src\world\corp_ai.cpp ^
   src\world\corp_command.cpp src\world\construction.cpp src\world\placement_rules.cpp ^
   src\world\survey_system.cpp ^
   /Fo:build_gen\verify\corp_ai_harness\ /Fe:build_gen\verify\corp_ai_harness.exe
.\build_gen\verify\corp_ai_harness.exe
```

```bat
:: AI skill-regression harness (BL-204) — freezes a 5-seed benchmark set
:: (world_params.seed 0-4) and runs 300 ticks of the real bot-vs-bot economy
:: loop per seed, asserting net-worth curve / solvency / survival / thrash
:: action-counts against disposable golden bands, plus world::state_hash
:: (the BL-204 tick-boundary FNV-1a checksum) identity across two same-seed
:: runs. Hand-builds a recipe_registry (mirrors scripts/economy.lua/recipes.lua);
:: links the generation TU superset (as world_audit/corp_terrain_matrix) plus
:: the corp-AI/economy TUs.
cl /nologo /std:c++20 /EHsc /I src tools\verify\ai_skill_harness.cpp ^
   src\world\world.cpp src\world\economy_system.cpp src\world\market_clearing.cpp ^
   src\world\budget_system.cpp src\world\building_profit.cpp src\world\corp_ai.cpp ^
   src\world\corp_command.cpp src\world\construction.cpp src\world\placement_rules.cpp ^
   src\world\survey_system.cpp src\world\supply_system.cpp src\world\logistics.cpp ^
   src\world\hard_coded_world.cpp src\world\tile_generation.cpp src\world\planetology.cpp ^
   src\world\continents.cpp src\world\nation_generation.cpp src\world\population_generation.cpp ^
   src\world\city_names.cpp src\world\corporation_generation.cpp src\world\road_generation.cpp ^
   src\world\orbital_system.cpp /Fe:ai_skill_harness.exe
.\ai_skill_harness.exe
```

```bat
:: Molecular vocabulary (BL-209) — the species/reaction dictionary the seven-gate
:: abiogenesis chain is written against. Asserts the 8-byte molecular_event record
:: shape, NO ORPHAN IDS (every process names a gate and resolves every species it
:: references), names-never-ids, the table-driven RNA half-life curve, and that the
:: S5e survival floor cuts through the Lost City band (45-90 C).
:: Links chemistry_tables.cpp only — no world.cpp, no generation TUs.
cl /nologo /std:c++20 /EHsc /I src tools\verify\chemistry_tables_harness.cpp ^
   src\world\chemistry_tables.cpp ^
   /Fo:build_gen\verify\chemistry_tables_harness\ ^
   /Fe:build_gen\verify\chemistry_tables_harness.exe
.\build_gen\verify\chemistry_tables_harness.exe
```

```bat
:: Continents/Drift (BL-210 first slice) — the plate-drift sibling pass. Asserts
:: determinism (R1), mobile-lid plate count lands in [4,10] (R2), the stagnant-lid
:: special case is one immobile plate with zero height bias (R3), convergent AND
:: divergent boundaries both fire across a seed spread so the classifier isn't
:: sign-biased (R4), and every emitted history line names its consequence (R5).
:: Links planetology.cpp (reads mobile_lid/theta) + continents.cpp.
cl /nologo /std:c++20 /EHsc /I src tools\verify\continents_harness.cpp ^
   src\world\planetology.cpp src\world\continents.cpp ^
   /Fo:build_gen\verify\continents_harness\ /Fe:build_gen\verify\continents_harness.exe
.\build_gen\verify\continents_harness.exe
```

```bat
:: Creeds (BL-235) - one pantheon per cradle-culture in its own generated tongue.
:: Asserts determinism of the full biography across two generations (C1); one
:: shrine per culture, pairwise-distinct chief-god names, every creed line
:: carries its consequence (C2); the creed DRIVES - a won tribal war lowers
:: fragmentation_q before nation seeding, peaceable creeds are a no-op, welding
:: floors at half, conquest cost can hold a frontier (C3); exactly one 1951
:: common-tongue globalisation line, after every shrine (C4). Calls
:: make_hard_coded_world, so it links the full SDL/Lua-free world superset
:: (every src\world\*.cpp except the sol2 TUs (recipe_registry, works_registry, world_gen_config)) -
:: mirror CMakeLists' IO_WORLD_SOURCES glob if this list drifts.
cl /nologo /std:c++20 /EHsc /I src tools\verify\creeds_harness.cpp ^
   src\world\budget_system.cpp src\world\building_profit.cpp src\world\chemistry_tables.cpp ^
   src\world\city_names.cpp src\world\construction.cpp src\world\continents.cpp ^
   src\world\corp_ai.cpp src\world\corp_command.cpp src\world\corporation_generation.cpp ^
   src\world\creeds.cpp src\world\economy_system.cpp src\world\hard_coded_world.cpp ^
   src\world\history_ladder.cpp src\world\logistics.cpp src\world\market_clearing.cpp ^
   src\world\nation_generation.cpp src\world\orbital_system.cpp src\world\placement_rules.cpp ^
   src\world\planetology.cpp src\world\population_generation.cpp src\world\road_generation.cpp ^
   src\world\supply_system.cpp src\world\survey_system.cpp src\world\terrain_combat.cpp ^
   src\world\tile_generation.cpp src\world\world.cpp ^
   /Fo:build_gen\verify\creeds_harness\ /Fe:build_gen\verify\creeds_harness.exe
.\build_gen\verify\creeds_harness.exe
```

On Windows via CMake (no need to hand-list sources): `cmake --build build --target creeds_harness`
then `.\build\creeds_harness.exe` — it is picked up by the generic `tools/verify/*.cpp` glob batch
at the foot of `CMakeLists.txt`, the same path `continents_harness` and `population_demand_harness`
use, so no hand-declared target is needed.

**BL-202 TU ripple:** `run_economy_step` now calls the strategic tier
(`run_corp_strategic_step`), so ANY harness linking `economy_system.cpp` also
needs `corp_ai.cpp corp_command.cpp construction.cpp placement_rules.cpp
survey_system.cpp building_profit.cpp` — the older TU lists above predate this.

**BL-170 TU ripple (found while building BL-208's harness, 2026-08-02):**
`hard_coded_world.cpp` now includes `river_generation.hpp`, so ANY harness
linking `hard_coded_world.cpp` also needs `river_generation.cpp` — every
world-superset recipe above that predates the rivers pass is one file short of
linking clean (link error names an unresolved `run_rivers`-family symbol).
Prefer the CMake target where one exists (its glob cannot drift); this note is
for the hand-`cl` fallback only.

```bat
:: World history log (BL-208) — the append-only, tagged, serialised world log.
:: R1/R2: seed_genesis_history bridges PLANETOLOGY's per-body dated history +
:: checkpoints into world::history_log, tagged by body, over the REAL generated
:: world (not hand-fabricated entries). R3: decision/agency entries appear over
:: a short bot-vs-bot run; a trade_route entry fires once per lane, on FIRST
:: establishment only. R4/R5: write_history_log/read_history_log round-trip
:: field-identically and reject a wrong-magic/wrong-version/truncated stream.
:: R6: export_corp_blackboard / body_activity_visibility (neither touched by
:: this item) still behave. Links the full SDL/Lua-free world superset (every
:: src\world\*.cpp except recipe_registry.cpp/works_registry.cpp/world_gen_config.cpp,
:: including history_log.cpp and river_generation.cpp) — mirror CMakeLists'
:: IO_WORLD_SOURCES glob if this list drifts.
cl /nologo /std:c++20 /EHsc /I src tools\verify\history_log_harness.cpp ^
   src\world\budget_system.cpp src\world\building_profit.cpp src\world\chemistry_tables.cpp ^
   src\world\city_names.cpp src\world\construction.cpp src\world\continents.cpp ^
   src\world\corp_ai.cpp src\world\corp_command.cpp src\world\corporation_generation.cpp ^
   src\world\creeds.cpp src\world\economy_system.cpp src\world\hard_coded_world.cpp ^
   src\world\history_ladder.cpp src\world\history_log.cpp src\world\logistics.cpp ^
   src\world\market_clearing.cpp src\world\nation_generation.cpp src\world\orbital_system.cpp ^
   src\world\placement_rules.cpp src\world\planetology.cpp src\world\population_generation.cpp ^
   src\world\river_generation.cpp src\world\road_generation.cpp src\world\supply_system.cpp ^
   src\world\survey_system.cpp src\world\terrain_combat.cpp src\world\tile_generation.cpp ^
   src\world\world.cpp ^
   /Fo:build_gen\verify\history_log_harness\ /Fe:build_gen\verify\history_log_harness.exe
.\build_gen\verify\history_log_harness.exe
```

```bat
:: Era -1 antiquity start (BL-271 first slice) - world_params.epoch_year = 0 stops
:: generated history at 0 CE. Asserts the stop holds (R1: founded_year <= 0, no
:: furnace, median 0), demography seeded within (0, capacity] with manpower under
:: ceiling while the 1960 world stays unseeded (R2), multipolar at 0 CE (R3),
:: byte-identical region tables across two generations (R4), and the default
:: 1960 arc untouched (R5). Prints the 0 CE dossier: regions by population,
:: nations by tiles. Calls make_hard_coded_world, so it links the full
:: SDL/Lua-free world superset (mirror IO_WORLD_SOURCES, as history_log_harness).
:: Prefer the CMake target: cmake --build build --target era_world_harness
.\build\era_world_harness.exe
```

```bat
:: Order book in world state (BL-293) - the book moved out of ui_state, matching
:: moved into the economy tick, and three presses joined the corp-command seam.
:: R0/R1: a corp places, holds and removes a standing order entirely through
:: apply_corp_command, and the tick sells against it with nobody passing it in.
:: R2: write_order_book/read_order_book round-trip the book IN ITS STORED ORDER
:: (price-time priority makes the sequence state) and refuse a wrong-magic /
:: wrong-version / truncated stream without writing anything partial. R3: every
:: rejection reason of place_sell_order / remove_sell_order / set_workforce_auto
:: is distinguishable and mutates nothing, including the per-corp book cap.
:: R4: state_hash is identical across two same-seed runs WITH order traffic, and
:: moves when an order changes - including the same orders in a different
:: sequence. R5: the rival-corp scorer reaches the trade verb conservatively.
:: Links the SDL/Lua-free world superset (mirror IO_WORLD_SOURCES, as
:: history_log_harness). Prefer the CMake target:
::   cmake --build build --target order_book_harness
.\build\order_book_harness.exe
```

On Windows via CMake (no need to hand-list sources): `cmake --build build --target history_log_harness`
then `.\build\history_log_harness.exe` — picked up by the generic `tools/verify/*.cpp` glob batch
at the foot of `CMakeLists.txt`, the same path `creeds_harness`/`continents_harness` use.

### import_rule_harness (BL-1921) — one of three that need a live Lua state

Real buyers only off-world, and a body imports only what it makes (`MARKETS.md` § Spontaneous
market emergence, § An empty shelf imports), on the app's own settled campaign start:

```bash
bash tools/verify/build_lua_harness.sh import_rule_harness
./build_gen/verify/import_rule_harness.exe [--seed N]
```

**It must run with the repo root as its working directory** — the script paths are relative
(`IO_TEST_SCRIPT_ROOTED_HARNESSES` in `CMakeLists.txt` sets it under ctest), and it exits 2 on an
empty recipe set or an empty world.

Rows: **P** the one definition of producing (idled, unfunded, unstaffed, incomplete, switched,
another body); **M** a spent mine; **S** one set per pass; **I** every draw with every home shelf
emptied; **C** a real plant that imports a real input until its last maker closes, the forecasts
included; **B** a site's owed material the same; **O** an outpost market holds only the bids placed
on it, and imports only what is made there.

Each exits non-zero on a failed assertion. The visual class is verified separately,
through `ProjectIo --verify scripts/verify/<name>.lua` (the `verifier-visual` skill).

## nation_wiring (Sprint N3 slice 1)

Does anybody CALL the nation spines? N1 proved the national budget's arithmetic and N2 the
scorer's purity, and a world ran bit-identical with both unreachable from the tick — a green
harness on a function nobody calls. This drives the tick as the drivers do (economy → clearing →
budget → run_nation_step → tech gates) on the real generated world and asserts the loop closes:
a nation authors weights, a cash-gated rival's survey claim is PAID, the survey is DISPATCHED the
same tick, and every credit conserves (treasury falls by the dispatched earmarks; the corp's
balance returns to where it started — credit in, survey cost out). R4 asserts inertness (zero
treasury → nothing moves, balances bit-identical to a run with the step absent); R5 replay
determinism through the step, including the state_hash fold.

**Read its § REALISTIC block, which asserts nothing and is the point.** At the scorer's own
~1.3% exploration weight, one tick's line share (33–913 cr on a 5000-cr treasury) is far below
the cheapest survey the producer files (16,290 cr), and Ben's earmark ruling makes the claim
whole-or-nothing — so at realistic weights the loop does NOT close, and a nation needs ~89k cr of
treasury to fund one survey in a tick. The default world enacts no levy, so treasuries are 0. R1
therefore proves the MECHANISM on a funded fixture (a fat exploration weight authored on an
off-cadence claimant, which the scorer will not overwrite) rather than pretending the scorer funds
it. The gap is NR-572.

```
cmake --build build --target nation_wiring
ctest --test-dir build -R nation_wiring
```

## cadence_schedule (BL-568)

Does every rival get its turn on the schedule the LIVE APP runs? corp_ai's stagger
(`tick % cadence_k == index % cadence_k`) was keyed on `world::current_day_tick`,
which the app mirrors from the sim loop — 90n at every quarter boundary — and
90n mod 4 is only ever 0 or 2. Rivals at sorted index 1 or 3 (mod 4) never
evaluated in a played game; every harness, `--serve` and `--verify` passed 1..N
and rotated all four slots, so the suite certified a schedule the game never ran.

The key is now `world::current_econ_tick`, set by every driver. This harness drives
`run_economy_step` on the APP's pair (day 90n, econ n) and asserts on
`economy_report::corps_evaluated`: C1 the day tick reaches fewer than
`cadence_k` slots while the econ counter reaches all; C2 every rival is evaluated
within `cadence_k` ticks; C3 the record equals `corp_strategic_eval_due`'s set on
every tick. Mutation-checked: with the old key C2/C3 go red (4 of 7 rivals never
due on seed 0). No registry needed — the gate precedes scoring.

```
cmake --build build --target cadence_schedule
ctest --test-dir build -R cadence_schedule
```

## spectator_determinism (BL-409)

Spectator mode's no-human-seat rule. Asserts that the strategic tier evaluates the
player corp under `corp_ai_params::spectating` and never without it (R1), that an
unspectated run is byte-identical to the pre-BL-409 build (R2, golden state_hash
`3CBAD1D44EE71EDE`), and that a spectated run is itself deterministic and diverges
from a played one (R3). Also asserts that admitting the player corp shifts no
rival's cadence slot, since the index is over the sorted corp set.

R1 is a controlled A/B rather than a literal assertion, deliberately: the generated
player corp on seed 0 is insolvent with no extractors (NR-231), so asserting a
four-verb-family bar on it would assert that corp is rich rather than that the guard
lifted. The harness seats the best-endowed corp instead — picked by a stable
property, not by outcome — so only the seat varies between the two halves.

Links the world superset. CMake target `spectator_determinism` via the generic glob;
no CMakeLists entry needed.

```
cmake --build build --target spectator_determinism    # from a vcvars shell
build_app.bat spectator_determinism                   # or via the pinned script
ctest --test-dir build -R spectator_determinism
```

## substrate_census (NEW-10, Sprint B1)

How civilised the generated world actually is, over N seeds (default 3), measured
**after** `generate_background_firms` and at the shipped 400-year prehistory. Reports
tiles by composition and landform; population centres and centres per nation;
corporations and their focus split; buildings by type and per nation; road tiles by
tier and how many nations have **no** network; markets and how many nations contain
none; and the share of land within N tiles of any building, settlement or road.

**A report, not a gate** — per BL-224's discipline, it measures across seeds and
asserts no per-world density threshold. Its structural rows (S1–S3) pass. A fourth
row, *every nation holds at least one population centre*, was written, measured and
**fails at 64%** (109 of 169 nations); it is deliberately non-gating and is the
acceptance test for BL-463 (settlement count is seed-invariant).

**Needs an explicit live-Lua target, and this is not a convenience.** The generic
glob target links `io_world_obj` only, which excludes the sol2 TUs, and
`generate_background_firms` sizes itself against `economy.lua`'s demand baskets —
all-zero on a default registry. Built on the generic target it places **zero firms**
and the census describes a world nobody plays (NR-338).

Registered as a **`sweep`** (skipped unless `IO_RUN_SWEEPS` is set): ~1.0 s/world at
`/O2` but ~62 s/world in Debug, so the three-seed default is ~186 s in a Debug tree —
inside 25% of the long tier, which is the flaky-by-luck margin BL-288 re-tiered the
suite to remove (NR-259).

```
cmake --build build --target substrate_census    # from a vcvars shell
build_app.bat substrate_census                   # or via the pinned script
IO_RUN_SWEEPS=1 ctest --test-dir build -R substrate_census
```

## settlement_density (Sprint B3)

Population-centre density, over N seeds (default 3), at the shipped 400-year
prehistory. Reports centres per body, **centres per nation**, land tiles per
centre, the primary/coverage split, and the centres-per-nation histogram — then
re-runs placement at a range of alternative density divisors and prints what each
would produce.

**Why it is not `substrate_census`.** The census answers "how civilised is the
world" and must run the whole `start_new_game` ordering including
`generate_background_firms`, so it needs **live Lua**. Centre placement needs
none — it is a pure function of the tile surface plus the nation borders — so
this harness links the plain `io_world_obj` objects and runs in a Lua-free tree.

**The divisor sweep is the point.** `generate_population_centres` takes the
density divisor as a *defaulted* parameter (default `k_land_tiles_per_centre`),
so the harness can clear the centre maps on a copy of an already-generated world
and re-place at another divisor without a recompile. Check **S4** asserts that
re-running at the *shipped* divisor reproduces the generated world exactly — if
that ever goes red, every other row in the table is describing a different
pipeline than the one that ships.

**A report, not a gate** — same discipline as `substrate_census` and
`history_sweep`. S1/S2 are structural; S3 restates BL-463's acceptance test
(*every nation holds at least one population centre*) so it is checked by a
harness that can run without Lua.

Registered as a **`sweep`** (skipped unless `IO_RUN_SWEEPS` is set): ~2.7 s/world
at `g++ -O1`, so ~12 s for the three-seed default, and far slower in a Debug
tree. It gates nothing a routine run needs.

```
cmake --build build --target settlement_density   # from a vcvars shell
build_app.bat settlement_density                  # or via the pinned script
IO_RUN_SWEEPS=1 ctest --test-dir build -R settlement_density
```

## unit_march_harness (BL-470, retargeted by BL-511)

The unit-march seam: the three `corp_verb`s BL-470 added (`march_unit` /
`halt_unit` / `disband_unit`) plus the resolution pass `run_unit_march` — one
DAY of movement per call since BL-1445 (the fixture registry authors its class
at 1/points days a tile, so a call moves what a tick used to). Never had a README entry when it landed; added 2026-08-21
alongside BL-511's grain change.

**BL-511 moved `march_unit`'s payload from a TILE to a PROVINCE** (Ben's
2026-08-21 ruling; NR-405). The verb kept its value — the enum is serialised and
append-only — and only the field it reads changed, so M7 asserts the values
directly (`march_unit == 21`, `halt_unit == 22`, `disband_unit == 23`,
`corp_verb_count == disband_unit + 1`). A renumber is a save-format break and
this is the row that catches it.

**M7 is the untrusted-input-boundary row** and the reason to re-run this harness
after any change to the seam or the partition. A province id can arrive over
`--serve`, and there are TWO gates that are not interchangeable: the wire gate
(`agent_protocol.cpp`) proves the value FITS uint32 without a narrowing cast
re-aiming it, and the seam gate (`province_partition::find`) proves it EXISTS.
M7 sweeps ~123 in-range-but-absent ids — `no_province`, near-miss neighbours,
and every single-bit flip of a valid id — and asserts each rejects
`rejected_invalid` with the unit byte-identical afterwards.

**Two measured facts the fixtures encode, both of which bit during BL-511:**
province id **0 is a REAL province** (body rank 0 | block 0 | component 0), so it
cannot be an absent-value sentinel — `corp_command::province` defaults to
`no_province` (0xFFFFFFFF), which is structurally unreachable because it needs
component index 7 and a 2x2 block yields at most 4. And the body grid is a
**cylinder**: on a 7-wide row the coastal-merge pass folds col 6 into col 0's
province, and on a 10-wide row the wrap route to col 8 is shorter than the
direct one. Fixture rows assert their own preconditions rather than trusting the
geometry.

Links the world superset; CMake target via the generic glob.

```
cmake --build build --target unit_march_harness   # from a vcvars shell
node tools/verify/build_harness.js unit_march_harness   # or the CMake-free route
ctest --test-dir build -R unit_march_harness
```

## move_by_days_harness (BL-1445, move by days)

The day grain of the military (MILITARY.md § Marching, "Units march by the day, at
their class's speed"; § Battles ruling 3, "Pacing is by the day"), measured
against the AUTHORED tables in `scripts/economy.lua`
(`economy.military.march_days_per_tile`, `march_days_per_tile_by_cls`). D1 each
class's days per plains tile over twelve tiles; D2 mountain and road; D3 banking;
D4 movement takes no Logistic Points (a march on a zero pool moves on time and pays
nothing; an order given mid-quarter moves at once); D5 contact opens the battle that day;
D6 battle length in days by force ratio; D7 twice-equal; D8 a save mid-march
round-trips; D9 a quarter walked day by day equals one caught up by the economy
step; D10 the loader rejects a non-positive, non-finite or unknown entry; D11 a
unit's supply is requested at its tile - covered, granted whole and kept; past the
network, granted nothing and decayed by the one rule; D12 a unit a battle kills is
removed that day; D13 readiness and morale recover daily out of contact (Ben,
2026-10-28).

Needs a live Lua state (it loads `scripts/recipes.lua` and `scripts/economy.lua`),
so it builds with the Lua builder. Run from the repo root.

```
bash tools/verify/build_lua_harness.sh move_by_days_harness
./build_gen/verify/move_by_days_harness.exe
```

## land_recon_harness (BL-1453, land recon)

MILITARY.md § Recon: recon is the ATTACKER's. Its hits on a defending unit scale by
min(1, its recon stock / the unit's stealth); the defender always hits in full. R0 every
class has recon; R1 the share; R2 a blind (hasty) attack lands nothing on day 1 and sees in
full within five days while the defender hits in full; R3 a faced attack opens at its
facing units' recon; R4 an own unit beside the tile adds to the day's growth at once and
nothing once gone; R5 a wing over the province adds; R6 stealth kit lowers hits taken; R7
twice-equal. M1 REPORTS one deterministic fight a ratio, full vision vs recon faced vs
blind.

Reads the C++ defaults (equal to `economy.military.recon`), so it builds with the
world builder.

```
node tools/verify/build_harness.js land_recon_harness
./build_gen/verify/land_recon_harness.exe
```

## condition_set_harness (BL-342, extended by BL-570)

The shared predicate laws/techs/embargo/contracts all read (`src/world/condition_set.{hpp,cpp}`).
Existed unwired (no CMake target) until BL-570 (condition province subject, Sprint 16 Wave 2)
gave it a reason to link Lua: C1-C7 cover the original nine subjects, comparator boundaries, the
AND-list, determinism and an unknown corp; **C8/C9 and T2 are BL-570's rows.**

C8 exercises `condition_subject::province_held` against a hand-built partition — holder,
non-holder, a REAL open-ocean province (`province_kind_of` confirmed, not just a stand-in null),
the unset `no_province` default, and an in-range id absent from the partition. C9 is a **live-Lua**
row: it loads the actual `scripts/contracts.lua` through `contract_template_registry` (not a
hand-built fixture — the question is what the *authored* table does) and asserts both rows parse
(subject/comparator/operand), the unbound `province` field, and that `index_of` round-trips each
row's own id to its own position. T2 asserts `condition_text`'s province_held rendering ("holds
province #<id>", no `>=` noise — see the enum/struct comments for why it diverges from the generic
`<subject> <cmp> <operand>` shape every other subject uses).

**Live-Lua for C9 only**, same shape as `pregame_balance_harness`/`import_rule_harness`: adds
back `contract_template.cpp` (the sol2/Lua TU the world superset excludes, mirroring
`recipe_registry.cpp`) + `scripting/lua_state.cpp`, the sol2 include dir, and links `lua54`.
Hand-declared in `CMakeLists.txt` above the glob, and listed in `IO_TEST_SCRIPT_ROOTED_HARNESSES`
— it resolves `scripts/contracts.lua` by relative path, so it must run with the repo root as its
working directory or the load throws.

**BL-570 also bumped `world_save_version` to 5** (`condition` gained a `province` field, changing
every law's and embargo's condition record layout) — that half is guarded by `save_roundtrip.cpp`
(P8's condition_set fixture round-trips a real `province` value; P9's version-refusal row now
names v4 as the refused predecessor), not by this harness.

```
cmake --build build --target condition_set_harness   # from a vcvars shell
ctest --test-dir build -R condition_set_harness
```

## mercenary_contract_harness (BL-573, extended by BL-574)

The accept/evaluate/pay-or-fail seam for a mercenary contract (`corp_command.cpp`'s
`accept_offer`/`abandon_contract`, `nation_step.cpp`'s `run_mercenary_contract_tick`,
`battle_system.cpp`'s `active_mercenary_contract_for`). BL-573's own rows (R1-R6) prove the
mechanism works at all; **BL-574 extended the same file** with M1-M7, the item's own "one
observed instance of every contract terminal state" requirement — 66 checks total.

R1a-R1e: `accept_offer` as an untrusted seam — every rejection (wrong counterparty, an
under-escrowed offer, a non-owned unit, an empty force) mutates nothing; a valid accept converts
the offer, pays the deposit, consumes the offer. R2: the double-commit/unit-lock rule. R3a-R3d:
tick evaluation — a "take" contract judges its predicate only at the deadline, a "hold" contract
fails the moment its predicate goes false. R4: abandonment is a distinct, lesser penalty than
failure. R5: `active_mercenary_contract_for` is wired for real. R6: determinism by replay.

**M1** (an offer issued by a threatened nation) and **M5** (abandon) are already fully exercised
elsewhere — `nation_scorer_harness.cpp`'s own R8a-R8e for M1, this file's own R4 for M5 — and are
not duplicated. **M7** (save/load round-trips mid-contract) is `save_roundtrip.cpp`'s own P12.
**M2** adds the other half of "accept conserves exactly": the client nation's treasury is
untouched by `accept_offer` itself (the fee already left it during the offer's own funding).
**M3** replays R3b's "take" completion off a REAL, hand-built decisive battle — the
`battle_engagement_harness.cpp` B15 idiom — rather than a hand-set `province_holder`. **M4**
extends R3d's early-fail row with the money outcome and the ordering CONTRACTS.md § Q2 demands: a
"hold" contract's failure costs strictly more Trust than an otherwise-identical abandon. **M6**
extends R6 with a `world::state_hash` comparison for the stronger hash-identical claim.

**NOTE (NR-583):** the item's own requirement text describes M4's failure as having "the escrow
returned" — the code does not return one; a `mercenary_contract` carries no escrow field at all.
M4 asserts the actually-observed behaviour (nothing beyond the deposit moves) instead; see the
harness's own file-header comment and NR-583 for the full account.

**Live-Lua**, same shape as `condition_set_harness`'s C9: needs both `recipe_registry` (for
`procurement.deposit_fraction` and the sentiment factor weights) and `contract_template_registry`
(for the real take/hold predicates). Hand-declared in `CMakeLists.txt` above the glob — adds back
`recipe_registry.cpp` + `contract_template.cpp` + `scripting/lua_state.cpp`, the sol2 include dir,
and links `lua54`. Listed in `IO_TEST_SCRIPT_ROOTED_HARNESSES` — run with the repo root as the
working directory or the script loads throw.

```
cmake --build build --target mercenary_contract_harness   # from a vcvars shell
ctest --test-dir build -R mercenary_contract_harness
```

## `exchange_record_harness` — the clearing tick's per-exchange record (BL-685)

`world::exchanges` is a ring of realised exchanges appended by `clear_markets`
(`docs/economy/MARKETS.md` § The exchange record). Six rows.

**E1/E2** are the reconciliation, and they are the whole reason the row is written beside the cash
accrual rather than in a pass of its own: per seller, `sum(quantity × unit_price)` must equal the
income `clear_markets` returned, and the summed quantity must equal what left that corp's pool. A
record that could disagree with the money loop would be a second, quieter set of books.

**E3** is the field the design is most specific about. A standing sell order carries a floor of
1.0 into a market whose resolved price is 2.5; the row must carry **2.5**, because a floor is a
reservation price and what a seller asked is not what they got.

**E4** is the determinism row and it has two halves. Two runs of the same world agree — and a
third world, logically identical but with its markets *inserted into the unordered_map in the
opposite order*, agrees too. The second half is the one with teeth: it fails any walk that reads
`world::markets`' own hash iteration order instead of the sorted clearing walk.

**E5** exercises the cap directly, including `oldest_first`'s read across the wrap. **E6** prints
rows-per-tick for the fixture and asserts nothing.

**There is no profit row, and that is the subject rather than an omission.** No cost basis exists
anywhere in the model (`stockpile_component` is `quantities[]`), so revenue is the only honest
figure a sale can produce. Lua-free; reached by the generic glob.

## `save_envelope_roundtrip` — the save ENVELOPE's first round-trip coverage (BL-685, NR-708)

`save_roundtrip.cpp` covers the **world** half (`world_save.{hpp,cpp}`). This is its missing
counterpart on the outer IOSG stream: `write_save_game` → `read_save_game`, asserting the clock,
`world_params`, the generation report, the app histories, the whole `ui_state` slice, and
BL-685's exchange ring *through the file* — including a **wrapped** ring, whose stored order is
not its chronological order, so a reader that dropped the wrap cursor is caught. S7 asserts the
refusal contract: a bumped version and a bad magic each refuse the whole file with both
destinations untouched.

**It links ImGui**, and is the second harness that does (after `font_glyph_harness`), for the
same reason one layer over: `src/core/save_game.cpp` includes `ui/ui_state.hpp` and so
`<imgui.h>`, which the headless tier excludes by construction — which is exactly why the envelope
had never been testable. It opens no window and creates no context. Hand-declared in
`CMakeLists.txt` above the glob; compiles `save_game.cpp` in alongside `io_world_obj`.

```
cmake --build build --target save_envelope_roundtrip   # from a vcvars shell
ctest --test-dir build -R "exchange_record_harness|save_envelope_roundtrip"
```

## `endemic_demand_harness` — the Endemic trade channel end to end (BL-647)

The eighth demand channel of MARKETS.md § Demand channels: `inject_endemic_demand` pulls a
wealth-scaled, nation-flavoured luxury basket (tobacco/spices/coffee/furs) into nation-anchored
markets each clearing tick. Six row families, all mutation-proved red at authoring: E1 wealth
gates the pull exactly (treasury + positive domiciled corp balances × `wealth_scale` × basket; a
broke nation injects nothing, a debtor corp contributes zero, a two-market nation splits with a
carve-invariant total); E2 character asymmetry is real (two nations crave measurably different
baskets off the pure seeded preference hash); E3 determinism (`==`-identical floats across two
same-fixture runs); E4 the BL-586 slice-2 placement gap is closed (`is_extractable` +
`can_place` accept a luxury deposit tile, a bare tile still refuses); E5 the shared tranche
survives both era bands and a banded row masks; E6 on the generated world the injected demand
survives `clear_markets` into priced state.

```
node tools/verify/build_harness.js endemic_demand_harness --run
```

## `campaign_lapse` — the spectated-campaign measurement instrument (BL-723)

The sweep battery's engine (BL-724…BL-729). Runs one spectated campaign — nobody seated, every
corp scorer-driven — under one parameter set and writes per-tick CSVs to
`build_gen/verify/lapse/<tag>/`: `corps.csv` (the seven budget flows + net + balance + holdings +
footprint tiles + market share, per corp per tick), `markets.csv` (price/base/supply/demand/
shortfall per priced good per market), `world.csv` (valued production — NR-774's GDP definition —
exchange revenue, convoys, active/idle buildings, corps in debt, stance pairs, treasuries, state
purchases), plus a manifest stating every parameter, override and proxy bracket. Overrides
(`--pop-scale`, `--bg-scale`) take the `--reach` pattern: applied after `load_from_lua`, echoed
in the manifest, authored Lua untouched. `--t0` runs the validity battery instead: A/A
byte-identity, a differential knob proof, zero-observation-fails, and a wall-clock ceiling — all
mutation-proved red at authoring. Visual half: `scripts/verify/campaign_lapse.lua` (capture-only,
no goldens — one Corporation-lens frame per game-year, stitched to a time-lapse outside the
engine).

```
cmd //c tools\verify\build_lua_harness.bat campaign_lapse
./build_gen/verify/campaign_lapse.exe --t0
./build_gen/verify/campaign_lapse.exe --tag baseline-s0
./build_gen/verify/campaign_lapse.exe --epoch 1960 --seed 0 --warm 0 --ticks 60 --tag debt-ind-s0
```

**Debt instrumentation (BL-745 / BL-746, 2026-09-02).** `corps.csv` carries, per corp per tick,
the balance delta attributed by tick phase — `convoys` (legs debited at dispatch), `agency` (the
corp AI batch: build cost and materials, hires, buyouts — capital, in no filed flow), `budget`
(the seven flows), `nation`, `arrivals`, `exits`, and `delta` = their sum, which is exactly
balance(t) − balance(t−1); row C3 asserts the residual is zero. Beside them: `produced_value`
(NR-774's GDP definition per owner), `bldg_active/idle/limited/unstaffed/exhausted/building/
mothballed`, `labour` and `supply_factor_mean` / `bldg_supply_zero` (BL-641's output scalar).
`debt.csv` has one row per corp that entered debt in the window: tick, focus, holdings by type,
the trailing-4-tick flows, and the dominant drain; the run ends with a histogram of dominant
drains and the median entry tick. Run it with no lead-in (`--settle 0`; `--warm 0` is the same flag) to see
where debt begins — the default lead-in is the game's 12-tick settle (`app::validation_ticks`), and its
ticks are unlogged, so a wave that starts inside them is not in the CSVs. Compare tags with the aggregator pattern in
`docs/development/DEVLOG.md` (2026-09-02, "every balance tracked").

## Build note (2026-08-30): the glob loop carries the sol2 + Lua INCLUDE paths

Since b668434c (the v0.1.21 cut), `tools/verify/harness_params.hpp` — the shared
`no_prehistory()` / `parsed_gen_config()` helper that around thirty harnesses include — reaches
`scripting/lua_state.hpp` and so `<sol/sol.hpp>`. `io_world_obj` publishes only `src`, so from a
**clean configure** every glob-declared harness that included that header died on

```
fatal error C1083: Cannot open include file: 'sol/sol.hpp'
```

before it ever reached a link — `determinism_harness`, `world_determinism`,
`spectator_determinism`, `quarterly_return`, `save_roundtrip`, `demand_census` and two dozen
more, i.e. most of the gate. An existing build tree kept passing on stale objects, which is how
it survived a release cut. The glob loop now puts the sol2 and Lua **include** paths on every
harness; a path costs a TU that does not use it nothing, and putting them on all of them beats a
hand-kept list the next shared header would fall off. **Linking** Lua stays opt-in — a harness
that constructs a `lua_state` is still hand-declared with `lua54`.

## `extraction_methods` — mines on a method (BL-1867)

M1-M12 run the shipped recipes on a one-market fixture: yield, labour, reserve, a short shelf, demand,
the one-way step, the technology gate, forecast against month, a stack, a shared shelf, the rival step.
M9 opens the shipped world. `--rules` runs the fixture alone, in seconds. `--twin <seed> <ticks>` runs
one world twice and names the first part that splits. `--census <seed> <years> [step]` counts who
mechanises, what engines are made, whether the step pays and how long deposits last.

Do not edit `scripts/*.lua` while a long harness runs: several load it afresh for each world.

```
bash tools/verify/build_lua_harness.sh extraction_methods
./build_gen/verify/extraction_methods.exe --rules
```

## `recipe_margin` — every recipe at base price (BL-744, sprint 31)

Authoring-time arithmetic over `scripts/recipes.lua`, `scripts/economy.lua` and
`scripts/world_gen.lua`'s `base_price`, for every processing recipe and every `k_extractable`
target in both era bands. No world is built. Two halves per row (PRODUCTION.md § The recipe
margin anchor): **M1** margin ≥ k × marginal cost at base; **M2** fixed cost covered at the price
floor at typical staffing. R0 non-vacuity, R5 every input priced, R6 differential red-proof;
R1–R4 are the anchor itself: they went red on 41 of 44 priced recipes the day the harness was
written, and the sprint-31 retune (per-band prices, the anchor route rule, the cost cuts) turned
them green. Registered with ctest, script-rooted.

Needs a live Lua state (it reads the authored tables, not a mirror):

```
cmd //c tools\verify\build_lua_harness.bat recipe_margin
./build_gen/verify/recipe_margin.exe          # from the repo root
```

or the CMake target `recipe_margin` (declared by hand, `lua54` linked). The two knobs live in
`economy.recipe_margin_anchor` (`profit_over_marginal` on the anchor route,
`alternate_profit_over_marginal` on every other route, `typical_workforce`); the harness prints
them and the roster's count at k′ = 0 / 0.5 / 1 / 2 so the bar can move on a measurement.

---

## landscape_score_harness — BL-770 slice 1, does the phase 6 objective discriminate?

Scores candidate landscapes with `src/world/landscape_score.{hpp,cpp}` and reports whether the
three ruled terms (chain completeness, supply:demand balance, and the spread rewarded for
unevenness) can tell candidate rosters apart at all. It is built to be able to **fail**: a flat
result is the deliverable, not a bug.

It carries two controls, and both are load-bearing. **R2.0** asserts the candidate fixtures
genuinely differ (corp and building counts) before anything is read into their scores matching —
otherwise "the objective is flat" is indistinguishable from "there was only ever one roster".
**Section B** scores different worlds, so "flat" can be told from "the scorer returns a constant".

```
bash tools/verify/build_lua_harness.sh landscape_score_harness
./build_gen/verify/landscape_score_harness.exe
```

Result as of 2026-09-06: the objective **does not** discriminate between rosters (every term at
relative range 0.000e+00 while the fixture moves 149→169 corps), because every term reads tiles,
markets and population and none reads a roster. A roster-aware term is owed.

---

## deposit_origin — BL-762, the Body phase places no biological deposit

Runs the shipped planetology → continents → tile pipeline over a few seeds, keeps the
`generation_record`, and reads what each of Pass 6's two phases actually placed. The classification
itself is guaranteed by a `static_assert` in `components.hpp` (a switch with no `default` over every
resource); this harness checks the **behaviour** that classification exists for.

D1 asserts no biological resource reaches the Body phase, D2 that no geological one reaches the Life
phase, D3 that nothing lands on a tile neither phase placed, and D4 that a manufactured good is
placed by neither. **D5 is the row that keeps the others honest**: an all-zero record satisfies D1
and D2 perfectly and proves nothing, so both halves must be non-empty. It also prints the per-resource
placement table, which is the readable form of the split.

```
node tools/verify/build_harness.js deposit_origin --run
./build_gen/verify/deposit_origin.exe [seeds]      # default 4
```

D6 is the crossing of the seam: the same body generated with the drift record withheld must place
coal and petroleum **elsewhere** (presence moves). **D6b** (BL-961) is its interior twin: with the
drift record kept and only Planetology's `thermal_series` withheld, the fossil **magnitudes** must
differ while presence does not — the series moves by about a percent over the record's depth and
the check is sized to that honestly rather than to a swing the physics does not give. D7/D8 hold
the world to still feeding and fuelling itself after the split.

## road_edges — BL-1340, a road is an edge between two tiles

Ben, from a playtest 2026-10-16: *"Roads should be directional, so they always cross the edge of two
tiles."* A road moved off the tile and onto the EDGE, where a river already was:
`tile_component::road_edges` holds a tier per hex side, two bits each, and both tiles of a crossing
carry it (side *i* mirroring side *i+3 mod 6*). LOGISTICS.md § 4 is the design; this is its guard.

**M1/M2** the mirror invariant over a generated world, with no crossing touching water — the
invariant everything else rests on, since a half-written edge would price a hop differently
depending on which way it was asked · **C1** `count_road_edges` reads sides 0-2 only, and an
independent walk of all six sides comes to exactly twice it, which is what every count of the
network (Logistic Points, network upkeep) now rests on · **E1** the ladder falls with tier and a
real `intra_body_path` hop costs strictly less across a laid crossing than with it taken away — the
row that proves the discount reaches the pathfinder · **E2** the same crossing prices the step
identically both ways, unlike a river · **S1** the v53 save round-trips byte-identically, mask for
mask · **S2** a pre-v53 stream (`write_world_snapshot_pre_road_edges`, verification-only) migrates
to the LOWER of each adjacent pair's two tiers, checked against an independent recomputation ·
**S3** one half of one crossing tampered with in the stream and the load is refused whole, the
target world untouched · **D1** two generations of one seed lay the same edges.

```
node tools/verify/build_harness.js road_edges --run
```

## life_reroll — BL-1339, does the wizard's Life Reroll give another world?

The Life round's Reroll bumps `world_preferences::roll[1]`, whose only consumer was
`resolve_preferences`' Life stream: `home_ocean`, `oxygenation`, `coal_climate`. The continents pass
is seeded off the body seed and reads `theta` / `mobile_lid`, which the System round owns — so sea
level and the oxygen story moved and the LAND did not (Ben, 2026-10-16: "I'm still getting similar
landmasses either way"). `home_land_roll_fold` (`planetology.hpp`) folds `roll[1]` into the home
body's continents seed and the BL-276 acceptance gate's tile seed, and nothing else.

R1 the same roll reproduces its world · R2/R4 eight rolls give eight distinct land rasters,
`height_bias` fields and plate assignments, measured on the shipped
`generate_home_surface_preview` · **R3 is the load-bearing row** — a different digest is not a
different map, so every roll must move >= 10% of the land/sea mask (measured 37–58%) · R5 the
System round's accepted values, the plate COUNT and the drift SPEED are bit-identical across the
rolls, with the drift speed checked against the value CONTINENTS.md derives from `theta` rather than
against a sibling roll · R6 roll 0 folds to exactly 0, so goldens, fixtures and the curated seeds
keep their worlds, and the first 64 rolls fold to 64 distinct values.

R5 is conditioned honestly: `resolve_preferences` folds the ATTEMPT index into all three streams, so
a Life roll that changes the attempt count moves the System draws too. That is pre-existing — it was
already true of the three Life draws — and is reported per roll rather than asserted away.

```
node tools/verify/build_harness.js life_reroll --run
```

## continent_drift — BL-763/BL-764, the drift time axis and the Lagrangian frame

C-rows check the drift clock: a stated epoch length and depth, and `continent_snapshot_at`
reconstructing any past plate configuration purely. **C1 is load-bearing** — epoch 0 must reproduce
`continent_state::plate_id` bit-identically, or every deeper epoch is fiction.

P-rows check the frame of reference: a tile as a material point on its plate, asked where it was and
what climate it sat in. **P1 is the same kind of row as C1** — at epoch 0 the position, band and
moisture cell must be exactly the present ones, which is what guarantees nothing downstream moves.
P2 is the consistency that makes the two one model: a tile's offset from its plate's seed is constant,
so ground rides its plate rather than sliding across a reshuffling partition.

```
node tools/verify/build_harness.js continent_drift --run
```

## span_seed_isolation — BL-1083, does a per-span reroll counter re-seed ONLY its own span?

The wizard's reroll is per stage (STARTUP.md § Each pass round is rerollable): `world_params::span_seed[k]`
is folded into exactly one span's seed — [0] the migration, [1] Empires, [2] Exploration, [3]
Industrialisation — so a non-zero slot must change span k's record and every later span's, while every
EARLIER span's record stays byte-identical. The harness builds `world_params{}` (or `--seed N`) once
per variant — zero, zero again (the control), each slot at 1, and `era_seed` at 1 for the legacy term's
reach — twice each, stopped after the migration and after the Industrialisation span, exactly as the
wizard's rounds stop, and digests the four `era_timelapse` records field by field. **C1 is the control**:
without it every "identical" row could be two builds agreeing by accident.

S0's migration row is the one to read carefully. The colonisation walk consumes no seed
(COLONISATION.md § No actor), so slot 0 reaches the daughters' names, tongue drift and aggression and the
furnace lag — every later span moves, the Culture round's own record does not. The harness prints that
reading under the rows when it sees it; whether the migration should carry dice is a design call.

```
node tools/verify/build_harness.js span_seed_isolation --run
```

## world_cursor_equivalence — BL-1084, does a stage run on a COPY build what the single call builds?

`make_hard_coded_world` is a composition of six stage functions over one `generation_cursor`
(`src/world/generation_cursor.hpp`): life_gate, culture, empires, exploration, industrialisation,
tail. The wizard moves one world forward by running each round's stage on the slot the round before
it closed, so a stage on a copy must build exactly what the single call builds. Per curated seed
(`docs/generation/seed_library.json`), with the app's generation inputs (the parsed world_gen.lua and
works.lua): **(a)** the composition in place, digested at every boundary; **(b)** the staged build — at
every boundary the cursor, report and fixture are copied, the copy rebound, the ORIGINAL FREED, and the
next stage run on the copy; **(c)** `make_hard_coded_world` itself against (a)'s tail. (a) and (b) must
agree at every boundary on the ownership records (every span's `era_timelapse`), the polity tables, the
world (world_determinism's deep digest, shared through `world_deep_digest.hpp`), the cursor's own
members (by content, not size, wherever the tail or a later span reads them), and the report. A
non-vacuity row asserts the digests can see every stage, and two **negative controls** perturb one
member of a copied cursor (a settlement history line at culture, an Exploration sea leg at
exploration) and assert the same comparison reports the difference.

`--measure` (default seeds 0 and 28, no tail) prices the reroll path: copying a closed stage's cursor
against replaying to it from a held Life-gate cursor and from the params, and asserts each replay lands
on the walk's own digests. Timings are wall clock, reported and never asserted.

Three full shipped worlds per seed: an hour-scale run in Release on the sixteen seeds, so it is a
`sweep`-labelled ctest. `--seeds 0 --no-one-call` is the one-world smoke form.

```
bash tools/verify/build_lua_harness.sh world_cursor_equivalence
build_gen/verify/world_cursor_equivalence.exe                       # K2: the 16 library seeds
build_gen/verify/world_cursor_equivalence.exe --measure --seeds 0,28 # K3: copy vs replay

## rival_march_census (BL-1540, rival march supply) — a kept check

Does a rival's march weigh its supply without losing its wars? On the app's start world, settled and seated
as the app does it, then stepped as the app steps it, one `ROW` per seed at quarter 8 and at `--ticks`: the
rivals' opening armies starved, by cause and by what they stood on; the wars, battles, cessions, occupied
tiles, re-entered tiles and fronts moved; and `rival_march_tally`, how often each path of the score fired (fed push, prize push, priced push,
refused on supply, refused at the battle, fall back and how many went home, re-weigh, assign refused, a hungry march to a front at
odds, a priced push onto its own occupied ground). A measurement: the exit code gates only that the player's
nation is never acted on, counted at the verb door; raw moves on its units are information, since a retreat moves a
unit nobody ordered. `--red-case` lifts the scorer's guard, as spectate does, and fails if that gate stays 0. Keep it: it is the one read of the starvation and the wars side by side, and the
scorer's rows (`fronts_harness` F13, `carried_supplies_harness` S15) prove the arithmetic, not the campaign.

    bash tools/verify/par_seeds.sh rival_march_census --tier full --build -- --ticks 20

## market_census (BL-1125 M1, BL-1003 R6)

The market census on the world the player is handed: the shipped arc, built in app order as
`player_seed_sweep` builds it (the search, the settle, the seat), then a four-tick play year. Per
curated seed: markets per body by source (capital shell / carve, and the carve's junction-lowered
count from the report); which close marked each shell and whether its maker still holds it at
1960; catchment tiles and population per market (`market_for_tile`), the distribution and the
smallest ten; the share that clear nothing over the play year (the exchange record, read after
every clear); nearest-neighbour spacing in tiles and traversal cost. Then BL-1003 R6: corporations
whose home-body buildings route to two or more markets, and the search's own invariants (V1-V5)
on this world's walk, with V6 reporting whether the handed-over world re-scores as the search
scored it.

**A report.** Its failing rows are its own identification checks (a shell is identified three
ways: id order and anchor tile, the capital price premium, and the has_market region table) and
the search's invariants. The header states how every reading is taken. It prints D_land and
D_settle for comparison against `player_seed_sweep`'s shipped pins: the one departure from that
path is an `era_minus_one_fixture` handed to generation, which generation only writes.

Registered as a **`sweep`**: a full world, a search and a settle per seed.

```
bash tools/verify/build_lua_harness.sh market_census
./build_gen/verify/market_census.exe [--seeds 46,28] [--live-ticks 4] [--no-traversal] [--list 10]
```

## centre_census (BL-1130)

The population-centre census on the world generation hands the landscape search: the shipped
arc, built by `build_app_base_world` (generation, setup, recipes; no search — the search founds
no centre). Per curated seed, on the home body: the history (battles, conquests and foundings
per span, from the generation report — the Era −1 sim reads `region::centres`); urbanisation
(population, urban heads and share, the industrial heads where the tree carries them, the
largest region's heads); the sim record (regions, the sum of `region::centres`, the per-region
count histogram); every centre, the land tiles hosting one and the land stamped urban; the scale
mix by `k_population_for_scale` rung; the fit of the carve against each region's cell of the
settlement partition (`nearest_region`) — spills out of the source cell, the NOMINAL footprints
by the carve's scale against the cell, the urban tiles PAVED ACROSS a cell edge (no centre of
their own cell stands on or beside them), regions with no placeable tile, and groundless regions
(and whether they still carry a centre); where the density is (regions packed one to a land tile,
and the carved centres standing in such cells); road tiles (streets vs the network) and markets;
the count against the ~500 aim (a reading, never a gate); and the BL-1042 stockpile — points, to
carved centres, and unspent by reason. `--map DIR` writes one road-field PPM per seed in
`gen_step_costs --roads-map`'s colours, and one centre map per seed coloured by origin (carved by
scale, province anchor, national coverage).

**A report on density; two rows FAIL.** The instrument's own (a world with no urban map or no
carved centre, which would make every fit row vacuous), and **the cap**: the saved sim record
against its final cells by `region_centres_fit` on the cells' standable ground — no living
region carries more centres than its ground holds, and none on a cell with no ground carries one.

Registered as a **`sweep`**: a full world per seed.

```
bash tools/verify/build_lua_harness.sh centre_census
./build_gen/verify/centre_census.exe [--seeds 46,28] [--map DIR]
```

## well_gate (BL-1198)

The Well (PRODUCTION.md § Extraction buildings): an extraction_site targeting water with no ice
deposit, gated on fresh-water adjacency. Placement rows on a hand-built 5x5 grid — river tile
valid, lake-shore valid, sea-coast-only and dry inland refused `not_fresh_water`, the lake itself
refused `ocean`, an icy deposit on a river stays an Ice Extractor, a lakeshore is still not a
coast, `construct_building` places and refuses through the real seam — and the MULTI-TICK economy
row: a staffed Well yields water every tick for six ticks at base_rate × `k_well_rate_scalar` ×
labour, never exhausts and draws no reserve; the same site forced onto dry ground yields nothing.
Exits non-zero on any FAIL.

```
node tools/verify/build_harness.js well_gate --run
```

## well_census (BL-1198)

Per seed on the shipped start: the ground (habitable land tiles qualifying for a Well, by river /
lake-only, unoccupied), the markets holding one, and the water sites built (Wells vs ice: placed,
running, output, markets, water's mean px/base) at sample play ticks. Steps exactly as
`market_viability` does (settle, seat, play with orbits/surveys), so `--income` reads the same G2
window (play 26-50): field income split by water-site owners and the rest, water sold by Well
vs ice owners, corp-sale revenue per good (diff two runs), and the handoff cohort alive at the
last tick (G3). `--scorer` prints the scorer's top Well candidates with their reach verdict (it
warms the reach cache, so leave it off for a reading). `--trace good,good` follows each good per
play tick: produced, sold by corporations, pool holdings after the tick split into reserved (own
processors) and order-held (a standing sell order takes the pool off auto-surplus), convoy cargo,
and exchange-ring rows lost. A report; no gate.

```
bash tools/verify/build_lua_harness.sh well_census
./build_gen/verify/well_census.exe [--seeds 0,43,10] [--ticks 400] [--samples 0,50,200,400] [--income] [--scorer] [--trace water,steel]
```

## scorer_clock (BL-1198 cold review)

Milliseconds per PLAY tick of each economy-step phase on the shipped start (settle, seat, then
play stepped as `market_viability` steps it), read from the BL-1117 phase clock armed per tick:
the mean and max of `corp_strategic` — where the scorer and `rank_extraction_sites` run — and the
whole step. Wall-clock is read for the report only. Trajectories differ between builds, so a
phase total compares workloads as well as code; time a single function by instrumenting it.

```
bash tools/verify/build_lua_harness.sh scorer_clock
./build_gen/verify/scorer_clock.exe [--seeds 11,0] [--ticks 50]
```

## lp_coverage_census (BL-1351)

The Logistic Point coverage census on the world the player is handed: does the fold's
`seed_logistics_sources` (logistic_points.cpp) really give every nation points across its ground,
and can the expected picture — a centralised capital with many points, fading with distance,
extended by outlying hubs — appear at all? A **report; no gate, no pinned band.**

Per seed it builds the shipped start with the fold's last three calls held back
(`harness_charter_input::skip_state_handover`), makes the state and rail handovers itself, then
**times** `seed_logistics_sources` on its own — the pass runs at every world fold. Then, per nation:
sources by network; how many of the hubs THIS pass placed stand on a market `centre_tile` against a
consumer's own tile (with `centres_on_land`, the ceiling on the centre route, since the pass allows
at most one hub per centre); pool against claim and the realised margin against `k_pool_margin`;
the coverage distribution over the nation's ground (and over its DRY ground alone — a nation owns
its shelf water and lakes, which no road or rail field can enter), over its building tiles and over
its consumers;
and **points incident** at the capital tile against the most distant covered tile, plus mean points
per tile in four distance rings from the capital. Points incident is the harness's own derived
quantity (the sum of the host's sources' made points × their reach at that tile) — the shape of the
source field, not a cap, since the pool is not spatial. Buckets: majors / minors, coastal /
landlocked. Every nation whose pool falls short of its claim is named with its shortfall (`S` lines).

It gates on rules (`R`, `P`, and BL-1420's `UC`: **no consumer is unconnectable** — rule 3's
excuse for an uncovered consumer is itself checked, so every `U` line fails the seed); `RULES`
is the verdict and the exit code.

Every line is `key=value` records (`K` markets, `W` world, `N` nation, `B` bucket, `S` shortfall,
`T` totals) so two runs diff cleanly — it is the BEFORE baseline for roads-as-edges, the road-tier
reach extension and rail's point-to-point carry.

```
bash tools/verify/build_lua_harness.sh lp_coverage_census
./build_gen/verify/lp_coverage_census.exe [--seeds 0,28,46] [--no-nations]
bash tools/verify/par_seeds.sh lp_coverage_census --tier full      # the 16 library seeds
```

## Which builder?

Do not guess. `build_harness.js` **derives** it and refuses with the reason and the exact command:

```
node tools/verify/build_harness.js <name>        # SDL/Lua-free world superset
bash tools/verify/build_lua_harness.sh <name>    # needs a live Lua state (22 of 139)
cmake --build build --target <name>              # includes core/save_game.hpp (links imgui)
```

A harness failing on `sol/sol.hpp` or `LNK2019` is the **wrong builder, not broken code**.
