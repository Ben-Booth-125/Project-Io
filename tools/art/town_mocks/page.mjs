// Builds the town-mock ruling page: node page.mjs <folder of jpgs> <today.jpg> <out.html>
// Self-contained; its last button copies the rulings as text.
import fs from 'fs'; import path from 'path';
const [dir, today, out] = process.argv.slice(2), L = ['A', 'B', 'C'];
const TOWNS = [
  ['farm', 'Farmland towns', [['Market town', 'Red tile roofs, gardens behind, orchards and barns at the edge'], ['Village green', 'Thatch round a pond, windmills, orchards running into the wood'], ['County town', 'Grey brick blocks on a crossroads, sheds and grain silos']]],
  ['rock', 'Rocky towns', [['Stone terraces', 'Slate-roofed rows stepped behind dry-stone walls'], ['Walled hill town', 'A keep, two ring streets and round towers'], ['Company rows', 'Brick terraces, a works and spoil heaps']]],
  ['sav', 'Savanna towns', [['Ring homesteads', 'Round thatched huts inside thorn fences'], ['Mud-brick town', 'Flat roofs, walled yards, two tall towers'], ['Tin-roof station', 'A wide street, metal roofs, water towers and wind pumps']]],
  ['marsh', 'Marsh towns', [['Stilts and boardwalks', 'Timber houses on posts over the water'], ['Mounds and causeways', 'Small islands joined by raised roads, with windmills'], ['Canal town', 'Tall brick houses on a grid of canals and bridges']]],
  ['snow', 'Snow and ice towns', [['Snowbound timber', 'Steep white roofs among the firs'], ['Painted houses on bare rock', 'Bright walls, dark roofs, fuel tanks, pipes above ground'], ['Domes and corridors', 'A modern polar station, with cabins on legs']]],
  ['wood', 'Forest towns', [['Clearing town', 'Timber houses and gardens in a hole in the trees'], ['Under the canopy', 'Trees stand between every house, so the forest never stops'], ['Mill street', 'One long street with a sawmill and log stacks']]],
  ['des', 'Desert towns', [['Sandstone old town', 'Tight flat roofs, a blue dome, palms round the edge'], ['Walled town and gardens', 'A well inside, palm gardens outside the wall'], ['Camp town', 'Cabins, canopies, solar panels and tanks']]],
  ['moon', 'Airless towns', [['Buried domes', 'Earth banked up the sides, glass on top'], ['Streets under glass', 'One long glazed street with side halls'], ['Town in a crater', 'Ring terraces stepping down to a central dome']]],
  ['city', 'Big cities', [['Local edge, tower heart', 'The local houses outside, rising to glass towers'], ['Green fingers', 'Arms of towers with parkland between them'], ['Dense to the edge', 'A ring road, then fields. Sheds just outside']]]];
const WORKS = [
  ['mine', 'Mines', [['Open pit', 'Stepped benches cut into the tile itself'], ['Shaft and headframe', 'A tower, winding house and spoil heaps among the rocks'], ['Cliff workings', 'A row of tunnel mouths and a stepped mill']]],
  ['bfarm', 'Farms', [['Family farmstead', 'Barns, a yard, an orchard and a paddock'], ['Grain estate', 'Rows of silos, a lift tower and long sheds'], ['Watered circles', 'For dry ground: round fields and glasshouses']]],
  ['fac', 'Factories', [['Brick works', 'Saw-tooth roofs and tall chimneys'], ['Sheds and yards', 'Big metal sheds, containers, a fenced yard'], ['Smelter', 'Furnaces, chimneys and blackened ground']]],
  ['pow', 'Power stations', [['Cooling towers', 'A coal heap, a tall stack and pylons'], ['Sun field', 'Panels filling a levelled desert tile'], ['Wind ridge', 'Turbines spread across the whole tile']]]];
