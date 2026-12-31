#!/usr/bin/env node
// gen_tech_tree_table.js — render an age's tech-tree store into the C++ table the sim reads.
//
//   node tools/session/gen_tech_tree_table.js [age] [--check]   (age: digitisation (default) | early_space)
//
// Reads docs/economy/tech/digitisation_tree.json (canonical for every node; RESEARCH.md owns the
// grammar, DIGITISATION_TREE.md the prose) and writes src/world/digitisation_tree_data.hpp:
// namespace io::dg, one `node` per store node IN STORE ORDER (the index is the node's identity in
// the sim and on the save seam — reordering the store re-points every saved held set, so the
// store is append-only once a save carries it; a removal or reorder bumps world_save_version
// and refuses older game saves, as the BL-1712 trim did at v99). Requirement groups become index lists (AND over
// groups, any member satisfies a group), `excludes` an index or -1.
// Each node's machine `effects` (BL-1274) become a slice of the flat
// `effects` table, in node order then store order; a list-valued scope expands to one row per member
// (one row matches a given target at most once, so the expansion never double-applies). A quest's
// `deed_effect` becomes `deed_waits_on` while it is declared unread, and rows of `deeds` once it is read.
//
// Deterministic: the output is a pure function of the store bytes — no timestamp, no host path.
// --check writes nothing and exits 1 when the checked-in header is stale. Run it beside
// tools/session/tech_tree_store.js (which renders the doc tables from the same store).
// BL-1607: `early_space` renders docs/economy/tech/early_space_tree.json into
// src/world/early_space_tree_data.hpp, namespace io::es, the same shape as io::dg.
'use strict';
const fs = require('fs');
const path = require('path');

const argv = process.argv.slice(2);
const checkOnly = argv.includes('--check');
const age = (argv.find(a => !a.startsWith('--')) || 'digitisation').toLowerCase();
const AGES = {
  digitisation: { ns: 'dg', title: 'Digitisation' },
  early_space:  { ns: 'es', title: 'Early Space' },
};
if (!AGES[age]) { console.error(`unknown age ${age}; one of ${Object.keys(AGES).join(', ')}`); process.exit(1); }
const { ns, title } = AGES[age];
const root = path.resolve(__dirname, '..', '..');
const storePath = path.join(root, 'docs', 'economy', 'tech', `${age}_tree.json`);
const outName = `${age}_tree_data.hpp`;
const outPath = path.join(root, 'src', 'world', outName);

const store = JSON.parse(fs.readFileSync(storePath, 'utf8'));
const nodes = store.nodes;
const index = new Map(nodes.map((n, i) => [n.id, i]));
if (index.size !== nodes.length) { console.error('duplicate node ids in the store'); process.exit(1); }

const TIER = { travel: 'travel', minor: 'minor', major: 'major', quest: 'quest' };
let maxGroups = 1, maxMembers = 1;
for (const n of nodes) {
  if (!TIER[n.tier]) { console.error(`${n.id}: unknown tier ${n.tier}`); process.exit(1); }
  maxGroups = Math.max(maxGroups, n.requires.length);
  for (const g of n.requires) maxMembers = Math.max(maxMembers, g.length);
  for (const g of n.requires) for (const r of g)
    if (!index.has(r)) { console.error(`${n.id}: requires unknown ${r}`); process.exit(1); }
  if (n.excludes && !index.has(n.excludes)) { console.error(`${n.id}: excludes unknown ${n.excludes}`); process.exit(1); }
  if (!Array.isArray(n.effects) || !n.effects.length) { console.error(`${n.id}: no effects (run tech_tree_store.js --check)`); process.exit(1); }
}

