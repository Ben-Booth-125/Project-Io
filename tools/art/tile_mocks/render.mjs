// Renders the tile-set mocks with headless Edge: node render.mjs <outdir> [key ...]
import http from 'http';import fs from 'fs';import path from 'path';import os from 'os';import {spawn,spawnSync} from 'child_process';import {fileURLToPath} from 'url';
import {mocks} from './mocks.mjs';import {groundFs,viewFs} from './pass.mjs';
const here=path.dirname(fileURLToPath(import.meta.url)),out=process.argv[2],only=process.argv.slice(3);fs.mkdirSync(out,{recursive:true});
const rd=f=>fs.readFileSync(path.join(here,f),'utf8');const W=960,H=600;
const jobs=mocks.filter(m=>!only.length||only.some(o=>m.key.startsWith(o))).map(m=>({key:m.key,base:m.base??0,seed:m.seed??1,fs:groundFs(rd('common.glsl'),rd('base.glsl'),m.code)}));
const page=`<!doctype html><canvas id=g></canvas><script type=module>
const jobs=await(await fetch('/jobs')).json();const log=m=>fetch('/log',{method:'POST',body:m});
try{const cv=document.getElementById('g');cv.width=${W*2};cv.height=${H*2};const gl=cv.getContext('webgl2',{preserveDrawingBuffer:true});
const e1=gl.getExtension('EXT_color_buffer_float'),e2=gl.getExtension('OES_texture_float_linear');const di=gl.getExtension('WEBGL_debug_renderer_info');await log('gpu '+gl.getParameter(di?di.UNMASKED_RENDERER_WEBGL:gl.RENDERER)+' '+!!e1+!!e2);
const vs='#version 300 es\\nout vec2 uv;void main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);uv=p;gl_Position=vec4(p*2.-1.,0,1);}';
const prog=(fs)=>{const p=gl.createProgram();for(const[t,s]of[[gl.VERTEX_SHADER,vs],[gl.FRAGMENT_SHADER,fs]]){const h=gl.createShader(t);gl.shaderSource(h,s);gl.compileShader(h);if(!gl.getShaderParameter(h,gl.COMPILE_STATUS))throw gl.getShaderInfoLog(h);gl.attachShader(p,h);}gl.linkProgram(p);if(!gl.getProgramParameter(p,gl.LINK_STATUS))throw gl.getProgramInfoLog(p);return p;};
const TW=4096,TH=3186,tex=(f,i)=>{const t=gl.createTexture();gl.activeTexture(gl.TEXTURE0+i);gl.bindTexture(gl.TEXTURE_2D,t);gl.texStorage2D(gl.TEXTURE_2D,1,f,TW,TH);for(const[a,b]of[[gl.TEXTURE_MIN_FILTER,gl.LINEAR],[gl.TEXTURE_MAG_FILTER,gl.LINEAR],[gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE],[gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE]])gl.texParameteri(gl.TEXTURE_2D,a,b);return t;};
const a=tex(gl.RGBA32F,0),b=tex(gl.RGBA8,1),fb=gl.createFramebuffer();gl.bindFramebuffer(gl.FRAMEBUFFER,fb);gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,a,0);gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT1,gl.TEXTURE_2D,b,0);
const vp=prog(await(await fetch('/view')).text());const sm=document.createElement('canvas');sm.width=${W};sm.height=${H};const c2=sm.getContext('2d');c2.imageSmoothingQuality='high';
gl.enable(gl.SCISSOR_TEST);
for(const j of jobs){try{const p=prog(j.fs);gl.bindFramebuffer(gl.FRAMEBUFFER,fb);gl.drawBuffers([gl.COLOR_ATTACHMENT0,gl.COLOR_ATTACHMENT1]);gl.viewport(0,0,TW,TH);gl.useProgram(p);gl.uniform1f(gl.getUniformLocation(p,'uSeed'),j.seed);gl.uniform1i(gl.getUniformLocation(p,'uBase'),j.base);
for(let y=0;y<TH;y+=400){gl.scissor(0,y,TW,400);gl.drawArrays(gl.TRIANGLES,0,3);gl.flush();}
gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.viewport(0,0,cv.width,cv.height);gl.useProgram(vp);gl.uniform1i(gl.getUniformLocation(vp,'A'),0);gl.uniform1i(gl.getUniformLocation(vp,'B'),1);gl.uniform2f(gl.getUniformLocation(vp,'uRes'),cv.width,cv.height);gl.uniform1f(gl.getUniformLocation(vp,'uHex'),.10);
for(let y=0;y<cv.height;y+=200){gl.scissor(0,y,cv.width,200);gl.drawArrays(gl.TRIANGLES,0,3);gl.flush();}
c2.drawImage(cv,0,0,${W},${H});const bl=await new Promise(r=>sm.toBlob(r,'image/jpeg',.88));await fetch('/img/'+j.key,{method:'POST',body:bl});gl.deleteProgram(p);}catch(e){await log('FAIL '+j.key+' '+String(e).slice(0,900));}}
}catch(e){await log('FAIL '+e);}await fetch('/done',{method:'POST'});</script>`;
// Each run has a browser profile of its own, and ends by closing only the processes using it.
const prof=fs.mkdtempSync(path.join(os.tmpdir(),'io_tile_mocks_'));
const stop=code=>{spawnSync('powershell',['-NoProfile','-c',`Get-CimInstance Win32_Process -Filter "Name='msedge.exe'" | Where-Object { $_.CommandLine -like '*${path.basename(prof)}*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }`]);process.exit(code);};
let n=0,child;const srv=http.createServer((q,r)=>{const b=[];q.on('data',d=>b.push(d)).on('end',()=>{const d=Buffer.concat(b);
 if(q.url==='/')r.setHeader('content-type','text/html'),r.end(page);else if(q.url==='/jobs')r.end(JSON.stringify(jobs));else if(q.url==='/view')r.end(viewFs);
 else if(q.url==='/log'){console.log(d.toString());r.end();}else if(q.url.startsWith('/img/')){fs.writeFileSync(path.join(out,path.basename(q.url)+'.jpg'),d);n++;r.end();}
 else if(q.url==='/done'){r.end();console.log('rendered',n,'of',jobs.length);stop(0);}else{r.statusCode=404;r.end();}});}).listen(0,'127.0.0.1',()=>{
 child=spawn('C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',['--headless=new','--no-first-run','--user-data-dir='+prof,'http://127.0.0.1:'+srv.address().port+'/'],{stdio:'ignore'});});
setTimeout(()=>{console.log('TIMEOUT after',n);stop(1)},9*60000);
