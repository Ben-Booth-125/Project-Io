// Building looks drawn for the one plot rectangle (BL-1957; Ben, 2026-12-22: "Draw all 14").
// Each draws in plot units: the plot is +-0.74 by +-0.66, its inner rectangle +-0.68 by +-0.60;
// the front (gateway) is +y and the drive comes in at x = 0, so the strip x in [-.1, .1], y > .44 is
// left clear. These replace the looks that were laid out as scattered pieces over a whole tile and
// read thin when scaled into the rectangle; every other look is still fitted by layouts.js fill().
import { ring, tint } from '../town_mocks/kit.js';
import { house, stack, boat, logs, lattice, heap, pipe, turned, RED } from '../town_mocks/towns.js';
const TAU = Math.PI * 2;
const slab = (K, x, y, hw, hd, c, al = .95) => K.rect(x, y, hw, hd, 0, c, al, { clear: 1 });
const fence = (K, x0, y0, x1, y1, gap = .12, col = 0x4a4844) => { // a fence round the rectangle, a gap at the front middle
  const run = q => K.line(q, .007, col, .9, { straight: 1 });
  run([[-gap, y1], [x0, y1], [x0, y0], [x1, y0], [x1, y1], [gap, y1]]);
  for (const [a, b] of [[[x0, y0], [x1, y0]], [[x0, y0], [x0, y1]], [[x1, y0], [x1, y1]]]) { const n = Math.round(Math.hypot(b[0] - a[0], b[1] - a[1]) / .09); for (let i = 0; i <= n; i++) { const x = a[0] + (b[0] - a[0]) * i / n, y = a[1] + (b[1] - a[1]) * i / n; K.cyl(x, y, .006, .05, { roof: col, wall: col, n: 6 }); } } };
const fir = (K, pts, r = .07) => pts.forEach(([x, y], i) => K.tree(x, y, r * (.85 + (i * 37 % 10) / 30), 'fir'));
const round = (K, pts, r = .07) => pts.forEach(([x, y], i) => K.tree(x, y, r * (.85 + (i * 37 % 10) / 30), 'round'));
const jack = (K, x, y, r, g = 1.8) => { const T = turned(x, y, r), G = v => v * g; K.blob(x, y, G(.07), 0x7a6a52, .9); K.box(...T(0, 0), G(.04), G(.014), G(.012), { rot: r, roof: 0x555a5e, wall: 0x4a4e52 }); K.beam([...T(0, 0), G(.012)], [...T(G(.005), 0), G(.07)], G(.006), 0x3c4044); K.beam([...T(G(-.06), 0), G(.07)], [...T(G(.06), 0), G(.075)], G(.007), 0x2f3236); K.box(...T(G(.07), 0), G(.012), G(.010), G(.018), { rot: r, z0: G(.06), roof: 0xc98f30, wall: 0xb07a28 }); K.box(...T(G(-.06), 0), G(.016), G(.012), G(.016), { rot: r, z0: G(.02), roof: 0x3c4044, wall: 0x3c4044 }); };
const hangar = (K, x, y, r, len) => { K.rect(x, y, r * 1.05, len * 1.05, 0, 0x6a7058, 1); for (let k = 0; k < 10; k++) { const a = k / 10 * Math.PI, b = (k + 1) / 10 * Math.PI, m = (a + b) / 2; K.box(x + Math.cos(m) * r, y, r * .17, len, Math.sin(m) * r, { roof: 0x7a8268, wall: 0x6a7058 }); } K.box(x, y + len, r * .9, .004, r * .9, { roof: 0x5a6048, wall: 0x4a5040 }); };
const turbine = (K, x, y, i, h = .62, b = .25) => { K.blob(x, y, .07, 0xb9c0c4, .9, { soft: .03 }); K.cyl(x, y, .018, h, { r2: .010, roof: 0xe9ecee, wall: 0xe9ecee }); K.box(x, y + .016, .016, .03, .022, { z0: h - .005, roof: 0xe9ecee, wall: 0xd8dcde }); for (let k = 0; k < 3; k++) { const a = i * 1.1 + k * TAU / 3; K.beam([x, y + .05, h + .01], [x + Math.cos(a) * b, y + .05, h + .01 + Math.sin(a) * b], .011, 0xf4f6f7, { wz: .004 }); } };
const crane = (K, x, y, a, h, jib) => { lattice(K, x, y, .026, h, .026, 0xd9a03c, 9); K.beam([x - Math.cos(a) * .12, y - Math.sin(a) * .12, h], [x + Math.cos(a) * jib, y + Math.sin(a) * jib, h], .014, 0xd9a03c); K.box(x - Math.cos(a) * .12, y - Math.sin(a) * .12, .035, .035, .04, { z0: h - .04, roof: 0x6f6d6a, wall: 0x5f5d5c }); const hx = x + Math.cos(a) * jib * .75, hy = y + Math.sin(a) * jib * .75; K.beam([hx, hy, h], [hx, hy, h * .45], .003, 0x2a2a2a); };

