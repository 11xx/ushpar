layout(location=0) out vec4 frag;
#define size params[0].xy
#define unitPx params[0].z
#define clockTime params[0].w
#define state params[1]
#ifdef GW_SINGLE_STYLE
#define experience float(GW_SINGLE_STYLE)
#else
#define experience state.w
#endif
#define field params[2]
#define rule params[3]
#define playBox params[5]
#define lineY params[8].x
#define lens params[18]
const vec3 copper=vec3(1.,.195,.010);
const vec3 ice=vec3(.010,.625,.955);
const vec3 pearl=vec3(1.,.935,.845);
float sat(float v){return clamp(v,0.,1.);}
float sq(float v){return v*v;}
float bell(float v){return exp2(-v*v);}
float peak(float v){return 1./(1.+v*v);}
float pow5(float v){return v*v*v*v*v;}
vec3 colorAt(float x) {
    float t=smoothstep(-.036,.063,(x-lens.x)/size.x);
    vec3 base=mix(copper,ice,t);
    if(params[137].z==0.)return base;
    vec3 lamp=mix(params[122].rgb,params[123].rgb,t);
    vec3 pal=max(vec3(0.),mix(vec3(dot(lamp,vec3(.2126,.7152,.0722))),lamp,max(.95,params[123].w)))*params[122].w;
    // Anchor the Glasswave molten-amber <-> icy-cyan optical identity while letting the cover palette nudge it.
    return mix(base,pal,.18);
}
vec3 softbox(vec3 R,float x){
    vec3 lamp=colorAt(x);
    if(params[137].z>0.){
        float a=params[124].x;
        R.xy=mat2(cos(a),sin(a),-sin(a),cos(a))*R.xy;
        R.y+=.32*(params[124].y-.663225);
        R.xy*=1.25-.25*params[124].z;
    }
    float key=bell((R.y+.81)*18.)*(.18+.82*bell(R.x*1.9));
    float strip=bell((R.x+.75)*34.)*bell((R.y+.33)*3.);
    float kick=bell((R.y-.63)*37.)*bell((R.x-.4)*2.);
    return lamp*(.065+.9*bell((R.x-.8)*6.)+.43*bell((R.y+.29)*15.))+
           pearl*(key*5.+strip*9.+kick*3.);
}
float roundBox(vec2 p, vec2 b,float r){
    vec2 d=abs(p)-b+r;
    return min(max(d.x,d.y),0.)+length(max(d,0.))-r;
}
vec3 ink(vec2 p){
    vec2 q=p/size;
    float t=clockTime;
    float a=q.y+.09*sin(8.*q.x+t*.4)+.048*sin(15.*q.x-4.*q.y-.6*t);
    float b=abs(sin(8.*a+.8*sin(6.*q.x-15.*q.y+t*.2)));
    float c=sin(12.*q.x+11.*q.y+t*.13);
    float hem = .42*peak(24.*b)+.54*peak(4.2*b)+.26*peak(7.*(c+.8));
    float corners=.22+.78*sat(sq(2.*q.x-1.)+sq(2.*q.y-1.));
    vec3 tint=mix(vec3(.00035,.0012,.0019),vec3(.025,.053,.077),corners*hem*hem);
    return tint*(.42+.58*sq(c))+.00024*colorAt(p.x);
}

