// BL-1957 (layered tile assets): farmland's ground with each road layout painted in, and a few
// buildings on roaded farmland. A road may leave by any of a hex's six sides: 64 layouts, which
// turning and mirroring fold to the 13 drawn here. Side k faces heading -k*60 degrees, as the game's.
import { towns as T } from '../town_mocks/towns.js';
import { mixc } from '../town_mocks/kit.js';
import { footprint, BUILDINGS } from './footprint.mjs';
const TAU = Math.PI * 2, AP = Math.sqrt(3) / 2;
const dir = k => [Math.cos(-k * TAU / 6), Math.sin(-k * TAU / 6)];
const rot6 = (m, r) => ((m << r) | (m >> (6 - r))) & 63, flip = m => { let o = 0; for (let k = 0; k < 6; k++) if (m >> k & 1) o |= 1 << ((6 - k) % 6); return o; };
const canon = m => { let b = 64; for (let r = 0; r < 6; r++) b = Math.min(b, rot6(m, r), rot6(flip(m), r)); return b; };
export const LAYOUTS = [...new Set(Array.from({ length: 64 }, (_, m) => canon(m)))].sort((a, b) => popc(a) - popc(b) || a - b);
function popc(m) { let n = 0; for (; m; m &= m - 1) n++; return n; }
export const sidesOf = m => [0, 1, 2, 3, 4, 5].filter(k => m >> k & 1);
export const variants = m => new Set(Array.from({ length: 12 }, (_, i) => rot6(i < 6 ? m : flip(m), i % 6))).size;

// The ruled Road: setts between dry-stone walls, grass verges.
const inHex = (x, y) => Math.abs(x) < 1.9 && y > -1.9 && y < 1.7;
// The roadside: farmland's green verge and hedges unless a tile set gives its own (verge colour, plant or null).
let SIDE = { verge: 0x6f7a3e, plant: 'hedge' };
export const side = () => SIDE, setSide = s => { const was = SIDE; SIDE = s; return was; };
export const setts = (K, pts, j, walls = true) => {
  // The fields stop at the road: a grass verge cleared of them, a hedge along its far side.
  const q = K.line(pts, .09, SIDE.verge, .55, { clear: 2.3, blur: .02, take: 1 }); K.line(q, .2, SIDE.verge, .3, { straight: 1, blur: .03 });
  for (const sd of [-1, 1]) for (const [x, y] of K.off(q, .1 * sd).filter((_, i) => i % 3 === 0)) if (inHex(x, y) && (!j || Math.hypot(x - j[0], y - j[1]) > .16) && SIDE.plant && K.free(x, y, .006)) K.tree(x, y, K.rr(.016, .022), SIDE.plant); K.line(q, .052, 0x8e8578, 1, { straight: 1 }); K.line(q, .046, 0x6f6a62, .5, { straight: 1, dash: [.004, .006] });
  if (walls) for (const sd of [-1, 1]) { const s = K.off(q, .05 * sd).filter(([x, y]) => inHex(x, y) && (!j || Math.hypot(x - j[0], y - j[1]) > .13)); for (let i = 0; i < s.length - 2; i += 2) if (Math.hypot(s[i + 2][0] - s[i][0], s[i + 2][1] - s[i][1]) < .08) K.wall([s[i], s[i + 2]], .016, .007, { roof: 0x9a958a, wall: 0x7f7a70 }); }
  return q;
};
const farm = (K, x, y, rot = 0) => { if (!K.free(x, y, .17)) return; K.rect(x, y, .14, .10, rot, 0x8f8466, .85, { clear: 1 }); K.gable(x, y - .02, .07, .04, .05, .045, { rot, roof: 0x8a4a36, wall: 0xd6ccb4 }); K.gable(x + .07, y + .05, .05, .03, .04, .035, { rot: rot + Math.PI / 2, roof: 0x6b6762, wall: 0x8c3f30 }); K.take(x, y, .16); };
const copse = (K, x, y, n, r) => K.scatter(n, x, y, r, .03, (a, b) => K.tree(a, b, K.rr(.025, .04), 'round'));
// White pegs at the hex's corners, so the asset's extent reads on the page. A mock aid, never in the game.
const outline = K => { for (let i = 0; i < 6; i++) { const a = TAU / 12 + i * TAU / 6; K.beam([Math.cos(a), Math.sin(a), 0], [Math.cos(a), Math.sin(a), .09], .008, 0xf4f0e4); } };