const img = f => `data:image/jpeg;base64,${fs.readFileSync(f).toString('base64')}`;
const fig = (f, alt) => `<button class="im" data-zoom><img src="${img(f)}" alt="${alt}" loading="lazy"></button>`;
const opts = (k, o) => o.map(([t, v]) => `<label><input type="radio" name="${k}" value="${v}"><span>${t}</span></label>`).join('');
const note = (k, p = 'Anything to change') => `<input type="text" data-note="${k}" placeholder="${p}" aria-label="${p}">`;
const set = ([k, n, alts]) => `<section id="${k}" data-type="${n}"><h2>${n}</h2><div class="grid">${alts.map(([a, what], i) => `<figure>${fig(path.join(dir, `${k}_${L[i].toLowerCase()}.jpg`), `${n} ${L[i]}: ${a}`)}<figcaption><b>${L[i]}. ${a}</b><br>${what}.</figcaption></figure>`).join('')}</div>
<div class="rule" role="group" aria-label="Ruling for ${n}">${opts(k, [...alts.map((a, i) => [`${L[i]}. ${a[0]}`, L[i]]), ['Use all three for variety', 'Use all three'], ['None, try again', 'None, try again']])}${note(k)}</div></section>`;
const ask = (k, n, lead, o) => `<section data-type="${n}"><h2>${n}</h2><p class="lead">${lead}</p><div class="rule" role="group" aria-label="${n}">${opts(k, o.map(x => [x, x]))}${note(k)}</div></section>`;
const count = TOWNS.length + WORKS.length + 3;
fs.writeFileSync(out, `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Town and building mocks</title><style>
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
</style></head><body><main><h1>Town and building mocks</h1>
<p class="lead">Each picture is one tile, close up, on the ground styles you already picked. Click one to enlarge it. These come from the separate painter, so the game version will differ a little.</p>
<nav>${[...TOWNS, ...WORKS].map(t => `<a href="#${t[0]}">${t[1]}</a>`).join('')}</nav>
<figure class="now">${fig(today, 'Towns in the game today')}<figcaption><b>Today, in the game.</b> Every town is the same grey grid, whatever ground it sits on.</figcaption></figure>
${TOWNS.map(set).join('\n')}
${WORKS.map(set).join('\n')}
${ask('what', 'What should decide a town’s look?', 'The pictures choose by ground alone. The people who founded a town could also shape it.', ['Ground only', 'Ground first, then the local culture', 'Culture first, then the ground'])}
${ask('grow', 'What happens as a town grows?', 'Local houses suit a village. A megacity could keep them at its edge, or lose them.', ['Keep the local look at every size', 'Local edge, modern centre', 'Fully modern once it is a city'])}
${ask('room', 'How much of its tile should a town cover?', 'Roads, gardens and fields take more room than today’s grid.', ['As mocked', 'Tighter, with more countryside', 'Fill the tile'])}
<section data-type="Anything else"><h2>Anything else</h2><textarea data-note="other" aria-label="Anything else" placeholder="Grounds or buildings I missed, or comments on the whole set"></textarea></section>
</main><div class="bar"><button id="copy">Copy my rulings</button><span id="st" role="status">Nothing chosen yet</span></div><dialog id="z"><img alt=""></dialog>
<script>
const blocks=[...document.querySelectorAll('[data-type]')],st=document.getElementById('st');
const read=()=>blocks.map(b=>{const r=b.querySelector('input:checked'),n=b.querySelector('[data-note]');const v=[r&&r.value,n&&n.value.trim()].filter(Boolean).join('. ');return v&&b.dataset.type+': '+v}).filter(Boolean);
const show=()=>{const n=document.querySelectorAll('input:checked').length;st.textContent=n?n+' of ${count} ruled':'Nothing chosen yet'};
const K='io-town-rulings',all=[...document.querySelectorAll('.rule input,textarea')];
const save=()=>{try{localStorage.setItem(K,JSON.stringify(all.map(i=>i.type==='radio'?i.checked:i.value)))}catch{}};
try{const s=JSON.parse(localStorage.getItem(K));if(s&&s.length===all.length)all.forEach((i,n)=>{i.type==='radio'?i.checked=s[n]:i.value=s[n]})}catch{}show();
document.addEventListener('change',()=>{show();save()});document.addEventListener('input',save);
document.getElementById('copy').onclick=async()=>{const l=read();if(!l.length){st.textContent='Choose something first';return}const t='Town and building rulings\\n'+l.join('\\n');let ok=false;try{await navigator.clipboard.writeText(t);ok=true}catch{const a=document.createElement('textarea');a.value=t;document.body.append(a);a.select();ok=document.execCommand('copy');a.remove()}st.textContent=ok?'Copied. Paste it into the chat.':'Could not copy. Type your picks into the chat instead.'};
const z=document.getElementById('z');document.querySelectorAll('[data-zoom]').forEach(b=>b.onclick=()=>{const i=b.querySelector('img');z.firstChild.src=i.src;z.firstChild.alt=i.alt;z.showModal()});z.onclick=()=>z.close();
</script></body></html>`);
console.log(out, (fs.statSync(out).size / 1e6).toFixed(1) + ' MB');
