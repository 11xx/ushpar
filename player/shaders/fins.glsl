// In mount coordinates the front shell is x^2 + .18 y^2 + .82 y^8 + z^2 = 1.
// The y terms round the ends while keeping the full height of each mount.
float finSixth(float y){return sq(y*y*y);}
float finSlope(float y){return y*(.18+3.28*finSixth(y));}

vec3 waveOptics(){
    if(params[164].w<.5)return vec3(1.);
    return vec3(clamp(params[164].x,.25,2.),clamp(params[164].y,.5,2.),clamp(params[164].z,0.,2.));
}
float waveFootprint(){
    return max(1.,max(params[69].x,params[69].y));
}
vec3 finChroma(vec3 col,float chroma){
    float y=dot(col,vec3(.2126,.7152,.0722));
    return max(vec3(0.),mix(vec3(y),col,chroma));
}
vec4 finPoseAt(int bank,int j,float count,float thickness,float density){
    float s=clamp((float(j)+.5)*(190./count)-.5,0.,189.);
    int j0=min(int(floor(s)),188);
    int j1=min(j0+1,189);
    vec4 pose=mix(finAt(bank,j0),finAt(bank,j1),s-float(j0));
    pose.z*=thickness/density;
    return pose;
}

struct FinHit {
    vec4 pose;
    vec2 q;
    float z2,dist,separation,rim,backlight,cap,area,detail;
};

// Keep all projected rims in the pixel footprint. Where two surfaces meet,
// their combined rim is continuous even as the nearest normal switches sides.
bool finHit(vec2 p,int i,float pitch,int finCount,vec3 opt,float foot,out FinHit hit){
    float count=float(finCount);
    float localPitch=pitch;
    float xf=p.x/pitch-.5;
    if(focusActive()){
        float pr;
        float sx0=focusCurveSX(0.),sx1=focusCurveSX(1.);
        float fCoord=focusScreenXToF(p.x,pr);
        localPitch=max(.5,pitch*pr);
        if(p.x<sx0)xf=-.5-(sx0-p.x)/localPitch;
        else if(p.x>sx1)xf=(count-.5)+(p.x-sx1)/localPitch;
        else xf=fCoord*count-.5;
    }
    vec4 a=finPoseAt(i,clamp(int(round(xf)),0,finCount-1),count,opt.x,opt.y);
    int k=int(round(xf-(p.y-a.x)*a.w/localPitch));
    vec2 q=vec2(0.);
    float best=-2.,runnerUp=-2.,rim=0.,backlight=0.,dist=-2.,cap=0.,bestArea=1.,bestDetail=1.;
    float pitchResolve=smoothstep(.65*foot,1.8*foot,localPitch);
    float effFoot=mix(foot,1.,pitchResolve);
    float bevel=max(.61*effFoot,.066*localPitch);
    int span=(opt.y>1.25||localPitch<2.*foot)?2:1;
    for(int o=-span;o<=span;o++){
        int j=k+o;
        if(j<0||j>=finCount)continue;
        vec4 f=finPoseAt(i,j,count,opt.x,opt.y);
        float physRx=max(.05,f.z);
        float effRx=max(physRx,.55*foot);
        float finArea=clamp(physRx/effRx,0.,1.);
        float widthResolve=smoothstep(.35*foot,.8*foot,physRx);
        float finDetail=pitchResolve*widthResolve;
        float rimFilter=finArea*mix(.35,1.,finDetail);
        f.z=effRx;
        vec2 n=vec2((xf-float(j))*localPitch-(p.y-f.x)*f.w,p.y-f.x)/f.zy;
        // Differentiate the bowed axis for the local shear.
        n.x-=3.35*f.w*sq(n.y);
        f.w+=6.7*f.w*f.z*n.y/f.y;
        float d=1.-n.x*n.x-sq(n.y)*(.18+.82*finSixth(n.y));
        if(d<=-1.8)continue;
        vec2 g=vec2(n.x,finSlope(n.y))/f.zy;
        g.y-=g.x*f.w;
        float inset=.5*d/max(.001,length(g));
        dist=max(dist,inset);
        float outline=bell((inset-.38*bevel)/bevel)*rimFilter;
        backlight+=bell((inset-2.*bevel)/bevel)*(.5+.4*n.x)*rimFilter;
        rim+=outline*(.51+.29*n.x);
        cap+=outline*min(1.,finSixth(n.y));
        runnerUp=max(runnerUp,min(best,d));
        if(d>best){best=d;q=n;a=f;bestArea=finArea;bestDetail=finDetail;}
    }
    if(best<=-1.8)return false;
    float separation=smoothstep(0.,1.35,(best-runnerUp)*a.z);
    hit=FinHit(a,q,best,dist,separation,rim,backlight,cap,bestArea,bestDetail);
    return true;
}