// The roads of one layout, meeting at j (the middle unless a building moves them aside).
// keep: a building's ground { b: centre, r: reach } the arms bend round, where three or more meet.
export function lay(K, m, j = [0, 0], walls = true, keep = null) {
  const S = sidesOf(m), E = S.map(k => dir(k).map(v => v * AP)), F = S.map(k => dir(k).map(v => v * AP * 1.9));
  if (S.length === 1) { const e = E[0]; setts(K, [F[0], e, [e[0] * .55, e[1] * .55], [e[0] * .25 + j[0], e[1] * .25 + j[1]]], null, walls); return [e[0] * .2, e[1] * .2]; }
  if (S.length === 2) { const c = [(E[0][0] + E[1][0]) * .28 + j[0], (E[0][1] + E[1][1]) * .28 + j[1]]; setts(K, [F[0], E[0], [(E[0][0] + c[0]) / 2, (E[0][1] + c[1]) / 2], c, [(E[1][0] + c[0]) / 2, (E[1][1] + c[1]) / 2], E[1], F[1]], null, walls); return c; }
  const push = p => { if (!keep) return p; const dx = p[0] - keep.b[0], dy = p[1] - keep.b[1], d = Math.hypot(dx, dy), r = keep.r + .12; return d >= r ? p : d < 1e-6 ? p : [keep.b[0] + dx / d * r, keep.b[1] + dy / d * r]; };
  S.forEach((k, i) => { const w = push([E[i][0] * .5 + j[0] * .5, E[i][1] * .5 + j[1] * .5]); setts(K, [F[i], E[i], w, push([(w[0] + j[0]) / 2, (w[1] + j[1]) / 2]), j], j, walls); });
  if (S.length) K.blob(j[0], j[1], .07, 0x8e8578, 1, { rough: .1, edge: .01 });
  return j;
}
// The farmland round a layout: farmsteads and copses where the roads leave room.
const country = (K, m) => { const S = sidesOf(m); for (let k = 0; k < 6; k++) { if (S.includes(k)) continue; const a = -(k + .5) * TAU / 6; if ((k * 7 + m) % 3 === 0) farm(K, Math.cos(a) * .52, Math.sin(a) * .52, a); else copse(K, Math.cos(a) * .55, Math.sin(a) * .55, 7, .16); } };