vec3 printAt(int i,vec2 uv){
    vec2 corner=vec2(i%3,i/3);
    vec3 c=textureLod(albums,(corner+clamp(uv,vec2(.0014),vec2(.9986)))/vec2(3.,2.),0.).rgb;
    return c*c;
}
bool envAuthored(){return params[165].w>=.5;}
int envMask(){return envAuthored()?clamp(int(floor(params[174].w+.5)),0,31):0;}
bool envHas(int bit){return (envMask()&bit)!=0;}
vec3 envLightDir(){
    vec3 raw=params[165].xyz;
    float l=length(raw);
    return l>1e-4?raw/l:normalize(vec3(-.495,-.613,.616));
}
vec3 envLightColor(){return clamp(params[166].rgb,vec3(0.),vec3(2.));}
float envHighlightGain(){return clamp(params[166].w,0.,2.);}
float envSurfaceMode(){return clamp(params[169].x,0.,1.);}
float envWaterlinePx(float x){
    float baseY=clamp(params[169].y,.05,.95)*size.y;
    float sm=envSurfaceMode();
    if(sm<=1e-4)return baseY;
    float level=clamp(params[64].x,0.,2.);
    float invW=1./max(1.,size.x);
    float wv=(.0055*sin(x*16.*invW+clockTime*1.4)+
              .0032*sin(x*31.*invW-clockTime*2.1+1.1)+
              .0016*cos(x*57.*invW+clockTime*2.8))*size.y*sm*level;
    return baseY+wv;
}
float causticBandMask(float yNorm,float cMin,float cMax){
    if(cMax<=cMin+1e-4||yNorm<=cMin||yNorm>=cMax)return 0.;
    float edge=min(.035,.22*(cMax-cMin));
    return smoothstep(cMin,cMin+edge,yNorm)*(1.-smoothstep(cMax-edge,cMax,yNorm));
}
float focusT(){return clamp(params[175].x,0.,1.);}
bool focusActive(){return params[175].x>1e-4;}
bool focusAbstract(){return params[175].w>=.5||params[168].w<.5;}
float focusCurveZ(float f){
    float zMid=.5*(params[178].x+params[178].y);
    float zAmp=.5*(params[178].x-params[178].y);
    return zMid+zAmp*sin(6.2831853*params[177].w*f+params[179].z);
}
float focusCurveSX(float f){
    float ft=focusT();
    float flatX=f*size.x;
    if(ft<=1e-4)return flatX;
    float cx=.5*size.x;
    float focal=max(1.,params[178].z);
    float wx=mix(params[177].x,params[177].y,f);
    float wz=focusCurveZ(f);
    float k=focal/max(1.,focal-wz);
    return mix(flatX,cx+k*(wx-cx),ft);
}
float focusScreenXToF(float px,out float pitchRatio){
    if(!focusActive()){
        pitchRatio=1.;
        return clamp(px/max(1.,size.x),0.,1.);
    }
    float lo=0.,hi=1.;
    for(int it=0;it<10;it++){
        float mid=.5*(lo+hi);
        if(focusCurveSX(mid)<=px)lo=mid;
        else hi=mid;
    }
    float xLo=focusCurveSX(lo),xHi=focusCurveSX(hi);
    float f=clamp(lo+(hi-lo)*clamp((px-xLo)/max(1e-4,xHi-xLo),0.,1.),0.,1.);
    float fa=max(0.,f-.002),fb=min(1.,f+.002);
    float df=max(1e-5,fb-fa);
    pitchRatio=clamp(((focusCurveSX(fb)-focusCurveSX(fa))/df)/max(1.,size.x),.35,2.);
    return f;
}
float focusBankZ(int bank,float f){
    float ft=focusT();
    float zBase=focusCurveZ(f);
    float twist=26.*sin(6.2831853*params[177].w*f+float(bank)*1.15);
    return zBase+ft*((1.-float(bank))*22.+twist);
}
vec3 focusAbstractSky(vec2 uv){
    vec3 pDusk=dot(params[129].rgb,vec3(1.))>1e-4?max(vec3(0.),params[129].rgb):vec3(.018,.026,.048);
    vec3 pWarm=dot(params[130].rgb,vec3(1.))>1e-4?max(vec3(0.),params[130].rgb):vec3(.86,.34,.10);
    vec3 pCool=dot(params[131].rgb,vec3(1.))>1e-4?max(vec3(0.),params[131].rgb):vec3(.09,.38,.62);
    vec3 pGlint=dot(params[132].rgb,vec3(1.))>1e-4?max(vec3(0.),params[132].rgb):vec3(.98,.88,.74);
    float horizonY=clamp(params[168].x,.18,.55);
    float focalU=clamp(params[176].x,0.,1.);
    float focalV=clamp(params[176].y,0.,1.);
    float chromaSat=clamp(params[176].w,0.,1.);
    float skyT=clamp(uv.y/max(.08,horizonY),0.,1.25);
    float cloud=.5+.32*sin(uv.x*7.5+clockTime*.18+1.4*sin(uv.y*9.-clockTime*.1))
                  +.18*cos(uv.x*13.-uv.y*11.+clockTime*.12);
    float sideGrad=smoothstep(-.45,.45,uv.x-focalU);
    vec3 midHue=mix(pCool,pWarm,.35+.45*sideGrad);
    vec3 sky=mix(pDusk*.022,mix(pDusk*.09,midHue*.068,smoothstep(.25,1.,skyT)),smoothstep(.05,.96,skyT));
    float hMist=bell((uv.y-horizonY)*8.5);
    sky+=mix(pCool,pWarm,.50)*hMist*(.048+.036*cloud);
    float aspect=size.x/max(1.,size.y);
    vec2 fPos=vec2(mix(.5,focalU,.65),horizonY*mix(.38,.72,focalV));
    vec2 fd=(uv-fPos)*vec2(aspect,1.);
    float fGlow=bell(length(fd)*2.5)*.085+bell(length(fd)*5.4)*.075;
    sky+=mix(pGlint,pWarm,.30)*fGlow*(.60+.40*cloud);
    float luma=dot(sky,vec3(.2126,.7152,.0722));
    sky=mix(vec3(luma),sky,mix(.06,1.,chromaSat));
    float cornerVig=1.-.82*smoothstep(.32,1.02,length((uv-vec2(.5,horizonY*.88))*vec2(1.08,1.40)));
    return max(vec3(0.),sky*max(.04,cornerVig));
}
vec2 focusArtEnvUV(vec2 uv,float horizonY){
    // Exact 1:1 square aspect preservation! artEnv holds the square cover in u=[0.25..0.75] (width=0.5).
    // Map screen horizontal offset in pixels relative to the cover height so circles & portraits never squash!
    float skyH=max(16.,horizonY*size.y);
    float coverPx=skyH*1.16;
    float dxCover=(uv.x-.5)*size.x/coverPx;
    // Inside [-0.5..0.5]: 1:1 unstretched square cover -> artEnv u in [0.25..0.75].
    // Beyond [-0.5..0.5]: smoothly compress into the atmospheric wings [0.0..0.25] & [0.75..1.0].
    float sgn=dxCover<0.?-1.:1.;
    float adx=abs(dxCover);
    float mapped=adx<=.5?adx:(.5+.5*tanh((adx-.5)*.92));
    float envU=clamp(.5+sgn*mapped*.5,.003,.997);
    float envV=clamp((uv.y*size.y+(coverPx-skyH)*.45)/coverPx,.003,.997);
    return vec2(envU,envV);
}
vec3 focusArtworkSky(vec2 uv){
    vec3 atm=focusAbstractSky(uv);
    if(focusAbstract()||!envHas(2))return atm;
    float horizonY=clamp(params[168].x,.18,.55);
    float brightKey=clamp(params[184].w,0.,1.);
    float envExp=(params[183].w>1e-4?clamp(params[183].w,.25,2.):1.)*mix(1.12,.78,brightKey);
    vec2 skyUV=focusArtEnvUV(uv,horizonY);
    vec4 baked=textureLod(artEnv,skyUV,0.);
    vec3 sky=baked.rgb;
    if(baked.a<=1e-6&&dot(sky,vec3(1.))<=1e-6){
        float skyH=max(16.,horizonY*size.y);
        float coverPx=skyH*1.16;
        float au=(uv.x-.5)*size.x/coverPx+.5;
        float av=(uv.y*size.y+(coverPx-skyH)*.45)/coverPx;
        sky=printAt(0,clamp(vec2(au,av),vec2(.015),vec2(.985)));
        float wing=smoothstep(.42,.88,abs(au-.5));
        sky=mix(sky,atm*.65,wing);
    }
    // Smooth dark gallery fade in far outer horizontal sky corners so waveform crests pop cleanly.
    float outerVig=1.-.85*smoothstep(.24,.52,abs(uv.x-.5));
    float topSoft=smoothstep(0.,.09,uv.y);
    sky*=envExp*mix(.38,1.,outerVig)*mix(.30,1.,topSoft);
    // Feather bottom 6% gently into deep atmospheric horizon mist so non-sunset covers melt into the ocean!
    float horFeather=smoothstep(horizonY,horizonY-.045,uv.y);
    vec3 hTone=textureLod(artEnv,vec2(skyUV.x,.92),2.8).rgb*envExp;
    sky=mix(hTone*.62,sky,mix(.58,1.,horFeather));
    float hGlow=bell((uv.y-horizonY)*22.);
    sky+=hTone*hGlow*.16;
    return max(vec3(0.),sky);
}
vec3 focusBackdrop(vec2 p,vec3 baseInk){
    float ft=focusT();
    if(ft<=1e-4)return baseInk;
    vec2 uv=p/max(vec2(1.),size);
    float horizonY=clamp(params[168].x,.18,.55);
    vec3 skyCol=focusArtworkSky(uv);
    // NO fake second water strip below horizonY! Below horizonY the single unified Solstice
    // ocean plane in reflectedFloor() takes over smoothly from horizonY all the way to bottom.
    float belowHor=smoothstep(-.003,.005,uv.y-horizonY);
    vec3 deepObs=vec3(.0009,.0022,.0042);
    vec3 col=mix(skyCol,deepObs,belowHor);
    return mix(baseInk,col,ft);
}
vec3 envSample(vec3 dir,vec2 anchorUV){
    float dLen=length(dir);
    vec3 d=dLen>1e-5?dir/dLen:vec3(0.,0.,-1.);
    float envAngle=clamp(params[168].y,-3.14159265,3.14159265);
    float ca=cos(envAngle),sa=sin(envAngle);
    vec2 dxy=vec2(d.x*ca-d.y*sa,d.x*sa+d.y*ca);
    float horizonY=clamp(params[168].x,0.,1.);
    float parallax=clamp(params[167].w,0.,1.);
    float brightKey=clamp(params[184].w,0.,1.);
    float envExp=(params[183].w>1e-4?clamp(params[183].w,.25,2.):1.)*mix(1.06,.76,brightKey);
    if(focusActive()){
        float ft=focusT();
        float uBaseF=mix(.5,anchorUV.x,.26+.55*parallax);
        float vBaseF=mix(.65,clamp(anchorUV.y/max(.12,horizonY),0.,1.),.18*parallax);
        vec2 fEnvUV=clamp(vec2(uBaseF+dxy.x*.48,vBaseF+dxy.y*.42),vec2(.004),vec2(.996));
        float lod=mix(0.4,2.2,clamp(params[168].z,0.,1.));
        vec4 baked=textureLod(artEnv,fEnvUV,lod);
        vec3 fEnv=(!focusAbstract()&&envHas(2)&&(baked.a>1e-6||dot(baked.rgb,vec3(1.))>1e-6))
            ?baked.rgb*envExp
            :focusAbstractSky(vec2(fEnvUV.x,fEnvUV.y*horizonY));
        if(ft>=.999)return fEnv;
        vec2 envUV=clamp(vec2(mix(.5,anchorUV.x,.35+.65*parallax)+dxy.x*.42,
                              mix(horizonY,anchorUV.y,.30+.55*parallax)+dxy.y*.42),vec2(.004),vec2(.996));
        vec3 legEnv=(envHas(2)&&params[168].w>.5)?textureLod(artEnv,envUV,1.5).rgb*envExp:focusAbstractSky(envUV);
        return mix(legEnv,fEnv,ft);
    }
    float uBase=mix(.5,anchorUV.x,.35+.65*parallax);
    float vBase=mix(horizonY,anchorUV.y,.30+.55*parallax);
    vec2 envUV=clamp(vec2(uBase+dxy.x*.42,vBase+dxy.y*.42),vec2(.004),vec2(.996));
    if(envHas(2)&&params[168].w>.5){
        float lod=clamp(params[168].z,0.,1.)*2.6;
        vec4 baked=textureLod(artEnv,envUV,lod);
        if(baked.a>1e-6||dot(baked.rgb,vec3(1.))>1e-6)return baked.rgb*envExp;
        vec2 crop0=clamp(params[167].xy,vec2(0.),vec2(1.));
        float cropScale=clamp(params[167].z,.1,1.);
        return printAt(0,clamp(crop0+envUV*cropScale,vec2(.002),vec2(.998)));
    }
    vec3 pDusk=dot(params[129].rgb,vec3(1.))>1e-4?max(vec3(0.),params[129].rgb):vec3(.018,.026,.048);
    vec3 pWarm=dot(params[130].rgb,vec3(1.))>1e-4?max(vec3(0.),params[130].rgb):vec3(.86,.34,.10);
    vec3 pCool=dot(params[131].rgb,vec3(1.))>1e-4?max(vec3(0.),params[131].rgb):vec3(.09,.38,.62);
    vec3 pGlint=dot(params[132].rgb,vec3(1.))>1e-4?max(vec3(0.),params[132].rgb):vec3(.98,.88,.74);
    float elev=clamp(1.-envUV.y,0.,1.);
    float horizBand=bell((envUV.y-horizonY)*4.5);
    float sideT=smoothstep(.15,.85,envUV.x);
    vec3 dome=mix(pDusk*.35,mix(pCool,pWarm,sideT)*.42,smoothstep(0.,.75,1.-elev));
    dome+=mix(pCool,pWarm,.55)*horizBand*.28;
    if(envHas(1)){
        vec3 L=envLightDir();
        vec3 dAlign=normalize(vec3(d.x,d.y,abs(d.z)));
        vec3 lAlign=normalize(vec3(L.x,L.y,abs(L.z)));
        float sunDot=max(0.,dot(dAlign,lAlign));
        dome+=pGlint*(.08*pow(sunDot,4.)+.22*pow(sunDot,20.))*envHighlightGain();
    }
    return dome;
}

