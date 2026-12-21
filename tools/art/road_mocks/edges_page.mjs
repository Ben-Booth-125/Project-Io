// Builds the plot-edge ruling page (BL-1957): node edges_page.mjs <folder of jpgs> <out.html>
// Each tile set\u2019s plot edge on a depot, a road straight through and a junction; its last button copies the rulings.
import fs from 'fs'; import path from 'path';
const [dir, out] = process.argv.slice(2);
const style = fs.readFileSync(new URL('../town_mocks/page.mjs', import.meta.url), 'utf8').match(/<style>[\s\S]*?<\/style>/)[0];
import { SET_EDGES } from './layouts.js';
const GROUPS = [['Plot edges by tile set', Object.entries(SET_EDGES).map(([k, e]) => ['edge_' + k, e.name + ': ' + e.what, 'The depot in its plot on ' + e.name.toLowerCase() + ', bounded by ' + e.what + '; left, a road straight through; right, a three-way junction. The verge and the yard take the set\u2019s own ground'])]];
const img = f => `data:image/jpeg;base64,${fs.readFileSync(f).toString('base64')}`;
const card = ([k, n, what]) => `<section id="${k}" data-type="${n}"><h2>${n}</h2><div class="one"><button class="im" data-zoom><img src="${img(path.join(dir, k + '.jpg'))}" alt="${n}: ${what}" loading="lazy"></button><div><p class="lead">${what}.</p>
<div class="rule" role="group" aria-label="Ruling for ${n}">${['Take it', 'Take it, with the changes noted', 'Try again'].map(v => `<label><input type="radio" name="${k}" value="${v}"><span>${v}</span></label>`).join('')}<input type="text" data-note="${k}" placeholder="What to change" aria-label="What to change for ${n}"></div></div></div></section>`;
const all = GROUPS.flatMap(g => g[1]);
fs.writeFileSync(out, `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Plot edge mocks</title>${style.replace('</style>', '.one{display:grid;grid-template-columns:minmax(0,3fr) minmax(0,2fr);gap:20px;align-items:start}@media(max-width:1000px){.one{grid-template-columns:1fr}}h3{font-size:22px;margin:40px 0 0;color:var(--ac)}</style>')}</head><body><main><h1>Plot edge mocks</h1>
<p class="lead">Farmland bounds a building\u2019s plot with a hedge. These are the other fifteen tile sets, each with an edge of its own material, on a depot beside a straight road and at a three-way junction. Mountain, highland, canyon, crater and rift are features rather than sets, and are not shown. Click a picture to enlarge it.</p>
<nav>${all.map(([k, n]) => `<a href="#${k}">${n}</a>`).join('')}</nav>
${GROUPS.map(([g, xs]) => `<h3>${g}</h3>` + xs.map(card).join('\n')).join('\n')}
<section data-type="Anything else"><h2>Anything else</h2><textarea data-note="other" aria-label="Anything else" placeholder="Anything across all the sets: edge height, plot colour, verges"></textarea></section>
</main><div class="bar"><button id="copy">Copy my rulings</button><span id="st" role="status">Nothing chosen yet</span></div><dialog id="z"><img alt=""></dialog>
<script>
const blocks=[...document.querySelectorAll('[data-type]')],st=document.getElementById('st');
const read=()=>blocks.map(b=>{const r=b.querySelector('input:checked'),n=b.querySelector('[data-note]');const v=[r&&r.value,n&&n.value.trim()].filter(Boolean).join('. ');return v&&b.dataset.type+': '+v}).filter(Boolean);
const show=()=>{const n=document.querySelectorAll('input:checked').length;st.textContent=n?n+' of ${all.length} ruled':'Nothing chosen yet'};
const K='io-edge-rulings',inp=[...document.querySelectorAll('.rule input,textarea')];
const save=()=>{try{localStorage.setItem(K,JSON.stringify(inp.map(i=>i.type==='radio'?i.checked:i.value)))}catch{}};
try{const s=JSON.parse(localStorage.getItem(K));if(s&&s.length===inp.length)inp.forEach((i,n)=>{i.type==='radio'?i.checked=s[n]:i.value=s[n]})}catch{}show();
document.addEventListener('change',()=>{show();save()});document.addEventListener('input',save);
document.getElementById('copy').onclick=async()=>{const l=read();if(!l.length){st.textContent='Choose something first';return}const t='Plot edge rulings\\n'+l.join('\\n');let ok=false;try{await navigator.clipboard.writeText(t);ok=true}catch{const a=document.createElement('textarea');a.value=t;document.body.append(a);a.select();ok=document.execCommand('copy');a.remove()}st.textContent=ok?'Copied. Paste it into the chat.':'Could not copy. Type your picks into the chat instead.'};
const z=document.getElementById('z');document.querySelectorAll('[data-zoom]').forEach(b=>b.onclick=()=>{const i=b.querySelector('img');z.firstChild.src=i.src;z.firstChild.alt=i.alt;z.showModal()});z.onclick=()=>z.close();
</script></body></html>`);
console.log(out, all.length, 'types', (fs.statSync(out).size / 1e6).toFixed(1) + ' MB');