// A building's mock drawn at scale s about (ox, oy), turned by a: the kit with its coordinates moved.
// clip: (x, y) => bool in the mock's own coordinates; what falls outside is not drawn, a path keeps the points inside.
function sub(K, ox, oy, s, a = 0, clip = null, cap = Infinity) {
  const ca = Math.cos(a), sa = Math.sin(a);
  const P = (x, y) => [ox + (x * ca - y * sa) * s, oy + (x * sa + y * ca) * s], Q = q => q.map(([x, y]) => P(x, y));
  const iv = (x, y) => { const u = (x - ox) / s, v = (y - oy) / s; return [u * ca + v * sa, -u * sa + v * ca]; };
  const I = q => { const o = q.map(([x, y]) => iv(x, y)); o.w = (q.w ?? 0) / s; return o; };
  const O = o => { if (!o || typeof o !== 'object') return o; const r = { ...o }; for (const k of ['edge', 'soft', 'blur', 'dig', 'wz', 'r2', 'z0', 'rh', 'st', 'rim', 'eave']) if (typeof r[k] === 'number') r[k] *= s; return r; };
  const OR = o => ({ ...(O(o) ?? {}), rot: (o?.rot ?? 0) + a });
  const F = f => (x, y, h, ...r) => f(...iv(x, y), typeof h === 'number' ? h - a : h, ...r), L = v => v * s;
  // The building's own approach roads cross the tile: the layout's roads stand in for them.
  const far = q => q.some(([x, y]) => Math.hypot(x, y) > 1.3), skip = q => { const o = q.map(p => [...p]); o.w = 0; return o; };
  // Its yards are the ground worn, not a slab: the field's grass shows through.
  const worn = (big, c, al) => big ? [mixc(c, SIDE.verge, .35), (al ?? .9) * .6] : [c, al];
  const In0 = clip ?? (() => true), Ib = (x, y, hw, hd, t = 0) => { const c = Math.cos(t), q = Math.sin(t); return [[-1, -1], [1, -1], [1, 1], [-1, 1]].every(([u, v]) => In0(x + u * hw * c - v * hd * q, y + u * hw * q + v * hd * c)); }, In = (x, y, r = 0) => In0(x - r, y - r) && In0(x + r, y - r) && In0(x - r, y + r) && In0(x + r, y + r), C = q => q.filter(([x, y]) => In(x, y)), ok = q => C(q).length >= 2, cr = v => Math.min(v, cap);
  return { ...K,
    road: (q, w, c, o) => far(q) || !ok(q) ? skip(q) : I(K.road(Q(C(q)), L(w), c, O(o))), line: (q, w, c, al, o) => (far(q) && w > .03) || !ok(q) ? skip(q) : I(K.line(Q(C(q)), L(w), c, al, O(o))),
    sink: (q, d, so) => ok(q) && K.sink(Q(C(q)), L(d), so), water: (q, w) => ok(q) && K.water(Q(C(q)), L(w)),
    blob: (x, y, r, c, al, o) => In(x, y) && K.blob(...P(x, y), L(cr(r)), ...worn(r > .4, c, al), O(o)), rect: (x, y, hw, hd, r, c, al, o) => In(x, y) && K.rect(...P(x, y), L(cr(hw)), L(cr(hd)), r + a, ...worn(hw > .3 && hd > .2, c, al), O(o)),
    rows: (x, y, hw, hd, r, c1, c2, n) => In(x, y) && K.rows(...P(x, y), L(cr(hw)), L(cr(hd)), r + a, c1, c2, n), pond: (x, y, r, o) => In(x, y) && K.pond(...P(x, y), L(cr(r)), O(o)),
    dig: (x, y, r, d, n, o) => In(x, y) && K.dig(...P(x, y), L(cr(r)), L(d), n, O(o)), take: (x, y, r) => K.take(...P(x, y), L(r)), free: (x, y, r) => K.free(...P(x, y), L(r)),
    box: (x, y, hw, hd, h, o) => Ib(x, y, hw, hd, o?.rot) && K.box(...P(x, y), L(hw), L(hd), L(h), OR(o)), gable: (x, y, hw, hd, h, rh, o) => Ib(x, y, hw, hd, o?.rot) && K.gable(...P(x, y), L(hw), L(hd), L(h), L(rh), OR(o)),
    hip: (x, y, hw, hd, h, rh, o) => Ib(x, y, hw, hd, o?.rot) && K.hip(...P(x, y), L(hw), L(hd), L(h), L(rh), OR(o)), cyl: (x, y, r, h, o) => In(x, y, Math.max(r, o?.r2 ?? 0)) && K.cyl(...P(x, y), L(r), L(h), O(o)),
    dome: (x, y, r, h, o) => In(x, y, r) && K.dome(...P(x, y), L(r), L(h), O(o)), tree: (x, y, r, k) => In(x, y, r) && K.tree(...P(x, y), L(r), k),
    beam: (p, q, w, c, o) => In(p[0], p[1]) && In(q[0], q[1]) && K.beam([...P(p[0], p[1]), L(p[2] ?? 0)], [...P(q[0], q[1]), L(q[2] ?? 0)], L(w), c, O(o)),
    along: (q, g, off, sz, f) => K.along(Q(q), L(g), L(off), L(sz), F(f)), scatter: (n, x, y, r, sz, f, o) => K.scatter(n, ...P(x, y), L(r), L(sz), F(f), o && o.ok ? { ...o, ok: F(o.ok) } : o),
    wall: (q, h, w, o) => ok(q) && K.wall(Q(C(q)), L(h), L(w), O(o)), grid: (cx, cy, R, Pp, st, r, f, o) => K.grid(...P(cx, cy), L(R), L(Pp), L(st), r + a, F(f), o),
  };
}

