// Builds the road-mock ruling page: node page.mjs <folder of jpgs> <today.jpg> <out.html>
// Self-contained; its last button copies the rulings as text.
import fs from 'fs'; import path from 'path';
const [dir, today, out] = process.argv.slice(2), L = ['A', 'B', 'C'];
const SETS = [
  ['track', 'Track', [['Twin ruts', 'Two wheel ruts with grass between, worn soft at the edges'], ['Packed earth lane', 'One pale dirt lane with worn verges'], ['Sunken lane', 'A dirt lane dipped between hedgerows']]],
  ['road', 'Road', [['Gravel with ditches', 'Pale gravel, grass verges and a ditch each side'], ['Tarmac avenue', 'Dark tarmac with white edges, lined with trees'], ['Cobbles and walls', 'Grey setts between low dry-stone walls']]],
  ['hwy', 'Highway', [['One wide carriageway', 'Wide tarmac, hard shoulders and a dashed centre line'], ['Dual carriageway', 'Two carriageways, a grass median and crash barriers'], ['Motorway', 'Dual, with slip roads at a junction and lamps down the median']]],
  ['rail', 'Railway', [['Plain line', 'Ballast, sleepers and two rails'], ['Fenced line', 'The same, fenced, with telegraph poles and a level crossing'], ['Electrified double track', 'Two lines under wires on masts']]],
  ['bridge', 'Bridges', [['A plain deck', 'Today’s rule: a flat deck and its shadow, nothing more'], ['Stone arches', 'Piers and arches for road and rail alike'], ['By kind', 'Timber for a Track, stone piers for a Road, a steel truss for rail']]],
  ['hill', 'Climbing a cliff between tiles', [['Ramp cut back', 'The road cuts back into the high tile, walled each side'], ['Ledge up the face', 'The road climbs along the cliff on a built shelf'], ['Viaduct', 'The line stays level on arches until the low ground meets it']]]];
