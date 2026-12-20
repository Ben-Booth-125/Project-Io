// Puts the rendered mocks on one page with a ruling under each: node page.mjs <folder of jpgs> <out.html>
// The page is self-contained, and its last button copies the rulings as text.
import fs from 'fs'; import path from 'path';
const [dir, out] = process.argv.slice(2);
// key, name, share of the home world's land (of 11,972 tiles), [letter, name, what it is, how its groups differ]
const T = [
['grass','Grassland','24%',[['Patchwork farms','Ploughed strips, hedges and small woods','Golden strip fields beside green pasture'],['Open meadow','Long grass, flowers, lone trees, a stream','Dry golden plain beside wet flowering meadow'],['Rolling downs','Round green hills with copses and chalk paths','Stepped hillsides beside hills part under crop']]],
['scrub','Scrub','15%',[['Heath','A mosaic of low flowering shrubs and grey stone','Purple heather beside rust-red bracken'],['Bushy gullies','Bare slopes, with bushes thick along dry gullies','Pale gullies one way, red ones another'],['Stony scrub','Pale boulders between round bushes','Dry and tawny beside grey and green']]],
['forest','Forest','12%',[['Old woodland','Large mixed crowns, clearings and a small lake','Deep green beside olive with wide glades'],['Conifer ridges','Dense firs with rock breaking through','Blue-green firs beside dark green ones on steeper ground'],['Managed stands','Blocks of different trees, with felled clearings','Autumn colours beside a green mix']]],
['marsh','Marsh','6%',[['Braided channels','Streams splitting through reeds','Yellow reeds beside lusher green'],['Pools and reedbeds','Open water with lily pads and tall reed edges','Golden reeds, wide water beside green reeds, small pools'],['Striped bog','Long dark pools between mossy ridges','Rust-red moss beside green, striped another way']]],
['rocky','Rocky ground','25% with barren',[['Crags in turf','Clusters of standing rock on grass','Grey spires beside broad brown blocks'],['Stepped slabs','Layered rock ledges with cracks','Grey wide steps beside brown fine ones'],['Broken blocks','Cracked, tilted blocks with moss in the gaps','Blue-grey beside brown']]],
['barren','Barren ground','25% with rocky',[['Dry washes','Stony ground cut by pale sandy channels','Ochre beside red'],['Cracked clay','Dried mud flats between gravel rises','Cream clay beside red clay'],['Low mesas','Flat-topped hills with banded cliffs','One large red mesa beside several low tan ones']]],
['dunes','Dunes','2%',[['Crescent dunes','Separate curved dunes over hard ground','Large pale dunes beside small red ones'],['Long ridges','Parallel sand ridges','Wide golden ridges beside fine pale ones'],['Sand sea','Tall irregular dunes round white pans','Golden sand beside rose sand']]],
['salt','Salt flats','none here',[['Crust polygons','White plates with raised edges','Large plates beside small ones'],['Brine pools','Coloured water in white crust','Turquoise brine beside pink'],['Shrinking lake','Old shorelines ringed round the last water','Small blue lake beside a wide pale one']]],
['volcanic','Volcanic ground','1% with ash',[['Cone and flow','One volcano with a lava flow','Active cone beside an old wooded one'],['Cracked lava','Dark plates, glowing between','Glowing beside cold with yellow lichen'],['Basalt blocks','Tightly packed dark columns','High steps beside low ones']]],
['ash','Ash','1% with volcanic',[['Buried forest','Grey ash with dead trunks standing in it','Cold grey beside warm grey'],['Gullied ash','Soft ash cut by rain','Grey beside reddish'],['Cinder cones','A field of small cones','Red cones beside grey']]],
['metallic','Metallic ground','other bodies',[['Ore bands','Stripes of rust, iron and ore','Orange and iron beside green and slate'],['Metal plates','Raised, rust-edged slabs','Steel beside brass'],['Nodule field','Scattered metal lumps in dust','Brown ground beside grey']]],
['regolith','Regolith','other bodies',[['Cratered plain','Craters of every size','Heavily cratered grey beside sparse tan'],['Fresh impact','One crater with bright rays and thrown rock','A large crater beside a small one'],['Smooth plain','Low ridges and a long winding trench','Dark with a trench beside tan with ridges']]],
['snow','Snow','15% with ice',[['Wind-carved snow','Long ridges shaped by wind','Soft white ridges beside sharper blue-white ones'],['Snow, rock and firs','Rock and snowy trees through the snow','Open snow beside dense firs'],['Frozen lakes','Drifts round cracked lake ice','Several small lakes beside one large one']]],
['ice','Ice','15% with snow',[['Glacier','Flowing ice split by crevasses','Wide crevasses with a rock trail beside fine ones'],['Broken ice','Plates pushed up into ridges','Large plates beside small ones'],['Melt pools','White ice with blue pools and streams','Many small pools beside fewer, larger ones']]],
['mountain','Mountain','2%',[['Single peak','The whole group is one mountain','Snowy grey peak beside a bare red one'],['Parallel ridges','Long ranges with wooded valleys','Grey snow-topped ranges beside red dry ones'],['Jagged horns','Sharp peaks round a high lake','A ring with a lake beside a taller spire']]],
['highland','Highland','11%',[['Wooded tables','Flat-topped steps with cliffs and trees','Green with firs beside red cliffs with broadleaf'],['Open moor','Bare hills, small lakes and loose stone','Brown moor beside purple']]],
['canyon','Canyon','1%',[['River gorge','One deep stepped gorge with a river','Red walls beside tan'],['Slot maze','Blocks split by many narrow passages','Red blocks beside pale']]],
['crater','Crater','1%',[['Dry crater','Stepped walls and a bare floor','Central peak beside a dark lava floor'],['Crater lake','Old crater with water and trees','Lake with an island beside a green lake']]],
['rift','Rift','under 1%',[['Open fissure','A deep stepped split in the ground','Lava at the bottom beside water'],['Tilted blocks','Land broken into leaning slabs','Dry with salt beside green with pools']]],
];
const N = [
['rainforest','Rainforest','Look','Hot, wet forest. Tall uneven canopy, flowering trees, brown river, mist.'],
['taiga','Northern forest','Look','Cold forest. Thin dark firs, open ground and many lakes.'],
['savanna','Savanna','Look','Hot, dry grassland. Golden grass, scattered trees, termite mounds.'],
['tundra','Tundra','Look','Cold scrub. Frost-cracked moss plates, ponds and snow patches.'],
['badlands','Badlands','Look','Eroded barren hills with strong colour bands.'],
['delta','Mangrove delta','Look','Warm coastal marsh. Dense low trees cut by tidal channels.'],
['burnt','Burnt forest','Look','Forest after fire or fighting, then regrowing. Needs something to trigger it.'],
['karst','Stone towers','Rules','Tall limestone towers over paddies. Could be strong defence and hard to cross.'],
['springs','Hot springs','Rules','Coloured pools on volcanic ground. Could give geothermal power.'],
['oasis','Oasis','Rules','Water and palms inside dunes. Could be the one place in a desert to settle.'],
['terraces','Terraced hills','Rules','Stepped farms on high ground. Could let highland grow food.'],
];
const img = k => { const p = path.join(dir, k + '.jpg'); return fs.existsSync(p) ? 'data:image/jpeg;base64,' + fs.readFileSync(p).toString('base64') : null; };
const fig = (k, cap) => { const s = img(k); return s ? `<button class="im" data-zoom aria-label="Enlarge: ${cap}"><img loading="lazy" src="${s}" alt="${cap}"></button>` : `<div class="im none">No example on the home world</div>`; };
const L = 'ABC';
const opts = (n, list) => list.map(([v, t], i) => `<label><input type="radio" name="${n}" value="${v}"><span>${t}</span></label>`).join('');
const types = T.map(([k, n, share, alts]) => `<section id="${k}" data-type="${n}"><header><h2>${n}</h2><p>${/%/.test(share) ? share.replace('%', '% of home-world land,').replace(/,$/, '') : share === 'none here' ? 'None on this home world' : 'Found on ' + share}</p></header>
<div class="grid"><figure class="now">${fig('now_' + k, n + ' today')}<figcaption><b>Today</b></figcaption></figure>
${alts.map(([a, what, diff], i) => `<figure>${fig(k + '_' + L[i].toLowerCase(), n + ' ' + L[i] + ', ' + a)}<figcaption><b>${L[i]}. ${a}</b><br>${what}.<br><span class="d">Left and right: ${diff.replace(/^./, c => c.toLowerCase())}.</span></figcaption></figure>`).join('')}</div>
<div class="rule" role="group" aria-label="Ruling for ${n}">${opts(k, [...alts.map((a, i) => [L[i] + ' (' + a[0] + ')', L[i]]), ['Mix: use them all, one per group', 'Mix them all'], ['None, try again', 'None, try again'], ['Keep today', 'Keep today']])}<input type="text" data-note="${k}" placeholder="Anything to change" aria-label="Note on ${n}"></div></section>`).join('\n');
const news = N.map(([k, n, kind, what]) => `<figure data-type="${n}">${fig('new_' + k, n)}<figcaption><b>${n}</b> <span class="tag">${kind === 'Look' ? 'Look only' : 'Would need rules'}</span><br>${what}</figcaption><div class="rule">${opts('new_' + k, [['Add', 'Add'], ['Later', 'Later'], ['No', 'No']])}<input type="text" data-note="new_${k}" placeholder="Note" aria-label="Note on ${n}"></div></figure>`).join('\n');
fs.writeFileSync(out, `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Tile set mocks</title><style>
:root{color-scheme:dark;--bg:#0d0f13;--pn:#161a21;--ln:#2b313c;--tx:#dfe3e8;--mu:#98a1ad;--ac:#e0a145}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--tx);font:15px/1.5 "Segoe UI",system-ui,sans-serif}
main{max-width:1720px;margin:0 auto;padding:28px 24px 120px}h1{font-size:26px;margin:0 0 6px}h2{font-size:20px;margin:0}p{margin:0}.lead{color:var(--mu);max-width:72ch}
nav{display:flex;flex-wrap:wrap;gap:6px 14px;margin:18px 0 8px}nav a{color:var(--ac);text-decoration:none}nav a:hover{text-decoration:underline}
section{border-top:1px solid var(--ln);padding:26px 0 8px;margin-top:22px;scroll-margin-top:8px}section>header{display:flex;gap:12px;align-items:baseline;margin-bottom:12px}section>header p{color:var(--mu)}
.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px}.news{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,460px),1fr));gap:22px}
@media(max-width:800px){.grid{grid-template-columns:1fr}}
figure{margin:0;min-width:0}.im{display:block;width:100%;padding:0;border:1px solid var(--ln);background:#000;cursor:zoom-in;border-radius:4px;overflow:hidden}.im img{display:block;width:100%;aspect-ratio:8/5;object-fit:cover}
.none{aspect-ratio:8/5;display:grid;place-items:center;color:var(--mu);background:var(--pn);cursor:default}figcaption{padding:8px 2px 0}.d{color:var(--mu)}.tag{color:var(--mu);font-size:13px;margin-left:6px}
.rule{display:flex;flex-wrap:wrap;gap:8px;margin:14px 0 0}.rule label{cursor:pointer}.rule input[type=radio]{position:absolute;opacity:0}.rule span{display:block;padding:7px 14px;border:1px solid var(--ln);border-radius:4px;background:var(--pn)}
.rule label:hover span{border-color:var(--mu)}.rule input:checked+span{background:var(--ac);border-color:var(--ac);color:#14100a;font-weight:600}.rule input:focus-visible+span,button:focus-visible,input:focus-visible,textarea:focus-visible{outline:2px solid var(--ac);outline-offset:2px}
input[type=text],textarea{background:var(--pn);border:1px solid var(--ln);border-radius:4px;color:var(--tx);font:inherit;padding:7px 10px;flex:1 1 220px;min-width:0}textarea{width:100%;min-height:80px;margin-top:8px}
.bar{position:fixed;left:0;right:0;bottom:0;background:var(--pn);border-top:1px solid var(--ln);padding:12px 24px;display:flex;gap:16px;align-items:center;flex-wrap:wrap}.bar button{font:inherit;font-weight:600;background:var(--ac);color:#14100a;border:0;border-radius:4px;padding:9px 18px;cursor:pointer}
dialog{border:0;padding:0;background:transparent;max-width:98vw;max-height:98vh}dialog::backdrop{background:rgba(0,0,0,.88)}dialog img{display:block;width:min(98vw,calc(96vh*1.6));height:auto;cursor:zoom-out}
</style></head><body><main><h1>Tile set mocks</h1>
<p class="lead">Each mock shows two separate groups of one tile type, at the closest zoom. The two should look like two places, not one texture used twice. Click a picture to enlarge it.</p><p class="lead">These are mocks from a separate renderer, so the game version will differ a little. “Today” pictures are the real game.</p>
<nav>${T.map(t => `<a href="#${t[0]}">${t[1]}</a>`).join('')}<a href="#new">New types</a></nav>
<section id="groups" data-type="How far apart groups look" style="margin-top:8px"><header><h2>How different should two groups look?</h2></header><p class="lead">The mocks use a strong difference: colour, shape and one landmark feature each.</p>
<div class="rule">${opts('groups', [['Strong, as mocked', 'Strong, as mocked'], ['Medium: shape and features differ, colour stays close', 'Medium: keep colours close'], ['Subtle', 'Subtle']])}<input type="text" data-note="groups" placeholder="Note" aria-label="Note on group difference"></div></section>
${types}
<section id="new"><header><h2>New types</h2></header><p class="lead" style="margin-bottom:16px">“Look only” types dress ground the game already has, chosen by climate or place. Those that would need rules change how the tile plays, so each needs its own design first.</p><div class="news">${news}</div></section>
<section data-type="Anything else"><header><h2>Anything else</h2></header><textarea data-note="other" aria-label="Anything else" placeholder="Types I missed, or comments on the whole set"></textarea></section>
</main><div class="bar"><button id="copy">Copy my rulings</button><span id="st" role="status">Nothing chosen yet</span></div><dialog id="z"><img alt=""></dialog>
<script>
const blocks=[...document.querySelectorAll('[data-type]')],st=document.getElementById('st');
const read=()=>blocks.map(b=>{const r=b.querySelector('input:checked'),n=b.querySelector('[data-note]');const v=[r&&r.value,n&&n.value.trim()].filter(Boolean).join('. ');return v&&b.dataset.type+': '+v}).filter(Boolean);
const show=()=>{const n=document.querySelectorAll('input:checked').length;st.textContent=n?n+' of ${T.length + N.length + 1} ruled':'Nothing chosen yet'};
const K='io-tile-rulings',all=[...document.querySelectorAll('.rule input,textarea')];
const save=()=>{try{localStorage.setItem(K,JSON.stringify(all.map(i=>i.type==='radio'?i.checked:i.value)))}catch{}};
try{const s=JSON.parse(localStorage.getItem(K));if(s&&s.length===all.length)all.forEach((i,n)=>{i.type==='radio'?i.checked=s[n]:i.value=s[n]})}catch{}show();
document.addEventListener('change',show);document.addEventListener('input',save);
document.getElementById('copy').onclick=async()=>{const l=read();if(!l.length){st.textContent='Choose something first';return}const t='Tile set rulings\\n'+l.join('\\n');let ok=false;try{await navigator.clipboard.writeText(t);ok=true}catch{const a=document.createElement('textarea');a.value=t;document.body.append(a);a.select();ok=document.execCommand('copy');a.remove()}st.textContent=ok?'Copied. Paste it into the chat.':'Could not copy. Select the text in the box at the bottom.';if(!ok){const o=document.querySelector('[data-note=other]');o.value=t}};
const z=document.getElementById('z');document.querySelectorAll('[data-zoom]').forEach(b=>b.onclick=()=>{const i=b.querySelector('img');z.firstChild.src=i.src;z.firstChild.alt=i.alt;z.showModal()});z.onclick=()=>z.close();
</script></body></html>`);
console.log(out, (fs.statSync(out).size / 1e6).toFixed(1) + ' MB');