// The fitting (Ben, 2026-12-21: a drawing per building per road layout). The building takes the
// widest gap between the roads; the junction moves the other way; the building turns so its front
// (its mock's +y) faces the junction, and shrinks as the gap narrows. No road: the middle, full size.
export function fit(m) {
  const S = sidesOf(m), ang = k => -k * TAU / 6;
  if (!S.length) return { j: [0, 0], b: [0, 0], s: .62, a: 0, gap: TAU };
  if (S.length === 1) { const t = ang(S[0]), u = [Math.cos(t), Math.sin(t)]; return { j: [0, 0], b: [-.12 * u[0], -.12 * u[1]], s: .58, a: t - Math.PI / 2, gap: TAU }; }
  // The arms by heading, and the widest gap between neighbours (the first, where gaps tie).
  const H = S.map(ang).map(t => (t % TAU + TAU) % TAU).sort((x, y) => x - y);
  let g = -1, th = 0; H.forEach((t, i) => { const n = i + 1 < H.length ? H[i + 1] : H[0] + TAU, d = n - t; if (d > g + 1e-6) { g = d; th = t + d / 2; } });
  const t = Math.max(0, Math.min(1, (g - TAU / 6) / (TAU / 3))), u = [Math.cos(th), Math.sin(th)];
  const bd = .46 - .28 * t, jd = .14 + .26 * t, s = .36 + .17 * t; // (Ben, 2026-12-21: a little smaller, so the roads have room)
  return { j: [-jd * u[0], -jd * u[1]], b: [bd * u[0], bd * u[1]], s, a: th + Math.PI + Math.PI / 2 - Math.PI, gap: g };
}

const base = { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, bare: 0x82804e, dist: 2.5, look: [0, .2, .05] };
export const layouts = {};
LAYOUTS.forEach((m, i) => { layouts['lay_' + String(i).padStart(2, '0') + '_' + sidesOf(m).join('')] = { ...base, seed: 11 + i, build(K) { lay(K, m); country(K, m); outline(K); } }; });
// Buildings on roaded farmland: the roads move aside to a junction j, the building stands in the room left, at scale s.
const onRoads = (key, m, j, bx, by, sc) => ({ ...base, seed: 5, build(K) { lay(K, m, j); T[key].build(sub(K, bx, by, sc)); country(K, m); outline(K); } });
// A building fitted to a layout by the rule above.
// The building's ground is kept from the farmland's farmsteads and copses (the mocks span about 0.64).
export const fitted = (key, m, seed = 5) => ({ ...base, seed, build(K) { const F = fit(m), r = .64 * F.s; lay(K, m, F.j, true, { b: F.b, r }); T[key].build(sub(K, F.b[0], F.b[1], F.s, F.a)); K.take(F.b[0], F.b[1], r); country(K, m); outline(K); } });
layouts.bld_depot_straight = onRoads('x_depot', 0b001001, [0, .42], 0, -.16, .62);
layouts.bld_school_bend = onRoads('x_school', 0b000011, [.34, -.18], -.16, .14, .62);
layouts.bld_chemical_t = onRoads('x_chemical', 0b010101, [.2, -.05], -.16, .24, .55);
layouts.bld_farmstead_end = onRoads('bfarm_a', 0b000001, [0, 0], -.12, .06, .7);

