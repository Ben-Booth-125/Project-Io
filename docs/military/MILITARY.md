# Project Io — Military

> **Settles:** how force works in the campaign — what resolves a campaign battle · how terrain
> defends and attrits · what a unit is and which domains it may traverse · where units are raised
> and on what roster · how a march is queued and what turns stance plus position into a fight ·
> what standing force costs each tick · why economic reach is military reach · the four theatres
> and their units' stats · soft and hard attack · fronts · missiles and nuclear use.
> **Not here:** how force works inside the Era −1 sim — its own resolver, band ladder, naval and
> forage rules (MILITARY_HISTORY, a generation doc) · how a rival *decides* to use force
> (AI_OPPONENT) · what hostility and friendship *are* as quantities (RELATIONS) · what a nation
> may declare or hold (NATIONS).
> **Confused with:** generation/MILITARY_HISTORY.md, politics/RELATIONS.md, ai/AI_OPPONENT.md.

The military layer is **how force works**, as opposed to how a rival *decides* to use it — that
stays in [`docs/ai/AI_OPPONENT.md`](../ai/AI_OPPONENT.md). Its parts are: two battle resolvers
and the calibration they share; a terrain model; a unit that is a group token on a tile; a muster
building and the hire verb that raises units at it; an era-keyed roster; a march seam; an
engagement trigger that turns stance plus position into a fight, and the two surfaces a fight
reports through; a per-tick upkeep pass; and one rule above all of them — **economic reach *is*
military reach**.

The relational substrate a fight reads — directed hostility, symmetric friendship — is owned by
[`docs/politics/RELATIONS.md`](../politics/RELATIONS.md). This document owns what hostility
permits *militarily*: interdiction, engagement, and the march queue.

---

## The two resolvers, and the two documents

There are **two** battle resolvers, and the split is deliberate. Ben ruled it 2026-08-13,
overturning BL-315's (armed house conflict spine) own earlier engine-parity strand.

They answer different questions. `resolve_battle` answers "region beats region, this year" in
one scored evaluation, because the Era −1 sim runs millions of those. `resolve_campaign_battle`
answers "two forces in a province, over a short span, with a player who may pull out".

**Since 2026-09-06 the two resolvers also have two documents.** `resolve_battle` and everything
else the Era −1 sim does with force — the band ladder, naval, sea legs, the forage simplification
— moved to [`../generation/MILITARY_HISTORY.md`](../generation/MILITARY_HISTORY.md). **This
document owns the campaign-era model: what the player meets.**

Ben's reason for the split is worth carrying, because it is a rule about doc scope and not just
filing. The sim's rules *"apply specifically to generation, and more specifically to ancient
history"* — they are the cheapest things that produce a believable past, and stating them here
made them read as claims about the game. One of them was actively false as a general claim.

**Nothing is shared but the terrain table (Ben, 2026-10-26).** The campaign resolver scores its
own rounds from soft and hard attack against hardness (§ The campaign force model), and no
longer calls `resolve_battle`. `resolve_battle` stays the Era −1 sim's alone. This overturns the
2026-08-13 reading that the calibration was shared: the two resolvers now answer their questions
with two different models, and only `terrain_combat`'s table is read by both.

### `resolve_battle` — nation scale — MOVED

**It lives in [`../generation/MILITARY_HISTORY.md`](../generation/MILITARY_HISTORY.md)**
§ The resolver, together with everything else the Era −1 sim does with force (Ben, 2026-09-06).
That document is a **generation** doc: the sim is a pass that builds a world, and its rules are
the simplifications that make two thousand years of history cheap enough to generate — not claims
about how war works in Io.

**Nothing here depends on it** (Ben, 2026-10-26). The campaign round is scored by the soft/hard
arithmetic in § The campaign force model; `resolve_battle` is a generation function.

### `resolve_campaign_battle` — campaign scale

`src/world/campaign_battle.{hpp,cpp}` (BL-315, armed house conflict spine). Campaign-scale: two
forces over a tile, fought round by round until a side breaks or leaves the field. Its
production caller is `run_battles` (§ Battles); `tools/verify/campaign_battle_harness.cpp`
asserts it in isolation.

