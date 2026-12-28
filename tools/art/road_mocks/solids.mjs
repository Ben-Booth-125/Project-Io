// Writes each tile asset's solids in the game's own terms (BL-1957): node solids.mjs <dir> [...]
// For every <key>.json the exporter wrote, <key>.solids: one structure_solid per line, in plot units
// (centre 0, front +y, x east, y toward the front, heights up), so the game parses numbers only:
//   kind cap x y hw hd z0 h rh x2 y2 z2 w storey rot eave rim sides roof_r roof_g roof_b wall_r wall_g wall_b
// kind: 0 box, 1 gable, 3 cyl, 7 beam, 9 hip, 10 tree (structure_stamps.hpp structure_solid::kind_t);
// cap: a cylinder's 0 flat, 1 dome, 2 cone, 3 open; a tree's kind (town_forms.hpp tree_kind). Colours 0..1.
import fs from 'fs'; import path from 'path';
const KIND = { box: 0, gable: 1, cyl: 3, beam: 7, hip: 9, tree: 10 }, CAP = { flat: 0, dome: 1, cone: 2, open: 3 };
const TREE = { round: 0, fir: 1, snowfir: 2, palm: 3, acacia: 4, olive: 5, fruit: 6 };
const col = (c, d) => c == null ? d : Array.isArray(c) ? c : [(c >> 16 & 255) / 255, (c >> 8 & 255) / 255, (c & 255) / 255];
const ROOF = [108 / 255, 102 / 255, 96 / 255], WALL = [154 / 255, 146 / 255, 132 / 255];
function line(p, u, i) { // u: plot units per file unit
  const L = v => (v ?? 0) / u, roof = col(p.roof, ROOF), wall = col(p.wall, WALL);
  const s = { kind: 0, cap: 0, x: L(p.x), y: L(p.y), hw: 0, hd: 0, z0: L(p.z0), h: 0, rh: 0, x2: 0, y2: 0, z2: 0, w: 0, storey: L(p.st), rot: p.rot ?? 0, eave: 0, rim: 0, sides: 0, roof, wall };
  switch (p.t) {
    case 'box': Object.assign(s, { kind: KIND.box, hw: L(p.hw), hd: L(p.hd), h: L(p.h), rim: L(p.rim) }); break;
    case 'gable': case 'hip': Object.assign(s, { kind: KIND[p.t], hw: L(p.hw), hd: L(p.hd), h: L(p.h), rh: L(p.rh), eave: L(p.eave ?? .008) }); break;
    case 'cyl': Object.assign(s, { kind: KIND.cyl, cap: CAP[p.cap ?? 'flat'] ?? 0, hw: L(p.r), hd: L(p.r2 ?? p.r), h: L(p.h), rh: L(p.rh ?? (p.r2 ?? p.r)), eave: 1, storey: 0 }); break;
    case 'dome': Object.assign(s, { kind: KIND.cyl, cap: 1, hw: L(p.r), hd: L(p.r), h: .004 / u, rh: L(p.h), eave: 1 }); s.wall = s.roof; break;
    case 'beam': Object.assign(s, { kind: KIND.beam, x: L(p.a[0]), y: L(p.a[1]), z0: L(p.a[2]), x2: L(p.b[0]), y2: L(p.b[1]), z2: L(p.b[2]), w: 2 * L(p.w), cap: p.wild ? 1 : 0, rim: p.wz != null ? 2 * L(p.wz) : 0, rot: 0, storey: 0 }); s.roof = s.wall; break;
    case 'tree': Object.assign(s, { kind: KIND.tree, cap: TREE[p.kind] ?? 0, hw: L(p.r), h: (i * 0.6180339887) % 1, rot: 0, storey: 0 }); break;
    default: return null;
  }
  const f = v => (Math.round(v * 1e5) / 1e5).toString();
  return [s.kind, s.cap, s.x, s.y, s.hw, s.hd, s.z0, s.h, s.rh, s.x2, s.y2, s.z2, s.w, s.storey, s.rot, s.eave, s.rim, s.sides, ...s.roof, ...s.wall].map(f).join(' ');
}
for (const dir of process.argv.slice(2)) { let n = 0;
  for (const f of fs.readdirSync(dir).filter(f => f.endsWith('.json'))) { const a = JSON.parse(fs.readFileSync(path.join(dir, f), 'utf8')), u = a.unit ?? 1;
    const out = a.parts.map((p, i) => line(p, u, i)).filter(Boolean); fs.writeFileSync(path.join(dir, f.replace(/\.json$/, '.solids')), out.join('\n') + '\n'); n++; }
  console.log(dir, n, 'solids files'); }
