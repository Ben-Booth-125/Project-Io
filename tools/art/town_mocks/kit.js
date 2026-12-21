// The town mocks' kit: paints streets and yards on a ground, and stands buildings on it.
// World: 1 unit = a hex's radius, x east, y south, up is height. Runs in the browser (see render.mjs).
export const X0 = -4.5, Y0 = -4, WW = 9, HH = 7, PX = 4096, PY = 3186;
const TAU = Math.PI * 2, MW = PX / 2, MH = PY / 2, SC = MW / WW;
export const hex = v => [(v >> 16 & 255) / 255, (v >> 8 & 255) / 255, (v & 255) / 255];
const C = c => typeof c === 'number' ? hex(c) : c;
const css = (c, a = 1) => `rgba(${C(c).map(v => Math.round(Math.max(0, Math.min(1, v)) * 255)).join(',')},${a})`;
export const tint = (c, k) => C(c).map(v => v * k);
export const mixc = (a, b, t) => C(a).map((v, i) => v + (C(b)[i] - v) * t);
export const ring = (x, y, r, n, off = 0, closed = true) => Array.from({ length: n + (closed ? 1 : 0) }, (_, i) => [x + Math.cos(off + i / n * TAU) * r, y + Math.sin(off + i / n * TAU) * r]);