// Sample the strip lights in the front reflection (R) and internal reflection
// (B) directions. The exit cone controls the return at grazing angles.
vec3 finLight(FinHit hit,vec2 p,int i,float pitch,vec3 dye,vec3 R,vec3 B,float F,float escape,vec3 opt,float foot){
    vec2 q=hit.q;
    float y=q.y;
    float u=p.x/size.x;
    float t=clockTime;
    float h=(p.y-lineY)/field.w;
    float lane=float(i);
    float shade=.11+.89*sq(sin(17.*u+lane*1.51+.18*t+2.*h));
    float sun=1.44*bell((u-state.x+.205)*14.)+.44*bell((u-state.x-.26)*12.);
    float lamp=(shade+sun)*(i==0?1.:i==1?.72:.46);
    float poolLight=sq(sq(cos(21.*u-.31*t+lane*2.+2.5*h)));
    vec3 tint=dye*mix(vec3(1.),vec3(1.05,.96,.98),min(opt.z,1.));
    float streak=sq(sq(sin(25.*u+.17*t+1.2*lane+2.45*h)));
    float focus=sq(sq(cos(16.*u+.12*t+lane*.67-1.6*h)));
    float gradient=sat(.6-.53*y+.29*sin(34.*u-2.15*lane));
    float effFoot=mix(foot,1.,hit.detail);
    float bevel=max(.83*effFoot,.112*pitch);
    float shimmer=mix(.35,1.,hit.detail);
    float edge=bell((hit.dist-.21*bevel)/(.66*bevel))*shimmer;
    float tip=min(1.,finSixth(y));

    float band=bell((R.z+.28*y-.18)*3.8)*smoothstep(.25,.65,-R.x);
    float strip=bell((B.x-.46-.19*y)*7.5);
    float spot=bell((B.y+.22-y*.17)*5.3);
    float arc=bell((y+.68-.37*q.x)*6.);
    float spec=peak((R.y+.25-.24*R.x)*9.)*bell(R.x*2.)*shimmer;
    vec3 shell=tint*(.018+.12*strip+.045*spot)+pearl*(.085*band+.072*spec)*poolLight;
    shell+=tint*(.024+.88*gradient*streak)*bell((q.x-.48+.54*y)*4.8);
    shell+=tint*(2.15+.48*spot)*sq(1.-gradient)*bell((q.x+.36-.49*y)*5.1)*poolLight;
    shell+=mix(dye,pearl,.14)*(.022+1.65*streak*gradient)*arc*(.08+sq(q.x));
    shell+=dye*(.36*sq(sq(q.x))+.92*sq(tip))*sq(spot);
    shell+=mix(dye,pearl,.55)*(.012+arc*.68)*band;

    vec3 glint=mix(tint,pearl,.04+.26*poolLight);
    float caustic=peak((h-.178*cos(23.*u+lane+1.4*y+.21*t))*15.)*mix(.45,1.,hit.detail);
    shell+=dye*caustic*(.68+.34*hit.backlight)*streak;
    shell+=tint*poolLight*hit.backlight*.22;
    float flare=bell((y-.56+.41*q.x+2.1*h-.26*lane)*9.);
    shell+=mix(tint,pearl,.12)*focus*flare*(1.62*strip+2.18*band+1.35*hit.rim);
    shell+=dye*(.32+.88*focus)*sq(caustic)*(.38+.58*hit.backlight)*spot;
    float side=sat(.65-.42*q.x-.22*y);
    shell+=glint*edge*(.14+.68*side+.72*tip)*(.30+.96*poolLight);
    shell+=glint*hit.rim*(.14+tip*.82)*(.30+poolLight+streak);
    shell+=mix(dye,pearl,.62)*hit.rim*(.22+.98*tip)*sq(gradient)*poolLight;
    shell+=mix(dye,pearl,.58)*(.03+1.12*tip)*edge*(.1+streak);
    shell+=glint*tip*tip*(.26+.72*side)*(.24+poolLight);
    shell+=softbox(R,p.x)*(.08*F);
    if(envAuthored()&&envHas(1)){
        vec3 L=envLightDir();
        vec3 rAlign=normalize(vec3(R.x,R.y,abs(R.z)));
        float keySpec=pow(max(0.,dot(rAlign,L)),32.)*.42*envHighlightGain()*shimmer;
        shell+=mix(dye,envLightColor(),.45)*keySpec;
        shell+=envSample(R,p/max(vec2(1.),size))*(F*.14*clamp(params[172].w,0.,2.));
    }
    shell+=pearl*sq(sq(streak))*peak(13.*(R.y+.13*R.x-.08))*spot*band*1.35*shimmer;
    shell+=glint*(.22+.92*strip)*(1.-escape);
    // Rich blown-glass internal saturation & crisp glowing rim highlights without pastel whitewash!
    vec3 rimBloom=mix(dye,pearl,.16)*hit.rim*(.34+tip*1.05)*(.46+poolLight)+dye*(.14+.22*poolLight)*hit.backlight;
    shell=shell*1.16+rimBloom;
    vec3 seam=tint*(.085+.13*streak)+glint*(.12*hit.backlight+.25*hit.rim+.82*hit.cap);
    return lamp*mix(seam,shell,hit.separation);
}

