// The building-asset export page (BL-1957), run by export.mjs in headless Edge. For each building:
// <key>.png   the yard: its paint where the plot is cleared, transparent elsewhere, 256 px over the plot square;
// <key>_top.png its solids from straight above, lit from the scene's sun with no cast shadow, transparent elsewhere;
// <key>.json  its solids as parts in plot units (x east, y toward the front, h up), for the game to mesh.
import { makeKit, toMesh, X0, Y0, WW, HH, PX, PY } from '/kit.js';
import { drawAsset, drawPlot, PLOT_S } from '/layouts.js';
const log = m => fetch('/log', { method: 'POST', body: String(m) });
// A building covers x, y in [-.74, .74] plot units (the plot's long half-extent); a set's plot_<set> covers
// [-.80, .80] plot units, so its edge fits, drawn at PLOT_S hex radii a plot unit: its parts' unit is PLOT_S.
const N = 256, SS = 4;
try {
  const { jobs } = await (await fetch('/jobs')).json(), MW = PX / 2, MH = PY / 2;
  const cv = document.createElement('canvas'); cv.width = cv.height = N * SS; const gl = cv.getContext('webgl2', { premultipliedAlpha: false, preserveDrawingBuffer: true, antialias: true });
  const sh = (t, s) => { const h = gl.createShader(t); gl.shaderSource(h, s); gl.compileShader(h); if (!gl.getShaderParameter(h, gl.COMPILE_STATUS)) throw gl.getShaderInfoLog(h); return h; };
  const pg = gl.createProgram(); gl.attachShader(pg, sh(gl.VERTEX_SHADER, `#version 300 es
uniform float uE; layout(location=0) in vec3 p; layout(location=1) in vec3 n; layout(location=2) in vec3 c; out vec3 N,K; void main(){ N=n; K=c; gl_Position=vec4(p.x/uE,-p.z/uE,-p.y*.5/uE,1.); }`));
  gl.attachShader(pg, sh(gl.FRAGMENT_SHADER, `#version 300 es
precision highp float; in vec3 N,K; out vec4 o; const vec3 L=normalize(vec3(-.62,.66,-.42));
void main(){ vec3 n=normalize(N); if(n.y<0.) n=-n; vec3 c=pow(K,vec3(2.2)); vec3 l=c*(vec3(1.75,1.60,1.32)*max(dot(n,L),0.)+mix(vec3(.17,.15,.12),vec3(.34,.40,.48),n.y*.5+.5)*1.15); l=mix(vec3(dot(l,vec3(.2126,.7152,.0722))),l,.80)*.88; l=l/(1.+.22*l); o=vec4(pow(clamp(l,0.,1.),vec3(1./2.2)),1.); }`));
  gl.linkProgram(pg); const vb = gl.createBuffer(), va = gl.createVertexArray(); gl.bindVertexArray(va); gl.bindBuffer(gl.ARRAY_BUFFER, vb); for (let i = 0; i < 4; i++) { gl.enableVertexAttribArray(i); gl.vertexAttribPointer(i, 3, gl.FLOAT, false, 48, i * 12); }
  const out = document.createElement('canvas'); out.width = out.height = N; const og = out.getContext('2d'); og.imageSmoothingQuality = 'high';
  const send = async (name, c, type = 'image/png') => { const b = await new Promise(r => c.toBlob(r, type)); await fetch('/img/' + name, { method: 'POST', body: b }); };
  // the plot square on the kit's canvases, in their pixels
  const px = x => (x - X0) / WW * MW, py = y => (y - Y0) / HH * MH;
  for (const key of jobs) { try {
    const plot = key.startsWith('plot_'), unit = plot ? PLOT_S : 1, ext = plot ? .80 : .74, E = ext * unit, sx = px(-E), sy = py(-E), sw = px(E) - sx, shh = py(E) - sy;
    const K = makeKit(7); if (plot) drawPlot(K, key.slice(5)); else drawAsset(K, key); const [pc, mc] = K.canvases;
    // yard: alpha = paint alpha x cleared, water (the mask's green) opaque in the scene's water colour; the bare yard is the ground drawing's
    const t = document.createElement('canvas'); t.width = t.height = N; const tg = t.getContext('2d'); tg.imageSmoothingQuality = 'high'; tg.drawImage(pc, sx, sy, sw, shh, 0, 0, N, N); const pd = tg.getImageData(0, 0, N, N);
    tg.clearRect(0, 0, N, N); tg.drawImage(mc, sx, sy, sw, shh, 0, 0, N, N); const md = tg.getImageData(0, 0, N, N).data, d = pd.data;
    for (let i = 0; i < d.length; i += 4) { const k = Math.min(1, Math.max(0, (md[i] / 255 - .15) / .7)); d[i + 3] = Math.round(d[i + 3] * k); if (md[i + 1] > 127) { d[i] = 38; d[i + 1] = 66; d[i + 2] = 74; d[i + 3] = 255; } }
    tg.putImageData(pd, 0, 0); await send(key, t);
    // solids from above
    const mesh = toMesh(K.parts, () => 0), n = mesh.length / 12; gl.viewport(0, 0, N * SS, N * SS); gl.clearColor(0, 0, 0, 0); gl.enable(gl.DEPTH_TEST); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.useProgram(pg); gl.uniform1f(gl.getUniformLocation(pg, 'uE'), E); gl.bindBuffer(gl.ARRAY_BUFFER, vb); gl.bufferData(gl.ARRAY_BUFFER, mesh, gl.STATIC_DRAW); if (n) gl.drawArrays(gl.TRIANGLES, 0, n);
    og.clearRect(0, 0, N, N); og.drawImage(cv, 0, 0, N, N); await send(key + '_top', out);
    // parts, in plot units with y toward the front (the kit's y), rounded
    const r = v => typeof v === 'number' ? Math.round(v * 1e4) / 1e4 : Array.isArray(v) ? v.map(r) : v;
    const parts = K.parts.map(p => Object.fromEntries(Object.entries(p).filter(([k]) => k !== 'seed').map(([k, v]) => [k, r(v)])));
    await fetch('/json/' + key, { method: 'POST', body: JSON.stringify({ key, units: 'plot', unit, extent: ext, plot: [.74, .66], front: '+y', parts }) });
    await log(`${key} ${parts.length} parts ${n / 3 | 0} tris`);
  } catch (e) { await log('FAIL ' + key + ' ' + (e.stack ?? e)); } }
} catch (e) { await log('FAIL ' + (e.stack ?? e)); }
await fetch('/done', { method: 'POST' });