// The building's own plot inside the tile (Ben, 2026-12-21: "nested inside the tile ... the boundary
// looks like the same terrain, and we have some space reserved for the building"). The tile's edge
// stays the set's fields; the plot is set apart, its drive running to the junction. Of three trial
// styles Ben took the walled hex, then the hedge for farmland, each set to bound its plots with an
// edge of its own (EDGE_OF); the other styles stay here as the record of the trial.
const turn = (F, x, y) => [F.b[0] + (x * Math.cos(F.a) - y * Math.sin(F.a)), F.b[1] + (x * Math.sin(F.a) + y * Math.cos(F.a))];
const roundRect = (F, hw, hd, r) => { const o = []; for (const [cx, cy, t0] of [[hw - r, hd - r, 0], [-hw + r, hd - r, 1], [-hw + r, -hd + r, 2], [hw - r, -hd + r, 3]]) for (let i = 0; i <= 6; i++) { const t = (t0 + i / 6) * Math.PI / 2; o.push(turn(F, cx + Math.cos(t) * r, cy + Math.sin(t) * r)); } return o; };
const edgeDots = (pts, gap, skip) => { const o = []; for (let i = 0; i < pts.length; i++) { const p = pts[i], q = pts[(i + 1) % pts.length], L = Math.hypot(q[0] - p[0], q[1] - p[1]); for (let d = 0; d < L; d += gap) { const x = p[0] + (q[0] - p[0]) * d / L, y = p[1] + (q[1] - p[1]) * d / L; if (!skip(x, y)) o.push([x, y]); } } return o; };
const STYLES = {
  // A hedged lot: the building's ground squared off and hedged round, a gap at its gate.
  hedge(K, F, gate) { const hw = .74 * F.s, hd = .66 * F.s, P = roundRect(F, hw, hd, .1 * F.s); K.poly(P, 0x6f7a3e, .5);
    return () => edgeDots(P, .024, (x, y) => Math.hypot(x - gate[0], y - gate[1]) < .07).forEach(([x, y]) => K.tree(x, y, K.rr(.016, .021), 'hedge')); },
  // A meadow: the fields give way to rough grass round the building, softly, with a few trees.
  meadow(K, F) { K.blob(F.b[0], F.b[1], .92 * F.s, 0x76804a, .45, { rough: .12, soft: .16, edge: .12 }); K.blob(F.b[0], F.b[1], .74 * F.s, 0x6f7a3e, .5, { rough: .08, soft: .05, edge: .05 });
    return () => { for (let i = 0; i < 9; i++) { const t = i / 9 * TAU + .3, r = .86 * F.s * K.rr(.95, 1.08), x = F.b[0] + Math.cos(t) * r, y = F.b[1] + Math.sin(t) * r; if (K.free(x, y, .02)) K.tree(x, y, K.rr(.03, .042), 'round'); } }; },
  // A walled hex: the plot echoes the tile's own shape, a low stone wall round it, a gateway.
  hex(K, F, gate) { const R = .82 * F.s, P = Array.from({ length: 6 }, (_, i) => { const t = TAU / 12 + i * TAU / 6; return [F.b[0] + Math.cos(t) * R, F.b[1] + Math.sin(t) * R]; }); K.poly(P, 0x6f7a3e, .5);
    return () => { const d = edgeDots(P, .03, (x, y) => Math.hypot(x - gate[0], y - gate[1]) < .07); for (let i = 0; i + 1 < d.length; i++) if (Math.hypot(d[i + 1][0] - d[i][0], d[i + 1][1] - d[i][1]) < .045) K.wall([d[i], d[i + 1]], .014, .006, { roof: 0x9a958a, wall: 0x7f7a70 }); }; },
};
const plotted = (style, key, m, seed = 5) => ({ ...base, seed, build(K) {
  const F = fit(m), r = .64 * F.s, S = sidesOf(m);
  lay(K, m, F.j, true, { b: F.b, r: F.s + .04 }); // the arms keep clear of the plot's corners
  const front = turn(F, 0, (style === 'hex' ? .82 : .66) * F.s), edge = STYLES[style](K, F, front);
  // The drive: from the junction (or the road's end) to the plot's gate.
  if (S.length) { const q = K.line([F.j, [(F.j[0] + front[0]) / 2, (F.j[1] + front[1]) / 2], front, turn(F, 0, .45 * F.s)], .04, 0x8e8578, 1, { clear: 1.4 }); }
  T[key].build(sub(K, F.b[0], F.b[1], F.s, F.a)); edge(); K.take(F.b[0], F.b[1], .9 * F.s); country(K, m); outline(K); } });
// Farmland's plot edge, by its ground; the other sets' are SET_EDGES below.
export const EDGE_OF = { grass_a: 'hedge' };
// Every building fitted to every layout on farmland, in its hedged lot: fit_<key>_<layout index>.
for (const key of Object.keys(T).filter(k => /^(x_|bfarm_|fac_|pow_|mine_)/.test(k))) LAYOUTS.forEach((m, i) => { layouts['fit_' + key + '_' + String(i).padStart(2, '0')] = plotted(EDGE_OF[base.ground], key, m, 5 + i); });
// The trial (plot_<style>_...), kept for comparison.
for (const st of Object.keys(STYLES)) { [0, 2, 4, 7].forEach(i => { layouts['plot_' + st + '_depot_' + String(i).padStart(2, '0')] = plotted(st, 'x_depot', LAYOUTS[i]); }); layouts['plot_' + st + '_chemical_07'] = plotted(st, 'x_chemical', LAYOUTS[7]); }

