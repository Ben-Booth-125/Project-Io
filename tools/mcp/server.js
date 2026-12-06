#!/usr/bin/env node
// tools/mcp/server.js — Io MCP server (BL-278, docs/ai/AI_OPPONENT.md § 10).
//
// Exposes the three legs of the word interface — the blackboard export
// (BL-206), the action dictionary (BL-270), and the corp-command seam
// (src/world/corp_command.hpp) — over the Model Context Protocol, so any MCP
// client (Claude Code/Desktop, a local-model agent loop, a bespoke harness)
// can drive Io. Ships no HTTP client and no API key inside ProjectIo.exe: this
// is a separate local process that spawns `ProjectIo --serve` as a child and
// speaks its line protocol (see run_serve in src/main.cpp) on its stdin/
// stdout. With nothing attached, the game is unaffected.
//
// Wire protocol here is MCP-over-stdio: newline-delimited JSON-RPC 2.0 on
// this process's own stdin/stdout. No SDK dependency (none is installed in
// this repo) — the surface is small enough to hand-roll: initialize,
// tools/list, tools/call, resources/list, resources/read.
//
// Design calls this seam settled (BL-278's `design` field):
//   - push state, don't make the model pull it -> get_blackboard always
//     returns the full current-tick blackboard, never a diff the model must
//     reconstruct.
//   - mask to legal primitives -> issue_command's verbs are exactly
//     corp_command's; a rejection is a typed, loggable result, not a silent
//     no-op.
//   - never ask the model to carry world state across turns -> every tool
//     call is stateless from the caller's side; state lives in the spawned
//     ProjectIo process, not in the conversation.

const { spawn } = require('child_process');
const fs = require('fs');
const net = require('net');
const path = require('path');
const readline = require('readline');
const { execFileSync } = require('child_process');

// --attach <port> (BL-412): instead of spawning a headless `--serve` child,
// connect to a RENDERED app hosting the live agent control seam
// (`ProjectIo --host-agent [port]`, default 7717) and speak the same line
// protocol over loopback TCP. The engine side only listens; this process is
// the one that dials. Under attach the live session's clock is agent-gated,
// so issue_command rides its own TICK release (see sendRequest's callers).
const attachIdx = process.argv.indexOf('--attach');
const ATTACH_PORT = attachIdx !== -1 && process.argv[attachIdx + 1]
  ? Number(process.argv[attachIdx + 1]) : null;

const ROOT = path.resolve(__dirname, '..', '..');
const ACTIONS_QUERY = path.join(ROOT, 'tools', 'session', 'actions_query.js');

// The built binary. Linux (the primary dev target, DEVELOPMENT_PRACTICES.md)
// produces `ProjectIo`; MSVC produces `ProjectIo.exe`, sometimes under a
// per-config subdirectory. This used to be the hard-coded .exe path alone,
// which meant the MCP server could not start AT ALL on the primary platform —
// BL-278 read as landed in two authority docs while being unrunnable here.
const EXE_CANDIDATES = [
  path.join(ROOT, 'build', 'ProjectIo'),
  path.join(ROOT, 'build', 'ProjectIo.exe'),
  path.join(ROOT, 'build', 'Release', 'ProjectIo.exe'),
  path.join(ROOT, 'build', 'Debug', 'ProjectIo.exe'),
];

function resolveExe() {
  for (const p of EXE_CANDIDATES) if (fs.existsSync(p)) return p;
  throw new Error(
    'ProjectIo binary not found. Looked in:\n  ' + EXE_CANDIDATES.join('\n  ') +
    '\nBuild it first: cmake --build build --target ProjectIo');
}

