// Tile-set mocks: helpers shared by every mock's ground() (see render.mjs).
// World: 1 unit = a hex's radius, x east, y south. Two groups of the mocked type (k = 0, 1).
uniform float uSeed; uniform int uBase;
uniform float uExport; // 1 in the shipped export, whose plants stand and are never paint (0 in the mocks)
vec4 gPlant = vec4(0.); // a plant the export stands as a solid: its dome at p, its radius, its cell's hash, 1
const float PI = 3.14159265, S3 = 1.7320508;
float h1(vec2 p){ vec3 q = fract(vec3(p.xyx) * .1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec2 h2(vec2 p){ vec3 q = fract(vec3(p.xyx) * vec3(.1031,.1030,.0973)); q += dot(q, q.yzx + 33.33); return fract((q.xx + q.yz) * q.zy); }
float vn(vec2 p){ vec2 i = floor(p), f = fract(p); f = f*f*f*(f*(f*6.-15.)+10.);
  return mix(mix(h1(i), h1(i+vec2(1,0)), f.x), mix(h1(i+vec2(0,1)), h1(i+vec2(1,1)), f.x), f.y); }
mat2 rot(float a){ float s = sin(a), c = cos(a); return mat2(c,-s,s,c); }
float fbm(vec2 p){ float s=0.,a=.5; for(int i=0;i<5;i++){ s+=a*vn(p); p=rot(.63)*p*2.03+17.1; a*=.5; } return s/.97; }
float fb3(vec2 p){ float s=0.,a=.5; for(int i=0;i<3;i++){ s+=a*vn(p); p=rot(.63)*p*2.03+17.1; a*=.5; } return s/.875; }
float ridge(vec2 p){ float s=0.,a=.5,w=1.; for(int i=0;i<6;i++){ float n=1.-abs(2.*vn(p)-1.); n*=n*w; w=clamp(n*1.8,0.,1.); s+=a*n; p=rot(.7)*p*2.07+9.7; a*=.5; } return s; }
// Voronoi: x = distance to the nearest edge, y = F1; id = the cell.
vec2 voro(vec2 p, float jit, out vec2 id){ vec2 n=floor(p), f=fract(p), mr=vec2(0), mg=vec2(0); float md=9.;
  for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ vec2 g=vec2(i,j), o=.5+(h2(n+g)-.5)*jit, r=g+o-f; float d=dot(r,r); if(d<md){md=d;mr=r;mg=g;} }
  float e=9.; for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){ vec2 g=mg+vec2(i,j), o=.5+(h2(n+g)-.5)*jit, r=g+o-f; if(dot(mr-r,mr-r)>1e-5) e=min(e,dot(.5*(mr+r),normalize(r-mr))); }
  id=n+mg; return vec2(e,sqrt(md)); }
// Scattered round things: the tallest at p. Returns 0..1 dome, id its cell, r its radius.
float scat(vec2 p, float cell, float dens, float r0, float r1, float sd, out vec2 id, out float r){
  vec2 q=p/cell, n=floor(q); float best=0.; id=vec2(0); r=r0;
  for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ vec2 g=n+vec2(i,j); vec2 o=h2(g+sd); if(h1(g+sd*1.7+3.3)>dens) continue;
    float rr=mix(r0,r1,h1(g+sd+7.7)); vec2 d=(g+.15+.7*o)*cell-p; float t=1.-dot(d,d)/(rr*rr); if(t>0.){ t=sqrt(t); if(t*rr>best*r||best==0.){ best=t; id=g; r=rr; } } }
  return best; }
// A wood: round crowns (form 0) to spires (form 1). Adds to h, paints c.
void wood(vec2 p, float dens, float size, float form, vec3 dark, vec3 lite, float sd, inout float h, inout vec3 c){
  vec2 id; float r; float d=scat(p,size*1.55,dens,size*.72,size*1.25,sd,id,r); if(d<=0.) return;
  float v=h1(id+sd), lump=vn(p/size*5.+v*40.)-.5;
  float dome=d*(1.+.35*lump), cone=1.-sqrt(1.-d*d)+.18*lump;
  float t=mix(dome*r*1.15+size*.7, cone*size*3.1+size*.2, form)*(.8+.4*v);
  h+=t; c=mix(dark,lite,clamp(.15+.55*v+.5*(mix(dome,cone,form)-.55)+.5*lump,0.,1.)); }
// A tilled country: a warped patchwork of fields. edge = distance to a field's bound.
float plots(vec2 p, vec2 sz, float warp, float sd, out vec2 id, out vec2 loc){
  p+=warp*(vec2(fb3(p*.55+sd),fb3(p*.55+sd+31.))-.5); vec2 q=p/sz; float r=floor(q.y); q.x+=h1(vec2(r,sd))*3.+.25*sin(q.y);
  id=vec2(floor(q.x),r); vec2 f=fract(q); if(h1(id+sd*3.)>.55){ id.y+=f.y>.5?.37:0.; f.y=fract(f.y*2.); loc=(f-.5)*sz*vec2(1,.5);
  return min(min(f.x,1.-f.x)*sz.x,min(f.y,1.-f.y)*sz.y*.5);} loc=(f-.5)*sz; return min(min(f.x,1.-f.x)*sz.x,min(f.y,1.-f.y)*sz.y); }
vec3 hex(int x){ return vec3((x>>16)&255,(x>>8)&255,x&255)/255.; }
float ss(float a,float b,float x){ return smoothstep(a,b,x); }
float terr(float x,float n,float k){ float f=x*n, i=floor(f), r=fract(f); return (i+ss(1.-k,1.,r))/n; }
vec2 cen(int k){ return k==0?vec2(-2.95,-.2):vec2(3.05,.1); }
