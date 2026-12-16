// Project the pool in metres. The 48 modes are sorted by wavelength. Suppress
// wavelengths smaller than the projected pixel and skip entire unresolved bands.
vec2 slopeAt(vec2 pos,float footprint,out float focus){
    vec2 slope=vec2(0.);
    float curvature=0.;
    for(int i=72;i<120;i++){
        vec4 m=params[i];
        float span=length(m.xy)*footprint;
        if(span>=3.2)break;
        float phase=dot(m.xy,pos)+m.z;
        float amp=m.w*(1.-smoothstep(1.,3.2,span));
        slope+=m.xy*(amp*cos(phase));
        curvature+=dot(m.xy,m.xy)*amp*sin(phase);
    }
    focus=curvature;
    return slope;
}
vec2 wake(vec2 d,float age){
    float r=length(d);
    float width=.043+.04*age;
    float dist=r-.55*age;
    float pulse=bell(dist/width)*exp(-1.65*age)*smoothstep(0.,.07,age);
    return pulse*.074*sin(dist/(.011+.002*age))*d/max(.01,r);
}
// Integrate the curved bright rim over a projected footprint. The water
// resolves individual fins near their base and a continuous strip farther out.
vec3 reflectedBank(vec2 p, float width){
    vec3 opt=waveOptics();
    float foot=waveFootprint();
    float count=round(190.*opt.y);
    float pitch=size.x/count;
    float rhoP=smoothstep(.65*foot,1.8*foot,pitch);
    float pr;
    float uPos=focusActive()?focusScreenXToF(p.x,pr):clamp(p.x/max(1.,size.x),0.,1.);
    float j=clamp(uPos*190.-.5,0.,188.999);
    int i=int(j);
    vec3 dye=finChroma(colorAt(p.x),opt.z);
    vec3 light=vec3(0.);
    float bodyGain=mix(.68,1.,clamp(opt.x,.25,1.));
    for(int b=2;b>=0;b--){
        vec4 a=mix(finAt(b,i),finAt(b,i+1),fract(j));
        float radial=abs(p.y-a.x);
        float band=1.-smoothstep(-width,width,radial-a.y);
        float cap=bell((radial-a.y)/width);
        float cut=(uPos*count-.5)-a.w*(p.y-a.x)*count/size.x;
        float side=.5+.5*rhoP*cos(cut*6.2831853);
        float focus=bell((p.x-lens.x+size.x*.21)*12./size.x);
        float g=.22+.56*sq(sin(16.*p.x/size.x+2.1*float(b)+.16*clockTime))+focus;
        float key=.06+.39*cap+.14*band*side;
        vec3 glass=mix(dye,pearl,.16*cap)*(key*g*bodyGain);
        light=light*(1.-.52*band)+glass*mix(.44,1.,band);
    }
    return light;
}
vec3 reflectedFloor(vec2 p,vec3 bg){
    float f=max(1.,field.w);
    if(envAuthored()){
        float surfaceMode=envSurfaceMode();
        float baseWaterY=clamp(params[169].y,.05,.95)*size.y;
        float surfY=envWaterlinePx(p.x);
        float waterStartY=mix(baseWaterY-.14*f,surfY,surfaceMode);
        float depth=(p.y-waterStartY)/f;
        float footerY=params[7].y>1.?params[7].y:size.y;
        if(depth<-.08||p.y>footerY+f*.22)return bg;
        float footCut=params[7].y>1.?(1.-smoothstep(-.05,.22,(p.y-footerY)/f)):1.;
        float openObs=smoothstep(-.06,.06,depth);
        float openWat=smoothstep(-2.2,2.2,p.y-surfY);
        float open=mix(openObs,openWat,surfaceMode)*footCut;
        vec2 orb=playBox.xy+.5*playBox.zw;
        float R=playBox.z*.5;
        vec3 meniscusAdd=vec3(0.);
        float menStrength=clamp(params[169].w,0.,2.);
        if(surfaceMode>1e-4&&menStrength>1e-4){
            float menDist=abs(p.y-surfY)/max(1.5,3.*unitPx);
            float menLine=bell(menDist)*surfaceMode*menStrength*footCut;
            float lensProx=bell((p.x-lens.x)/max(8.,1.15*lens.z));
            float orbProx=R>1.?bell((p.x-orb.x)/max(8.,1.25*R)):0.;
            vec3 menCol=envHas(1)?mix(pearl,envLightColor(),.5):pearl;
            meniscusAdd=menCol*menLine*(mix(.22,.025,focusT())+mix(.34,.44,focusT())*lensProx+.26*orbProx);
        }
        if(open<=1e-4)return bg+meniscusAdd;
        float rise=clamp(depth+.37,.23,2.);
        float dx=(p.x-size.x*.5)/f;
        float z=1.68/rise;
        vec2 pos=vec2(dx*z/4.,z);
        float footprint=z/(rise*f);
        float curve;
        vec2 grad=slopeAt(pos,max(.009,footprint*2.),curve);
        float contact=orb.y+.92*R;
        float orbZ=1.68/max(.23,(contact-waterStartY)/f+.37);
        float orbX=(orb.x-.5*size.x)*orbZ/(4.*f);
        float age=params[67].w;
        if(age<3.)grad+=wake(pos-vec2(orbX,orbZ),age);
        float level=params[64].x;
        grad*=level*mix(.22,.52,surfaceMode);
        vec3 N=normalize(vec3(-grad.x,1.,-grad.y));
        vec3 incident=normalize(vec3(pos.x,-.42,pos.y));
        vec3 reflected=reflect(incident,N);
        float fresnel=.021+.979*pow5(1.-sat(dot(-incident,N)));
        const float wall=1.68/.37;
        vec2 ruv=vec2(pos.x,-.42)+reflected.xy*((wall-z)/max(.32,reflected.z));
        vec2 samplePoint=vec2(size.x*.5,waterStartY-.37*f)+ruv*vec2(1.,-1.)*(4.*f/wall);
        vec3 waveOpt=waveOptics();
        float waveFoot=waveFootprint();
        float finCount=round(190.*waveOpt.y);
        float beamFilter=smoothstep(.65*waveFoot,1.8*waveFoot,size.x/finCount);
        vec3 hue=finChroma(colorAt(samplePoint.x),waveOpt.z);
        float refl=params[64].y;
        float waterDepth=clamp(params[169].z,.05,4.);
        vec3 absorb=clamp(params[170].rgb,vec3(0.),vec3(4.));
        float scatter=clamp(params[170].w,0.,2.);
        float submergeRefract=clamp(params[174].z,0.,2.);
        float relY=max(0.,p.y-surfY);
        float waterSpan=max(.12*size.y,footerY-baseWaterY);
        float vNorm=clamp(relY/waterSpan,0.,1.);
        float localDepth=waterDepth*(.12+1.85*vNorm);
        vec3 underWater=bg*.14;
        if(surfaceMode>1e-4&&envHas(4)){
            vec3 refrW=refract(incident,N,1./1.333);
            float bendPx=submergeRefract*(14.+52.*vNorm)*unitPx;
            vec2 subPt=vec2(p.x+(grad.x*2.6+(refrW.x-incident.x)*4.2)*bendPx,
                            surfY+relY*mix(1.,.72,sat(submergeRefract*.5))+grad.y*bendPx*1.25);
            vec3 subFins=finsAtUnclipped(subPt,vec3(0.));
            vec3 beer=exp(-absorb*localDepth);
            vec3 scLo=mix(vec3(.004,.024,.038),vec3(.0014,.0065,.011),focusT());
            vec3 scHi=mix(vec3(.014,.062,.088),vec3(.0035,.015,.024),focusT());
            vec3 scatterCol=mix(scLo,scHi,sat(scatter*.5))*scatter;
            underWater=subFins*mix(1.32,1.58,focusT())*beer+scatterCol*(1.-beer);
        }
        vec3 obsidianBase=mix(bg,vec3(.001,.0025,.005),.92);
        vec3 surface=mix(obsidianBase,underWater*(1.-fresnel*.45),surfaceMode);
        float dist=max(0.,depth);
        vec3 sheen=ink(samplePoint)*.42;
        if(depth<.95){
            vec3 reflectedFins=reflectedBank(samplePoint,(.014+.075*dist)*f);
            if(dist<.135)reflectedFins=mix(finsAtUnclipped(samplePoint,vec3(0.)),reflectedFins,smoothstep(.012,.135,dist));
            sheen+=reflectedFins*exp(-dist*3.9)*1.03*(1.-smoothstep(.58,.95,depth));
            vec2 q=(samplePoint-lens.xy)/max(1.,lens.z);
            float r=length(q);
            sheen+=(1.-smoothstep(.41,.87,depth))*mix(copper,ice,sat(q.x+.5))*(.48*peak(34.*(r-.98))+.12*peak(q.x*15.)*bell(r));
        }
        vec2 uv=p/max(vec2(1.),size);
        float horizonY=clamp(params[168].x,0.,1.);
        float envReflG=clamp(params[172].w,0.,2.);
        if(envHas(1)){
            vec3 envDir=normalize(vec3(reflected.x,-max(.02,reflected.y),max(.15,reflected.z)));
            vec3 envRefl=envSample(envDir,vec2(uv.x,horizonY));
            float envGainW=mix(.38,mix(.44,.28,focusT()),surfaceMode)*envReflG*(.35+.65*fresnel)*(1.-.42*vNorm);
            sheen+=envRefl*envGainW;
        }
        surface+=sheen*refl*(.24+fresnel*.66);
        if(envHas(1)){
            vec3 L=envLightDir();
            vec3 Lw=normalize(vec3(L.x,max(.08,-L.y*.65+L.z*.35),max(.15,L.z*.75-L.y*.25)));
            float rDotL=max(0.,dot(normalize(reflected),Lw));
            float gExp=mix(64.,mix(26.,42.,focusT()),surfaceMode);
            float gBroad=mix(12.,mix(6.,18.,focusT()),surfaceMode);
            float glint=(pow(rDotL,gExp)*mix(1.10,.78,focusT())+pow(rDotL,gBroad)*mix(.22,.06,focusT()))*envHighlightGain();
            surface+=envLightColor()*glint*refl*(.25+.75*fresnel);
        }
        // Contact reflection patch following the seek lens orb across obsidian or waterline.
        float lensBaseY=focusActive()?lens.y:lineY;
        if(lens.z>1.){
            float lensContactY=max(waterStartY+4.*unitPx,lensBaseY+.90*lens.z);
            vec2 lensFloor=(p-vec2(lens.x,lensContactY))/max(1.,lens.z);
            vec2 lq=lensFloor*vec2(1.,3.2)+grad*2.2;
            float lRho=length(lq);
            if(lRho<2.2){
                float contactShadow=bell(lRho*1.45)*mix(.42,.24,surfaceMode);
                surface*=(1.-contactShadow);
                vec3 patchCol=envHas(1)?mix(colorAt(lens.x),envSample(normalize(vec3(lq.x*.3,-.45,-.8)),vec2(lens.x/max(1.,size.x),horizonY)),.45):colorAt(lens.x);
                float patchGlow=(bell(lRho*2.2)*.48+peak((lRho-.78)*18.)*.22)*refl*(1.-smoothstep(1.4,2.2,lRho));
                surface+=patchCol*patchGlow;
                if(focusActive()){
                    float ripRing=sq(sin(lRho*17.-clockTime*2.1))*bell(lRho*.95)*focusT();
                    float streak=bell(lq.x*3.4)*exp(-max(0.,lq.y)*.85)*focusT();
                    surface+=mix(pearl,patchCol,.52)*(ripRing*.48+streak*.36)*refl;
                }
            }
        }
        float cMin=clamp(params[171].x,0.,1.);
        float cMax=clamp(params[171].y,0.,1.);
        float cSpread=clamp(params[171].z,0.,2.);
        float cGain=clamp(params[171].w,0.,2.);
        float effCaustic=envHas(8)?(params[64].z*cGain*causticBandMask(uv.y,cMin,cMax)):0.;
        float spread=clamp(1.+curve*.26*level,.06,2.6);
        if(effCaustic>1e-5){
            float x=(p.x+grad.x*55.*unitPx)/size.x;
            float xFin=x;
            if(focusActive()){
                float pr;
                xFin=focusScreenXToF(x*size.x,pr);
            }
            float dy=depth+grad.y*.62;
            float beam=0.;
            float spark=0.;
            float spInv=1./max(.25,cSpread);
            if(depth<.65)for(int i=0;i<3;i++){
                float j=xFin*190.-.5;
                int a=clamp(int(floor(j)),0,188);
                vec4 fin=mix(finAt(i,a),finAt(i,a+1),sat(j-float(a)));
                float slope=.23*fin.w+.83*(fin.x+fin.y-lineY)/f;
                float ray=dy-.39*slope-.046*sin(43.*x+.51*float(i)+clockTime);
                float ca=peak(115.*spInv*ray)+.12*peak(36.*spInv*ray);
                float mask=sin(41.*x-7.*depth+clockTime+.6*float(i));
                spark+=ca*(.09+1.8*sq(sq(mask)));
                float focus=fract(xFin*finCount-.5+dy*((x-.5)*size.x*.018+fin.w*22.)+grad.y*1.7);
                beam+=mix(.28,peak((focus-.52)*17.*spInv),beamFilter)*sq(sq(mask))*bell((dy-slope*.27)*12.);
            }
            float shaft=pow(max(0.,sin(24.*x+sin(13.*x+clockTime))),4.);
            float band=bell(depth*4.2);
            surface+=hue*(spark*(.09+.95*shaft)*band+.41*beam+.016*band)*spread*effCaustic;
            vec2 plane=(p-vec2(lens.x,lensBaseY+.94*lens.z))/max(1.,lens.z);
            plane.y*=3.9;
            if(envHas(1))plane.x-=envLightDir().x*.45;
            plane+=grad*3.;
            if(abs(plane.x)<2.4){
                vec3 lensLight=mix(copper,ice,sat(.28+.16*plane.x));
                if(params[137].z>0.)lensLight=mix(lensLight,colorAt(p.x),.4);
                surface+=lensLight*poolFlux(plane,clockTime,24,(.013+1.15/max(3.,lens.z))*max(.25,cSpread))*effCaustic;
            }
            if(surfaceMode>1e-4){
                float sp=max(.25,cSpread);
                vec2 cp=pos*(1.85/sp)+grad*(5.5*sp);
                vec2 w=cp+.38*vec2(sin(cp.y*2.1+clockTime*.9+.4*cp.x),cos(cp.x*1.9-clockTime*1.1-.3*cp.y));
                float a=sin(w.x*2.7+w.y*1.1+clockTime*.85+.6*sin(w.y*3.4-clockTime*.6));
                float b=sin(-w.x*1.3+w.y*3.1-clockTime*1.05+.6*cos(w.x*2.9+clockTime*.7));
                float cv=sin(w.x*2.1-w.y*2.5+clockTime*.65+.5*sin((w.x+w.y)*2.2-clockTime*.8));
                float f1=peak(3.4*(a+b));
                float f2=peak(3.8*(b-cv));
                float f3=peak(3.2*(a+cv));
                float fil=(f1*f2+f2*f3+f3*f1)*.85+.22*sq(f1);
                float wFocus=.45+.95*sat(.35+curve*.32);
                float depthAtten=exp(-vNorm*1.25);
                vec3 cCol=mix(hue,envLightColor(),.52)*(envHas(4)?exp(-absorb*localDepth*.45):vec3(1.));
                surface+=cCol*fil*wFocus*depthAtten*mix(.42,.82,focusT())*surfaceMode*effCaustic;
            }
        }
        vec2 floorPos=(p-vec2(orb.x,contact))/max(R,1.);
        vec2 q=floorPos*vec2(1.,3.35)+grad*3.8;
        q.y+=params[67].z*.17;
        float rho=length(q);
        if(rho<3.6&&params[22].x>.5&&R>1.){
            float finish=params[136].w;
            float press=params[67].z;
            vec2 mirrorRay=vec2(floorPos.x,floorPos.y-1.)+grad*2.2;
            float mirror=length(mirrorRay);
            float fade=smoothstep(-.09,.12,floorPos.y)*(1.-smoothstep(.12,.52,floorPos.y));
            float light=params[137].z>0.?params[122].w:1.;
            if(finish>=.5&&finish<2.5){
                bool metal=finish<1.5;
                vec3 base=metal?vec3(.63,.68,.76):vec3(1.,.89,.71);
                float width=metal?.041:.088;
                float glint=peak((mirror-.96)/width)+.24*peak((mirror-.79)*29.);
                vec3 ray=normalize(vec3(mirrorRay,.32+.15*press));
                vec3 reflection=base*(.16*bell(mirror*1.35)+.39*glint);
                reflection+=softbox(ray,p.x)*(.11+.36*glint)*(metal?.45:.20);
                surface*=1.-.58*bell(rho*.84);
                surface+=refl*reflection*fade*light*(1.-smoothstep(1.04,1.35,mirror));
            }else{
                bool gem=finish>=2.5;
                vec3 dye=gem?mix(vec3(.48,.10,.98),vec3(1.,.54,.11),.47*sat(.42+.58*q.x)):vec3(1.,.208,.012);
                vec3 image=dye*bell(mirror*1.5)+mix(dye,pearl,.33)*(.67*peak((mirror-1.)*41.)+.19*bell(rho*1.76));
                float gain=gem?.36:params[65].x;
                vec3 aureole=vec3(0.);
                if(effCaustic>1e-5){
                    float angle=atan(q.y,q.x+.00001);
                    float v=rho+.09*sin(3.*angle+.2*clockTime+rho)+.13*cos(7.*angle-1.4*rho)+.056*sin(13.*angle+.34*clockTime);
                    v+=.08*press;
                    float arc=peak((v-1.54)*30.)+.52*peak((v-1.07)*44.)+.32*peak((v-2.07)*28.);
                    float lamp=.032+1.16*pow(abs(sin(angle*3.+rho)),6.);
                    if(gem)lamp*=.32+1.26*sq(cos(14.*angle));
                    float flux=poolFlux(q,clockTime,44,(.008+.64/max(3.,R))*max(.25,cSpread));
                    aureole=dye*(flux+arc*lamp*spread+.069*bell(rho*.77));
                }
                surface+=(effCaustic*aureole+refl*image*fade)*gain*(1.-smoothstep(2.5,3.6,rho))*light;
            }
        }
        float ruleQuiet=(1.-surfaceMode)*.45*bell((p.y-rule.y)/(18.*unitPx));
        return mix(bg,surface,open*(1.-ruleQuiet))+meniscusAdd;
    }
    float ground=rule.y-.185*f;
    float depth=(p.y-ground)/f;
    if(depth<-.06||p.y>params[7].y+f*.22)return bg;
    float rise=clamp(depth+.37,.23,2.);
    float open=smoothstep(-.06,.038,depth)*(1.-smoothstep(-.05,.22,(p.y-params[7].y)/f));
    float dx=(p.x-size.x*.5)/f;
    float z=1.68/rise;
    vec2 pos=vec2(dx*z/4.,z);
    float footprint=z/(rise*f);
    float curve;
    vec2 grad=slopeAt(pos,max(.009,footprint*2.),curve);
    vec2 orb=playBox.xy+.5*playBox.zw;
    float R=playBox.z*.5;
    float contact=orb.y+.92*R;
    float orbZ=1.68/max(.23,(contact-ground)/f+.37);
    float orbX=(orb.x-.5*size.x)*orbZ/(4.*f);
    float age=params[67].w;
    if(age<3.)grad+=wake(pos-vec2(orbX,orbZ),age);
    float level=params[64].x;
    grad*=level*.50;
    vec3 N=normalize(vec3(-grad.x,1.,-grad.y));
    vec3 incident=normalize(vec3(pos.x,-.42,pos.y));
    vec3 reflected=reflect(incident,N);
    float fresnel=.021+.979*pow5(1.-sat(dot(-incident,N)));
    // Intersect the reflected view ray with the upright fin plane.
    const float wall=1.68/.37;
    vec2 uv=vec2(pos.x,-.42)+reflected.xy*((wall-z)/max(.32,reflected.z));
    vec2 samplePoint=vec2(size.x*.5,ground-.37*f)+uv*vec2(1.,-1.)*(4.*f/wall);
    vec3 waveOpt=waveOptics();
    float waveFoot=waveFootprint();
    float finCount=round(190.*waveOpt.y);
    float beamFilter=smoothstep(.65*waveFoot,1.8*waveFoot,size.x/finCount);
    vec3 hue=finChroma(colorAt(samplePoint.x),waveOpt.z);
    float caustic=params[64].z;
    float refl=params[64].y;
    float spread=clamp(1.+curve*.26*level,.06,2.6);
    float dist=max(0.,depth);
    vec3 surface=mix(bg,vec3(.001,.004,.007),.7);
    vec3 sheen=ink(samplePoint);
    if(depth<.95){
        vec3 reflectedFins=reflectedBank(samplePoint,(.014+.075*dist)*f);
        if(dist<.135)reflectedFins=mix(finsAt(samplePoint,vec3(0.)),reflectedFins,smoothstep(.012,.135,dist));
        sheen+=reflectedFins*exp(-dist*3.9)*1.03*(1.-smoothstep(.58,.95,depth));
        vec2 q=(samplePoint-lens.xy)/max(1.,lens.z);
        float r=length(q);
        sheen+=(1.-smoothstep(.41,.87,depth))*mix(copper,ice,sat(q.x+.5))*(.48*peak(34.*(r-.98))+.12*peak(q.x*15.)*bell(r));
    }
    surface+=sheen*refl*(.28+fresnel*.62);
    // Converging rays from the three banks meet the shallow receiver below the meniscus.
    float x=(p.x+grad.x*55.*unitPx)/size.x;
    float dy=depth+grad.y*.62;
    float beam=0.;
    float spark=0.;
    if(depth<.52)for(int i=0;i<3;i++){
        float j=x*190.-.5;
        int a=clamp(int(floor(j)),0,188);
        vec4 fin=mix(finAt(i,a),finAt(i,a+1),sat(j-float(a)));
        float slope=.23*fin.w+.83*(fin.x+fin.y-lineY)/f;
        float ray=dy-.39*slope-.046*sin(43.*x+.51*float(i)+clockTime);
        float ca=peak(115.*ray)+.12*peak(36.*ray);
        float mask=sin(41.*x-7.*depth+clockTime+.6*float(i));
        spark+=ca*(.09+1.8*sq(sq(mask)));
        float focus=fract(x*finCount-.5+dy*((x-.5)*size.x*.018+fin.w*22.)+grad.y*1.7);
        beam+=mix(.28,peak((focus-.52)*17.),beamFilter)*sq(sq(mask))*bell((dy-slope*.27)*12.);
    }
    float shaft=pow(max(0.,sin(24.*x+sin(13.*x+clockTime))),4.);
    float band=bell(depth*5.);
    surface+=hue*(spark*(.09+.95*shaft)*band+.41*beam+.016*band)*spread*caustic;
    vec2 plane=(p-vec2(lens.x,lineY+.94*lens.z))/max(1.,lens.z);
    plane.y*=3.9;
    plane+=grad*3.;
    if(abs(plane.x)<2.4){
        vec3 lensLight=mix(copper,ice,sat(.28+.16*plane.x));
        if(params[137].z>0.)lensLight=mix(lensLight,colorAt(p.x),.4);
        surface+=lensLight*poolFlux(plane,clockTime,24,.013+1.15/max(3.,lens.z))*caustic;
    }
    vec2 floorPos=(p-vec2(orb.x,contact))/max(R,1.);
    vec2 q=floorPos*vec2(1.,3.35)+grad*3.8;
    q.y+=params[67].z*.17;
    float rho=length(q);
    if(rho<3.6&&params[22].x>.5){
        float finish=params[136].w;
        float press=params[67].z;
        vec2 mirrorRay=vec2(floorPos.x,floorPos.y-1.)+grad*2.2;
        float mirror=length(mirrorRay);
        float fade=smoothstep(-.09,.12,floorPos.y)*(1.-smoothstep(.12,.52,floorPos.y));
        float light=params[137].z>0.?params[122].w:1.;
        if(finish>=.5 && finish<2.5){
            // An opaque cap blocks transmission. Resolve only the distorted reflection
            // of its metal rim and face, with a contact shadow on the receiver.
            bool metal=finish<1.5;
            vec3 base=metal?vec3(.63,.68,.76):vec3(1.,.89,.71);
            float width=metal?.041:.088;
            float glint=peak((mirror-.96)/width)+.24*peak((mirror-.79)*29.);
            vec3 ray=normalize(vec3(mirrorRay, .32+.15*press));
            vec3 reflection=base*(.16*bell(mirror*1.35)+.39*glint);
            reflection+=softbox(ray,p.x)*(.11+.36*glint)*(metal?.45:.20);
            surface*=1.-.58*bell(rho*.84);
            surface+=refl*reflection*fade*light*(1.-smoothstep(1.04,1.35,mirror));
        }else{
            float angle=atan(q.y,q.x+.00001);
            bool gem=finish>=2.5;
            vec3 dye=gem?mix(vec3(.48,.10,.98),vec3(1.,.54,.11),.47*sat(.42+.58*q.x)):vec3(1.,.208,.012);
            float v=rho+.09*sin(3.*angle+.2*clockTime+rho)+.13*cos(7.*angle-1.4*rho)+.056*sin(13.*angle+.34*clockTime);
            v+=.08*press;
            float arc=peak((v-1.54)*30.)+.52*peak((v-1.07)*44.)+.32*peak((v-2.07)*28.);
            float lamp=.032+1.16*pow(abs(sin(angle*3.+rho)),6.);
            if(gem)lamp*=.32+1.26*sq(cos(14.*angle));
            float flux=poolFlux(q,clockTime,44,.008+.64/max(3.,R));
            vec3 aureole=dye*(flux+arc*lamp*spread+.069*bell(rho*.77));
            vec3 image=dye*bell(mirror*1.5)+mix(dye,pearl,.33)*(.67*peak((mirror-1.)*41.)+.19*bell(rho*1.76));
            float gain=gem?.36:params[65].x;
            surface+=(caustic*aureole+refl*image*fade)*gain*(1.-smoothstep(2.5,3.6,rho))*light;
        }
    }
    // Keep the time scale legible while retaining ripples underneath.
    return mix(bg,surface,open*(1.-.63*bell((p.y-rule.y)/(18.*unitPx))));
}