// corp_command.hpp's corp_verb, in declaration order — the tool schema names
// these; the wire protocol to ProjectIo --serve still sends the integer, so the
// INDEX of each name here is its enum value and the order is load-bearing.
// corp_verb is append-only, so new verbs go on the end here too.
const VERBS = [
  'build', 'demolish', 'set_recipe', 'set_workforce', 'idle', 'resume',
  'place_road', 'survey',                              // survey: retired (BL-1639), refused; keeps its index
  'hire_unit',                                         // BL-324
  'place_sell_order', 'remove_sell_order', 'set_workforce_auto', // BL-293
  'request_quote', 'accept_quote', 'cancel_contract',  // BL-350
  'dispatch_convoy', 'hold_convoy',                    // BL-452
  // Tail restored 2026-08-25 (NR-639): the array had silently stopped at
  // hold_convoy while corp_verb grew by ten. Index-is-value, so the tail is
  // appended whole, in enum order — keep in lockstep with corp_command.hpp.
  'declare_hostile', 'offer_friendship', 'accept_friendship', 'return_to_neutral', // BL-448
  'march_unit', 'halt_unit', 'disband_unit',           // BL-470 (march payload is a TILE again since 2026-10-27)
  'withdraw_from_battle',                              // BL-467
  'accept_offer', 'abandon_contract',                  // BL-573
  'raze_centre',                                       // BL-616
  'buy_corporation',                                   // BL-628
  'take_seat',                                         // BL-1076 -- pre-play only: --serve refuses it (rejected_state)
  'set_trade', 'clear_trade', 'set_trade_reserve',     // BL-1266 -- listed so the index stays the enum value; --serve validates the payload
  'queue_research', 'unqueue_research', 'clear_research', // BL-1276 -- the seat's nation's research queue; order = node index
  'lay_track',                                         // BL-1255 -- the seat's nation lays one tile of rail track; tile + nation
  'set_logistics_shares',                              // BL-1309 -- the seat's nation shares its Logistic Points; nation + quantity (state) + floor_price (champion), order 1 clears
  'set_tax_tier',                                      // BL-1335 -- the seat's nation's tax tier; nation + order (1..5)
  'set_unit_obsolete',                                 // BL-1437 -- the seat's nation marks a roster row obsolete; unit_type + order (0/1)
  'refit_unit',                                        // 2026-10-27 -- refit the actor's unit subject to a newer roster row unit_type
  'assign_front',                                      // BL-1427 -- assign unit subject to the actor's front holding tile (null tile unassigns)
  'set_front_order',                                   // BL-1427 -- set the actor's front holding tile to order (0 hold, 1 push)
  'set_unit_design',                                   // BL-1434 -- the seat's nation fits kit item unit_type into slot recipe of land class order's design
  'hire_wing',                                         // BL-1449 -- raise a wing of air row unit_type at the actor's own airbase on tile
  'assign_air_mission',                                // BL-1449 -- give wing subject mission order over provinces (1-8 ids; none with none)
  'set_air_design',                                    // BL-1449 -- the seat's nation fits air kit item unit_type into slot recipe of air class order's design
  'declare_war',                                       // BL-1459 -- declare war on counterparty, goals = provinces (1-3 of its provinces)
  'answer_war',                                        // BL-1459 -- the defender answers counterparty's war, goals = provinces (1-3 of the declarer's)
  'offer_peace',                                       // BL-1428 -- offer counterparty terms: order 0 white, 1 provinces to me, 2 provinces to them
  'accept_peace',                                      // BL-1428 -- accept counterparty's pending offer
  'refuse_peace',                                      // BL-1428 -- refuse counterparty's pending offer
  'impose_peace',                                      // BL-1428 -- impose terms (as offer_peace) at war score 100 in my favour
  'set_embargo',                                       // BL-1418 -- order 1 enacts / 0 repeals my embargo of counterparty
  'defend_province',                                   // BL-1504 -- unit subject defends province (a province id); no province clears the order
  'hire_ship',                                         // BL-1430 -- raise a ship of sea row unit_type at the actor's own port on tile
  'assign_sea_mission',                                // BL-1430 -- give ship subject mission order (0 none, 1 patrol, 2 escort, 3 raid, 4 blockade) over provinces (1-8 sea provinces; none for order 0)
  'set_ship_design',                                   // BL-1527 -- the seat's nation fits ship kit item unit_type into slot recipe (0 hull, 1 armament, 2 sensors) of ship class order
  'refit_ship',                                        // BL-1527 -- ship subject, at its home port with no mission, refits to its class's live design
  'embark_unit',                                       // BL-1531 -- land unit subject boards transport order lying at its port's mouth
  'land_units',                                        // BL-1531 -- transport subject lands everyone aboard beside coast tile tile; no tile recalls it home
  'stock_missiles',                                    // BL-1431 -- buy unit_type missiles of kind order into the actor's magazine
  'stock_interceptors',                                // BL-1431 -- buy unit_type interceptors into air defence unit subject's stock
  'fire_missile',                                      // BL-1431 -- launcher subject fires unit_type missiles of kind order at province, or building counterparty
  'queue_space_research', 'unqueue_space_research',    // BL-1613 -- the seat's nation's Early Space tail; order = Early Space node index
  'request_join_war',                                  // BL-1706 -- ask to join the war of leaders counterparty and subject on counterparty's side, goals = provinces (1-3)
  'accept_join',                                       // BL-1706 -- a war leader accepts counterparty's pending request to join its side
  'refuse_join',                                       // BL-1706 -- a war leader refuses counterparty's pending request to join its side
  'capitulate',                                        // BL-1706 -- capitulate in the war fought against counterparty
];