// Follow the image formed by the rear of each bank into the next bank.
vec3 laminate(vec3 behind,vec2 p,int bank,vec3 dye,float pitch,int finCount,vec3 opt,float foot){
    const float index=1.53;
    const float criticalCos=sqrt(1.-1./(index*index));
    float pitchResolve=smoothstep(.65*foot,1.8*foot,pitch);
    float effFoot=mix(foot,1.,pitchResolve);
    float aperture=max(.68+.06*max(0.,5.-pitch),.72*effFoot);
    vec3 light=vec3(0.),through=vec3(1.);
    int ord0=0,ord1=1,ord2=2;
    float ft=focusT();
    float fCoord=0.,zNear=1.,zFar=-1.;
    if(ft>1e-4){
        float pr;
        fCoord=focusScreenXToF(p.x,pr);
        zNear=params[178].x;
        zFar=params[178].y;
        float bz0=focusBankZ(0,fCoord),bz1=focusBankZ(1,fCoord),bz2=focusBankZ(2,fCoord);
        if(bz1>bz0){float tz=bz0;bz0=bz1;bz1=tz;int tb=ord0;ord0=ord1;ord1=tb;}
        if(bz2>bz1){float tz=bz1;bz1=bz2;bz2=tz;int tb=ord1;ord1=ord2;ord2=tb;}
        if(bz1>bz0){float tz=bz0;bz0=bz1;bz1=tz;int tb=ord0;ord0=ord1;ord1=tb;}
    }
    for(int stepIdx=bank;stepIdx<3;stepIdx++){
        int i=stepIdx==0?ord0:(stepIdx==1?ord1:ord2);
        FinHit fin;
        if(!finHit(p,i,pitch,finCount,opt,foot,fin)||fin.dist<=-aperture)continue;
        vec4 a=fin.pose;
        vec2 q=fin.q;
        float depth=1.08*a.z*(params[137].z==0.?1.:max(.25,params[124].w));
        vec3 radii=vec3(a.zy,depth);
        vec3 surface=vec3(q,sqrt(max(.015,fin.z2)));
        vec3 grad=vec3(q.x,finSlope(q.y),surface.z)/radii;
        grad.y-=grad.x*a.w;
        float coverage=smoothstep(-aperture,aperture,fin.dist)*fin.area;

        vec3 N=normalize(grad);
        vec3 I=vec3(0.,0.,-1.);
        vec3 R=reflect(I,N);
        vec3 T=refract(I,N,1./index);
        // Intersect the second-order local approximation to the back surface.
        vec3 V=vec3(T.x-a.w*T.y,T.yz)/radii;
        float path=-2.*dot(grad,T)/max(1e-6,sq(V.x)+(.18+22.96*finSixth(q.y))*sq(V.y)+sq(V.z));
        vec3 hit=surface+path*V;
        vec3 rear=vec3(hit.x,finSlope(hit.y),hit.z)/radii;
        rear.y-=rear.x*a.w;
        rear=normalize(rear);
        vec3 B=reflect(T,rear);
        vec3 ray=refract(T,-rear,index);
        float escape=smoothstep(criticalCos,criticalCos+.073,dot(T,rear));
        float F=mix(sq((index-1.)/(index+1.)),1.,pow5(1.-N.z));
        vec3 fl=finLight(fin,p,i,pitch,dye,R,B,F,escape,opt,foot);
        if(ft>1e-4&&abs(zNear-zFar)>1e-3){
            float zn=clamp((focusBankZ(i,fCoord)-zFar)/max(1.,zNear-zFar),0.,1.);
            fl*=mix(1.,.62+.46*zn,ft);
        }
        light+=through*coverage*fl;

        // The unrefracted background and displaced image have disjoint
        // coverage at the silhouette. The polished rim spans both footprints.
        vec3 trans=exp2(-(.84-.42*dye)*path/depth);
        float finFoot=mix(foot,1.,fin.detail);
        float inside=smoothstep(0.,.9*finFoot,fin.dist)*fin.area;
        float outside=1.-smoothstep(-aperture,0.,fin.dist)*fin.area;
        through*=outside+trans*inside*(1.-F)*escape*fin.separation;
        // Project a finite travel distance to bound the footprint of grazing rays.
        float refractScale=mix(.35,1.,fin.detail);
        if(fin.dist>0.)p+=(path*T.xy+ray.xy*(1.43*a.z))*(params[137].z==0.?1.:params[137].x)*refractScale;
    }
    return light+through*behind;
}