**A battle draws only where a shot lands** (Ben, 2026-11-27, overturning 2026-10-29's "no
draw"; § Battles, "Sub-units"): each sub-unit in the line picks the enemy sub-unit it fires at by a
draw. There is no swing and no per-battle roll: a side's totals are arithmetic, and only where they
land is drawn. The battle's identity is folded into a **seed** — `campaign_battle_identity`,
`{attacker, defender, tile, tick, world_seed}`, the pair packed in role order — and every draw is a
pure function of that seed, the round and the shooter, so the same save replays the same battle. The
seed also varies the wording of the battle's phase lines (§ Dispatches and the card). `world_seed` is the province partition's seed — `world` carries none
of its own, and the partition's is stable for the world's lifetime.

**The span is modelled explicitly.** `begin_campaign_battle` opens a fight and resolves nothing;
`step_campaign_battle` fights one round; `withdraw_campaign_battle` breaks off;
`campaign_battle_result` reads the record. A caller steps it round by round. The priced
`withdraw_campaign_battle` is a resolver primitive only: no campaign verb calls it, because a
campaign side leaves a battle by marching away, free (§ Battles, "Breaking off"). The `withdraw_*`
rows below price that primitive and nothing in play.

`resolve_campaign_battle` is a convenience wrapper over those, taking a **scripted** withdrawal
plan. It adds no rules of its own, so a scripted run and a stepped one resolve identically; its one
extra is a ten-year round budget, so a scripted harness run always returns. The live daily pass has no cap.

**Each round.** Every sub-unit in the line deals its hits by the soft/hard arithmetic (§ The
campaign force model), with **no swing**; the only draw is each shot's target (Ben, 2026-11-27).
A side breaks when none of its sub-units stands in the line, not at a strength threshold.

Tuning lives in `campaign_battle_params`, as data, on the `corp_ai_params` precedent:

| Field | Default | Meaning |
|---|---|---|
| `absorbed_land_permille` | 250 | Share at which hits within the target's defence (or breakthrough) land; hits beyond it land in full |
| `hp_share_permille` | 300 | Share of landed damage that kills men; the rest spends readiness |
| `hp_cost` | 400 | Milli-hits of HP damage that kill one man |
| `readiness_cost` | 185 | Milli-hits per man that spend a unit's whole readiness |
| `day_damage_permille` | 125 | Every day's landed damage (men and readiness alike) is scaled by this — what makes a battle weeks long |
| `entrench_ratio_permille` | 1250 | Within this ratio of raw hits either way, the battle is dug in that day |
| `entrench_casualty_permille` | 100 | A dug-in day's men losses are scaled by this: the drop falls on the men, the readiness share lands in full |
| `terrain_attack_scale` | 1000 | How far `terrain_defence` divides the attacker's hits — a mountain halves them |
| `wavering_readiness` | 300 | Side readiness at or below which the phase reads wavering |
| `morale_win` / `morale_loss` | 50 / 100 | Morale a battle's winners gain, and its losers and every retreating unit lose |
| `readiness_recovery_permille` / `morale_recovery_permille` | 200 / 25 | Out of contact, per day (§ Marching, Ben 2026-10-28; raised for attrition, Ben 2026-11-27: fit in five days, a lost battle's morale back in four): readiness regained (by supply, never above morale), and morale's step toward supply |
| `withdraw_base_permille` | 20 | Flat price of turning your back at all |
| `withdraw_per_round_permille` | 6 | Added per round already fought |
| `withdraw_per_round_cap_permille` | 250 | The most the per-round term reaches (day 42, about a parity battle's length), so the dearest exit is 670 per-mille of the leaving side's men |
| `withdraw_pursuit_scale` | 400 | Share of how far behind the withdrawing side is |
| `rounds_per_day` | 1 | Rounds fought per day (§ Battles ruling 3, Ben 2026-10-28) |

**The strength reading is side readiness**: a side's men-weighted mean readiness, read against the
units still in the fight.

**The curve** (`campaign_battle_harness` C4, base infantry on plains, one fight a ratio): attacking is dear, and the break is a **step at about 1.5:1 in men** — at 1:1 and 1.25:1
the attacker breaks, from 1.5:1 the defender does (row "C4 TARGET the break sits at about 1.5:1").
With no swing (Ben, 2026-10-29, overturning NR-204's "a narrower swing made the edge too safe"), the
same inputs always give the same battle.

**A battle has no maximum duration (Ben, 2026-10-29).** *"They continue while one unit is trying
to move and end when readiness runs out. Some battles may easily take 90-180 days."* A battle runs
for as long as the attacking side still holds its order to move onto the defended tile, and it ends
only when a side's readiness is spent (broken) or a side has left the field. An attacker leaves
by marching its units away, free (§ Battles, "Breaking off"). There is no round cap and no stalemate by
exhaustion of rounds: the attacker's recon (§ Recon) builds within days, always inside a
battle. **A battle is weeks long, not days (Ben, 2026-10-29):** the daily round's readiness
damage is scaled so that a battle at parity runs about **30–60 days**, one at 1.5:1 runs longer
still. **An uneven battle is weeks long too (Ben, 2026-11-25):** a battle at **2:1 runs about 30
days** and one at **3:1 about 15**, so a battle takes one to two months and only a gross mismatch
ends inside a fortnight. Above 1.5:1 the length falls steadily with the ratio and never steps.
**A side with no readiness left breaks at once**: once no sub-unit of it stands in the line, it is
broken at the end of that day (§ Battles, "Sub-units"), however its men compare. **There is no rout
term (Ben, 2026-11-27, retired):** an uneven battle is quicker only because the larger side fires
more. Every day's damage is scaled by the same `day_damage_permille`, however the sides compare, so
a swing in the ratio — a fresh unit joining a worn fight — moves the damage in proportion to the
fire and no further. **Breaking a defender takes about 1.5:1 in men** (Ben, 2026-10-29,
keeping the ratio the uncapped battle produced). The round's damage is calibrated to the day — one round is one day's fighting, so the
per-round numbers above are a day's — and a commander gets a decision every day of the fight, a
break-off taking effect at the next day's pass.

**Like forces entrench (Ben, 2026-10-29).** When the two sides' raw hits stand near parity —
neither side dealing much more than the other — the battle **digs in**: the deaths that land drop to
a tenth (`entrench_casualty_permille`), and the readiness lands in full. A battle that leaves the
near-parity band leaves entrenchment, and fights on at the ordinary rate.

**Stocks refill in a battle; readiness does not (Ben, 2026-11-27).** A unit in a fight is restocked
every day like any other (§ Carried supplies), at its supply share, so a well-supplied side keeps its
fire up while a starved one's falls. Its **readiness recovers only out of contact** (§ Marching): no
battle restores it, dug in or not. So no fight holds forever — two fully supplied equal sides fight
it out like any parity battle — and supply decides a fight through the fire each side can keep
putting out. This retires the dug-in readiness recovery of 2026-10-29, under which two fed sides
held each other indefinitely.

**A battle has no swing (Ben, 2026-10-29: "remove the swing too"), and draws only its targets
(Ben, 2026-11-27).** No per-round swing and no per-battle roll: a side's damage each day is the same
arithmetic on the same forces, ground and supply. Which enemy sub-unit each shot lands on is drawn
from the battle's seed (§ Battles, "Sub-units"), so two battles on the same inputs spread their
damage differently but replay exactly from a save. What keeps a fight open is entrenchment and
supply, not the draw.

**The target lengths.** Base infantry, one fight a ratio (`campaign_battle_harness` C4's sweep and
its TARGET rows): about **50 days at parity** (the attacker
breaks; "C4 TARGET a parity battle is fought out in 30-60 days"), **about 90 at 1.5:1** (the
longest, the contested band; "C4 TARGET a 1.5:1 battle runs longer than parity"), then falling
with the ratio: **about 30 at 2:1 and about 15 at 3:1** (Ben, 2026-11-25). A side whose line is
empty breaks the same day. Through the daily pass, modern infantry on plains, fully supplied
(`move_by_days_harness` D6): parity is fought out in about 36 days, and the uneven ratios keep the
same ladder. Two equal fully supplied sides fight it out inside the parity lengths
(`campaign_battle_harness` "C7 two equal fully supplied sides fight it out in 30-60 days"); a starved
side (supply 300) breaks first, attacking or defending, because its supply cuts its hits ("C7 a
starved ... breaks"). Every fight that lands hits ends in time,
however slowly — a day's sub-unit losses carry to the next ("C7 ... no freeze by truncation": supply
50 a side, 300 men, breaks on day 2922); only a fight in which neither side lands anything runs on
until the attacker breaks off. **Recon decides how a battle opens, not how long it lasts**
(`land_recon_harness` M1): a blind base-infantry attack sees in full from day 4, and parity and
1.5:1 run 51 and 89–92 days with recon or without.

**Leaving is a first-class move, not a failure state, and it is free (Ben, 2026-11-27).** The
priced withdrawal is retired: a side leaves by marching its units away (§ Battles, "Breaking off").
The rounds already fought have cost their own attrition, and that is the whole price of a late exit.

**Who holds the field.** When a side leaves, the side that stayed holds it, even if it was losing on
points; ground is held by being on it. Breaking is checked *after* a round resolves, so a routed
side still took and dealt that round's damage. Both breaking at once resolves in the defender's
favour, consistent with every other tie across both paths.

Ends are enumerated: `attacker_broken`, `defender_broken`, `attacker_withdrew`,
`defender_withdrew`; a `*_withdrew` end names a side that left the field. Leaving is its own
end state rather than a flavour of defeat. (`stalemate`
remains a value only so an older save still reads; nothing produces it.)

---

## The campaign force model (Ben, 2026-10-26)

Force acts in four theatres — **land, air, sea and space** — and is set across 1960 to the near
future. The research behind it, and the comparable games it learns from, is
[`../research/MILITARY_1960_PRESENT.md`](../research/MILITARY_1960_PRESENT.md). Every stat a fight
reads is shown on the surface that reads it.

### Land — the unit's stats

| Stat | Grain | Meaning |
|---|---|---|
| **HP** | stored, per unit | Men and equipment fit to fight. **At 0 the unit dies.** Refilled over time by drawing equipment and manpower (§ Refit). |
| **Readiness** | stored, per unit | Cohesion in contact. Takes most of the damage. **At 0 the unit retreats** one tile away from the enemy. Recovers out of contact. |
| **Morale** | stored, per unit | Will to fight. Scales the unit's attack and caps its maximum readiness. Moved by supply, victories, losses and its nation's war exhaustion. |
| **Food** | stored, per unit, ‰ | The carried food stock (§ Carried supplies). Below full, a flat penalty; at zero, the unit starves. |
| **Ammunition** | stored, per unit, ‰ | The carried ammunition stock. Scales every combat stat, floored at 20%. |
| **Equipment** | stored, per unit, ‰ | The carried equipment stock — the kit fit to use. Scales every combat stat. |
| **Supply** | stored, per unit | Two quantities. The **Logistic Point share** granted at the unit's tile (§ Upkeep, "Supply is drawn where the unit stands") is what resupplies the three stocks. `supply_factor_permille`, moved by the one decay rule (an unpaid wage, an unmet goods draw, the share), moves readiness and morale. Neither scales the round of its own. |
| **Soft attack** | class × equipment | Hits per round against a target's soft share. |
| **Hard attack** | class × equipment | Hits per round against its hard share. |
| **Hardness** | class × equipment, 0..1 | Share of the unit that is armoured. |
| **Defence** | class | Hits absorbed when defending. |
| **Breakthrough** | class | Hits absorbed when attacking. |
| **Recon** | class × equipment | Recon the unit adds to its side's recon stock each day it attacks, and to the opening when it faces the tile (§ Recon). Every class has a base above zero. |
| **Stealth** | class × equipment | The recon an attacker needs to land its full hits on the unit (§ Recon). |

**The arithmetic.** A unit's hits on a target are
`soft_attack × (1 − target.hardness) + hard_attack × target.hardness`, scaled by its morale and
its carried supplies (§ Carried supplies), then — for an attacker — by its **recon against the target's stealth**
(§ Recon). The defender's ground divides the attacker's hits (`terrain_defence`: a mountain halves
them). **A bridge favours the defender (Ben, 2026-12-31: *"Bridges should give a large defensive
advantage too"*):** a unit attacking off a bridge, or onto one, fights at 40% of its strength
(`bridge_attack_permille`), on top of the ground's own. The target absorbs up to its defence (defending) or breakthrough (attacking), raised by
fortification; absorbed hits land at a fraction, the rest in full. Landed damage
splits between HP and readiness, readiness taking the larger share, so most fights end in a
retreat rather than a death — which is how real units fail. **There is no piercing-versus-armour
check**: hardness alone carries "infantry cannot hurt tanks".

### Technology and strength (Ben, 2026-12-28)

What a nation has researched scales what its forces do: a few per cent a node, a major more.

- **A land unit** deals more hits and absorbs more, in every battle it stands in; a battery's shelling
  and an air defence unit's fire are scaled the same way. *Precision Munitions* counts for the side that attacks and never for the
  side that defends.
- **An air wing** and **a ship** are worth more strength each day, on whatever they do that day. A
  bonus that names land units leaves wings out. One wing's bombs are a few whole hits a day, so the bonus
  there lands as an extra hit on that share of days.
- **Military strength is public, technology included (Ben, 2026-12-29).** *"Military strength should
  be publicly visible alongside number of units in the nation ledger - this should be an estimate of
  the strength of forces, so it includes technology."* The Diplomacy ledger's Nations view shows both
  for any nation (`../ui/ledgers/diplomacy.md`), and a rival weighs a war on the same strength
  (`../ai/AI_OPPONENT.md` § 11). *Precision Munitions* is left out of it, since it counts only on the
  attack. What a nation has **researched** stays private: a rival's unit card carries no technology term.

### Carried supplies (Ben, 2026-10-29)

**A unit carries three stocks — food, ammunition and equipment — each in per-mille of full.** A
fuelled vehicle — a motorised, mechanised, armour or light armour row its roster gates on energy —
carries a fourth, **fuel** (Ben, 2026-11-19). A pre-modern row's energy gate stands in for
saltpetre, and its foot carry no tank. They are stored on the unit and move every day: food is eaten at the unit's ration
rate, ammunition is spent by every day the unit fights, equipment is lost to battle and to wear,
and fuel burns in camp, faster on the march and faster again in battle. They are
**refilled by the monthly supply draw** (§ Upkeep, "Supply is drawn where the unit stands"): the
share the network granted for the month arrives as a daily resupply. **Restock scales with cover
(Ben, 2026-10-29):** each day a stock receives `share × (daily need + restock rate)`, capped at full
— *"half cover then drains more slowly, full cover refills"*. A unit covered in full refills by the
restock rate a day; a unit covered in part drains at the shortfall, more slowly than its bare need;
the share at which a stock holds steady is `need / (need + restock rate)`. The sub-‰ remainder of a
delivery carries from day to day, so rounding never drains a covered unit. A unit raised at a base
starts full. **A unit past its roads is unfed even at home (Ben, 2026-10-29)**: a home garrison on a
tile its network does not cover draws nothing, and starves like any other unit. **"Past its roads"
is more than 6 tiles from them (Ben, 2026-12-06):** a unit within 6 tiles of a road of its nation's
network draws its supply at that road, and its treasury pays the haul by quantity, from the market
centre to that road and then off-road to the unit
([`LOGISTICS.md`](../economy/LOGISTICS.md) § A unit pays its haul from the nearest road).

**The stocks are bought (Ben, 2026-11-19, overturning 2026-10-29's "only the road gap
starves").** Once a month each unit pays for what its stocks were delivered: a month's **camp
drain** at the ground it stands on, plus what a fight, a march or a refill was delivered beyond it
(the stock's **account**, paid and cleared each month). So a war's shells and a march's fuel are
bought in the month after they are spent, and a quiet unit at full stock buys its camp drain and
nothing more. Food takes rations, ammunition ordnance, equipment the goods of the man's **kit** —
his class's equipment and his design's — and fuel refined fuel; a coal-burning economy can neither raise
armour nor run it (Ben, 2026-12-28). The purchase is one bid on the market the unit's tile clears against, by the
one goods path (§ Upkeep): the whole want is posted, and what the shelf holds is sold and billed to
the nation. Each stock's **bought share** is the share of its goods the shelf sold.
**A unit draws from its SHQ, never the shelf (Ben, 2026-12-18; `../economy/MARKETS.md` § The one held
stock).** This overturns the shelf purchase above: a unit's monthly supply comes off its nation's one
stockpile, at its **capital** (Ben, 2026-12-19), bought in advance. The unit pays the haul from the
capital wherever it stands, so an army abroad is fed from home and a far front wants a railroad. The
**bought share** becomes the share the stockpile held: a unit whose SHQ holds none of a good draws
none of it. On another world a unit draws from its nation's stockpile at its capital there, its base, supplied by rocket (Ben, 2026-12-21); with no base there it draws nothing. **A stock refills
at the lower of its road share and its bought share** (Ben, 2026-11-19): a road that reaches the
unit and a shelf that feeds it are both needed. So an unbought ration starves as surely as a road
that does not reach. An unpaid wage still only lowers readiness and morale, through the supply
factor (§ Upkeep). **Starvation runs from the handoff (Ben, 2026-10-29):** the pre-game settle
keeps every stock full, and the stocks move only once the campaign begins.

- **Hunger.** Below full food, the unit takes a **flat −15% to its attack and to its readiness
  recovery**. It is a flat step, not a slope: a hungry army is a worse army at once.
- **Starvation.** At zero food the unit **loses HP linearly, its full establishment over 180 days**
  (1/180 a day), and its **readiness is capped at its HP share** (men over establishment), so a
  starving unit's strength falls with its men. Food returning stops the loss; it does not return
  the men (that is refit's, § Land — equipment, refit and manpower).
- **Ammunition and equipment.** Each **scales every combat stat in proportion** — soft attack, hard
  attack, defence and breakthrough. **Ammunition is floored at 20%**: a unit out of shells still
  fights with small arms at close quarters. Equipment has no floor. The two multiply, with morale.
- **Fuel (Ben, 2026-11-19).** It scales every combat stat as ammunition does, floored at 20%, and
  multiplies with the others. **A unit whose fuel is gone cannot march**: the order is refused, and
  an order in flight holds where it stands until fuel arrives, burning only its camp fuel. A
  break-off is a march and is refused like one; a beaten unit's retreat walks regardless. A refit off the vehicles
  takes the tank with them.

The drain rates and the fills are authored in `scripts/economy.lua` §
`economy.military.carried_supplies`; the hunger step, the ammunition and fuel floor and the 180
days are the design's own numbers, not rates.

| Rate | Authored | Meaning |
|---|---|---|
| `food_per_day` | `33` | The ration, per-mille a day |
| `ammo_per_battle_day` | `50` | Spent per day fighting |
| `equipment_attrition_per_month` | `100` | **Equipment wears 10% a month** (Ben, 2026-11-18; doubled with all unit upkeep 2026-12-22), in peace as in war; a thirtieth a day |
| `equipment_per_battle_day` | `10` | Lost per day fighting |
| `fuel_per_day` | `2` | Burnt in camp |
| `fuel_per_march_day` | `20` | Burnt on a day with a march order in flight, on top |
| `fuel_per_battle_day` | `30` | Burnt on a day fighting, on top |
| `restock_permille` | `500` | The restock, per-mille of a stock's full daily rate |
| `food_fill_rations_per_head` | `0.00416666` | Rations one man's full food stock takes: a month's ration |
| `ammo_fill_ordnance_per_head` | `0.007` | Ordnance one man's full ammunition takes: twelve months of the old training fire |
| `fuel_fill_refined_fuel_per_head` | `0.2` | Refined fuel one man's full fuel stock takes: the energy axis's hire cost per man |

The stocks are what the round reads for supply. They are fed at the lower of the **Logistic Point
share** granted at the unit's tile and the share the shelf sold, while `supply_factor_permille` and
the one decay rule (§ Upkeep) move readiness and morale; neither scales hits directly.

### Recon (Ben, 2026-10-29)

**An attacker damages only what its recon has found (Ben, 2026-10-29).** Each unit carries a
**stealth** — how hard it is to find — and an attacking side carries **recon**. The
attacker's hits on a defending unit are scaled by `min(1, attacker recon / target stealth)`,
capped at 1: an attacker with half the recon its target's stealth asks for lands half its
hits. **The defender's hits are always full** — it is dug in on its own ground and the attacker is
the one exposed by moving. Recon is therefore one-sided: it is the attacker's problem, and the
defender's stealth is its answer.

**Recon builds very quickly in battle (Ben, 2026-10-29).** The attacker's recon is a stock that grows
every day of the fight by the **recon its units bring** — and grows fast, so a battle is seen within days of
opening, not weeks: recon decides how a battle *opens*, not how long it lasts. It stops growing once
it covers the target's stealth. **Every land class has a base recon above zero**, so
every attack's recon grows.

**What the attacker's recon grows by each day is the recon stat of:**

- **Its units in the battle.** Recon is a class × kit stat like soft attack (§ The kit):
  every class has a base, and light armour, drones and optics raise it.
- **Its units adjacent, at once.** Each of its own nation's units on a tile adjacent to the defended
  tile adds its recon stat, whether or not it joined the battle — counted the day it stands
  there, with nothing stored. **On the opening day the recon stock starts at that adjacent recon**, so an attacker whose line has been facing the enemy opens already seeing it — *"we
  should never see those battles where we are fighting with insufficient recon"*.
- **Air.** **Every one of its wings active over the province gives recon** (Ben, 2026-10-29: *"all
  air active in a region gives recon"*) — the recon class most, the others a base authored amount
  — and air superiority over the province adds recon in proportion to its share (§ Air).

**Only haste attacks blind.** A unit counts toward the opening recon only if it stood on its tile for
a **whole day** before the contact. A column that marches up and attacks on the day it arrives
brings none of its own recon to the opening, and fights partly blind for the few days its recon
takes to build.

**Stealth is a kit stat.** Each class has a base stealth, and kit raises it: **better
armour for infantry gives more stealth** (Ben's example). The designer shows recon and stealth beside the other stats
(`../ui/ledgers/military.md` § The designer).

### Land — the classes

**A unit is raised to a DESIGN (Ben, 2026-10-27).** A design is a land class with a choice of kit
in each of its slots: the class fixes the role, and the kit is what research has made available —
better weapons, munitions and armour. Slots swap: infantry fields rifles or anti-tank launchers;
artillery fields its guns and, alongside them, drones or anti-armour. **Kit is researched before it
can enter a design, and a unit is designed before it can be raised**, so a technology shows in the
next unit raised and, as kit arrives, in the units already in the field (§ Land — equipment, refit
and manpower). The kit is a good on the shelf. Designs are made on the Military ledger's **Design**
tab (`../ui/ledgers/military.md`).

**The kit (Ben, 2026-10-27; the item list is `../research/MILITARY_KIT.md` §§ 1–2).**

- **Each class has its own slots (Ben, 2026-10-28, overturning two slots a class).** *"Tanks might
  have armament / armour / tracks, while foot soldiers only have weapon / armour."* A slot is one
  changeable piece of equipment:

  | Class | Slots |
  |---|---|
  | Infantry | Weapon · Armour |
  | Motorised infantry | Weapon · Armour · Vehicle |
  | Mechanised infantry | Weapon · Armour · Vehicle |
  | Light armour | Armament · Armour · Wheels |
  | Medium armour | Armament · Armour · Tracks |
  | Artillery | Gun · Munitions · Tow |
  | Air defence | Launcher · Fire control · Vehicle |

  The swaps Ben named live in these slots: infantry's weapon is rifles or an anti-tank launcher;
  artillery's munitions are shells, anti-armour submunitions or loitering drones. A class's speed
  stays its class's (§ Marching) until kit changes it.
- **Each class starts on its base kit** — the 1960 standard — with nothing researched; each later
  item adds to the class's numbers.
- **Kit is researched in the age tree**, not on a ladder of its own: the military kit is nodes of
  the age's tree like any other technology (`../economy/RESEARCH.md` § What technology is for).
- **One live design per class (Ben, 2026-10-28).** Choosing an item per slot from what is
  researched and saving it makes it what Recruit raises for that class; named designs kept side by
  side are a later step. A nation's design is its own: the seat sets it (`set_unit_design`), and
  rival nations field base kit, since no AI grant lets a rival design.
- **The kit catalogue.** Every slot of every class lists its items: the **base item** first — the
  1960 standard, adding nothing beyond its class's equipment (§ What a force costs) — then **two to four later items**. A later
  item carries a **stat delta** (soft attack, hard attack, hardness, defence, breakthrough, recon, stealth), its
  **goods** and the **research node** that opens it. A design's stats are its class's plus its
  kit's deltas, before the roster row's quality scale; hardness stays inside 0..1000. The catalogue
  is validated where it is authored, so a slot without a base item, or an item that fits no slot,
  never reaches play. Its item names come from `../research/MILITARY_KIT.md` § 2.
- **The lock rule (Ben, 2026-10-28).** A slot offers only researched kit. Base kit is always open;
  a later item opens when the nation holds its research node. A class with nothing researched
  fields its base kit. The kit's nodes are the age tree's kit nodes, one per technology, opening
  its item in every class it fits (`../economy/tech/DIGITISATION_TREE.md` § Kit).
- **Kit is goods (Ben, 2026-10-27).** A hire buys the kit goods of its design's later items beside
  its row's gated goods, both checked before either is taken; a hire whose kit the shelves cannot
  supply is refused. An item names the kit goods by kind it takes (§ Land — equipment, refit and
  manpower): body armour and rifles small arms; every vehicle, hull and plate armoured vehicles;
  every gun, launcher and tow artillery pieces; every missile, guided shell and submunition guided
  weapons; every drone drones; every manned airframe airframes. A later item in its slot takes more
  of them, and the second
  generation and later add computers.
- **A unit records its design (Ben, 2026-10-28).** A hire is raised to its class's live design as
  it stood when the hire was paid, and the unit keeps that design: changing the live design leaves
  units in the field on their old kit until they **refit to it** (§ The muster interface, "Refit
  to a newer type"). The unit fights on the kit it recorded.
- **The campaign's unit types are the modern ones (Ben, 2026-12-19).** A type below the modern band
  belongs to the generated history (`../generation/MILITARY_HISTORY.md`): no campaign surface lists
  it, and no nation raises one or refits to one. This replaces starting those rows obsolete.
- **Obsolete unit types.** A nation marks a unit type obsolete, and Recruit hides it (a "show
  obsolete" switch brings it back); units already raised are untouched. Every type starts live. A
  rival nation's scorer never raises an obsolete row.

| Class | Hardness | Soft | Hard | Role |
|---|---|---|---|---|
| Infantry | none | medium | low, raised by anti-tank missiles | Holds ground; cheapest. |
| Motorised infantry | slight | medium | low | Infantry in trucks; trucks are its equipment, not a unit. |
| Mechanised infantry | high | medium | medium | Infantry in fighting vehicles. |
| Armour | very high | medium | high | One main battle tank line, by generation. |
| Light armour | medium | high | low | Fast reconnaissance. |
| Artillery | low, higher self-propelled | very high | low | Fights from the second line; the largest munitions draw. |
| Air defence | low | — | — | Shoots aircraft, drones and missiles over its province. |

**Small drones are equipment, not units.** An FPV drone stock raises a land unit's soft and hard
attack and draws a drone good, which is how they are used. It is a weapon-slot item of the classes
whose weapon slot has room for it (motorised and mechanised infantry).

### Land — equipment, refit and manpower

**Equipment is goods on the shelf**, bought as muster already buys (§ The muster interface).
**Goods by kind, not by generation (Ben, 2026-10-27):** small arms, armoured vehicles,
artillery pieces, guided weapons and drones, with the existing computers — and a sixth made kit
good, **airframes**, for every manned aircraft's hull (Ben, 2026-11-03); later kit needs more of
them and adds computers, so the economy feels each generation without a good for every rung.
Each is made in an Arms Works from the goods below it: small arms and artillery pieces from steel
and machinery, armoured vehicles from steel, machinery and alloys, guided weapons from computers
and ordnance, drones from computers and alloys, airframes from alloys, machinery and computers
(`../economy/RESOURCES.md` § The kit goods).
Ordnance stays every unit's per-tick draw. **Refit**: a wounded unit regains HP by drawing equipment off its SHQ's stockpile (Ben, 2026-12-18; `../economy/MARKETS.md` § The one held stock) and men from its nation's
recruit pool (§ Recruits). A unit whose kit cannot be bought, or whose pool is empty, stays
wounded; the economy is the war's ceiling.

- **Each man regained is one recruit and one man's equipment.** A man's equipment is his share
  of what his unit was raised with: the kit goods of the design the unit records, and its type's
  gated hire goods, over the men a hire raises. It is bought off the nation's shelves at the posted
  price, from its uncommitted treasury, as a hire buys. HP is men, so the men a unit regains equal
  the recruits its pool gives, and the goods drawn equal those men times the share.
- **The refill rides the monthly supply draw.** The recruits a unit plans to take, and their
  equipment's quantity, join its Logistic Point request at its paying road (§ Upkeep); it receives
  the whole recruits its granted share pays for, each with his equipment. Units are served in
  ascending id, so when a pool or a shelf runs short the order decides who stays wounded.

### Recruits (Ben, 2026-10-30)

**Soldiers are recruits, and bases make them.** A `military_base` makes **land recruits** and an
`airbase` makes **air recruits**, each at a fixed number per quarter authored in `scripts/economy.lua`
(`economy.military.recruits`). There is no other source: recruits replace the labour-pool draw and the
conscript or professional choice (BL-1424 (soldiers from labour) is superseded). The **Service** law
scales how fast every base makes land recruits (Ben, 2026-12-18; `../politics/NATIONS.md` § Laws,
stances and Mandate); it opens no second source.

- **Recruits come from the whole nation (Ben, 2026-12-20).** The recruits a nation's bases make are
  heads taken from every population centre on its own ground on its home body, each giving in
  proportion to its people. Where a base stands does not decide who serves, so no base empties the
  town beside it.
- **One pool per theatre per nation.** Every land recruit goes to the nation's one land pool and every
  air recruit to its one air pool, wherever the base stands.
- **The limit is a share of the people (Ben, 2026-12-20).** Each theatre may hold an authored share
  of the nation's total population (`economy.military.recruits`): **2%** for land, **0.1%** each for
  air and sea. The men serving and the recruits waiting count against it together, and the total
  counts them too, so drawing a man never moves it. At the limit the bases make none. More bases
  fill it faster and never raise it; only more people do. Air and sea keep their own share, so a
  large army leaves crews to be found.
- **The limit stops intake only.** A nation over it, as a small one opens on its fixed army, is never
  cut; it recruits again once losses or growth make room. Men lost are gone from the people, so a
  long war shrinks the nation that fights it and its limit with it.
- **The tick is a month.** Each month makes its share of a base's quarterly number, so three make it
  exactly.
- **A hire spends its men.** Raising a unit spends recruits equal to its men from the land pool; a
  wing spends its crew from the air pool. A hire the pool cannot fill is refused before money moves,
  in the shelf's words ("Needs 400 recruits; the pool holds 120").
- **Losses refill from the pool, paid in Logistic Points.** A unit below its full men draws recruits
  from its pool as it refits. Each recruit drawn pays his haul in Logistic Points, billed at the
  unit's paying road exactly as its supply is (§ Upkeep, "Supply is drawn where the unit stands");
  past the 6-tile reach no recruit reaches it. A refill is drawn in **whole recruits**: a unit
  granted part of its request receives the recruits that part pays for in full, each with his
  equipment, and no haul is paid for a fraction of one. A recruit is granted only when the purse
  covers his haul and his equipment together, so no haul is paid for a man whose kit cannot then be
  bought.
- **A refill shares its unit's one supply share (Ben, 2026-10-31).** The haul a refill costs joins
  the unit's supply bill, and the bill is paid as one: a unit short of credits is short of both, so
  refilling thins its supplies. There is no separate refill share.
- **Wings refill too (Ben, 2026-10-31).** A wing below full HP draws air recruits from its nation's
  air pool, paid in Logistic Points at its paying road (the nearest road within 6 tiles of its
  airbase's tile) as a land refill is, and none past the 6-tile reach. A class's crew is its full HP: each
  recruit restores one crew's share of it, a wing short of any HP asks at least one recruit, and the
  recruit that makes it whole tops it up exactly.
- **A dropped muster refunds its men (Ben, 2026-10-31).** A hire queued at a base that is lost,
  demolished or decommissioned before the unit stands returns its recruits to the land pool. The
  refund is not held to the pool's cap, so nothing is discarded; the credits paid are not returned.
- **Bases carry no upkeep.** A military base or airbase has no maintenance and no wage of its own;
  the cost of a force is its units' upkeep and the people it takes.
- **The opening still cuts bases (Ben, 2026-11-01).** A nation whose chest cannot run its opening
  state is sized down before the game starts (`../generation/NATION_GENERATION.md`, the opening
  sizing), and that sizing prices each base at the upkeep it carried before bases went free. So a
  poor nation opens with fewer bases, as it did; once play begins a base costs nothing to keep.
- **Ports make sea recruits (Ben, 2026-11-02).** A completed `port` makes **sea recruits** at a fixed
  number per quarter (`economy.military.recruits`), taken from the nation's towns as a base's are,
  into the nation's one **sea pool**, under the sea share of its people. Nothing spends
  the sea pool but a ship's hire (§ Sea).
- **Seen in the header (Ben, 2026-11-02).** The header's top right shows each theatre's pool - land,
  air and sea - as an icon, recruits held against the cap, and a bar of the pool's fill beneath
  (`../ui/HEADER.md`).

### Conscripts (Ben, 2026-12-29)

**A nation at war may call up conscripts: rifle units, weaker than regulars, from every province.**
Ben: *"every province should provide weaker units than riflemen scaled to their population sizes. I'm
thinking we should get 20-30 units from conscription."* It is a press, never automatic. The numbers
are `economy.military.recruits`. The *Conscription* law is a different thing: it speeds how bases make
recruits (§ Recruits).

- **How many.** One unit of 1000 men for each whole 1000 of an authored share of the people (3.5%),
  at most 30 standing. The people counted include the conscripts' own men, so a call-up never moves
  the figure.
- **From where.** Each province gives in proportion to the people of its towns, and never more than
  half of them. Its units stand at its largest town. A province with another nation's unit on that
  town gives none.
- **What it takes.** The men leave the towns directly, not the land pool, and count against no
  recruit limit. It costs no credits; the units then draw supply and upkeep as any rifle unit does.
- **What they come with.** A full load of food, ammunition and small arms off the capital's Strategic
  Headquarters. **No unit is called up without it (Ben, 2026-12-31):** a call-up raises as many whole
  units as the stock supplies, and none when it cannot supply one. It binds every nation.
- **How long it takes.** Thirty days (Ben, 2026-12-31). The men and the goods leave on the day of the
  press; the units stand together on the thirtieth. A peace before then, or the loss of the town,
  sends the men home and the goods back to the Strategic Headquarters. While another nation's unit
  stands on the town they wait. Units on their way count against the limit.
- **How they fight.** At 60% of a rifle unit's combat stats, and at a quarter readiness on the day they stand.
  Three technologies in the Force branch add 10 points each: *Reserve Training*, *Weekend Drill* and
  *Territorial Defence*. Each reaches the units already standing. There is no conscript unit type.
- **They neither refill nor refit.** The next call-up replaces units lost, up to the same limit.
- **The player sends them home (Ben, 2026-12-31).** Once its nation is at war with nobody, one press
  disbands every conscript unit ashore and its living men return to the towns. Until then they stand,
  drawing supply and upkeep, and an alert says so. One aboard ship must land first. A rival's go home
  by themselves on the first day it is at peace.
- **A player's Strategic Headquarters stocks for them ahead of the war** (`../economy/MARKETS.md` § The one
  held stock).
- **Rivals call them up too (Ben, 2026-12-29).** A rival at war whose force is worth no more than its
  enemies' together calls up as many as its Strategic Headquarters could feed on top of its army. One
  clearly ahead leaves its people at work. A rival lays in no stock ahead of a war, so it raises only
  what its Strategic Headquarters happens to hold goods for (`../ai/AI_OPPONENT.md` § 11).

### Land — on the canvas

A land unit is drawn as a **rectangle within its tile**, showing how many units stand there, their
HP and their readiness. One rectangle stands for each owner on the tile, marked with the owner's
colour; HP is men over establishment, readiness men-weighted. The bars are the player's own units', and a
rival's once every unit of it is **seen** - from a unit of the player's beside it, in a battle or by
recon (Ben, 2026-11-28); unseen, a rival's internals stay private (BL-068). The unit card carries HP,
readiness and morale - a rival's too once it is seen (Ben, 2026-11-27;
`../ui/ledgers/military.md` § The stat grid) - and
the land class the unit fights as (`../ui/ICONS.md` § Entity markers).

**A marching unit moves smoothly (Ben, 2026-11-05).** It is drawn travelling from tile centre to tile
centre, at the pace the march is actually banking, and its press follows what is drawn. This is
presentation: the march still resolves tile by tile.

**Its drawn point never jumps (Ben, 2026-11-09: "jitter ... when stacking / unstacking").** The
day's fraction a glide adds is read off the same day ticks the march banks on, never a separate
wall clock, so the counter does not step forward at a tick and back at the day's wrap. Where its
own side still stands on the tile it left, the counter opens ahead of that stack; the opening
eases in and out over a few frames as the stack behind appears or empties, rather than stepping.
A unit fast enough to cross several tiles in a day is drawn walking each of them, along its
path, at each hop's own price (Ben, 2026-11-10). On the day an order lands, the glide spreads the
day's whole walk over what is left of that day, so the counter sets out from where it stands
rather than opening partway along its hop. Any other correction (a re-routed order, a hop priced
anew) slides over a few frames. Convoy markers obey the same rule (`../ui/SELECTION.md` § The convoy element).

### Fortifications

A **bunker** is a building. Units on its tile gain defence, and the tile's defenders gain hardness
— concrete makes infantry hard to soft attack. Strikes and artillery degrade it; it repairs over
time.

- **What it gives.** A nation's units defending a tile that carries its own completed bunker fight
  from it: each unit's defence gains three tenths of itself, and three tenths of its soft share is
  made hard to **soft** attack: soft fire lands on `(1000 − hardness) × 0.7` of it, while hard fire
  still meets only the unit's own hardness, so hardness and cover together stay inside 0..1000.
  Concrete never lets a tank hit infantry harder than in the open, as plain hardness would
  (armour's hard attack exceeds its soft). Both scale with the bunker's **condition**, 0..1000,
  so a wrecked bunker gives nothing. Only the units **standing on** the bunker's tile fight from
  it; a defender that joins the battle from an adjacent tile fights in the open. It never helps
  an attacker, and a bunker on ground that changed hands helps nobody but the nation that owns it.
  A decommissioned bunker gives nothing and does not take the tile's one bunker slot.
- **How strong (Ben, 2026-11-03).** A bunker slows an attack; it does not stop one. A supplied
  attack at 2:1 takes a full bunker's tile slowly, later than it takes the same ground in the
  open, and artillery shortens the delay by wearing the concrete down.
- **What wears it.** Each fighting artillery unit of the attacker takes 12 per-mille of condition a
  day, by its carried attack; a strategic air mission targets a bunker as it targets a factory.
  A rival's air scorer never aims a mission at one (`../ai/AI_OPPONENT.md` § 11: the bunker grant
  admits no degrading of another nation's bunker), though a mission flown there for other reasons
  may hit it.
- **What mends it.** The one repair pass that mends a bombed building, drawing goods at its tile.
- **Where.** Any land tile of the builder's own ground the build door admits, one bunker to a tile.
  It produces nothing and staffs at zero.
- **Who builds.** The player through the build verb. A rival nation builds them one at a time on
  its own ground where its own units stand, facing a hostile neighbour (`../ai/AI_OPPONENT.md`
  § 11, "Rival nations build bunkers on their own ground"). Two kinds of tile qualify: a tile of
  its front toward a nation hostile to it, or hostile to it from the other side; and a **post on
  a hostile border** (Ben, 2026-11-03) — a tile in one of its provinces that touches such a
  front, so a garrison posted in a border province (§ Nation garrisons) is fortified where it
  stands, not only once it steps onto the border line itself. Among the tiles that qualify it
  takes the most of its own men covered per credit of build price.

### Fronts

**A front is one contiguous span of a nation's border with one neighbour (Ben, 2026-10-27).** A
nation's **border tiles** toward neighbour B are its own tiles with at least one hex side onto B's
ground. Those tiles, joined wherever two of them touch, fall into one or more **spans**; each span
is a front. **Every neighbour has fronts (Ben, 2026-10-27)** — at peace as at war; a front toward a
neighbour the nation is not hostile to can only **hold**. A border that runs unbroken is one front; a border that the sea or a third nation cuts
in two is two. Fronts are **derived** from the territory map (`world::tile_to_nation`) read through
the occupation layer (§ Occupation), and re-derived whenever either changes, so a front follows a
border as provinces change hands and as armies take ground.

**A front lives on the canvas**, not in a ledger (Ben, 2026-10-27): drawn as a line along the shared
border edges of its span, coloured by the stance toward its neighbour, with the number of units
assigned to it. **Clicking the line selects the front**, and the Selection band shows a **front
card** — its neighbour and span, its assigned units, and its order (hold or push), which is where
the order is set (Ben, 2026-10-27).

**Units are assigned from their selection (Ben, 2026-10-27).** The unit card, and the stack panel for
a stack, carries **Assign to front**: the fronts of the unit's own nation, each named by its
neighbour and its span. An assigned unit keeps its assignment until it is unassigned, assigned
elsewhere, or its front disappears.

**What a front does with its units.** Assigned units spread **evenly along the span** — each takes a
slot tile spaced along the span in walk order — march to their slots, fill a gap when a unit dies or
retreats, and return to the span after a retreat. A front has two orders: **hold** (the default),
and **push** — open only toward a neighbour the nation is hostile to — which marches the front's
units onto the neighbour's tiles across the span, attacking what stands there (§ Battles). A front
decides only who stands where and what it marches onto; every move is a legal `march_unit`. Moving the player's assigned units is a granted auto-action, and
**rival nations use fronts too** — assigning their own units and choosing hold or push by their
scorer (Ben, 2026-10-27; both grants are `../ai/AI_OPPONENT.md` § 11).

**How a front is named and walked.** A front is named by a **key**: a tile in its span, normally
its lowest tile id. Keys are unique within a nation. One tile can border two neighbours, so spans
claim keys smallest first; each takes its lowest tile that no earlier span took. A span whose every
tile is already taken is keyed by the lowest untaken tile of its neighbour's ground across it, so no
span is ever left without a name. A span runs
**end to end**: from the tile farthest from its lowest tile, along the shortest path to the tile
farthest from that end. A span that closes on itself, ringing an enclave, runs on round the other
side. Tiles off that line sit beside their nearest line tile. Every tie goes to the lower tile id.

**Artillery stands behind the line (Ben, 2026-11-11).** A front's artillery — a battery reaching 2 tiles or more — takes no line slot and is not pushed. The rest are the **line**, and the slots below are spaced among the line alone. The front's *m* batteries each take an anchor, the middle tile of stretch *j* of *m*. From its anchor a battery stands on the deepest tile of its own nation's ground, no more than its range less one step back, from which it still reaches some neighbour tile across the span. Depth is hex steps to the nearest span tile; ties go to the fewest steps from the anchor, then the lower tile id. A tile where a hostile stack stands is never chosen, so the march there is never an attack. When the line moves, the anchor moves with it, and so does the battery (§ Artillery fires shells).

**Slots.** A front with *n* units on its line cuts its span into *n* equal stretches. Unit *i*, in
ascending unit id, takes the middle tile of stretch *i*. A unit is on its slot once it stands on
the slot tile; a march ends on its tile (§ Marching). The front re-issues a march whenever a unit's
order points anywhere else. **A bridge is a road to an army (Ben, 2026-12-31):** a push takes an enemy's bridge and the ground at
its far end, a beaten unit falls back over one, and supply reaches across it. **A front fits land tiles only, bridges excepted (Ben, 2026-11-09).** Coast and lake
tiles never enter a land front's span, so a land unit is never given a water slot. To
move an assigned unit by hand, unassign it first. A unit in a battle or refitting is left alone. A dead unit frees its slot, and
the rest re-space on the next tick.

**The push target (Ben, 2026-10-27: "fronts and push use tiles too").** A push considers the
neighbour's land tiles with a hex side onto the span. Each pushing unit marches onto the one whose
standing stack is weakest — the summed `unit_strength` of the units on it, an empty tile weakest
of all — nearest its own slot, ties to the lower tile id. A tile the nation's own units already
stand on is taken, not a target. Marching onto a held tile is an attack (§ Battles). A unit that takes ground occupies it, the front moves, and the push continues from the new span (§ Occupation, Ben, 2026-11-05). A push is open only while the nation has declared hostility
toward the neighbour, which is the battle trigger's one-way test. If that hostility ends, the stored
push acts as hold until it returns.

**A push keeps its line (Ben, 2026-11-27).** A push consolidates its gains rather than running
ahead, so the front does not break into salients and pockets. Two rules narrow the targets above,
for every nation's fronts alike:
- **Each unit pushes in its own lane.** A unit considers only the tiles whose nearest line slot is
  its own; units sharing a slot share its lane. Every target is in some unit's lane, so the line
  as a whole still reaches the whole span. The weakest-first order then runs within the lane.
- **A push takes only supported ground.** A target must touch at least **2** tiles its nation
  already controls (owner or occupier), so a unit never steps onto a one-tile spearhead whose only
  way back is behind it. A unit that has got ahead holds until the line beside it catches up.
  A front with no supported target at all — a span of one tile, a sharp point — may push onto
  any, so the rule spaces an advance and never freezes a front.

The rival's reading of a push (the weakest target it prices) reads the same supported tiles.
**A rival pushes in waves (Ben, 2026-11-27):** since readiness recovers only out of a battle, it
starts a push with its line rested and holds once the line is worn, to refill before the next
(`../ai/AI_OPPONENT.md` § 11 holds the marks). The player's fronts push as ordered.

**A push stops where supply stops (Ben, 2026-11-19).** A push target must be ground the pushing
unit would be fed on: its nation's cover there at or past **break-even**, the share at which food
holds steady (§ Carried supplies). This is the cover the declaration's supplied-front test reads
(`../politics/RELATIONS.md` § Who declares). A target below it is skipped like a walled one. **The
decision is each unit's, never the front's (Ben, 2026-11-19):** a front is often fed in some places
and not others, so the push stays ordered and every unit with fed ground ahead marches on, while a
unit with none holds its slot until roads or Logistic Points reach further or the player moves it
by hand. A unit's own march order is not bound by the rule. It binds every nation's fronts alike.

**When the border moves.** Fronts re-derive from the territory map and the occupation layer. An assignment or order follows
its key. If the key no longer names a front, it moves to the front toward the **same neighbour**
whose span now holds the key tile. Failing that, it goes to the front toward that neighbour nearest
the key tile, in hex steps, ties to the lower key. If no front toward that neighbour remains, it is
dropped. When two fronts merge, the merged front keeps the first stored order.

**A rival's fronts.** A rival assigns its idle units: its own, unassigned, unordered, out of
battle and not refitting. The capital province's units stay home. Each goes to the front with the
fewest assigned units per span tile, taken in ascending id, among the fronts it can reach: one
whose nearest enterable span tile to the span's middle a march would accept. A unit that can reach
no front stays unassigned. A rival pushes where it is hostile to
the neighbour and its assigned strength exceeds 3:2 over the push target's defence. Otherwise it
holds. It never declares the hostility a push needs.

**A rival's conscripts go to the war (Ben, 2026-12-31).** While one can reach a front toward a nation its
own is at war with, it joins only such fronts, the fewest units per span tile first among them. That holds
for those raised in the capital province too. One posted to another front comes off it. The regular army
is posted as above.

**A rival weighs a march's supply (Ben, 2026-11-07; BL-1540, rival march supply; `../ai/AI_OPPONENT.md` § 11).**
A march's price is how fast the ground would kill the unit: the cover where it would stand, run through
§ Carried supplies to the day its last man goes, against the fastest that can happen. Cover at or past
break-even costs nothing, and every cover below it costs something. The pool is not read, and the route is
not read. Slots stay where they are; the rival chooses where to send units.

A front has a **reason** when it is at odds with the nation, hostile either way, unless the nation holds every
goal of its war with that neighbour and neither side occupies ground of the other on that body. A held prize
keeps its reason until peace: hunger on it is the prize's cost. A goal a third party holds, or that a merge
removed, is not taken. A front's price is what one more unit does to its whole slot set, counted in the
fewest-per-span-tile preference as that share of one more unit. A front with no reason refuses a unit on its own
slot or on the sum: its slot is priced, or it respaces the others onto priced ground. A unit on such a front whose
slot is priced comes off it, by the assign verb's unassign; with no slot, where it stands is priced instead. An idle
unit on priced ground that no front takes marches to its nation's nearest fed ground that a march accepts and no
other nation's stack stands on, the capital province last and with its own asks, since a unit arriving there is posted home; fall back is a
rule on the price, not a score. A unit that cannot stand fed, its own tile
priced and no such ground in reach, pays only what an order adds over where it stands.

A push is scored unit by unit, at the tile that unit would march onto: its strength x (worth - price). Ground
is worth half of the men who take it. A goal the neighbour still holds, under a stack or not, and the ground
within 8 steps of it, is worth all of them, so a cover-0 price scores nothing against it and the war marches, as far as
the push's own supply edge lets it (§ The push target). The
8 steps are straight hex distance, ignoring water and walls: a cheap radial read, not a route. The price takes no credit for where the unit stands if it can stand fed: a starving force is weighed as a
fed one is. A unit a push would leave on the neighbour's ground, with no war to take it, is priced where it stands,
for no ground. The front pushes when the sum is not negative and the 3:2 passes. The 3:2 reads each unit's
strength less what it will have lost by the time it fights: its stock, on the cover at the tile it would take (the price's own read, not the pool), over the
straight march's days, and the hungry step if the march brings it on. So a full stock attacking across a border loses no
man, but fights at the hungry step on ground that does not feed it. Liberating a nation's own occupied ground is weighed as plain ground.

### Defend province (Ben, 2026-11-05)

**A unit may be ordered to defend a province.** It is an ability beside a front assignment, for ground
a front does not cover: a landing from the sea, or a province a nation cannot supply a front from. A
defending unit reacts only inside its province. It marches to a hostile stack there and otherwise
returns to its post. It does not pursue out of the province.

**A defender steps last in the day's march, and aims where the enemy now stands.** Every defending
unit is visited after every other unit, in the march's own order within each group. Just before
the first of them steps, each re-aims at the nearest hostile stack in its province as the day's
steps have left them. So a defender closing on a pushing stack meets it: it never walks onto the
tile the stack has just left. A stack entering the province that day draws the defender the same
day. The rule is deterministic, ordered by unit id like the rest of the march.

**Units can start on it at the capital province.** This does not assign a front, so § Nation garrisons'
no-default-assignment rule stands. Every move is a legal `march_unit`, under the grant in
`../ai/AI_OPPONENT.md` § 11.

### Army groups (Ben, 2026-11-22)

**An army group is a named, lasting set of a nation's own land units, which may span tiles.** It is
the player's organisation of force, kept until the player changes it. It is not the counter's stack,
which is derived from a tile each frame (`../ui/SELECTION.md` § The unit group element), and not the
dragged group, which a drag gathers and any other selection retires.

- **A unit sits in one army group at most.** Joining a group moves it out of the one it was in.
- **A group is formed from a selection.** Any selection of two or more of the player's units (a
  stack or a dragged group) carries **Form group**. It puts every selected unit into a new group.
- **Merge** takes every unit of another of the player's groups into this one. The other group,
  left empty, is gone.
- **Split off** takes the units picked out on the group's card into a new group. Those left stay.
- **A group is named by its ordinal**: *1st Army*, *2nd Army*, and so on, the lowest number its
  nation does not already use. It is not renamed.
- **A group ends when its last unit does.** A unit that dies, disbands or is lost leaves its group.
  A group with no unit left is removed in the day's pass, and a pin of it drops off.
- **A group takes orders as one, by each of its units.** A right-click march, Assign to front and
  Defend province are sent once per unit, in ascending id, as the dragged group's are. A unit the
  verb refuses is reported and the rest still go. The group holds no order of its own.
- **One verb carries all of it**: `set_army_group` puts one unit into a group, into a new one, or
  out of any. Form, merge and split are that verb sent once per unit.

**Player-only.** The verb is the seat's alone. A rival grouping its units would be AI behaviour,
a new widening under `../ai/AI_OPPONENT.md` § 11, and no grant gives it. Rival units are never in
an army group.

### Air

An air wing is **based** at an airbase and **assigned** to provinces in range with a mission —
**air superiority**, **strategic bombing** of infrastructure and production, or **tactical
bombing** of land and sea units. It never stands on a tile. Air units carry HP, morale, an air
attack, and ground soft and hard attack; they carry **no hardness**, because every aircraft is
soft. Ground air defence engages every mission flown over its province.

**The airbase is its own building (Ben, 2026-10-28).** An airbase is built and placed on a nation's
own ground as a military base is, and is the one door a wing is hired at: a wing records its airbase
as a land unit records its `muster_base`, and the same orphan rule disbands a wing whose airbase is
torn down. A military base hosts no wings. A wing's monthly supply is drawn at its airbase's tile
(§ Upkeep — supply is drawn where the unit stands).

**Six classes (Ben, 2026-10-28).**

| Class | Missions | Character |
|---|---|---|
| **Fighter** | Air superiority | Air attack only. |
| **Strike / multirole** | Tactical bombing; superiority at a discount | Ground soft and hard attack, some air attack. |
| **Strategic bomber** | Strategic bombing | Long range, costly; dies to dense air defence. |
| **Attack helicopter** | Tactical bombing | Short range, cheap; strong hard attack. |
| **Strike drone** | Tactical bombing, recon | Cheap; no pilot, so no morale. |
| **Recon / AWACS** | Recon | No attack; raises its side's hits in the province and spots. |

Each class has an authored **range in tiles**, and its slots in the designer are **airframe,
armament and avionics** (Ben, 2026-10-28), on the same one-live-design rule as the land classes
(§ The kit). **Air kit is kit goods (Ben, 2026-11-03):** a manned airframe draws airframes, armament
draws guided weapons, a drone's airframe and its loitering munitions draw drones, and avionics draw
computers.

**Assignment is to provinces in range, straight line (Ben, 2026-10-28).** A wing is assigned a
mission and a set of provinces; a province is in range when the straight-line tile distance from
the airbase to the province's nearest tile is within the class's range. The player assigns by
**right-clicking a province with the wing selected** (`../ui/ledgers/military.md`). Missions are
flown **daily**, on the same day step as the march and battles.

**Air superiority** in a province is each side's share of the air attack flying superiority there.
It does three things to the side that lacks it: it **scales down that side's bombing missions** in
the province, it **slows that side's march** through the province, and it **reveals that side's
units** in the province to the side that holds it. Superiority is fought plane against plane, and
ground air defence still shoots every mission whatever the share. **Air also sees for the land
battle (Ben, 2026-10-29)**: every wing active over a province adds recon to its side's battles
there, and superiority adds recon in proportion to its share (§ Recon).

**Tactical bombing hits enemy units in the province, units in battle first (Ben, 2026-10-28).** A
tactical mission spends its hits on enemy units fighting a battle in the province first, and on any
other enemy unit there once none is in battle. Its hits use the land arithmetic (soft and hard
attack against the target's hardness), with no terrain divisor, since an aircraft attacks from
above. **Bombing a unit takes the land round's day scale (Ben, 2026-10-29):** the damage it lands is
scaled by the same per-day factor a battle's round is (§ Battles, "A battle is weeks long"), so air
stays one arm of a weeks-long fight rather than outpacing it.

**Strategic bombing damages a building, and damage slows its throughput (Ben, 2026-10-28).** Each
building carries a **condition**, full when built. A strategic mission lowers the condition of an
enemy building in the province, and a building's throughput scales with its condition — a factory
at half condition runs at half rate. Condition is **repaired** over time by drawing goods, as a unit
refits HP, so a bombed economy rebuilds at a cost and an unbuildable repair stays damaged.

### Sea

**Ships fight for what crosses the water, and for the right to cross it (Ben, 2026-11-05).** A ship is
raised at a port, sails to a mission zone, and works it. Three missions fight over convoys: **patrol**,
**escort** and **raid**. Two things project power onto a shore: the **blockade** and the **landing**. A
ship's attack reaches ships and convoys only; it does not bombard the shore, and a missile it fires is
§ Missiles'.

**Four classes (Ben, 2026-11-05).**

| Class | Missions | Character |
|---|---|---|
| **Submarine** | Raid | High stealth, so hard to engage. Hits convoys, transports and capital ships. Holds no water. |
| **Destroyer** | Patrol, escort, raid, blockade | High detection. The class that hits submarines. Cheap, thin hull. |
| **Capital ship** | Patrol, escort, raid, blockade | The heaviest attack and HP. Cannot hit a submarine, and sees poorly. Most of a fleet's sea control. |
| **Transport** | Carries land units (below) | No attack and no mission. It is the prize target. |

A sea unit carries HP, morale, **one attack** straight to HP, **detection**, **stealth** and a **target
mask** (which classes it can hit). There is no hardness and no terrain: water gives 0 defence.

**A port is the one door (Ben, 2026-11-02).** A ship is hired at a completed port on the nation's own
ground, for credits, its kit and sea recruits from the sea pool, and it records that port as its home.
The orphan rule is the wing's, by water: a ship whose home port is torn down takes up the nearest other
own port it can sail to, and disbands with none. A lake is not sea: no ship stands on or crosses one. Its monthly supply is drawn at its home port (§ Upkeep), and HP is refit there by drawing
goods, so a damaged ship goes home to mend. A dropped hire refunds its recruits as a land hire does.

**The kit is the designer's (Ben, 2026-11-05).** Upgrades are designs, not purchases per ship: one live
design per class (§ The kit), refitting at the home port as kit arrives. The slots are **hull, armament
and sensors**, and a transport has no armament. Hull sets HP, speed, stealth and a transport's capacity,
and draws ship hulls (`../economy/RESOURCES.md` § The kit goods). Armament sets attack and target mask,
and draws artillery pieces or guided weapons. Sensors set detection, and draw computers. Ship kit opens
in the **Naval** research branch (`../economy/tech/DIGITISATION_TREE.md` § Naval). Armament may widen a
class's mask, never so far that a capital ship can hit a submarine. Base kit draws nothing beyond the
class's hire goods. A ship keeps the kit it recorded until it **refits**: lying at its home port with no
mission, it buys each changed slot's goods and is out of action for its class's muster days. Its hull
share is kept, so a ship refitted while damaged is still damaged. In refit it is in dock: it neither
fights nor can be hit, still draws its monthly supply, and does not mend. It is a fielded ship, not a
hire: lose its port and it takes up another by the rule above, finishing the refit before it sails.

**A ship sails, then works a zone (Ben, 2026-11-05).** A ship stands on one water tile, on coast and
ocean alike, and moves tile by tile at its class's pace on the same day step as the march. It is drawn
and can be caught in transit, in whatever province it is crossing. The player assigns a mission and a set
of **sea provinces** (`../generation/PROVINCES.md` § Three domains) by **right-clicking a sea province
with the ship selected**. The ship sails there and works the zone with no further orders, and a recalled
ship sails home. A zone must lie within the class's range of an own port, measured over water, so a
far ocean is worked only from a port near it.

**The daily pass: detect, then hit.** Sea missions run **daily**, seeded from the world seed, the day and
the province, so they replay. A side's **detection** in a province is the sum of its ships there, raised
by a patrol, and by any recon wing flying over it (§ Air). It is compared with each hostile ship's
stealth, and **a ship is engaged only once detected**, which is a submarine's whole value. A detected
ship takes hits that day from each hostile ship whose mask allows it, scaled per day as a land round is.
There is no battle record, and no withdrawal is priced: a ship past its class's HP or morale floor breaks
off and sails home. A sunk ship is gone. Hostility gates all of it, as on land. Tactical bombing reaches a
detected ship in the province as it reaches a land unit (§ Air), and a ship cannot shoot back.

**A side's sightings (Ben, 2026-11-08).** What each nation found on the last sea day is kept as its
**sightings**: every hostile ship its side detected, or revealed by holding the water. They are a
fact of the world, saved and replayed, and rewritten each sea day. A sighting is what a nation may
know of another's ships; a ship it did not find, it does not know is there.

**Sea control is a share (Ben, 2026-11-05).** In a sea province it is each hostile side's share of the
surface attack on patrol, escort or blockade there, as air superiority is a share of air attack. An
uncontested side holds all of it. Submarines and transports count for nothing, so submarines deny water
without ever holding it. A side is one nation: allies do not pool. The side at or past the authored bar **holds** the province. Holding it reveals
hostile surface ships there, and it is what a blockade and a landing read.

**Patrol** raises its side's detection in the zone, engages whatever it finds, and counts for sea control.

**Escort covers the lanes through its zone (Ben, 2026-11-05).** An escort guards no named convoy, since
trades dispatch their own shipments. Every sea leg of its own nation's cargo crossing the zone is covered.
It counts for sea control, and engages a raider it has detected.

**Raid (Ben, 2026-11-05).** A raider acts on a convoy (`../economy/SUPPLY.md`) whose sea leg crosses its
zone and whose owner its nation has declared hostile; a friend is never raided
(`../economy/LOGISTICS.md` § 7). On each day of that crossing each raider takes the cargo at a seeded chance set
by its attack against the attack of the escorts in the province **that have detected it and whose mask
reaches its class**, and scaled by its share of its zone. An unescorted convoy is the easy kill, and a
submarine no escort has found is not slowed at all, so a capital escort never slows one.
**A submarine sinks what it takes. A surface raider takes a prize:** the cargo lands on the market at its
nearest own port in range and is sold there for its nation, and with no such port it is sunk. Either way
the goods were committed when the shipment left, so the owner has lost them, and either way it is announced
(`../economy/LOGISTICS.md` § 7). A raider the owner has not detected is named as **an unseen raider**, so
the loss has a stated cause without revealing a ship no one has seen.

**Blockade (Ben, 2026-11-05).** A destroyer or capital ship may blockade a port of a nation its nation has
declared hostile, on the sea province at the port's mouth. **While its side holds that province the port
loads and unloads no sea leg for anyone, and makes no trade points** (`../economy/TRADE.md`). The route
pricer reads the closed port as it reads a lost one, so trade reroutes or stops, and the cost lands on the
blockaded market's prices. A convoy already at sea finishes its leg, and a blockading ship may raid its
hostile cargo as a raider does. A cargo not yet at sea, bound through a closed port, waits at its loading
port. A closed port makes no Logistic Points either. Lose the province and the port reopens that day.

**A blockade moves prices both ways (Ben, 2026-11-10, NR-1156).** No extra price rule is laid on a closed
port; its bite is what the closure does to the trade through it. What the market **imports** through the
port stops landing, so a good it cannot replace climbs. What the market **re-ships** through the port is no
longer bought for the voyage out, so that buying leaves the market's demand faster than its landings leave
its supply, and the good gluts and falls. A blockaded entrepôt therefore reads both at once: dear on what it
lacks, cheap on what it can no longer send. One closed port among several mostly reroutes; the cost lands
hardest where a market has no other way in or out.

**Landings carry armies over the ocean (Ben, 2026-11-05).** Open ocean bars a land unit except aboard a
transport (§ Domains and traversal). A land unit standing on or beside an own open port
**embarks** on a transport lying at that port's mouth, up to the transport's capacity: two land units at
base, and more by its hull. Its order, front and post end at the gangway.
Aboard, it neither marches nor fights, it keeps the carried supplies it boarded with (§ Carried supplies),
it draws no goods and its wage is still paid, and **it goes down with a sunk transport**. A transport **lands** its units on a coast tile touching a
sea province, in its class's range of an own port, on own, friend's, hostile or no one's ground and never on a neutral's. On hostile ground the landing
needs its side to hold that province, so a fleet must win the water first: it may be ordered before then,
and the transport lies off the coast until the water is held. Landing takes authored days, which start
over whenever the water is lost. A coast held by a stack that is not hostile bars the landing until it moves.

**A landing met by a defender on the tile** opens the ordinary campaign battle, fought from **the surf**,
the water beside the coast. Its first days are at an authored penalty to the units still in the surf, on
what they deal and what they absorb, and it opens blind (§ Recon). A second transport's units join the same
fight. Winning brings the units ashore, unless a beaten defender with nowhere to go still stands there. A unit
in the surf takes no march along the shore and does not fall back along it: repulsed, it goes back
aboard, and once none of its units is left fighting the transport sails home. **Back aboard is its
break-off (Ben, 2026-11-27):** a march onto its own water, the tile its transport stands on, takes it
out of the fight at once, free, and the day's surf pass puts it back aboard with every man. Its side
gone, the battle concludes as on any break-off. It is lost if the transport is
sunk, or has broken off and left it there.

A unit that has sailed answers to no muster base it left behind. A transport with no own port left to call
home is disbanded by the orphan rule above, and everyone aboard and in the surf goes with it.

**Ashore the army lives on carried supplies** until its network reaches it, so it must
take a port or lose its strength, and overseas supply works through the port it takes (§ Domains and
traversal): a lane lands no points on a port of a nation hostile to the army's, so a hostile port that
still stands feeds no army camped beside it, and a port it occupies does (`../economy/LOGISTICS.md`
§ A unit draws off the road). A blockade reads a port's holder, its occupier where it has one, so the
occupier's fleet does not close it and its former owner's may.

**A major's opening fleet is fixed (Ben, 2026-11-07).** As its army is (§ Nation garrisons), every
major opens with the same fleet, authored with its kit (`../generation/CORPORATION_GENERATION.md`
§ A major's opening kit), and no history decides it. The fleet holds **all four classes in fixed
shares**: the Standard kit's is two destroyers, one capital ship, one submarine and one transport,
each raised on its class's base kit. The ships lie at the **capital port** first: the major's own
port with a sea mouth in the capital's province, or failing one, its sea-mouthed port nearest the
capital. Each port takes three opening ships before the rest spill to the next-nearest sea-mouthed
port; with too few ports the spill wraps round, so a major with one sea port berths the whole fleet
there. **The transport berths first (Ben, 2026-11-08)**, so it always lies at the capital port:
a spilled transport could lie at an island port no land unit can reach, where it could never be
boarded. A major with no sea-mouthed port opens with no ship. Every major's sea pool opens holding
**100 recruits**, ships or none. Minors open with no ship. The kit's port cap keeps a sea-mouthed
port where one stands, so a lake port never leaves a major without a berth
(`../generation/CORPORATION_GENERATION.md` § A major's opening kit).
**Rival nations sail fleets** under the grant in `../ai/AI_OPPONENT.md` § 11.

### Missiles

**A missile is a munition, not a unit**: a good fired by a launcher — a ship, an aircraft or a
silo building — at a province or a building, and consumed on use. **Missile defence**
is an interceptor stock at an air defence unit or building. It thins short-range attacks well and
long-range ones poorly, and an interceptor costs more than much of what it stops, so defence drains
the defender's economy.

**Tactical nuclear weapons may be used; strategic nuclear weapons may not.** A tactical
warhead is a munition with a severe Alarm cost (`../politics/RELATIONS.md` § 6). A strategic
arsenal is held, seen and deterring, and no verb fires it.

**The first cut (calibrated 2026-11-10, BL-1431 (missiles and satellites)).** The numbers
below are a first cut; the design around them is settled.

**Three kinds, assembled from kit goods into a magazine.** A missile is not a market good of
its own. A nation **stocks** missiles: it buys the kind's goods off its own shelves, at posted
prices, as a hire buys its kit (§ What a force costs), and the missiles join its **magazine**.
A magazine holds up to 64 of each kind. Firing takes missiles out of it. Strategic weapons
have no column in the magazine.

| Kind | Goods per missile | At base prices | Range | Interceptor stops | Lands on |
|---|---|---|---|---|---|
| Short range | 1 guided weapons, 1 ordnance | about 396 | 12 tiles | 700‰ | one unit: 60‰ of its men, 120‰ readiness; or a building: 150‰ condition |
| Long range | 3 guided weapons, 2 computers, 4 refined fuel | about 867 | 45 tiles | 250‰ | one unit: 80‰ of its men, 120‰ readiness; or a building: 300‰ condition |
| Tactical nuclear | 4 guided weapons, 6 computers, 6 machinery, 4 alloys | about 1,918 | 12 tiles | 500‰ | every hostile unit in the province: 600‰ of its men, all its readiness; every hostile building there: 700‰ condition |

A tactical warhead may be stocked only by a nation holding **Uranium Enrichment**
(`../economy/tech/DIGITISATION_TREE.md`). The other kinds need no research: the 1960
standard already fields them.

**Launchers, by class.** A launcher fires from where it stands, and only a raised one fires.
A ship cannot fire while mustering or sunk. A wing fires from its
airbase, and its class's range adds to the missile's, since it flies out before it releases.
**A missile silo is a building (Ben, 2026-11-11).** A nation builds a **silo** on its own ground; it is the long-range launcher. A silo fires long-range and tactical nuclear missiles from the nation's magazine, at **90 tiles** — twice a ship or bomber's long-range reach — and only while it stands undamaged past half condition. A silo is a building a strike may name, so a rival's silos are the first targets of a war.

| Launcher | Carries |
|---|---|
| Silo | Long range (90 tiles), tactical nuclear |
| Destroyer | Short range |
| Capital ship | Short range, long range |
| Submarine | Long range, tactical nuclear |
| Multirole wing | Short range |
| Bomber wing | Long range, tactical nuclear |

**Artillery fires shells, not missiles (Ben, 2026-11-11).** Artillery leaves the launcher table; its
reach becomes its own. Artillery has a **range** in tiles and strikes hostile units within it from
where it stands, without entering their province. Three kit items deepen it, each a node of the age
tree: **self-propelled guns** (the battery marches as fast as the force it supports), **counter-battery
radar** (it finds and answers hostile artillery in range first) and **precision shells** (more of
each strike lands). **The front keeps artillery at its range:** a front's automation places its
assigned artillery as far behind the line as its range allows while still reaching across it, and
moves it back when the line moves (§ Fronts).

**Artillery's first cut (calibrated 2026-11-12, BL-1643 (missile silos)).** The numbers are a first
cut; the design around them is settled. A battery reaches **2 tiles** on its base gun. The longer
guns add to it: the long barrel and the rocket launcher +1, guided rockets +2, and the radar-laid
howitzer +1. A battery's range never passes a raised unit's 4-tile sight, so none fires blind. Each live day, a battery that is
standing — on the ground, under no march order, not refitting and not in a battle — strikes one
hostile unit in range. It picks a unit in battle first, then the nearest, ties to the lower id; with
counter-battery radar it picks hostile artillery before either. Every battery aims, and sizes its
strike, on the day as it began; then every strike lands. So two batteries shelling each other trade
a full day's fire each, whichever was raised first. A strike is half a battle day's
fire from the battery (its soft or hard attack by the target's hardness, times its men, rounds and
readiness), of which **600‰ lands**, or **900‰** with precision shells. What lands takes men and
readiness as tactical bombing's does (§ Air), and its losses count as a battle's toward the war. A
self-propelled battery assigned to a front marches at the pace of the slowest other unit on it,
never slower than its own.

The three kit items are the age tree's: self-propelled guns are the **Tracked Chassis** and
**Armoured SP** chassis, precision shells are **guided shells**, and counter-battery radar is the
**radar-laid howitzer**, a gun of its own (`../economy/tech/DIGITISATION_TREE.md`).

**A strike names a province or a building in it.** Range is the straight-line tile distance
from the launcher to the province's nearest tile, or to the building's tile. A strike is legal
when four things hold:

- **Hostility.** The target belongs to a nation the firer has declared hostile. That is a
  building's owner; for a province, its holder, or the owner of a unit standing in it.
- **Range.** The target is within the launcher's reach.
- **Stock.** The magazine holds the salvo, up to eight missiles at once.
- **Sight.** The firer must see the province. It sees a province it holds or owns ground in.
  It sees one within 4 tiles of any of its raised units or ships. It sees one any of its flying
  wings is assigned to. It also sees one where its air revealed a hostile unit, or its ships
  sighted a ship.

A province strike lands on one hostile unit there, a unit in battle first, as tactical bombing
does (§ Air). It needs one to land on: a province with no hostile unit in it is refused,
however hostile its holder, and a warhead's needs a hostile unit or building there. A unit a
strike grinds to no men is disbanded as one a battle kills is. A building strike lands on the building's condition. Only buildings whose
condition matters may be named (§ Air, strategic bombing), and a damaged one repairs as a
bombed one does. A tactical warhead strikes the whole province whatever was named. A missile
strike is one blow, so it takes no day scale.

**Interception is arithmetic, not a draw.** An **interceptor** is a missile of its own,
2 guided weapons and 3 computers, about 606 at base prices. That is more than a short-range
missile, so a defence that stops a cheap strike pays more than the strike did. An interceptor
is stocked at an **air defence unit**, up to 24 to a unit; a unit that boards a ship, or is
disbanded, loses its stock. A strike draws on every air defence unit standing in the target
province whose nation is hostile to the firer, either way, in ascending unit id. A unit in the
surf off a landing draws none, as it launches none. Doctrine spends **two interceptors on
each incoming missile**. Each one lets through (1000 − its kind's stop) per-mille of the missile,
so two let through that figure squared over 1000. A missile no interceptor met lands whole.
The strike's damage scales with the missiles that land, counted in thousandths. Against eight
interceptors, four short-range missiles land about 0.36 of a missile between them, while four
long-range missiles land about 2.25.

**The tactical warhead's Alarm.** Firing a tactical warhead queues the `nuclear_used`
conduct, whether or not it is intercepted. Every other nation feels it toward the firer:
**+30 Alarm and −15 Trust a warhead**, and the struck nation counts it twice. A declaration
of war raises at most 27 Alarm in any one row (`war_declared` 3 × 4.5 for eight goals × 2 on a
border). So one warhead outweighs the worst declaration in every observer's row, and in the
sum. Men a strike kills also emit `force_used`, as a battle's losses do.

**Rivals strike under the grant** (`../ai/AI_OPPONENT.md` § 11, "Rival nations fire missiles").
A rival acts only while mobilised, and only through the verbs the player presses. In one
evaluation it may do three things:

- **Stock missiles.** It buys toward 4 short-range, 2 long-range and 1 tactical warhead, the
  last only with the node held.
- **Stock interceptors.** It buys toward 6 at one of its air defence units.
- **Fire once.** It fires at the best sighted target of a nation it has already declared
  hostile.

Each buy must cost no more than a quarter of its uncommitted treasury. A strike is scored as
its value less its cost. The value is 20 a man killed plus each building's build cost times
the condition it loses. The cost is the missiles' goods at posted prices times 1.25. For a
tactical warhead the cost also counts **100 a point of the Alarm** it would raise across every
observer. So a warhead is held unless the stack it would hit is very large.

### Space

Military in orbit begins as **observation satellites** and **missiles**: an observation satellite
lifts fog over the body it orbits (`../economy/SPACE_ASSETS.md` § Satellites). Space units, fleets,
battles in space, blockade and bombardment are `SPACE_FLEETS.md`'s.

**A war spans every body (Ben, 2026-11-10).** A war is fought wherever its parties hold anything:
every body where one side holds ground and the other can reach it is a **front**, and every node
where their fleets meet is a battle (`SPACE_FLEETS.md`). Nothing confines a war to the body it was
declared on. The fronts on other bodies are reached through the pinned-items panel's front pins
(`../ui/LAYOUT.md` § Pinned items — right column, middle).

**On the ground, every body is fought as the home world is (Ben, 2026-11-10; BL-1602, war spans
bodies).** A nation's ground on another body is its off-world base and what it claims
(`../politics/NATIONS.md` § Off-world bases). Nothing in the land war is special there:

- **Fronts** derive on every body from the same territory map and occupation layer (§ Fronts). Two
  nations with neighbouring ground on one moon have a front toward each other there, and a front on
  one body is never joined to a front on another.
- **A land unit fights on the body it stands on.** It never marches between bodies; reaching
  another body is the space layer's job (`SPACE_FLEETS.md`). So a unit is assigned only to a front
  on its own body: an assignment to a front on another body is refused. A unit reaches a moon by
  being raised there, at a military base on the nation's ground on that body (§ The muster
  interface), or by the space layer.
- **A garrison on a base** is any of the nation's units standing on its ground there. It holds,
  defends its province (§ Defend province) and is drawn into battle as at home.
- **Battles, occupation and the holder** follow § Battles and § Occupation unchanged: a march onto a
  held tile is an attack, a won tile is occupied at war, and the province holder moves when the
  beaten side has no unit left in the province.
- **War goals and peace** take any land province of the other side, on any body. When an attacked
  stack stands off the defender's ground, the goal falls back to the defender's capital **on that
  body** — its base there — and to its capital only where it has none. A ceded capital moves to the
  nation's remaining ground **on the same body** while any land province remains there; only then
  does it leave the body.

Rivals' scorers are unchanged by this: they assign units only to fronts a march would accept, which
already confines each unit to its own body.

*Owners: BL-1421 (soft hard resolver), BL-1422 (land classes and kit), BL-1423 (refit and
retreat), BL-1424 (soldiers from labour), BL-1425 (unit counter render), BL-1426 (bunkers),
BL-1427 (fronts), BL-1449 (air combat core), BL-1430 (sea theatre), BL-1527 (ship kit), BL-1529 (patrol escort
raid), BL-1530 (sea control and blockade), BL-1531 (troop landings), BL-1431 (missiles and
satellites).*

---

## Terrain defence and attrition

`src/world/terrain_combat.{hpp,cpp}` (BL-233, terrain combat modifiers). Three pure functions of a
tile's character on the split axes — **substrate**, **cover × density**, and **landform**. No
stored field, no component change, nothing on the serialisation seam.

They exist because a single `is_barrier` bool conflates defensible ground, attritional ground and
open water. A mountain and a barren plain would score identically while a forest scored nothing.
The two functions are those first two things; water is the third, and it is a mode rather than a
number (below).

**Cover is graded by density** (Ben, 2026-08-21): an authored cover value is the value at full
canopy, scaled by `0.55 + 0.45 × cover_fraction(density)` and rounded, so a thin wood is worth
less than a closed one and a cover barely there barely counts.

**`terrain_defence(sub, cov, density, lf)` — how well ground holds, 0..1000.** The sum of three
terms, clamped. Landform dominates — the shape of the ground is what a defender uses; cover is
next; substrate is small, and that is the honest reading.

| Landform | Defence | | Cover (at full density) | Defence | | Substrate | Defence |
|---|---|---|---|---|---|---|---|
| mountain | 1000 | | marsh | 294 | | volcanic | 150 |
| rift | 700 | | urban | 220 | | rocky / icy | 100 |
| canyon | 650 | | forest | 219 | | barren / sedimentary / regolith / metallic | 0 |
| highland | 400 | | scrub | 73 | | ocean / coast / lake | 0 |
| crater | 300 | | dunes | 60 | | | |
| valley | 150 | | snow | 40 | | | |
| plains | 0 | | ash | 20 | | | |
| | | | grass / salt / none | 0 | | | |

Marsh is the cover standout, on the reasoning that a bog has stopped more armies than most
mountains — impassable to weight without being high at all. Urban ground is fought for street by
street. A crater's rim helps; its basin does not.

**`terrain_attrition(sub, cov, density, lf)` — what crossing costs an army in supply, 0..1000**,
independently of any defender. The substrate is what the ground *denies* — forage, water,
shelter; the cover is what it *gives back*, subtracted as relief; landform adds the climb.

| Substrate | Cost | | Cover relief (at full density) | Relief | | Landform | Adds |
|---|---|---|---|---|---|---|---|
| regolith | 900 | | grass | 614 | | mountain | 200 |
| icy | 850 | | urban | 400 | | rift | 120 |
| barren / metallic | 800 | | forest | 384 | | canyon | 100 |
| volcanic | 700 | | marsh | 294 | | crater | 80 |
| sedimentary | 600 | | scrub | 147 | | highland | 60 |
| rocky | 400 | | none | 0 | | valley / plains | 0 |
| ocean / coast / lake | 0 | | salt | −40 | | | |
| | | | dunes / ash | −60 | | | |
| | | | snow | −80 | | | |

Bare sedimentary ground reads harsh on purpose: soil with nothing growing on it is a dust bowl, not
a meadow — the meadow is the grass, and grass reliefs hardest because open grazing country is the
best marching ground there is. Woodland, for all its fuel and shelter, is slower. A **negative**
relief is a cover that costs: snow, dunes, ash and salt make the ground beneath them worse.

The split is what lets a forested rocky upland read as easier than a bare one — a forested rocky
mountain defends like woodland on rock (100 + 219·d + 1000) and forages like woodland on rock
(400 − 384·d + 200), where a single composition slot had to pick one.

**Water returns 0 from all three**, for every water kind (`is_water(sub)`: ocean, coast, lake).
Water is a movement *mode*, not a magnitude, so the caller must branch on it rather than read a
value — the same way logistics branches land/sea.

**`terrain_resistance(sub, cov, density, lf)`** combines them 60/40 toward defence. A defensible
frontier shapes a border more strongly than a merely expensive one — a frontier sits on a ridge,
not a moor — but attrition alone must still be able to stop an army crossing an ice cap nobody is
defending. **Neither resolver reads it**; its consumers are `src/world/history_ladder.cpp` (pricing
conquest at generation time) and `tools/verify/world_audit.cpp`.

### Terrain and the classes (Ben, 2026-10-29)

**Ground treats the classes differently: tanks cannot cross mountains without a road, and fight
worse in them.** On top of the shared terrain table above, which every unit reads alike, each land
class carries a **per-terrain row** with up to five effects (the fifth, stealth, is below the table):

- **Move** — a multiplier on the march days (§ Marching), on top of the tile's traversal cost.
- **Blocked unless roaded** — the class cannot enter the tile without a road on it. A block refuses
  *entry*, never exit: a unit already standing on such a tile may leave it.
- **Fight** — a scale on the unit's soft attack, hard attack, defence and breakthrough when the
  battle's ground (the defended tile, § Battles) is that terrain. It applies to each unit by its own
  class, on both sides. **A road on the defended tile halves the fight debuff.**
- **Wear** — the unit's carried equipment (§ Carried supplies) drains faster each day it stands
  there: ×1.5 wherever the table says "wear".

Desert is the **dunes** cover; mountain, canyon and rift are landforms; marsh, forest, urban and
snow are covers.

| Class | Mountain | Canyon / rift | Marsh | Desert (dunes) | Forest | Urban | Snow |
|---|---|---|---|---|---|---|---|
| Infantry | — | — | — | — | stealth ×1.5 | stealth ×1.5 | — |
| Motorised infantry | dismounts | dismounts | blocked unless roaded | move ×1.25 | move ×1.25 | — | move ×1.25 |
| Mechanised infantry | dismounts | dismounts | blocked unless roaded | — | move ×1.25 | fight −15% | — |
| Light armour | blocked unless roaded; fight −40% | blocked unless roaded | blocked unless roaded | move ×1.25; wear | fight −25% | fight −30% | move ×1.5 |
| Medium armour | blocked unless roaded; fight −50% | blocked unless roaded; fight −40% | blocked unless roaded; fight −50% | blocked unless roaded; fight −30% | move ×1.5; fight −30% | fight −40% | move ×1.25 |
| Artillery | blocked unless roaded | blocked unless roaded | blocked unless roaded | move ×1.25 | move ×1.5 | fight −20% | move ×1.5 |
| Air defence | blocked unless roaded | blocked unless roaded | blocked unless roaded | wear | — | — | move ×1.25 |

- **Infantry carriers dismount (Ben, 2026-10-29).** Motorised and mechanised infantry are never
  blocked by high ground: on mountain, canyon or rift they leave their vehicles and march at foot
  infantry's pace.
- **Tanks are blocked in desert too (Ben, 2026-10-29).** Medium armour needs a road to enter dunes,
  and fights there at −30%.
- **The worst row only (Ben, 2026-10-29).** A tile that matches two rows — a forested mountain —
  applies, per effect, the worst of them for the unit: blocked if either blocks, the larger move
  multiplier, the deeper fight debuff, the faster wear. They never multiply.
- **Terrain moves stealth both ways (Ben, 2026-10-29).** Concealing cover hides infantry (×1.5 in
  forest and urban, above), and **open ground exposes everyone**: on plains or highland with no
  concealing cover (none, grass, salt, snow or dunes) every unit's stealth is ×0.75 (§ Recon).

The rows are authored data beside the march days (`economy.military`), keyed by class and terrain,
and checked by the loader as the march days are. **A block is a per-class wall in the path**: a
march or a front's order routes around it, an order with no legal route is refused with the reason
(`rejected_terrain`), and a retreat never steps onto a tile its class cannot enter. On a front
(§ Fronts) a slot the class cannot enter gives way to the nearest span tile it can, ties to the
lower index; a unit with no such slot holds where it stands. A push skips a target the class
cannot enter or reach for the next in the push's order. "A road on it"
is any road edge on the tile. **The march's own days steer its route (Ben, 2026-11-10)**: the
path is solved, around the walls and the other nations' stacks, over the hop a march pays - the
network's terrain-and-road price times the class's move row on the tile entered and the air
superiority slow - so a unit is never sent the long way down a road through ground its class
crosses slowly. **A march steps across all six sides of its hex (Ben, 2026-11-10)**, so a unit
heading on a diagonal goes straight rather than zigzagging over the network's four. A road still
helps only on the sides it can lie on. A convoy's route stays the network's own. A pre-modern row, which declares
no land class, reads none of these rows.

---

## The unit model

A unit is a **group token**, not a stat block. `unit_component` in `src/world/components.hpp`
carries six fields:

| Field | Type | Notes |
|---|---|---|
| `position` | `entity_id` | **The tile the unit occupies.** Tile-canonical — see below. |
| `owner` | `entity_id` | The nation that controls it (Ben, 2026-10-23: every unit is a nation's). |
| `count` | `int` | Number of men in the group. |
| `type` | `uint16_t` | Opaque index into the roster table. |
| `order` | `movement_order` | `{dest, path, next_index, progress}`; `dest == null_entity` means halted/unordered. See § Marching. |
| `supply_factor_permille` | `int32_t` | How well supplied, 1000 = full. Moved only by the upkeep pass's one decay rule. |
| `muster_base` | `entity_id` | The `military_base` this unit was raised at, or `null_entity`. The **orphan key** — see § Upkeep. |

**A unit also carries HP, readiness and morale (Ben, 2026-10-26)** — three stored per-unit
quantities, defined in § The campaign force model. They are the fight's state; what follows is
the one derived figure the condition subjects and cards read.

**A land unit is sized by its class (Ben, 2026-11-25).** A rifle unit is 1000 men in ten sub-units
of 100; a tank unit is 50 tanks in five of 10 — *"50 tanks with 10 tanks per subunit makes more
sense than 1000 tanks"*. A unit's `count` is its **elements**: men for the foot classes, and
vehicles, guns or launchers for the others. Its **establishment** is the class's, and a hire raises
it full:

| Class | Element | Establishment | Sub-units | Recruits per element |
|---|---|---|---|---|
| Infantry | men | 1000 | 10 × 100 | 1 |
| Motorised infantry | men | 1000 | 10 × 100 | 1 |
| Mechanised infantry | men | 1000 | 10 × 100 | 1 |
| Light armour | vehicles | 50 | 5 × 10 | 3 |
| Armour | tanks | 50 | 5 × 10 | 4 |
| Artillery | guns | 24 | 4 × 6 | 8 |
| Air defence | launchers | 12 | 4 × 3 | 6 |

The foot classes count men, because their trucks and fighting vehicles are equipment, not
elements (§ Land — the classes). A vehicle's recruits are its crew. A row that declares no class
(every pre-modern row) takes its derived class's line. The table is design data, beside the class
stats in `land_combat_stats.hpp`.

**Only the people grow.** A unit's credit price, its upkeep, its rations, ordnance, fuel and kit,
and the Logistic Points its supply and refill draw are what they were for a 50-man unit. Every rate
authored *per head* is read against a unit's **reference men**: its elements × 50 over its
*class's* establishment, so a full unit of any class counts 50, and a garrison posted at its own
size (20 to 200 reference men) counts that size in its class's elements. The people move in full:

- A hire spends its establishment × its recruits per element: 1000 recruits for a rifle unit, 200
  for a tank unit.
- A military base makes 1000 land recruits a quarter, taken from the nation's towns
  (§ Recruits) — one rifle unit's men, as it made one unit's men before.
- A refill draws an element's recruits for each element lost. Its Logistic Point price is read
  against reference men, so refilling a whole unit costs what it did.

**The fight does not move.** Every number the round reads per man reads per reference man: hits,
absorb, the readiness cost and the visible weight. Deaths are read in reference men and land as
elements: a tank unit losing five reference men loses five tanks, and a rifle unit losing five
loses a hundred men. So two full units fight exactly as two 50-man units did, whatever their
classes. **The same holds for damage from outside the round** — an air strike, a missile, a
bombardment — whose men lost are reference men, converted to the target's elements. Air wings and
ships keep their own crews; this rule is land's.

**A unit from before the class sizes counts reference men.** A unit a save made before the class
sizes (and a hand-built test unit) is not counted in its class's elements: its count *is* its
reference men, so an old save's rifle unit reads 50 men and fights, costs and refills exactly as it
did. Every unit raised, posted or opened now is counted in its class's elements. The recruit pools
are not scaled.

**Sub-units are the battle's grain (Ben, 2026-11-25).** Each sub-unit carries its own readiness and
elements (§ Battles, "Sub-units"), and they are the battle viewer's picture
(`../ui/SELECTION.md` § The battle viewer). Out of battle, a unit's readiness is its sub-units'
element-weighted mean, and every surface that reads unit readiness reads that mean.

**There is no stored strength.** Strength is derived — `unit_strength(w, u)` in
`src/world/unit_roster.hpp` returns `count × roster_type_quality × carried stocks` at ×100 fixed
point — the carried stocks as the land round reads them (`carried_attack_permille`, § Carried
supplies); the supply factor only refills them — so at quality 1.0 and full stocks
`strength == count * 100` exactly. It returns an
**integer** on purpose, so a sum over the unordered `w.units` stays order-independent. Quality is
derived from the row's `power_mod` rather than authored as a second number, so there is one
per-type figure and it cannot drift from the one combat reads: Levy Spear (power_mod 0) is 1000,
Rifle Regiment (380) is 1380.

**Position is tile-canonical** (BL-157, military datamodel stub; Ben, 2026-08-07), over body or
region. A unit is *on* a tile; the province that tile belongs to is who it is in a fight with
(§ Battles) — the two grains answer different questions.

Units live in `world::units`, an `unordered_map<entity_id, unit_component>`. Every consumer that
aggregates over it does so order-independently (integer sums, owner filters, or an explicit sort
by entity id), which is what keeps the container's iteration order off the determinism seam.

**Four writers exist**, and no other code creates a unit:

- `src/world/hard_coded_world.cpp` — the Kepler player stub, count `hire_batch_manpower`, type 0. No `muster_base`
  (that world has none), so it is deliberately never orphaned.
- `src/world/corporation_generation.cpp` — `seed_starting_military`: a starting unit beside a
  starting base (BL-331, starting military presence; BL-476, rivals start armed), count `hire_batch_manpower`, the
  modern infantry row (§ The roster), recorded with that base as its `muster_base`. Its subject was every non-background
  corporation, placed by the HQ; the corporations and the HQ are retired (Ben, 2026-10-23), so the
  unit is a nation's, on its own ground. **Every nation opens with a military base at its capital
  (Ben, 2026-10-27)** — § Nation garrisons — and the opening unit musters there: its base is the
  capital base, never a second one. Which nations also open with the unit is the opening-force
  rule: every rival major does, the seat does not.
- `src/world/corp_command.cpp` — the `hire_unit` verb, count `hire_batch_manpower` (1000). Records
  the tile's qualifying base, lowest entity id first.
- `src/world/nation_generation.cpp` — a nation's garrisons, owner set to the nation entity. A
  garrison is posted, not raised: the **capital** garrison records its capital's military base as
  its `muster_base`, and a border garrison records none. See § Nation garrisons, below.

**The bridge from a unit to the campaign resolver** is the `land_combatant` `run_battles` builds
from each participating unit: its men, readiness, morale and supply, and `unit_land_stats` — its
row's land class, scaled by the row's quality (`src/world/unit_roster.hpp`). `unit_to_stack_entry`
is the Era −1 resolver's adapter, and `roster_stack` — composition from *region manpower* — is
Era −1's too.

**What reads a unit.** Two condition subjects — `military_units` (summed counts) and
`military_strength` (summed derived strengths, an integer sum) — in `src/world/condition_set.cpp`,
available to laws, techs and quests. The Selection element's unit card (Strength / Roster pages)
and the hover summary in `src/ui/entity_summary.cpp`, both printing the derived strength with its
`count × quality × supply` derivation. A rival nation's force sizing, counting its own units' running cost. The battle pass, the march pass, the upkeep pass and the budget's `upkeep` term. The
blackboard export, for a nation's own units.

**The unit on the canvas.** A unit has its own marker and command surface — BL-471 (unit marker
and command surface) owns both. A unit is also reached by clicking its tile: the Planetary canvas
cycles unit → building → tile on repeat clicks of the same tile.

---

## Domains and traversal (Ben, 2026-09-06)

**A unit type declares which domains it can cross.** That one variable replaces the flat rule that
units are land-bound, and it is what makes water a place rather than a wall.

| Domain | Land classes | Coastal/naval classes |
|---|---|---|
| `land` | Yes | No |
| `coastal_water` | **No, bridges excepted** (Ben, 2026-11-09, below); crossed only aboard a transport (§ Sea) | Yes |
| `open_ocean` | **Only aboard a transport** (§ Sea) | Yes |

**A land unit marches on land (Ben, 2026-11-09).** It stays off every coast and lake tile, its own
included, and a roaded water tile counts as land because a bridge is a road. A right-click on water
never orders a march, so the verb and the press now agree. The Era −1 sim keeps its own crossing
rule, in [`../generation/MILITARY_HISTORY.md`](../generation/MILITARY_HISTORY.md).

**Campaign-era naval is § The campaign force model's Sea (Ben, 2026-10-26)**, which overturns
the 2026-09-06 reading that the campaign raises no fleet. The Era −1 sim's naval rows stay
[`../generation/MILITARY_HISTORY.md`](../generation/MILITARY_HISTORY.md) § Naval's. The domain
table above still says which classes may be where.

**Overseas supply WORKS.** Historically nations supplied
overseas expeditions perfectly well; that is most of what a navy is for. An army goes hungry only
where its network cannot reach it (§ Carried supplies), never because the sea is in the way. The Era −1 sim applies a
shore-adjacency forage **simplification** because it needs overseas reach to cost *something* and
cannot afford a logistics model — it is a stand-in, labelled as one in its own document, and it
does not describe the campaign.

**Water gives 0 defence, and that part is general.** There is nothing to stand behind at sea. It
is the *forage* half of the same table that is an ancient-sim question, which is why the rule
lives in that sim's caller and `terrain_combat`'s table is left alone — **both resolvers read that
table**, so a rule true of only one of them can never be expressed in it.

**A coastal province holds a port, and nothing else (Ben, 2026-09-06).** Buildings refuse water
outright today; the exception is the port and it is the only one. The reasoning is the same one
that makes coastal water ownable at all — a shore you hold is a place you can build a thing that
faces the sea, and a port is precisely that thing. Every other building type wants ground, workers
and a deposit, and none of the three is on the water.

**What that does NOT open.** A port on water is still gated by the ordinary placement seam
(`placement_rules::can_place`) and still needs its tile owned; it is not a way to claim water by
building on it, because ownership is derived from the shore and never from an installation
(`docs/generation/PROVINCES.md` § Who owns water). Whether a water port differs from a land port
in what it *does* is `docs/economy/LOGISTICS.md`'s question, not this document's.


## The muster interface

**The nation musters (Ben, 2026-10-10; `../CONCEPT.md` § Development through ages).** The player is a
major nation, and a nation **raises its own units and buys their equipment off the market's shelf**
— through its SHQ: a hire draws its kit off the stockpile at the capital, which bought
it off the shelf (Ben, 2026-12-18; `../economy/MARKETS.md` § The one held stock) —
made by its own works or another nation's (Ben, 2026-10-23). So the hirer at a base is the nation. The
nation buys the equipment **as a real buyer on the order book** (Ben, 2026-10-10, NR-1028), so a nation's war
demand moves the prices of the goods it arms with (`../politics/NATIONS.md` § 2. Conservation).

**The nation builds its own base (Ben, 2026-10-23).** A nation builds every building on its own
ground, paid from its treasury, and the military base is one of them; the 2026-10-11 commission to a
corporation retired with the corporations. It then hires through its **muster** verb at a base it
owns.

`building_type::military_base = 6` is the single economy → military interface. It is where units
come from, and the only place they come from.

**The building.** A tile-occupying installation on any non-ocean land tile, with no deposit
requirement. It produces nothing and staffs at zero, like the port and the truck depot.

It obeys the ordinary reach rule at the world level and earns **no anchor exemption** — see
§ One reach field. Its glyph is the filled shield in `icons::building`; `scripts/economy.lua`
prices it at build cost 300, 35 steel, 4 ticks, maintenance 15.

**A military base accumulates nothing.** It gates hiring and it occupies a tile; it does not
produce a currency. The economy → military interface is the base tile plus the reach field, and
the recurring cost of force is credits and ordnance (§ Upkeep). A military-capacity scalar, if
one is ever wanted, is a fresh field with its behaviour filed in the same change.

**No technology closes it.** The military base is open to every nation from the start — NR-1022
(old gates open, Ben, 2026-10-10). A building type no node unlocks is open to every nation
(`src/world/nation_tech.hpp` § `structure_unlocked`).

**Hire happens at the base** (BL-325 S2). `corp_verb::hire_unit` takes `{tile, unit_type}` and
checks, in order:

1. `unit_type` indexes the roster table, else `rejected_invalid`.
2. That row is available to this nation under the **live** gate — re-checked at apply time, so a caller's cached list is refused. Else `rejected_invalid`.
3. `tile` names a real tile, else `rejected_invalid`.
4. **That tile carries the acting nation's own `military_base`, completed (`ticks_remaining <= 0`) and not decommissioned.** A base still building does not qualify. Else `rejected_placement`.
5. The nation can pay **both** legs, else `rejected_funds`.

The two payment legs. A **credit cost** of
`hire_base_cost + hire_cost_per_power × row.power_mod` (economy.lua § military: 240 + 2.8 × power,
**three times what it was by Ben, 2026-12-22**, units of all three theatres alike, after a doubling on
2026-11-19, because a large army was too quick to raise; so Levy Spear costs 240, Rifle Regiment 1304 and Rifle Infantry 1472; a ship's or aircraft's own `hire_cost` moved with it). Plus a **flat resource draw** of 5.0 per *gated*
axis, **bought** off the shelves of the markets the nation's buildings sit in, lowest market id first, at each
shelf's posted price — a hire buys its kit like any buyer (`../economy/MARKETS.md` § The shelf
economy).

`port_q` is exempt from the resource leg — it is a building check, so there is nothing to debit.
The other three axes draw from the same preference order the gate reads, so a hire never spends a
resource the gate did not already confirm access to.

The credit base is a **floor**: row 0's gate is all-zero, so the resource leg alone would test and
spend nothing, and the cheapest rows would be free and unbounded for any seam caller. Both legs are
checked before either is debited, so a refusal leaves the nation wholly uncharged.

**Raising takes time (Ben, 2026-10-27).** An accepted hire enters a **muster queue** at its base, as
a building enters construction, and becomes a unit when its muster completes; the Military
ledger's **Recruit** tab (rail slot 7, `../ui/ledgers/military.md`) shows the queue and is the
door to every hire. A muster takes **90 days** for infantry, motorised infantry and light armour,
**135** for artillery and air defence, and **180** for mechanised infantry and armour (`muster_days_for`). A *muster time* bonus (*Proven
Readiness*) shortens every muster and refit its holder orders, of land units, wings and ships alike, and none already
under way (`nation_muster_days`). **A muster progresses daily (Ben,
2026-11-19):** each day of the walk takes one day off it, so a unit appears on the day its muster
ends, not at the next month's close. A hire still mustering counts against a
rival nation's force sizing (§ What a force costs). An order whose base is demolished or decommissioned is
dropped with no unit, as a unit whose base is torn down is disbanded. On completion: a new unit entity at the muster tile with
`count = hire_batch_manpower`, returned through `apply_corp_command`'s out-param. The verb records the base it was raised at as the unit's
`muster_base`; where the tile carries more than one qualifying base, the **lowest entity id**
wins, so the choice is deterministic.

The player's press then selects the new unit; the rival scorer's path additionally reports an
`agency_event::kind::hired` for the decision feed and session history. The hire price is shown on
the press (BL-405, hire price on screen).

**Rival nations hire through the same verb** (the BL-324 widening of the AI-agency exception,
carried to the nation unchanged, Ben 2026-10-23; `../ai/AI_OPPONENT.md` § 11). The build scorer
(`src/world/corp_ai.cpp`) scores hiring alongside build, demolish, survey and road. Every nation
opens with a completed base at its capital (Ben, 2026-10-27; § Nation garrisons); a nation that has
lost it has no muster tile and must build one first on its own ground, priced by the ordinary
build-candidate machinery. How many units it hires is § Force sizing's. Availability is decided by the stock on the shelves of
the markets the nation's buildings sit in alone; the credit cost is subject to the solvency gate like every other spend
(Ben, 2026-08-13, NR-218).

**Refit to a newer type (Ben, 2026-10-27).** A unit can be re-equipped to a newer model of its
own land class, which is how a nation upgrades the force it already has. The target is a roster
row of the same class (`land_class_for`), newer — a later band, or the same band with a higher
`power_mod` — and one the nation can field now; an obsolete row is allowed, listed after the live
ones. The unit must be the nation's own, out of battle, not already refitting, and standing on its
own nation's ground. It pays at once: the hire price difference, floored at zero, plus the target's
gated goods off the shelf as a hire buys them. It takes the target's muster days, counted daily as a muster's are.
Until then the unit keeps its old type, fights as it and is drawn into battles as it, but does not
march: re-equipping is done in place, so a standing march order is cleared. On completion it takes
the new type and keeps its men, establishment, readiness and morale. The press is on the unit card
(`refit_unit`).

**A newer design is a newer model (Ben, 2026-10-28).** A unit whose recorded design differs from
its class's live design may refit to its **own row**: a design refit, under the same conditions,
which pays no credits and no row goods. Every refit, to a newer row or the same one, brings the
unit to the live design as it stood when the refit was ordered, and buys the kit goods of each slot
whose item changes; a slot going back to its base kit buys nothing. Those goods are bought at their
price, so a design refit that costs no credits is still refused when the goods' price does not fit
the uncommitted treasury - the credits and every good are proven together, as a hire's are. It takes the row's muster days,
and the unit fights on its old kit until it completes. Rival nations do not refit; no AI grant covers it. This is distinct from the
**Refit** of § Land — equipment, refit and manpower, which refills a wounded unit's HP.

### The roster

`src/world/unit_roster.{hpp,cpp}` (BL-274, era-keyed unit rosters). An authored **table**, not a
tree: availability is derived from ground and era band, with no research, no player choice and no
unlock events.

**Twenty-six** rows across five cumulative bands — `classical` 7, `medieval` 4, `gunpowder` 4,
`industrial` 4, and the campaign-only `modern` 7. Bands are cumulative because nothing un-invents a
spear: an industrial polity still fields levies where its ground cannot pay for better.

Each row carries `{name, band, cls, gate, power_mod, weight, domains, land}`. The `roster_gate` is
four thresholds on 0..1000 endowment axes: `ore_q`, `farm_q`, `port_q`, `energy_q`. Rows are only
ever **appended**: `unit_component::type` is a saved index into the table.

**The modern band is the campaign's, and the Era −1 sim never reaches it (BL-1422, land classes and
kit).** It holds one row per land class (§ Land — the classes), and each declares its class in
`land`; every earlier row leaves `land` unset and `land_class_for` derives its class from `cls` and
band. The sim reaches the roster only through `roster_band_for_capacity`, which tops out at
`industrial`, and the region-gated `available_rows`; no ladder capacity maps to `modern`. The sim's
per-band counters stay sized by the four ladder bands (`roster_band_count`).

| Row | Land class | Gate (ore / energy) | `power_mod` |
|---|---|---|---|
| Rifle Infantry | Infantry | — / — | 440 |
| Motor Rifles | Motorised infantry | 300 / 500 | 450 |
| Mechanised Infantry | Mechanised infantry | 600 / 600 | 470 |
| Medium Armour | Armour | 800 / 700 | 500 |
| Light Armour | Light armour | 500 / 600 | 460 |
| Field Gun Battery | Artillery | 700 / 400 | 480 |
| Air Defence Battery | Air defence | 600 / 400 | 470 |

The **class carries the role and `power_mod` the generation**. A modern row sits one step above the
industrial rows (380–420), and the spread is kept narrow so the class, not the modifier, decides the
fight: `unit_land_stats` scales the class stats by 1000 + `power_mod`. Ore gates steel-heavy kit and
energy gates fuelled vehicles; infantry is ungated, the floor a modern state can always raise. Each
modern row also names the nearest Era −1 `cls` for what still keys on it — the stack adapter. A
march does **not** key on it: speed keys on the land class (§ Marching), and only a pre-modern row,
which declares no land class, marches by its `cls`.

**Seeded forces open on modern infantry.** A nation's garrisons and its opening unit take
`campaign_opening_unit_row()`, the modern row of land class infantry, looked up by class and band
rather than by index.

Two of those axes are **named substitutions** — the convention is to name the stand-in, never fake
the input. `farm_q` proxies for pasture, because horses have no signal of their own. `energy_q`
proxies for saltpetre, then genuinely for fuel from the industrial band.

**The roster lives apart from `combat.{hpp,cpp}`**, deliberately. `combat.hpp` states in its own
words that it scores whatever stack it is handed and knows no roster; so the roster lives
separately and *resolves into* combat's types.

**Two gate paths, one table.** `available_rows(const region&, band)` is the Era −1 path, gated on
authored region endowment. `available_rows(const world&, actor, band)` is the campaign path, gated
on the stock standing on the shelves of the markets the nation's buildings sit in — the `stockpile`
subject's reading. **The gate reads the nation's SHQ stockpile (Ben, 2026-12-18;
`../economy/MARKETS.md` § The one held stock)**, its one held goods, not the shelves.

The campaign gate is **binary by design** — each axis is 1000 or 0, the table's own max threshold.
"You may field rifles because you can buy steel" is a yes/no supply-chain question here, not a
graduated dial; quantity-scaled readiness is a follow-on.

| Axis | Campaign source |
|---|---|
| `ore_q` | Holds any steel, iron ore or iron-nickel ore |
| `farm_q` | Holds any food rations or agricultural produce |
| `port_q` | Owns a `port` building anywhere |
| `energy_q` | Holds any refined fuel, at its SHQ. Coal and crude oil never raise a vehicle unit (Ben, 2026-12-28). Every nation's default stock keeps enough for two, since an army with no vehicles draws none |

**`campaign_roster_band_for(era_band)` derives the band from the campaign's own era.** It is
fixed at no single value, and it is **not** derived from a military-capacity score — that is the
Era −1 settlement model — but from `recipe_registry::era()`, the same coarse ancient/industrial
split every other era gate reads. Every nation opens on the industrial band (`../economy/ERAS.md`
§ Where the ladder starts; Ben, 2026-10-10), so the campaign roster opens at its highest band,
`modern`. An ancient campaign opens at `classical`. Because bands are cumulative, every earlier row
the nation's ground supports is exposed either way.

`roster_stack(manpower, region, band, readiness)` composes an army stack from region manpower.
Later bands crowd out earlier ones — a row's weight decays ×0.35 per band it sits below the
polity's own, so a rifle-era army is not half levy spears. Readiness folds into each entry's
`type_power_mod` as `(readiness − 1000) / 10`, which is the same channel cohesion and defensive
works use.

---

## Marching

A unit is not pinned to its muster tile. Three `corp_verb` rows extend the **same** command
seam every other action goes through — there is no parallel `unit_command` type (BL-470 ruling 2;
BL-314's unit verb family resolves to this seam, extended):

- **`march_unit {subject: unit, tile: dest}`.** Sets/replaces the unit's `movement_order`. **Every march
  goes to a tile and ends on it (Ben, 2026-10-27: "all marches go to a tile")** — the province grain
  a march once had is retired. Rejects
  `rejected_not_owner` (not the caller's unit), `rejected_invalid` (unknown unit/tile, ocean dest,
  dest off the unit's own body, or unreachable), `rejected_state` (dest already `== position`, the
  unit is refitting, or the march is no break-off — a unit in a battle marches only out of it,
  § Battles, "Breaking off": an attacker anywhere but onto the defended tile, a defender only by a
  path whose first step is onto ground its nation controls, and no unit back onto a battle's tile
  it left). A command that names a province and no tile names no
  destination and is refused.
- **`halt_unit {subject: unit}`.** Clears the order. `rejected_state` on a unit with none.
- **`disband_unit {subject: unit}`.** Erases the unit outright. No refund — manpower walks away;
  a confirm step, if any, lives in the UI (BL-471), never in the seam.

Merge/split and garrison/scout are formation verbs, owned by BL-472 (formations).

**One nation per tile, always (Ben, 2026-10-27).** Units of one nation stack freely; units of two
nations never share a tile, whatever their stance. A march path is solved around tiles another
nation's units stand on, save its own destination. A step onto a tile that another nation's units
hold is never taken as a move:

- **Toward a nation the marcher is hostile to, it is an attack (Ben, 2026-10-27: "attacks should take
  place when an attacking unit attempts to move into a defending unit's current tile").** The march
  stops on the tile it stands on and a battle opens on the defender's tile (§ Battles). This holds
  wherever the path meets that unit — "stops and attacks it" — not only at the march's end. The
  march's order is spent only by the battle it opens: if no battle opens with the unit — the stack
  walked off the same day, or the unit was drawn into another battle first — it keeps its order
  and carries on. A spent unit (readiness 0) starts no fight, so a march that would be an attack by
  one is refused when it is given.
- **An attack never sets out (Ben, 2026-11-25).** Contact is read against the march's **next hop**,
  every day, not when the bank fills. On the first day the next hop's tile holds a hostile stack,
  the battle opens. The marcher banks nothing toward that hop and stays on its own tile's centre for
  the whole fight. That is true whether the stack was there when the order was given or stepped in
  mid-hop; progress already banked toward the hop is dropped, since the unit has walked nowhere. A
  fight is drawn between the two tiles, never inside the attacker's walk, and the edge they share
  carries the battle's press (`../ui/SELECTION.md` § The battle viewer). If the attacker holds the
  field, its advance onto the defended tile is an ordinary hop (§ Battles, "The field").
- **Toward any other nation, the step is blocked.** The march re-paths around the tile; if no path
  remains, the order clears.

**A march goes round another nation's land (Ben, 2026-12-22: "they should path around borders").** A
land unit's route is solved around every tile held by a nation its own is neither hostile to nor
friends with; an occupied tile is its occupier's. Two holders are open all the same: the nation
whose ground the unit stands on, so it can leave, and the nation whose ground it was ordered onto. So
a unit assigned to a front goes round a third nation, never through it. Where no way round exists the
march is refused, `rejected_border`: a unit bound for a front stands where it is and asks again each
day, and a hand order says another nation's land is in the way. Ships are not bound by it.

A unit in a battle does not march on an order it held: that order waits until the fight releases
it. A new march out of the fight is a break-off (§ Battles, "Breaking off"). A muster
that finishes while another nation's units stand on its base's tile waits for the tile to clear, and
a retreat never steps onto a tile another nation holds, and only onto ground its nation controls
(§ Battles).

A right-click on a tile with a unit selected is a march to that tile; on another nation's stack it is
an attack, and on a nation the player is not hostile to it first offers to declare hostility
(`../ui/SELECTION.md`). A unit assigned to a front that is given a hand march — by right-click or
by the unit card's March — is unassigned once the march is accepted, and obeys. A declare-and-attack
in which no unit's march would be accepted declares nothing.

A world saved before this rule may hold two nations on one tile. On load each such tile is resolved:
the nation of the lowest-id unit standing there keeps it, every other nation's units step off by the
retreat rule (one crossable land tile no other nation holds, preferring their own nation's ground),
and a unit with nowhere to step is disbanded.

**Movement is a path march, not a hop.** `march_unit` computes the path ONCE, via
`intra_body_path` (`src/world/logistics.hpp`) — the same terrain-weighted A* the convoy system and
`body_reach_field` use — and stores it on `unit_component::order`. No per-tick Dijkstra:
`run_unit_march` (`src/world/economy_system.cpp`) only re-paths when a step is found blocked. Terrain
never changes post-generation, so the guard is defensive, and the determinism harness exercises it
directly.

**Units march by the day, at their class's speed (Ben, 2026-10-28).** A march no longer waits on the
monthly economy tick: it advances every day. Each land class takes an authored number of **days
to cross one plains tile** — foot infantry 3, motorised infantry 1, mechanised infantry 1, light
armour 1, medium armour 1.5, towed artillery 2, air defence 1.5 — so trucks and tracks are what make
a force fast. Terrain multiplies the days by the tile's traversal cost
(`logistics::tile_traversal_cost`, plains 1.0, mountain 2.0) and a road divides them, as it does
for every other traveller. Partial progress banks in `order.progress` from day to day. The speed
is the **class's**; a design's transport kit does not change it until kit exists (BL-1436, kit in
the age tree). A sea unit moves on coast and ocean tiles under § The campaign force model's Sea,
not on this land table. A composite unit (BL-472, formations) moves at its **slowest** component's
speed.

**Movement takes no Logistic Points (Ben, 2026-10-28).** A march is paid in days, never in points, so
an order given mid-month moves at once. What a unit costs the network is its **supply**: once a
month it draws Logistic Points from where it stands — at its own tile on the network, or at the
closest road within 8 tiles of it (§ Upkeep — supply is drawn where the unit stands).

**Out of contact, readiness and morale recover daily (Ben, 2026-10-28)**, on the same day step as the
march and the battle, and **a unit a battle kills is removed that same day** — it does not stand on
its tile, blocking a step, until the month ends.

The days are authored data: `economy.military.march_days_per_tile`, keyed by land class, and
`economy.military.march_days_per_tile_by_cls` for a **pre-modern row**, which declares no land
class and marches by its `cls` — infantry 3, cavalry 1.5, ranged 3, siege 3 (foot pace for a siege
train); naval has no entry, so a naval row cannot march on this table. A campaign ship sails on its
class's own pace (§ Sea). The loader rejects any entry
that is not a positive, finite number, and any key that names no class. A day's movement is
1 / the class's days, banked in `order.progress` in units of traversal cost — the unit the field
always had, so a saved part-tile reads as the same part-tile — and the unit steps whenever the bank
covers the next hop's price (`edge_traversal_cost`). A road divides by the road ladder's own
discount, `road_traversal_multiplier` (track ×0.67, road ×0.50, highway ×0.40): foot infantry takes
1.5 days a tile on a road, 6 on a mountain, 3 on a mountain road. Measured in
`move_by_days_harness` D1–D3.

**Traversal cost over water is uniform.** `logistics::tile_traversal_cost` prices land by
landform, and water has no landform to price — so a sea leg costs the same per tile wherever it
runs, and distance alone sets its length. The thing that varies over water is *legality*, not
cost (§ Domains and traversal), which is the cheaper model to reason about and the one that
cannot be tuned into meaninglessness.

**Visit order — NR-344, "war flips the queue".** At peace, convoys claim the network first:
`advance_convoys` runs in the sim loop *before* `run_economy_step` is called (`main.cpp`/`app.cpp`),
a stated rule rather than an accident of phase order. A nation party to **any** declared hostility,
either direction (`is_hostile` checked both ways against `corp_hostile_pairs` — being attacked
mobilises too), has its own units visited **first** within `run_unit_march`, evaluated once per
tick from the stance table. The contention this decides is over the Logistic Points pool
(BL-464, Logistic Points — [`LOGISTICS.md`](../economy/LOGISTICS.md)); absent a shared pool, the
order is written down and changes nothing observable.

**The blackboard export shows a nation its own force.** `export_corp_blackboard`
(`src/world/corp_ai.cpp`) emits `unit_tile`, `unit_type`, `unit_count`, `unit_strength` and
`unit_order_state`/`unit_order_dest` facts for the nation's OWN units — no BL-068 visibility
question, exactly like cash and buildings. Rival units carry no unit-subject facts in the
export. The rival scorer can legally issue `march_unit`; scoring march *quality* is BL-450's
(rivals score stance) conflict-AI arc.

---

## Battles

`src/world/battle_system.{hpp,cpp}` (BL-467, battle state in world) is both halves of making
force meet stance: it discovers that a fight should happen, and it owns the fight between ticks.
Both run **every day**, in the daily military pass (`run_military_day`, economy_system.hpp): the
fronts issue their orders, then `run_battles` steps every live battle a day's rounds, then
`run_unit_march` walks the day's marches and opens the battles their contacts make. A unit in contact
fights today before it can march out. The pass runs from the app's day loop between economy ticks,
and every driver that steps whole months walks the same days in the economy step's own catch-up
(` 1 `, one cursor with construction's days). After the battles the same pass runs
the one orphan cleanup (`disband_orphaned_units`), so a unit a battle reduced to zero is removed that
day, and after the march it runs out-of-contact recovery. What stays in the monthly step is
economic: musters, refits, each unit's supply request on the Logistic Point resolve (§ Upkeep), and
`run_unit_upkeep`, which runs the same orphan cleanup for a base torn down that month. There is
deliberately no second disband mechanism.

**Three rulings** (Ben, 2026-08-19):

1. **Footprint is the defended tile (Ben, 2026-10-27, overturning the 2026-08-19 province
   envelope).** A battle is fought over one tile: the tile the defender stands on, which the
   attacker tried to step onto. The province envelope let a line of units along a province boundary
   make attack impossible; contact is now a move, not co-presence. The attacking stack fights from
   the tile it stands on, the defending stack on its own, and **adjacent stacks join (Ben,
   2026-10-27)**: each side's own nation's units on tiles adjacent to the defended tile, out of
   every other battle, are drawn in on their side; an ally's stack beside the tile does not join. The
   defending stack on the tile defends whatever else it is fighting. Units never abstract into a pool — they keep their tiles.
2. **Terrain is one tuple for the whole battle**, exactly as the resolver takes it. Per-unit
   terrain was offered and declined. The ground is the **defended tile** — `battle_ground`,
   exposed as a named function so it can be asserted.
3. **Pacing is by the day (Ben, 2026-10-28).** Battles step every day, and contact is checked every
   day — the day a march meets a hostile stack is the day the battle opens. The round's damage is
   calibrated to that day grain.

**The trigger.** A battle opens when a unit whose nation holds a **directed** hostility toward
another tries to march onto a tile that nation's units stand on (§ Marching). Directed suffices —
the declarer attacks, the target is drawn in regardless of what it thinks. Standing next to an enemy
starts nothing; the trigger is a move, not proximity, and a defender never opens a battle by
sitting still. Friendship
permits what BL-549 (friendship permits two things) names; it gates nothing here. A
retired second trigger, which opened over an active mercenary contract rather than a declared
hostility, is § Nation
garrisons, below.

**Identity is (tile, attacker, defender)**, the tile being the defended one. A nation pair fights at
most one battle per tile at a time; two attacks onto one tile in one tick open it once, in the
direction whose attacker sorts lower — a property of the ids, not of who moved first. A third
nation attacking the same tile opens its **own** battle rather than joining. The participating unit
ids are stored ascending per side.

**Units join and leave one at a time (Ben, 2026-11-27, overturning "membership is snapshotted at
open").** A battle is not a fixed pair of stacks; each unit is in it or out of it on its own:

- **An attacker joins by attacking.** A unit of the attacking nation whose march next steps onto the
  defended tile, out of every other battle and with readiness left, joins the attack that day (a
  stack that joined beside the tile on the opening day joins the attacking stack the same way)
  instead of opening a second battle. It joins the attacking stack, so it advances with it if the
  field is won. Its march stops on its own tile, as any attack's does (§ Marching).
- **A defender joins by arriving.** Every unit of the defending nation standing on the defended
  tile with readiness left is in the defence, so one that steps onto it joins the defence that day.
  A spent unit there with nowhere to retreat fights on to the last (§ Retreat). Its own nation's
  tile is never a foreign one, so the march takes it there as any march.
- **Only units ordered into the fight join.** An idle unit beside the tile joins only on the day
  the battle opens (the adjacent stacks of ruling 1); after that, standing next to a battle joins
  nothing.
- **A unit leaves alone.** A unit whose line is empty retreats on its own (§ Retreat, below) while
  the rest of its side fights on. A side breaks only when none of its units has a sub-unit in the line.

**A unit can be in several battles at once (Ben, 2026-11-27: "important for larger fronts").** A
unit already fighting that is then attacked does not leave its first battle: a new battle opens over
the tile it stands on, and it defends there too, as every unit on a defended tile does. Its
sub-units are one record, held on the unit, so the readiness and men it loses in one battle are gone
in the other, the same day. It fires in each battle it is in. It retreats from all of them at once
when its line empties (§ Retreat). An attacking unit opens or joins only one attack at a time; only
being attacked adds a battle.

**Flanking (Ben, 2026-11-27).** Each attacking unit fights across one **edge** of the defended tile:
the side its own tile shares with it. **While the attack holds two or more edges, the defender is
flanked**, and every point of readiness the attacker's fire spends on it costs **30% more**
(`flank_readiness_permille`, 1300). The bonus is on readiness only, never on deaths. It does not
stack: three edges flank as two do. It is read each day from where the attacking units in the fight
stand, so it holds exactly as long as a unit stays on a second edge, and it ends the day that unit
leaves.

**Who can fight.** A battle opens only where the attacker has a unit with readiness left and an
attack to make; the defender need only have men standing — spent defenders are caught and overrun.
Supply, morale and quality reach the round per unit (§ The campaign force model), so an unsupplied
unit is weaker with no second mechanism. The round reads no doctrine and no season.

**What makes it deterministic.** The containers a battle is discovered from are unordered, so every
stage recovers order explicitly: candidates are sorted by (tile, attacker, defender) before any
battle opens; `world::battles` is kept in that order (`battle_order_less`); unit ids are ascending;
the terrain pick is an argmax broken by tile id; and no stage consumes a draw outside
`step_campaign_battle`, whose only draws are each shot's target (§ Sub-units). `state_hash` folds the battle list.

**Per-unit hits.** The round's damage lands sub-unit by sub-unit (§ Sub-units, below), in integer
arithmetic throughout. The pass copies each unit's elements and readiness back from its sub-units,
so **conservation is exact**: men removed equal the losses the pass reports. Losses land per round batch, so a battle weakens units while it runs, which is what makes
a mid-fight break-off a real decision.

### Sub-units (Ben, 2026-11-25)

**A sub-unit is the grain of fire (Ben, 2026-11-27).** A side's absorb, the ground, the
entrenchment term and the day's landed damage are computed per side exactly as above, from the
side's raw hits. Those raw hits are the sum of what its **sub-units in the line** fire, and the
day's landed damage is shared back out to them by what each fired:

- **The line.** A unit's sub-units (its class's count, § The unit model) stand in index order. Every sub-unit with readiness above
  zero is *in the line*; the lowest-index one in the line is its **front**.
- **Each sub-unit in the line fires once a round.** Its hits are its own elements' share of its
  unit's, scaled by the unit's morale, supply and ground as a unit's are. A **fallen-back sub-unit
  fires nothing.** So a side's fire falls as its line thins, and a losing side loses faster.
- **Each shot carries its share of the side's day.** The side's landed damage is scaled by the
  visible share of the enemy (§ Recon) and split into readiness and deaths as before, and each shot
  carries the share of both that matches what it fired. The shares sum exactly to the side's day.
- **Each shot picks one enemy sub-unit in the line, by a draw.** The pool is every sub-unit in the
  line on the whole enemy side, in ascending unit id and then index order. Each is drawn in
  proportion to the reference men in it that the enemy sees — its elements, times what each element
  counts, times its unit's visible share — so a full sub-unit is hit more often than a depleted one,
  a class's sub-units soak fire by the men they hold rather than by their count, a unit half seen is
  hit half as often and one unseen is never hit. A fallen-back sub-unit is never a target. The shot
  spends that sub-unit's readiness, then kills its elements.
- **A shot retargets.** If the shot empties its target's readiness and has damage left, the rest
  redraws among the sub-units still in the line, and again, until it is spent or the line is empty.
  Deaths land on the sub-unit the readiness damage last reached; what that sub-unit cannot hold
  redraws the same way. Once the line is empty, the deaths still to land fall on the sub-units left
  standing, by the same draw: the day a side breaks costs it the men the day dealt.
- **A sub-unit at zero readiness falls back.** It leaves the line, but stays with its unit on its
  tile, in the battle. It is not fired at and does not fire. **A sub-unit with no elements left is
  destroyed.**
- **Readiness is priced per reference man as it is now** (`readiness_cost`), so emptying one
  sub-unit costs its share of what emptying the unit costs. What does not make a whole point of
  readiness or a whole man carries in its unit to the next day.
- **A unit is spent when its line is empty.** It retreats on its own, or makes a last stand where it
  has nowhere to go (§ Retreat, below). A side whose units' lines are all empty is broken that day. **The overrun** is the one case a fallen-back
  sub-unit is hit: a battle opened on a defender with no line at all lands its first day's deaths
  across the defender's sub-units in index order, and the defender breaks that day.
- **No sub-unit rallies in a battle.** Readiness recovers only out of contact (Ben, 2026-11-27):
  there every sub-unit recovers by the out-of-contact rule (§ Marching) and rejoins the line.
- **Refit fills the emptiest first.** Recruits a unit regains go to its lowest-manned sub-unit,
  ties to the lowest index, and a destroyed sub-unit is re-formed by them. A unit refits only out
  of battle, as now.

**The draw.** Each target is drawn from the battle's seed, the round, the firing side, the shooter's
unit id and index, and a redraw counter, through one mixing function. It reads no other state and
advances nothing saved, so the battle stays inside its determinism (§ What makes it deterministic)
and a save replays it exactly. A unit's readiness is the mean over its sub-units' readiness, held
by them — rounded down, and never below 1 while any sub-unit holds the line — and the unit's figure
is never spread back over them in battle.

**The lengths hold (Ben, 2026-11-27: "retune to hold 30 and 15 days").** A thinning line fires
less, which shortens a fight, but the readiness a fight spends is what decides it, and the spread
shots spend it at the same daily rate. Rifle units of ten sub-units fight the target lengths with
the round's damage unchanged (`campaign_battle_harness` "C10a TARGET": about 50 days at parity, 35
at 2:1, 17 at 3:1). The dials stay the ones named above if a later change moves
them.

**The day's record.** For the battle viewer, the battle keeps one record per day it has fought:
each sub-unit's readiness, elements and state (in line, fallen back, destroyed), each side's
readiness, whether the day was fought dug in, and the men each side has lost so far. Those men are
counted as the player counts them, the men in the units, not the reference men that sentiment weighs. That is at most ten sub-units per unit per day for a fight of one to two months. It is saved
with the battle, and it goes when the battle is erased. A concluded battle's record reaches the
viewer through the day's dispatch, so the viewer can show how the fight ended.

**Retreat.** A unit spent to readiness 0 falls back one
tile away from its enemies — to a neighbour a march can reach, land, never a tile another nation
holds, preferring ground outside the province — loses morale once, and leaves every battle it was
in. **It falls back only onto its own ground (Ben, 2026-11-27):** a tile its nation controls, as
owner or occupier. Its own land the enemy occupies is not its own ground. **The fall-back is
walked (Ben, 2026-11-27):** the unit is given a one-hop retreat order and walks it at its class's
pace from the next day, as an advance is walked, whatever its fuel. Until it arrives it takes no
other order — no march, no halt, no front's — so it cannot turn back onto the tile it lost, and it
joins no fight beside it. A unit walking a retreat off a tile does not hold it: the winner's advance
is ordered, and a march onto that tile waits for it to clear, attacking nothing. If another nation
takes the fall-back tile first, the retreat ends where the unit stands.
**A unit with nowhere to go makes a last stand (Ben, 2026-12-31).** Spent, with no tile of its own
ground to fall back to, it does not leave the battle and it does not die at once. Every sub-unit it
has left stands in the line again at no readiness, fires as the line does, and is fired at. It has no
readiness left to spend, so every hit on it costs men. It fights until it has no soldiers left, or the
enemy breaks first. If ground of its own opens beside it, it falls back that day. The test is read
each day, for either side. A side with a unit in a last stand is not broken. A unit in the surf of a
contested landing falls back on its transport instead, and never makes one.

**Breaking off (Ben, 2026-11-27).** A unit leaves a battle by marching away, free: no men, no
morale, no price. An attacking unit may march anywhere but onto the defended tile. A defending unit
may march only by a path whose first step is onto ground its nation controls. The march takes the
unit out of the fight at once, carrying nothing, and it walks at its class's pace. One unit leaving
leaves the rest fighting. **A side whose last unit has gone has left the field**: on the next
day's pass the battle concludes as that side withdrawn, with no price and no rounds, and the side
that stayed holds it. A defender gone forfeits the tile: the attacking stack is given the advance
onto it, as on any won field, and its march waits for the departing units to walk off. A unit that
broke off may be given new orders, but **never back onto the battle's tile**: its order carries
that tile as a bar, through a re-issued march and a halt, until a march arrives. While it still
stands on the tile it does not hold it, and does not rejoin the defence there.

**The priced withdrawal is retired (Ben, 2026-11-27).** Breaking off replaced it. The
`withdraw_from_battle` verb keeps its wire number and is refused, whatever it names, mutating
nothing; a request pending in an older save is dropped on load.

**The field.** A concluded battle names `field_held_by` — the side that stayed — and is erased at
the end of the tick. **When the attacker holds the field, the stack that attacked advances onto the
defended tile (Ben, 2026-10-27)**; adjacent stacks that joined stay where they stood. **The advance is
a march (Ben, 2026-11-25):** the attacking stack walks the hop at its class's pace from the day after
the battle ends, drawn as any other glide, and the march rules apply to it. A stack that steps onto
the tile first is met as any march meets it. A unit in the surf of a contested landing comes ashore at
once instead: it stands on its ship's water tile, and its step is the landing. **A unit assigned
to a front advances only onto supported ground (Ben, 2026-11-27)** — a tile touching at least 2
its nation controls, the push's own test (§ Fronts, "A push keeps its line"); otherwise it holds
the field from where it stood. A unit on a hand march advances as before. The advance
never puts two nations on one tile: while another nation's unit with men still stands there, the
attacking stack stays where it stood. A beaten unit walking its retreat off the tile is the
exception: the advance is ordered, and its march waits on the tile's edge until the tile clears. A beaten defender with nowhere to retreat holds the tile, and the battle goes on, until
its last soldier is lost (§ Retreat). `world::province_holder` is what tracks *who currently holds a province*
across battles (BL-569, province holder): seeded at generation from the territorial plurality,
moved by a decisive battle's `field_held_by`, and left untouched by a stalemate (which a saved
battle alone can carry). **A won battle
moves the holder only when the beaten side has no unit left anywhere in the province (Ben,
2026-10-27)**: a battle is one tile, so beating one stack takes that tile, and the province changes
hands when its last defending stack falls. Marching in unopposed moves it too (§ Occupation). It is
deliberately narrow — a military fact a contract predicate can read, not a political one: `tile_to_nation` (the
territorial map) does not follow the holder in battle. It follows only at a **peace that cedes the
province** (`../politics/RELATIONS.md` § 7, Ben 2026-10-30), and a held war goal counts toward the
war score. Battle state survives a save under BL-536 (world snapshot save).

### Occupation (Ben, 2026-11-05)

**Taken ground belongs to the occupier (Ben, 2026-11-28).** At war, a unit that marches past a
front **occupies** the ground it enters, and the tile passes to the occupier for as long as the war
lasts: `tile_to_nation` moves, and with it everything the ground decides, exactly as a cession moves
it (`../politics/RELATIONS.md` § 7) — the map colour, the province's ground, the market catchment,
the population centre, the buildings on it, its track, and what every AI reads. The tile's
**rightful owner** is remembered beside it, and only that record tells occupied ground from owned
ground. A front derives from the owner, which is now the occupier, so a push moves the front and can
keep going. Battles work as they did, and the war score reads the province holder, never the tile.

**Occupying most of a province holds it (Ben, 2026-12-23).** Ground walked into unopposed counts as
ground won in a battle does. Each day, a nation that controls more than half of a province's land, with
no unit at war with it standing there, becomes the province's holder. So an undefended goal feeds the war
score and may be asked for at the peace. The rightful owner takes the holding back the same way, when it
re-enters and controls most of the land again. At a peace every province held across the war goes home
to its owner unless it was ceded, a named goal or not.

What follows from the ground being the occupier's:

- **Logistic Points reach occupied roads.** The occupier's sources reach the ground it took as they
  reach any of its own, and a source it captured — a hub, a station, a port — now runs for it. The
  rightful owner's points end at the front, so occupied roads carry only the occupier's (Ben,
  2026-11-28). An army is fed as far as its nation's network follows it, and a hub built on taken
  ground carries the network further (`../economy/LOGISTICS.md` § Logistic Points).
- **A captured building produces for the occupier.** It is the occupier's building: the occupier
  pays its wages from its treasury, the local population staffs it as before, and its output goes onto
  the occupier's shelf (Ben, 2026-11-28).
- **The occupier may build on taken ground**, under the placement rules for its own ground.

**At peace, the ground goes home (Ben, 2026-11-28).** A ceded province keeps its new owner. Every
other occupied tile returns to its rightful owner **with every building on it**, those the occupier
built included, and its track, through the same transfer. The occupier's units on returned ground
withdraw by the retreat rule. A capital on taken ground moves as a ceded capital does, to the nation's
remaining province with the largest population centre, and stays there when its old tile goes home. A
defend order on a post an enemy occupies stands, so the defender goes on trying to take its ground back;
an order ends once its nation neither holds the post nor is its rightful owner (§ Defend province).

**The details (Ben, 2026-11-07).** An empty tile is occupied on entry. Occupation needs a war: a bare
hostility, unanswered by a declaration, occupies nothing. The occupier is always at war with the
tile's rightful owner. A rightful owner re-entering its own ground frees it, and the ground is its own
again. A third party at war only with the occupier hands the tile back to its rightful owner rather
than taking it. Water is taken only where a road or bridge crosses it; a naval row takes nothing. A
nation ended by a war hands its occupied ground back to the rightful owners before its own ground
passes; ground it was rightful owner of, held by another, stays with whoever holds it.

### Dispatches and the card

A battle **reports**. `battle_tick::dispatches` carries one pure-data `battle_dispatch` per battle
that acted this day — the defended tile and its province, sides, phase, rounds fought and today's, both strengths and
changes of readiness across the day, men lost, and for an ending the `withdrew`, `end` and `field_held_by` fields. It includes
battles that **concluded** that day and are already erased from `world::battles`; that is the only
way the aftermath — who held the field, what it cost — can reach a surface at all.

**`battle_phase`** is derived **once, in the world layer** (`read_battle_phase`), because two
surfaces consume it and they must never disagree. Rounds are mechanically uniform; the phase is a
*reading*: `opening` (the first batch), `committed` (after it), `crisis` (a swing of 150 or more
across the batch, either side), `wavering` (a side's readiness at or below `wavering_readiness`, read
against the parameter so the word stays true if it is tuned), `broke_off`, `concluded`. Later
readings are the more urgent ones and win.

**The phase words** (BL-468, battle dispatches). `src/core/battle_dispatch_text.cpp`
turns a record into a line by folding the record's `stream_seed` with the round index — the BL-290
tongue-bank idiom — so wording varies between fights, replays identically, and **consumes no
draw**. The text is a pure function of the record plus the battle identity, which is what makes the
dispatch layer structurally unable to move the simulation. Every phase has a bank and no bank has a
hole. The battle card reads its phase word through the same `battle_phase_word`, so card and text
never disagree. No dispatch posts to a feed: the comms dock is retired (Ben, 2026-11-19;
[`docs/ui/LAYOUT.md`](../ui/LAYOUT.md) § The comms dock is retired).

**The battle card** (BL-469, battle card). The Selection element has a **battle kind**, dispatched
ahead of province and kind resolution, with per-unit strength bars for both sides. It carries no
press: a player leaves a battle by marching units away, and the card says so. A crossed-blades
marker sits on the province anchor tile. See [`docs/ui/SELECTION.md`](../ui/SELECTION.md) § The
battle element.

---

## Nation garrisons

> Nations field force of their own. A garrison is the standing force a nation's ground is held with.

Nations own units — every unit (Ben, 2026-10-23). `unit_component::owner` takes a nation entity;
the field was never corp-typed. A garrison is seeded at generation, not hired: one in the nation's
capital province, plus one in each border province it shares with its highest-grudge neighbour
(`nation_score_terms.mean_grudge`). **Where each stands (Ben, 2026-10-03):** the capital
garrison on the capital province's **anchor centre** — its chief city, the tile carrying the
province's highest summed centre scale — not on the nation's capital seed tile, which need hold no
centre at all. A border garrison stands on its province's tile **facing the neighbour it guards**:
the member tile with the most hex sides onto that neighbour's ground, ties to the lowest tile id. A
garrison is read as border force only through its own tile's neighbours, so one posted deep inside
its province would guard nothing. A capital province that is also a border province takes the
capital rule. Neither post is the province's lowest-id tile, which is its id rather than its place
(BL-1145, a province's readers take its anchor).

**Posts bend to supply (Ben, 2026-11-07).** Where a border post cannot be fed whole, the post moves and
the network does not: no depot is added to reach it, so a border can open thinner than it would be guarded.

**A garrison is posted only where its network feeds it whole (Ben, 2026-10-29; "whole", 2026-11-05).**
Each post above is chosen among the province's tiles where its nation's supply claim is met in full
at the handoff, by the same rule (the anchor centre; the tile facing the neighbour). The test is the
claim's own: the tile the unit pays at (its own, or the closest road within the 8-tile off-road draw,
§ Carried supplies) stands at full routed cover. Being reached is not enough, because a claim's share
is the cover where it pays, and a share of a tenth starves a unit within six months. A province
with no such tile posts its garrison on the nearest such tile of the nation's own ground, ties to the
lowest tile id. A nation whose ground feeds it whole nowhere posts it on the nearest ground the draw
reaches. A tile another nation's units stand on is never a post (§ One nation per tile). Once every
garrison stands, each unit's opening share is read off the resolver's own grant on that world, never
assumed: it is what the unit eats until the first live month's claim. A nation's
opening army therefore starts fed (§ Carried supplies), for as long as its nation's sources run and
its pool lasts.

**Every capital is generated with a military base (Ben, 2026-10-27).** Each nation, major or minor,
opens owning one completed `military_base` on its own ground in its capital province, on the legal
tile nearest its capital garrison: one `can_place` accepts, an empty tile before one the stacking
rule still has room on, ties to the lowest tile id. A capital province with no legal tile takes the
nearest legal tile of the nation's own ground anywhere; a nation with no legal tile at all opens
with no base. The capital garrison records that base as its `muster_base`, so the nation can hire
from its first day and the orphan rule (§ Upkeep) holds the garrison to its base. A border garrison
records none. The opening unit (`seed_starting_military`) musters at the same base, so a nation
opens with one base, never two. A seat moved at Begin keeps its capital base and its garrisons and
loses only the unit raised there. A garrison is told from a raised unit by its id: it was posted
before its base stood and adopted it; every hire is created after the base it musters at.

This joins the existing three unit writers (§ The unit model)
as a fourth, generation-time source, alongside the hard-coded stub, `seed_starting_military`, and
`hire_unit`.

**The one exception: a poor nation's chest may cut its capital base (Ben, 2026-11-03).** A nation
whose chest cannot run its opening state opens with only what that chest can carry
(`../generation/NATION_GENERATION.md`, "A poor nation opens with fewer state buildings"), and the
capital base is cut like any other building it cannot carry. Such a nation opens with no base. Its
capital garrison keeps its post with no base recorded, so it is never orphaned (§ Upkeep), and any
opening muster queued at the cut base is dropped. To recruit or refill it builds a base again. A
capital opens without a base for this reason or for want of any legal tile, and for no other.

**A major's opening army is fixed (Ben, 2026-11-02).** Every major opens with the same force,
authored with its kit (`../generation/CORPORATION_GENERATION.md` § A major's opening kit). **It is
four Rifle Infantry, 1000 men each, all at the capital post (Ben, 2026-11-22; the unit's size
Ben, 2026-11-25)**, on the class's base kit,
for every major alike. No border post is manned at the opening: a border is guarded by what a
nation raises for it. The opening unit `seed_starting_military` raises is one of the four, not a
fifth. (The Standard comparison kit keeps its earlier eight: two infantry, the artillery and the
light armour at the capital, one unit each at the border posts in descending grudge order.) Its land pool opens holding **4000 recruits**, about twelve months
of one base (Ben, 2026-11-25, scaling the 200 with the unit). The army is equal; the threat each major faces is not, and that is the intended
asymmetry.

**Taking a seat keeps the army (Ben, 2026-11-04).** A major's opening units are posted as garrisons
are, never raised at a base. So the player's major opens on the same force as every rival, and moving the
seat neither takes a major's units nor arms the nation it leaves. A seat move takes a force only
from a nation holding one raised at a base, and only then arms the nation it leaves.

**A minor's opening army is the same (Ben, 2026-12-20).** Ben: *"Let's give the minors a starting army of
4000 as well, so the opening strategy isn't immediate war on minors."* Every minor opens with the four
Rifle Infantry above at its capital, through its own kit (`../generation/CORPORATION_GENERATION.md` § A
minor's opening kit). Nothing cuts it to income or to food at the handoff, so a poor minor may shrink in
play if it cannot feed its men. Its land pool stays what generation gave it, not the 4000.

**Where a minor has no kit army, its garrisons are seeded on its treasury and sized to its income (Ben,
2026-11-09).**
Generation has no income to read, so BL-543's (value anchor) unit-equipment-costs-twice-annual-salary
anchor prices each garrison's count off the nation's own `nation_component::treasury`, as a ceiling.
At the handoff, once the settle's returns are filed, the garrisons are cut to what income pays: the
nation's operating surplus (§ Force sizing) at the force ceiling share pays the men. The capital
garrison is served first and income alone never takes it below the **20-man token**, so a minor with
no income, but food for twenty men (below), keeps one token garrison at its capital. The rest is split evenly across the border posts, and a post that
cannot keep 20 men stands down. This only ever shrinks a garrison; a minor grows past it by hiring
under § Force sizing. The opening chest is asked to carry only the token's pay.

**And to what it can feed (Ben, 2026-12-18).** The same cut holds a minor's garrisons to the most
men its Strategic Headquarters can buy a month's rations for, at the handoff's prices and on the
handoff's treasury. The purse is that treasury (Ben, 2026-12-20), and the rate
and cap are those its SHQs buy at (`../economy/MARKETS.md` § The one held stock). Nothing is bought
on debt. What its other units eat comes first.
**A minor that can feed not even the 20-man token opens with no army**, and arms by hiring when it
can pay. The test reads what food costs, never whether the shelf has any: a market short of rations
can still starve an army its nation could have paid to feed. A kit's opening army is fixed and is
never cut by it.

A garrison holds its seeded tile until it is
assigned to a front (§ Fronts). A rival assigns its border garrisons and keeps its capital's home.

**No unit is assigned to a front by default (Ben, 2026-10-29).** Generation and the settle assign
none of any nation's units to a front: every garrison opens on its post. After the handoff the
player decides where its units move and how they are supplied — *"ensuring units get their supply
and where they should move is up to the player"* — and a rival's scorer assigns its own under its
grant (`../ai/AI_OPPONENT.md` § 11). **An army sent past its roads starves, as ruled (Ben,
2026-10-29)**: a front never bends its slots to supply reach; keeping a front fed is the commander's
job.

**There is ONE battle trigger: nation-vs-nation directed hostility** (§ Battles, above).

There were two. The second opened a corporation-vs-nation fight automatically over an ACTIVE mercenary
contract — no `declare_hostile` row was authored for it, because the contract itself was the
hostility. It went with the mercenary contract (Ben, 2026-08-30), and it had **never fired**: its
lookup returned nothing from every production state, because the contracts that would have
populated it were never created.

**A garrison is fought through declared stance.** `open_battle` is entity-id-agnostic, and with
stance between nations (Ben, 2026-10-23; [`../politics/RELATIONS.md`](../politics/RELATIONS.md))
a garrison is drawn into battle whenever its nation is the target of a directed hostility in its
province. Hostility is a state a party opts into (Ben, 2026-08-17), which is exactly the shape the
retired trigger bypassed.

**A garrison is paid as every force is (Ben, 2026-11-08):** by the flat wage bill on the treasury
(§ What a force costs). A garrison whose nation cannot pay weakens by § Upkeep's one rule; there is no
second mechanism.

*Owner: BL-571 (nation garrisons).*

---

## What a force costs and how large it grows (Ben, 2026-11-08)

A force is paid for three times: its **equipment** when it is raised, the **equipment** of every
man or crew that replaces a loss, and its **wages** for as long as it stands. How large a nation's
force grows follows from what it earns and whom it lives beside, not from a fixed count.

**Wages are a flat bill on the treasury.** Every land unit, wing and ship is paid the one wage per
head per tick (`credits_per_head`, § Upkeep), a crew member the same as a soldier. The bill is
owed whatever the budget weights say, and it is not a share of any line. A nation that cannot pay
the whole bill pays what it holds; every unit, wing and ship of that nation then weakens by § Upkeep's
one decay rule. A unit aboard a transport and a force still mustering are not exempt once they stand.

**Every class has equipment.** Base kit stays the 1960 standard and adds no stats, but it is not
free. Each land class names the goods a unit of it is raised with, by kind: infantry small arms;
motorised infantry small arms and armoured vehicles; mechanised infantry and armour armoured
vehicles; light armour armoured vehicles; artillery and air defence artillery pieces. Ships and
wings already name theirs (§ Sea, § Air). A later kit item's goods are added on top. A hire takes
them off the shelves as it takes any kit (§ The muster interface); a hire the shelves cannot equip
is refused.

**A loss is replaced with equipment.** Each man a land unit regains brings his share of what the
unit was raised with (§ Land — equipment, refit and manpower). A wing's recruit brings the same
share of its class's hire goods and kit, over its crew. A ship's HP mends at its home port by the
same share of its hull's goods. What the shelves cannot equip stays lost.

**Arms have a maker on day one.** A major opens with Arms Works for small arms, armoured vehicles
and artillery pieces (`../generation/CORPORATION_GENERATION.md` § A major's opening kit). Every
nation, major or minor, opens with a reserve of those goods on its shelves. A minor with no works
imports once its reserve is spent, so arms are real trade.

**Equipment wears (Ben, 2026-11-18).** A land unit's equipment stock wears **5% a month**, in
peace as in war (§ Carried supplies). Its monthly purchase buys the wear back: its men times each
man's kit goods, times the month's wear. So an Arms Works always has a buyer whose
demand is posted. A wear the shelf cannot sell is not replaced, and the unit fights with less.

### Force sizing (a rival nation's)

A rival nation grows its forces until their **running cost** reaches a **target share of its
income**. The player's nation is never sized; the player reads the same numbers and decides.

- **The running cost** is the wages of every unit, wing and ship it holds or has mustering, plus
  their running goods at posted prices. A land unit's running goods are what its stocks buy in a
  month at peace (§ Carried supplies): its ration, its equipment's wear and, for a fuelled class,
  its fuel in camp.
- **Income** is the nation's operating surplus over its last four returns: income and taxes less
  expenditure, maintenance and wages, never below zero (`../economy/FINANCE.md`
  § The monthly return). A good or bad month does not swing the army.
- **The target share** is a base share raised by threat. **Threat** is the largest **force value**
  among its neighbours over its own. Below 1 it adds nothing: a nation does not shrink its share
  for being the strongest. Above 1 the share climbs, to a ceiling. **Larger standing forces (Ben,
  2026-11-18):** the base share is 30% of income and the ceiling 75%, one and a half times the first
  cut, so rivals hold bigger armies in peace and draw more equipment. The ceiling is also what a
  minor's income may pay its generated garrisons (`../generation/NATION_GENERATION.md`).
- **Force value** is what a force would cost to hire: every unit, wing and ship at its hire price.
  A **neighbour** is a nation that shares a border with it, or that is hostile to it. A scorer
  reads one total per neighbour and nothing more: no position, no type, no count.
- **Building against arming.** The further the running cost is below target, the larger the part of
  its uncommitted treasury that may arm: nothing at target, all of it at no force at all. What is
  not armed is left for the build pass. It hires only what keeps the running cost within target.
- **Peace and war alike.** Hiring follows the target whether or not it is mobilised, one hire in
  each theatre an evaluation at most. Missions stay as they were: only while mobilised.
- **Over target it stops hiring and disbands nothing.** Its wages squeeze it until income catches up.
- **Split by position.** The target divides across land, air and sea. Sea is worth nothing without
  a standing port of its own, and grows with its ports and with the cargo it sends over water. Air
  needs a standing airbase of its own. Land takes the rest. A theatre under its part hires first.
- **The goods door binds.** A nation that cannot equip a hire does not make it, however far below
  target it stands (`../ai/AI_OPPONENT.md` § 11).
- **A surplus raises the target (Ben, 2026-11-14).** A rival nation whose treasury outgrows what its
  budget lines and running bills draw (`../politics/NATIONS.md` § 3, "A rich nation builds more")
  sizes its forces above what its income alone carries. Its own treasury is the only new reading;
  how far a surplus lifts the target is a dial.

---

## Upkeep

What it costs to **keep** a unit, as against hire, which is what it costs to raise one. Without
it a regiment is debited once and free forever while every building beside it pays maintenance
and wages every tick.

**Upkeep is credits AND military goods** (Ben, 2026-08-17), so the cost is a **vector**: a credit
wage plus a set of `{resource, qty}` draws bought off the shelf of the market the unit stands in,
at the posted price under the fair-price ceiling. When the goods do not arrive the unit **weakens**
rather than vanishing. **A land unit's goods are its stocks' purchase** (Ben, 2026-11-19; §
Carried supplies): rations, ordnance, kit and fuel, bought each month to refill what it carries.
`goods_per_head` below is the value anchor's and the supply claim's measure of those goods, not a
second draw.

The authored table, `scripts/economy.lua` § `economy.military.unit_upkeep`:

| Rate | Authored | Meaning |
|---|---|---|
| `credits_per_head` | `0.092534` | Flat wage per head per tick (doubled by Ben, 2026-12-22, wage and goods alike, so the works that supply an army keep a buyer and the value anchor holds) |
| `credits_per_head_per_power` | `0.0000621334` | Wage scaled by the roster row's `power_mod` |
| `goods_per_head.ordnance` | `0.00233336` | The **ordnance** draw |
| `goods_per_head.food_rations` | `0.01666664` | The sanctioned second line |
| `supply_decay_permille` | `17` | The one decay subtraction, per tick |
| `supply_recovery_permille` | `33` | Regained per tick while supplied |
| `out_of_supply_reach` | `24.0` | Reach cost past which a unit is out of supply; ≤ 0 disables the trigger |

The numbers are anchored by BL-543 (value anchor) — a unit's annual equipment costs twice its
annual salary (Ben, 2026-08-22, [`NATIONS.md`](../politics/NATIONS.md)) — and the ordnance rate
rides battle consumption (BL-496, ordnance rate; NR-321). `tools/verify/unit_upkeep_rates.cpp`
is the measurement: it sweeps candidate rate sets and prints the wage bill against income, the
goods draw against production, and the supply curve.

**Two halves, two homes.** The credit half is its own term in `apply_budget`
(`src/world/budget_system.cpp`, surfacing as `corp_budget::upkeep`). The goods half is a shelf
draw in `run_unit_upkeep` (`src/world/economy_system.cpp`, `draw_goods_or_bid`), bought off the
market under the unit and billed by the clear as expenditure.

**Ordnance is the good, and it is authored as data.** `resource_type::ordnance` is the roster's
first terminal military good (BL-457, ordnance), added so this draw has something to consume.
Naming a good here is a one-line `economy.lua` change, never a code change.

> **The ordnance recipe is industrial.** The Fabricator recipe that makes ordnance is tagged
> `era = "industrial"` (`scripts/recipes.lua` id 27). Every nation opens on the industrial band
> (`../economy/ERAS.md` § Where the ladder starts; Ben, 2026-10-10), so the good every unit's upkeep
> draws is one every nation may make.

**One decay rule, two triggers.** A unit is unsupplied if it sits beyond the reach field *or* its
goods draw went unmet. Both fire the **same** subtraction on `supply_factor_permille`, because both
mean the same thing — an army that is not being supplied gets weaker. It is deliberately not two
rules. The subtraction stops at the unit's **supply share**: zero out of reach, and on a short draw
the mean over its goods of the fraction met, in integer per-mille (BL-1172, fair-price upkeep). A
unit fed half its draw is resupplied at half its daily need, so its carried stocks run down
(§ Carried supplies) and its morale drifts toward the share.

The reach trigger is **opt-in**: a non-positive `out_of_supply_reach` disables it *and* the
Dijkstra behind it, so a zero table costs no time as well as no credits. The test is
`!(rc <= limit)` rather than `rc > limit`, so infinity and NaN both read as out of supply.

**Determinism.** The pass visits units in **ascending entity id**, sorted out of the unordered
`w.units`, because two units drawing on one shelf draw the same stock — the visit order
decides which one goes short. That is load-bearing, not cosmetic.

**Orphan cleanup.** `demolish_building` erases the building, its owner's asset record and the stockpile but
never touches `w.units`. The upkeep pass disbands a unit whose `owner`, tile, or `muster_base` has
been erased, and a unit a battle reduced to zero. It runs **last** in the economy step, so a base
torn down this tick orphans its units in the same tick rather than leaving them live for one. It
reports the count as `unit_upkeep_tick::disbanded`.

`muster_base == null_entity` means "no base recorded" — the hard-coded world's stub unit, or a
border garrison — and is never orphaned. A capital garrison records its capital base (§ Nation
garrisons), so it is held to that base like any unit raised there.

**Supply is drawn where the unit stands (Ben, 2026-10-28).** Once a month each unit asks the
Logistic Points its supplies need, **scored on its current tile**: a request on that tile, served by
the tile's routed cover — or, off the road, the paying road's (below) — from the nation's pool exactly as a building's is
([`LOGISTICS.md`](../economy/LOGISTICS.md) § A unit's supply draws on the pool). The supplies are
everything that keeps a unit in the field: food upkeep, ammunition resupply, the weaponry it lost to
attrition, and the recruits and equipment that refill its HP (§ Land — equipment, refit and
manpower). The request is the quantity of those goods, as a convoy's draw is its cargo. Where the
tile's cover meets only part of it, the unit is supplied at that share, and the one decay rule above
moves its supply factor toward it — a third trigger of the same rule, not a second rule. That
share, as granted, is the rate at which the unit's carried food, ammunition and equipment are
refilled (§ Carried supplies); the supply factor moves its readiness and morale. A unit off the road draws at the closest road within 8 tiles, paid per item
resupplied (`../economy/LOGISTICS.md` § A unit draws off the road); an army deep past its roads is
an army its network cannot feed.

**Supply is measurably real in the resolver, not merely expensive.** The land round reads each
unit's carried food, ammunition and equipment (§ Carried supplies), which its Logistic Point share
refills, so an army its network cannot reach is weaker where it counts.

---

## One reach field — economic reach *is* military reach

This is the most load-bearing military decision. It is BL-325's (military bases and supply)
ruling 3, Ben's own words on 2026-08-08: *"a nation's reach for economy is also the military
reach."*

> **The network itself is owned by [`../economy/LOGISTICS.md`](../economy/LOGISTICS.md)** —
> traversal cost, the reach field, roads, physical scale and travel time, and the Logistic Points
> layer. This section owns the *military reading* of that one ruling.

**There is deliberately no second reach field.** The proposed parallel base-anchored supply
envelope was overridden. `body_reach_field` — the economic logistics network — *is* the military
supply envelope.

Its anchors are cities, and built active ports and truck depots
(`is_supply_anchor`, `src/world/logistics.hpp`). **A `military_base` is not an anchor and extends
nothing**, which is why it earns no exemption from the reach rule that governs its own placement.

**To project force further, you extend the same road and depot network everyone else uses.** There is
one distance metric in the game and armies pay it: a march spends its days against the same
traversal cost a convoy does, a unit's monthly supply is drawn on that network at its tile, and a
unit beyond the envelope takes the upkeep pass's decay
(§ Upkeep — `run_unit_upkeep` calls `body_reach_field` and `tile_reach_cost`, and a unit whose tile
cost exceeds `out_of_supply_reach`, or is unreachable outright, loses supply each tick). This is
verified rather than merely asserted: `buildings_rework_harness` R6/R7 assert that a completed base
is not a supply anchor, and that building one changes nothing in the reach field.

The ruling's reason is legibility over local cleverness. A second field would mean two answers to
"how far can I operate", diverging quietly, and a player learning the road network twice.

Its corollary is interdiction (BL-458, supply lines cannot be cut): because force and goods share
one road, a hostile unit on a lane cuts it for both. Hostility gates **three** things — interdiction
(`supply_system.cpp`), battle engagement (`battle_system.cpp`) and the march queue
(`economy_system.cpp`, NR-344). What goods-versus-force priority on a contested lane means is the
Logistic Points question, and LOGISTICS.md owns it.

---

## Verification

Headless harnesses under `tools/verify/`, run with the `verifier-headless` skill.

**`combat_harness.cpp`** — `resolve_battle`. R1: a unit carries a type and armies are
`(type, count)` stacks. R2: determinism on identical inputs, a hand-picked matchup landing on the
expected side, the exact-tie defender tie-break, and losses bounded as fractions. R3: doctrine is
pure modifier data — the same phalanx wins on open ground and loses in mountain. R4: naval
contributes zero power without crashing or branching, and the harness compiles against
`combat.hpp` + `components.hpp` alone — **R4 inverts with the water model**: what it must now
assert is that a naval entry contributes REAL power, that an all-naval stack resolves without
dividing by zero, and that the matrix row previously marked *unused* is exercised. The subject it
asserts over is
[`../generation/MILITARY_HISTORY.md`](../generation/MILITARY_HISTORY.md) § The resolver, since
`resolve_battle` is that document's.

**`campaign_battle_harness.cpp`** — `resolve_campaign_battle`. C1: replay determinism including the
per-round trace, stepping matching the scripted wrapper, and the seed genuinely folding from the
identity (a different tick, and a role swap, both give different streams). C2: the randomness
reaches the outcome and a fight inside the band is uncertain. C3: withdrawing later usually costs
more men, a later exit only ever gets cheaper because the deficit narrowed, and a many-unit side's
charge is exactly the quoted share of its men. C4: a strength sweep that is monotone in force, with
an uncertain band, a near-unloseable top and the defender holding at parity, plus the printed
decisive curve. C5: every roster row maps to a land class; armour beats infantry in the open; a
mountain costs an attacker; hardness turns soft attack away. C6: readiness falls faster than men,
and a side of spent units deals nothing, is overrun and broken. C4's rates are written as
**predictions**, not tuned-to-pass numbers.

**`battle_engagement_harness.cpp`** — `run_battles`. B1: the trigger fires from hostility plus a
shared province alone, men die through the tick rather than a direct resolver call, and two
neutral nations sharing a province do not fight. B2: twin worlds produce the same battle set in the
same order. B3: mutual hostility and four units open exactly one battle, and a second tick opens no
duplicate. B4: province and role order each change the stream. B5: no count goes negative and
conservation is exact, per tick and end to end. B6: five ticks twice gives identical strengths and
an identical `state_hash`. B7: the battle anchors on the defender's best tile, ties on ascending
tile id. B8: the retired withdraw verb is refused, the participant's own
battle included, mutating nothing. B9: a unit in contact reads as in-battle, and a march that is no
break-off is refused, mutating nothing. B27: an attacking unit marches out of a fight free, the
battle concluding as withdrawn once its side is empty; one of two leaving leaves the fight going; a
defender breaks off only onto its own ground, forfeiting the tile to the advance, which waits for it
to walk off; a unit that broke off is barred from the battle's tile through a halt and a save, until
a march arrives. B10–B11: a battle that fought emits a dispatch naming the fight, rounds/max and the stream
seed; a concluded dispatch names who held the field after the record is gone. B12 retired with the
priced withdrawal. B13: twin worlds emit
byte-identical dispatch sequences and stay identical. B14: every phase produces a line. B18: a spent
unit retreats one marchable tile onto its own ground and leaves the fight, losing morale; the step
is an order walked from the next day, refusing march and halt, saved, cleared on arrival (B18i-o);
with one tile of its own behind it, that is the tile it takes (B18p); B18e-h: one walled in on
every side loses every soldier where it stands, and the day's record counts them. B19: the winner gains morale,
the loser loses it. B20: out of contact readiness climbs toward morale, never above it, and morale
moves toward supply either way, a day's recovery at a time. B21: a world of fully supplied units
at full readiness and morale hashes as it did; an unsupplied one moves. B22: a unit in two battles
retreats once and pays the morale loss once; the battle pass itself recovers nothing, a day's recovery
one step. B26: the winner's advance waits for a retreating defender to walk off, attacks nothing,
then takes the tile.

**`unit_upkeep.cpp`** — the upkeep pass and derived strength. U1: the credit charge is exactly N ×
the type's rate and nothing else in the budget moves; the goods debit is exactly N × each authored
good. U2: an empty pool decays at the authored scalar and stock never goes negative. U3: demolishing
the muster base leaves no orphan unit. U4: replay determinism across balances, pools and strengths.
U5: at the zero table nothing moves at all — no balance, no pool, no supply factor, no pool even
created — which is what lets the economy goldens stand while the rates are unauthored. U6:
strength derivation, including `strength == count * 100` at quality 1.0 and full stocks. U7: the
combat adapter round-trips a live unit into an `army_stack_entry` the resolver accepts.

**`unit_upkeep_rates.cpp`** — a report, not a gate: the rate sweep described in § Upkeep. Its four
assertions are invariants — the authored rates are zero, a zero rate costs nothing, the draw is
linear in heads, and decay is bounded.

**`unit_march_harness.cpp`** — the march seam and pass. M1: `march_unit` sets a reachable path and
rejects not-owner/invalid/ocean-dest/off-body/already-there without mutating the world. M2: a day of
`run_unit_march` spends the class's daily movement against the shared traversal-cost weight, carries
fractional progress from day to day, and clears the order on arrival. M3: `halt_unit` clears the order
and rejects a unit with none; `disband_unit` erases the unit and rejects a non-owned/unknown one.
M4: NR-344 — a mobilised nation's units are visited before a peaceful nation's within one day's pass.
M5: state-hash replay determinism with marching units in flight. M6: a corrupted path (the
recompute guard's trigger) recomputes identically across two independent runs.

**`move_by_days_harness.cpp`** — the day grain, against the authored tables. D1: each land class's
days per plains tile measured over twelve tiles (3 / 1 / 1 / 1 / 1.5 / 2 / 1.5), and the pre-modern
rows by `cls`. D2: a mountain doubles the days, a road halves them. D3: progress banks from day to
day. D4: movement takes no Logistic Points — a march on a zero pool arrives on time and pays
nothing, and an order given mid-month moves at once, on the day loop's path too. D5: contact opens the battle on
the day of contact. D6: battle length in days by force ratio. D7: twice-equal. D8: a save mid-march
round-trips and marches on identically. D9: a month walked day by day and one caught up by the
economy step hash alike. D10: the loader rejects a non-positive, non-finite or unknown entry. D11:
supply is drawn where the unit stands — the request is the supplies' quantity, a unit on its depot's
tile is granted it whole and keeps full supply, one past the network is granted nothing and decays a
step a month by the one rule. D12: a unit a battle kills is gone that day, and no battle names it.
D13: readiness and morale recover a step a day out of contact, and not in it.

**`rival_military_seeding_harness.cpp`** — `seed_starting_military`. R1: every seeded owner
ends generation owning exactly one `military_base` and one unit (the modern infantry row, 50
manpower); its
corporation-and-HQ reading retired with the corporations (Ben, 2026-10-23). R2: two same-seed runs
seed identically.

**`capital_military_base.cpp`** — every capital's base, over the library seeds on the shipped
start. C1: every nation owns exactly one completed `military_base`, in its capital province, on its
own ground, on a tile `can_place` accepts. C2: it stands on the road network. C3: the capital
garrison records it as `muster_base`; no border garrison records one. C5: a picked seat keeps its
capital base and garrison and loses the unit raised there; the seat it left is armed at its own.

**`stance_determinism.cpp`** — the stance tables that gate all of the above replay identically.

Adjacent coverage: `buildings_rework_harness` R6/R7 for `military_base` placement, zero staffing
and the not-an-anchor property.