// BL-1631: each tree's `node_count`, read from its generated header at start-up so the
// range can never drift from the store again (a literal 160 refused valid orders
// 160..193 once the Digitisation tree grew). The header is generated from
// docs/economy/tech/<tree>.json; an unreadable header is a start-up error, not a guess.
function tree_node_count(header) {
  const p = require('path').join(__dirname, '..', '..', 'src', 'world', header);
  const m = require('fs').readFileSync(p, 'utf8').match(/inline constexpr int node_count\s*=\s*(\d+);/);
  if (!m) throw new Error(`${header}: no node_count`);
  return Number(m[1]);
}
// io::dg::node_count: the research verbs' `order` range.
const RESEARCH_NODE_COUNT = tree_node_count('digitisation_tree_data.hpp');
// io::es::node_count: the Early Space verbs' `order` range.
const EARLY_SPACE_NODE_COUNT = tree_node_count('early_space_tree_data.hpp');

// ---------------------------------------------------------------------------
// The ProjectIo --serve child process
// ---------------------------------------------------------------------------

// BL-387: the session actor. `--serve` itself refuses to act as a corp the
// session is not, but this server closes the hole one layer earlier: a write
// NEVER forwards a caller-supplied corp — whatever `corp` a tool call names,
// the COMMAND line carries the pinned actor. `node server.js --as <id|any>`
// forwards to the child; `--as any` (the research opt-in, for bot-vs-bot
// corpus generation) restores caller-corp pass-through. With no `--as`, the
// child defaults to the player corp and the actor is resolved from CORPS.
const asIdx = process.argv.indexOf('--as');
const AS_ARG = asIdx !== -1 && process.argv[asIdx + 1] ? process.argv[asIdx + 1] : null;

let actorId = null; // lazily resolved when AS_ARG names no explicit actor

/// The corp id every write is issued as, or null under `--as any` (caller
/// corp passes through untouched).
async function sessionActor() {
  if (AS_ARG === 'any') return null;
  if (AS_ARG !== null) return Number(AS_ARG);
  if (actorId === null) {
    const lines = await sendRequest('CORPS');
    const corps = lines.filter((l) => l.startsWith('{')).map((l) => JSON.parse(l));
    const p = corps.find((c) => c.is_player);
    if (!p) throw new Error('no player corp on the seam to pin as the session actor');
    actorId = p.id;
  }
  return actorId;
}