// Each tile set's plot edge (Ben, 2026-12-21: "similar decal for other terrain types"; all fifteen taken as drawn).
// The plot is the hedged lot's shape; its fill is the set's own worn ground; its boundary is a thing
// of the set's own material. edge_<set>_depot_<layout>.
const dotsOf = (P, gap, gate) => edgeDots(P, gap, (x, y) => Math.hypot(x - gate[0], y - gate[1]) < .07);
const wallE = (roof, wall, h = .014, w = .006, gap = .03) => (K, P, gate) => { const d = dotsOf(P, gap, gate); for (let i = 0; i + 1 < d.length; i++) if (Math.hypot(d[i + 1][0] - d[i][0], d[i + 1][1] - d[i][1]) < gap * 1.5) K.wall([d[i], d[i + 1]], h, w, { roof, wall }); };
const fenceE = (post, rail, h = .022, gap = .035, rails = 2) => (K, P, gate) => { const d = dotsOf(P, gap, gate); d.forEach(p => K.beam([...p, 0], [...p, h], .0028, post)); for (let i = 0; i + 1 < d.length; i++) if (Math.hypot(d[i + 1][0] - d[i][0], d[i + 1][1] - d[i][1]) < gap * 1.5) for (let r = 1; r <= rails; r++) K.beam([...d[i], h * r / (rails + .3)], [...d[i + 1], h * r / (rails + .3)], .0016, rail); };
const bushE = (kind, gap = .026, r0 = .016, r1 = .022) => (K, P, gate) => dotsOf(P, gap, gate).forEach(([x, y]) => K.tree(x, y, K.rr(r0, r1), kind));
const slatE = (col, h = .02, gap = .012) => (K, P, gate) => dotsOf(P, gap, gate).forEach(p => K.beam([...p, 0], [...p, h * K.rr(.85, 1.1)], .0035, col));
const both = (...fs) => (K, P, gate) => fs.forEach(f => f(K, P, gate));
export const SET_EDGES = {
  crags:   { ground: 'rocky_a', fill: 0x7c7a62, name: 'Rocky', edge: wallE(0x9a958a, 0x76726a, .016, .007), what: 'a dry-stone wall of the crags\' grey stone' },
  mesas:   { ground: 'barren_a', fill: 0xa08868, name: 'Barren', edge: wallE(0xa8865c, 0x8c6c48, .012, .012, .028), what: 'a low bank of the mesas\' banded earth' },
  savanna: { ground: 'new_savanna', fill: 0xa89a5c, plant: 'acacia', name: 'Savanna', edge: bushE('acacia', .03, .018, .026), what: 'a thorn-bush boma of low acacias' },
  gullies: { ground: 'scrub_a', fill: 0x8f8460, name: 'Scrub', edge: fenceE(0x5a4a3a, 0x8a8a86, .02, .04, 3), what: 'a post-and-wire fence' },
  oldwood: { ground: 'forest_a', fill: 0x5f6a3a, plant: 'round', name: 'Forest', edge: fenceE(0x6a5238, 0x7a5e40, .02, .045, 2), what: 'a split-rail fence of the wood\'s own timber' },
  jungle:  { ground: 'forest_b', fill: 0x5a6a34, plant: 'jungle', name: 'Jungle', edge: slatE(0x9aa060, .03, .011), what: 'a close bamboo fence' },
  pools:   { ground: 'marsh_b', fill: 0x6a6c44, name: 'Marsh', edge: both(wallE(0x5f5a3a, 0x4f4a30, .01, .014, .028), bushE('hedge', .03, .01, .014)), what: 'a raised earth dyke, reeds along it' },
  dunes:   { ground: 'dunes_a', fill: 0xc0a070, name: 'Dunes', edge: slatE(0x6a5236, .018, .013), what: 'a slatted sand fence' },
  salt:    { ground: 'salt_a', fill: 0xd8d2c2, name: 'Salt flat', edge: wallE(0xeeeae0, 0xc8c2b4, .012, .008), what: 'a low wall of cut salt blocks' },
  cone:    { ground: 'volcanic_b', fill: 0x5a5450, name: 'Volcanic', edge: wallE(0x3a3836, 0x2a2826, .016, .008), what: 'a black basalt wall' },
  ash:     { ground: 'ash_a', fill: 0x8a8682, name: 'Ash', edge: wallE(0xa8a49c, 0x86827c, .014, .007), what: 'a wall of grey cinder blocks' },
  nodules: { ground: 'metallic_a', fill: 0x7a746a, name: 'Metallic', edge: fenceE(0x9aa0a8, 0xb8bcc2, .026, .032, 4), what: 'a chain-link fence on steel posts' },
  craters: { ground: 'regolith_a', fill: 0x9a968e, name: 'Regolith', edge: wallE(0xa8a49c, 0x8a867e, .01, .016, .028), what: 'a berm of bulldozed regolith' },
  snow:    { ground: 'snow_b', fill: 0xd8dcdc, name: 'Snow', edge: slatE(0xb84a32, .022, .014), what: 'a red slatted snow fence' },
  ice:     { ground: 'ice_c', fill: 0xc8dce4, name: 'Ice', edge: wallE(0xe4f0f4, 0xb4ccd6, .016, .008), what: 'a wall of cut ice blocks' },
};
const plottedSet = (set, key, m, seed = 5) => { const E = SET_EDGES[set]; return { ...base, ground: E.ground, bare: E.fill, seed, build(K) {
  SIDE = { verge: E.fill, plant: E.plant ?? null }; const F = fit(m), S = sidesOf(m); lay(K, m, F.j, true, { b: F.b, r: F.s + .04 });
  const front = turn(F, 0, .66 * F.s), P = roundRect(F, .74 * F.s, .66 * F.s, .1 * F.s); K.poly(P, E.fill, .55);
  if (S.length) K.line([F.j, [(F.j[0] + front[0]) / 2, (F.j[1] + front[1]) / 2], front, turn(F, 0, .45 * F.s)], .04, 0x8e8578, 1, { clear: 1.4 });
  T[key].build(sub(K, F.b[0], F.b[1], F.s, F.a)); SIDE = { verge: 0x6f7a3e, plant: 'hedge' }; E.edge(K, P, front); K.take(F.b[0], F.b[1], .9 * F.s); outline(K); } }; };
