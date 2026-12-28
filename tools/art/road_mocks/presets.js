// BL-1957, the second ruling (Ben, 2026-12-22): road presets on every roaded tile, a drawing per
// tier; a river layer per set over the 13 layouts, under the road, bridged; settlements as assets
// sized by scale, drawn once per road layout, their streets running on from the roads.
// Farmland's mocks for a ruling: tier_<tier>_<sides>, riv_<river sides>_<road sides>, town_<scale>_<sides>.
import { setts, side, setSide, SET_EDGES, LAYOUTS, fitPlot, roundRectAt, turnAt } from './layouts.js';
import { tint, mixc } from './kit.js';
const TAU = Math.PI * 2, AP = Math.sqrt(3) / 2, T4 = Math.PI / 2;
const dir = k => [Math.cos(-k * TAU / 6), Math.sin(-k * TAU / 6)];
const sidesOf = m => [0, 1, 2, 3, 4, 5].filter(k => m >> k & 1);
const mask = s => s.reduce((m, k) => m | 1 << k, 0);
const base = { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, bare: 0x82804e, dist: 2.5, look: [0, .2, .05] };
const outline = K => { for (let i = 0; i < 6; i++) { const a = TAU / 12 + i * TAU / 6; K.beam([Math.cos(a), Math.sin(a), 0], [Math.cos(a), Math.sin(a), .09], .008, 0xf4f0e4); } };

// The arms of a layout as paths from outside the tile to its junction j, the same geometry as
// layouts.js lay(): one arm ends short of the middle; two run through as one curve; more meet at j.
export function arms(m, j = [0, 0], keep = null) {
  const push = p => { if (!keep) return p; const dx = p[0] - keep.b[0], dy = p[1] - keep.b[1], d = Math.hypot(dx, dy), r = keep.r + .12; return d >= r || d < 1e-6 ? p : [keep.b[0] + dx / d * r, keep.b[1] + dy / d * r]; };
  const S = sidesOf(m), E = S.map(k => dir(k).map(v => v * AP)), F = S.map(k => dir(k).map(v => v * AP * 1.9));
  if (S.length === 1) { const e = E[0]; return [[F[0], e, [e[0] * .55, e[1] * .55], [e[0] * .25 + j[0], e[1] * .25 + j[1]]]]; }
  if (S.length === 2) { const c = [(E[0][0] + E[1][0]) * .28 + j[0], (E[0][1] + E[1][1]) * .28 + j[1]]; return [[F[0], E[0], [(E[0][0] + c[0]) / 2, (E[0][1] + c[1]) / 2], c, [(E[1][0] + c[0]) / 2, (E[1][1] + c[1]) / 2], E[1], F[1]]]; }
  return S.map((k, i) => { const w = push([E[i][0] * .5 + j[0] * .5, E[i][1] * .5 + j[1] * .5]); return [F[i], E[i], w, push([(w[0] + j[0]) / 2, (w[1] + j[1]) / 2]), j]; });
}
const near = (p, q, d) => q.some(([x, y]) => Math.hypot(x - p[0], y - p[1]) < d);
// Split a dense path where keep(p) fails: the runs that stay, and the gaps (first and last point each).
function split(q, keep) { const runs = [], gaps = []; let cur = [], gap = null;
  q.forEach((p, i) => { if (keep(p)) { if (gap) { gap.push(p); gaps.push(gap); gap = null; } cur.push(p); } else { if (cur.length) { runs.push(cur); gap = [cur[cur.length - 1]]; cur = []; } else if (!gap) gap = [p]; } });
  if (cur.length) runs.push(cur); return { runs: runs.filter(r => r.length > 1), gaps }; }