// The flat effect table (BL-1274). Field validation is tech_tree_store.js --check's; this only shapes.
const KINDS = { modifier: 1, unlock_recipe: 1, unlock_structure: 1, mechanic: 1, unread: 1, unlock_kit: 1 };
const OPS = { multiply: 1, add: 1 };
const flt = v => { const s = String(v); return (/[.e]/.test(s) ? s : s + '.0') + 'f'; };
const effects = [];
const effectRange = [];
nodes.forEach((n, i) => {
  const begin = effects.length;
  for (const e of n.effects) {
    if (!KINDS[e.kind]) { console.error(`${n.id}: unknown effect kind ${e.kind}`); process.exit(1); }
    // BL-1436: an unlock_kit becomes one row per catalogue item, the item id its target.
    const scopes = e.kind === 'modifier' ? (Array.isArray(e.scope) ? e.scope : [e.scope])
                 : e.kind === 'unlock_kit' ? e.items : [''];
    for (const sc of scopes) {
      if (e.kind === 'modifier' && !OPS[e.op]) { console.error(`${n.id}: unknown op ${e.op}`); process.exit(1); }
      effects.push({ node: i, kind: e.kind, subject: e.subject || '', scope: e.kind === 'unlock_kit' ? '' : (sc || ''),
        op: e.kind === 'modifier' ? e.op : 'multiply', value: e.kind === 'modifier' ? e.value : 1,
        target: e.kind === 'unlock_kit' ? sc : (e.recipe || e.structure || e.key || ''),
        what: e.what || '', waits_on: e.waits_on || '' });
    }
  }
  effectRange.push([begin, effects.length]);
});