#include "aurora.glsl"
#include "fins.glsl"
void lensTraceRay(vec2 q,vec3 N,float eta,float eeRatio,out vec2 nearImg,out vec3 farRay){
    vec3 I=vec3(0.,0.,-1.);
    vec3 T1=refract(I,N,1./eta);
    if(dot(T1,T1)<1e-6)T1=I;
    vec3 exitN=normalize(N-2.*dot(N,T1)*T1);
    vec3 T2=refract(T1,-exitN,eta);
    if(dot(T2,T2)<1e-6)T2=T1;
    vec3 rayOut=normalize(mix(T1,T2,eeRatio));
    float r=length(q);
    vec2 img=exitN.xy+rayOut.xy*((1.02+exitN.z)/max(.42,-rayOut.z));
    nearImg=mix(img,q*(.52-.08*r*r),smoothstep(.40,.96,r));
    farRay=rayOut;
}
// Trace through both boundaries of a solid sphere. The virtual sheet sits close
// behind the rear surface. The same transformed fin field is used on both sides.
vec3 lensShade(vec2 p,vec3 bg){
    float radius=max(.1,lens.z);
    vec2 q=(p-lens.xy)/radius;
    float r=length(q);
    if(r>=1.01)return bg;
    // Measure local waveform envelope around lens.x so spherical magnification ALWAYS centers and
    // fills ~74% of the crystal core boldly with glowing magnified fins in Listen, Focus, and Dock!
    float prL;
    float uLens=focusActive()?focusScreenXToF(lens.x,prL):clamp(lens.x/max(1.,size.x),0.,1.);
    int jLens=clamp(int(uLens*189.),0,189);
    float finCtrY=0.,finAmp=0.;
    for(int dj=-2;dj<=2;dj++){
        int jj=clamp(jLens+dj,0,189);
        vec4 f0=finAt(0,jj),f1=finAt(1,jj);
        finCtrY+=(f0.x+f1.x)*.1;
        finAmp=max(finAmp,max(f0.y,f1.y));
    }
    vec2 magOrig=vec2(lens.x,finCtrY);
    float magScaleY=clamp(finAmp/max(1.,radius*1.12),.18,.34);
    float barrel=1.-.16*r*r;
    vec2 sphereImg=vec2(q.x*(.42-.08*r*r),q.y*magScaleY*barrel);
    if(envAuthored()){
        vec2 focalOff=clamp(params[174].xy,vec2(-.5),vec2(.5));
        vec2 qf=clamp(q-focalOff*(1.-.35*r*r),vec2(-.98),vec2(.98));
        float rf2=min(.995,dot(qf,qf));
        float nz=sqrt(max(.005,1.-rf2));
        float fold=1.+.12*smoothstep(.65,.98,r);
        vec3 N=normalize(vec3(qf*fold,nz));
        vec3 I=vec3(0.,0.,-1.),V=vec3(0.,0.,1.);
        float ior=clamp(params[172].x,1.,1.8);
        float disp=clamp(params[172].y,0.,2.);
        float envReflG=clamp(params[172].w,0.,2.);
        vec3 tintCol=clamp(params[173].rgb,vec3(0.),vec3(2.));
        float transmitG=clamp(params[173].w,0.,2.);
        float held=lens.w*params[67].y;
        vec2 tilt=clamp((params[66].xy-lens.xy)/radius,vec2(-1.),vec2(1.));
        float hover=params[66].z==12.?params[67].x*bell(length(tilt)*1.32):0.;
        float magGain=min(1.18,params[65].w*(.82+.10*held));
        vec2 lensUV=lens.xy/max(vec2(1.),size);
        // Crystal-clear dark optical interior with vivid inverted cover jewel tucked only in lower meniscus!
        float lowerPocket=smoothstep(.56,.92,q.y)*bell(q.x*2.2);
        float envMix=mix(0.,mix(0.,.82,lowerPocket),focusT());
        float envGain=mix(.20,mix(.12,1.65,lowerPocket),focusT());
        vec3 refracted;
        if(envHas(16)){
            vec2 ptG=magOrig+radius*mix(q,sphereImg,magGain);
            float covShift=(lensUV.x-.5)*.45;
            vec2 covPocketUV=clamp(vec2(.5-q.x*.62+covShift,.86-max(0.,q.y-.48)*1.45),vec2(.06),vec2(.94));
            vec3 envG=(!focusAbstract()&&envHas(2))?printAt(0,covPocketUV):envSample(vec3(q.x*.35,-q.y*.35,-.85),lensUV);
            vec3 deepInterior=vec3(.0015,.004,.008)+ink(ptG)*.22;
            vec3 behindG=mix(deepInterior,envG*envGain,envMix);
            vec3 baseG=finsAtUnclipped(ptG,behindG);
            if(disp>1e-3){
                float dS=disp*.028;
                vec2 ptR=magOrig+radius*mix(q,sphereImg*(1.-dS),magGain);
                vec2 ptB=magOrig+radius*mix(q,sphereImg*(1.+dS),magGain);
                vec3 baseR=finsAtUnclipped(ptR,mix(deepInterior,envG*envGain,envMix));
                vec3 baseB=finsAtUnclipped(ptB,mix(deepInterior,envG*envGain,envMix));
                refracted=vec3(baseR.r,baseG.g,baseB.b);
            }else{
                refracted=baseG;
            }
        }else{
            vec3 env0=envSample(vec3(0.,0.,-1.),lensUV);
            refracted=finsAtUnclipped(p,mix(vec3(.002,.005,.010),env0*.14,.08));
        }
        float r0=sq((ior-1.)/(ior+1.));
        float F=r0+(1.-r0)*pow5(1.-nz);
        float rimF=pow5(1.-nz);
        vec3 transmitted=refracted*(1.-F*.75)*tintCol*transmitG*vec3(1.34,1.22,1.18);
        vec3 reflectedEnv=vec3(0.);
        vec3 specHi=vec3(0.);
        if(envHas(1)){
            vec3 R=reflect(I,N);
            vec3 envDirR=normalize(vec3(R.x+tilt.x*(.08*hover+.14*held),R.y+tilt.y*(.08*hover+.14*held),-max(.18,abs(R.z))));
            // Strictly rim-only Fresnel reflection so center of crystal sphere stays razor-clear dark glass!
            reflectedEnv=envSample(envDirR,lensUV)*envReflG*.36;
            // Track authored light direction while clamping elevation off-center to upper glass rim (no center white dot!).
            vec3 L=envLightDir();
            vec3 Lrim=normalize(vec3(L.x,min(L.y,-.58),max(.32,L.z)));
            vec3 H=normalize(Lrim+V);
            float ndh=max(0.,dot(N,H));
            float hiG=envHighlightGain();
            float sp=(pow(ndh,96.)*1.05+pow(ndh,28.)*.12)*hiG*smoothstep(.35,.90,r);
            float rimCatch=peak((r-.968)*82.)*smoothstep(-.10,.85,dot(q,Lrim.xy))*hiG*.65;
            specHi=mix(pearl,envLightColor(),.35)*(sp+rimCatch);
        }
        float domeArc=bell((q.y+.86-.46*q.x*q.x)*36.)*bell((q.x+.08)*1.85);
        float ring=peak((r-.968)*96.);
        float halo=peak((r-.865)*24.);
        vec3 rimCol=mix(copper,ice,sat(.46+.48*q.x));
        float upperDome=.45+.55*smoothstep(.25,-.85,q.y);
        vec3 glass=transmitted+reflectedEnv*(rimF*.85)*upperDome+specHi+pearl*domeArc*.44;
        glass+=rimCol*(.56*ring+.018*halo);
        glass+=pearl*(hover+.8*held)*ring*bell(2.8*length(q-tilt));
        glass*=.84+.16*smoothstep(.70,.86,r)+.20*bell(r*.92);
        glass+=pearl*peak((r-.994)*132.)*(.18+.36*abs(q.y));
        float a=smoothstep(-1.,1.,(1.-r)*radius);
        return mix(bg,glass,a);
    }
    vec3 n=vec3(q,sqrt(max(0.,1.-dot(q,q))));
    vec3 I=vec3(0,0,-1);
    float held=lens.w*params[67].y;
    vec2 tilt=clamp((params[66].xy-lens.xy)/radius,vec2(-1.),vec2(1.));
    float hover=params[66].z==12.?params[67].x*bell(length(tilt)*1.32):0.;
    float magGainLeg=min(1.18,params[65].w*(.82+.10*held));
    vec2 samplePt=magOrig+radius*mix(q,sphereImg,magGainLeg);
    vec2 ptR=magOrig+radius*mix(q,sphereImg*.976,magGainLeg);
    vec2 ptB=magOrig+radius*mix(q,sphereImg*1.024,magGainLeg);
    vec3 deepBg=vec3(.0012,.0035,.007)+ink(samplePt)*.24;
    vec3 baseG=finsAtUnclipped(samplePt,deepBg);
    vec3 baseR=finsAtUnclipped(ptR,deepBg);
    vec3 baseB=finsAtUnclipped(ptB,deepBg);
    vec3 base=vec3(baseR.r,baseG.g,baseB.b);
    float F=.047+.953*pow5(1.-n.z);
    float rimF=pow5(1.-n.z);
    float ring=peak((r-.966)*92.);
    float halo=peak((r-.852)*24.);
    vec3 rim=mix(copper,ice,.45+.45*q.x);
    vec3 R=reflect(I,n);
    vec3 highlight=softbox(R+vec3(tilt*(.11*hover+.18*held),0.),p.x);
    float soft=bell((q.y+.87-.48*q.x*q.x)*32.)*bell((q.x+.1)*1.87);
    vec3 glass=base*(1.-F*.72)*vec3(1.32,1.20,1.16)+highlight*(rimF*.82)+rim*(.54*ring+.014*halo)+pearl*soft*.38;
    glass+=rim*.26*bell((r-.924)*44.)*pow(abs(q.x),4.);
    glass+=vec3(1.32,.46,.04)*peak((q.x+.55)*50.)*bell((q.y+.67)*20.);
    glass*=.82+.18*smoothstep(.72,.84,r)+.24*bell(r*.93);
    glass+=pearl*peak((r-.954)*124.)*bell(3.*(q.x-.32));
    glass+=rim*.14*bell((q.y-.91)*9.)+pearl*bell((q.x-.55)*31.)*bell((q.y+.65)*20.);
    glass+=pearl*(hover+.8*held)*ring*bell(2.8*length(q-tilt));
    glass+=rim*held*halo*.35;
    glass+=pearl*peak((r-.997)*120.)*(.16+.36*abs(q.y));
    float a=smoothstep(-1.,1.,(1.-r)*radius);
    return mix(bg,glass,a);
}