// ---- The four tiers, each with its own surface (RENDERING.md § Roads; route_paint.hpp's ladder).
const inView = (x, y) => Math.abs(x) < 1.9 && y > -1.9 && y < 1.7;
const every = (q, gap, d, f) => { let s = 0; for (let i = 0; i < q.length - 1; i++) { const a = q[i], b = q[i + 1], L = Math.hypot(b[0] - a[0], b[1] - a[1]); if (!L) continue; const ux = (b[0] - a[0]) / L, uy = (b[1] - a[1]) / L; while (s < L) { f(a[0] + ux * s - uy * d, a[1] + uy * s + ux * d, Math.atan2(uy, ux)); s += gap; } s -= L; } };
const track = (K, q) => { K.line(q, .052, 0x8b8478, .95, { straight: 1 }); K.line(q, .036, 0x4f3f32, .95, { straight: 1, dash: [.005, .009] }); for (const d of [-.0095, .0095]) K.line(K.off(q, d), .0038, 0x8e9196, 1, { straight: 1 }); };
const barrier = (K, q, d, h, col, gap = .045) => { const P = []; every(q, gap, d, (x, y) => { if (inView(x, y)) P.push([x, y]); }); for (let i = 1; i < P.length; i++) if (Math.hypot(P[i][0] - P[i - 1][0], P[i][1] - P[i - 1][1]) < gap * 1.5) K.beam([...P[i - 1], h], [...P[i], h], .0018, col); };
export const TIERS = {
  // Track: a packed-earth lane, worn verges.
  track: { w: .075, paint(K, q) { const a = K.line(q, .075, side().verge, .45, { clear: 1, blur: .015, take: 1 }); K.line(a, .04, 0xa8946c, .95, { straight: 1, blur: .003 }); return a; }, hub(K, j) { K.blob(j[0], j[1], .05, 0xa8946c, .95, { rough: .1, edge: .01 }); } },
  // Road: the ruled setts between dry-stone walls (layouts.js setts).
  road: { w: .09, paint(K, q, j) { return setts(K, q, j, true); }, hub(K, j) { K.blob(j[0], j[1], .07, 0x8e8578, 1, { rough: .1, edge: .01 }); } },
  // Highway: two carriageways, a grass median, crash barriers.
  hwy: { w: .2, paint(K, q) { const a = K.line(q, .2, side().verge, .5, { clear: 1.05, blur: .01, take: 1 }); K.line(a, .05, side().plant ? 0x5f7a3a : side().verge, .9, { straight: 1 });
      for (const sd of [-1, 1]) { const c = K.off(a, .05 * sd); K.line(c, .06, 0x4c4e52, 1, { straight: 1 }); for (const d of [-.026, .026]) K.line(K.off(c, d), .0028, 0xdcd8cc, .9, { straight: 1 }); K.line(c, .003, 0xdcd8cc, .8, { straight: 1, dash: [.02, .03] }); barrier(K, a, .022 * sd, .012, 0xb8bcc0); }
      return a; }, hub(K, j) { K.blob(j[0], j[1], .17, 0x4c4e52, 1, { rough: .02, edge: .01 }); for (let i = 0; i < 4; i++) { const t = i * T4 + .4; K.line([[j[0] + Math.cos(t) * .1, j[1] + Math.sin(t) * .1], [j[0] + Math.cos(t) * .16, j[1] + Math.sin(t) * .16]], .0035, 0xdcd8cc, .9, { straight: 1 }); } } },
  // Rail: ballast, sleepers and twin rails, telegraph poles beside the line.
  rail: { w: .09, paint(K, q) { const a = K.smooth(q, 14); K.line(a, .12, side().verge, .45, { straight: 1, clear: 1, blur: .01, take: 1 }); track(K, a);
      every(a, .26, -.06, (x, y) => { if (inView(x, y) && Math.hypot(x, y) > .12) { K.beam([x, y, 0], [x, y, .08], .0035, 0x5a4a3a); K.beam([x - .012, y, .074], [x + .012, y, .074], .002, 0x5a4a3a); } });
      return a; }, hub(K, j) { K.blob(j[0], j[1], .1, 0x8b8478, .95, { rough: .05, edge: .01 }); } },
};
export function layTier(K, m, tier, j = [0, 0], keep = null) { const T = TIERS[tier], A = arms(m, j, keep), out = A.map(a => T.paint(K, a, j)); if (A.length > 2) T.hub(K, j); return out; }