export function makeKit(seed) {
  let s = seed >>> 0;
  const R = () => { s = (s + 0x6D2B79F5) >>> 0; let t = Math.imul(s ^ s >>> 15, 1 | s); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
  const rr = (a, b) => a + (b - a) * R(), pick = a => a[Math.floor(R() * a.length)];
  const mk = () => { const c = document.createElement('canvas'); c.width = MW; c.height = MH; const g = c.getContext('2d'); g.setTransform(SC, 0, 0, MH / HH, -X0 * SC, -Y0 * MH / HH); g.lineCap = 'round'; g.lineJoin = 'round'; return [c, g]; };
  // p: the paint. m: red = cleared flat, green = water, blue = dug depth.
  const [pc, p] = mk(), [mc, m] = mk(); m.fillStyle = '#000'; m.fillRect(X0, Y0, WW, HH); m.globalCompositeOperation = 'lighter';
  const parts = [], taken = [];
  const clear = (f, soft) => { m.filter = `blur(${soft * SC}px)`; m.fillStyle = m.strokeStyle = '#f00'; f(m); m.filter = 'none'; };
  const path = (g, pts, closed) => { g.beginPath(); pts.forEach((q, i) => i ? g.lineTo(q[0], q[1]) : g.moveTo(q[0], q[1])); if (closed) g.closePath(); };
  const smooth = (pts, n = 10) => { const o = []; for (let i = 0; i < pts.length - 1; i++) { const a = pts[Math.max(0, i - 1)], b = pts[i], c = pts[i + 1], d = pts[Math.min(pts.length - 1, i + 2)]; for (let k = 0; k < n; k++) { const t = k / n, f = j => .5 * (2 * b[j] + (c[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * c[j] - d[j]) * t * t + (3 * b[j] - a[j] - 3 * c[j] + d[j]) * t * t * t); o.push([f(0), f(1)]); } } o.push(pts[pts.length - 1]); return o; };
  const uneven = (x, y, r, o, n = 30) => { const ph = rr(0, 9), g = o.rough ?? .14; return Array.from({ length: n }, (_, i) => { const t = i / n * TAU, k = r * (1 + g * (Math.sin(t * 3 + ph) + .7 * Math.sin(t * 5 + ph * 2) + .4 * Math.sin(t * 9 + ph * 3)) / 1.6); return [x + Math.cos(t) * k * (o.sx ?? 1), y + Math.sin(t) * k * (o.sy ?? 1)]; }); };
  const K = {
    R, rr, pick, parts, smooth, canvases: [pc, mc],
    road(pts, w, col = 0x8f8574, o = {}) {
      const q = o.straight ? pts : smooth(pts); clear(g => { path(g, q); g.lineWidth = w * 1.5; g.stroke(); }, .02);
      p.strokeStyle = css(mixc(col, 0x4a4238, .45), .55); p.lineWidth = w * 1.35; path(p, q); p.stroke(); p.strokeStyle = css(col, .95); p.lineWidth = w; path(p, q); p.stroke();
      if (o.line) { p.strokeStyle = css(0xd8d2c0, .55); p.lineWidth = w * .07; p.setLineDash([.03, .05]); path(p, q); p.stroke(); p.setLineDash([]); }
      for (let i = 0; i < q.length - 1; i++) { const [a, b] = [q[i], q[i + 1]], n = Math.ceil(Math.hypot(b[0] - a[0], b[1] - a[1]) / .05); for (let k = 0; k <= n; k++) taken.push([a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n, w * .5]); }
      q.w = w; return q;
    },
    // One painted stroke along a path (smoothed unless o.straight). o: clear (width factor that
    // levels the ground), dig (depth sunk), dash ([on, off], square ends), blur, take (keep things off it).
    line(pts, w, col, a = 1, o = {}) {
      const q = o.straight ? pts : smooth(pts);
      if (o.clear) clear(g => { path(g, q); g.lineWidth = w * o.clear; g.stroke(); }, .02);
      if (o.dig) { m.filter = `blur(${.01 * SC}px)`; m.strokeStyle = `rgb(0,0,${Math.round(o.dig / .7 * 255)})`; m.lineWidth = w; path(m, q); m.stroke(); m.filter = 'none'; }
      p.save(); p.strokeStyle = css(col, a); p.lineWidth = w; if (o.dash) { p.setLineDash(o.dash); p.lineCap = 'butt'; } if (o.blur) p.filter = `blur(${o.blur * SC}px)`; path(p, q); p.stroke(); p.restore();
      if (o.take ?? o.clear) for (let i = 0; i < q.length - 1; i += 2) taken.push([q[i][0], q[i][1], w * .5]);
      q.w = w; return q;
    },
    // Ground sunk by deep inside a polygon, its edge soft over soft (a cliff when small).
    sink(pts, deep, soft = .006) { m.filter = `blur(${soft * SC}px)`; m.fillStyle = `rgb(0,0,${Math.round(deep / .7 * 255)})`; path(m, pts, 1); m.fill(); m.filter = 'none'; },
    // A path moved sideways by d (left of its heading positive).
    off: (q, d) => q.map((pt, i) => { const a = q[Math.max(0, i - 1)], b = q[Math.min(q.length - 1, i + 1)], dx = b[0] - a[0], dy = b[1] - a[1], L = Math.hypot(dx, dy) || 1; return [pt[0] - dy / L * d, pt[1] + dx / L * d]; }),
    // A soft, uneven patch of ground. clear: 0 = paint only.
    blob(x, y, r, col, a = .9, o = {}) {
      const pts = uneven(x, y, r, o); if (o.clear !== 0) clear(g => { path(g, pts, 1); g.fill(); }, o.soft ?? .08);
      p.filter = `blur(${(o.edge ?? .04) * SC}px)`; p.fillStyle = css(col, a); path(p, pts, 1); p.fill(); p.filter = 'none';
    },
    rect(x, y, hw, hd, rot, col, a = .9, o = {}) {
      const f = g => { g.save(); g.translate(x, y); g.rotate(rot); g.fillRect(-hw, -hd, 2 * hw, 2 * hd); g.restore(); };
      if (o.clear) clear(f, .02); p.fillStyle = css(col, a); f(p);
      if (o.line) { p.save(); p.translate(x, y); p.rotate(rot); p.strokeStyle = css(o.line, .9); p.lineWidth = o.lw ?? .012; p.strokeRect(-hw, -hd, 2 * hw, 2 * hd); p.restore(); }
    },
    // A filled polygon of paint, the fields cleared under it unless o.clear is 0.
    poly(pts, col, a = .9, o = {}) { if (o.clear !== 0) clear(g => { path(g, pts, 1); g.fill(); }, o.soft ?? .03); p.filter = `blur(${(o.edge ?? .02) * SC}px)`; p.fillStyle = css(col, a); path(p, pts, 1); p.fill(); p.filter = 'none'; },
    rows(x, y, hw, hd, rot, a, b, n) { K.rect(x, y, hw, hd, rot, a, 1, { clear: 1 }); p.save(); p.translate(x, y); p.rotate(rot); p.fillStyle = css(b, .8); for (let i = 0; i < n; i++) p.fillRect(-hw, -hd + (i + .25) / n * 2 * hd, 2 * hw, hd / n); p.restore(); },
    water(pts, w) { m.fillStyle = m.strokeStyle = '#0f0'; path(m, pts, !w); if (w) { m.lineWidth = w; m.stroke(); } else m.fill(); },
    pond(x, y, r, o = {}) { const q = { sy: .8, ...o }; K.blob(x, y, r * 1.15, 0x6a6a44, .5, q); K.water(uneven(x, y, r, q)); taken.push([x, y, r]); },
    // A stepped pit: n benches, deep in all (world units).
    dig(x, y, r, deep, n, o = {}) { const ph = rr(0, 9); for (let i = 0; i < n; i++) { const k = r * (1 - i / n * .78); m.filter = `blur(${.004 * SC}px)`; m.fillStyle = `rgb(0,0,${Math.round(deep / n / .7 * 255)})`; path(m, Array.from({ length: 40 }, (_, j) => { const t = j / 40 * TAU, q = k * (1 + .10 * Math.sin(t * 2 + ph) + .06 * Math.sin(t * 5 + ph + i * .25)); return [x + Math.cos(t) * q * (o.sx ?? 1), y + Math.sin(t) * q * (o.sy ?? .9)]; }), 1); m.fill(); } m.filter = 'none'; taken.push([x, y, r]); },
    free: (x, y, r) => taken.every(t => (t[0] - x) ** 2 + (t[1] - y) ** 2 > (t[2] + r) ** 2),
    take(x, y, r) { taken.push([x, y, r]); },
    // Standing parts, x, y the centre. o: rot, z0, roof, wall, st (storey height: draws windows), flat (a fixed base height).
    box(x, y, hw, hd, h, o = {}) { parts.push({ t: 'box', x, y, hw, hd, h, ...o }); },
    gable(x, y, hw, hd, h, rh, o = {}) { parts.push({ t: 'gable', x, y, hw, hd, h, rh, ...o }); },
    hip(x, y, hw, hd, h, rh, o = {}) { parts.push({ t: 'hip', x, y, hw, hd, h, rh, ...o }); },
    cyl(x, y, r, h, o = {}) { parts.push({ t: 'cyl', x, y, r, h, ...o }); },
    dome(x, y, r, h, o = {}) { parts.push({ t: 'dome', x, y, r, h, ...o }); },
    beam(a, b, w, col, o = {}) { parts.push({ t: 'beam', a, b, w, wall: col, ...o }); }, // a, b = [x, y, height]
    tree(x, y, r, kind = 'round') { parts.push({ t: 'tree', x, y, r, kind, seed: R() }); },
    // Houses both sides of a road: f(x, y, rot, side) stands one, or returns false to skip.
    along(q, gap, off, size, f) {
      let d = gap * rr(.2, .8); const least = Math.max(off, (q.w ?? 0) / 2 + size * 1.03);
      for (let i = 0; i < q.length - 1; i++) { const a = q[i], b = q[i + 1], L = Math.hypot(b[0] - a[0], b[1] - a[1]); if (!L) continue; const ux = (b[0] - a[0]) / L, uy = (b[1] - a[1]) / L;
        while (d < L) { for (const sd of [-1, 1]) { const o = least * rr(1, 1.14), x = a[0] + ux * d - uy * o * sd, y = a[1] + uy * d + ux * o * sd; if (K.free(x, y, size) && f(x, y, Math.atan2(uy, ux), sd) !== false) K.take(x, y, size); } d += gap * rr(.85, 1.2); } d -= L; }
    },
    scatter(n, x, y, r, size, f, o = {}) { for (let i = 0, g = 0; i < n && g < n * 12; g++) { const t = R() * TAU, d = r * Math.sqrt(rr((o.in ?? 0) ** 2, 1)), a = x + Math.cos(t) * d * (o.sx ?? 1), b = y + Math.sin(t) * d * (o.sy ?? .95); if (K.free(a, b, size) && (!o.ok || o.ok(a, b))) { f(a, b, i); K.take(a, b, size); i++; } } },
    wall(pts, h, w, o) { for (let i = 0; i < pts.length - 1; i++) { const a = pts[i], b = pts[i + 1]; K.box((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, Math.hypot(b[0] - a[0], b[1] - a[1]) / 2 + w, w, h, { ...o, rot: Math.atan2(b[1] - a[1], b[0] - a[0]) }); } },
    // A street grid: f(x, y, hw, hd, d, rot) per lot; d 0 at the heart, 1 at the edge.
    grid(cx, cy, Rr, P, st, rot, f, o = {}) {
      const c = Math.cos(rot), q = Math.sin(rot), n = Math.ceil(Rr / P) + 1, W = (u, v) => [cx + u * c - v * q, cy + u * q + v * c], sp = o.split ?? 2, h = (P - st) / 2 / sp;
      for (let j = -n; j < n; j++) for (let i = -n; i < n; i++) { const u = (i + .5) * P, v = (j + .5) * P, d = Math.hypot(u, v * (o.sy ?? 1)) / Rr + rr(-.07, .07); if (d > 1) continue; const [x, y] = W(u, v);
        if (o.sa !== 0) K.rect(x, y, P / 2 + st / 2, P / 2 + st / 2, rot, o.street ?? 0x8a8274, o.sa ?? .85, { clear: 1 });
        for (let b = 0; b < sp; b++) for (let a = 0; a < sp; a++) { const [lx, ly] = W(u - (P - st) / 2 + (2 * a + 1) * h, v - (P - st) / 2 + (2 * b + 1) * h); if (K.free(lx, ly, h * .8)) f(lx, ly, h, h, Math.max(0, d), rot); }
        K.take(x, y, P * .5); }
    },
  };
  return K;
}

const TREES = { round: [0x2b3c1c, 0x66793a], hedge: [0x26341a, 0x4f6a30], olive: [0x3a4428, 0x83885a], fir: [0x16241c, 0x3d5a44], snowfir: [0x3a4c48, 0xdfe7ea], palm: [0x2f4a22, 0x7c9440], acacia: [0x333c1c, 0x7d8238], fruit: [0x35481f, 0x86953f], jungle: [0x12240f, 0x4c7a2c], gold: [0x5c5020, 0xb08f3c] };

// Parts to triangles: position 3, normal 3, colour 3, wall 3 (along, height, storey height).
export function toMesh(parts, ground) {
  const v = [], none = [0, 0, 0], push = (p, n, c, w) => v.push(p[0], p[1], p[2], n[0], n[1], n[2], c[0], c[1], c[2], w[0], w[1], w[2]);
  const tri = (a, b, c, col, w) => { const u = b.map((x, i) => x - a[i]), q = c.map((x, i) => x - a[i]); let n = [u[1] * q[2] - u[2] * q[1], u[2] * q[0] - u[0] * q[2], u[0] * q[1] - u[1] * q[0]]; const l = Math.hypot(...n); if (l < 1e-12) return; n = n.map(x => x / l); push(a, n, col, w ? w[0] : none); push(b, n, col, w ? w[1] : none); push(c, n, col, w ? w[2] : none); };
  const quad = (a, b, c, d, col, w) => { tri(a, b, c, col, w && [w[0], w[1], w[2]]); tri(a, c, d, col, w && [w[0], w[2], w[3]]); };
  for (const p of parts) {
    const wall = C(p.wall ?? 0x9a9284), roof = C(p.roof ?? 0x6c6660), st = p.st ?? 0;
    if (p.t === 'beam') {
      const gz = q => q[2] + (p.abs ? 0 : ground(q[0], q[1])), a = [p.a[0], gz(p.a), p.a[1]], b = [p.b[0], gz(p.b), p.b[1]], d = b.map((x, i) => x - a[i]), l = Math.hypot(...d) || 1, f = d.map(x => x / l);
      let e = Math.abs(f[1]) > .9 ? [1, 0, 0] : [-f[2], 0, f[0]]; const el = Math.hypot(...e); e = e.map(x => x / el);
      const u = [f[1] * e[2] - f[2] * e[1], f[2] * e[0] - f[0] * e[2], f[0] * e[1] - f[1] * e[0]], o = [[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([i, j]) => e.map((x, k) => x * i * p.w + u[k] * j * (p.wz ?? p.w))), A = o.map(q => a.map((x, i) => x + q[i])), B = o.map(q => b.map((x, i) => x + q[i]));
      for (let i = 0; i < 4; i++) { const j = (i + 1) % 4; quad(A[j], A[i], B[i], B[j], wall); } quad(A[0], A[1], A[2], A[3], wall); quad(B[3], B[2], B[1], B[0], wall); continue;
    }
    const r = p.rot ?? 0, c = Math.cos(r), s = Math.sin(r), mid = ground(p.x, p.y);
    const g = p.flat ?? (p.hw === undefined ? mid : .5 * mid + .5 * Math.min(...[[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([i, j]) => ground(p.x + i * p.hw * c - j * p.hd * s, p.y + i * p.hw * s + j * p.hd * c))));
    const z0 = g + (p.z0 ?? 0), W = (u, y, w) => [p.x + u * c - w * s, y, p.y + u * s + w * c];
    if (p.t === 'tree') {
      const k = p.kind, e = .75 + .5 * p.seed, [a, b] = TREES[k], q = p.r, col = t => mixc(a, b, Math.max(0, Math.min(1, t))).map(x => x * (.86 + .28 * p.seed));
      if (k === 'fir' || k === 'snowfir') { const n = 8; for (let L = 0; L < 3; L++) { const y = z0 + q * (.4 + 1.1 * L) * e, rad = q * (1 - .27 * L), top = y + q * 1.8 * e; for (let i = 0; i < n; i++) { const t = (i + p.seed) / n * TAU, u = (i + 1 + p.seed) / n * TAU; tri([p.x, top, p.y], [p.x + Math.cos(u) * rad, y, p.y + Math.sin(u) * rad], [p.x + Math.cos(t) * rad, y, p.y + Math.sin(t) * rad], col(.2 + .3 * L + .25 * ((i * 7 + L) % 5) / 5)); } } continue; }
      if (k === 'palm') { const top = [p.x + q * .4, z0 + q * 3.6 * e, p.y], w = q * .11; for (let i = 0; i < 4; i++) { const t = i / 4 * TAU, u = (i + 1) / 4 * TAU; quad([p.x + Math.cos(u) * w, z0, p.y + Math.sin(u) * w], [p.x + Math.cos(t) * w, z0, p.y + Math.sin(t) * w], [top[0] + Math.cos(t) * w, top[1], top[2] + Math.sin(t) * w], [top[0] + Math.cos(u) * w, top[1], top[2] + Math.sin(u) * w], hex(0x7a6548)); }
        for (let i = 0; i < 9; i++) { const t = (i + p.seed) / 9 * TAU, x = Math.cos(t), y = Math.sin(t), n = q * .26, h = [top[0] + x * q, top[1] + q * .2, top[2] + y * q], a1 = [h[0] - y * n, h[1], h[2] + x * n], a2 = [h[0] + y * n, h[1], h[2] - x * n], tip = [top[0] + x * q * 1.7, top[1] - q * .6, top[2] + y * q * 1.7]; tri(top, a1, a2, col(.8)); tri(a1, tip, a2, col(.5)); } continue; }
      const sy = k === 'acacia' ? .42 : 1, lift = k === 'acacia' ? 1.15 : .75, M = 14, N = 9, P = [];
      for (let j = 0; j <= N; j++) { const f = j / N * Math.PI; for (let i = 0; i <= M; i++) { const t = (i % M) / M * TAU, b1 = 1 + .16 * Math.sin(t * 3 + p.seed * 40 + j) + .12 * Math.sin(t * 2 + p.seed * 90 - j * 1.7), nx = Math.sin(f) * Math.cos(t), ny = Math.cos(f), nz = Math.sin(f) * Math.sin(t), l = Math.hypot(nx, ny / sy, nz); P.push([[p.x + nx * q * b1, z0 + q * lift * e + ny * q * sy * b1 * e, p.y + nz * q * b1], [nx / l, ny / sy / l, nz / l], col(.1 + .5 * (ny * .5 + .5) + .4 * Math.abs(Math.sin((i % M) * 12.9 + j * 4.1 + p.seed * 50)))]); } }
      for (let j = 0; j < N; j++) for (let i = 0; i < M; i++) { const n = j * (M + 1) + i, [a1, b1, d1, e1] = [P[n], P[n + 1], P[n + M + 1], P[n + M + 2]]; for (const x of [a1, b1, e1, a1, e1, d1]) push(x[0], x[1], x[2], none); } continue;
    }
    if (p.t === 'dome' || p.t === 'cyl') {
      const n = p.n ?? 20, rt = p.r2 ?? p.r, zt = z0 + (p.t === 'cyl' ? p.h : 0), P = (i, q, y) => { const t = i / n * TAU; return [p.x + Math.cos(t) * q, y, p.y + Math.sin(t) * q]; }, lo = p.z0 ? z0 : z0 - .05;
      if (p.t === 'cyl') for (let i = 0; i < n; i++) { const L = TAU * p.r / n; quad(P(i + 1, p.r, lo), P(i, p.r, lo), P(i, rt, zt), P(i + 1, rt, zt), wall, [[(i + 1) * L, 0, st], [i * L, 0, st], [i * L, p.h, st], [(i + 1) * L, p.h, st]]); }
      const cap = p.t === 'dome' ? 'dome' : p.cap ?? 'flat', rc = p.t === 'dome' ? p.r : rt * (p.eave ?? 1), rh = p.t === 'dome' ? p.h : p.rh ?? rc, m = 6;
      for (let i = 0; i < n; i++) {
        if (cap === 'cone') tri([p.x, zt + rh, p.y], P(i + 1, rc, zt), P(i, rc, zt), roof);
        else if (cap === 'dome') for (let j = 0; j < m; j++) { const a = j / m * TAU / 4, b = (j + 1) / m * TAU / 4, f = (k, e) => P(k, rc * Math.cos(e), zt + rh * Math.sin(e)); quad(f(i + 1, a), f(i, a), f(i, b), f(i + 1, b), p.ribs && (i + j) % 2 ? tint(roof, .86) : roof); }
        else { const y = cap === 'open' ? zt - .01 : zt, k = cap === 'open' ? .86 : 1; tri([p.x, y, p.y], P(i + 1, rt * k, y), P(i, rt * k, y), cap === 'open' ? hex(0x1c1a19) : roof); if (cap === 'open') quad(P(i + 1, rt, zt), P(i, rt, zt), P(i, rt * k, zt), P(i + 1, rt * k, zt), tint(wall, 1.15)); }
      }
      continue;
    }
    const { hw, hd, h } = p, zt = z0 + h, e = p.t === 'box' ? 0 : p.eave ?? .008, B = [[-hw, -hd], [hw, -hd], [hw, hd], [-hw, hd]], lo = p.z0 ? 0 : -.06;
    for (let i = 0; i < 4; i++) { const a = B[i], b = B[(i + 1) % 4], L = Math.hypot(b[0] - a[0], b[1] - a[1]); quad(W(b[0], z0 + lo, b[1]), W(a[0], z0 + lo, a[1]), W(a[0], zt, a[1]), W(b[0], zt, b[1]), i % 2 ? tint(wall, .94) : wall, [[L, lo, st], [0, lo, st], [0, h, st], [L, h, st]]); }
    if (p.t === 'box') {
      quad(W(-hw, zt, hd), W(hw, zt, hd), W(hw, zt, -hd), W(-hw, zt, -hd), roof);
      if (p.rim) { const q = Math.min(hw, hd) * .16, y = zt + p.rim, I = B.map(b => [b[0] * (1 - q / hw), b[1] * (1 - q / hd)]); for (let i = 0; i < 4; i++) { const j = (i + 1) % 4, [a, b, k, l] = [B[i], B[j], I[i], I[j]]; quad(W(b[0], zt, b[1]), W(a[0], zt, a[1]), W(a[0], y, a[1]), W(b[0], y, b[1]), wall); quad(W(k[0], zt, k[1]), W(l[0], zt, l[1]), W(l[0], y, l[1]), W(k[0], y, k[1]), wall); quad(W(b[0], y, b[1]), W(a[0], y, a[1]), W(k[0], y, k[1]), W(l[0], y, l[1]), tint(wall, 1.06)); } }
      continue;
    }
    const y = zt + p.rh, dn = p.rh * e / hd, A = hw + e, D = hd + e, k = p.t === 'hip' ? Math.max(0, hw - hd) : A;
    quad(W(-A, zt - dn, D), W(A, zt - dn, D), W(k, y, 0), W(-k, y, 0), roof); quad(W(A, zt - dn, -D), W(-A, zt - dn, -D), W(-k, y, 0), W(k, y, 0), tint(roof, .93));
    if (p.t === 'hip') { tri(W(A, zt - dn, D), W(A, zt - dn, -D), W(k, y, 0), tint(roof, .96)); tri(W(-A, zt - dn, -D), W(-A, zt - dn, D), W(-k, y, 0), tint(roof, .96)); } else { tri(W(hw, zt, hd), W(hw, zt, -hd), W(hw, y, 0), wall); tri(W(-hw, zt, -hd), W(-hw, zt, hd), W(-hw, y, 0), wall); }
  }
  return new Float32Array(v);
}
