// The two passes: the mock's ground painted top-down into a texture, then drawn at the game's tilt.
export const groundFs=(common,base,code)=>`#version 300 es
precision highp float; precision highp int;
layout(location=0) out vec4 o0; layout(location=1) out vec4 o1; in vec2 uv;
${common}${base}
void ground(vec2 p, float I, float D, int k, float s, inout float h, inout vec3 c, inout float wet, inout float glow){
${code}
}
void main(){ vec2 p=mix(vec2(-9.,-8.),vec2(9.,6.),uv); vec4 g=group(p); float h,H; vec3 c,C; neighbour(p,h,c);
  hamlet(p,h,c); float wet=0.,glow=0.; H=.22*fbm(p*.5+3.); C=c; float base=H;
  if(g.x>0.){ float W=0.,G=0.; ground(p,g.x,g.y,int(g.z),uSeed+g.z*37.,H,C,W,G); float m=g.x; h=mix(h,H,g.w); c=mix(c,C,ss(.25,.75,m+.5*(vn(p*9.)-.5)*(1.-abs(2.*m-1.)))); wet=W*step(.5,m); glow=G*m; }
  o0=vec4(c,h); o1=vec4(wet,glow,0.,1.); }`;
export const viewFs=`#version 300 es
precision highp float; in vec2 uv; out vec4 o; uniform sampler2D A,B; uniform vec2 uRes; uniform float uHex;
const float S3=1.7320508; const vec3 L=normalize(vec3(-.62,.66,-.42));
vec2 T(vec2 p){ return (p-vec2(-9.,-8.))/vec2(18.,14.); }
float H(vec2 p){ return textureLod(A,T(p),0.).a; }
float sh(vec3 q){ float s=1.; for(int i=1;i<70;i++){ float t=.012+float(i)*float(i)*.00075; vec3 r=q+L*t; float d=r.y-H(r.xz); if(d<0.) s=min(s,1.-clamp(-d/(t*.10+.01),0.,1.)); if(s<.01) break; } return s; }
void main(){ vec2 n=(uv*2.-1.)*vec2(uRes.x/uRes.y,1.); float e=radians(51.), f=1./tan(radians(17.5));
  vec3 look=vec3(0.,.1,.05), V=vec3(0.,-sin(e),-cos(e)), U=vec3(0.,cos(e),-sin(e)), R=vec3(1,0,0); vec3 ro=look-V*10.2, rd=normalize(V*f+R*n.x+U*n.y);
  float t0=(2.6-ro.y)/rd.y, t1=(-.8-ro.y)/rd.y, dt=(t1-t0)/420., t=t0, tp=t0; bool hit=false;
  for(int i=0;i<420;i++){ vec3 q=ro+rd*t; if(q.y<H(q.xz)){ hit=true; break; } tp=t; t+=dt; }
  for(int i=0;i<7;i++){ float m=.5*(tp+t); vec3 q=ro+rd*m; if(q.y<H(q.xz)) t=m; else tp=m; }
  vec3 q=ro+rd*t; vec2 p=q.xz; float E=.0065; vec4 a=textureLod(A,T(p),0.), b=textureLod(B,T(p),0.);
  vec3 N=normalize(vec3(H(p-vec2(E,0))-H(p+vec2(E,0)),2.*E,H(p-vec2(0,E))-H(p+vec2(0,E))));
  float ao=0.; for(int i=0;i<14;i++){ float w=float(i)*2.39996; float r=.03+.42*float(i*i)/169.; vec2 d=vec2(cos(w),sin(w))*r; ao+=clamp((H(p+d)-q.y)/r,0.,1.3); } ao=1.-ao/14.*.95;
  vec3 c=pow(a.rgb,vec3(2.2)); float s=sh(q+N*.006), nl=max(dot(N,L),0.);
  vec3 sky=mix(vec3(.17,.15,.12),vec3(.34,.40,.48),N.y*.5+.5);
  vec3 lit=c*(vec3(1.75,1.60,1.32)*nl*s+sky*ao*1.15);
  if(b.r>.0){ vec3 r=reflect(rd,normalize(N+vec3(0,.6,0))); float fr=.04+.96*pow(1.-max(dot(-rd,vec3(0,1,0)),0.),5.); vec3 w=c*(1.1*s+.55)+vec3(.42,.50,.56)*(fr*2.2+.03); w+=vec3(1.,.9,.7)*.5*pow(max(dot(r,L),0.),60.)*s; lit=mix(lit,w,b.r); }
  lit+=vec3(2.6,.62,.10)*b.g;
  lit=mix(vec3(dot(lit,vec3(.2126,.7152,.0722))),lit,.78)*.86; lit=lit/(1.+.22*lit); c=pow(clamp(lit,0.,1.),vec3(1./2.2));
  // the faint hex sides the map carries
  vec2 hp=p; float r0=floor(hp.y/1.5+.5); float d1=9.,d2=9.; for(int j=-1;j<=1;j++)for(int i=-1;i<=2;i++){ float r=r0+float(j); vec2 w=vec2(S3*(floor(hp.x/S3)+float(i)+.5*mod(r,2.)),1.5*r)-hp; float d=length(w); if(d<d1){d2=d1;d1=d;} else if(d<d2) d2=d; }
  c*=1.-uHex*smoothstep(.035,.0,d2-d1); o=vec4(c,1.); }`;
