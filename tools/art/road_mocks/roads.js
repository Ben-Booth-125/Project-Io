// The road and rail mocks: each names a ruled ground (a tile mock) and paints its routes over the
// town kit. 1 unit = a hex's radius; the camera looks at the middle tile.
import { tint } from './kit.js';
import { layouts } from './layouts.js';
const TAU = Math.PI * 2;
// Every mock frames one tile close up.
const CLOSE = 3.0;
// Routes across the middle tile, edge to edge, bending a little.
const ACROSS = [[-4.4, .55], [-2, .4], [-.8, .12], [0, 0], [.9, -.2], [2.2, -.42], [4.4, -.5]];
const DOWN = [[.35, -3.9], [.2, -1.6], [-.05, -.55], [0, 0], [.15, .7], [-.1, 1.6], [.05, 2.9]];
const BEND = [[-4.4, -.9], [-2.2, -.7], [-1, -.2], [-.2, .35], [.6, .55], [1.6, .4], [4.4, .9]];

// The land around: a farmstead and a few trees, so a route has things to pass.
const farm = (K, x, y, rot = 0) => { if (!K.free(x, y, .17)) return; K.rect(x, y, .14, .10, rot, 0x8f8466, .85, { clear: 1 }); K.gable(x, y - .02, .07, .04, .05, .045, { rot, roof: 0x8a4a36, wall: 0xd6ccb4 }); K.gable(x + .07, y + .05, .05, .03, .04, .035, { rot: rot + Math.PI / 2, roof: 0x6b6762, wall: 0x8c3f30 }); K.take(x, y, .16); };
const copse = (K, x, y, n, r, kind = 'round') => K.scatter(n, x, y, r, .03, (a, b) => K.tree(a, b, K.rr(.025, .04), kind));
const country = (K, kind = 'round') => { farm(K, -.7, -.62, .3); farm(K, .78, .62, -.2); copse(K, .9, -.7, 12, .22, kind); copse(K, -.95, .6, 10, .2, kind); };
// Twin rails on sleepers in a ballast bed, along an already smoothed path.
const track = (K, q, o = {}) => {
  K.line(q, .052, o.bed ?? 0x8b8478, .95, { straight: 1 }); K.line(q, .036, 0x4f3f32, .95, { straight: 1, dash: [.005, .009] });
  for (const d of [-.0095, .0095]) K.line(K.off(q, d), .0038, 0x8e9196, 1, { straight: 1 });
};
// Standing parts along a path every gap, offset sideways by d: f(x, y, heading).
const every = (q, gap, d, f) => { let s = 0; for (let i = 0; i < q.length - 1; i++) { const a = q[i], b = q[i + 1], L = Math.hypot(b[0] - a[0], b[1] - a[1]); if (!L) continue; const ux = (b[0] - a[0]) / L, uy = (b[1] - a[1]) / L; while (s < L) { f(a[0] + ux * s - uy * d, a[1] + uy * s + ux * d, Math.atan2(uy, ux)); s += gap; } s -= L; } };
const inView = (x, y) => Math.abs(x) < 2.6 && y > -1.9 && y < 1.7;
// A low line of posts and rails: a fence, a barrier, a wall.
const rail = (K, q, d, h, col, gap = .05, post = .0025) => { const P = []; every(q, gap, d, (x, y) => { if (inView(x, y)) P.push([x, y]); }); for (let i = 0; i < P.length; i++) { K.beam([...P[i], 0], [...P[i], h], post, col); if (i && Math.hypot(P[i][0] - P[i - 1][0], P[i][1] - P[i - 1][1]) < gap * 1.5) K.beam([...P[i - 1], h], [...P[i], h], post * .8, col); } };
const pole = (K, x, y, h, col = 0x5a4a3a) => { K.beam([x, y, 0], [x, y, h], .0035, col); K.beam([x - .012, y, h * .92], [x + .012, y, h * .92], .002, col); };
const dryWall = (K, q, d) => { const s = K.off(q, d).filter(([x, y]) => inView(x, y)); for (let i = 0; i < s.length - 2; i += 2) K.wall([s[i], s[i + 2]], .016, .007, { roof: 0x9a958a, wall: 0x7f7a70 }); };
// A river across the tile, with banks.
const river = (K, pts, w) => { const q = K.smooth(pts); K.line(q, w * 1.6, 0x6f6a48, .6, { straight: 1, clear: 1 }); K.water(q, w); return q; };
// Where a straight crossing of a river stands: the deck from a to b, at height z.
const deck = (K, a, b, z, w, col, o = {}) => { K.beam([...a, z], [...b, z], w, col, { abs: 1, wz: o.thick ?? .004 }); if (o.parapet) for (const s of [-1, 1]) { const dx = b[0] - a[0], dy = b[1] - a[1], L = Math.hypot(dx, dy), nx = -dy / L * w * s, ny = dx / L * w * s; K.beam([a[0] + nx, a[1] + ny, z + .008], [b[0] + nx, b[1] + ny, z + .008], .003, o.parapet, { abs: 1, wz: .006 }); } };
// The step: the low tile lies D under the high one, south of a gently bending edge.
const D = .22, cy = x => .1 + .08 * Math.sin(x * 1.3 + .4);
const low = K => { const e = []; for (let x = -4.6; x <= 4.6; x += .05) e.push([x, cy(x)]); K.sink([...e, [4.6, 3.3], [-4.6, 3.3]], D); };
const lerp = (a, b, t) => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t];