// A C string literal in plain ASCII: every non-ASCII byte of the UTF-8 encoding is written as a
// three-digit octal escape (octal never swallows a following character, unlike \x), so the header
// compiles identically under any source charset and the string holds the store's UTF-8 bytes.
const cstr = s => {
  let o = '"';
  for (const b of Buffer.from(String(s), 'utf8')) {
    if (b === 0x5c) o += '\\\\';
    else if (b === 0x22) o += '\\"';
    else if (b >= 0x20 && b < 0x7f) o += String.fromCharCode(b);
    else o += '\\' + b.toString(8).padStart(3, '0');
  }
  return o + '"';
};
const lines = [];
lines.push('#pragma once');
lines.push('');
lines.push(`// GENERATED by tools/session/gen_tech_tree_table.js from docs/economy/tech/${age}_tree.json.`);
lines.push('// DO NOT EDIT - edit the store, re-run the generator (and tools/session/tech_tree_store.js for');
lines.push('// the doc tables). The grammar is docs/economy/RESEARCH.md, section "The shape of an age\'s tree".');
lines.push('//');
lines.push('// A node\'s INDEX in `nodes` is its identity in the sim and on the save seam (a nation\'s held');
lines.push('// set is a bitset over these indices), so the store is append-only once a save carries it;');
lines.push('// a removal or reorder bumps world_save_version and refuses older game saves (BL-1712, v99).');
lines.push('');
lines.push('#include <array>');
lines.push('#include <cstdint>');
lines.push('#include <string_view>');
lines.push('');
lines.push(`namespace io::${ns} {`);
lines.push('');
lines.push('enum class tier : std::uint8_t { travel = 0, minor = 1, major = 2, quest = 3 };');
lines.push('');
lines.push('/// What a node\'s effect does (docs/economy/RESEARCH.md, section "Effects no system reads yet").');
lines.push('/// Whether code READS a row is nation_tech.cpp\'s declaration (`classify_effect`), not this table\'s.');
lines.push('/// `unlock_kit` (BL-1436): one row per kit item a node opens, the catalogue item id in `target`;');
lines.push('/// the kit catalogue (unit_designs.cpp) is the read path, this row its display.');
lines.push('enum class effect_kind : std::uint8_t { modifier = 0, unlock_recipe = 1, unlock_structure = 2, mechanic = 3, unread = 4, unlock_kit = 5 };');
lines.push('enum class effect_op : std::uint8_t { multiply = 0, add = 1 };');
lines.push('');
lines.push(`inline constexpr int node_count        = ${nodes.length};`);
lines.push(`inline constexpr int max_groups        = ${maxGroups}; ///< Most requirement groups any node has.`);
lines.push(`inline constexpr int max_group_members = ${maxMembers}; ///< Most members any one group has.`);
lines.push(`inline constexpr int effect_count      = ${effects.length}; ///< Rows in \`effects\` (a list scope is one row per member).`);
lines.push('');
lines.push(`/// One node of the ${title} tree.` + ' `groups[g][m]` is a node index, -1 past the group\'s end;');
lines.push('/// a node is open when every one of its `group_count` groups has at least one held member.');
lines.push('struct node');
lines.push('{');
lines.push('    const char*  id;          ///< Store id, e.g. "DG-PR-EX-A". The key `condition_subject::research` names.');
lines.push('    const char*  name;');
lines.push('    tier         t;');
lines.push('    std::uint8_t ring;        ///< 1..4, inside out.');
lines.push('    std::uint8_t cost_units;  ///< The tier base; RP cost = cost_units x the RP unit.');
lines.push('    std::uint8_t group_count; ///< Requirement groups in use (0 = a root).');
lines.push('    std::array<std::array<std::int16_t, max_group_members>, max_groups> groups;');
lines.push('    std::int16_t excludes;    ///< The pick-one pair sibling\'s index, or -1.');
lines.push('    bool         is_quest;');
lines.push('    bool         is_placeholder;');
lines.push('    bool         is_root;     ///< No requirements: a branch\'s first travel node.');
lines.push('    bool         is_mastery;');
lines.push('    bool         is_joint;');
lines.push('    const char*  branch;      ///< "PR-EX" etc.; "" for a joint.');
lines.push('    const char*  placeholder; ///< The system a placeholder holds the place of; "" otherwise.');
lines.push('    const char*  deed;        ///< A quest\'s deed prose; "" otherwise.');
lines.push('    const char*  advantage;   ///< The player-facing prose; `effects` is its machine form.');
lines.push('    std::uint16_t effect_begin; ///< This node\'s rows in `effects`: [effect_begin, effect_end).');
lines.push('    std::uint16_t effect_end;');
lines.push('    const char*  deed_waits_on; ///< A quest whose deed is declared unread: the system it waits on. "" otherwise.');
lines.push('};');
lines.push('');
lines.push('/// One machine effect of one node. A modifier moves `subject` (a modifier_subject key) where its');
lines.push('/// `scope` matches: "all", "resource:<good>", "group:<recipe group>", "recipe:<recipe>",');
lines.push('/// "building:<type>", "site:<named extraction site>". An unlock names its recipe or structure in');
lines.push('/// `target`; a mechanic its key. `unread` names the system it waits on.');
lines.push('struct effect');
lines.push('{');
lines.push('    std::int16_t node;');
lines.push('    effect_kind  kind;');
lines.push('    const char*  subject;');
lines.push('    const char*  scope;');
lines.push('    effect_op    op;');
lines.push('    float        value;');
lines.push('    const char*  target;');
lines.push('    const char*  what;');
lines.push('    const char*  waits_on;');
lines.push('};');
lines.push('');
lines.push('inline constexpr std::array<node, node_count> nodes = {{');
nodes.forEach((n, i) => {
  const groups = [];
  for (let g = 0; g < maxGroups; ++g) {
    const members = [];
    for (let m = 0; m < maxMembers; ++m) {
      const id = n.requires[g] && n.requires[g][m];
      members.push(id ? index.get(id) : -1);
    }
    groups.push('{' + members.join(', ') + '}');
  }
  const ex = n.excludes ? index.get(n.excludes) : -1;
  lines.push(`    /* ${String(i).padStart(3)} */ {${cstr(n.id)}, ${cstr(n.name)}, tier::${n.tier}, ${n.ring}, ${n.cost_units}, ` +
    `${n.requires.length}, {{${groups.join(', ')}}}, ${ex}, ${n.tier === 'quest'}, ${!!n.placeholder}, ` +
    `${n.requires.length === 0}, ${!!n.mastery}, ${!!n.joint}, ${cstr(n.branch || '')}, ` +
    `${cstr(n.placeholder || '')}, ${cstr(n.deed || '')}, ${cstr(n.advantage || '')}, ` +
    `${effectRange[i][0]}, ${effectRange[i][1]}, ` +
    `${cstr(n.deed_effect && n.deed_effect.kind === 'unread' ? n.deed_effect.waits_on : '')}},`);
});
lines.push('}};');
lines.push('');
lines.push('inline constexpr std::array<effect, effect_count> effects = {{');
effects.forEach((e, k) => {
  lines.push(`    /* ${String(k).padStart(3)} */ {${e.node}, effect_kind::${e.kind}, ${cstr(e.subject)}, ${cstr(e.scope)}, ` +
    `effect_op::${e.op}, ${flt(e.value)}, ${cstr(e.target)}, ${cstr(e.what)}, ${cstr(e.waits_on)}},`);
});
lines.push('}};');
lines.push('');
// BL-1276 (the research panel): the trees' and branches' display names and each quest's
// next-age key. ADDITIVE, in arrays of their own beside `nodes` rather than as `node` fields, so
// a generator change that grows `node` (the effect pass) merges without touching these lines.
const branchRows = [];
for (const t of store.trees) for (const b of t.branches) branchRows.push({ t, b });
lines.push('/// One branch of the ring, in store order (tree by tree, Production / Network / State). The');
lines.push('/// research panel labels and its angular layout read this; nothing in the sim does.');
lines.push('struct branch_info');
lines.push('{');
lines.push('    const char* key;       ///< "PR-EX" etc.; what `node::branch` names.');
lines.push('    const char* name;      ///< "Extraction".');
lines.push('    const char* tree;      ///< "PR".');
lines.push('    const char* tree_name; ///< "Production".');
lines.push('};');
lines.push('');
lines.push(`inline constexpr int branch_count = ${branchRows.length};`);
lines.push('inline constexpr std::array<branch_info, branch_count> branches = {{');
for (const { t, b } of branchRows)
  lines.push(`    {${cstr(b.key)}, ${cstr(b.name)}, ${cstr(t.key)}, ${cstr(t.name)}},`);
