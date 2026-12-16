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
const vec3 copper=vec3(1.,.246,.043);
const vec3 ice=vec3(.039,.574,.805);
const vec3 pearl=vec3(1.,.921,.818);
float sat(float v){return clamp(v,0.,1.);}
float sq(float v){return v*v;}
float bell(float v){return exp2(-v*v);}
float peak(float v){return 1./(1.+v*v);}
float pow5(float v){return v*v*v*v*v;}
vec3 colorAt(float x) {
    float t=smoothstep(-.036,.063,(x-lens.x)/size.x);
    if(params[137].z==0.)return mix(copper,ice,t);
    vec3 lamp=mix(params[122].rgb,params[123].rgb,t);
    return max(vec3(0.),mix(vec3(dot(lamp,vec3(.2126,.7152,.0722))),lamp,params[123].w))*params[122].w;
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
vec3 focusArtworkSky(vec2 uv){
    vec3 atm=focusAbstractSky(uv);
    if(focusAbstract()||!envHas(2))return atm;
    float horizonY=clamp(params[168].x,.18,.55);
    float focalU=clamp(params[176].x,0.,1.);
    float aspect=size.x/max(1.,size.y);
    float artCx=mix(.5,focalU,.22);
    float artH=max(.28,horizonY*1.24);
    float artW=clamp(artH/max(.45,aspect)*1.06,.28,.85);
    float au=(uv.x-artCx)/artW+.5;
    float av=(uv.y-(horizonY-.72*artH))/artH;
    vec2 coreUV=clamp(vec2(au,av),vec2(.015),vec2(.985));
    vec3 artCol=printAt(0,coreUV);
    float overX=max(0.,abs(au-.5)-.40);
    vec3 sky=artCol;
    if(overX>1e-4){
        vec3 e0=printAt(0,vec2(coreUV.x,clamp(av-.06,.015,.985)));
        vec3 e1=printAt(0,vec2(coreUV.x,clamp(av+.06,.015,.985)));
        vec3 edgeCol=(artCol+e0+e1)*(1./3.);
        float wingBlend=smoothstep(0.,.45,overX);
        float farAtten=1.-.52*smoothstep(.15,.95,overX);
        sky=mix(artCol,edgeCol*.62*farAtten+atm*.42,wingBlend);
    }
    float tFade=smoothstep(0.,.14,uv.y);
    float xFade=1.-.86*smoothstep(.36,.98,abs(uv.x-artCx)*2.);
    sky*=max(.04,tFade*xFade);
    float hSeam=bell((uv.y-horizonY)*18.);
    sky+=mix(atm,sky,.55)*hSeam*.10;
    return max(vec3(0.),sky);
}
vec3 focusBackdrop(vec2 p,vec3 baseInk){
    float ft=focusT();
    if(ft<=1e-4)return baseInk;
    vec2 uv=p/max(vec2(1.),size);
    float horizonY=clamp(params[168].x,.18,.55);
    float waterlineY=clamp(params[175].z,.28,.68);
    vec3 skyCol=focusArtworkSky(uv);
    float belowHor=smoothstep(-.004,.006,uv.y-horizonY);
    vec3 col=skyCol;
    if(belowHor>1e-4){
        float seaT=clamp((uv.y-horizonY)/max(.04,waterlineY-horizonY),0.,1.4);
        float rip=(.004+.012*seaT)*sin(uv.y*190./max(.12,seaT+.12)-clockTime*2.2+sin(uv.x*24.)*1.8);
        float ripX=(.002+.008*seaT)*cos(uv.y*140.+uv.x*32.+clockTime*1.6);
        vec2 refUV=vec2(clamp(uv.x+ripX,.01,.99),clamp(horizonY-(uv.y-horizonY)*.95+rip,.01,horizonY-.004));
        vec3 refCol=focusArtworkSky(refUV);
        float shimmer=.58+.42*sq(sin(uv.y*220.+clockTime*2.4+uv.x*11.));
        vec3 distantSea=mix(vec3(.0012,.0030,.0055),refCol*(.62+.42*shimmer),.82*(1.-.34*clamp(seaT,0.,1.)));
        col=mix(skyCol,distantSea,belowHor);
    }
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
    if(focusActive()){
        float ft=focusT();
        float uBaseF=mix(.5,anchorUV.x,.26+.55*parallax);
        float vBaseF=mix(horizonY*.58,anchorUV.y,.18*parallax);
        vec2 fSkyUV=clamp(vec2(uBaseF+dxy.x*.56,vBaseF+dxy.y*.42),vec2(.004),vec2(.996));
        vec3 fEnv=focusArtworkSky(fSkyUV);
        if(ft>=.999)return fEnv;
        float uBase=mix(.5,anchorUV.x,.35+.65*parallax);
        float vBase=mix(horizonY,anchorUV.y,.30+.55*parallax);
        vec2 envUV=vec2(uBase+dxy.x*.42,vBase+dxy.y*.42);
        vec3 legEnv;
        if(envHas(2)&&params[168].w>.5){
            vec2 crop0=clamp(params[167].xy,vec2(0.),vec2(1.));
            float cropScale=clamp(params[167].z,.1,1.);
            vec2 cuv=clamp(crop0+clamp(envUV,vec2(0.),vec2(1.))*cropScale,vec2(.002),vec2(.998));
            legEnv=printAt(0,cuv);
        }else{
            legEnv=focusAbstractSky(clamp(envUV,vec2(0.),vec2(1.)));
        }
        return mix(legEnv,fEnv,ft);
    }
    float uBase=mix(.5,anchorUV.x,.35+.65*parallax);
    float vBase=mix(horizonY,anchorUV.y,.30+.55*parallax);
    vec2 envUV=vec2(uBase+dxy.x*.42,vBase+dxy.y*.42);
    if(envHas(2)&&params[168].w>.5){
        vec2 crop0=clamp(params[167].xy,vec2(0.),vec2(1.));
        float cropScale=clamp(params[167].z,.1,1.);
        float envBlur=clamp(params[168].z,0.,1.);
        vec2 cuv=clamp(crop0+clamp(envUV,vec2(0.),vec2(1.))*cropScale,vec2(.002),vec2(.998));
        vec3 c0=printAt(0,cuv);
        float rBlur=envBlur*.028*cropScale;
        if(rBlur>1e-4){
            vec3 cAvg=.25*(
                printAt(0,clamp(cuv+vec2( rBlur, rBlur),vec2(.002),vec2(.998)))+
                printAt(0,clamp(cuv+vec2(-rBlur, rBlur),vec2(.002),vec2(.998)))+
                printAt(0,clamp(cuv+vec2( rBlur,-rBlur),vec2(.002),vec2(.998)))+
                printAt(0,clamp(cuv+vec2(-rBlur,-rBlur),vec2(.002),vec2(.998)))
            );
            c0=mix(c0,cAvg,envBlur);
        }
        return c0;
    }
    vec3 pDusk=dot(params[129].rgb,vec3(1.))>1e-4?max(vec3(0.),params[129].rgb):vec3(.018,.026,.048);
    vec3 pWarm=dot(params[130].rgb,vec3(1.))>1e-4?max(vec3(0.),params[130].rgb):vec3(.86,.34,.10);
    vec3 pCool=dot(params[131].rgb,vec3(1.))>1e-4?max(vec3(0.),params[131].rgb):vec3(.09,.38,.62);
    vec3 pGlint=dot(params[132].rgb,vec3(1.))>1e-4?max(vec3(0.),params[132].rgb):vec3(.98,.88,.74);
    vec2 uvc=clamp(envUV,vec2(0.),vec2(1.));
    float elev=clamp(1.-uvc.y,0.,1.);
    float horizBand=bell((uvc.y-horizonY)*4.5);
    float sideT=smoothstep(.15,.85,uvc.x);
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
        float eeRatio=clamp(params[172].z,0.,1.);
        float envReflG=clamp(params[172].w,0.,2.);
        vec3 tintCol=clamp(params[173].rgb,vec3(0.),vec3(2.));
        float transmitG=clamp(params[173].w,0.,2.);
        float parallax=clamp(params[167].w,0.,1.);
        float held=lens.w*params[67].y;
        vec2 tilt=clamp((params[66].xy-lens.xy)/radius,vec2(-1.),vec2(1.));
        float hover=params[66].z==12.?params[67].x*bell(length(tilt)*1.32):0.;
        float magGain=min(1.22,params[65].w*(.79+.105*held));
        vec2 lensUV=lens.xy/max(vec2(1.),size);
        float envMix=mix(.32+.42*parallax,.56,focusT());
        float envGain=mix(.62,.88,focusT());
        vec3 refracted;
        if(envHas(16)){
            vec2 imgG;vec3 farG;
            float etaG=clamp(ior,1.01,2.);
            lensTraceRay(q,N,etaG,eeRatio,imgG,farG);
            vec2 ptG=lens.xy+radius*mix(q,imgG,magGain);
            vec3 envG=envSample(normalize(vec3(farG.xy,-max(.15,abs(farG.z)))),lensUV);
            vec3 behindG=mix(ink(ptG),envG*envGain,envMix);
            vec3 baseG=finsAt(ptG,behindG);
            if(disp>1e-3){
                float dEta=disp*.065;
                vec2 imgR,imgB;vec3 farR,farB;
                lensTraceRay(q,N,clamp(ior-dEta,1.01,2.),eeRatio,imgR,farR);
                lensTraceRay(q,N,clamp(ior+dEta,1.01,2.),eeRatio,imgB,farB);
                vec2 ptR=lens.xy+radius*mix(q,imgR,magGain);
                vec2 ptB=lens.xy+radius*mix(q,imgB,magGain);
                vec3 envR=envSample(normalize(vec3(farR.xy,-max(.15,abs(farR.z)))),lensUV);
                vec3 envB=envSample(normalize(vec3(farB.xy,-max(.15,abs(farB.z)))),lensUV);
                vec3 baseR=finsAt(ptR,mix(ink(ptR),envR*envGain,envMix));
                vec3 baseB=finsAt(ptB,mix(ink(ptB),envB*envGain,envMix));
                refracted=vec3(baseR.r,baseG.g,baseB.b);
            }else{
                refracted=baseG;
            }
        }else{
            vec3 env0=envSample(vec3(0.,0.,-1.),lensUV);
            refracted=finsAt(p,mix(ink(p),env0*.52,.25+.30*parallax));
        }
        float r0=sq((ior-1.)/(ior+1.));
        float F=r0+(1.-r0)*pow5(1.-nz);
        vec3 transmitted=refracted*(1.-F)*tintCol*transmitG;
        vec3 reflectedEnv=vec3(0.);
        vec3 specHi=vec3(0.);
        if(envHas(1)){
            vec3 R=reflect(I,N);
            vec3 envDirR=normalize(vec3(R.x+tilt.x*(.08*hover+.14*held),R.y+tilt.y*(.08*hover+.14*held),-max(.15,abs(R.z))));
            reflectedEnv=envSample(envDirR,lensUV)*envReflG;
            vec3 L=envLightDir();
            vec3 H=normalize(L+V);
            float ndh=max(0.,dot(N,H));
            float hiG=envHighlightGain();
            float sp=(pow(ndh,mix(72.,112.,focusT()))*mix(1.25,.82,focusT())+pow(ndh,mix(16.,28.,focusT()))*mix(.22,.10,focusT()))*hiG;
            float rimCatch=peak((r-.96)*52.)*smoothstep(-.15,.85,dot(q,L.xy))*hiG*.45;
            specHi=envLightColor()*(sp+rimCatch);
        }
        float ring=peak((r-.966)*84.);
        float halo=peak((r-.855)*20.);
        vec3 rimCol=envHas(1)?mix(envLightColor(),colorAt(p.x),.5):colorAt(p.x);
        float upperDome=.65+.55*smoothstep(.25,-.85,q.y);
        vec3 glass=transmitted+reflectedEnv*(F*1.05+.12)*upperDome+specHi;
        glass+=rimCol*(.24*ring+.012*halo)*(.35+.65*envReflG);
        glass+=pearl*(hover+.8*held)*ring*bell(2.8*length(q-tilt));
        glass*=.78+.22*smoothstep(.70,.86,r)+.20*bell(r*.95);
        glass+=pearl*peak((r-.995)*110.)*(.08+.20*abs(q.y));
        float a=smoothstep(-1.,1.,(1.-r)*radius);
        return mix(bg,glass,a);
    }
    vec3 n=vec3(q,sqrt(max(0.,1.-dot(q,q))));
    vec3 I=vec3(0,0,-1), T=refract(I,n,1./1.26);
    vec3 exitPoint=n-2.*dot(n,T)*T;
    vec3 ray=refract(T,-exitPoint,1.26);
    vec2 image=exitPoint.xy+ray.xy*((1.02+exitPoint.z)/max(.51,-ray.z));
    // Roll the rim toward a positive radial magnification before the caustic fold.
    image=mix(image,q*(.52-.08*r*r),smoothstep(.35,.96,r));
    float held=lens.w*params[67].y;
    vec2 tilt=clamp((params[66].xy-lens.xy)/radius,vec2(-1.),vec2(1.));
    float hover=params[66].z==12.?params[67].x*bell(length(tilt)*1.32):0.;
    vec2 samplePt=lens.xy+radius*mix(q,image,min(1.22,params[65].w*(.79+.105*held)));
    vec3 base=finsAt(samplePt,ink(samplePt));
    float F=.047+.953*pow5(1.-n.z);
    float ring=peak((r-.966)*87.);
    float halo=peak((r-.849)*22.);
    vec3 rim=mix(copper,ice,.45+.45*q.x);
    vec3 R=reflect(I,n);
    vec3 highlight=softbox(R+vec3(tilt*(.11*hover+.18*held),0.),p.x);
    float soft=bell((q.y+.87-.48*q.x*q.x)*28.)*bell((q.x+.1)*1.87);
    vec3 glass=base*(1.-F)*vec3(1.14,1.04,.99)+highlight*(F*.84+.003)+rim*(.42*ring+.009*halo)+pearl*soft*.34;
    glass+=rim*.23*bell((r-.924)*41.)*pow(abs(q.x),4.);
    glass+=vec3(1.32,.52,.05)*peak((q.x+.55)*50.)*bell((q.y+.67)*20.);
    glass*=.61+.39*smoothstep(.72,.82,r)+.49*bell(r*.93);
    glass+=pearl*peak((r-.954)*120.)*bell(3.*(q.x-.32));
    glass+=rim*.124*bell((q.y-.91)*9.)+pearl*bell((q.x-.55)*31.)*bell((q.y+.65)*20.);
    glass+=pearl*(hover+.8*held)*ring*bell(2.8*length(q-tilt));
    glass+=rim*held*halo*.35;
    glass += pearl*peak((r-.997)*114.)*(.12+.34*abs(q.y));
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