// The farmland round a layout: copses and a farmstead where nothing else is.
const farm = (K, x, y, rot = 0) => { if (!K.free(x, y, .17)) return; K.rect(x, y, .14, .10, rot, 0x8f8466, .85, { clear: 1 }); K.gable(x, y - .02, .07, .04, .05, .045, { rot, roof: 0x8a4a36, wall: 0xd6ccb4 }); K.gable(x + .07, y + .05, .05, .03, .04, .035, { rot: rot + T4, roof: 0x6b6762, wall: 0x8c3f30 }); K.take(x, y, .16); };
const copse = (K, x, y, n, r) => K.scatter(n, x, y, r, .03, (a, b) => K.tree(a, b, K.rr(.025, .04), 'round'));
const country = (K, m) => { const S = sidesOf(m); for (let k = 0; k < 6; k++) { if (S.includes(k)) continue; const a = -(k + .5) * TAU / 6; if ((k * 7 + m) % 3 === 0) farm(K, Math.cos(a) * .6, Math.sin(a) * .6, a); else copse(K, Math.cos(a) * .62, Math.sin(a) * .62, 6, .14); } };

// ---- The river layer: a river through the layout of sides it crosses, its banks the set's ground;
// a road over it stands on a bridge, the deck and piers solids.
const RIVER_W = .15;
const wander = (K, q, amp) => { const n = q.length, L = []; let s = 0; q.forEach((p, i) => { if (i) s += Math.hypot(p[0] - q[i - 1][0], p[1] - q[i - 1][1]); L.push(s); });
  const ph = K.rr(0, TAU), inside = p => Math.hypot(...p) < AP; return K.off(q, 0).map((p, i) => { if (!inside(p)) return p; const a = q[Math.max(0, i - 1)], b = q[Math.min(n - 1, i + 1)], dx = b[0] - a[0], dy = b[1] - a[1], l = Math.hypot(dx, dy) || 1, e = Math.min(1, (AP - Math.hypot(...p)) / .25), w = amp * e * Math.sin(L[i] * 7 + ph); return [p[0] - dy / l * w, p[1] + dx / l * w]; }); };
export function river(K, m, plant = 'hedge', bank = 0x6f6a48) {
  const S = sidesOf(m); let A = arms(m).map(a => wander(K, K.smooth(a, 16), .06));
  if (S.length === 1) A = [wander(K, K.smooth([...arms(m)[0].slice(0, 3), [0, 0]], 16), .05)];
  A.forEach(q => { K.line(q, RIVER_W * 1.9, bank, .6, { straight: 1, clear: .8, blur: .01 }); K.line(q, RIVER_W * 1.25, plant ? 0x7a8a50 : tint(bank, 1.08), .5, { straight: 1 }); K.water(q, RIVER_W); });
  if (S.length !== 2) { K.blob(0, 0, S.length === 1 ? .2 : .16, bank, .6, { rough: .12, edge: .03 }); K.pond(0, 0, S.length === 1 ? .16 : .12); }
  // Reeds and willows along the banks.
  if (plant) A.forEach(q => { for (const sd of [-1, 1]) every(q, .055, (RIVER_W * 1.25) * sd, (x, y) => { if (inView(x, y) && K.free(x, y, .02)) K.tree(x, y, K.rr(.018, .03), K.R() < .3 && plant !== 'hedge' ? plant : K.R() < .3 ? 'round' : 'hedge'); }); });
  return A;
}
// A road layout over a river: each arm cut where it meets the water, a deck across the gap.
export function bridged(K, m, tier, A, lev) {
  const T = TIERS[tier], wet = p => A.some(q => near(p, q, RIVER_W * .5 + T.w * .5 + .03)), j = [0, 0];
  arms(m, j).forEach(a => { const q = K.smooth(a, 14), { runs, gaps } = split(q, p => !wet(p)); runs.forEach(r => T.paint(K, r, j));
    gaps.forEach(g => { if (g.length < 2) return; const [p, e] = [g[0], g[g.length - 1]], z = lev + .025, w = T.w * .32;
      K.beam([...p, z], [...e, z], w, tier === 'rail' ? 0x6e6a62 : 0xa39c8e, { abs: 1, wz: .008 });
      for (const s of [-1, 1]) { const dx = e[0] - p[0], dy = e[1] - p[1], L = Math.hypot(dx, dy) || 1, nx = -dy / L * w * s, ny = dx / L * w * s; K.beam([p[0] + nx, p[1] + ny, z + .01], [e[0] + nx, e[1] + ny, z + .01], .003, 0x8f8778, { abs: 1, wz: .007 }); }
      for (let i = 1; i < 3; i++) { const x = p[0] + (e[0] - p[0]) * i / 3, y = p[1] + (e[1] - p[1]) * i / 3; K.box(x, y, .014, w * 1.1, .02, { flat: lev - .1, roof: 0x8f8778, wall: 0x8f8778, rot: Math.atan2(e[1] - p[1], e[0] - p[0]) }); } }); });
  if (sidesOf(m).length > 2) T.hub(K, j);
}

