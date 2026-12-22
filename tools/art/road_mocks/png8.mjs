// A 256-colour palette PNG from RGBA pixels (BL-1957): the ground drawings ship as PNG, the one image
// format the game decodes (TECH_FOUNDATIONS, Ben, 2026-10-28), and a palette keeps them near JPEG's size.
// Median cut over a 5-bit histogram, nearest colour per pixel, no dither (the ground's own grain hides banding).
import zlib from 'zlib';
const CRC = new Int32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c; });
const crc = b => { let c = -1; for (const x of b) c = CRC[(c ^ x) & 255] ^ (c >>> 8); return (c ^ -1) >>> 0; };
const chunk = (type, data) => { const t = Buffer.from(type, 'ascii'), l = Buffer.alloc(4), c = Buffer.alloc(4); l.writeUInt32BE(data.length); c.writeUInt32BE(crc(Buffer.concat([t, data]))); return Buffer.concat([l, t, data, c]); };

function palette(px, n) {
  const hist = new Map();
  for (let i = 0; i < px.length; i += 4) { const k = (px[i] >> 3) << 10 | (px[i + 1] >> 3) << 5 | px[i + 2] >> 3; hist.set(k, (hist.get(k) ?? 0) + 1); }
  let boxes = [[...hist.entries()].map(([k, w]) => [(k >> 10 & 31) * 8 + 4, (k >> 5 & 31) * 8 + 4, (k & 31) * 8 + 4, w])];
  const span = b => { let r = [0, 1, 2].map(c => [255, 0]); for (const p of b) for (let c = 0; c < 3; c++) { r[c][0] = Math.min(r[c][0], p[c]); r[c][1] = Math.max(r[c][1], p[c]); } return r.map(([a, z]) => z - a); };
  while (boxes.length < n) {
    let bi = -1, best = 0; boxes.forEach((b, i) => { if (b.length < 2) return; const s = Math.max(...span(b)) * Math.sqrt(b.reduce((a, p) => a + p[3], 0)); if (s > best) { best = s; bi = i; } });
    if (bi < 0) break; const b = boxes[bi], sp = span(b), c = sp.indexOf(Math.max(...sp)); b.sort((x, y) => x[c] - y[c]);
    const tot = b.reduce((a, p) => a + p[3], 0); let acc = 0, cut = 1; for (let i = 0; i < b.length - 1; i++) { acc += b[i][3]; if (acc >= tot / 2) { cut = i + 1; break; } }
    boxes.splice(bi, 1, b.slice(0, cut), b.slice(cut));
  }
  return boxes.map(b => { const w = b.reduce((a, p) => a + p[3], 0); return [0, 1, 2].map(c => Math.round(b.reduce((a, p) => a + p[c] * p[3], 0) / w)); });
}

export function png8(px, w, h) {
  const pal = palette(px, 256), memo = new Map(), idx = Buffer.alloc((w + 1) * h);
  const near = k => { let v = memo.get(k); if (v !== undefined) return v; const r = (k >> 16) & 255, g = (k >> 8) & 255, b = k & 255; let bd = 1e9; pal.forEach((p, i) => { const d = (p[0] - r) ** 2 + (p[1] - g) ** 2 + (p[2] - b) ** 2; if (d < bd) { bd = d; v = i; } }); memo.set(k, v); return v; };
  for (let y = 0; y < h; y++) { idx[y * (w + 1)] = 0; for (let x = 0; x < w; x++) { const i = (y * w + x) * 4; idx[y * (w + 1) + 1 + x] = near(px[i] << 16 | px[i + 1] << 8 | px[i + 2]); } }
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 3;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('PLTE', Buffer.from(pal.flat())), chunk('IDAT', zlib.deflateSync(idx, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}
