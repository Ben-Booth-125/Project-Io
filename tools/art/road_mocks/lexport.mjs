// Exports the transparent tile layers with headless Edge (BL-1957): node lexport.mjs <outdir> [key prefix ...]
// The layers are presets.js LAYERS: tier overlays (ovl_), river layers (riv_) and settlements (twn_), each
// <key>.png (paint where the ground is cleared, water opaque), <key>_top.png (solids from above), <key>.json (parts, hex units).
import http from 'http'; import fs from 'fs'; import path from 'path'; import os from 'os'; import { spawn, spawnSync } from 'child_process'; import { fileURLToPath } from 'url';
import { LAYERS } from './presets.js';
const here = path.dirname(fileURLToPath(import.meta.url)), [out, ...only] = process.argv.slice(2); fs.mkdirSync(out, { recursive: true });
const keys = Object.keys(LAYERS).filter(k => !only.length || only.some(o => k.startsWith(o))), prof = fs.mkdtempSync(path.join(os.tmpdir(), 'io_road_mocks_'));
const stop = code => { spawnSync('powershell', ['-NoProfile', '-c', `Get-CimInstance Win32_Process -Filter "Name='msedge.exe'" | Where-Object { $_.CommandLine -like '*${path.basename(prof)}*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }`]); process.exit(code); };
const js = { '/kit.js': '../town_mocks/kit.js', '/town_mocks/kit.js': '../town_mocks/kit.js', '/town_mocks/towns.js': '../town_mocks/towns.js', '/layouts.js': 'layouts.js', '/footprint.mjs': 'footprint.mjs', '/rect_looks.js': 'rect_looks.js', '/lexport.js': 'lexport.js', '/presets.js': 'presets.js', '/kit2.js': 'kit.js' };
let n = 0;
const srv = http.createServer((q, r) => { const b = []; q.on('data', d => b.push(d)).on('end', () => { const d = Buffer.concat(b);
  if (q.url === '/') { r.setHeader('content-type', 'text/html'); r.end('<!doctype html><script type=module src=/lexport.js></script>'); }
  else if (js[q.url]) { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, js[q.url]))); }
  else if (q.url === '/jobs') r.end(JSON.stringify({ jobs: keys })); else if (q.url === '/log') { console.log(d.toString()); r.end(); }
  else if (q.url.startsWith('/img/')) { fs.writeFileSync(path.join(out, path.basename(q.url) + '.png'), d); n++; r.end(); }
  else if (q.url.startsWith('/json/')) { fs.writeFileSync(path.join(out, path.basename(q.url) + '.json'), d); r.end(); }
  else if (q.url === '/done') { r.end(); console.log('exported', n, 'images for', keys.length, 'layers'); stop(0); } else { r.statusCode = 404; r.end(); } }); });
srv.listen(0, '127.0.0.1', () => spawn('C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe', ['--headless=new', '--no-first-run', '--user-data-dir=' + prof, 'http://127.0.0.1:' + srv.address().port + '/'], { stdio: 'ignore' }));
setTimeout(() => { console.log('TIMEOUT after', n); stop(1); }, 90 * 60000);