// The two exposed interfaces of a dielectric sphere form a fold in the bundle
// of exiting rays. Sample its meridian in the incident light's coordinate frame.
// Each node stores a radius, flux coefficient, axial position and tangent.
float projectedFold(vec3 hit,vec3 L,float spread,int table){
    L=normalize(L);
    float h=dot(hit,L);
    float focus=params[table].z;
    float radial=length(cross(hit,L));
    if(h<.975||h>focus+.35||radial>.52)return 0.;
    float at=19.*sqrt(sat((focus-h)/(focus-.99)));
    int j=min(18,int(at));
    float t=at-float(j);
    vec4 a=params[table+j],b=params[table+j+1];
    float radius=mix(a.x,b.x,t*t*(3.-2.*t))+t*(1.-t)*((1.-t)*a.w-t*b.w);
    float flux=mix(a.y,b.y,t);
    float x=radius-radial;
    // Integrate the inverse square root over a finite luminous strip.
    float area=(sqrt(max(0.,x+spread))-sqrt(max(0.,x-spread)))/spread;
    float fold=flux*area/max(.028,radial);
    float core=bell(radial/max(.018,spread*2.))*peak(5.4*(focus-h))*7.4;
    return min(27.,L.y*(fold+core))*smoothstep(.975,1.,h)*(1.-smoothstep(focus+.04,focus+.35,h));
}
float poolFlux(vec2 ground,float phase,int table,float width){
    float rho=length(ground);
    if(rho>=2.4||rho<.24)return 0.;
    vec2 q=ground;
    float h=.038*sin(9.*q.x-4.*q.y+phase)+.048*sin(4.*q.x+4.*q.y-phase);
    h+=.015*cos(21.*q.x+9.*q.y-phase*.5);
    float angle=atan(q.y,q.x+.001);
    vec3 point=vec3(q.x,1.+h,q.y);
    // Integrate the visible arc of a radial strip source around the azimuth
    // of the receiver. The falloff accounts for flagging on the studio lights.
    float ca=0.;
    float tilt=1.12+.13*cos(3.*angle-.24*phase)+.071*sin(7.*angle+.4*phase);
    for(int j=-2;j<=2;j++){
        float z=angle+float(j)*.054;
        vec3 light=vec3(tilt*cos(z),1.,tilt*sin(z));
        ca+=projectedFold(point,light,width,table);
    }
    float a=sin(angle*4.+.55*sin(angle*11.)+.12*phase);
    float lamp=.05+.95*pow(abs(a),5.);
    return .008*ca*lamp;
}
#include "ocean_common.glsl"
#include "water.glsl"
#include "objects.glsl"