// ---- Settlements, sized by scale (Ben, 2026-12-22: "give cities more room"), streets from the roads.
// Plot half-extents of the hex radius; a megacity's plot is the hex itself, to the roadside verge.
const TOWN = [null, { hw: .42, hd: .38, name: 'Village' }, { hw: .55, hd: .50, name: 'Town' }, { hw: .66, hd: .60, name: 'City' }, { hw: .74, hd: .68, name: 'Metropolis' }, { hw: .8, hd: .74, name: 'Megacity' }];
const RED = { roof: [0xa65a3c, 0x955038, 0xb26a44, 0x8a5644], wall: [0xd9cdb2, 0xcbb995, 0xe0d8c6] };
const FLAT = { flat: [0xb9b2a4, 0x9d968a, 0x7f7a72, 0xc8c2b4, 0x8f979b], wall: [0xb0a99c, 0x8f9aa0, 0xc9c1b0, 0x7f8c94, 0x9a6a54] };
const rrect = (hw, hd, r) => { const o = []; for (const [cx, cy, t0] of [[hw - r, hd - r, 0], [-hw + r, hd - r, 1], [-hw + r, -hd + r, 2], [hw - r, -hd + r, 3]]) for (let i = 0; i <= 6; i++) { const t = (t0 + i / 6) * T4; o.push([cx + Math.cos(t) * r, cy + Math.sin(t) * r]); } return o; };
const hexP = R => Array.from({ length: 6 }, (_, i) => { const t = TAU / 12 + i * TAU / 6; return [Math.cos(t) * R, Math.sin(t) * R]; });
const inPoly = (P, x, y) => { let c = false; for (let i = 0, j = P.length - 1; i < P.length; j = i++) if ((P[i][1] > y) !== (P[j][1] > y) && x < (P[j][0] - P[i][0]) * (y - P[i][1]) / (P[j][1] - P[i][1]) + P[i][0]) c = !c; return c; };
const dots = (P, gap) => { const o = []; for (let i = 0; i < P.length; i++) { const p = P[i], q = P[(i + 1) % P.length], L = Math.hypot(q[0] - p[0], q[1] - p[1]); for (let d = 0; d < L; d += gap) o.push([p[0] + (q[0] - p[0]) * d / L, p[1] + (q[1] - p[1]) * d / L]); } return o; };
let PAL = RED, FLATROOF = false;
const house = (K, x, y, rot, k = 1) => { const s = k * K.rr(.85, 1.2), n = K.R() < .4 ? 2 : 1, o = { rot: rot + (K.R() < .25 ? T4 : 0), roof: tint(K.pick(PAL.roof), K.rr(.88, 1.1)), wall: tint(K.pick(PAL.wall), K.rr(.92, 1.06)), st: .034 };
  if (FLATROOF) K.box(x, y, .05 * s, .033 * s, .034 * n, { ...o, rim: .004 }); else K.gable(x, y, .05 * s, .033 * s, .034 * n, .034 * s, o); };
