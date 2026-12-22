// Exports the building assets with headless Edge (BL-1957): node export.mjs <outdir> [key ...]
// node export.mjs <outdir> --plots exports the sixteen tile sets' plot assets (plot_<set>) instead.
// Writes <key>.png (the yard), <key>_top.png (the solids from above) and <key>.json (the solids as parts).
import http from 'http'; import fs from 'fs'; import path from 'path'; import os from 'os'; import { spawn, spawnSync } from 'child_process'; import { fileURLToPath } from 'url';
import { BUILDINGS } from './footprint.mjs';
import { PLOT_SETS } from './layouts.js';
const here = path.dirname(fileURLToPath(import.meta.url)), [out, ...only] = process.argv.slice(2); fs.mkdirSync(out, { recursive: true });
const keys = only[0] === '--plots' ? PLOT_SETS.map(s => 'plot_' + s) : only.length ? only : BUILDINGS, prof = fs.mkdtempSync(path.join(os.tmpdir(), 'io_road_mocks_'));
const stop = code => { spawnSync('powershell', ['-NoProfile', '-c', `Get-CimInstance Win32_Process -Filter "Name='msedge.exe'" | Where-Object { $_.CommandLine -like '*${path.basename(prof)}*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }`]); process.exit(code); };
const js = { '/kit.js': '../town_mocks/kit.js', '/town_mocks/kit.js': '../town_mocks/kit.js', '/town_mocks/towns.js': '../town_mocks/towns.js', '/layouts.js': 'layouts.js', '/footprint.mjs': 'footprint.mjs', '/rect_looks.js': 'rect_looks.js', '/bexport.js': 'bexport.js' };
let n = 0;
const srv = http.createServer((q, r) => { const b = []; q.on('data', d => b.push(d)).on('end', () => { const d = Buffer.concat(b);
  if (q.url === '/') { r.setHeader('content-type', 'text/html'); r.end('<!doctype html><script type=module src=/bexport.js></script>'); }
  else if (js[q.url]) { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(path.join(here, js[q.url]))); }
  else if (q.url === '/jobs') r.end(JSON.stringify({ jobs: keys })); else if (q.url === '/log') { console.log(d.toString()); r.end(); }
  else if (q.url.startsWith('/img/')) { fs.writeFileSync(path.join(out, path.basename(q.url) + '.png'), d); n++; r.end(); }
  else if (q.url.startsWith('/json/')) { fs.writeFileSync(path.join(out, path.basename(q.url) + '.json'), d); r.end(); }
  else if (q.url === '/done') { r.end(); console.log('exported', n, 'images for', keys.length, 'buildings'); stop(0); } else { r.statusCode = 404; r.end(); } }); });
srv.listen(0, '127.0.0.1', () => spawn('C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe', ['--headless=new', '--no-first-run', '--user-data-dir=' + prof, 'http://127.0.0.1:' + srv.address().port + '/'], { stdio: 'ignore' }));
setTimeout(() => { console.log('TIMEOUT after', n); stop(1); }, 5 * 60000);
