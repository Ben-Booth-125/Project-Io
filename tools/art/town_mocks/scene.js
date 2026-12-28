// Draws each town mock: the ruled ground (from tile_mocks), its paint, its buildings, then the game's view.
import { makeKit, toMesh, hex, X0, Y0, WW, HH, PX, PY } from '/kit.js';
import { towns } from '/towns.js';
const log = m => fetch('/log', { method: 'POST', body: String(m) });
const f1 = x => Number.isInteger(x) ? x + '.' : String(x), ORG = `vec2(${f1(X0)},${f1(Y0)})`, EXT = `vec2(${f1(WW)},${f1(HH)})`;
const FP = `#version 300 es
precision highp float; precision highp int; precision highp sampler2D;
`;
const VQ = `#version 300 es
out vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0,1);}`;
const LIT = `const vec3 L=normalize(vec3(-.62,.66,-.42)); uniform sampler2D A,B,M,S; uniform mat4 uS;
vec2 T(vec2 p){ return (p-${ORG})/${EXT}; }
float G(vec2 p){ return textureLod(A,T(p),0.).a; } float H(vec2 p){ return max(G(p),textureLod(M,T(p),0.).r); }
float gs(vec3 q){ float s=1.; for(int i=1;i<60;i++){ float t=.008+float(i)*float(i)*.0005; vec3 r=q+L*t; float d=r.y-G(r.xz); if(d<0.) s=min(s,1.-clamp(-d/(t*.10+.006),0.,1.)); if(s<.01) break; } return s; }
float ms(vec3 q){ vec3 c=(uS*vec4(q,1.)).xyz*.5+.5; float s=0.; for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++) s+=step(c.z-.0005,textureLod(S,c.xy+vec2(i,j)/4096.,0.).r); return s/9.; }
float occ(vec3 q){ float ao=0.; for(int i=0;i<14;i++){ float w=float(i)*2.39996; float r=.015+.22*float(i*i)/169.; vec2 d=vec2(cos(w),sin(w))*r; ao+=clamp((H(q.xz+d)-q.y)/r,0.,1.3); } return 1.-ao/14.*.95; }
vec3 tone(vec3 l){ l=mix(vec3(dot(l,vec3(.2126,.7152,.0722))),l,.80)*.88; l=l/(1.+.22*l); return pow(clamp(l,0.,1.),vec3(1./2.2)); }
vec3 sky(float y){ return mix(vec3(.17,.15,.12),vec3(.34,.40,.48),y*.5+.5); }
`;
const CAM = `uniform vec3 uRo; uniform float uAsp; const float TL=.8901179; const vec3 V=vec3(0.,-sin(TL),-cos(TL)),U=vec3(0.,cos(TL),-sin(TL)),R=vec3(1.,0.,0.); const float F=3.1716;
`;
const groundFs = (common, base, code) => FP + `layout(location=0) out vec4 o0; layout(location=1) out vec4 o1; in vec2 uv; uniform sampler2D P,C; uniform vec3 uBare; uniform vec2 uOff; uniform int uK; uniform float uLev; uniform float uFlat,uCalm,uD; uniform bool uPre,uProbe; uniform sampler2D LV;
${common}${base}
void ground(vec2 p, float I, float D, int k, float s, inout float h, inout vec3 c, inout float wet, inout float glow){
${code}
}
void main(){ vec2 w=${ORG}+uv*${EXT}; vec2 p=w+cen(uK)+uOff; float h=.22*fbm(p*.5+3.),wet=0.,glow=0.; vec3 c; float nh; neighbour(p,nh,c);
 ground(p,1.,uD,uK,uSeed+float(uK)*37.,h,c,wet,glow); if(uProbe){ o0=gPlant; o1=vec4(0.); return; } vec4 a=texture(P,uv); vec3 m=texture(C,uv).rgb; float k=ss(.15,.85,m.r); float g=.86+.20*fbm(w*22.)+.10*(vn(w*90.)-.5);
 if(uPre){ o0=vec4(c,h); o1=vec4(0.); return; } float lv=uFlat>.5?uLev:texture(LV,uv).r, ex=h-lv-.02; if(ex>0.) h=lv+.02+ex*mix(uCalm,1.,ss(.75,1.6,length(w))); h=mix(h,lv+.004*vn(w*60.),k); wet*=1.-k; glow*=1.-k; c=mix(c,uBare*g,k); c=mix(c,a.rgb*g,a.a*max(k,.0));
 if(m.b>.002){ h-=m.b*.7; c*=.80+.35*vn(vec2(w.x*9.,m.b*60.)); }
 if(m.g>.5){ h=min(h,uLev-.07); c=uK==1?vec3(.133,.212,.184):vec3(.15,.26,.29); wet=1.; } o0=vec4(c,h); o1=vec4(wet,glow,0.,1.); }`;
