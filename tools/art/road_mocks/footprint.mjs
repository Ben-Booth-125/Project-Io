// Measures each building mock's footprint in its own coordinates (BL-1957): node footprint.mjs [--json]
// A recording kit stands in for the painter's: every call widens a box by what it draws; a road or
// stroke reaching past the tile (an approach road, dropped in the plot) is left out, as in the plot.
import { towns as T } from '../town_mocks/towns.js';
// core: only what stands (buildings, tanks, frames) and hard yards; no wash, tree, field or route.
export function footprint(key, core = false) {
  let s = 7; const R = () => { s = (s + 0x6D2B79F5) >>> 0; let t = Math.imul(s ^ s >>> 15, 1 | s); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
  const rr = (a, b) => a + (b - a) * R(); const B = [Infinity, -Infinity, Infinity, -Infinity];
  const add = (x, y, r = 0) => { B[0] = Math.min(B[0], x - r); B[1] = Math.max(B[1], x + r); B[2] = Math.min(B[2], y - r); B[3] = Math.max(B[3], y + r); };
  const rot = (x, y, hw, hd, a = 0) => { const c = Math.cos(a), q = Math.sin(a); for (const [u, v] of [[-hw, -hd], [hw, -hd], [hw, hd], [-hw, hd]]) add(x + u * c - v * q, y + u * q + v * c); };
  const far = q => q.some(([x, y]) => Math.hypot(x, y) > 1.3), path = (q, w) => { if (far(q)) return; q.forEach(([x, y]) => add(x, y, w / 2)); };
  const ret = q => { const o = q.map(p => [...p]); o.w = 0; return o; };
  const K = { R, rr, pick: a => a[Math.floor(R() * a.length)], parts: [], smooth: q => q, off: (q, d) => q.map(([x, y]) => [x, y + d]), free: () => true,
    road: (q, w) => { if (!core) path(q, w); return ret(q); }, line: (q, w) => { if (!core && (w > .03 || !far(q))) path(q, w); return ret(q); }, sink: q => path(q, 0), water: (q, w) => path(q, w ?? 0),
    blob: (x, y, r) => { if (!core || r < .3) add(x, y, r); }, rect: (x, y, hw, hd, a) => { if (!core || (hw < .5 && hd < .5)) rot(x, y, hw, hd, a); }, rows: (x, y, hw, hd, a) => { if (!core) rot(x, y, hw, hd, a); }, pond: (x, y, r) => { if (!core || r < .3) add(x, y, r); }, dig: (x, y, r) => add(x, y, r),
    take() {}, box: (x, y, hw, hd, h, o = {}) => rot(x, y, hw, hd, o.rot ?? 0), gable: (x, y, hw, hd, h, rh, o = {}) => rot(x, y, hw, hd, o.rot ?? 0), hip: (x, y, hw, hd, h, rh, o = {}) => rot(x, y, hw, hd, o.rot ?? 0),
    cyl: (x, y, r) => add(x, y, r), dome: (x, y, r) => add(x, y, r), tree: (x, y, r) => { if (!core) add(x, y, r); }, beam: (a, b, w) => { if (!core || Math.hypot(b[0] - a[0], b[1] - a[1]) < .8) { add(a[0], a[1], w); add(b[0], b[1], w); } },
    along(q, gap, off, size, f) { if (far(q)) return; for (const [x, y] of q) f(x, y + off, 0, 1); }, scatter(n, x, y, r, size, f) { if (!core) add(x, y, r); for (let i = 0; i < n; i++) { const t = R() * 6.283, d = r * Math.sqrt(R()); f(x + Math.cos(t) * d, y + Math.sin(t) * d, i); } },
    wall: (q, h, w) => path(q, w), grid(cx, cy, Rr, P, st, r, f) { if (!core) add(cx, cy, Rr); else f(cx, cy, P / 2, P / 2, 0, r); }, poly: q => path(q, 0) };
  T[key].build(K); return { x0: B[0], x1: B[1], y0: B[2], y1: B[3] };
}
export const BUILDINGS = Object.keys(T).filter(k => /^(x_|bfarm_|fac_|pow_|mine_)/.test(k));
if (typeof process !== "undefined" && process.argv[1] && process.argv[1].endsWith('footprint.mjs')) for (const k of BUILDINGS) { const b = footprint(k, true), w = b.x1 - b.x0, h = b.y1 - b.y0; console.log(k.padEnd(16), 'x', b.x0.toFixed(2), b.x1.toFixed(2), ' y', b.y0.toFixed(2), b.y1.toFixed(2), ' size', w.toFixed(2), 'x', h.toFixed(2)); }