// Each set's houses (town_mocks/towns.js palettes): flat roofs where it is dry or airless.
const PALS = { RED, THATCH: { roof: [0xa58c52, 0x927a46, 0xb29a60], wall: [0xe0d6bd, 0xcfc0a0, 0x9c7f5c] }, SLATE: { roof: [0x565c66, 0x666a70, 0x4c5058], wall: [0x8f8a80, 0xa29a8c, 0x7d786f] },
  TIMBER: { roof: [0x5f5a4c, 0x6b5a44, 0x4f5548], wall: [0x8a6644, 0x765538, 0x9c7a54] }, ADOBE: { roof: [0xc8a87c, 0xb89870, 0xd4b88c], wall: [0xd8bc90, 0xc8a878, 0xe0c8a0] }, GREY: { roof: [0x6f6d6a, 0x8d877e, 0x5f5d5c], wall: [0xc7c2b6, 0xa8a296, 0xd6d2c8] } };
export const SET_TOWN = { fields: ['RED', 0], crags: ['SLATE', 0], mesas: ['ADOBE', 1], savanna: ['THATCH', 0], gullies: ['RED', 0], oldwood: ['TIMBER', 0], jungle: ['THATCH', 0], pools: ['RED', 0],
  dunes: ['ADOBE', 1], salt: ['ADOBE', 1], cone: ['SLATE', 0], ash: ['GREY', 1], nodules: ['GREY', 1], craters: ['GREY', 1], snow: ['SLATE', 0], ice: ['GREY', 0] };
const block = (K, x, y, hw, hd, d, rot, lo, hi) => { const n = Math.max(1, Math.round((lo + (hi - lo) * Math.pow(Math.max(0, 1 - d), 1.3)) * K.rr(.65, 1.2))); K.box(x, y, hw * .92, hd * .92, n * .036, { rot, roof: tint(K.pick(FLAT.flat), K.rr(.88, 1.1)), wall: tint(K.pick(FLAT.wall), K.rr(.9, 1.06)), st: .036, rim: .008 }); };
export function town(K, m, scale, set = 'fields', layer = false) {
  const E = SET_EDGES[set], [pal, flat] = SET_TOWN[set], wasP = PAL, wasF = FLATROOF; PAL = PALS[pal]; FLATROOF = !!flat;
  try { townIn(K, m, scale, E, set, layer); } finally { PAL = wasP; FLATROOF = wasF; } }
