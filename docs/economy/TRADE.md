# Project Io — Trade

> **Settles:** how goods move from one market to another · the Marketplace and the
> trade points it makes · trade capacity per resource · what a trade is, who sets it, and what it
> earns · auto and reserved trade · trade between bodies by rocket.
> **Not here:** the shelf a trade buys from and sells onto, and its prices (MARKETS) · the
> network a shipment travels — traversal cost, travel time, Logistic Points, interdiction
> (LOGISTICS) · the shipment in transit — the convoy, its lane and its arrival (SUPPLY).
> **Confused with:** SUPPLY.md, LOGISTICS.md, MARKETS.md.

**Trade is the only way goods move between markets (Ben, 2026-10-10).** On one body it spends trade points; between bodies it flies rockets. A market's shelf holds
what is made, bought and sold there (`MARKETS.md` § The shelf economy); nothing crosses to
another market except by a trade. The shape is borrowed from a reference grand strategy game's
trade capacity — a building makes points, each resource moves so many units per point — and
moved onto Io's own network: every shipment is priced, timed and capped by `LOGISTICS.md`, and
travels as a convoy (`SUPPLY.md`).

---

## The Marketplace

A **Marketplace** is a building a nation owns, on its own ground. It makes **trade points** for its
owner each tick, at its staffed rate, as a processor makes goods. Trade points are a **rate**,
not a stock: made and spent within the tick, never banked.
A Marketplace makes **2 a month** at its resting staffing (Ben, 2026-12-24).

**A building on a market centre makes trade points and pull (Ben, 2026-10-16).** A building family
unlocked from the tech tree stands **on a market centre** and does two things at once: it makes
trade points for its owner, as a Marketplace does, and it raises that centre's **pull**, widening
the market's catchment (`MARKETS.md` § Catchment is an attraction). One building, two effects, both
of them legible in the world — the trade it carries and the ground it draws.

**Ports make trade points too (Ben, 2026-10-10).** A Port, besides its sea-lane role, makes trade
points for its owner each tick, as a Marketplace does at a lower rate the data sets. A Marketplace
makes its points at its staffed rate; a Port, which staffs at zero, makes its flat rate.

**Points belong to the market the building stands in (Ben, 2026-10-10).** Each trade building
makes its points for the **market whose catchment holds it**, and those points move goods
*leaving that market*. An owner trades from the markets where it holds a trade building, and from
nowhere else.

**Technology raises what a Marketplace makes (Ben, 2026-12-28).** The Markets branch's trade desks
and packet networks scale the trade points of every Marketplace the nation owns. A Port's points are
its own and do not move.

**A blockaded Port makes no trade points (Ben, 2026-11-05).** While a hostile fleet holds the sea province
at its mouth, it loads and unloads no sea leg and makes no points (`../military/MILITARY.md` § Sea).

**Trade buildings have upkeep (Ben, 2026-10-10).** A Marketplace and a Port each draw an
upkeep of **fuel and building materials** every tick, bought from their own market's shelf like
any other upkeep (`PRODUCTION.md`); the goods and amounts are authored in data. A trade building
whose upkeep goes unmet makes no trade points that tick.

**Trade points are separate from Logistic Points (Ben, 2026-10-10).** Trade points are how much
an *owner* can move; Logistic Points are a **cost** in credits, not a capacity (Ben, 2026-12-06).
A shipment spends its owner's trade points and pays the Logistic Point bill, its source market's
centre standing as the producing tile (`LOGISTICS.md` § Logistic Points). Neither replaces the
other.

**Trade points survive, with a change to how their upkeep is handled (Ben, 2026-12-06).** Ben keeps
them for now, to be revisited beside the Logistic Point cost.
Open: what the change to trade point upkeep is.

## Trade capacity

Each resource has a **trade capacity**: the units of it one trade point moves per tick, authored
per resource in data (Ben, 2026-10-10). A point moves many units of a bulk raw and few of a
dense product, as the author sets it; there is no formula behind the number.

## A trade

A **trade** is a standing route set by an owner: *move resource R from market A to market B,
with P trade points*. Each tick it ships up to `P × capacity(R)` units:

1. **It buys** at A's shelf, at A's posted price, as any buyer does (Ben, 2026-10-10;
   `MARKETS.md`).
2. **It pays the haul**, priced by the network from A to B (`LOGISTICS.md` § 1, and § Logistic
   Points: a **road trade**, or a **rail trade** between stations its two markets reach by road),
   and the goods
   travel as a convoy for the leg's travel time (`SUPPLY.md`), seen and interdicted along their
   lane.
