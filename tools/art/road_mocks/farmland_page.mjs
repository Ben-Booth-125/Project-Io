// Builds the farmland tile-asset ruling page (BL-1957): node farmland_page.mjs <folder of jpgs> <out.html>
// Each road layout drawn into farmland, and four buildings on roaded farmland; its last button copies the rulings.
import fs from 'fs'; import path from 'path';
const [dir, out] = process.argv.slice(2);
const style = fs.readFileSync(new URL('../town_mocks/page.mjs', import.meta.url), 'utf8').match(/<style>[\s\S]*?<\/style>/)[0];
import { LAYOUTS, sidesOf, variants } from './layouts.js';
const NAMES = { 0: 'No road', 1: 'Dead end', 2: 'Sharp bend', 3: 'Wide bend', 4: 'Straight through' };
const shape = m => { const s = sidesOf(m); if (s.length < 2) return NAMES[s.length]; if (s.length === 2) return NAMES[(s[1] - s[0] === 1 || s[1] - s[0] === 5) ? 2 : s[1] - s[0] === 2 || s[1] - s[0] === 4 ? 3 : 4]; return s.length + '-way junction'; };
const GROUPS = [
  ['Road layouts on farmland', LAYOUTS.map((m, i) => ['lay_' + String(i).padStart(2, '0') + '_' + sidesOf(m).join(''), shape(m) + ' (' + (sidesOf(m).join(', ') || 'none') + ')', 'Roads leaving by side' + (sidesOf(m).length === 1 ? ' ' : 's ') + (sidesOf(m).join(', ') || 'none') + '. Turned and mirrored, this drawing covers ' + variants(m) + ' of the 64 layouts. The white pegs mark the hex corners'])],
  ['Buildings on roaded farmland', [['bld_depot_straight', 'Truck depot, road straight through', 'The road bends to run along the depot front; the depot stands in the room left, its yard the field ground worn'], ['bld_school_bend', 'School, road on a bend', 'The bend pulls toward one corner; the school and its playing field take the rest'], ['bld_chemical_t', 'Chemical works, at a three-way junction', 'The junction moves aside; the works sits in the widest angle between the roads'], ['bld_farmstead_end', 'Farmstead, at a dead end', 'The road ends in the farmyard']]],
];
const img = f => `data:image/jpeg;base64,${fs.readFileSync(f).toString('base64')}`;
const card = ([k, n, what]) => `<section id="${k}" data-type="${n}"><h2>${n}</h2><div class="one"><button class="im" data-zoom><img src="${img(path.join(dir, k + '.jpg'))}" alt="${n}: ${what}" loading="lazy"></button><div><p class="lead">${what}.</p>
<div class="rule" role="group" aria-label="Ruling for ${n}">${['Take it', 'Take it, with the changes noted', 'Try again'].map(v => `<label><input type="radio" name="${k}" value="${v}"><span>${v}</span></label>`).join('')}<input type="text" data-note="${k}" placeholder="What to change" aria-label="What to change for ${n}"></div></div></div></section>`;
const all = GROUPS.flatMap(g => g[1]);
fs.writeFileSync(out, `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Farmland tile asset mocks</title>${style.replace('</style>', '.one{display:grid;grid-template-columns:minmax(0,3fr) minmax(0,2fr);gap:20px;align-items:start}@media(max-width:1000px){.one{grid-template-columns:1fr}}h3{font-size:22px;margin:40px 0 0;color:var(--ac)}</style>')}</head><body><main><h1>Farmland tile asset mocks</h1>
<p class="lead">Farmland drawn as tile assets: each road layout painted into the ground, with grass verges where the fields stop, and four buildings fitted to their roads. Turning and mirroring fold the 64 ways a road can leave a hex into these 13 drawings. Click a picture to enlarge it. These come from the separate painter, which is what would make the shipped assets.</p>
<nav>${all.map(([k, n]) => `<a href="#${k}">${n}</a>`).join('')}</nav>
${GROUPS.map(([g, xs]) => `<h3>${g}</h3>` + xs.map(card).join('\n')).join('\n')}
<section data-type="Anything else"><h2>Anything else</h2><textarea data-note="other" aria-label="Anything else" placeholder="Comments on the whole approach: verges, hedges, how buildings fit their roads, which tier to do next"></textarea></section>
</main><div class="bar"><button id="copy">Copy my rulings</button><span id="st" role="status">Nothing chosen yet</span></div><dialog id="z"><img alt=""></dialog>
<script>
const blocks=[...document.querySelectorAll('[data-type]')],st=document.getElementById('st');
const read=()=>blocks.map(b=>{const r=b.querySelector('input:checked'),n=b.querySelector('[data-note]');const v=[r&&r.value,n&&n.value.trim()].filter(Boolean).join('. ');return v&&b.dataset.type+': '+v}).filter(Boolean);
const show=()=>{const n=document.querySelectorAll('input:checked').length;st.textContent=n?n+' of ${all.length} ruled':'Nothing chosen yet'};
const K='io-farmland-asset-rulings',inp=[...document.querySelectorAll('.rule input,textarea')];
const save=()=>{try{localStorage.setItem(K,JSON.stringify(inp.map(i=>i.type==='radio'?i.checked:i.value)))}catch{}};
try{const s=JSON.parse(localStorage.getItem(K));if(s&&s.length===inp.length)inp.forEach((i,n)=>{i.type==='radio'?i.checked=s[n]:i.value=s[n]})}catch{}show();
document.addEventListener('change',()=>{show();save()});document.addEventListener('input',save);
document.getElementById('copy').onclick=async()=>{const l=read();if(!l.length){st.textContent='Choose something first';return}const t='Farmland tile asset rulings\\n'+l.join('\\n');let ok=false;try{await navigator.clipboard.writeText(t);ok=true}catch{const a=document.createElement('textarea');a.value=t;document.body.append(a);a.select();ok=document.execCommand('copy');a.remove()}st.textContent=ok?'Copied. Paste it into the chat.':'Could not copy. Type your picks into the chat instead.'};
const z=document.getElementById('z');document.querySelectorAll('[data-zoom]').forEach(b=>b.onclick=()=>{const i=b.querySelector('img');z.firstChild.src=i.src;z.firstChild.alt=i.alt;z.showModal()});z.onclick=()=>z.close();
</script></body></html>`);
console.log(out, all.length, 'types', (fs.statSync(out).size / 1e6).toFixed(1) + ' MB');