function townIn(K, m, scale, E, set, layer) {
  const living = !!E.plant || set === 'fields', green = living ? 0x66763a : tint(E.fill, .9);
  const D = TOWN[scale], P = D.R ? hexP(D.R) : rrect(D.hw, D.hd, .12), ext = D.R ?? Math.max(D.hw, D.hd), inside = (x, y) => inPoly(P, x, y);
  const S = sidesOf(m), rot = S.length ? -S[0] * TAU / 6 : .3, street = scale >= 3 ? 0x7d7a72 : 0xa79c86, sw = [0, .05, .055, .065, .07, .075][scale];
  K.poly(P, scale >= 3 ? 0x8f8a7c : mixc(0x93866a, E.fill, .35), layer ? .95 : .75);
  // The roads run in as the layout's tier outside the plot and on as its main streets inside.
  const streets = [];
  arms(m).forEach(a => { const q = K.smooth(a, 14), { runs } = split(q, p => !inside(...p)), inn = q.filter(p => inside(...p));
    if (!layer) runs.forEach(r => setts(K, r, null, true)); if (inn.length > 1) streets.push(K.road(inn, sw, street, { straight: 1, line: scale >= 4 })); });
  if (!S.length) streets.push(K.road([...rrect(ext * .45, ext * .4, .1), rrect(ext * .45, ext * .4, .1)[0]], sw * .8, street, { straight: 1 }));
  // Back lanes: a ring inside the plot, so the town is more than its through road.
  if (scale >= 2) streets.push(K.road([...rrect(ext * .62, ext * .56, .1), rrect(ext * .62, ext * .56, .1)[0]], sw * .7, street, { straight: 1 }));
  const civic = (x, y) => { if (scale <= 2) { K.gable(x, y, .09, .042, .08, .055, { rot, roof: 0x5c626c, wall: 0xcfc7b4, st: .06 }); K.box(x - .11 * Math.cos(rot), y - .11 * Math.sin(rot), .03, .03, .16, { rot, roof: 0x5c626c, wall: 0xcfc7b4, st: .05 }); } else K.dome(x, y, .07, .06, { roof: 0x9aa4a0, z0: .07 }), K.box(x, y, .08, .08, .07, { roof: 0xb9b2a4, wall: 0xc9c1b0, st: .035, rim: .008 }); K.take(x, y, .12); };
  if (K.free(.16, -.16, .1)) civic(.16, -.16); else if (K.free(-.16, .16, .1)) civic(-.16, .16);
  if (scale <= 2) { streets.forEach(q => K.along(q, .11, .075, .046, (x, y, r, sd) => { if (!inside(x, y)) return false; K.rect(x - Math.sin(r) * .08 * sd, y + Math.cos(r) * .08 * sd, .07, .055, r, living ? K.pick([0x66763a, 0x7a7f40]) : green, .8, { clear: 1 }); house(K, x, y, r); }));
    if (living) K.scatter(scale * 12, 0, 0, ext, .045, (x, y) => { if (inside(x, y)) { K.tree(x, y, K.rr(.024, .036), E.plant && E.plant !== 'hedge' ? E.plant : K.R() < .5 ? 'fruit' : 'round'); return true; } return false; }); }
  else { const [lo, hi] = [[0, 0, 0, 1, 2, 3][scale], [0, 0, 0, 5, 9, 14][scale]], edge = [0, 0, 0, .55, .7, .86][scale];
    K.grid(0, 0, ext * 1.3, .2 + .012 * (scale - 3), .03, rot, (x, y, w, d, e, r) => { if (!inside(x, y)) return;
      if (K.R() < .07) { K.rect(x, y, w * 1.05, d * 1.05, r, green, .9); if (living) K.tree(x, y, .03); return; } // a pocket park
      if (e > edge) { K.rect(x, y, w, d, r, living ? 0x6f7f3e : green, .85); house(K, x, y, r + K.pick([0, T4]), .9); } else block(K, x, y, w, d, e, r, lo, hi); }, { street: 0x8a8678, sa: 0, split: 2 });
    if (living) streets.forEach(q => { for (const sd of [-1, 1]) every(q, .085, (sw * .5 + .022) * sd, (x, y) => { if (inside(x, y) && K.free(x, y, .006)) K.tree(x, y, .02, 'round'); }); });
    streets.forEach(q => { K.line(q, sw, street, 1, { straight: 1 }); if (scale >= 4) K.line(q, .003, 0xd8d2c0, .6, { straight: 1, dash: [.03, .05] }); });
    if (scale >= 4) for (let i = 0, n = 0; i < 300 && n < 4 * (scale - 3) + 4; i++) { const a = K.rr(-.2, .2), b = K.rr(-.2, .2); if (K.free(a, b, .04)) { K.box(a, b, .036, .036, K.rr(.3, .55) * (scale - 2) / 2.5, { roof: 0x9fb0b8, wall: K.pick([0x7f949e, 0x93a3a9]), st: .038, rim: .006 }); K.take(a, b, .045); n++; } } }
  // The plot's edge: the set's own (layouts.js SET_EDGES), broken where a street leaves.
  const gap = (x, y) => streets.some(q => near([x, y], q, .07)), Kp = { ...K, tree: (x, y, ...r) => gap(x, y) ? null : K.tree(x, y, ...r), beam: (a, b, ...r) => gap(a[0], a[1]) || gap(b[0], b[1]) ? null : K.beam(a, b, ...r), wall: (q, ...r) => q.some(p => gap(p[0], p[1])) ? null : K.wall(q, ...r) };
  E.edge(Kp, P, [9, 9]);
  K.take(0, 0, ext);
}

