// The tile-set mocks: each a painting of one tile type's ground, in two groups meant to read as
// two places. key = <type>_<letter>; code is the body of ground() in pass.mjs. base: the
// neighbouring ground (0 steppe, 1 dry, 2 cold, 3 airless, 4 dark rock).
const O='vec2 o=p-cen(k); float G=float(k);';
export const mocks=[
// ---- grassland
{key:'grass_a',code:O+`
 float n=fbm(p*.45+s); h+=.18*n; vec2 id,l; float e=plots(rot(k==0?.35:-.5)*o,k==0?vec2(.95,.34):vec2(.62,.55),k==0?.5:1.3,s,id,l); float v=h1(id+1.),v2=h1(id+7.);
 vec3 a=k==0?mix(hex(0xb99a4a),hex(0x8c8a44),v):mix(hex(0x5f7a38),hex(0x84954a),v); if(v2>.78) a=k==0?hex(0x6f5a3c):hex(0x9a9a55); if(v2<.16) a=hex(0x58702f);
 float row=v>.5?l.x:l.y; float fr=.5+.5*sin(row*190.); c=a*(.80+.22*fr)+.03*(vn(p*30.)-.5); h+=.010*fr+.02*v2;
 float hd=ss(.034,.012,e); vec2 q; float r; float t=scat(p,.075,.75,.03,.052,s,q,r); if(hd>0.){ c=mix(c,hex(0x4c5a2c),.7*hd); if(t>0.&&e<.03){ gPlant=vec4(t,r,h1(q+s),1.); if(uExport<.5){ h+=.03+t*r*1.5; c=mix(hex(0x26341a),hex(0x536b30),t*(.5+.5*h1(q))); } } }
 if(k==1&&fb3(p*.9+s)>.62) wood(p,.9,.075,0.,hex(0x1f3018),hex(0x56702e),s,h,c);`},
{key:'grass_b',code:O+`
 float n=fbm(p*.42+s); h+=.34*n; float sw=fbm(rot(.5)*p*vec2(1.2,4.)+s); c=k==0?mix(hex(0x7c8440),hex(0xb0a057),ss(.3,.7,sw)):mix(hex(0x4f6b35),hex(0x7f9448),ss(.3,.7,sw));
 float bl=vn(rot(.4)*p*vec2(60.,16.)); c*=.82+.3*bl; h+=.016*bl+.02*sw;
 float fl=ss(.56,.66,fbm(p*1.3+s+40.))*step(.60,vn(p*46.)); vec3 fc=k==0?mix(hex(0xd9b23a),hex(0xe8d9a0),vn(p*3.)):mix(hex(0x9c6bb0),hex(0xe6dfe8),step(.5,vn(p*4.))); c=mix(c,fc,fl*.85);
 float m=o.y+.45*sin(o.x*1.5+s)+.22*sin(o.x*3.4); if(k==1){ float w=ss(.085,.05,abs(m)); h-=.10*ss(.42,.0,abs(m)); c=mix(c,hex(0x5c7a3a),ss(.3,.1,abs(m))*.6); c=mix(c,hex(0x27495a),w); wet=w; if(w>0.) h-=.02; }
 float dn=k==0?.05:.30*ss(.35,.08,abs(m)); wood(p,dn,.085,0.,hex(0x26341b),hex(0x66793a),s,h,c);`},
{key:'grass_c',code:O+`
 float d=D*(.6+.8*fbm(p*.7+s)); float tr=k==0?terr(d*1.1,7.,.22)/1.1:d; h+=(k==0?.85:.95)*ss(.1,1.1,mix(d,tr,.8)); float f=fbm(rot(.9)*p*vec2(1.,2.6)+s); h+=.16*f;
 c=mix(hex(0x65803c),hex(0x93a055),ss(.3,.7,f)); c*=.90+.16*vn(p*34.);
 if(k==0){ float st=fract(d*7.7); float face=ss(.76,.85,st)*ss(1.,.92,st); c=mix(c,hex(0xc9c2a2),.55*face); c=mix(c,hex(0x6e8a3e),.3*ss(.0,.3,st)); }
 else { float q=abs(fbm(p*1.15+s+9.)-.5); c=mix(c,hex(0xc7bb92),ss(.016,.006,q)*.8); float crop=ss(.60,.64,fb3(p*.8+s)); c=mix(c,hex(0xb59a4c)*(.85+.2*sin(dot(p,vec2(120.,60.)))),crop*.8); }
 wood(p,(k==0?.95:.8)*ss(.62,.72,fb3(p*1.4+s+3.)),.08,0.,hex(0x22311a),hex(0x5a6f32),s,h,c);`},
// ---- scrub
{key:'scrub_a',code:O+`
 float n=fbm(p*.6+s); h+=.35*n; float m=fbm(p*2.1+s+5.), m2=fbm(p*3.4+s+15.); vec3 a=k==0?hex(0x7b5570):hex(0x8a6f3a), b=k==0?hex(0x6b7040):hex(0x9a5f3c), e=k==0?hex(0x8f7d52):hex(0x5f6a3a);
 c=mix(e,b,ss(.44,.5,m)); c=mix(c,a,ss(.52,.57,m2)); float tu=vn(p*26.)*vn(p*13.+4.); h+=.05*tu; c*=.68+.75*tu;
 float pl=ss(.66,.70,m)*ss(.5,.45,m2); c=mix(c,hex(0x9b948a)*(.8+.4*vn(p*20.)),pl); h+=.05*pl*vn(p*12.);
 vec2 id; float r,t=scat(p,.15,.35,.03,.055,s,id,r); if(t>0.&&uExport<.5){ h+=t*r*1.1; c=mix(c*.45,c*1.25,t); }`},
{key:'scrub_b',code:O+`
 float a=k==0?.6:-.8; vec2 q=rot(a)*p; float g=abs(fbm(q*vec2(.55,1.5)+s)-.5)*2.; h+=.38*fbm(p*.6+s)-.30*ss(.26,.0,g);
 c=k==0?mix(hex(0x9a8050),hex(0xb59a64),fbm(p*3.)):mix(hex(0x8a6a4c),hex(0xa67a56),fbm(p*3.)); c*=.88+.2*vn(p*40.); c=mix(c,hex(0xc9b489),ss(.06,.02,g)*.8); c=mix(c,c*.72,ss(.22,.12,g)*ss(.04,.1,g));
 float dn=.12+.85*ss(.34,.10,g)*ss(.03,.07,g); wood(p,dn,.052,0.,k==0?hex(0x3a421f):hex(0x3b3a24),k==0?hex(0x7c8144):hex(0x86804c),s,h,c);`},
{key:'scrub_c',code:O+`
 float n=fbm(p*.7+s); h+=.45*n; c=k==0?mix(hex(0xa89468),hex(0x8c8048),ss(.35,.65,fbm(p*2.+s))):mix(hex(0x8f8a78),hex(0x6f7748),ss(.35,.65,fbm(p*2.+s))); c*=.9+.18*vn(p*42.);
 vec2 id; float e=voro(p*2.6+fb3(p*2.)*.6,1.,id).x; float rk=step(.70,h1(id+s))*ss(.05,.16,e); h+=rk*(.10+.10*h1(id)); c=mix(c,mix(hex(0xb9ae94),hex(0x8b8474),vn(p*18.)),rk*.9);
 vec2 q; float r,t=scat(p,.19,.62*(1.-rk),.045,.085,s,q,r); if(t>0.){ float v=h1(q); h+=t*r*1.15; c=mix(hex(0x2f3a20),v>.6?hex(0x8a9468):hex(0x65743a),t*t)*(.8+.4*vn(p*50.)); }`},
// ---- forest
{key:'forest_a',code:O+`
 float n=fbm(p*.7+s); h+=.45*D*n+.15*n; float gl=ss(.60,.66,fbm(p*1.05+s+3.)); c=mix(hex(0x2a3018),hex(0x6f7d3c),gl); c*=.85+.3*vn(p*30.);
 vec2 tc=k==0?vec2(.45,-.35):vec2(-.7,.5); vec2 tv=(o-tc)*vec2(1.,1.35); float td=length(tv)+.25*(fb3(p*2.5)-.5); float lk=ss(.40,.37,td); if(uExport>.5) lk=0.; else gl=max(gl,ss(.52,.46,td));
 float v=fb3(p*1.6+s); vec3 dk=k==0?hex(0x14240f):hex(0x1d2c12), lt=k==0?mix(hex(0x3f5f27),hex(0x5a742e),v):mix(hex(0x5c7030),hex(0x86843a),v);
 if(uExport<.5){ wood(p,.97*(1.-gl),.105,0.,dk,lt,s,h,c); wood(p+3.1,.16*(1.-gl),.17,0.,dk,lt*1.12,s+5.,h,c); } if(lk>.5){ h=.16; c=hex(0x1f3f46); wet=1.; }`},
{key:'forest_b',code:O+`
 float a=k==0?.5:-.6; float rg=ridge(rot(a)*p*vec2(.42,.95)+s); h+=(.25+1.0*rg)*ss(.0,.5,D)*.8; float sp=ss(.60,.74,rg)*ss(.2,.5,D); c=mix(hex(0x2c3020),hex(0x7e7a70)*(.7+.5*ridge(p*3.)),sp); h+=.10*sp*ridge(p*4.);
 float v=fb3(p*1.3+s); if(uExport<.5) wood(p,.97*(1.-sp),.068,1.,k==0?hex(0x0e1c16):hex(0x13200f),k==0?mix(hex(0x2b4a3a),hex(0x45655a),v):mix(hex(0x33502a),hex(0x53682f),v),s,h,c);
 if(k==0){ float sn=ss(.80,.92,rg)*ss(.4,.6,vn(p*7.)); c=mix(c,hex(0xd4d9dc),sn*.75); }`},
{key:'forest_c',code:O+`
 float n=fbm(p*.6+s); h+=.35*n; c=hex(0x3a3820)*(.8+.4*vn(p*30.)); vec2 id; float e=voro(p*1.15+.5*vec2(fb3(p*1.7),fb3(p*1.7+8.)),1.,id).x; float v=h1(id+s);
 vec3 l; float f=0.; if(k==0){ l=v<.3?hex(0x9a6a26):v<.55?hex(0x8a4322):v<.8?hex(0xa88a35):hex(0x55682c); } else { l=v<.4?hex(0x4a6a2c):v<.65?hex(0x6f8636):v<.85?hex(0x35543a):hex(0x8a8f44); f=v>=.65&&v<.85?1.:0.; }
 float rd=ss(.018,.034,e); float cut=step(.90,v); if(cut>.5){ c=hex(0x7c6a44)*(.8+.4*vn(p*vec2(60.,12.))); } wood(p,.96*rd*(1.-cut),f>.5?.066:.085,f,l*.28,l*1.05,s,h,c);`},
// ---- marsh
{key:'marsh_a',code:O+`
 h=mix(h,.10,.8); float a=k==0?.25:-.45; vec2 q=rot(a)*o; float g=1.; for(int i=0;i<4;i++){ float f=float(i); g=min(g,abs(q.y*.8+.5*sin(q.x*(.7+.2*f)+s+f*2.1)+.3*sin(q.x*1.9+f)-(f-1.5)*.55)); }
 float w=ss(.085,.055,g+.05*(fb3(p*4.)-.5)); float bar=ss(.17,.09,g)*(1.-w); c=k==0?mix(hex(0x5d6a34),hex(0x87873f),fbm(p*2.4+s)):mix(hex(0x47603a),hex(0x6c7d3e),fbm(p*2.4+s));
 float rd=vn(p*vec2(52.,30.)); c*=.68+.55*rd; h+=.06*rd*(1.-bar)*(1.-w); c=mix(c,hex(0x9b8a62),bar*.8); if(w>.5){ h=.06; c=k==0?hex(0x2b4c50):hex(0x2c4038); wet=1.; }
 wood(p,.10*(1.-w)*(1.-bar),.065,0.,hex(0x26331c),hex(0x5d7036),s,h,c);`},
{key:'marsh_b',code:O+`
 h=mix(h,.10,.8); float f=fbm(p*1.5+s), th=k==0?.60:.64; float w=ss(th,th+.012,f); float rim=ss(th-.12,th,f)*(1.-w); float rd=vn(p*vec2(60.,36.))*(.6+.4*vn(p*9.));
 c=k==0?mix(hex(0x9a8a4a),hex(0xb7a25c),vn(p*5.)):mix(hex(0x5a7036),hex(0x7c8a42),vn(p*5.)); c=mix(c,hex(0x47592c),ss(.30,.15,f)); c*=.62+.65*rd; h+=.03+.13*rim*(.5+.5*rd);
 if(w>.5){ h=.07; c=k==0?hex(0x274349):hex(0x22362f); wet=1.; vec2 id; float r,t=scat(p,.075,.65*ss(.0,.05,.09-(f-th)),.02,.04,s,id,r); if(t>0.){ c=h1(id)>.85?hex(0xd6b8c4):hex(0x6b8a42); wet=.15; h+=.008; } }`},
{key:'marsh_c',code:O+`
 h=mix(h,.16,.8); vec2 q=rot(k==0?.3:1.2)*p; float st=sin((q.y+.7*fbm(p*1.2+s))*11.+1.2*sin(q.x*1.4)); float w=ss(.35,.55,st+.9*(fb3(p*2.2+s)-.5)); vec3 m1=k==0?hex(0x7c4f30):hex(0x7d7a3a), m2=k==0?hex(0x9c8a48):hex(0x5d6b3c);
 c=mix(m1,m2,ss(.35,.65,fbm(p*3.+s))); float tu=vn(p*22.); c*=.75+.45*tu; h+=.05*tu+.05*(1.-w); if(w>.5){ h=.10; c=hex(0x1e211e); wet=.9; } wood(p,.09*(1.-w),.045,1.,hex(0x232c1e),hex(0x55613a),s,h,c);`},
// ---- rocky
{key:'rocky_a',code:O+`
 float n=fbm(p*.6+s); h+=.40*n; c=mix(hex(0x6d6a48),hex(0x847a56),fbm(p*3.+s))*(.86+.22*vn(p*38.)); float tor=ss(.50,.66,fbm(p*1.25+s+6.)); vec2 id; float e=voro(p*(k==0?4.6:3.2),.85,id).x; float b=ss(.02,.22,e)*tor;
 float v=h1(id+s); h+=b*(.16+.42*v*tor); vec3 rk=k==0?mix(hex(0x8e8a82),hex(0xaaa296),v):mix(hex(0x7d6658),hex(0xa0826a),v); rk*=.80+.35*fbm(p*14.); c=mix(c,rk,ss(.02,.07,e)*ss(.05,.3,tor)); c=mix(c,hex(0x5c6a34),.4*ss(.55,.7,vn(p*9.))*step(.1,b));
 vec2 q; float r,t=scat(p,.13,.30,.02,.05,s,q,r); if(t>0.&&b<.1){ h+=t*r; c=rk*(.6+.6*t); }`},
{key:'rocky_b',code:O+`
 vec2 q=rot(k==0?.5:-.35)*p; float f=.65*fbm(q*vec2(.55,.9)+s)+.35*D; float m=k==0?8.:12.; float x=f*m, st=fract(x), i=floor(x); h+=1.15*(i+ss(.72,.95,st))/m-.15; float v=h1(vec2(i,s));
 vec3 a=k==0?mix(hex(0x8f8878),hex(0x6c665c),v):mix(hex(0xa38a66),hex(0x7a5e48),v); c=a*(.84+.30*fbm(p*9.)); c=mix(c,a*.66,ss(.70,.80,st)*ss(1.,.95,st)*.8); float t=ss(.1,.5,st)*ss(.70,.55,st); c=mix(c,hex(0x67693f),t*ss(.45,.6,fbm(p*3.+s))*.75);
 vec2 id; float cr=voro(q*vec2(2.4,3.6),1.,id).x; c*=1.-.4*ss(.035,.0,cr); h-=.02*ss(.04,.0,cr); vec2 g; float r,sc=scat(p,.09,.5*ss(.22,.05,st),.015,.035,s,g,r); if(sc>0.){ h+=sc*r; c=a*(.7+.5*sc); }`},
{key:'rocky_c',code:O+`
 float r0=ridge(p*.75+s); float lift=ss(.1,.9,D)*(.3+.9*r0); vec2 id,i2; float e=voro(p*1.9+.3*fb3(p*2.),1.,id).x, e2=voro(p*6.2,1.,i2).x; float v=h1(id+s),v2=h1(i2+s);
 h+=lift*.55+.30*v*ss(.0,.10,e)+.07*v2*ss(.0,.09,e2); c=(k==0?mix(hex(0x77757a),hex(0x9b979a),v):mix(hex(0x6a5a4c),hex(0x93785c),v))*(.78+.35*fbm(p*11.))*(.88+.24*v2); c*=1.-.5*ss(.06,.0,e); c=mix(c,hex(0x6a6f42),.75*ss(.10,.03,e)*ss(.45,.6,vn(p*3.+s)));`},
// ---- barren
{key:'barren_a',base:1,code:O+`
 float a=k==0?.4:-.7; vec2 q=rot(a)*p; float g=1.-min(abs(fbm(q*vec2(.55,1.1)+s)-.5)*5.,abs(fbm(q*vec2(1.3,2.0)+s+8.)-.5)*8.+.25); float ch=ss(.72,.90,g); h+=.35*fbm(p*.5+s)-.20*ss(.45,.9,g); c=k==0?mix(hex(0xa07a52),hex(0xb8925f),fbm(p*2.+s)):mix(hex(0x8f6650),hex(0xa87a5c),fbm(p*2.+s)); c*=.90+.18*vn(p*44.);
 float bd=ss(.5,.62,g)*(1.-ch); c=mix(c,c*.74,bd); c=mix(c,hex(0xd2bb90),ch*.75); c*=1.-.12*ch*sin(dot(q,vec2(8.,90.))); vec2 id; float r,t=scat(p,.11,.30*(1.-ch),.012,.034,s,id,r); if(t>0.){ h+=t*r*1.2; c=hex(0x6a5646)*(.6+.8*t); }`},
{key:'barren_b',base:1,code:O+`
 float f=fbm(p*.8+s); float pan=ss(.56,.44,f); h+=.40*f-.1*pan; vec2 id,i2; vec2 w=p+.10*vec2(vn(p*5.),vn(p*5.+4.)); float e=voro(w*5.2,1.,id).x, e2=voro(w*14.,1.,i2).x; float v=h1(id);
 vec3 cl=k==0?mix(hex(0xb59a74),hex(0xc9b18a),v):mix(hex(0xa07458),hex(0xb88a68),v); float cr=max(ss(.07,.0,e),.6*ss(.06,.0,e2)); vec3 pc=cl*(1.-.62*cr)*(.94+.1*vn(p*30.)); c=mix(k==0?hex(0x8d7250):hex(0x80583f),pc,pan); c*=mix(.8+.4*fbm(p*9.),1.,pan); h+=pan*(.035*ss(.0,.10,e)+.012*v);
 vec2 g; float r,t=scat(p,.12,.5*(1.-pan),.02,.05,s,g,r); if(t>0.){ h+=t*r; c=hex(0x75593f)*(.6+.7*t); }`},
{key:'barren_c',base:1,code:O+`
 float f=fbm(p*.75+s)+.35*D; float th=k==0?.70:.76; float m=ss(th,th+.035,f), m2=ss(th+.14,th+.17,f); float tl=ss(th-.16,th,f); h+=.16*tl*tl+.48*m+(k==0?.35:.18)*m2; float bd=fract(h*9.+.1*fb3(p*3.)); vec3 a=k==0?hex(0xa4623c):hex(0xb39468), b=k==0?hex(0xc99a68):hex(0x8a6c50);
 float face=max(ss(.0,.5,m)*ss(1.,.5,m),ss(.0,.5,m2)*ss(1.,.5,m2)); c=mix(mix(b,a,.35),mix(a,b,ss(.4,.6,bd)),max(face,.25*tl)); c=mix(c,mix(a,hex(0x8d7a50),.5),m*(1.-face)*.6); c*=.82+.34*fbm(p*8.); vec2 g; float r,t=scat(p,.12,.65*tl*(1.-m),.02,.055,s,g,r); if(t>0.){ h+=t*r; c=a*(.55+.6*t); }`},
// ---- dunes
{key:'dunes_a',base:1,code:O+`
 float H0=0.; vec2 q=rot(k==0?.35:-.5)*p; float cell=k==0?1.15:.78; vec2 n=floor(q/cell); for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ vec2 g=n+vec2(i,j); vec2 d=q-(g+.5+.6*(h2(g+s)-.5))*cell; float sz=cell*(.42+.35*h1(g+s)); d/=sz; float y=d.x-.85*d.y*d.y; float b=ss(1.25,.2,length(d*vec2(.75,.95))); float pr=y<0.?ss(-1.5,0.,y):ss(.42,0.,y); H0=max(H0,b*pr*sz*.42); }
 h=mix(h,.12,.6)+H0; float rp=sin(q.x*88.+5.*fbm(p*3.)); h+=.003*rp; c=mix(k==0?hex(0xb08d5c):hex(0xa86f48),k==0?hex(0xd8b97e):hex(0xcf9a63),ss(.0,.22,H0)); c*=.96+.05*rp; float fl=ss(.03,.0,H0); c=mix(c,(k==0?hex(0x97795a):hex(0x86583f))*(.85+.3*vn(p*22.)),fl*.8);`},
{key:'dunes_b',base:1,code:O+`
 vec2 q=rot(k==0?.75:-.35)*p; float w=q.y+.48*fbm(q*vec2(.5,1.2)+s); float f=k==0?1.75:3.0; float x=fract(w*f), a=x<.72?x/.72:(1.-x)/.28; float am=.55+.7*fb3(vec2(q.x*.8,floor(w*f))+s); float d=pow(a,1.25)*am*(k==0?.34:.17); h=mix(h,.12,.6)+d; float rp=sin((q.x*.6+q.y)*95.+6.*fbm(p*2.5)); h+=.0032*rp*a;
 c=mix(k==0?hex(0x9f7248):hex(0xb49b74),k==0?hex(0xd9a868):hex(0xdccba2),a); c*=.95+.06*rp; c=mix(c,hex(0x7d6a50),ss(.12,.0,a)*.5);`},
{key:'dunes_c',base:1,code:O+`
 float r1=ridge(p*.8+s), big=ss(.12,.95,D); h=mix(h,.12,.5)+big*(.12+.62*pow(r1,1.4)); float rp=sin((p.x+.5*p.y)*85.+7.*fbm(p*2.)); h+=.003*rp; c=mix(hex(0xa87c50),hex(0xdcb57c),ss(.1,.8,r1)); if(k==1) c=mix(hex(0x8a6a64),hex(0xcdb0a0),ss(.1,.8,r1)); c*=.96+.05*rp; float pan=ss(.20,.10,r1)*ss(.2,.5,D); c=mix(c,hex(0xd9d4c4),pan*.8); h-=.03*pan;`},
// ---- salt
{key:'salt_a',base:1,code:O+`
 h=mix(h,.08,.9); vec2 id; vec2 w=p+.12*vec2(vn(p*4.),vn(p*4.+7.)); float e=voro(w*(k==0?3.1:5.4),.8,id).x; float rim=ss(.085,.0,e); h+=.045*rim; float v=h1(id+s); c=mix(hex(0xc9c6bb),hex(0xe6e3da),.5*v+.5*fbm(p*3.+s)); c=mix(c,k==0?hex(0xb8a992):hex(0xc9a79a),.55*ss(.45,.7,fbm(p*1.1+s+8.))); c=mix(c,hex(0xf6f4ee),rim*.8); c*=.95+.08*vn(p*40.); c=mix(c,hex(0xa08a68),ss(.5,.1,D)*.45*ss(.4,.6,fbm(p*3.)));`},
{key:'salt_b',base:1,code:O+`
 h=mix(h,.08,.9); float f=fbm(p*1.35+s); float w=ss(.50,.515,f), rim=ss(.40,.5,f)*(1.-w); c=mix(hex(0xc6bda8),hex(0xf1eee6),rim); c*=.92+.12*fbm(p*12.); h+=.035*rim*(.6+.4*vn(p*25.)); if(w>.5){ h=.06; float d=ss(.51,.66,f); c=k==0?mix(hex(0x7fb0a4),hex(0x2f6f78),d):mix(hex(0xd79a8c),hex(0x9a4650),d); wet=.75; } vec2 id; float e=voro(p*5.,1.,id).x; c*=1.-.14*ss(.04,.0,e)*(1.-w);`},
{key:'salt_c',base:1,code:O+`
 h=mix(h,.12,.8); float x=1.-D+.44*(fbm(p*1.3+s)-.5); float r=x*13.; float st=fract(r), v=h1(vec2(floor(r),s)); h-=.28*ss(.9,.0,x); h+=.016*ss(.7,1.,st); c=mix(hex(0xa8977a),hex(0xe9e5da),ss(.85,.2,x)); c*=.80+.25*v; c=mix(c,hex(0xf4f1ea),ss(.72,.9,st)*.55); float lk=ss(.16,.14,x); if(lk>.5){ c=k==0?hex(0x4f8f90):hex(0x8fa48c); wet=.8; h=-.10; }`},
// ---- volcanic
{key:'volcanic_a',base:4,code:O+`
 vec2 cc=k==0?vec2(-.1,-.35):vec2(.35,-.2); vec2 v=o-cc; float d=length(v)+.16*(fbm(p*2.)-.5); float an=atan(v.y,v.x); float R=k==0?1.55:1.15; float cone=pow(max(0.,1.-d/R),1.35); float fl=ridge(normalize(v+1e-4)*2.2+d*.5+s); h+=cone*(k==0?1.75:1.0)+.10*fl*ss(0.,.3,cone)*(1.-cone); float cr=ss(.24,.12,d); h-=cr*(k==0?.42:.30);
 c=mix(hex(0x3b3431),hex(0x55483f),fl)*(.8+.4*fbm(p*8.)); c=mix(c,hex(0x7a4a38),ss(.3,.75,cone)*.6); float fa=k==0?1.2:2.5; vec2 q=rot(fa)*v; float lf=abs(q.y+.22*sin(q.x*2.6+s)*q.x); float lv=ss(.34,.20,lf-.08*q.x)*step(0.,q.x)*ss(2.6,1.8,q.x); c=mix(c,hex(0x1d1a1b)*(.8+.6*ridge(p*5.)),lv*.9); h+=.09*lv+.05*lv*ridge(p*4.); float hot=lv*ss(.06,.0,lf)*ss(.35,.62,vn(p*7.))*ss(1.7,.2,q.x); if(k==0) glow=.75*hot+.9*ss(.09,.03,d); else { wood(p,.35*ss(.1,.0,cone)*(1.-lv),.07,0.,hex(0x243018),hex(0x55662f),s,h,c); }`},
{key:'volcanic_b',base:4,code:O+`
 vec2 id; vec2 w=p+.22*vec2(fb3(p*2.2),fb3(p*2.2+5.)); float e=voro(w*(k==0?2.1:3.4),1.,id).x; float v=h1(id+s); h+=.16*v*ss(.0,.10,e)+.12*fbm(p+s); float rope=sin((w.x*cos(v*6.)+w.y*sin(v*6.))*60.+4.*fbm(p*4.)); h+=.006*rope; c=mix(hex(0x262224),hex(0x453d3a),v)*(.82+.35*fbm(p*7.))*(1.+.10*rope); float act=ss(.46,.62,fbm(p*.9+s+4.)); if(k==0) glow=ss(.055,.0,e)*act*(.5+.6*vn(p*8.)); else { c=mix(c,hex(0x7a6a58),.5*ss(.07,.0,e)); c=mix(c,hex(0x9a8a3c),.5*ss(.6,.7,fbm(p*2.+s))); }`},
{key:'volcanic_c',base:4,code:O+`
 float f=fbm(p*.8+s)+.3*D; float N=k==0?5.:8.; float t=terr(f,N,.16); vec2 id; float e=voro(p*8.,.55,id).x; float v=h1(id+s); h+=1.25*t-.35+.05*v+.06*v*ss(.55,.75,fract(f*N)); c=mix(hex(0x3c3a3e),hex(0x625c58),v)*(.85+.25*vn(p*20.)); c*=1.-.45*ss(.10,.0,e); c=mix(c,hex(0x5b6335),.55*ss(.5,.62,fbm(p*2.+s))*ss(.5,.3,fract(f*N)));`},
// ---- ash
{key:'ash_a',base:4,code:O+`
 float n=fbm(p*.8+s); h+=.40*n; float w=sin((p.x*.8-p.y)*9.+5.*fbm(p*1.2+s)); h+=.022*w; c=mix(hex(0x6a6664),hex(0x938d88),ss(.3,.7,n))*(.95+.05*w)*(.92+.14*vn(p*36.)); if(k==1) c*=vec3(1.04,.96,.88); vec2 id; float r,t=scat(p,.12,.55*ss(.4,.6,fbm(p*1.3+s+7.)),.012,.020,s,id,r); if(t>0.){ gPlant=vec4(t,r,h1(id+s),1.); if(uExport<.5){ h+=.16+.08*h1(id); c=hex(0x2a2422); } } vec2 l=rot(h1(floor(p*2.5))*3.)*(fract(p*2.5)-.5); if(h1(floor(p*2.5)+s)>.62&&abs(l.y)<.030&&abs(l.x)<.26){ h+=.035; c=hex(0x332c29); }`},
{key:'ash_b',base:4,code:O+`
 vec2 q=rot(k==0?.5:-.6)*p; float g=ridge(q*vec2(.75,1.7)+s); h+=.55*D*fbm(p*.7+s)+.28*g; c=mix(hex(0x4d4a4a),hex(0xa39c95),ss(.15,.75,g)); if(k==1) c=mix(hex(0x54403a),hex(0xa88a7c),ss(.15,.75,g)); c*=.9+.16*vn(p*38.); c=mix(c,hex(0x2e2b2c),ss(.16,.05,g)*.7);`},
{key:'ash_c',base:4,code:O+`
 h+=.15*fbm(p+s); c=mix(hex(0x4b4644),hex(0x6f6864),fbm(p*2.+s)); float m=0.; vec2 n=floor(p/.95); for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ vec2 g=n+vec2(i,j); if(h1(g+s)>.72) continue; vec2 d=p-(g+.5+.55*(h2(g+s)-.5))*.95; float R=.26+.30*h1(g+s+2.); float r=length(d)+.05*(fb3(p*5.)-.5); float q=max(0.,1.-r/R)*R*1.15; q-=ss(R*.30,R*.10,r)*R*.5; if(q>m){ m=q; float v=h1(g+5.); c=mix(k==0?hex(0x5a4a44):hex(0x3f3c3f),k==0?hex(0x8a4a36):hex(0x7b7470),v)*(.82+.3*vn(p*30.)); c=mix(c,hex(0x2a2324),ss(R*.28,R*.08,r)*.6); } } h+=m;`},
// ---- metallic
{key:'metallic_a',base:3,code:O+`
 vec2 q=rot(k==0?.55:-.4)*p; float w=q.y*2.4+1.6*fbm(q*vec2(.5,1.)+s); float b=fract(w), v=h1(vec2(floor(w),s)); h+=.50*D*fbm(p*.8+s)+.17*v*ss(.0,.12,b)*ss(1.,.80,b); vec3 a=v<.35?hex(0x7c3f28):v<.62?hex(0x4a4c55):v<.82?hex(0x9c6236):hex(0x6d7078); if(k==1) a=v<.4?hex(0x3f5a58):v<.7?hex(0x5a5c64):hex(0x7a8a80); c=a*(.72+.5*fbm(p*7.+s)); float sh=step(.62,v)*ss(.55,.75,vn(q*vec2(6.,40.))); c+=.12*sh; h+=.04*ridge(p*3.);`},
{key:'metallic_b',base:3,code:O+`
 vec2 id; float e=voro(p*(k==0?1.7:2.6)+.2*fb3(p*2.),1.,id).x; float v=h1(id+s); h+=.12+.36*v*ss(.0,.05,e); c=mix(hex(0x5d6068),hex(0x9a9ca2),v)*(.85+.2*vn(rot(v*3.)*p*vec2(8.,70.))); if(k==1) c=mix(hex(0x6a5a44),hex(0xa8905e),v)*(.85+.2*vn(rot(v*3.)*p*vec2(8.,70.))); c=mix(c,hex(0x6b3a26),ss(.13,.02,e)*.8); c=mix(c,hex(0x8a4d2c),.5*ss(.58,.7,fbm(p*2.2+s))); wet=.10;`},
{key:'metallic_c',base:3,code:O+`
 float n=fbm(p*.7+s); h+=.30*n; c=mix(hex(0x55483f),hex(0x77604e),fbm(p*2.+s))*(.86+.25*vn(p*36.)); if(k==1) c*=vec3(.84,.94,1.08); float cl=ss(.42,.62,fbm(p*1.1+s+3.)); vec2 id; float r; float t=scat(p,.24,.35+.6*cl,.05,.14,s,id,r); if(t>0.){ float v=h1(id); h+=t*r*1.05; c=mix(hex(0x2c2c32),v>.5?hex(0x9598a0):hex(0x9a6038),t*t)*(.8+.4*vn(p*28.)); } t=scat(p+5.,.09,.6*cl,.015,.035,s,id,r); if(t>0.){ h+=t*r; c=hex(0x73757c)*(.5+.8*t); }`},
// ---- regolith
{key:'regolith_a',base:3,code:O+`
 h+=.22*fbm(p*.7+s); c=mix(hex(0x6a696c),hex(0x8b898a),fbm(p*1.6+s)); if(k==1) c*=vec3(1.08,.98,.86); float sc=1.; for(int L=0;L<4;L++){ float cell=1.5*sc; vec2 n=floor(p/cell); for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ vec2 g=n+vec2(i,j); float a=h1(g+s+float(L)*13.); if(a>(k==0?.62:.34)) continue; vec2 d=p-(g+.5+.6*(h2(g+s+float(L))-.5))*cell; float R=cell*(.16+.22*h1(g+3.)); float x=length(d)/R; h+=R*.34*(x<1.?x*x*1.3-1.:.3*exp(-(x-1.)*4.)); c*=1.+.16*ss(1.35,1.,x)*ss(.75,1.,x); c*=1.-.12*ss(.9,.3,x); } sc*=.5; } c*=.94+.10*vn(p*42.);`},
{key:'regolith_b',base:3,code:O+`
 vec2 cc=k==0?vec2(.2,-.1):vec2(-.3,.2); vec2 d=o-cc; float r=length(d), R=k==0?.75:.5; vec2 u=d/max(r,.01); float x=r/R; h+=.18*fbm(p*.8+s)+.42*R*(x<1.?x*x*1.45-1.:.45*exp(-(x-1.)*2.6)); float ray=ss(.52,.68,.7*vn(u*4.5+s)+.3*vn(u*11.+s))*ss(4.2,1.,x)*step(.9,x); c=mix(hex(0x636265),hex(0x7d7b7c),fbm(p*1.8+s)); if(k==1) c*=vec3(1.02,.94,.86); c=mix(c,hex(0xc2c0bc),ray*.75); c=mix(c,hex(0xa8a5a2),ss(.8,1.,x)*ss(1.25,1.,x)*.6); c*=.93+.12*vn(p*40.); vec2 id; float q,t=scat(p,.12,.55*ss(3.,1.,x)*step(1.,x),.015,.055,s,id,q); if(t>0.){ h+=t*q*1.2; c=hex(0x9a9896)*(.55+.6*t); }`},
{key:'regolith_c',base:3,code:O+`
 vec2 q=rot(k==0?.6:-.5)*p; float w=ridge(q*vec2(.28,.8)+s); h+=.15*fbm(p*.6+s)+.28*ss(.45,.95,w); c=mix(k==0?hex(0x4a494d):hex(0x5f5347),k==0?hex(0x77767a):hex(0x8a7a66),ss(.25,.8,w+.4*(fbm(p*2.)-.5))); c*=.92+.14*vn(p*40.); float rl=abs((rot(.6)*o).y+.4*sin(q.x*1.1+s)); if(k==0){ h-=.16*ss(.11,.03,rl); c*=1.-.15*ss(.12,.05,rl); } vec2 id; float r,t=scat(p,.34,.35,.03,.085,s,id,r); if(t>0.) h-=t*r*.6;`},
// ---- snow
{key:'snow_a',base:2,code:O+`
 vec2 q=rot(k==0?.4:-.6)*p; float f=fbm(q*vec2(1.2,4.5)+s), g=ridge(q*vec2(.9,3.4)+s+4.); h+=.35*fbm(p*.6+s)+.085*g+.04*f; c=mix(hex(0xb4c0cc),hex(0xeef1f3),ss(.15,.7,g)); if(k==1) c=mix(hex(0xa9b9cc),hex(0xe2e9f0),ss(.15,.7,g)); c*=.97+.04*vn(p*50.); c=mix(c,hex(0x8a8c84),ss(.66,.74,fbm(p*1.6+s+9.))*.7);`},
{key:'snow_b',base:2,code:O+`
 float r0=ridge(p*(k==0?.8:1.2)+s); float n=fbm(p*.6+s); h+=.35*n+.45*r0*ss(0.,.6,D); float rk=ss(.62,.72,r0+.25*(fb3(p*6.)-.5)); c=mix(hex(0xc3ccd6),hex(0xf2f4f5),fbm(p*2.+s)); c=mix(c,mix(hex(0x4c4a4a),hex(0x7d7a76),vn(p*14.)),rk); h+=.06*rk*ridge(p*5.); float w=ss(.50,.60,fbm(p*1.2+s+3.))*(1.-rk); if(uExport<.5) wood(p,(k==0?.30:.75)*w,.062,1.,hex(0x1d2a24),hex(0xc6d0d4),s,h,c);`},
{key:'snow_c',base:2,code:O+`
 float n=fbm(p*.85+s); h+=.55*ss(.2,.8,n); c=mix(hex(0xbcc9d6),hex(0xf0f3f5),ss(.3,.62,n)); c*=.97+.04*vn(p*50.); float lk=ss(.405,.395,n); if(lk>.5){ h=.17; vec2 id; float e=voro(p*3.4,1.,id).x; c=mix(k==0?hex(0x6f98ad):hex(0x86a5a8),hex(0xb9d0da),ss(.40,.30,n)*.3); c=mix(c,hex(0xe4eef2),ss(.03,.0,e)*.8); wet=.45; } float dr=sin((p.x*.7+p.y)*14.+6.*fbm(p*1.4)); h+=.006*dr*(1.-lk); wood(p,.10*(1.-lk),.055,1.,hex(0x25322c),hex(0xa9b8ba),s,h,c);`},
// ---- ice
{key:'ice_a',base:2,code:O+`
 vec2 q=rot(k==0?1.1:.35)*p; float fl=q.x+.5*fbm(q*vec2(.4,1.1)+s); float cv=fl*(k==0?5.5:8.)+.7*sin(q.y*1.3); float f=fract(cv), v=h1(vec2(floor(cv),floor(q.y*1.6+3.*h1(vec2(floor(cv),2.))))); float op=step(.28,v); float cr=ss(.16,.02,min(f,1.-f))*op; h+=.30*D+.22*fbm(p*.8+s)-.17*cr; c=mix(hex(0xc4d6e0),hex(0xe9f1f4),fbm(p*2.+s)); c=mix(c,hex(0x2f7699),cr*.95); vec2 q2=rot(1.1)*o; float md=ss(.07,.02,abs(q2.y+.3*sin(q2.x)-.2)); if(k==0) c=mix(c,hex(0x5f5a54),md*.8);`},
{key:'ice_b',base:2,code:O+`
 vec2 id,i2; float e=voro(p*(k==0?1.35:2.0)+.25*fb3(p*2.),1.,id).x; float v=h1(id+s); float e2=voro(p*7.,1.,i2).x, v2=h1(i2); float rg=ss(.15,.03,e); h+=.10*v+.08+rg*(.06+.26*v2*ss(.0,.1,e2)); c=mix(hex(0xb7cfdb),hex(0xe6eef1),v); c=mix(c,mix(hex(0x7fb4cc),hex(0xf2f7f8),v2),rg); c*=.96+.06*fbm(p*8.); if(v>.86&&rg<.3){ h=.06; c=hex(0x1f4c60); wet=.8; }`},
{key:'ice_c',base:2,code:O+`
 float n=fbm(p*1.05+s); h+=.35*n; float a=k==0?.4:-.5; vec2 q=rot(a)*p; float st=abs(fbm(q*vec2(.7,1.6)+s+6.)-.5); c=mix(hex(0xcfdde4),hex(0xf0f4f5),fbm(p*3.)); float pl=ss(.415,.40,n), sm=ss(.016,.009,st); float w=max(pl,sm); c=mix(c,hex(0xa5d3e2),max(ss(.46,.41,n),ss(.04,.015,st))*.7); if(w>.5){ c=mix(hex(0x3fa3c2),hex(0x176a92),ss(.40,.30,n)); wet=.7; h-=.04; } c=mix(c,hex(0x8d8f90),.35*ss(.6,.7,fbm(p*2.+s)));`},
// ---- mountain
{key:'mountain_a',code:O+`
 vec2 v=o-(k==0?vec2(-.1,-.1):vec2(.1,.1)); float d=length(v); float env=ss(.15,1.,D); float sp=ridge(v/max(d,.01)*(1.6+.5*d)+s); float R=ridge(p*1.05+s); float H1=env*(.25+1.35*env*(1.-.22*d)*(.55+.6*sp)+.32*R)*(k==0?1.:.72); h+=H1; c=k==0?mix(hex(0x5e5c5c),hex(0x8e8984),R):mix(hex(0x6e5544),hex(0x9a7a5e),R); c*=.82+.34*fbm(p*9.); float sn=ss(k==0?.95:1.6,k==0?1.15:1.8,H1+.3*(fb3(p*3.)-.5)); c=mix(c,hex(0xe9edf0),sn); float gr=ss(.55,.25,H1); c=mix(c,hex(0x5c6238),gr*.8); wood(p,.8*gr*ss(.4,.6,fb3(p*1.7+s)),.066,1.,hex(0x17231a),hex(0x46603a),s,h,c);`},
{key:'mountain_b',code:O+`
 vec2 q=rot(k==0?.45:-.65)*p; float env=ss(.1,.75,D); float w=q.y*(k==0?1.05:1.5)+.45*fbm(q*vec2(.6,.8)+s); float cr=1.-abs(2.*fract(w)-1.); float sp=ridge(q*vec2(1.5,.5)+s); float al=.6+.6*fb3(vec2(q.x*1.1,floor(w))+s); float H1=env*(.12+1.05*pow(cr,1.25)*al*(.62+.5*sp)); h+=H1; c=k==0?mix(hex(0x68666a),hex(0x97928c),sp):mix(hex(0x7c5a44),hex(0xa6805c),sp); c*=.80+.38*fbm(p*9.); float bd=sin(H1*46.+3.*fbm(p*2.)); c*=1.+.07*bd; if(k==0) c=mix(c,hex(0xeaeef0),ss(.72,.88,H1+.25*(fb3(p*4.)-.5))); float gr=ss(.40,.18,H1); c=mix(c,k==0?hex(0x56633a):hex(0x8a7a4c),gr*.85); wood(p,(k==0?.85:.2)*gr,.066,1.,hex(0x17231a),hex(0x46603a),s,h,c);`},
{key:'mountain_c',code:O+`
 float env=ss(.1,.9,D), R=ridge(p*.85+s), R2=ridge(p*2.1+s+4.); vec2 cv=o-(k==0?vec2(.1,.3):vec2(-.25,-.1)); float cq=length(cv*vec2(1.,1.15))+.2*(fb3(p*2.)-.5); float ring=ss(.28,.75,cq); float H1=env*(.15+1.45*pow(R,1.35)*ring+.25*R2*ring+.35*ring); h+=H1; c=k==0?mix(hex(0x585a62),hex(0x8d8e94),R2):mix(hex(0x5f5a50),hex(0x938a78),R2); c*=.80+.4*fbm(p*10.); c=mix(c,hex(0xe8ecef),ss(.95,1.2,H1+.35*(fb3(p*4.)-.5))*(k==0?1.:.45)); float gr=ss(.50,.28,H1); c=mix(c,hex(0x596638),gr*.85); float lk=ss(.30,.285,cq); if(lk>.5){ h=.30; c=k==0?hex(0x1e5360):hex(0x2c5548); wet=1.; } wood(p,.6*gr*(1.-lk)*ss(.33,.40,cq),.062,1.,hex(0x17231a),hex(0x46603a),s,h,c);`},
// ---- highland, canyon, crater, rift
{key:'highland_a',code:O+`
 float f=.5*D+.5*fbm(p*.8+s); float m=ss(.44,.50,f), m2=ss(.66,.71,f); h+=.36*m+.28*m2; float face=max(ss(0.,.4,m)*ss(1.,.6,m),ss(0.,.4,m2)*ss(1.,.6,m2)); c=k==0?mix(hex(0x6f7a40),hex(0x928f55),fbm(p*3.+s)):mix(hex(0x8a7048),hex(0x6a6f40),fbm(p*3.+s)); c*=.86+.22*vn(p*36.); c=mix(c,(k==0?hex(0x9a9484):hex(0x8a6a50))*(.7+.5*vn(vec2(h*40.,p.x*2.))),face); float st=abs(fbm(p*1.1+s+9.)-.5); if(st<.011&&m>.9){ c=hex(0x2c4c56); wet=1.; h-=.02; } wood(p,.55*ss(.5,.6,fb3(p*1.5+s))*(1.-face),.06,k==0?1.:0.,hex(0x1c2a19),hex(0x52683a),s,h,c);`},
{key:'highland_b',code:O+`
 float n=fbm(p*.75+s), R=ridge(p*.55+s); h+=ss(0.,.6,D)*(.55*n+.40*R); float g=ss(.55,.40,n); c=k==0?mix(hex(0x7d6a52),hex(0x7a7d46),g):mix(hex(0x6d5468),hex(0x6d7340),g); c*=.80+.35*fbm(p*8.); float rk=ss(.70,.80,R+.2*(fb3(p*7.)-.5)); c=mix(c,hex(0x8d8a84)*(.75+.4*vn(p*16.)),rk); h+=.07*rk*vn(p*9.); float w=ss(.335,.325,n); if(w>.5){ c=hex(0x23424a); wet=1.; h=.22; } vec2 id; float r,t=scat(p,.14,.35,.02,.045,s,id,r); if(t>0.&&w<.5){ h+=t*r; c=hex(0x86827a)*(.5+.7*t); }`},
{key:'canyon_a',base:1,code:O+`
 vec2 q=rot(k==0?.35:-.6)*o; float m=q.y+.42*sin(q.x*1.35+s)+.18*sin(q.x*3.1)+.25*(fbm(p*2.)-.5); float br=abs(fbm(p*.9+s)-.5)*2.6+.22; float d=min(abs(m),max(br,.12)); float x=ss(.05,.62,d); float t=terr(x,k==0?5.:7.,.30); h+=.28-1.05*(1.-t)*ss(0.,.45,D); float bd=h1(vec2(floor(h*13.),3.)); c=k==0?mix(hex(0xa4583a),hex(0xd0a070),bd):mix(hex(0x8f7a5c),hex(0xc9b48c),bd); c=mix(k==0?hex(0xa98058):hex(0x8e8658),c,ss(.99,.85,x)); c*=.82+.32*fbm(p*9.); if(abs(m)<.045){ c=hex(0x3a6a62); wet=.9; } else if(abs(m)<.10&&vn(p*9.)>.45){ c=hex(0x5c6f36); h+=.04; }`},
{key:'canyon_b',base:1,code:O+`
 vec2 q=rot(k==0?.8:-.3)*p; vec2 id; vec2 w=q+.30*vec2(fb3(q*1.4),fb3(q*1.4+6.)); float e=voro(w*vec2(1.5,2.5),.9,id).x; float v=h1(id+s); float sl=ss(.09,.16,e); h+=.15+.55*ss(0.,.4,D)*sl*(.55+.6*v); float face=sl*(1.-sl)*4.; float bd=sin(h*70.+4.*fb3(p*3.)); c=k==0?mix(hex(0xb0633c),hex(0xc98a58),v):mix(hex(0x9c8664),hex(0xc2a67c),v); c*=.84+.28*fbm(p*8.); c*=1.+.12*bd*face; c=mix(c,hex(0xdcc092),(1.-sl)*.7); vec2 g; float r,t=scat(p,.10,.35*(1.-sl),.02,.04,s,g,r); if(t>0.){ h+=t*r; c=hex(0x5e6a38)*(.5+.7*t); }`},
{key:'crater_a',base:3,code:O+`
 vec2 d=o-(k==0?vec2(-.1,0.):vec2(.1,.1)); float r=length(d)+.10*(fbm(p*1.6)-.5), R=k==0?1.7:1.35, x=r/R; float b=x<1.?mix(-.45,.40,ss(.45,1.,x)):.40*exp(-(x-1.)*5.); float tr=x<1.&&x>.5?.05*sin(x*46.):0.; h+=.1+b+tr+.10*fbm(p*2.+s); if(k==0) h+=.48*ss(.24,.0,r)*(.7+.5*ridge(p*3.)); c=mix(hex(0x5f5e62),hex(0x8d8b8b),ss(.3,1.,x)*ss(1.6,1.,x)); c*=.82+.34*fbm(p*7.); if(k==1){ c*=vec3(1.12,.97,.82); float m=ss(.50,.42,x); c=mix(c,hex(0x35343a),m*.8); h+=m*.03; } vec2 id; float q,t=scat(p,.11,.5*ss(.85,1.,x)*ss(1.8,1.,x),.015,.045,s,id,q); if(t>0.){ h+=t*q; c=hex(0x98959a)*(.5+.6*t); }`},
{key:'crater_b',code:O+`
 vec2 d=o-(k==0?vec2(-.1,0.):vec2(.1,.1)); float r=length(d)+.16*(fbm(p*1.4)-.5), R=k==0?1.6:1.3, x=r/R; float b=x<1.?mix(-.22,.46,ss(.50,1.,x)):.46*exp(-(x-1.)*4.); h+=.12+b+.14*ridge(p*1.6+s)*ss(.5,.9,x)*ss(1.5,1.,x); c=mix(hex(0x66703a),hex(0x8a8650),fbm(p*3.+s)); c=mix(c,hex(0x8a8072)*(.75+.45*fbm(p*9.)),ss(.72,.88,x)*ss(1.20,1.02,x)); float lk=ss(.50,.485,x+.05*(fb3(p*3.)-.5)); if(lk>.5){ h=-.05; c=k==0?hex(0x1d4f63):hex(0x2f6a5c); wet=1.; if(k==0&&length(d-vec2(.1,.05))<.17){ wet=0.; h+=.16; c=hex(0x56653a); } } wood(p,.85*ss(.5,.6,x)*ss(.80,.70,x),.062,k==0?1.:0.,hex(0x182719),hex(0x4c6a34),s,h,c);`},
{key:'rift_a',base:4,code:O+`
 vec2 q=rot(k==0?.5:-.7)*o; float ln=q.y+.44*fbm(vec2(q.x*1.2,s))-.2+.16*(fb3(vec2(q.x*3.,s+4.))-.5); float ad=abs(ln); float en=.0; for(int i=0;i<3;i++){ float f=float(i+1); en+=ss(.22*f,.22*f+.025,ad+.06*(vn(vec2(q.x*2.5,f))-.5)); } float depth=ss(0.,.35,D); h+=.15+.10*fbm(p+s)-.26*(3.-en)*depth; c=mix(hex(0x4a4442),hex(0x6b5f56),fbm(p*2.+s))*(.8+.4*fbm(p*9.)); c=mix(c,hex(0x2c2829),(3.-en)/3.*.7); float fl=ss(.06,.02,ad+.04*(vn(q*5.)-.5))*depth; if(k==0) glow=fl*(.5+.5*vn(p*6.)); else if(ad<.11&&depth>.5){ c=hex(0x24504e); wet=.9; h-=.02; }`},
{key:'rift_b',base:1,code:O+`
 vec2 q=rot(k==0?.35:-.5)*p; float w=q.y*1.15+.35*fbm(q*vec2(.5,1.)+s); float i=floor(w), f=fract(w); float v=h1(vec2(i,s)); float sc=ss(.0,.06,f); h+=.10+ss(0.,.45,D)*(.66*(1.-f)*sc*(.5+.8*v)+.05); c=k==0?mix(hex(0x97744e),hex(0xb08e62),fbm(p*3.)):mix(hex(0x6c6b42),hex(0x8d8455),fbm(p*3.)); c*=.86+.26*vn(p*30.); c=mix(c,hex(0x5e483a)*(.7+.5*vn(p*vec2(30.,6.))),ss(.14,.05,f)); float pd=ss(.86,.92,f)*ss(.5,.6,fb3(vec2(q.x*1.4,i))); if(pd>.5){ c=k==0?hex(0xd8d0bc):hex(0x2a5054); wet=k==0?0.:1.; h-=.01; }`},
// ==== new types
{key:'new_rainforest',code:O+`
 float n=fbm(p*.6+s); h+=.55*n*ss(0.,.6,D); c=hex(0x16240f); float m=o.y*.9+.5*sin(o.x*1.2+s)+.25*sin(o.x*2.7); float rv=k==0?ss(.24,.21,abs(m)):0.; float v=fb3(p*1.2+s); float g=1.-rv; wood(p,.99*g,.085,0.,hex(0x0d1c0c),mix(hex(0x2f5a24),hex(0x4c7a2c),v),s,h,c); wood(p+1.7,.30*g,.16,0.,hex(0x12240f),mix(hex(0x3f6e2a),hex(0x6f8f38),v),s+3.,h,c); vec2 id; float r,t=scat(p+4.,.30,.10*g,.07,.10,s,id,r); if(t>0.){ h+=.10+t*r; c=mix(c,h1(id)>.5?hex(0xb2503a):hex(0xc8a03e),.75*t); } if(rv>.5){ h=.12; c=hex(0x5a5a38); wet=.8; } if(k==1){ float ms=ss(.55,.75,fbm(p*.9+s+12.)); c=mix(c,hex(0xb4c0bc),ms*.35); }`},
{key:'new_taiga',base:2,code:O+`
 float n=fbm(p*.7+s); h+=.35*n; float w=ss(.40,.385,n); c=mix(hex(0x6a6a44),hex(0x8a7f58),fbm(p*3.+s)); c=mix(c,hex(0xa9ad9c),.6*ss(.5,.6,vn(p*8.))); c*=.85+.25*vn(p*34.); if(w>.5){ h=.135; c=hex(0x223a42); wet=1.; } wood(p,(k==0?.62:.85)*(1.-w)*ss(.39,.43,n),.052,1.,hex(0x15211b),k==0?mix(hex(0x3a5246),hex(0x566a50),vn(p*3.)):mix(hex(0x6a6430),hex(0x8f8238),vn(p*3.)),s,h,c);`},
{key:'new_savanna',base:1,code:O+`
 float n=fbm(p*.5+s); h+=.25*n; float sw=fbm(rot(.3)*p*vec2(1.5,5.)+s); c=k==0?mix(hex(0xa88746),hex(0xcaa95f),sw):mix(hex(0x8f7a3c),hex(0xb39a52),sw); c*=.82+.32*vn(p*vec2(50.,18.)); c=mix(c,hex(0x9a5c3a),.6*ss(.60,.70,fbm(p*1.4+s+8.))); vec2 id; float r=0.,t=uExport>.5?0.:scat(p,.46,k==0?.55:.85,.10,.17,s,id,r); if(t>0.){ h+=.02+t*(.085+.05*vn(p*24.)); c=mix(hex(0x2c3618),hex(0x7d8238),t*.75+.5*(vn(p*26.)-.4)); } t=scat(p+3.,.30,.12,.05,.08,s+1.,id,r); if(t>0.&&k==1){ h+=t*r*1.6; c=hex(0x8a4c30)*(.6+.6*t); }`},
{key:'new_tundra',base:2,code:O+`
 h=mix(h,.16,.6)+.15*fbm(p*.6+s); vec2 id; vec2 w=p+.15*vec2(vn(p*3.),vn(p*3.+5.)); float e=voro(w*(k==0?3.8:2.7),.75,id).x; float v=h1(id+s); float tr=ss(.10,.03,e); c=k==0?mix(hex(0x8a5a34),hex(0x9c8444),v):mix(hex(0x6c6f40),hex(0x8a6a48),v); c*=.76+.42*fbm(p*10.); h+=.05*(1.-tr); c=mix(c,hex(0x8d9488),.4*ss(.5,.65,vn(p*12.))); c=mix(c,hex(0x3a3e30),tr*.8); if(v>.80&&e>.05){ c=hex(0x274650); wet=1.; h-=.05; } else if(tr>.6&&vn(p*3.+s)>.5){ c=hex(0x2c4850); wet=.8; h-=.015; } float sn=ss(.64,.72,fbm(p*1.4+s+4.)); c=mix(c,hex(0xdde3e6),sn*.85*(1.-wet));`},
{key:'new_badlands',base:1,code:O+`
 float a=ridge(p*1.05+s), b=ridge(p*2.4+s+3.); float H1=ss(0.,.5,D)*(.75*pow(a,1.2)+.20*b*a+.06); h+=H1; float y=H1*(k==0?11.:15.)+.5*fbm(p*1.5); float i=floor(y), v=h1(vec2(i,s)); c=k==0?(v<.3?hex(0xd8bf98):v<.55?hex(0xb05c3e):v<.8?hex(0xc98a5e):hex(0x7d4436)):(v<.35?hex(0xd9cfb6):v<.6?hex(0x8f8a94):v<.85?hex(0xb59a80):hex(0x6d6470)); c=mix(c,c*.8,ss(.75,.95,fract(y))); c*=.86+.26*fbm(p*12.); c=mix(c,hex(0xc9ae84),ss(.10,.03,H1)*.8);`},
{key:'new_karst',code:O+`
 h+=.06*fbm(p+s); vec2 id,l; float e=plots(p,vec2(.34,.22),.8,s,id,l); c=mix(hex(0x5f7a34),hex(0x93984a),h1(id)); c=mix(c,hex(0x45592c),ss(.02,.006,e)); if(h1(id+3.)>.72){ c=hex(0x4b6a62); wet=.7; } float m=0.; vec2 n=floor(p/.62); float bst=0.; for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ vec2 g=n+vec2(i,j); if(h1(g+s)>(k==0?.50:.72)) continue; vec2 d=p-(g+.5+.6*(h2(g+s)-.5))*.62; float R=.14+.15*h1(g+s+2.); float r=length(d)/R+.35*(fb3(p*6.)-.5); float q=ss(1.,.45,r)*(R*(k==0?4.6:2.6)); if(q>m){ m=q; bst=ss(1.,.45,r); } } if(m>.02){ wet=0.; h+=m; c=mix(hex(0xa8a498),hex(0x77736a),vn(vec2(h*26.,p.x*5.))); if(bst>.80){ c=mix(hex(0x1d3016),hex(0x55732f),vn(p*24.)); h+=.07*vn(p*20.); } else c=mix(c,hex(0x4a6330),.5*step(.6,vn(p*13.))); }`},
{key:'new_delta',code:O+`
 h=mix(h,.08,.9); vec2 q=rot(k==0?-.3:.5)*p; float g=abs(fbm(q*vec2(.9,.7)+s)-.5), g2=abs(fbm(p*2.2+s+7.)-.5); float w=max(ss(.055,.042,g),ss(.020,.013,g2)); c=hex(0x8a7a58)*(.8+.3*fbm(p*8.)); float fr=ss(.04,.09,g)*(1.-w); wood(p,.97*fr,.058,0.,hex(0x16261a),mix(hex(0x3a6038),hex(0x6b843e),fb3(p*1.5+s)),s,h,c); if(w>.5){ h=.05; c=k==0?hex(0x3c5c50):hex(0x2c5c60); wet=1.; }`},
{key:'new_springs',base:4,code:O+`
 float n=fbm(p*.8+s); h+=.25*n; c=mix(hex(0x8c8272),hex(0xb8ab94),fbm(p*2.5+s))*(.85+.25*vn(p*30.)); float bd=9.; float cell=1.2; vec2 nn=floor(p/cell); for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ vec2 g=nn+vec2(i,j); if(h1(g+s)>.72) continue; vec2 d=p-(g+.5+.5*(h2(g+s)-.5))*cell; float R=.16+.22*h1(g+s+1.); bd=min(bd,length(d)/R+.5*(fb3(p*3.5)-.5)); } float rn=ss(2.4,1.,bd); c=mix(c,hex(0x9a5a2c),ss(1.9,1.35,bd)*.75*(.6+.5*vn(p*7.))); c=mix(c,hex(0xd8a83c),ss(1.42,1.15,bd)*.85); c=mix(c,hex(0xe9e2c4),ss(1.16,1.04,bd)); h=mix(h,.16+.05*terr(ss(2.2,1.,bd),5.,.2),rn); if(bd<1.){ c=mix(hex(0x1c5f9a),hex(0x5cc3b8),ss(.35,.95,bd)); if(k==1) c=mix(hex(0x2a7d70),hex(0xa8c86a),ss(.35,.95,bd)); wet=.6; h=.19; } wood(p,.22*ss(2.6,3.2,bd),.055,1.,hex(0x1c2a1c),hex(0x50643a),s,h,c);`},
{key:'new_oasis',base:1,code:O+`
 float lk=length((o-vec2(.05,.05))*vec2(1.,1.4))+.35*(fbm(p*1.6+s)-.5); float R=k==0?.50:.72; vec2 q=rot(.5)*p; float w=q.y*1.9+.8*fbm(q*vec2(.5,1.)+s); float x=fract(w), a=x<.7?x/.7:(1.-x)/.3; float du=ss(R+.55,R+1.2,lk); h=mix(h,.12,.7)+.24*a*du; c=mix(hex(0xb08654),hex(0xdcb679),a); float gr=ss(R+.75,R+.25,lk); c=mix(c,mix(hex(0x5f7432),hex(0x8a8f45),vn(p*7.)),gr); if(gr>.5&&lk>R+.22){ vec2 id,l; float e=plots(o,vec2(.26,.2),.3,s,id,l); if(h1(id)>.35){ c=mix(hex(0x55722e),hex(0xa39a4a),h1(id+2.))*(.8+.25*sin(l.x*160.)); c=mix(c,hex(0x9a8058),ss(.02,.008,e)); } } wood(p,.75*ss(R+.42,R+.25,lk)*step(R+.03,lk),.062,0.,hex(0x1f3315),hex(0x5f8234),s,h,c); if(lk<R){ h=.07; c=mix(hex(0x3f9a94),hex(0x175a72),ss(R,R-.3,lk)); wet=.9; }`},
{key:'new_terraces',code:O+`
 float f=ss(0.,1.,D)*(.45+.75*fbm(p*.8+s)); float N=k==0?13.:9.; float x=f*N, st=fract(x), i=floor(x); h+=1.05*(i+ss(.80,.97,st))/N; float v=h1(vec2(i,floor(atan(o.y,o.x)*3.+i)+s)); c=k==0?mix(hex(0x5f8038),hex(0x9aa548),v):mix(hex(0x8a7c48),hex(0x6b7a3a),v); c*=.88+.18*vn(p*30.); c=mix(c,hex(0x7a6a4c),ss(.78,.86,st)); if(k==0&&v>.62&&st<.78&&f>.16){ c=hex(0x5f8478); wet=.75; } if(k==1&&st<.75){ vec2 id; float r,t=scat(p,.10,.9,.028,.036,s,id,r); if(t>0.){ h+=t*r*1.6; c=mix(hex(0x2a3a1c),hex(0x71863a),t); } }`},
{key:'new_burnt',code:O+`
 float n=fbm(p*.6+s); h+=.35*n; c=mix(hex(0x2b2624),hex(0x5a4c40),fbm(p*2.5+s)); c*=.8+.4*vn(p*34.); float re=k==0?.12:.75; float g=ss(.62-re*.3,.72-re*.3,fbm(p*1.8+s+3.)); c=mix(c,hex(0x7c8c3e),g*.8); c=mix(c,hex(0xb05a86),g*step(.72,vn(p*40.))*.7); vec2 id; float r,t=scat(p,.115,.8,.010,.017,s,id,r); if(t>0.){ h+=.13+.12*h1(id); c=mix(hex(0x1c1817),hex(0x6f6a66),h1(id+1.)); } wood(p,re*.35*g,.05,0.,hex(0x2c3a1a),hex(0x7c9040),s,h,c); if(k==0){ float sv=ss(.66,.70,fbm(p*1.2+s+20.)); wood(p,.95*sv,.085,0.,hex(0x16240f),hex(0x4a6a2a),s,h,c); }`},
];