lines.push('}};');
lines.push('');
lines.push('/// The branch of the NEXT age tree a quest keys (RESEARCH.md, Quests key the next age), by');
lines.push('/// node index; "" for every node that is not a quest.');
lines.push('inline constexpr std::array<const char*, node_count> keys_next_branch = {{');
nodes.forEach((n, i) => lines.push(`    /* ${String(i).padStart(3)} */ ${cstr(n.keys_next_branch || '')},`));
lines.push('}};');
lines.push('');
// BL-1968: the deeds a reader exists for, a row a way.
const deedRows = [];
nodes.forEach((n, i) => { if (n.deed_effect && n.deed_effect.kind === 'any') for (const w of n.deed_effect.ways) deedRows.push({ i, w }); });
if (deedRows.length) {
  lines.push('/// One way quest `node`\'s deed is met; any one of its rows met is the deed met. `months` above 0:');
  lines.push('/// `count` of `measure` held that many months in a row. 0: `measure` is a mark, a thing done once.');
  lines.push('/// The measures are nation_deeds.cpp\'s.');
  lines.push('struct deed');
  lines.push('{');
  lines.push('    std::int16_t node;');
  lines.push('    const char*  measure;');
  lines.push('    int          count;');
  lines.push('    int          months;');
  lines.push('};');
  lines.push('');
  lines.push(`inline constexpr std::array<deed, ${deedRows.length}> deeds = {{`);
  for (const { i, w } of deedRows) lines.push(`    {${i}, ${cstr(w.measure)}, ${w.count || 0}, ${w.months || 0}},`);
  lines.push('}};');
  lines.push('');
}
lines.push(`/// The index of the node with store id @p id, or -1. Linear over ${nodes.length} nodes: a lookup, not a hot path.`);
lines.push('constexpr int find_node(std::string_view id)');
lines.push('{');
lines.push('    for (int i = 0; i < node_count; ++i)');
lines.push('        if (id == nodes[static_cast<std::size_t>(i)].id)');
lines.push('            return i;');
lines.push('    return -1;');
lines.push('}');
lines.push('');
lines.push(`} // namespace io::${ns}`);
lines.push('');
const out = lines.join('\n');

const current = fs.existsSync(outPath) ? fs.readFileSync(outPath, 'utf8').replace(/\r\n/g, '\n') : '';
if (checkOnly) {
  if (current !== out) { console.error(`${outName} is STALE — run node tools/session/gen_tech_tree_table.js ${age}`); process.exit(1); }
  console.log(`${outName} is current (${nodes.length} nodes).`);
  process.exit(0);
}
if (current === out) { console.log(`unchanged: ${path.relative(root, outPath)} (${nodes.length} nodes)`); process.exit(0); }
fs.writeFileSync(outPath, out);
console.log(`wrote ${path.relative(root, outPath)} (${nodes.length} nodes, ${effects.length} effect rows, ${maxGroups} groups x ${maxMembers} members max)`);