let child = null;
let childRl = null;
let sock = null;    // --attach transport (BL-412): a loopback TCP connection
let sockRl = null;  // to a rendered app hosting the seam, instead of a child.
let pending = null; // {resolve, reject, lines: string[], multi, expect} for the in-flight request

function onResponseLine(line) {
  if (line.startsWith('[Lua]')) return; // world-build startup banner, not a response
  if (!pending) return;
  pending.lines.push(line);
  // Multi-line ops (BLACKBOARD / CORPS / BODIES) stream rows then END, and
  // since BL-397 a refused BLACKBOARD is `ERR ... END` — so END alone is
  // their terminator. Resolving on the ERR line (the old rule) would leave
  // the trailing END to be read as the NEXT request's response. Every other
  // op answers exactly one line — except an attach-mode command+tick pair,
  // whose `expect` is 2 (RESULT then OK).
  if (pending.multi ? line === 'END' : pending.lines.length >= pending.expect) {
    const p = pending;
    pending = null;
    p.resolve(p.lines);
  }
}

function ensureTransport() {
  if (ATTACH_PORT) {
    if (sock) return;
    sock = net.createConnection({ host: '127.0.0.1', port: ATTACH_PORT });
    sock.on('error', (e) => {
      const p = pending;
      pending = null;
      if (p) p.reject(new Error(`live seam connection failed: ${e.message}`));
    });
    sock.on('close', () => { sock = null; sockRl = null; });
    sockRl = readline.createInterface({ input: sock });
    sockRl.on('line', onResponseLine);
    return;
  }
  if (child) return;
  child = spawn(resolveExe(),
                ['--serve', '--ticks', '12', ...(AS_ARG ? ['--as', AS_ARG] : [])],
                { cwd: ROOT });
  childRl = readline.createInterface({ input: child.stdout });
  child.on('exit', () => { child = null; childRl = null; });
  childRl.on('line', onResponseLine);
}

const MULTI_LINE_OPS = /^(BLACKBOARD|CORPS|BODIES)\b/;

/// Send one request (or an embedded-newline batch of them) to the seam;
/// resolve with the response lines (terminator included). `expect` is how
/// many single-line responses complete the request (default 1); multi-line
/// ops resolve on END regardless.
function sendRequest(line, expect = 1) {
  ensureTransport();
  return new Promise((resolve, reject) => {
    if (pending) { reject(new Error('a request is already in flight')); return; }
    pending = { resolve, reject, lines: [], multi: MULTI_LINE_OPS.test(line), expect };
    (ATTACH_PORT ? sock : child.stdin).write(line + '\n');
  });
}

function kv(obj) {
  return Object.entries(obj)
    .filter(([, v]) => v !== undefined && v !== null)
    .map(([k, v]) => `${k}=${v}`)
    .join(' ');
}

// ---------------------------------------------------------------------------
// Tools
// ---------------------------------------------------------------------------