export const presets = {};
const L = { end: [1], straight: [0, 3], bend: [0, 2], t: [0, 2, 4], cross: [0, 1, 3, 4], none: [] };
for (const t of Object.keys(TIERS)) for (const n of ['straight', 'bend', 't', 'cross']) presets['tier_' + t + '_' + n] = { ...base, seed: 7, build(K) { const m = mask(L[n]); layTier(K, m, t); country(K, m); outline(K); } };
const riv = (rs, ds, tier = 'road') => ({ ...base, seed: 9, build(K) { const rm = mask(L[rs]), dm = mask(L[ds]), A = river(K, rm); if (dm) bridged(K, dm, tier, A, base.lev); country(K, rm | dm); outline(K); } });
// River layouts turned so a road crosses them: straight across 1-4 by a road 0-3; a bend; a spring; a confluence; a highway and a rail line over.
presets.riv_straight_road = { ...riv('straight', 'none'), build(K) { const A = river(K, mask([1, 4])); bridged(K, mask([0, 3]), 'road', A, base.lev); country(K, mask([0, 1, 3, 4])); outline(K); } };
presets.riv_bend_road = { ...riv('straight', 'none'), build(K) { const A = river(K, mask([1, 5])); bridged(K, mask([0, 3]), 'road', A, base.lev); country(K, mask([0, 1, 3, 5])); outline(K); } };
presets.riv_spring_bend = { ...riv('straight', 'none'), build(K) { const A = river(K, mask([1])); bridged(K, mask([3, 5]), 'track', A, base.lev); country(K, mask([1, 3, 5])); outline(K); } };
presets.riv_confluence = { ...riv('straight', 'none'), build(K) { river(K, mask([1, 3, 5])); country(K, mask([1, 3, 5])); outline(K); } };
presets.riv_straight_hwy = { ...riv('straight', 'none'), build(K) { const A = river(K, mask([1, 4])); bridged(K, mask([0, 3]), 'hwy', A, base.lev); country(K, mask([0, 1, 3, 4])); outline(K); } };
presets.riv_straight_rail = { ...riv('straight', 'none'), build(K) { const A = river(K, mask([2, 5])); bridged(K, mask([0, 3]), 'rail', A, base.lev); country(K, mask([0, 2, 3, 5])); outline(K); } };
// Settlements: each size on a crossroads, and a few on other layouts.
for (let s = 1; s <= 5; s++) presets['town_' + s + '_cross'] = { ...base, seed: 13 + s, dist: 2.8, build(K) { const m = mask(L.cross); town(K, m, s); country(K, m); outline(K); } };
for (const [s, n] of [[1, 'none'], [2, 'end'], [3, 'straight'], [4, 't'], [5, 'bend']]) presets['town_' + s + '_' + n] = { ...base, seed: 23 + s, dist: 2.8, build(K) { const m = mask(L[n]); town(K, m, s); country(K, m); outline(K); } };