const img = f => `data:image/jpeg;base64,${fs.readFileSync(f).toString('base64')}`;
const fig = (f, alt) => `<button class="im" data-zoom><img src="${img(f)}" alt="${alt}" loading="lazy"></button>`;
const opts = (k, o) => o.map(([t, v]) => `<label><input type="radio" name="${k}" value="${v}"><span>${t}</span></label>`).join('');
const note = (k, p = 'Anything to change') => `<input type="text" data-note="${k}" placeholder="${p}" aria-label="${p}">`;
const set = ([k, n, alts]) => `<section id="${k}" data-type="${n}"><h2>${n}</h2><div class="grid">${alts.map(([a, what], i) => `<figure>${fig(path.join(dir, `${k}_${L[i].toLowerCase()}.jpg`), `${n} ${L[i]}: ${a}`)}<figcaption><b>${L[i]}. ${a}</b><br>${what}.</figcaption></figure>`).join('')}</div>
<div class="rule" role="group" aria-label="Ruling for ${n}">${opts(k, [...alts.map((a, i) => [`${L[i]}. ${a[0]}`, L[i]]), ['Use all three for variety', 'Use all three'], ['None, try again', 'None, try again']])}${note(k)}</div></section>`;
const ask = (k, n, lead, o) => `<section data-type="${n}"><h2>${n}</h2><p class="lead">${lead}</p><div class="rule" role="group" aria-label="${n}">${opts(k, o.map(x => [x, x]))}${note(k)}</div></section>`;
const count = SETS.length + 3;
fs.writeFileSync(out, `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Road and rail mocks</title><style>
:root{color-scheme:dark;--bg:#0d0f13;--pn:#161a21;--ln:#2b313c;--tx:#dfe3e8;--mu:#98a1ad;--ac:#e0a145}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--tx);font:15px/1.5 "Segoe UI",system-ui,sans-serif}
main{max-width:1800px;margin:0 auto;padding:28px 24px 120px}h1{font-size:26px;margin:0 0 6px}h2{font-size:20px;margin:0 0 12px}p{margin:0}.lead{color:var(--mu);max-width:72ch}
nav{display:flex;flex-wrap:wrap;gap:6px 14px;margin:18px 0}nav a{color:var(--ac);text-decoration:none}nav a:hover{text-decoration:underline}
section{border-top:1px solid var(--ln);padding:26px 0 8px;margin-top:22px;scroll-margin-top:8px}.grid{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:16px}@media(max-width:1000px){.grid{grid-template-columns:1fr}}
figure{margin:0;min-width:0}.im{display:block;width:100%;padding:0;border:1px solid var(--ln);background:#000;cursor:zoom-in;border-radius:4px;overflow:hidden}.im img{display:block;width:100%;aspect-ratio:8/5;object-fit:cover}.now{max-width:760px}figcaption{padding:8px 2px 0;color:var(--mu)}figcaption b{color:var(--tx)}
.rule{display:flex;flex-wrap:wrap;gap:8px;margin:14px 0 0}.rule label{cursor:pointer}.rule input[type=radio]{position:absolute;opacity:0}.rule span{display:block;padding:7px 14px;border:1px solid var(--ln);border-radius:4px;background:var(--pn)}
.rule label:hover span{border-color:var(--mu)}.rule input:checked+span{background:var(--ac);border-color:var(--ac);color:#14100a;font-weight:600}.rule input:focus-visible+span,button:focus-visible,input:focus-visible,textarea:focus-visible{outline:2px solid var(--ac);outline-offset:2px}
input[type=text],textarea{background:var(--pn);border:1px solid var(--ln);border-radius:4px;color:var(--tx);font:inherit;padding:7px 10px;flex:1 1 220px;min-width:0}textarea{width:100%;min-height:80px}
.bar{position:fixed;left:0;right:0;bottom:0;background:var(--pn);border-top:1px solid var(--ln);padding:12px 24px;display:flex;gap:16px;align-items:center;flex-wrap:wrap}.bar button{font:inherit;font-weight:600;background:var(--ac);color:#14100a;border:0;border-radius:4px;padding:9px 18px;cursor:pointer}
dialog{border:0;padding:0;background:transparent;max-width:98vw;max-height:98vh}dialog::backdrop{background:rgba(0,0,0,.88)}dialog img{display:block;width:min(98vw,calc(96vh*1.6));height:auto;cursor:zoom-out}
</style></head><body><main><h1>Road and rail mocks</h1>
<p class="lead">Each picture is one tile, close up, on the farmland ground you picked, with a road or line crossing it. Click one to enlarge it. These come from the separate painter, so the game version will differ a little.</p>
<nav>${SETS.map(t => `<a href="#${t[0]}">${t[1]}</a>`).join('')}</nav>
<figure class="now">${fig(today, 'Roads in the game today')}<figcaption><b>Today, in the game.</b> Every tier is one bluish-grey thread, and rail is a faint grey ladder.</figcaption></figure>
${SETS.map(set).join('\n')}
${ask('far', 'How should the tiers tell apart from far off?', 'Close up, each tier has its own surface. At play zoom a road is a few pixels wide.', ['By colour: dirt, grey, dark', 'By width', 'Both'])}
${ask('ground', 'Should a road change with the ground it crosses?', 'The pictures are all farmland. A desert road could be sand-coloured, a forest road a cleared ride.', ['Same everywhere', 'Its edges and verges follow the ground', 'Surface and edges follow the ground'])}
${ask('things', 'Poles, lamps, fences and trees along routes', 'They make a route feel built, but add clutter at play zoom.', ['Close up only', 'At every zoom', 'Leave them out'])}
<section data-type="Anything else"><h2>Anything else</h2><textarea data-note="other" aria-label="Anything else" placeholder="Anything I missed, such as crossings, junctions or sea lanes"></textarea></section>
</main><div class="bar"><button id="copy">Copy my rulings</button><span id="st" role="status">Nothing chosen yet</span></div><dialog id="z"><img alt=""></dialog>
<script>
const blocks=[...document.querySelectorAll('[data-type]')],st=document.getElementById('st');
const read=()=>blocks.map(b=>{const r=b.querySelector('input:checked'),n=b.querySelector('[data-note]');const v=[r&&r.value,n&&n.value.trim()].filter(Boolean).join('. ');return v&&b.dataset.type+': '+v}).filter(Boolean);
const show=()=>{const n=document.querySelectorAll('input:checked').length;st.textContent=n?n+' of ${count} ruled':'Nothing chosen yet'};
const K='io-road-rulings',all=[...document.querySelectorAll('.rule input,textarea')];
const save=()=>{try{localStorage.setItem(K,JSON.stringify(all.map(i=>i.type==='radio'?i.checked:i.value)))}catch{}};
try{const s=JSON.parse(localStorage.getItem(K));if(s&&s.length===all.length)all.forEach((i,n)=>{i.type==='radio'?i.checked=s[n]:i.value=s[n]})}catch{}show();
document.addEventListener('change',()=>{show();save()});document.addEventListener('input',save);
document.getElementById('copy').onclick=async()=>{const l=read();if(!l.length){st.textContent='Choose something first';return}const t='Road and rail rulings\\n'+l.join('\\n');let ok=false;try{await navigator.clipboard.writeText(t);ok=true}catch{const a=document.createElement('textarea');a.value=t;document.body.append(a);a.select();ok=document.execCommand('copy');a.remove()}st.textContent=ok?'Copied. Paste it into the chat.':'Could not copy. Type your picks into the chat instead.'};
const z=document.getElementById('z');document.querySelectorAll('[data-zoom]').forEach(b=>b.onclick=()=>{const i=b.querySelector('img');z.firstChild.src=i.src;z.firstChild.alt=i.alt;z.showModal()});z.onclick=()=>z.close();
</script></body></html>`);
console.log(out, (fs.statSync(out).size / 1e6).toFixed(1) + ' MB');