vec3 finsAtUnclipped(vec2 p,vec3 bg){
    float maxY=envAuthored()?max(rule.y,envWaterlinePx(p.x)+.45*field.w):rule.y;
    float minY=focusActive()?min(field.y-1.,.06*size.y):field.y-1.;
    if(p.x<0.||p.x>size.x||p.y<minY||p.y>maxY)return bg;
    vec3 opt=waveOptics();
    float foot=waveFootprint();
    int finCount=int(round(190.*opt.y));
    float pitch=size.x/float(finCount);
    vec3 dye=colorAt(p.x);
    float x=(p.x-lens.x)/size.x;
    dye=mix(dye,vec3(.19,.54,.49),.57*min(opt.z,1.)*smoothstep(0.,.06,x)*bell((x-.122)*8.));
    dye=finChroma(dye,opt.z);
    float d=(p.y-lineY)/field.w;
    float sun=peak((x+.096)*13.), cool=peak((x-.46)*10.);
    vec3 glow=dye*(.002+.065*sun+.019*cool)*bell(d*7.2);
    glow*=params[137].z==0.?1.:params[137].y;
    return laminate(bg+glow,p,0,dye,pitch,finCount,opt,foot)+glow*.13;
}

vec3 finsAt(vec2 p,vec3 bg){
    if(!envAuthored())return finsAtUnclipped(p,bg);
    float sm=envSurfaceMode();
    if(sm<=1e-4)return finsAtUnclipped(p,bg);
    float surfY=envWaterlinePx(p.x);
    float airMask=mix(1.,1.-smoothstep(-2.2,2.2,p.y-surfY),sm);
    if(airMask<=1e-4)return bg;
    return mix(bg,finsAtUnclipped(p,bg),airMask);
}