for (const set of Object.keys(SET_EDGES)) for (const i of [4, 7]) layouts['edge_' + set + '_depot_' + String(i).padStart(2, '0')] = plottedSet(set, 'x_depot', LAYOUTS[i]);

// The shipped ground drawings (Ben, 2026-12-21: one rectangle for every building, two forms per
// layout). gnd_<set>_<layout>_open: the set's ground with the layout's roads; gnd_<set>_<layout>_plot:
// the same with the one plot, its edge, yard and drive, empty for a building image set in at the bake.
export const PLOT_S = .45; // the plot is 0.74 x 0.66 of this, half-extents: 0.33 x 0.30 of the hex radius
SET_EDGES.fields = { ground: 'grass_a', fill: 0x6f7a3e, name: 'Farmland', plant: 'hedge', edge: bushE('hedge', .024, .016, .021), what: 'a hedge' };
export const fitPlot = m => { const F = fit(m); return { ...F, s: PLOT_S }; };
export const roundRectAt = (F, hw, hd, r) => roundRect(F, hw, hd, r), turnAt = (F, x, y) => turn(F, x, y);
const ground = (set, m, withPlot, seed) => { const E = SET_EDGES[set], farm = set === 'fields'; return { ...base, ground: E.ground, bare: E.fill, seed, build(K) {
  SIDE = { verge: E.fill, plant: E.plant ?? null }; const F = fitPlot(m), S = sidesOf(m);
  lay(K, m, withPlot ? F.j : [0, 0], true, withPlot ? { b: F.b, r: F.s + .04 } : null);
  if (withPlot) { const front = turn(F, 0, .66 * F.s), P = roundRect(F, .74 * F.s, .66 * F.s, .1 * F.s); K.poly(P, E.fill, .55);
    if (S.length) K.line([F.j, [(F.j[0] + front[0]) / 2, (F.j[1] + front[1]) / 2], front, turn(F, 0, .45 * F.s)], .04, 0x8e8578, 1, { clear: 1.4 });
    SIDE = { verge: 0x6f7a3e, plant: 'hedge' }; E.edge(K, P, front); K.take(F.b[0], F.b[1], .9 * F.s); }
  SIDE = { verge: 0x6f7a3e, plant: 'hedge' }; if (farm) country(K, m); outline(K); } }; };