const TOOLS = [
  {
    name: 'get_blackboard',
    description: 'Read a corporation\'s visibility-honest blackboard (BL-206): every fact it '
      + 'is entitled to know, pushed in full rather than requiring follow-up queries.',
    inputSchema: {
      type: 'object',
      properties: {
        corp: { type: 'integer', description: 'Corporation entity id.' },
        ticks: { type: 'integer', description: 'Tick to read at (defaults to the server\'s current tick).' },
      },
      required: ['corp'],
    },
  },
  {
    name: 'issue_command',
    description: 'Apply one corp_command through the player-grade validation seam '
      + '(src/world/corp_command.hpp — no bypass). Returns the typed result: applied, or one '
      + 'of the rejected_* reasons.',
    inputSchema: {
      type: 'object',
      properties: {
        corp: { type: 'integer', description: 'Acting corporation entity id. Pinned to the session actor (BL-387): unless the server was started with --as any, this is overridden by the actor and cannot name another corp.' },
        verb: { type: 'string', enum: VERBS },
        subject: { type: 'integer', description: 'Building (demolish/set_recipe/set_workforce/idle/resume/set_workforce_auto), or body (place_sell_order / request_quote) entity id. The unit for march_unit / halt_unit / disband_unit / refit_unit / assign_front.' },
        tile: { type: 'integer', description: 'Target tile entity id (build / place_road / hire_unit muster tile). march_unit: the destination tile, where the march ends (2026-10-27). withdraw_from_battle: the defended tile of the battle. assign_front / set_front_order: names the actor\'s front by its key or any tile of its span (BL-1427); assign_front with 0 unassigns.' },
        type: { type: 'integer', description: 'building_type (build only): 0 none, 1 extraction_site, 2 processing_facility, 3 port, 4 launchpad, 5 inland_logistics_hub, 6 military_base, 7 research_institute, 8 schooling, 9 university, 10 planetary_marketplace, 11 railway_station (BL-1255: state industry only — with nation, by the seat).' },
        target: { type: 'integer', description: 'resource_type index — the extracted good (build), the good offered (place_sell_order), the good sought (request_quote) or the cargo (dispatch_convoy). See docs/economy/RESOURCES.md.' },
        recipe: { type: 'integer', description: 'Recipe id (set_recipe, and build seed). set_unit_design: the 0-based kit slot of the class (BL-1434).' },
        workforce: { type: 'integer', description: 'set_workforce value, 0-200 internal (shown as value/2 %; 200 = full employment). A rival-only verb: refused for the player corporation (BL-1322).' },
        road_tier: { type: 'integer', description: 'place_road tier, 1-3.' },
        // Everything below was missing, which is why six of the fifteen verbs
        // could not be issued at all: the dispatch forwards args generically, so
        // an argument absent from THIS schema is an argument the model is never
        // told exists and never sends.
        unit_type: { type: 'integer', description: 'hire_ship: index into the sea roster (0 submarine, 1 destroyer, 2 capital ship, 3 transport). hire_unit: index into unit_roster_table() (BL-324). set_unit_obsolete: the row to mark. refit_unit: the newer row to refit subject (a unit) to, or its own row when its design is stale (a design refit, BL-1434). set_unit_design: the kit catalogue id to fit (BL-1434).' },
        quantity: { type: 'number', description: 'set_logistics_shares: the state share of the nation Logistic Points (0..1; with the champion share, at most 1 — other firms get the rest). place_sell_order: max units offered per tick (> 0). request_quote: units sought. dispatch_convoy: units of cargo to haul (> 0, and no more than the source pool holds).' },
        floor_price: { type: 'number', description: 'place_sell_order: minimum unit price (>= 0; 0 means accept the market price). set_logistics_shares: the champion share of the nation Logistic Points (0..1).' },
        order: { type: 'integer', description: 'assign_sea_mission: the mission (0 none, 1 patrol, 2 escort, 3 raid, 4 blockade), subject being the ship. remove_sell_order: the sell_order id to erase. accept_quote / cancel_contract: the procurement quote / contract id. hold_convoy: the convoy id to stop or release — TRANSIENT, valid only while that convoy is in flight (a handful of ticks). accept_offer / abandon_contract: the mercenary offer / contract id (BL-573). queue_research: the Digitisation node index (0..159). unqueue_research: the queued node to take off with every queued entry that needs it, or -1 / omitted for the last entry (BL-1276). set_logistics_shares: 0 sets the shares, 1 clears the rule back to the mechanical default (BL-1309). set_tax_tier: the tax tier, 1..5 (I..V) (BL-1335). set_front_order: 0 hold, 1 push (push only toward a neighbour the actor is hostile to; BL-1427). set_unit_design: the land class (0 infantry, 1 motorised, 2 mechanised, 3 armour, 4 light armour, 5 artillery, 6 air defence; BL-1434). set_embargo: 1 enacts the embargo of counterparty, 0 repeals it (BL-1418). queue_space_research / unqueue_space_research: the Early Space node index (0..53; BL-1613).' },
        counterparty: { type: 'integer', description: 'request_quote: the supplier corporation being asked (BL-350). dispatch_convoy: the DESTINATION market entity (BL-452; `subject` is the source market). Stance verbs (declare_hostile / offer_friendship / accept_friendship / return_to_neutral): the other corporation (BL-448). withdraw_from_battle: the opposing corp, null for first-in-sorted-order (BL-467). accept_offer: the client NATION (BL-573 — the one verb whose counterparty is not a corp). set_embargo: the nation embargoed (BL-1418).' },
        province: { type: 'integer', description: 'defend_province (BL-1504): the province id subject defends; omit to clear the order. Its id is a province id, not an entity id. march_unit and withdraw_from_battle name a tile (`tile`) instead: a march naming only a province names no tile and is refused.' },
        provinces: { type: 'array', items: { type: 'integer' }, maxItems: 8, description: 'assign_sea_mission: the 1-8 sea province ids of the zone, each within the class range by water of an own port; omit for mission none. assign_air_mission (BL-1449): the 1-8 province ids the wing flies over, any order; omit for mission none (order 0). declare_war / answer_war (BL-1459): the 1-3 goal provinces. offer_peace / impose_peace (BL-1428): the 1-3 ceded provinces of a cession (none for white peace). Each must be in straight-line range of the wing\'s airbase; a strategic mission only over provinces held by a nation the actor is hostile to.' },
        nation: { type: 'integer', description: "BL-1296 state industry: the NATION whose state buildings this command acts on, paid from its treasury. Omit (0) for the corporation's own book. Must be the acting corporation's own home nation, and that corporation its champion; only build (a processing_facility on a strategic recipe, on the nation's own ground; or, by the seat only, a railway_station on a city tile touching track), lay_track (the seat only: one tile of rail track at tile), set_logistics_shares (the seat only), set_tax_tier (the seat only: order = the tier, 1..5), demolish, set_recipe, set_workforce, set_workforce_auto, idle and resume are legal. The champion's blackboard lists its nation's state buildings (state_building_* facts) and treasury." },
        // NB no `units` arg: agent_protocol.cpp parses no such key, so
        // accept_offer's unit commitment cannot cross the wire yet — the verb
        // is listed (index-is-value demands it) but a wire accept_offer will
        // be refused by the seam's own validation. Recorded 2026-08-25 with
        // the NR-639 fix; adding the key is agent_protocol work, not schema work.
      },
      required: ['corp', 'verb'],
    },
  },
  {
    name: 'list_corps',
    description: 'List every corporation on the seam — entity id, generated name, is_player, '
      + 'home nation. The answer to an agent\'s first question ("who am I?"); ids feed '
      + 'get_blackboard and issue_command.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'list_bodies',
    description: 'List every body — entity id, name, and the survey phase the player sees (hidden / '
      + 'scanning / surveyed) with its region progress. The sibling of list_corps, and needed '
      + 'for the same reason: place_sell_order and request_quote take a BODY id as their '
      + 'subject, and the blackboard keys its market facts by MARKET id, so nothing else here '
      + 'yields one. NOTE: on a hidden body regions_total is 0 meaning NOT YET MAPPED, not '
      + '"nothing to survey". The survey verb is retired (refused): a body is mapped from orbit.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'advance_tick',
    description: 'Advance the running world by one tick (dispatch/advance convoys -> '
      + 'run_economy_step -> clear_markets -> apply_budget -> credit convoys), the same '
      + 'sequence the interactive app runs.',
    inputSchema: { type: 'object', properties: {} },
  },
  {
    name: 'lookup_action',
    description: 'Fetch one or more full entries from the action dictionary (BL-270) by exact '
      + 'id, family (gameplay|canvas|lens|ledger|chrome), or keyword — the `reason_to_select` '
      + 'field is the design-intent prior for choosing between controls.',
    inputSchema: {
      type: 'object',
      properties: { query: { type: 'string' } },
      required: ['query'],
    },
  },
  {
    name: 'list_actions',
    description: 'The compact [id, surface] index of every control in the game '
      + '(ACTIONS_INDEX.json) — hold this in context, fetch full entries with lookup_action.',
    inputSchema: { type: 'object', properties: {} },
  },
];