const viewFs = FP + `in vec2 uv; out vec4 o; ${LIT}${CAM}
void main(){ vec2 n=(uv*2.-1.)*vec2(uAsp,1.); vec3 rd=normalize(V*F+R*n.x+U*n.y),ro=uRo; float t0=max(.1,(2.-ro.y)/rd.y),t1=(-.8-ro.y)/rd.y,dt=(t1-t0)/420.,t=t0,tp=t0;
 for(int i=0;i<420;i++){ vec3 q=ro+rd*t; if(q.y<G(q.xz)) break; tp=t; t+=dt; } for(int i=0;i<7;i++){ float m=.5*(tp+t); vec3 q=ro+rd*m; if(q.y<G(q.xz)) t=m; else tp=m; }
 vec3 q=ro+rd*t; vec2 p=q.xz; float E=.0035; vec4 a=textureLod(A,T(p),0.),b=textureLod(B,T(p),0.); vec3 N=normalize(vec3(G(p-vec2(E,0))-G(p+vec2(E,0)),2.*E,G(p-vec2(0,E))-G(p+vec2(0,E))));
 vec3 c=pow(a.rgb,vec3(2.2)); float s=gs(q+N*.004)*ms(q+N*.004),nl=max(dot(N,L),0.); vec3 l=c*(vec3(1.75,1.60,1.32)*nl*s+sky(N.y)*occ(q)*1.15);
 if(b.r>0.){ float fr=.04+.96*pow(1.-max(-rd.y,0.),5.); vec3 w=c*(1.1*s+.55)+vec3(.42,.50,.56)*(fr*2.2+.03); l=mix(l,w,b.r); } l+=vec3(2.6,.62,.10)*b.g;
 o=vec4(tone(l),1.); gl_FragDepth=clamp(dot(q-ro,V)/20.,0.,1.); }`;
const IN = `#version 300 es
layout(location=0) in vec3 p; layout(location=1) in vec3 n; layout(location=2) in vec3 c; layout(location=3) in vec3 w;
`;
const meshVs = IN + CAM + `out vec3 q,N,K,W; void main(){ vec3 v=p-uRo; float z=dot(v,V); q=p; N=n; K=c; W=w; gl_Position=vec4(dot(v,R)*F/uAsp,dot(v,U)*F,0.,z); }`;
const meshFs = FP + `in vec3 q,N,K,W; out vec4 o; ${LIT}${CAM}
float h1(vec2 p){ vec3 q=fract(vec3(p.xyx)*.1031); q+=dot(q,q.yzx+33.33); return fract((q.x+q.y)*q.z); }
void main(){ vec3 n=normalize(N); if(dot(n,uRo-q)<0.) n=-n; vec3 c=K*(.93+.14*h1(floor(q.xz*160.)+floor(q.y*160.)));
 if(W.z>0.&&W.y>0.){ vec2 f=vec2(W.x/(W.z*.75),W.y/W.z),g=fract(f); if(g.x>.28&&g.x<.72&&g.y>.30&&g.y<.74) c=mix(c,vec3(.16,.19,.22)+.10*h1(floor(f)),.82); } else if(n.y>.3&&n.y<.97) c*=.93+.09*step(.5,fract(q.y*70.));
 c=pow(c,vec3(2.2)); float s=ms(q+n*.006)*gs(q+n*.01),nl=max(dot(n,L),0.); vec3 l=c*(vec3(1.75,1.60,1.32)*nl*s+sky(n.y)*occ(q+n*.004)*1.15); o=vec4(tone(l),1.); gl_FragDepth=clamp(dot(q-uRo,V)/20.,0.,1.); }`;
const topVs = IN + `out float y; void main(){ y=p.y; gl_Position=vec4((p.xz-${ORG})/${EXT}*2.-1.,-p.y*.3,1.); }`;
const topFs = FP + `in float y; out vec4 o; void main(){ o=vec4(y,0.,0.,1.); }`;
const shVs = IN + `uniform mat4 uS; void main(){ gl_Position=uS*vec4(p,1.); }`, shFs = FP + `void main(){}`;