3. **It sells** on landing at B, onto B's shelf, at B's clearing price — landing is selling, as
   it is for production (`MARKETS.md` § The shelf economy).

**The trader keeps the margin and pays the haul (Ben, 2026-10-10)**: B's price on landing, less
A's price, less the haul. A trade that loses money still runs until its owner changes it; auto
trade (below) does not choose one.

**A trade's haul costs a hundred times a building's (Ben, 2026-12-28).** Trade should usually pay, a
little better than a typical building, until the good routes are used; past that, another Marketplace
adds nothing. The haul is what sets that: nearby pairs with a wide price gap pay, and far or bulky
cargo does not (`LOGISTICS.md` § Logistic Points).

**Between bodies** goods move by rocket, not by trade points (§ Trade between bodies: rockets).

### The trade value record

**Each market records the value trade moved out of and into it, per month** (Ben, 2026-10-13),
so the Market ledger can say how much of a market's business is trade (`../ui/ledgers/market.md`
§ 2). Two figures per market:

- **Traded out** — at dispatch (step 1), the units a trade buys here, at this market's posted
  price: the value that left as cargo.
- **Traded in** — on landing (step 3), the units a trade lands here, at this market's **last
  resolved price**, the price the import tariff already charges on (`MARKETS.md` § Tariffs). A
  cargo intercepted on its lane never lands and is never counted in.

Every nation's trades count, the player's and every AI's alike: the figure describes the
market, not the trader. Each accumulates through a month and is published at the month's
end, so the ledger reads the **last completed month**. **It is a report, never an input**: no
simulation step reads it, so it moves no price, decision or digest. **It is not saved**: a loaded
game reads zero until its first month completes, which the ledger says rather than showing a
false zero.

## Trade between bodies: rockets (Ben, 2026-12-15)

**Trade points move goods within one body. Rockets move goods between bodies.** No trade point,
Logistic Point or Marketplace takes part in a trade between bodies: it needs a **rocket** and
**boost**, and it goes directly from one Launchpad to another. There is one space model and no
abstract lane beside it.

### The rocket is a good

**A rocket is a made good** (`rockets`, the Rocket Works; `PRODUCTION.md`, `RESOURCES.md`). It is
priced, listed, traded within a body and spoiled like any good. It is never designed and never a
space unit.

**A Launchpad stores rockets and asks for more.** Each pad holds rockets up to a storage cap (data)
and bids on its own market's shelf for the room it has left, at most one rocket a month (Ben,
2026-12-25; data). That standing want is what calls Rocket
Works forth. A pad with no room, no staff or no Rocketry bids for none. It pays from the whole
treasury, holding nothing back for the nation's buildings, even when that takes the month's net below
zero (Ben, 2026-12-25).

**A share of the rocket wears out each flight.** A rocket leaves the pad whole and comes back as one
rocket less its wear, so regular trade keeps buying them. A pad needs one whole rocket to launch.
Technology lowers the wear.

**Every other launch uses one rocket up.** A satellite, rover, station module or core,
Lander, or a space unit raised at a pad takes one whole rocket from that pad, beside its boost, and
does not bring it back.

**A Rocket Works earns like any other building (Ben, 2026-12-25).** It lives on the rockets it sells,
and its nation covers none of its losses.

### Weight

**A rocket's load is limited by weight, and it may carry any mix of goods.** A unit's weight is its
**haul weight**, the one table the Logistic Point bill already uses (`LOGISTICS.md`). A good with no
haul weight (power, intelligence) never flies. The most a rocket lifts is its **payload**, raised by
technology.

### Boost

**All the boost for a trip is spent at the pad it leaves** (`SPACE_ASSETS.md` § Boost): by the path's
Δv, surface to surface, and the weight moved, the rocket's own and its cargo's. A round trip pays for
both legs at the start; its return leg is paid for at a full payload, so the rocket can come home
loaded.

**Range** is the most Δv one fuelling may cover: the way out for a one-way trip, both ways for a round
trip. So a body too far for a round trip may still be reached one way. Technology raises range and
lowers the boost each flight costs.

### The receiving pad's setting

**Each Launchpad is set to "Round trip only" or "One way trip".** It governs the rockets that
*arrive* there, and starts at **Round trip only**.