async function callTool(name, args) {
  if (name === 'get_blackboard') {
    const lines = await sendRequest(`BLACKBOARD ${kv({ corp: args.corp, ticks: args.ticks })}`);
    // BL-397: the child refuses a non-actor read (`ERR ... END`) rather than
    // serving rival state — surface that as an error, not an empty fact list.
    const err = lines.find((l) => l.startsWith('ERR '));
    if (err) throw new Error(`blackboard read refused: ${err.slice(4)}`);
    const facts = lines.filter((l) => l !== 'END').map((l) => JSON.parse(l));
    return { facts };
  }
  if (name === 'issue_command') {
    const verbIdx = VERBS.indexOf(args.verb);
    if (verbIdx === -1) throw new Error(`unknown verb '${args.verb}' — expected one of ${VERBS.join(', ')}`);
    // BL-387: writes carry the pinned session actor, not the caller's corp.
    const actor = await sessionActor();
    const wire = { ...args, verb: verbIdx };
    // BL-1449: the provinces list goes on the wire as one comma-separated token; a
    // malformed list is refused HERE, whole (the child refuses it again).
    if (args.provinces !== undefined) {
      const ps = args.provinces;
      if (!Array.isArray(ps) || ps.length > 8 || !ps.every((p) => Number.isInteger(p) && p >= 0 && p < 4294967295))
        throw new Error(`provinces must be at most 8 province ids (non-negative integers), got ${JSON.stringify(ps)}`);
      if (ps.length > 0) wire.provinces = ps.join(','); else delete wire.provinces;
    }
    if (actor !== null) wire.corp = actor;
    // BL-1276: the research verbs name a Digitisation node by index in `order`
    // (0..RESEARCH_NODE_COUNT-1). unqueue_research also takes -1 = "the last
    // entry", sent on the wire as uint32 max (the seam's sentinel). Anything
    // else is refused HERE, whole, before the child sees it.
    if (args.verb === 'queue_research' || args.verb === 'unqueue_research') {
      const o = args.order;
      const lastOk = args.verb === 'unqueue_research';
      if (lastOk && (o === undefined || o === -1)) wire.order = 4294967295;
      else if (!Number.isInteger(o) || o < 0 || o >= RESEARCH_NODE_COUNT)
        throw new Error(`${args.verb}: order must be a node index 0..${RESEARCH_NODE_COUNT - 1}` +
                        (lastOk ? ' or -1 (the last entry)' : '') + `, got ${o}`);
    }
    // BL-1613: the Early Space verbs name an Early Space node by index in `order`
    // (0..EARLY_SPACE_NODE_COUNT-1); no "last entry" form (unqueue_research's
    // -1 already drops the last entry of the whole queue). Refused HERE, whole.
    if (args.verb === 'queue_space_research' || args.verb === 'unqueue_space_research') {
      const o = args.order;
      if (!Number.isInteger(o) || o < 0 || o >= EARLY_SPACE_NODE_COUNT)
        throw new Error(`${args.verb}: order must be an Early Space node index 0..${EARLY_SPACE_NODE_COUNT - 1}, got ${o}`);
    }
    // BL-412: a live (attached) session's clock is agent-gated and a COMMAND
    // resolves only at a tick boundary — so under --attach the command rides
    // its own TICK release, answering RESULT then OK as one exchange. The
    // spawned headless child applies commands immediately; no TICK needed.
    const lines = ATTACH_PORT
      ? await sendRequest(`COMMAND ${kv(wire)}\nTICK`, 2)
      : await sendRequest(`COMMAND ${kv(wire)}`);
    const resultLine = lines.find((l) => l.startsWith('RESULT '));
    const m = /result=(\S+) building=(-?\d+)/.exec(resultLine || '');
    return { result: m ? m[1] : 'unknown', building: m ? Number(m[2]) : -1 };
  }
  if (name === 'list_corps') {
    const lines = await sendRequest('CORPS');
    const corps = lines.filter((l) => l !== 'END').map((l) => JSON.parse(l));
    return { corps };
  }
  if (name === 'list_bodies') {
    const lines = await sendRequest('BODIES');
    const bodies = lines.filter((l) => l !== 'END').map((l) => JSON.parse(l));
    return { bodies };
  }
  if (name === 'advance_tick') {
    const lines = await sendRequest('TICK');
    const m = /tick=(\d+)/.exec(lines[0] || '');
    return { tick: m ? Number(m[1]) : null };
  }
  if (name === 'lookup_action') {
    const out = execFileSync('node', [ACTIONS_QUERY, args.query], { cwd: ROOT, encoding: 'utf8' });
    return JSON.parse(out);
  }
  if (name === 'list_actions') {
    const out = execFileSync('node', [ACTIONS_QUERY, '--index'], { cwd: ROOT, encoding: 'utf8' });
    return JSON.parse(out);
  }
  throw new Error(`unknown tool '${name}'`);
}