vec3 environmentAt(vec2 p){
    vec2 uv=p/size;
    vec3 c=ink(p);
    if(experience>2.5){
        c=auroraSky(p,c);
        float key=sat(.5+.5*(params[124].x/3.14159)+uv.x-.5);
        vec3 rig=mix(params[122].rgb,params[123].rgb,key);
        return c*(.87+.34*rig)*params[122].w;
    }
    if(experience==2.){
        float band=bell(2.8*(uv.y-.23+.25*(uv.x-.58)));
        vec3 warm=params[122].rgb;
        vec3 cold=params[123].rgb;
        vec2 halfCase=.5*params[4].zw;
        vec2 loc=p-params[4].xy-halfCase;
        float halo=bell(max(0.,roundBox(loc,halfCase,unitPx*23.))/(110.*unitPx));
        vec3 steel=mix(vec3(.0055,.006,.007),vec3(.021,.023,.026),band);
        float grain=fract(52.982*(fract(dot(p,vec2(.06711,.00584)))));
        steel*=.943+.114*grain+.021*sin(p.y*1.855);
        steel+=(.061*halo*warm+.021*band*cold)*params[122].w;
        steel+=.014*warm*bell((uv.x-.54)*6.)*bell((uv.y-.21)*4.);
        float vignette=1.-.34*sat(dot(uv-.5,uv-.5)*2.);
        steel*=vignette*(1.-.57*smoothstep(.64,.88,uv.y));
        return steel;
    }
    if(experience<.5){
        if(focusActive()){
            c=focusBackdrop(p,c);
        }else if(envAuthored()){
            float horizonY=clamp(params[168].x,0.,1.);
            vec3 bgDir=normalize(vec3((uv.x-.5)*1.15,(uv.y-horizonY)*1.15,-.9));
            vec3 envBg=envSample(bgDir,uv);
            float topMask=smoothstep(.15,.36,uv.y);
            float botMask=1.-smoothstep(.66,.80,uv.y);
            float horizFocus=.22+.78*bell((uv.y-horizonY)*3.4);
            float bgWeight=mix(.05,.36,envSurfaceMode())*topMask*botMask*horizFocus;
            c=mix(c,c*.42+envBg*.55,bgWeight);
        }
        c=reflectedFloor(p,c);
        c=finsAt(p,c);
    }else{
        vec3 a=printAt(0,vec2(.34,.30));
        vec3 b=printAt(0,vec2(.76,.49));
        vec3 d=printAt(0,vec2(.54,.68));
        vec2 q=(p-params[4].xy)/params[4].zw-.5;
        vec3 light=mix(mix(a,b,sat(.55+q.x*.54)),d,sat(q.y+.38));
        float edge=exp2(-1.5*dot(q,q));
        float shafts=bell(4.3*(uv.y+.4*uv.x-.3+.03*sin(5.*uv.x+clockTime)));
        c=c*.46+light*params[65].z*(.013+.21*edge+.047*shafts);
        c+=pearl*.005*shafts;
    }
    return c;
}