- **Round trip only:** a rocket arrives with the boost to go home, and leaves again the day it lands.
- **One way trip:** a rocket arrives with none. It joins that pad's market as a good, beside its
  cargo, less its wear. The pad there may buy it, as any pad buys rockets, and launch it with boost of
  its own making.

### What flies

**The pads are the doors.** Cargo is bought off the market the leaving pad stands in, and sold on the
market the arriving pad stands in. Nothing crosses the ground of either body: goods reach a pad's
market by trade on that body. Both pads must be **staffed** and **the same nation's**.

**Standing orders load first.** The player may order *resource R from pad A to pad B, Q units a
month*. An order flies whatever it loses, as a manual trade does.

**The best-paying mix fills the rest.** Goods load in order of profit per unit of weight, each no
further than the shelf holds and the far market can take, over the six months a load sells for
(§ Unloading), before its price falls to what the unit cost (Ben, 2026-12-29). Cargo already flying
there, or landed and waiting, counts as taken; a land trade to that market counts one month's share.

**A rocket with no order aboard launches when its whole trip pays:** the load's profit, plus what the
return load would earn at today's prices, covers the boost at its replacement price and the rocket's
wear, with the auto trade margin over.

**The return does not wait to break even.** A round-trip rocket goes home at once, carrying whatever
sells for more at home than it costs where it stands, up to its payload. If nothing does, it goes
empty.

**The paying mix never strips the nation's own bases.** Where a market feeds them, the mix leaves a
year of their water and rations on its shelf, and a trip held back by this says so. A standing order
may still take it, and another nation's rocket is not bound by it.

### Stations (Ben, 2026-12-28)

**A rocket may trade with its nation's own station.** It leaves a Launchpad, sells its load on the
orbital market of the station's body, loads what pays there, and always comes home
(`SPACE_ASSETS.md` § The orbital market). The station needs a working **Dock**. The pad and the station
may stand at the same body, and a rocket goes up empty when what it brings down pays for the trip.

**Standing orders reach a station too**, for the five goods orbit trades. An order leaves a pad, never a
station.

**A station is a relay.** Where a trip is past the range of one fuelling, the rocket stops at the
nation's own station that makes the way shortest, and range counts **per leg**: from the pad to the
Dock, and from the Dock on. It stops there coming home as well. The boost for the whole trip is still
spent at the pad it leaves.

**Each Dock passes a limited weight a month** (`SPACE_ASSETS.md` § The Dock), so a relay's size caps the
trade beyond it. A trip a Dock cannot pass waits for the next month and says so.

### Unloading (Ben, 2026-12-29)

A rocket is months on its way and brings months of a good in a day, while a price is one month's supply
against one month's demand (`MARKETS.md` § Price resolution). Two rules keep the one from upsetting the
other. They hold for every nation, at a ground market and in orbit.

**A landed load comes out over up to six months.** It waits beside the market in its owner's name and a
sixth of it reaches the shelf each month, sold as it does at that month's price. Where the shelf is
short of a month's use, the shortfall comes out at once: goods never wait while people there go without.
What is still waiting counts as on its way, so no second load is sent for the same buyers. It is lost
with its market. A spent rocket landed one way, and a Lander's goods, do not wait.

**A price counts what is still flying.** A load adds the month's supply it will unload, weighed by how
near it is: nothing at six months away, all of it on landing. So a price eases as a rocket nears, not in
the month it lands.

### In flight

A rocket in flight is a **flight**: it crosses the orbital graph node by node
(`SPACE_ASSETS.md` § The orbital graph) and is drawn there. It is met as a space convoy is
(`../military/SPACE_FLEETS.md` § Space convoys): a warship of a nation at war destroys it and its
cargo, an escort at that node opens a battle and it waits, and a blockade of either body stops it
launching or landing. A flight whose far pad is gone or unstaffed waits in that body's low orbit.

**Rivals trade by the same rules**, with the same settings. Their standing orders carry only water and
food rations, and only to their own bases (Ben, 2026-12-15; `../ai/AI_OPPONENT.md` § 11).

## Auto and reserved trade

Each owner chooses **one reserve** — how much of its trade points to **reserve for manual
trades** (Ben, 2026-10-10); the rest is **auto**.

**Reach runs from market centre to market centre (Ben, 2026-10-10).** A trade leaves a market
where its owner holds a trade building and may go to any market a leg reaches from that market's
centre: on the same body, overland or through Ports; to another body, by the owner's Launchpad
and propellant (`LOGISTICS.md`, `SUPPLY.md`). The same reach binds manual and auto alike.

