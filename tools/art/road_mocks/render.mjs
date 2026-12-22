// Renders the road and rail mocks with headless Edge: node render.mjs <outdir> [key prefix ...] [--export]
// --export writes the shipped top-down ground drawings instead of the view (town_mocks/scene.js, BL-1957).
// The grounds are the ruled tile-set mocks in ../tile_mocks; the kit and scene are the town mocks'; the routes are in roads.js.
import http from 'http'; import fs from 'fs'; import path from 'path'; import os from 'os'; import { spawn, spawnSync } from 'child_process'; import { fileURLToPath } from 'url';
import { mocks } from '../tile_mocks/mocks.mjs'; import { png8 } from './png8.mjs'; import { roads as towns } from './roads.js';
const here = path.dirname(fileURLToPath(import.meta.url)), argv = process.argv.slice(2), exp = argv.includes('--export'), [out, ...only] = argv.filter(a => a !== '--export'); fs.mkdirSync(out, { recursive: true });
const tile = f => fs.readFileSync(path.join(here, '../tile_mocks', f), 'utf8'), keys = Object.keys(towns).filter(k => !only.length || only.some(o => k.startsWith(o)));
const jobs = { jobs: keys, common: tile('common.glsl'), base: tile('base.glsl'), W: 1080, H: 675, exp, grounds: Object.fromEntries(mocks.map(m => [m.key, { code: m.code, base: m.base ?? 0 }])) };
// Each run has a browser profile of its own, and ends by closing only the processes using it.
const prof = fs.mkdtempSync(path.join(os.tmpdir(), 'io_road_mocks_'));
const stop = code => { spawnSync('powershell', ['-NoProfile', '-c', `Get-CimInstance Win32_Process -Filter "Name='msedge.exe'" | Where-Object { $_.CommandLine -like '*${path.basename(prof)}*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }`]); process.exit(code); };
let n = 0;
const srv = http.createServer((q, r) => { const b = []; q.on('data', d => b.push(d)).on('end', () => { const d = Buffer.concat(b);
  if (q.url === '/') { r.setHeader('content-type', 'text/html'); r.end('<!doctype html><script type=module src=/scene.js></script>'); }
  else if (/^\/(kit|scene)\.js$/.test(q.url)) { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, '../town_mocks', q.url.slice(1)))); }
  else if (q.url === '/towns.js') { r.setHeader('content-type', 'text/javascript'); r.end("export { roads as towns } from '/roads.js';"); }
  else if (q.url === '/rect_looks.js') { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, 'rect_looks.js'))); }
  else if (q.url === '/footprint.mjs') { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, 'footprint.mjs'))); }
  else if (q.url === '/presets.js') { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, 'presets.js'))); }
  else if (q.url === '/layouts.js') { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, 'layouts.js'))); }
  else if (/^\/town_mocks\/(kit|towns)\.js$/.test(q.url)) { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, '..', q.url.slice(1)))); }
  else if (q.url === '/roads.js') { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, 'roads.js'))); }
  else if (q.url === '/jobs') r.end(JSON.stringify(jobs)); else if (q.url === '/log') { console.log(d.toString()); r.end(); }
  else if (q.url.startsWith('/img/')) { fs.writeFileSync(path.join(out, path.basename(q.url) + '.jpg'), d); n++; r.end(); }
  else if (q.url.startsWith('/raw/')) { fs.writeFileSync(path.join(out, path.basename(q.url)), png8(d, 256, 256)); n++; r.end(); }
  else if (q.url.startsWith('/file/')) { fs.writeFileSync(path.join(out, path.basename(q.url)), d); n++; r.end(); }
  else if (q.url === '/done') { r.end(); console.log('rendered', n, 'of', keys.length); stop(0); } else { r.statusCode = 404; r.end(); } }); });
srv.listen(0, '127.0.0.1', () => spawn('C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe', ['--headless=new', '--no-first-run', '--user-data-dir=' + prof, 'http://127.0.0.1:' + srv.address().port + '/'], { stdio: 'ignore' }));
setTimeout(() => { console.log('TIMEOUT after', n); stop(1); }, 150 * 60000);