for (const set of Object.keys(SET_EDGES)) LAYOUTS.forEach((m, i) => { for (const p of [0, 1]) layouts['gnd_' + set + '_' + String(i).padStart(2, '0') + (p ? '_plot' : '_open')] = ground(set, m, p, 21 + i); });

// Every building refitted to fill the one plot (Ben, 2026-12-21: "recreate building assets for each
// building, considering we're now filling a rectangle"). Its core - what stands and its hard yards,
// measured by footprint.mjs - is centred and scaled evenly (never stretched) to the plot less a margin;
// what falls outside the plot is not drawn, and washes and yards are held inside it.
const INNER = [.68, .60]; // of the plot's half-extents .74 x .66, in the plot's own units
export function fill(key) { const b = footprint(key, true), cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2, hw = Math.max(.05, (b.x1 - b.x0) / 2), hd = Math.max(.05, (b.y1 - b.y0) / 2);
  const k = Math.min(INNER[0] / hw, INNER[1] / hd, 1.8); return { cx, cy, k, cover: (hw * k * hd * k) / (INNER[0] * INNER[1]) }; }
import { RECT } from './rect_looks.js';
export const placeIn = (K, key, F) => { if (RECT[key]) { const inside = (x, y) => Math.abs(x) <= .72 && Math.abs(y) <= .64; return RECT[key](sub(K, F.b[0], F.b[1], F.s, F.a, inside)); }
   const f = fill(key), s = F.s * f.k, ca = Math.cos(F.a), sa = Math.sin(F.a), dx = -f.cx * s, dy = -f.cy * s;
  const ox = F.b[0] + dx * ca - dy * sa, oy = F.b[1] + dx * sa + dy * ca, inside = (x, y) => Math.abs(x - f.cx) * f.k <= .72 && Math.abs(y - f.cy) * f.k <= .64;
  T[key].build(sub(K, ox, oy, s, F.a, inside, .64 / f.k)); };
const inPlot = (set, key, m, seed = 5) => { const g = ground(set, m, true, seed), E = SET_EDGES[set]; return { ...g, build(K) { g.build(K); SIDE = { verge: E.fill, plant: E.plant ?? null }; placeIn(K, key, fitPlot(m)); SIDE = { verge: 0x6f7a3e, plant: 'hedge' }; } }; };
for (const key of BUILDINGS) layouts['bld2_' + key] = inPlot('fields', key, LAYOUTS[4]);

// The shipped building asset (BL-1957; Ben, 2026-12-22: "transparent building images at 256 px").
// One per building type, set-free: drawn in the plot's own frame (centre 0, front +y, 1 unit = one
// plot unit), its yards worn toward a neutral ground so every set's yard shows through the same.
export const NEUTRAL_YARD = 0x7a7462;
export function drawAsset(K, key) { const was = SIDE; SIDE = { verge: NEUTRAL_YARD, plant: null }; try { placeIn(K, key, { b: [0, 0], a: 0, s: 1 }); } finally { SIDE = was; } }

// A tile set's plot asset (BL-1957; Ben, 2026-12-22: "Export and build"): the plot's cleared yard
// and the set's own edge round it, gateway toward +y, nothing else - the game draws the roads and
// the set's ground and stands this where its road plan puts the building. Drawn at the plot's mock
// size (PLOT_S hex radii), so the edge's posts and stones keep the size Ben ruled.
export const PLOT_SETS = Object.keys(SET_EDGES);
export function drawPlot(K, set) { const E = SET_EDGES[set], F = { b: [0, 0], a: 0, s: PLOT_S }, s = PLOT_S, P = roundRect(F, .74 * s, .66 * s, .1 * s);
  K.poly(P, E.fill, .55); E.edge(K, P, turn(F, 0, .66 * s)); }