- **Manual trades** are the routes the owner sets, each with its points, spent out of the points
  of the market it leaves, in the order they were set, up to the reserve.
- **Auto** assigns the unreserved points each tick to the routes with the best margin per point
  — destination price less source price less haul, per unit, times the resource's capacity —
  each market's points on routes leaving it, best first, until the points run out or no route
  earns more than the network's dispatch margin of its source price. Reserved points a manual
  trade did not spend stay reserved: they are held back from every market in proportion to what
  it has left. Deterministic: candidates in a fixed order, ties broken by market and resource id.

**A potential trade is a route this ranking would consider** (Ben, 2026-11-19): a good trade
carries, a source shelf holding it, and a margin per unit above the
dispatch margin of the source price, ranked by margin per trade point. Seen from one market it
has two directions — an **export**, the route leaving it, and an **import**, the route landing on
it — and both are the same ranking read from either end, not a second model. Listing a potential
trade asks nothing of trade points; taking one spends the points of the market it leaves
(`../ui/ledgers/market.md` § 2b).

**Who may trade (Ben, 2026-10-10; re-subjected Ben, 2026-10-23).** The player's nation and every
AI nation. An AI nation may set **manual** trades as well as run auto, and may **build a Planetary
Marketplace** — two grants in `../ai/AI_OPPONENT.md` § 11, carried over from the corporation
unchanged in their terms — under the grant constraints every AI decision is bound by. **Trade
crosses borders:** a nation sells onto any market its shipments reach; only placement is bounded
to its own ground (`../politics/NATIONS.md` § Own ground).

## Trade in generation

**Trade runs through every round of the history, and its record places the Marketplaces the
campaign opens with (Ben, 2026-10-10).**

- **The Exploration age (1200–1660) and the Industrialisation span (1660–1960):** a nation earns
  **trade points** where it trades, or where its relations with another are good. Those points
  move goods between the markets of the nations that hold them, by the same capacity and the same
  network, and they replace the Exploration age's trade flows (`../generation/EXPLORATION.md`).
  The history's points are a nation's, as every trade point is.
- **After Industrialisation, the record is spent.** The trade points a history accumulated are
  consumed to **retrofit Marketplaces** where trade most likely took place: on the
  markets whose trade the history carried, owned by the nation whose ground each stands on. A route
  the history never traded gets no Marketplace for its sake.
- **How the record is read (approved by Ben, 2026-10-10).** Each round, a nation's trade flows
  credit their volume to both ends, each at its own capital, and each standing mutual treaty
  credits its years to both sides' capitals (tribute does not count). At the end of generation
  the record converts to points by authored rates (`world_gen.trade_retrofit` in data) and each
  market whose history traded buys up to a capped count of Marketplaces at an authored price in
  points. **Site:** the free tile of the catchment nearest the market's centre that placement
  allows. **Owner:** the nation whose ground the site stands on (Ben, 2026-10-23: every building
  generation places is its ground nation's); a market with no nation's ground in its catchment
  gets none. A retrofitted Marketplace is built and staffed when the campaign opens.
- **The 1960 settle** runs trade as play does, on the nations' Marketplaces.
- **The player's nation holds a Marketplace only if generation left it one** (Ben, 2026-10-10);
  the player builds the first otherwise.

## The capacity table

Each resource's trade capacity is authored in data. The first table is proposed by measurement:
values set, read on the market-viability gate across the curated seeds, and put to Ben for
approval (Ben, 2026-10-10). No value is final until he has approved it.

**A point moves half what it did (Ben, 2026-12-22):** *"we should reduce the amount moved per trade
point"*, because trade emptied shelves faster than they filled. Every value in the table is halved.

**Steel moves three a point (Ben, 2026-11-07; halved with the table 2026-12-22).** The
table otherwise holds roughly one value per point (a point of coal and a point of steel each moved
about twenty credits of base value), and steel is set above that line on purpose: it is the good
construction buys most, a market without a mill wants it by the hundred a month, and at the
table's own line a whole Marketplace's points moved only a fraction of that.

## What trade replaces

The owner's convoy (a pool hauling its own surplus), the market export (a market shipping
its shelf to a richer one), and sell orders all retire with owners' pools
(`MARKETS.md` § The shelf economy). Convoys remain as the **shipment** of a trade: the cargo,
lane, interdiction and arrival rules in `SUPPLY.md` hold for a trade's goods in transit.