export const roads = {
  // ---- Track: dirt between farms
  track_a: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7e7a4c, build(K) { // twin ruts
    const q = K.line(ACROSS, .06, 0x8c8456, .55, { clear: 1, blur: .01 }); for (const d of [-.014, .014]) K.line(K.off(q, d), .011, 0x7d6a4c, .9, { straight: 1, blur: .002 });
    const s = K.line(DOWN, .05, 0x8c8456, .5, { clear: 1, blur: .01 }); for (const d of [-.012, .012]) K.line(K.off(s, d), .010, 0x7d6a4c, .9, { straight: 1, blur: .002 }); country(K); } },
  track_b: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x86804e, build(K) { // packed earth lane
    for (const r of [ACROSS, DOWN]) { const q = K.line(r, .075, 0x8f8a58, .45, { clear: 1, blur: .015 }); K.line(q, .04, 0xa8946c, .95, { straight: 1, blur: .003 }); } country(K); } },
  track_c: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x5f6a38, build(K) { // sunken lane between hedges
    for (const r of [ACROSS, DOWN]) { const q = K.line(r, .04, 0x9a8866, .95, { clear: 1.6, dig: .025, take: 1 }); for (const sd of [-1, 1]) every(K.off(q, .045 * sd), .026, 0, (x, y) => { if (inView(x, y) && Math.hypot(x, y) > .07) K.tree(x, y, K.rr(.018, .024), 'hedge'); }); }
    country(K); } },
  // ---- Road: the country road
  road_a: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7d7c4e, build(K) { // gravel, verges and ditches
    for (const r of [ACROSS, BEND]) { const q = K.line(r, .11, 0x86864e, .5, { clear: 1, blur: .01, take: 1 }); for (const d of [-.045, .045]) K.line(K.off(q, d), .009, 0x3a4630, .85, { straight: 1, dig: .006 }); K.line(q, .052, 0xa7a18f, .97, { straight: 1, blur: .002 }); }
    country(K); } },
  road_b: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7a8046, build(K) { // tarmac and an avenue
    for (const r of [ACROSS, BEND]) { const q = K.line(r, .085, 0x84864c, .5, { clear: 1, blur: .008, take: 1 }); K.line(q, .052, 0x56585b, 1, { straight: 1 }); for (const d of [-.022, .022]) K.line(K.off(q, d), .0028, 0xd8d6cc, .9, { straight: 1 });
      for (const sd of [-1, 1]) every(q, .1, .075 * sd, (x, y) => { if (inView(x, y) && K.free(x, y, .03)) K.tree(x, y, .036, 'round'); }); }
    country(K); } },
  road_c: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x82804e, build(K) { // cobbles between dry-stone walls
    for (const r of [ACROSS, BEND]) { const q = K.line(r, .09, 0x8a8a52, .45, { clear: 1, blur: .008, take: 1 }); K.line(q, .052, 0x8e8578, 1, { straight: 1 }); K.line(q, .046, 0x6f6a62, .5, { straight: 1, dash: [.004, .006] }); for (const sd of [-1, 1]) dryWall(K, q, .05 * sd); }
    country(K); } },
  // ---- Highway: between cities
  hwy_a: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7a7c48, build(K) { // one wide carriageway
    const q = K.line(ACROSS, .13, 0x84844c, .5, { clear: 1.1, blur: .01, take: 1 }); K.line(q, .095, 0xa29d90, 1, { straight: 1 }); K.line(q, .078, 0x4c4e52, 1, { straight: 1 });
    for (const d of [-.034, .034]) K.line(K.off(q, d), .003, 0xdcd8cc, .9, { straight: 1 }); K.line(q, .0035, 0xe8dcae, .95, { straight: 1, dash: [.03, .03] });
    const s = K.line(DOWN, .06, 0x56585b, 1, { clear: 1.4, take: 1 }); for (const d of [-.024, .024]) K.line(K.off(s, d), .0026, 0xd8d6cc, .85, { straight: 1 }); country(K); } },
  hwy_b: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7a7c48, build(K) { // dual carriageway, median and barriers
    const q = K.line(ACROSS, .2, 0x84844c, .5, { clear: 1.05, blur: .01, take: 1 }); K.line(q, .05, 0x5f7a3a, .9, { straight: 1 });
    for (const sd of [-1, 1]) { const c = K.off(q, .05 * sd); K.line(c, .06, 0x4c4e52, 1, { straight: 1 }); for (const d of [-.026, .026]) K.line(K.off(c, d), .0028, 0xdcd8cc, .9, { straight: 1 }); K.line(c, .003, 0xdcd8cc, .8, { straight: 1, dash: [.02, .03] }); rail(K, q, .022 * sd, .012, 0xb8bcc0, .045, .0018); }
    country(K); } },
  hwy_c: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7a7c48, build(K) { // motorway with a junction and lamps
    const q = K.line(ACROSS, .2, 0x84844c, .5, { clear: 1.05, blur: .01, take: 1 }); K.line(q, .05, 0x5f7a3a, .9, { straight: 1 });
    for (const sd of [-1, 1]) { const c = K.off(q, .05 * sd); K.line(c, .06, 0x4c4e52, 1, { straight: 1 }); for (const d of [-.026, .026]) K.line(K.off(c, d), .0028, 0xdcd8cc, .9, { straight: 1 }); K.line(c, .003, 0xdcd8cc, .8, { straight: 1, dash: [.02, .03] }); }
    every(q, .2, 0, (x, y) => { if (inView(x, y)) { K.beam([x, y, 0], [x, y, .07], .003, 0x8a9096); K.beam([x - .03, y, .07], [x + .03, y, .07], .002, 0x8a9096); } });
    const loop = (sx, sy) => K.line([[.9 * sx, -.28 * sy], [.55 * sx, -.45 * sy], [.35 * sx, -.8 * sy], [.3 * sx, -1.3 * sy]].map(([x, y]) => [x, y + (sy > 0 ? -.08 : .02)]), .045, 0x4c4e52, 1, { clear: 1.4 });
    loop(1, 1); loop(-1, -1); K.line([[.3, -3.9], [.28, -1.3], [.1, -.3], [-.1, .4], [-.3, 1.3], [-.3, 2.9]], .055, 0x56585b, 1, { clear: 1.4 }); country(K); } },
  // ---- Rail
  rail_a: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7c7a4c, build(K) { // ballast, sleepers, rails
    const q = K.smooth(BEND, 14); K.line(q, .09, 0x84844c, .4, { straight: 1, clear: 1, blur: .01, take: 1 }); track(K, q); country(K); } },
  rail_b: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7c7a4c, build(K) { // a fenced line with telegraph poles
    const q = K.smooth(BEND, 14); K.line(q, .15, 0x7c8048, .5, { straight: 1, clear: 1, blur: .01, take: 1 }); track(K, q); for (const sd of [-1, 1]) rail(K, q, .07 * sd, .012, 0x6e5a44, .06);
    const P = []; every(q, .26, -.05, (x, y) => { if (inView(x, y)) { pole(K, x, y, .08); P.push([x, y]); } }); for (let i = 1; i < P.length; i++) for (const d of [-.01, .01]) K.beam([P[i - 1][0] + d, P[i - 1][1], .074], [P[i][0] + d, P[i][1], .074], .0007, 0x2a2a2a);
    K.line([[-.25, -3.9], [-.2, -1.2], [.05, -.3], [.15, .5], [0, 2.9]], .04, 0xa8946c, .95, { clear: 1.5 }); K.rect(.02, .25, .03, .05, .4, 0x9c9a92, 1); country(K); } },
  rail_c: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7c7a4c, build(K) { // double track under wires
    const q = K.smooth(BEND, 14); K.line(q, .19, 0x7c8048, .45, { straight: 1, clear: 1, blur: .01, take: 1 }); K.line(q, .13, 0x8b8478, .95, { straight: 1 }); for (const sd of [-1, 1]) track(K, K.off(q, .032 * sd));
    every(q, .22, 0, (x, y, h) => { if (!inView(x, y)) return; const nx = -Math.sin(h), ny = Math.cos(h), m = [x + nx * .075, y + ny * .075]; K.beam([...m, 0], [...m, .085], .0035, 0x7a8086); K.beam([...m, .08], [x - nx * .05, y - ny * .05, .08], .002, 0x7a8086); });
    for (const sd of [-1, 1]) { const w = K.off(q, .032 * sd).filter(([x, y]) => inView(x, y)); for (let i = 0; i < w.length - 3; i += 3) K.beam([...w[i], .072], [...w[i + 3], .072], .0006, 0x222222); }
    country(K); } },
  // ---- Bridges: a road and a line over a river
  bridge_a: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7a7c4a, build(K) { // today's rule: the deck and its shadow
    river(K, [[-.6, -3.9], [-.4, -1], [.1, 0], [.3, 1], [.1, 2.9]], .32); const z = .30 + .012;
    K.line([[-4.4, -.1], [-1.6, -.05], [-.35, 0]], .05, 0xa7a18f, 1, { clear: 1.5 }); K.line([[.55, 0], [1.6, -.05], [4.4, -.2]], .05, 0xa7a18f, 1, { clear: 1.5 }); deck(K, [-.38, 0], [.58, 0], z, .025, 0xa7a18f);
    const r = K.smooth([[-4.4, .9], [-1.5, .75], [-.2, .62], [1.5, .55], [4.4, .4]], 14); { const t = r.filter(([x]) => x < -.15 || x > .7); K.line(t, .09, 0x84844c, .4, { straight: 1, clear: 1, blur: .01 }); track(K, t); } deck(K, [-.18, .62], [.72, .58], z + .004, .03, 0x6e6a62);
    country(K); } },
  bridge_b: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7a7c4a, build(K) { // stone arches
    river(K, [[-.6, -3.9], [-.4, -1], [.1, 0], [.3, 1], [.1, 2.9]], .32); const z = .30 + .05;
    K.line([[-4.4, -.1], [-1.6, -.05], [-.42, 0]], .05, 0xa7a18f, 1, { clear: 1.5 }); K.line([[.62, 0], [1.6, -.05], [4.4, -.2]], .05, 0xa7a18f, 1, { clear: 1.5 });
    const arches = (a, b, n, zz, w, stone) => { deck(K, a, b, zz, w, tint(stone, 1.1), { thick: .012, parapet: stone }); for (let i = 1; i < n; i++) { const [x, y] = lerp(a, b, i / n); K.box(x, y, .018, w * 1.1, zz - .2, { flat: .2, roof: stone, wall: stone }); }
      for (let i = 0; i < n; i++) for (let k = 0; k < 6; k++) { const t0 = (i + k / 6) / n, t1 = (i + (k + 1) / 6) / n; const pa = lerp(a, b, t0), pb = lerp(a, b, t1), ya = zz - .02 - .04 * (1 - Math.sin(k / 6 * Math.PI)), yb = zz - .02 - .04 * (1 - Math.sin((k + 1) / 6 * Math.PI)); for (const s of [-1, 1]) K.beam([pa[0], pa[1] + w * s, ya], [pb[0], pb[1] + w * s, yb], .006, tint(stone, .9), { abs: 1, wz: .006 }); } };
    arches([-.45, 0], [.65, 0], 4, z, .028, 0x9a9182);
    const r = K.smooth([[-4.4, .9], [-1.5, .75], [-.2, .62], [1.5, .55], [4.4, .4]], 14); { const t = r.filter(([x]) => x < -.2 || x > .75); K.line(t, .09, 0x84844c, .4, { straight: 1, clear: 1, blur: .01 }); track(K, t); } arches([-.22, .62], [.78, .58], 4, z + .01, .032, 0x8a8172);
    country(K); } },
  bridge_c: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7a7c4a, build(K) { // by kind: timber, stone, steel
    river(K, [[-.6, -3.9], [-.4, -1], [.1, 0], [.3, 1], [.1, 2.9]], .32); const z = .30;
    // A Track on a timber trestle, to the north.
    K.line([[-4.4, -.75], [-1.5, -.65], [-.52, -.6]], .036, 0xa8946c, 1, { clear: 1.5 }); K.line([[.46, -.62], [1.5, -.7], [4.4, -.9]], .036, 0xa8946c, 1, { clear: 1.5 }); deck(K, [-.55, -.6], [.5, -.62], z + .03, .02, 0x8a6a48, { thick: .005 });
    for (let i = 1; i < 7; i++) { const [x, y] = lerp([-.55, -.6], [.5, -.62], i / 7); for (const s of [-1, 1]) K.beam([x, y + .016 * s, z - .2], [x, y + .016 * s, z + .028], .004, 0x6b4f36, { abs: 1 }); K.beam([x, y - .02, z + .012], [x, y + .02, z + .012], .003, 0x6b4f36, { abs: 1 }); }
    // A Road on stone piers in the middle.
    K.line([[-4.4, -.1], [-1.6, -.05], [-.42, 0]], .05, 0xa7a18f, 1, { clear: 1.5 }); K.line([[.62, 0], [1.6, -.05], [4.4, -.2]], .05, 0xa7a18f, 1, { clear: 1.5 }); deck(K, [-.45, 0], [.65, 0], z + .045, .028, 0xa39c8e, { thick: .01, parapet: 0x8f8778 });
    for (let i = 1; i < 4; i++) { const [x, y] = lerp([-.45, 0], [.65, 0], i / 4); K.box(x, y, .016, .034, z + .035 - .2, { flat: .2, roof: 0x8f8778, wall: 0x8f8778 }); }
    // The line on a steel truss to the south.
    const r = K.smooth([[-4.4, .9], [-1.5, .75], [-.2, .62], [1.5, .55], [4.4, .4]], 14); { const t = r.filter(([x]) => x < -.2 || x > .75); K.line(t, .09, 0x84844c, .4, { straight: 1, clear: 1, blur: .01 }); track(K, t); }
    const a = [-.22, .62], b = [.78, .58], zz = z + .03, w = .03, n = 6, col = 0x7a5a48; deck(K, a, b, zz, w, 0x5d5a56, { thick: .008 });
    for (const s of [-1, 1]) { const at = (t, h) => { const [x, y] = lerp(a, b, t); return [x, y + w * s, zz + h]; }; K.beam(at(0, .06), at(1, .06), .004, col, { abs: 1 }); K.beam(at(0, 0), at(1, 0), .004, col, { abs: 1 });
      for (let i = 0; i <= n; i++) { K.beam(at(i / n, 0), at(i / n, .06), .003, col, { abs: 1 }); if (i < n) K.beam(at(i / n, i % 2 ? .06 : 0), at((i + 1) / n, i % 2 ? 0 : .06), .003, col, { abs: 1 }); } }
    country(K); } },
  // ---- Cliffs: tiles lie level, so a route meets a step between a high tile and a low one
  hill_a: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7d7c4e, build(K) { // a ramp cut back into the high tile
    low(K); for (let i = 0; i < 48; i++) { const y0 = cy(0) - i * .0125; K.sink([[-.11, y0 + .006], [.11, y0 + .006], [.11, y0 - .0125], [-.11, y0 - .0125]], D * (1 - (i + .5) / 48) / 48 * 48, .004); }
    for (const sd of [-1, 1]) K.wall([[.105 * sd, cy(0) + .01], [.105 * sd, cy(0) - .58]], .012, .006, { roof: 0x9a958a, wall: 0x7f7a70 });
    K.line([[0, -3.9], [0, -.6], [0, cy(0)], [.05, .9], [-.1, 2.9]], .05, 0xa7a18f, 1, { straight: 1, clear: 1.6 }); country(K); } },
  hill_b: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7d7c4e, build(K) { // a ledge up the cliff face
    low(K); const A = [-.75, cy(-.75) + .07], B = [.35, cy(.35) - .05];
    K.beam([...A, 0], [...B, 0], .03, 0x9d978a, { wz: .012 }); K.beam([A[0], A[1] + .03, .014], [B[0], B[1] + .03, .014], .004, 0x8a8478, { wz: .008 });
    K.line([[-4.4, .7], [-1.6, .55], [-1, .42], A], .05, 0xa7a18f, 1, { clear: 1.6 }); K.line([B, [.8, -.2], [1.6, -.45], [4.4, -.6]], .05, 0xa7a18f, 1, { clear: 1.6 }); country(K); } },
  hill_c: { ground: 'grass_a', k: 0, off: [.3, .1], lev: .30, dist: CLOSE, bare: 0x7d7c4e, build(K) { // the line held level on a viaduct
    low(K); const n = 10, x0 = -.15, x1 = 1.35, at = i => { const x = x0 + (x1 - x0) * i / n; return [x, .02 + .08 * Math.sin(x * 1.3 + .4) * 0 + cy(x) + .35 * i / n]; };
    const up = K.smooth([[-4.4, -.9], [-2, -.6], [-.9, -.25], [x0, cy(x0) - .02]], 14); K.line(up, .09, 0x84844c, .4, { straight: 1, clear: 1, blur: .01 }); track(K, up);
    for (let i = 0; i < n; i++) { const p = at(i), q = at(i + 1), h0 = D * (1 - i / n), h1 = D * (1 - (i + 1) / n); K.beam([...p, h0], [...q, h1], .03, 0x8b8478, { wz: .006 }); if (i) K.box(p[0], p[1], .014, .028, h0 - .006, { rot: .23, roof: 0x9a9182, wall: 0x9a9182 }); }
    const dn = K.smooth([at(n), [1.9, .75], [2.6, .9], [4.4, 1.1]], 14); K.line(dn, .09, 0x84844c, .4, { straight: 1, clear: 1, blur: .01 }); track(K, dn);
    K.line([[-4.4, .9], [-1.5, .8], [-.4, .55], [.5, .9], [1.2, 1.4], [1.4, 2.9]], .045, 0xa7a18f, 1, { clear: 1.6 }); country(K); } },
};
// BL-1957: farmland's road layouts and buildings on roaded farmland (layouts.js).
Object.assign(roads, layouts);
// The second ruling's mocks: road tiers, the river layer, settlements by size (presets.js).
import { presets } from './presets.js';
Object.assign(roads, presets);