export const RECT = {
  // airbase: the runway along the back, a taxiway, three arched hangars on the apron, the tower
  x_airbase(K) {
    slab(K, 0, -.47, .68, .10, 0x4f4e4a, 1); K.line([[-.64, -.47], [.64, -.47]], .006, 0xe4e6e6, .9, { straight: 1, dash: [.06, .05] });
    for (const x of [-.62, .62]) for (let i = 0; i < 4; i++) K.rect(x, -.53 + i * .04, .025, .006, 0, 0xe4e6e6, .9);
    slab(K, 0, -.27, .62, .035, 0x5a5954, 1); slab(K, 0, .06, .62, .26, 0x6e6d66, .9);
    hangar(K, -.44, .04, .13, .16); hangar(K, -.13, .04, .13, .16); hangar(K, .18, .04, .13, .16);
    K.box(.52, .14, .06, .06, .26, { roof: 0x5a5e62, wall: 0xc9c1b0, st: .05 }); K.box(.52, .14, .08, .08, .05, { z0: .26, roof: 0x5a5e62, wall: 0x3a5a6a });
    const jet = (x, y, r) => { const T = turned(x, y, r); K.box(...T(0, 0), .09, .011, .014, { rot: r, roof: 0x8a9298, wall: 0x7a8288 }); K.box(...T(.01, 0), .025, .075, .005, { rot: r, roof: 0x8a9298, wall: 0x7a8288 }); K.box(...T(-.08, 0), .012, .03, .004, { rot: r, roof: 0x8a9298, wall: 0x7a8288 }); };
    jet(-.30, -.22, 0); jet(.10, -.22, 0); jet(.44, .38, -1.2);
    K.box(-.50, .44, .12, .07, .06, { roof: 0x9a9890, wall: 0xb4ac98, st: .05 }); K.box(.28, .44, .09, .06, .05, { roof: 0x9a9890, wall: 0xb4ac98, st: .05 });
  },
  // bunker line: three casemates in earth banks behind a zig-zag trench, the wire along the front
  x_bunker(K) {
    slab(K, 0, -.05, .66, .55, 0x6e7444, .75);
    for (const x of [-.44, 0, .44]) { K.blob(x, -.30, .21, 0x6a7240, .95, { rough: .1 }); K.dome(x, -.30, .17, .09, { roof: 0x9a9890 }); K.box(x, -.15, .07, .01, .028, { z0: .03, roof: 0x2a2a2a, wall: 0x2a2a2a }); K.line([[x, -.13], [x, .08]], .03, 0x5a4a38, .9, { straight: 1, dig: .02 }); }
    const z = [[-.66, .14], [-.46, .02], [-.26, .16], [-.06, .04], [.14, .18], [.34, .04], [.54, .16], [.66, .08]]; K.line(z, .05, 0x5a4a38, .95, { straight: 1, dig: .025, clear: 1.2 });
    for (const x of [-.6, .6]) { K.box(x, -.56, .06, .04, .03, { roof: 0x8a8880, wall: 0x7a7870 }); }
    for (const [a, b] of [[-.66, -.12], [.12, .66]]) { K.line([[a, .34], [b, .34]], .005, 0x4a4844, .8, { straight: 1 }); for (let x = a; x <= b + 1e-6; x += .06) { K.beam([x - .014, .34, 0], [x + .014, .34, .03], .003, 0x4a4844); K.beam([x + .014, .34, 0], [x - .014, .34, .03], .003, 0x4a4844); } }
    K.blob(-.42, .48, .10, 0x6a7240, .9); K.box(-.42, .48, .08, .05, .03, { roof: 0x9a9890, wall: 0x8a8880 }); K.blob(.42, .48, .10, 0x6a7240, .9); K.box(.42, .48, .08, .05, .03, { roof: 0x9a9890, wall: 0x8a8880 });
  },
  // missile silos: six flush hatches in two rows on a hard apron, a control bunker, fence and lights
  x_silo(K) {
    slab(K, 0, -.10, .62, .44, 0x8f8a78, .9); fence(K, -.66, -.58, .66, .40);
    for (const [x, y] of [[-.42, -.36], [0, -.36], [.42, -.36], [-.42, .02], [0, .02], [.42, .02]]) { K.blob(x, y, .12, 0x7a7466, .7); K.cyl(x, y, .085, .012, { roof: 0x8a8880, wall: 0x7a7870, n: 30 }); K.box(x, y, .07, .018, .006, { z0: .012, roof: 0x5a5a56, wall: 0x5a5a56 }); K.line([[x, y + .09], [x, .24]], .012, 0x7a7466, .6, { straight: 1 }); }
    K.line([[-.42, .24], [.42, .24]], .014, 0x7a7466, .7, { straight: 1 }); K.blob(0, .28, .16, 0x6a7240, .95); K.box(0, .28, .12, .07, .035, { roof: 0x9a9890, wall: 0x8a8880 });
    for (const [x, y] of [[-.62, -.54], [.62, -.54], [-.62, .36], [.62, .36]]) { lattice(K, x, y, .02, .16, .02, 0x6a625a, 3); K.cyl(x, y, .028, .02, { z0: .16, roof: 0xe4e6e6, wall: 0xd8d8d4 }); }
    K.box(.5, .52, .06, .04, .035, { roof: 0x8a8880, wall: 0xb4ac98 });
  },
  // fusion station: the torus hall under its dome, turbine hall, control block, switchyard
  x_fusion(K) {
    slab(K, 0, 0, .66, .56, 0x8f8a78, .85);
    K.cyl(-.30, -.16, .30, .12, { roof: 0xd4d6d2, wall: 0xc4c6c2, n: 48 }); K.dome(-.30, -.16, .30, .16, { z0: .12, roof: 0xe4e6e2, ribs: 1, n: 48 });
    K.box(.30, -.30, .26, .14, .20, { roof: 0x8f979b, wall: 0xa8aeb0, st: .06, rim: .01 }); K.box(.18, -.05, .14, .08, .12, { roof: 0xa4a8a8, wall: 0x8f979b, st: .05 });
    pipe(K, [[-.02, -.20], [.04, -.30]], .10, .016, 0x7a8288);
    slab(K, .34, .30, .30, .20, 0x8a8a7e, 1); for (let j = 0; j < 3; j++) for (let i = 0; i < 5; i++) K.box(.14 + i * .10, .18 + j * .11, .018, .018, .06, { roof: 0x6f7478, wall: 0x8a8f92 });
    for (const x of [.12, .58]) lattice(K, x, .50, .035, .26, .008, 0x8a8f92, 4);
    K.box(-.44, .30, .16, .09, .07, { roof: 0x9aa0a2, wall: 0xc9c1b0, st: .05 }); K.box(-.44, .48, .1, .04, .02, { roof: 0x5a7a8a, wall: 0x4a6a7a });
  },
  // oil field: five nodding donkeys over the field, flowlines to the manifold, a tank farm, a derrick
  x_oil(K) {
    slab(K, 0, 0, .66, .56, 0x9a8a68, .6);
    slab(K, .32, -.36, .32, .20, 0x8a7e66, .95); for (const [x, y] of [[.16, -.44], [.48, -.44], [.16, -.26], [.48, -.26]]) { K.cyl(x, y, .085, .10, { roof: 0xd8d4ca, wall: 0xc8c2b4, n: 26 }); K.cyl(x, y, .03, .004, { z0: .10, roof: 0x8a8680, wall: 0x8a8680 }); }
    K.box(.02, -.10, .05, .04, .03, { roof: 0x6a6e72, wall: 0x7a7e82 });
    [[-.48, -.40, .3], [-.18, -.42, 1.2], [-.50, .02, 2.0], [-.26, .30, .5], [.30, .20, 1.7]].forEach(([x, y, r]) => { jack(K, x, y, r); K.line([[x, y], [.02, -.10]], .008, 0x3c3a36, .7, { straight: 1 }); });
    lattice(K, .54, .40, .06, .40, .015, 0x8a4a34, 7); K.box(.42, .48, .06, .04, .04, { roof: 0x8f979b, wall: 0x9a9284, st: .04 });
  },
  // plantation: bush rows on terraces over the back, a drying shed and yard, the estate house
  x_plantation(K) {
    for (let j = 0; j < 4; j++) { const y = -.50 + j * .16; K.rect(-.18, y, .48, .07, 0, 0x7a6a40, .95); K.sink([[-.66, y + .07], [.30, y + .07], [.30, y + .085], [-.66, y + .085]], .014); for (const v of [-.035, .025]) for (let x = -.62; x <= .27; x += .055) K.tree(x + (j % 2) * .02, y + v, .028, 'round'); }
    K.gable(.52, -.30, .10, .24, .07, .06, { roof: 0x9aa0a2, wall: 0xa8865c }); for (let i = 0; i < 4; i++) K.rect(.52, .04 + i * .08, .12, .03, 0, 0x9a6a3c, .9, { clear: 1 });
    K.hip(-.40, .38, .16, .10, .08, .08, { roof: 0xa65a3c, wall: 0xe0d8c6, st: .06 }); K.rect(-.40, .52, .14, .04, 0, 0x8a9a5a, .8);
    for (const [x, y] of [[-.62, .24], [-.18, .30], [.62, .44], [.34, .50]]) K.tree(x, y, .07, 'palm');
  },
  // timber camp: a stump-dotted clearing, the saw shed and its stack, log decks, a loader
  x_timber(K) {
    K.blob(0, 0, .62, 0x7d6c4c, .9, { rough: .15, sx: 1.1, sy: .95 });
    for (let i = 0; i < 26; i++) { const t = K.rr(0, TAU), x = Math.cos(t) * K.rr(.45, .62), y = Math.sin(t) * K.rr(.38, .54); if (Math.abs(x) < .12 && y > .3) continue; K.cyl(x, y, .016, .018, { roof: 0xc4a474, wall: 0x6a5238, n: 8 }); }
    K.gable(-.22, -.18, .28, .12, .11, .08, { roof: 0x6f6d6a, wall: 0x8a6644, st: .06 }); K.gable(-.22, -.18, .08, .06, .04, .03, { z0: .19, roof: 0x5a5856, wall: 0x6a5238 }); stack(K, -.52, -.24, .30, .024, 0x5a5650);
    for (const [x, y, r] of [[.30, -.32, .1], [.34, -.04, .1], [-.40, .20, -.2], [.32, .26, .2]]) for (let k = 0; k < 3; k++) logs(K, x - .06 + k * .06, y, 6, .16, r);
    K.box(.06, .16, .07, .025, .03, { rot: .9, roof: 0x3f6a8a, wall: 0x355c7a }); K.beam([-.02, .08, .04], [.12, .26, .04], .008, 0x6a5238);
    fir(K, [[-.62, -.50], [.62, -.50], [-.64, .48], [.64, .50]], .08);
  },
  // trapping lodge: the lodge and a store cabin, drying racks, a pond with a canoe, firs round it
  x_trapping(K) {
    K.blob(-.05, .05, .52, 0x7d7058, .9, { rough: .15 }); K.water(ring(.40, -.30, .22, 30));
    K.gable(-.30, -.22, .16, .10, .08, .08, { roof: 0x4f5548, wall: 0x765538, st: .06 }); stack(K, -.42, -.28, .20, .016, 0x6a625a);
    K.gable(.0, .20, .09, .07, .06, .05, { rot: .3, roof: 0x5f5a4c, wall: 0x8a6644 });
    for (let r = 0; r < 4; r++) { const x = -.52 + r * .13, y = .18; K.beam([x, y - .09, 0], [x, y - .09, .09], .006, 0x6a5238); K.beam([x, y + .09, 0], [x, y + .09, .09], .006, 0x6a5238); K.beam([x, y - .09, .09], [x, y + .09, .09], .006, 0x6a5238); for (let k = 0; k < 3; k++) K.box(x, y - .06 + k * .06, .006, .02, .03, { z0: .05, roof: 0x9a7a54, wall: 0x8a6a44 }); }
    boat(K, .26, -.12, .6, .3); K.beam([.18, -.06, .04], [.30, -.18, .04], .016, 0x8a6a48);
    fir(K, [[-.62, -.52], [-.10, -.52], [.64, .10], [.62, .46], [-.62, .48], [.30, .46]], .08);
  },
  // centre works: two new streets pegged out, houses finished and in frames, the builders' yard, a crane
  x_works(K) {
    K.rect(0, .02, .66, .045, 0, 0xa79c86, .9); K.rect(-.30, -.28, .04, .32, 0, 0xb8a88c, .9); K.line([[.30, -.56], [.30, -.02]], .05, 0xb8a88c, .5, { straight: 1, dash: [.04, .04] });
    const plot = (x, y, r, done) => { if (done) house(K, x, y, r, RED, { k: 2.1, turn: 0 }); else { const T = turned(x, y, r); for (const [u, v] of [[-.09, -.055], [.09, -.055], [.09, .055], [-.09, .055]]) K.beam([...T(u, v), 0], [...T(u, v), .08], .006, 0xc4a474); K.box(x, y, .095, .06, .006, { rot: r, z0: .08, roof: 0xc4a474, wall: 0xc4a474 }); K.box(x, y, .095, .06, .03, { rot: r, roof: 0xd9cdb2, wall: 0xcbb995 }); } };
    plot(-.55, -.14, 0, 1); plot(-.55, -.42, 0, 0); plot(-.05, -.14, 0, 0); plot(-.05, -.42, 0, 1); plot(.52, -.16, 0, 0); plot(.52, -.44, 0, 0);
    slab(K, .40, .34, .26, .18, 0x9a8a68, .9); for (let j = 0; j < 3; j++) for (let i = 0; i < 6; i++) K.beam([.20 + i * .02, .26 + j * .06, .01 + (i % 2) * .01], [.50 + i * .02, .26 + j * .06, .01 + (i % 2) * .01], .008, j === 1 ? 0x8a5a44 : 0x7a7e82);
    heap(K, -.46, .32, .10, .06, 0xb8a88c); heap(K, -.24, .40, .08, .05, 0x8a8478); K.box(-.50, .50, .08, .04, .04, { roof: 0xc98f30, wall: 0xb07a28 });
    crane(K, .12, .30, 3.6, .44, .42);
  },
  // wind farm: six turbines in two rows, a substation between them
  pow_c(K) {
    [[-.42, -.36], [0, -.40], [.42, -.36], [-.42, .16], [.42, .16], [0, .10]].forEach(([x, y], i) => turbine(K, x, y, i));
    slab(K, 0, -.12, .10, .06, 0x9a9a90, 1); K.box(0, -.12, .07, .04, .05, { roof: 0xdfe5ea, wall: 0x8f979b, st: .04 });
    K.line([[-.42, -.36], [0, -.12], [.42, -.36]], .012, 0x8f8c86, .6, { straight: 1 }); K.line([[-.42, .16], [0, -.12], [.42, .16]], .012, 0x8f8c86, .6, { straight: 1 });
  },
  // waterworks: four settling beds, the clarifier, the pump house, the water tower
  x_water(K) {
    slab(K, -.30, -.18, .36, .36, 0x8f8a7a, .95);
    for (const [x, y] of [[-.48, -.38], [-.12, -.38], [-.48, .02], [-.12, .02]]) { K.rect(x, y, .16, .16, 0, 0xb8b2a2, 1); K.water([[x - .14, y - .14], [x + .14, y - .14], [x + .14, y + .14], [x - .14, y + .14]]); }
    K.cyl(.38, -.32, .20, .04, { roof: 0x9a958a, wall: 0xb0aa9a, n: 34 }); K.water(ring(.38, -.32, .17, 34)); K.beam([.22, -.32, .05], [.54, -.32, .05], .01, 0x7a8288);
    lattice(K, .46, .22, .07, .44, .05, 0x7a8288, 6); K.cyl(.46, .22, .12, .14, { z0: .44, cap: 'cone', rh: .05, roof: 0x8a9294, wall: 0xc6ccce, n: 26 });
    K.gable(.12, .30, .14, .08, .09, .06, { roof: 0x7a5a48, wall: 0xb08a6a, st: .06 }); pipe(K, [[.12, .22], [.12, -.06], [.24, -.20]], .015, .012, 0x5a6266); pipe(K, [[.0, .30], [-.30, .22]], .015, .012, 0x5a6266);
    round(K, [[-.60, .44], [-.40, .50], [.62, .52]], .07);
  },
  // coal power: two cooling towers, the turbine hall, the stack, the coal heap and its conveyor
  pow_a(K) {
    slab(K, 0, 0, .66, .56, 0x8f8a78, .85);
    for (const y of [-.30, .16]) { K.cyl(-.44, y, .20, .30, { r2: .13, cap: 'flat', roof: 0xc9c4b8, wall: 0xcfcabe, n: 36 }); K.cyl(-.44, y, .13, .14, { z0: .30, r2: .15, cap: 'open', wall: 0xcfcabe, n: 36 }); }
    K.box(.14, -.26, .22, .12, .22, { roof: 0x8f979b, wall: 0xa8aeb0, st: .06, rim: .01 }); K.box(.20, -.04, .14, .08, .12, { roof: 0xa4a8a8, wall: 0x8f979b, st: .05 });
    stack(K, .52, -.40, .78, .04, 0xc2b8aa); heap(K, .40, .30, .20, .10, 0x2f2c2a); K.beam([.32, .20, .06], [.24, .02, .18], .016, 0x6f7478);
    lattice(K, -.12, .48, .035, .26, .008, 0x8a8f92, 4);
  },
  // workings along the cliff: four adits with headframes and spoil, the washery cascade, sheds
  mine_c(K) {
    K.blob(0, -.42, .66, 0x8a5a3c, .9, { sx: 1.0, sy: .22 }); slab(K, 0, .02, .66, .40, 0xb98660, .85);
    for (let i = 0; i < 4; i++) { const x = -.50 + i * .28; K.box(x, -.46, .07, .04, .10, { roof: 0x7a5a3c, wall: 0x2a211b }); K.beam([x - .07, -.40, 0], [x - .07, -.40, .14], .012, 0x6d5236); K.beam([x + .07, -.40, 0], [x + .07, -.40, .14], .012, 0x6d5236); K.beam([x - .09, -.40, .14], [x + .09, -.40, .14], .014, 0x6d5236); heap(K, x + .10, -.20, .10, .07, 0x9a5c3a); K.line([[x, -.38], [x, .06]], .02, 0x8a6a4c, .7, { straight: 1 }); }
    for (let i = 0; i < 4; i++) K.gable(.44, -.02 + i * .11, .18, .055, .16 - i * .03, .04, { roof: 0x8a5a44, wall: 0xa87a54, st: .05 }); stack(K, .64, -.10, .36, .026);
    for (let i = 0; i < 4; i++) K.hip(-.52 + i * .16, .40, .06, .05, .05, .04, { roof: K.pick([0xb4bcc0, 0x9c5d42]), wall: 0xd9cfb4, st: .045 });
    K.line([[-.6, .14], [.30, .14]], .02, 0x5a5048, .8, { straight: 1 }); for (let i = 0; i < 3; i++) K.box(-.40 + i * .2, .14, .04, .025, .025, { roof: 0x6a5040, wall: 0x5a4434 });
  },
  // construction yard: two tower cranes, steel and cement silos, a site office, the materials laid out
  x_construction(K) {
    slab(K, 0, 0, .66, .56, 0xa49a84, .95);
    crane(K, -.36, -.18, .2, .52, .44); crane(K, .36, .20, 3.0, .44, .40);
    for (let j = 0; j < 3; j++) for (let i = 0; i < 6; i++) K.beam([-.60 + i * .025, .16 + j * .07, .01 + (i % 2) * .01], [-.16 + i * .025, .16 + j * .07, .01 + (i % 2) * .01], .009, j === 1 ? 0x8a5a44 : 0x7a7e82);
    for (let i = 0; i < 3; i++) { lattice(K, .30 + i * .14, -.42, .045, .12, .045, 0x8a8f92, 2); K.cyl(.30 + i * .14, -.42, .06, .20, { z0: .12, cap: 'cone', rh: .04, roof: 0xc8cac6, wall: 0xd4d6d2 }); }
    K.box(.0, -.44, .14, .07, .06, { roof: 0xd6d2c8, wall: 0xc9c1b0, st: .05 }); for (let i = 0; i < 3; i++) K.box(.26 + i * .14, .48, .05, .025, .035, { roof: 0xc98f30, wall: 0xb07a28 });
    heap(K, -.44, .46, .10, .06, 0xb8a88c);
  },
};