try {
  const { jobs, common, base, grounds, W, H, exp } = await (await fetch('/jobs')).json(), SS = 2, MW = PX / 2, MH = PY / 2;
  const cv = document.createElement('canvas'); cv.width = W * SS; cv.height = H * SS; const gl = cv.getContext('webgl2', { preserveDrawingBuffer: true, antialias: true });
  await log('gpu ready ' + ['EXT_color_buffer_float', 'OES_texture_float_linear'].map(e => !!gl.getExtension(e)));
  const prog = (v, f) => { const p = gl.createProgram(); for (const [t, s] of [[gl.VERTEX_SHADER, v], [gl.FRAGMENT_SHADER, f]]) { const h = gl.createShader(t); gl.shaderSource(h, s); gl.compileShader(h); if (!gl.getShaderParameter(h, gl.COMPILE_STATUS)) throw gl.getShaderInfoLog(h); gl.attachShader(p, h); } gl.linkProgram(p); if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw gl.getProgramInfoLog(p); return p; };
  const tex = (i, f, w, h, flt = gl.LINEAR) => { const t = gl.createTexture(); gl.activeTexture(gl.TEXTURE0 + i); gl.bindTexture(gl.TEXTURE_2D, t); gl.texStorage2D(gl.TEXTURE_2D, 1, f, w, h); for (const [a, b] of [[gl.TEXTURE_MIN_FILTER, flt], [gl.TEXTURE_MAG_FILTER, flt], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE]]) gl.texParameteri(gl.TEXTURE_2D, a, b); return t; };
  const A = tex(0, gl.RGBA32F, PX, PY), B = tex(1, gl.RGBA8, PX, PY), M = tex(2, gl.R32F, MW, MH), S = tex(3, gl.DEPTH_COMPONENT32F, 4096, 4096, gl.NEAREST), P = tex(4, gl.RGBA8, MW, MH), C = tex(5, gl.RGBA8, MW, MH), NX = 288, NY = 224, LV = tex(6, gl.R32F, NX, NY);
  const fbo = (cs, depth) => { const f = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, f); cs.forEach((c, i) => gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0 + i, gl.TEXTURE_2D, c, 0)); gl.drawBuffers(cs.length ? cs.map((c, i) => gl.COLOR_ATTACHMENT0 + i) : [gl.NONE]); depth?.(); return f; };
  const fA = fbo([A, B]), fM = fbo([M], () => { const r = gl.createRenderbuffer(); gl.bindRenderbuffer(gl.RENDERBUFFER, r); gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, MW, MH); gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, r); }), fS = fbo([], () => gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, S, 0));
  const pv = prog(VQ, viewFs), pm = prog(meshVs, meshFs), pt = prog(topVs, topFs), ps = prog(shVs, shFs);
  // The light's own view, for the buildings' shadows.
  const unit = v => { const n = Math.hypot(...v); return v.map(x => x / n); }, l = unit([-.62, .66, -.42]), sx = unit([l[2], 0, -l[0]]), sy = [l[1] * sx[2] - l[2] * sx[1], l[2] * sx[0] - l[0] * sx[2], l[0] * sx[1] - l[1] * sx[0]], k = .2, uS = new Float32Array([0, 1, 2].flatMap(i => [sx[i] * k, sy[i] * k, -l[i] * .12, 0]).concat([0, 0, 0, 1]));
  const U = (p, n) => gl.getUniformLocation(p, n), vb = gl.createBuffer(), q0 = gl.createVertexArray(), vm = gl.createVertexArray(); gl.bindVertexArray(vm); gl.bindBuffer(gl.ARRAY_BUFFER, vb); for (let i = 0; i < 4; i++) { gl.enableVertexAttribArray(i); gl.vertexAttribPointer(i, 3, gl.FLOAT, false, 48, i * 12); }
  const sm = document.createElement('canvas'); sm.width = W; sm.height = H; const c2 = sm.getContext('2d'); c2.imageSmoothingQuality = 'high'; const hb = new Float32Array(PX * PY * 4);
  const full = (w, h, step) => { gl.enable(gl.SCISSOR_TEST); for (let y = 0; y < h; y += step) { gl.scissor(0, y, w, step); gl.drawArrays(gl.TRIANGLES, 0, 3); gl.flush(); } gl.disable(gl.SCISSOR_TEST); };
  // Contact sheets for checking, nine to a sheet.
  const sh = document.createElement('canvas'), cs = sh.getContext('2d'), CW = 640, CH = 400; sh.width = CW * 3; sh.height = CH * 3; let nth = 0; const sheet = async last => { if (nth && (last || nth % 9 === 0)) { const b = await new Promise(r => sh.toBlob(r, 'image/jpeg', .9)); await fetch('/img/_sheet' + Math.ceil(nth / 9), { method: 'POST', body: b }); cs.clearRect(0, 0, sh.width, sh.height); } };
  const ex = {};
  for (const key of jobs) { try {
    const t = towns[key], g = grounds[t.ground], K = makeKit(t.seed ?? 7); t.build(K);
    for (const [i, c] of [[4, K.canvases[0]], [5, K.canvases[1]]]) { gl.activeTexture(gl.TEXTURE0 + i); gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, c); }
    const pg = prog(VQ, groundFs(common, base, g.code)); gl.bindVertexArray(q0); gl.disable(gl.DEPTH_TEST); gl.bindFramebuffer(gl.FRAMEBUFFER, fA); gl.viewport(0, 0, PX, PY); gl.useProgram(pg); gl.uniform1i(U(pg, 'P'), 4); gl.uniform1i(U(pg, 'C'), 5); gl.uniform1f(U(pg, 'uSeed'), t.gseed ?? 1); gl.uniform1i(U(pg, 'uBase'), g.base); gl.uniform1f(U(pg, 'uExport'), exp ? 1 : 0); gl.uniform1i(U(pg, 'uK'), t.k ?? 0); gl.uniform1f(U(pg, 'uLev'), t.lev ?? .2); gl.uniform1f(U(pg, 'uD'), t.rise ?? .8); gl.uniform1f(U(pg, 'uFlat'), t.flat ? 1 : 0); gl.uniform2f(U(pg, 'uOff'), ...(t.off ?? [0, 0])); gl.uniform3f(U(pg, 'uBare'), ...hex(t.bare ?? 0x6f6a48));
    // The land's broad level: the ground at a coarse step, tall things cut off, then smoothed.
    const lev = t.lev ?? .2, lb = new Float32Array(NX * NY * 4); gl.uniform1i(U(pg, 'LV'), 6); gl.uniform1f(U(pg, 'uCalm'), t.calm ?? .45); gl.uniform1i(U(pg, 'uPre'), 1); gl.viewport(0, 0, NX, NY); gl.drawArrays(gl.TRIANGLES, 0, 3); gl.readPixels(0, 0, NX, NY, gl.RGBA, gl.FLOAT, lb);
    let lo = Float32Array.from({ length: NX * NY }, (_, i) => Math.max(lev - .14, Math.min(lev + .05, lb[i * 4 + 3])));
    for (let n = 0; n < 3; n++) for (const st of [1, NX]) { const o = new Float32Array(NX * NY); for (let i = 0; i < o.length; i++) { let a = 0, c = 0; for (let k = -5; k <= 5; k++) { const j = i + k * st; if (j < 0 || j >= o.length || (st === 1 && (j / NX | 0) !== (i / NX | 0))) continue; a += lo[j]; c++; } o[i] = a / c; } lo = o; }
    gl.activeTexture(gl.TEXTURE6); gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, NX, NY, gl.RED, gl.FLOAT, lo); gl.uniform1i(U(pg, 'uPre'), 0); gl.viewport(0, 0, PX, PY);
    full(PX, PY, 400); gl.readPixels(0, 0, PX, PY, gl.RGBA, gl.FLOAT, hb); const at = (v, n) => Math.max(0, Math.min(n - 1, Math.round(v * n))), gh = (x, y) => hb[(at((y - Y0) / HH, PY) * PX + at((x - X0) / WW, PX)) * 4 + 3];
    // The ground-drawing export (BL-1957; Ben, 2026-12-22): top-down, 256 px over the hex's square
    // (x, y in [-1, 1], y south, so the image's top is the hex's north). <key>.jpg the ground's colour,
    // <key>_top.png the
    // solids from straight above (lit, no cast shadow, transparent elsewhere), <key>.json the solids as parts.
    // What the ground's own plants are, and where (a mock's gPlant): the preset stands them as solids.
    if (exp && t.plants) { const pb = new Float32Array(PX * PY * 4); gl.uniform1i(U(pg, 'uProbe'), 1); full(PX, PY, 400); gl.readPixels(0, 0, PX, PY, gl.RGBA, gl.FLOAT, pb); gl.uniform1i(U(pg, 'uProbe'), 0);
      const best = new Map(); for (let i = 0; i < pb.length; i += 4) if (pb[i + 3] > .5 && pb[i] > .9) { const o = best.get(pb[i + 2]); if (!o || pb[i] > o[0]) best.set(pb[i + 2], [pb[i], pb[i + 1], i / 4]); }
      const L = [...best].map(([v, [, r, i]]) => ({ x: X0 + (i % PX + .5) / PX * WW, y: Y0 + ((i / PX | 0) + .5) / PY * HH, r, v })).sort((a, b) => a.v - b.v);
      t.plants(K, L.filter(q => Math.max(Math.abs(q.x), Math.abs(q.x) / 2 + Math.abs(q.y) * .8660254) < .8660254 && K.free(q.x, q.y, q.r))); }
    if (exp) { const N = 256, E = 1, SU = 4, cn = document.createElement('canvas'); cn.width = cn.height = N; const cg = cn.getContext('2d'), id = cg.createImageData(N, N), hs = new Float32Array(N * N); let h0 = 1e9, h1 = -1e9;
      for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) { let r = 0, g = 0, b = 0, h = 0; for (let v = 0; v < SU; v++) for (let u = 0; u < SU; u++) { const x = -E + (i + (u + .5) / SU) / N * 2 * E, y = -E + (j + (v + .5) / SU) / N * 2 * E, k = (at((y - Y0) / HH, PY) * PX + at((x - X0) / WW, PX)) * 4; r += hb[k]; g += hb[k + 1]; b += hb[k + 2]; h += hb[k + 3]; }
        const q = SU * SU, o = (j * N + i) * 4; id.data[o] = Math.round(Math.min(1, Math.max(0, r / q)) * 255); id.data[o + 1] = Math.round(Math.min(1, Math.max(0, g / q)) * 255); id.data[o + 2] = Math.round(Math.min(1, Math.max(0, b / q)) * 255); id.data[o + 3] = 255; hs[j * N + i] = h / q; h0 = Math.min(h0, h / q); h1 = Math.max(h1, h / q); }
      const post = async (name, type, q) => { const bl = await new Promise(r => cn.toBlob(r, type, q)); await fetch('/file/' + name, { method: 'POST', body: bl }); };
      await fetch('/raw/' + key + '.png', { method: 'POST', body: id.data }); // a palette PNG, written by the server (road_mocks/png8.mjs)
      // The height file is not written (Ben, 2026-12-22: the relief stays the game's, so the bake reads no height).
      const mesh = toMesh(K.parts, gh), n = mesh.length / 12; if (!ex.pg) { const sh = (t, s) => { const h = gl.createShader(t); gl.shaderSource(h, s); gl.compileShader(h); if (!gl.getShaderParameter(h, gl.COMPILE_STATUS)) throw gl.getShaderInfoLog(h); return h; }; ex.pg = gl.createProgram();
        gl.attachShader(ex.pg, sh(gl.VERTEX_SHADER, IN + 'out vec3 N,K; void main(){ N=n; K=c; gl_Position=vec4(p.x,-p.z,-p.y*.4,1.); }')); gl.attachShader(ex.pg, sh(gl.FRAGMENT_SHADER, FP + 'in vec3 N,K; out vec4 o; const vec3 L=normalize(vec3(-.62,.66,-.42)); void main(){ vec3 n=normalize(N); if(n.y<0.) n=-n; vec3 c=pow(K,vec3(2.2)); vec3 l=c*(vec3(1.75,1.60,1.32)*max(dot(n,L),0.)+mix(vec3(.17,.15,.12),vec3(.34,.40,.48),n.y*.5+.5)*1.15); l=mix(vec3(dot(l,vec3(.2126,.7152,.0722))),l,.80)*.88; l=l/(1.+.22*l); o=vec4(pow(clamp(l,0.,1.),vec3(1./2.2)),1.); }')); gl.linkProgram(ex.pg);
        ex.cv = document.createElement('canvas'); ex.cv.width = ex.cv.height = N * 4; ex.gl = null; }
      gl.bindFramebuffer(gl.FRAMEBUFFER, null); gl.viewport(0, 0, Math.min(cv.width, N * 4), Math.min(cv.height, N * 4)); gl.clearColor(0, 0, 0, 0); gl.enable(gl.DEPTH_TEST); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); gl.useProgram(ex.pg); gl.bindVertexArray(vm); gl.bindBuffer(gl.ARRAY_BUFFER, vb); gl.bufferData(gl.ARRAY_BUFFER, mesh, gl.STATIC_DRAW); if (n) gl.drawArrays(gl.TRIANGLES, 0, n);
      const vw = Math.min(cv.width, N * 4), vh = Math.min(cv.height, N * 4); cg.clearRect(0, 0, N, N); cg.imageSmoothingQuality = 'high'; cg.drawImage(cv, 0, cv.height - vh, vw, vh, 0, 0, N, N); await post(key + '_top.png', 'image/png'); gl.clearColor(0, 0, 0, 1);
      const rd = v => typeof v === 'number' ? Math.round(v * 1e4) / 1e4 : Array.isArray(v) ? v.map(rd) : v; const parts = K.parts.map(p => Object.fromEntries(Object.entries(p).filter(([k]) => k !== 'seed').map(([k, v]) => [k, rd(v)])));
      await fetch('/file/' + key + '.json', { method: 'POST', body: JSON.stringify({ key, units: 'hex', extent: E, height: [rd(h0), rd(h1)], parts }) });
      gl.deleteProgram(pg); await log(`${key} exported ${parts.length} parts`); continue; }
    const mesh = toMesh(K.parts, gh), n = mesh.length / 12; gl.bindVertexArray(vm); gl.bindBuffer(gl.ARRAY_BUFFER, vb); gl.bufferData(gl.ARRAY_BUFFER, mesh, gl.STATIC_DRAW);
    gl.enable(gl.DEPTH_TEST); gl.bindFramebuffer(gl.FRAMEBUFFER, fM); gl.viewport(0, 0, MW, MH); gl.clearBufferfv(gl.COLOR, 0, [0, 0, 0, 1]); gl.clear(gl.DEPTH_BUFFER_BIT); gl.useProgram(pt); gl.drawArrays(gl.TRIANGLES, 0, n);
    gl.bindFramebuffer(gl.FRAMEBUFFER, fS); gl.viewport(0, 0, 4096, 4096); gl.clear(gl.DEPTH_BUFFER_BIT); gl.useProgram(ps); gl.uniformMatrix4fv(U(ps, 'uS'), false, uS); gl.drawArrays(gl.TRIANGLES, 0, n);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null); gl.viewport(0, 0, cv.width, cv.height); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); const dist = t.dist ?? 4.4, lk = t.look ?? [0, .2, .04], ro = [lk[0], lk[1] + Math.sin(.8901179) * dist, lk[2] + Math.cos(.8901179) * dist];
    for (const p of [pv, pm]) { gl.useProgram(p);['A', 'B', 'M', 'S'].forEach((s, i) => gl.uniform1i(U(p, s), i)); gl.uniformMatrix4fv(U(p, 'uS'), false, uS); gl.uniform3f(U(p, 'uRo'), ...ro); gl.uniform1f(U(p, 'uAsp'), W / H); }
    gl.bindVertexArray(q0); gl.useProgram(pv); full(cv.width, cv.height, 200); gl.bindVertexArray(vm); gl.useProgram(pm); gl.drawArrays(gl.TRIANGLES, 0, n);
    const er = gl.getError(); c2.drawImage(cv, 0, 0, W, H); const sx0 = nth % 3 * CW, sy0 = (nth / 3 | 0) % 3 * CH; cs.drawImage(sm, sx0, sy0, CW - 3, CH - 3); cs.fillStyle = '#fff'; cs.font = '18px sans-serif'; cs.fillText(key, sx0 + 8, sy0 + 22); nth++; await sheet(); const bl = await new Promise(r => sm.toBlob(r, 'image/jpeg', .9)); await fetch('/img/' + key, { method: 'POST', body: bl }); gl.deleteProgram(pg); await log(`${key} ${n / 3 | 0} tris${er ? ' GLERR ' + er : ''}`);
  } catch (e) { await log('FAIL ' + key + ' ' + (e.stack ?? e)); } }
  await sheet(true);
} catch (e) { await log('FAIL ' + (e.stack ?? e)); }
await fetch('/done', { method: 'POST' });