// ---------------------------------------------------------------------------
// Resources — the blackboard leg, addressed by URI template
// ---------------------------------------------------------------------------

const RESOURCE_TEMPLATE = { uriTemplate: 'blackboard://{corp}', name: 'corp_blackboard', description: TOOLS[0].description, mimeType: 'application/json' };

async function readResource(uri) {
  const m = /^blackboard:\/\/(\d+)$/.exec(uri);
  if (!m) throw new Error(`unrecognised resource uri '${uri}' — expected blackboard://<corp>`);
  const result = await callTool('get_blackboard', { corp: Number(m[1]) });
  return { contents: [{ uri, mimeType: 'application/json', text: JSON.stringify(result) }] };
}

// ---------------------------------------------------------------------------
// MCP JSON-RPC 2.0 over this process's own stdio
// ---------------------------------------------------------------------------

const rl = readline.createInterface({ input: process.stdin });

function send(msg) {
  process.stdout.write(JSON.stringify(msg) + '\n');
}

function reply(id, result) {
  send({ jsonrpc: '2.0', id, result });
}

function replyError(id, code, message) {
  send({ jsonrpc: '2.0', id, error: { code, message } });
}

rl.on('line', async (raw) => {
  let req;
  try { req = JSON.parse(raw); } catch { return; }
  const { id, method, params } = req;

  try {
    if (method === 'initialize') {
      reply(id, {
        protocolVersion: '2024-11-05',
        capabilities: { tools: {}, resources: {} },
        serverInfo: { name: 'io-mcp-server', version: '0.1.0' },
      });
    } else if (method === 'tools/list') {
      reply(id, { tools: TOOLS });
    } else if (method === 'tools/call') {
      const result = await callTool(params.name, params.arguments || {});
      reply(id, { content: [{ type: 'text', text: JSON.stringify(result) }] });
    } else if (method === 'resources/templates/list') {
      reply(id, { resourceTemplates: [RESOURCE_TEMPLATE] });
    } else if (method === 'resources/read') {
      reply(id, await readResource(params.uri));
    } else if (method === 'shutdown') {
      if (child) { child.stdin.write('SHUTDOWN\n'); }
      if (sock) { sock.write('SHUTDOWN\n'); } // detaches the agent; the app keeps running
      reply(id, {});
    } else if (id !== undefined) {
      replyError(id, -32601, `method not found: ${method}`);
    }
    // notifications (no id) with unhandled methods are silently ignored.
  } catch (e) {
    if (id !== undefined) replyError(id, -32000, e.message);
  }
});

process.on('exit', () => {
  if (child) child.kill();
  if (sock) sock.destroy(); // just this agent's connection — never the app
});
