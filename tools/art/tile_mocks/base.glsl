// The neighbouring ground every mock sits in, its two groups' shape, and a hamlet for scale.
vec2 hcen(vec2 a){ return vec2(S3*(a.x+.5*mod(a.y,2.)),1.5*a.y); }
int member(vec2 a){ vec2 c=hcen(a); for(int k=0;k<2;k++){ vec2 d=(c-cen(k))*vec2(.80,1.02); if(length(d)+(h1(a+uSeed+float(k)*9.)-.5)*1.5<2.30) return k; } return -1; }
vec4 group(vec2 p0){ vec2 p=p0+.55*(vec2(fb3(p0*1.1),fb3(p0*1.1+20.))-.5)+.12*(vec2(vn(p0*5.),vn(p0*5.+9.))-.5);
  float r0=floor(p.y/1.5+.5); vec2 n=vec2(0),w=vec2(0); float nt=0.,wt=0.;
  for(int j=-2;j<=2;j++)for(int i=-3;i<=3;i++){ vec2 a=vec2(floor(p.x/S3)+float(i),r0+float(j)); vec2 d=hcen(a)-p; float q=dot(d,d); int m=member(a);
    float f=max(0.,1.-q/2.6); f*=f*f; float g=max(0.,1.-q/8.); g*=g; nt+=f; wt+=g; if(m==0){n.x+=f;w.x+=g;} if(m==1){n.y+=f;w.y+=g;} }
  n/=nt; w/=wt; float m=max(n.x,n.y); return vec4(ss(.40,.60,m), ss(.45,1.,max(w.x,w.y)), w.y>w.x?1.:0., ss(.42,.80,m)); }
void neighbour(vec2 p, out float h, out vec3 c){ float n=fbm(p*.5+3.), g=fbm(p*6.), d=vn(p*38.); h=.22*n+.02*g;
  vec3 a=hex(0x6a6440), b=hex(0x7a6a44), s=hex(0x545436);
  if(uBase==1){ a=hex(0x8b7350); b=hex(0x9a8059); s=hex(0x776044); }
  if(uBase==2){ a=hex(0x777568); b=hex(0x8a887e); s=hex(0x5d5d54); }
  if(uBase==3){ a=hex(0x55545a); b=hex(0x65646a); s=hex(0x46464c); }
  if(uBase==4){ a=hex(0x4c4640); b=hex(0x5a5249); s=hex(0x3c3834); }
  c=mix(a,b,ss(.35,.65,n)); c=mix(c,s,.5*ss(.5,.75,g)); c*=.92+.16*d; h+=.006*d;
  if(uBase<3){ vec2 id; float r; float t=scat(p,.42,.16*ss(.4,.7,fb3(p*.8+5.))+.03,.035,.065,2.,id,r); if(t>0.){ h+=t*r*1.5; c=mix(hex(0x2c3520),hex(0x56602f),t*h1(id)); } } }
void hamlet(vec2 p, inout float h, inout vec3 c){ if(uBase>=3) return;
  float road=abs(p.x-.05-.35*sin(p.y*.55+.6)-.12*sin(p.y*1.7)); float rw=ss(.075,.045,road); c=mix(c,hex(0x9a8d74),rw*.85); h-=.012*rw;
  vec2 o=p-vec2(.30,2.25); if(length(o*vec2(1.,1.25))<.62){ vec2 q=rot(.25)*o/.17; vec2 i=floor(q), f=abs(fract(q)-.5); float v=h1(i+4.);
    if(v>.42&&length(i*vec2(1.,1.25))<3.6){ vec2 b=vec2(.36,.24+.1*h1(i)); if(v>.7) b=b.yx; if(f.x<b.x&&f.y<b.y){ float roof=1.-f.y/b.y; h+=.075+.045*v+.035*roof; c=mix(hex(0x6b4a3a),hex(0x77706a),step(.62,h1(i+9.)))*(.85+.3*v); } } } }