// ---- The shipped set (Ben, 2026-12-22: "Build it all"). LL is the layout's index in LAYOUTS
// (canonical masks, fewest sides first): its sides as drawn, which the bake turns and mirrors to the tile's.
const LL = i => String(i).padStart(2, '0');
export const TIER_NAMES = Object.keys(TIERS), SETS = Object.keys(SET_EDGES);
const withSide = (E, f) => { const was = setSide({ verge: E.fill, plant: E.plant ?? null }); try { f(); } finally { setSide(was); } };
// Savanna's scattered flat-topped trees stand as solids; the exported ground paints none (tile_mocks uExport).
const acacias = K => K.scatter(9, 0, 0, .94, .1, (x, y) => K.tree(x, y, K.rr(.06, .095), 'acacia'), { ok: (x, y) => Math.max(Math.abs(x), Math.abs(x) / 2 + Math.abs(y) * AP) < AP - .03 });
// The plants a set's ground scatters, standing where its mock paints them: farmland's hedges, ash's burnt trunks.
const PLANTS = { fields: (K, L) => { for (const q of L) K.tree(q.x, q.y, q.r * .7, 'round'); },
  ash: (K, L) => { for (const q of L) { K.beam([q.x, q.y, 0], [q.x + (q.v - .5) * .02, q.y, .07 + .07 * q.v], q.r * .42, 0x2a2422); K.parts[K.parts.length - 1].wild = 1; } } };
// gnd_<tier>_<set>_<LL>_<open|plot>: the set's ground with the layout's roads in the tier; the plot form
// carries the one plot, its edge and drive, the arms bent round it. Rendered by render.mjs --export.
const gnd = (tier, set, m, withPlot, seed) => { const E = SET_EDGES[set]; return { ...base, ground: E.ground, bare: E.fill, seed, plants: PLANTS[set], build(K) {
  const F = fitPlot(m), S = sidesOf(m);
  withSide(E, () => { if (withPlot) layTier(K, m, tier, F.j, { b: F.b, r: F.s + .04 }); else layTier(K, m, tier); });
  if (withPlot) { const front = turnAt(F, 0, .66 * F.s), P = roundRectAt(F, .74 * F.s, .66 * F.s, .1 * F.s); K.poly(P, E.fill, .55);
    if (S.length) K.line([F.j, [(F.j[0] + front[0]) / 2, (F.j[1] + front[1]) / 2], front, turnAt(F, 0, .45 * F.s)], .04, 0x8e8578, 1, { clear: 1.4 });
    E.edge(K, P, front); K.take(F.b[0], F.b[1], .9 * F.s); }
  if (set === 'fields') country(K, m);
  if (set === 'savanna') acacias(K); } }; };
LAYOUTS.forEach((m, i) => { for (const tier of TIER_NAMES) for (const set of SETS) { if (m) presets['gnd_' + tier + '_' + set + '_' + LL(i) + '_open'] = gnd(tier, set, m, false, 21 + i); presets['gnd_' + tier + '_' + set + '_' + LL(i) + '_plot'] = gnd(tier, set, m, true, 21 + i); } });
// The transparent layers, exported by lexport.js over the hex's square (extent 1, hex units):
// ovl_<tier>_<set>_<LL> a tier's arms alone, laid over a lower tier's drawing or over a river;
// riv_<set>_<LL> the river through the layout of sides it crosses; twn_<set>_<scale>_<LL> a settlement's plot.
const RIVER_BANK = { fields: 0x6f6a48, oldwood: 0x5f5a3a, jungle: 0x5a5a34, pools: 0x6a6c44, snow: 0xc8ccc8, ice: 0xb4c4cc };
export const LAYERS = {};
LAYOUTS.forEach((m, i) => { if (!m) return; for (const set of SETS) { const E = SET_EDGES[set];
  for (const tier of TIER_NAMES) LAYERS['ovl_' + tier + '_' + set + '_' + LL(i)] = { seed: 31 + i, draw(K) { withSide(E, () => layTier(K, m, tier)); } };
  LAYERS['riv_' + set + '_' + LL(i)] = { seed: 41 + i, draw(K) { river(K, m, E.plant ?? (set === 'fields' ? 'hedge' : null), RIVER_BANK[set] ?? tint(E.fill, .85)); } }; } });
LAYOUTS.forEach((m, i) => { for (const set of SETS) for (let s = 1; s <= 5; s++) LAYERS['twn_' + set + '_' + s + '_' + LL(i)] = { seed: 51 + i * 7 + s, draw(K) { withSide(SET_EDGES[set], () => town(K, m, s, set, true)); } }; });
