#pragma once
// Optical layers for 8-bit RGB footage. All coordinates within a shot are
// deterministic functions of its local frame number, including particle ages.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace atmosphere {
namespace fx {
using std::min;
using std::max;
constexpr float tau=6.28318530718f;
inline float sq(float n){return n*n;}
inline float unit(float n){return std::clamp(n,0.f,1.f);}
inline float wrap(float n){return n-std::floor(n);}
inline float ease(float a,float b,float x){x=unit((x-a)/(b-a));return x*x*(3-2*x);}
inline float bell(float x){return std::exp(-x*x);}
inline float rnd(uint32_t q){
    q+=0x9e3779b9u; q^=q>>16; q*=0x7feb352du; q^=q>>15;
    q*=0x846ca68bu; q^=q>>16; return (q>>8)*(1.f/16777216.f);
}
struct Color {
    float r=0,g=0,b=0;
    Color operator+(Color c)const{return {r+c.r,g+c.g,b+c.b};}
    Color operator-(Color c)const{return {r-c.r,g-c.g,b-c.b};}
    Color operator*(float a)const{return {r*a,g*a,b*a};}
    Color operator*(Color a)const{return {r*a.r,g*a.g,b*a.b};}
    Color &operator+=(Color c){return *this=*this+c;}
    float gray()const{return .24f*r+.67f*g+.09f*b;}
};
template<class T>inline T mix(T a,T b,float f){return a+(b-a)*f;}
inline float field(float x,float y,float z=0){
    int ix=int(std::floor(x)),iy=int(std::floor(y)),iz=int(std::floor(z));
    unsigned u=ix+iy*937u+iz*615709u;
    float a=ease(0,1,x-ix),b=ease(0,1,y-iy);
    auto pair=[&](unsigned i){return mix(rnd(i),rnd(i+1),a);};
    auto layer=[&](unsigned i){return mix(pair(i),pair(i+937),b);};
    if(z==0)return layer(u);
    return mix(layer(u),layer(u+615709),ease(0,1,z-iz));
}
inline float cloud(float x,float y,float z){
    return .52f*field(x,y,z)+.27f*field(2*x+y,2*y-x,1.27f*z)
          +.14f*field(x*4.1f,y*4.1f,z*2)+.07f*field(7*y-x,7*x+y,z*3.7f);
}
inline Color read(const unsigned char *p){return {float(p[0]),float(p[1]),float(p[2])};}
inline unsigned char byte(float x){return static_cast<unsigned char>(std::clamp(x+.5f,0.f,255.f));}
inline void store(unsigned char *p,Color c){p[0]=byte(c.r);p[1]=byte(c.g);p[2]=byte(c.b);}
// Film shoulder for added radiance; a zero contribution leaves input intact.
inline float expose(float c,float e){
    float room=255-c;
    return c+room*e/(room+e+.001f);
}
inline void add(unsigned char *p,Color c,Color e){
    store(p,{expose(c.r,e.r),expose(c.g,e.g),expose(c.b,e.b)});
}

struct Image {
    int w,h;
    std::vector<Color> data;
    Image(int width,int height):w(width),h(height),data(size_t(w)*h){}
    Color &at(int x,int y){return data[y*w+x];}
    Color sample(float x,float y)const{
        x=std::clamp(x,0.f,w-1.001f);y=std::clamp(y,0.f,h-1.001f);
        int i=int(x),j=int(y);
        auto p=&data[j*w+i];
        return mix(mix(p[0],p[1],x-i),mix(p[w],p[w+1],x-i),y-j);
    }
    // Energy-preserving downsampling, followed by a separable tent kernel.
    Image bloom(int stride)const{
        int nx=max(2,(w+stride-1)/stride),ny=max(2,(h+stride-1)/stride);
        Image b(nx,ny),tmp(nx,ny);
        float s=1.f/(stride*stride);
        for(int j=0;j<h;++j)for(int i=0;i<w;++i)b.at(i/stride,j/stride)+=data[j*w+i]*s;
        for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
            Color sum=b.at(i,j)*6+(b.at(max(0,i-1),j)+b.at(min(nx-1,i+1),j))*4;
            tmp.at(i,j)=(sum+b.at(max(0,i-2),j)+b.at(min(nx-1,i+2),j))*.0625f;
        }
        for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
            Color sum=tmp.at(i,j)*6+(tmp.at(i,max(0,j-1))+tmp.at(i,min(ny-1,j+1)))*4;
            b.at(i,j)=(sum+tmp.at(i,max(0,j-2))+tmp.at(i,min(ny-1,j+2)))*.0625f;
        }
        return b;
    }
    // Compact elliptical point spread function, in pixels.
    void dot(float x,float y,float rx,float ry,Color c){
        float a=std::sqrt(rx*rx+1.04f),b=std::sqrt(ry*ry+1.04f);
        int x0=max(0,int(x-a)),x1=min(w-1,int(x+a));
        int y0=max(0,int(y-b)),y1=min(h-1,int(y+b));
        Color ink=c*(rx*ry/(a*b));
        float ia=1/(a*a),ib=1/(b*b);
        for(int j=y0;j<=y1;++j){
            float v=1-sq(y-j)*ib;
            for(int i=x0;i<=x1;++i){
                float d=v-sq(x-i)*ia;
                if(d>0)at(i,j)+=ink*(d*d);
            }
        }
    }
    // Integrate the shutter interval by arc length. The line width includes
    // defocus. Independent endpoint intensities keep the tails continuous.
    void streak(float x,float y,float u,float v,float r,Color a,Color b){
        float dx=u-x,dy=v-y,len=std::sqrt(dx*dx+dy*dy);
        if(len<.01f)return;
        int n=max(1,int(len/(.66f*max(.83f,r))+.999f));
        float factor=len/(n*r);
        for(int k=0;k<n;++k){
            float p=(k+.5f)/n;
            dot(x+p*dx,y+p*dy,r,r,mix(a,b,p)*factor);
        }
    }
};

// Volume samples of heated air. Separate source widths and phases prevent
// all the steam from moving as a single cut-out.
inline void steam(unsigned char* p,int w,int h,float t,float base,float center,float strength){
    int step=max(1,h/345);
    float span=.56f,top=max(.0f,base-.72f);
    int x0=max(0,int(center*w-span*h)),x1=min(w,int(center*w+span*h));
    int y0=max(0,int(top*h)),y1=min(h,int((base+.055f)*h));
    if(x1<=x0||y1<=y0)return;
    Image air((x1-x0)/step+2,(y1-y0)/step+2);
    for(int j=0;j<air.h;++j)for(int i=0;i<air.w;++i){
        float x=float(i*step+x0-center*w)/h,y=base-(j*step+y0)/float(h)+.18f*sq(x);
        float lift=y-.24f*t;
        float warp=.5f-field(6*x+1,6*lift,1.06f*t);
        float side=x+(.055f+.29f*y)*warp-.13f*y;
        float haze=0;
        for(int k=0;k<3;++k){
            float a=.203f*(k-1),q=side-a;
            float wander=.043f*std::sin(14*lift+5*k+t)+.035f*std::sin(21*lift-7*k-2*t);
            float u=q+wander*(.21f+ease(.0f,.31f,y)),v=lift-.07f*k*t;
            float g=cloud(15*u+3*k,10*v+warp,7*k+1.7f*t);
            float width=.018f+.016f*k+.146f*max(0.f,y);
            float curve=bell((u+width*(g-.5f)*1.27f)/width);
            float wisps=.14f+.86f*sq(ease(.27f,.81f,g));
            haze+=curve*wisps*ease(-.009f,.074f,y)*ease(.56f,.093f,y);
        }
        float fine=field(102*x+13*warp,47*lift,t*1.5f);
        float rho=haze*(.81f+.35f*fine)*strength;
        air.at(i,j)=Color{1,.93f,.86f}*(rho/(.85f+rho));
    }
    for(int j=y0;j<y1;++j)for(int i=x0;i<x1;++i){
        auto pix=p+3*(j*w+i);
        Color c=read(pix),m=air.sample((i-x0)/float(step),(j-y0)/float(step));
        store(pix,c+(Color{242,233,221}-c)*m);
    }
}

inline void rainfall(unsigned char* p,int w,int h,float t,float y,float x,float strength){
    Image rain(w,h);
    const float scale=h/1080.f;
    for(int i=0;i<4900;++i){
        unsigned k=63071+13*i;
        float z=rnd(k),near=z*z*z;
        float fall=1.32f+.65f*z+2.64f*near;
        float y0=wrap(rnd(k+1)+t*fall*.78f)*1.29f-.145f;
        float drift=.12f+.12f*std::sin(t*2.23f+z*.52f)+.078f*rnd(k+3);
        float x0=wrap(rnd(k+2)-y0*drift*h/w);
        float l=(.007f+.014f*near+.041f*rnd(k+4))*fall;
        int px=int(unit(x0)*(w-1)),py=int(unit(y0)*(h-1));
        auto c=read(p+(py*w+px)*3);
        float glare=bell(2.71f*(x0-x))*bell(3*(y0-y));
        float gain=strength*(.073f+.53f*glare+.45f*unit(c.gray()/158.f))
                  *(.16f+sq(rnd(k+6)))*(.28f+.72f*ease(.02f,.37f,z));
        float r=(.37f+.47f*z+4.15f*sq(near))*scale;
        auto tint=mix(Color{124,174,213},Color{241,179,122},glare);
        auto color=(tint*.72f+c*.54f)*(gain/(1+.65f*r));
        rain.streak(x0*w+drift*l*h,(y0-l)*h,x0*w,y0*h,r,color*.08f,color);
    }
    // Beads moving down the glass refract a miniature, inverted scene.
    for(int i=0;i<128;++i){
        unsigned k=2568+31*i;
        float depth=rnd(k),rad=(.0013f+.0108f*sq(depth))*h;
        float speed=.008f+.18f*sq(depth)*sq(rnd(k+1));
        float age=speed*(t+.071f*std::sin(14*t+i));
        float cx=wrap(rnd(k+2)+.019f*age+.002f*std::sin(31*age+i))*w;
        float cy=wrap(rnd(k+3)+age)*h;
        float dy=rad*(1+2.6f*speed);
        int x0=max(0,int(cx-rad)),x1=min(w,int(cx+rad+1));
        int y0=max(0,int(cy-dy)),y1=min(h,int(cy+dy+1));
        float lf=x-cx/w,lt=y-cy/h,m=std::sqrt(sq(lf)+sq(lt)+.001f);
        for(int j=y0;j<y1;++j)for(int a=x0;a<x1;++a){
            float u=(a-cx)/rad,v=(j-cy)/dy,q=sq(u)+sq(v);
            if(q>1)continue;
            int px=int(unit(cx/w-.108f*u)*(w-1)),py=int(unit(cy/h-.17f*v)*(h-1));
            Color env=read(p+3*(py*w+px));
            float spec=bell((u-.62f*lf/m)*6.5f)*bell((v-.62f*lt/m)*6.5f);
            float rim=bell((q-.73f)*6.2f)*(.53f-.36f*v);
            rain.at(a,j)+=(env*(.19f+.29f*rim)+Color{196,230,250}*(.54f*rim+2*spec))
                *(strength*ease(1,.80f,q)*(.26f+.72f*rnd(k+7)));
        }
    }
    for(int i=0;i<w*h;++i)add(p+3*i,read(p+3*i),rain.data[i]);
}

// Moving facets of the sea reflect the light columns of the actual city.
// Sample with an increasingly wide footprint as ripples approach the lens.
struct Water {
    std::vector<Color> light;
    int w,h;
    float line,bend,t,center;
    Water(const unsigned char* p,int W,int H,float water,float curv,float sec,float cx)
        :light(W),w(W),h(H),line(water),bend(curv),t(sec),center(cx){
        std::vector<Color> c(w);
        for(int i=0;i<w;++i){
            int j0=int(unit(shore(i)-.18f)*h),j1=int(unit(shore(i))*h);
            float weight=.8f;
            for(int j=j0;j<j1;++j){
                Color a=read(p+3*(j*w+i));
                float power=sq(unit((a.gray()-62)*.006f));
                c[i]+=a*power;weight+=power;
            }
            c[i]=c[i]*(1/weight);
        }
        int r=max(2,w/210);
        for(int i=0;i<w;++i){
            Color sum{};
            for(int j=-r;j<=r;++j)sum+=c[std::clamp(i+j,0,w-1)];
            light[i]=sum*(1.f/(2*r+1));
        }
    }
    float shore(int i)const{return line+bend*sq(i*2.f/w-1);}
    struct Ripple {float sx,sy,glint,brightness,weight;};
    Ripple surface(int i,float y)const{
        float d=.105f+y;
        float u=(i-center*w)/h, v=std::log(d);
        float a=field(4*u/d+t,82*v-3.9f*t);
        float b=field(10*u/d-.89f*t,166*v+7.1f*t);
        float c=field(17*u/d+1.37f*t,317*v-9.2f*t);
        float dx=.66f*a+.34f*b-.5f,dy=.72f*(b-.5f)+.28f*(c-.5f);
        float x=u+.19f*d*dx;
        float lum=.20f+.97f*sq(a)+.22f*c;
        float glint=bell((dy-.12f)*17)*bell(dx*6.7f);
        return {x*h+center*w,dy,glint,lum,ease(.0f,.018f,y)};
    }
    void harbor(unsigned char *p,float strength)const{
        int size=max(2,int(h/184));
        // An elevated view often has a second skyline in the foreground.
        // Preserve strong vertical structure and dark, textured land masses.
        // Interpolating a soft mask keeps the transition off the tile grid.
        int tile=max(3,h/78),step=max(1,h/480);
        Image matte(max(2,(w+tile-1)/tile),max(2,(h+tile-1)/tile));
        for(int col=0;col<matte.w;++col){
          float behind=0;
          for(int row=0;row<matte.h;++row){
            float dx=0,dy=0,level=0,n=0;
            for(int j=row*tile;j<min(h-step,(row+1)*tile);j+=step)
                for(int i=col*tile;i<min(w-step,(col+1)*tile);i+=step){
                    auto pix=p+3*(j*w+i);
                    float l=read(pix).gray();
                    dx+=std::abs(l-read(pix+3*step).gray());
                    dy+=std::abs(l-read(pix+3*step*w).gray());
                    level+=l; ++n;
                }
            n=max(n,1.f);
            float vertical=ease(.34f,.52f,(dx+2*n)/(dx+dy+8*n))*ease(2,12,dx/n);
            float height=(row+.5f)*tile/h-shore(col*tile+tile/2);
            if(height>.025f)behind=max(0.f,behind+vertical*1.52f-.52f);
            float water=(1-.99f*vertical)*ease(5,38,level/n)*ease(3.2f,1.f,behind);
            matte.at(col,row)={water,ease(5,21,dx/n),0};
          }
        }
        for(int i=0;i<w;++i){
            float water=shore(i);
            for(int j=max(0,int((water-.38f)*h));j<h;++j){
                auto q=p+(j*w+i)*3; auto c=read(q);
                float y=(j+.5f)/h-water;
                float l=c.gray();
                Color mask=matte.sample((i+.5f)/tile-.5f,(j+.5f)/tile-.5f);
                float open=y<=0?0:mask.r;
                if(open<.995f&&l>=93){
                    unsigned z=(i/size)+1349u*(j/size);
                    float twinkle=.5f+.5f*std::cos(t*(4+9*rnd(z))+14*rnd(z+9319));
                    float g=ease(93,163,l)*ease(-.35f,-.19f,y)*mask.g;
                    c=c*(1+.39f*g*strength*(twinkle-.5f)*(1-open));
                }
                if(open>.015f){
                    auto a=surface(i,y);
                    int col=std::clamp(int(a.sx),0,w-1);
                    auto horizon=light[col];
                    float cone=bell((a.sx-center*w)/(.061f*h+y*.28f));
                    float wgt=a.weight*strength*open;
                    float sparkle=wgt*(.30f*a.glint+.115f*sq(a.brightness));
                    Color glow=horizon*sparkle+Color{255,227,159}*((.17f+.83f*cone)*a.glint*wgt);
                    c=c*(1+wgt*(.42f*a.sy+.19f*(a.brightness-.62f)));
                    add(q,c,glow);
                }else store(q,c);
            }
        }
    }
};

struct Shell {
    float x,y,t,radius,power;
    unsigned seed;
    Color flame;
};
struct Fireworks {
    int w,h;
    float scale,t;
    Image film;
    Water water;
    std::vector<Shell> shells;
    std::vector<float> horizon;
    Fireworks(unsigned char *p,int width,int height,float sec,float base,float cx,float line,float bend)
        :w(width),h(height),scale(height/1080.f),t(sec),film(w,h),
         water(p,w,h,line,bend,sec,cx),horizon(w){
        // Keep sparks behind the buildings. Search for coherently lit facades,
        // using a running threshold so that isolated stars do not form a matte.
        int rad=max(1,h/500);
        std::vector<int> crest(w);
        for(int i=0;i<w;++i){
            int top=int(unit(water.shore(i)-.08f)*h);
            int signal=0;
            for(int j=h/7;j<top;++j){
                auto c=read(p+(j*w+i)*3);
                bool window=(c.gray()>101||c.r>124||c.g>132);
                signal=window?signal+2:max(0,signal-1);
                if(signal>=2*rad){top=max(j-rad,0);break;}
            }
            crest[i]=top;
        }
        for(int i=0;i<w;++i){
            int q=crest[i];
            for(int j=max(0,i-rad*2);j<=min(w-1,i+rad*2);++j)q=min(q,crest[j]);
            horizon[i]=float(q)/h;
        }
        auto launch=[&](float offset,float dy,float r,float start,float amp,unsigned seed,Color hue){
            float a=t-start;
            if(a<-.34f||a>=1.85f)return;
            shells.push_back({(cx+offset)*w,(base+dy)*h,a,r*h,amp,seed,hue});
        };
        launch(0,0,.242f,.30f,1.02f,198,{255,127,18});
        launch(-.308f,.035f,.165f,.49f,.80f,319,{255,96,40});
        launch(.312f,-.039f,.183f,.60f,.92f,841,{255,169,49});
        launch(.128f,.018f,.133f,.81f,.61f,717,{255,108,48});
        launch(-.112f,-.075f,.142f,.89f,.76f,89,{255,223,141});
        launch(-.385f,.012f,.123f,1.10f,.64f,620,{255,193,99});
        launch(.394f,.036f,.142f,1.15f,.62f,363,{255,145,76});
        if(t>1.1f)for(int k=max(0,int((t-3.6f)*3));k<(t-1.1f)*3;++k)
            launch((rnd(2*k)-.5f)*.79f,.08f*rnd(k+849)-.04f,.159f+.057f*rnd(k+940),
                1.49f+k/3.f,.77f,k+598,{255,158,63});
    }
    void draw(const Shell &s){
        float a=s.t;
        const Color ivory{255,242,200};
        Color gold=s.flame;
        float q=scale*s.power;
        // A rising trail with small embers that drift from the bright core.
        if(a<.16f){
            int col=std::clamp(int(s.x),0,w-1);
            float rise=water.shore(col)*h-s.y-.01f*h;
            float slope=.103f*(rnd(s.seed+1)-.5f);
            auto trace=[&](float age){
                float r=-age/.312f;
                return std::pair<float,float>{s.x+slope*r*h,s.y+rise*r*(.68f+.32f*r)};
            };
            for(int k=0;k<85;++k){
                float j=min(.0f,a)-.0021f*k;
                auto v=trace(j),u=trace(j-.0021f);
                float amp=bell((a-j)*11)*s.power;
                film.streak(v.first,v.second,u.first,u.second,1.72f*scale,gold*(2.5f*amp),gold*(1.72f*amp));
                float n=h*.032f*(rnd(s.seed+k)-.5f)*(k/85.f);
                film.dot(v.first+n,v.second,q*1.8f,q*3,gold*(2*amp));
            }
            if(a<0){
                auto v=trace(a);
                film.dot(v.first,v.second,6*q,9*q,ivory*7);
                film.dot(v.first,v.second,23*q,36*q,gold*.66f);
                return;
            }
        }
        float flash=bell(a/.046f);
        film.dot(s.x,s.y,34*q,34*q,ivory*(flash*4.5f));
        film.dot(s.x,s.y,113*q,119*q,gold*(flash*.62f));
        film.dot(s.x,s.y,146*q,3*q,ivory*flash);
        // Two concentric shells distributed on a sphere. Drag reduces radial
        // speed, gravity pulls down the tips, and depth affects focus and scale.
        int count=s.seed==198?368:164;
        for(int k=0;k<count;++k){
            unsigned z=s.seed*16407+k*31;
            float angle=rnd(z)*tau;
            float depth=2*rnd(z+1)-1;
            float radial=std::sqrt(max(0.f,1-depth*depth));
            bool inner=(k%5==0);
            float vel=(.77f+.34f*rnd(z+2))*(inner?.54f:1.f);
            float vx=std::cos(angle)*radial*vel,vy=std::sin(angle)*radial*vel;
            float drag=3.69f+.89f*rnd(z+3);
            float age=a+.018f-.019f*rnd(z+4);
            if(age<=0)continue;
            float life=(inner?.67f:1.08f)*(.82f+.57f*rnd(z+5));
            float fade=ease(life+.13f,life*.52f,age);
            if(fade<=0)continue;
            auto position=[&](float t0){
                float progress=1-std::exp(-drag*t0);
                float travel=s.radius*progress/(1-.117f*depth*progress);
                float drop=.089f*h*t0*t0*(1+.45f*rnd(z+6));
                return std::pair<float,float>{s.x+vx*travel+.011f*h*t0*t0,s.y+vy*travel+drop};
            };
            float core=(.98f+1.22f*sq(rnd(z+7)))*(1+.21f*depth)*scale;
            float amp=(.48f+.82f*rnd(z+8))*s.power*fade*ease(0,.07f,age);
            float twinkle=.44f+.66f*sq(std::cos(5*k+age*(14+27*rnd(z+9))));
            Color head=mix(gold,ivory,.16f+.37f*rnd(z+10));
            if(inner)head=mix(head,Color{255,64,46},.53f);
            float exposure=(.49f+.37f*rnd(z+11))*(inner?.47f:1.f);
            float track=min(exposure,age);
            int n=std::clamp(int(track*71)+1,2,46);
            auto last=position(age);
            Color prev=head*(amp*twinkle*6);
            film.dot(last.first,last.second,core*1.32f,core*1.32f,head*(7.f*amp*twinkle));
            if(k%7==0)film.dot(last.first,last.second,core*6,core*6,head*(.67f*amp));
            for(int j=1;j<=n;++j){
                float lag=track*j/n,now=age-lag;
                auto curr=position(now);
                float b=lag/exposure;
                float intensity=amp*sq(1-b)*(.71f+3.84f*sq(rnd(z+100+int(now*81))));
                intensity*=.35f+.79f*ease(0,.079f,now);
                auto cinnamon=gold*Color{1,.56f,.24f};
                Color tail=mix(cinnamon,head,bell(24*lag))*intensity;
                film.streak(last.first,last.second,curr.first,curr.second,core*(1.03f-.43f*b),prev,tail);
                // Embers shed from the travelled path, retaining a small
                // fraction of its horizontal velocity as they cool and descend.
                if(j%2==1){
                    unsigned v=z+303*unsigned(now*117);
                    float jitter=lag*s.radius*.134f;
                    float dx=jitter*(rnd(v)-.41f),dy=jitter*(rnd(v+1)-.52f)+lag*lag*.096f*h;
                    float bright=unit(1-b)*sq(rnd(v+2))*amp*3;
                    film.dot(curr.first+dx,curr.second+dy,1.1f*scale,1.6f*scale,gold*(2*bright));
                }
                last=curr;prev=tail;
            }
        }
    }
    void finish(unsigned char *p,float strength){
        for(auto &s:shells)draw(s);
        auto soft=film.bloom(4),glow=soft.bloom(4),wide=glow.bloom(3);
        Image fog(wide.w*5,wide.h*5);
        for(int j=0;j<fog.h;++j)for(int i=0;i<fog.w;++i){
            float x=(i+.5f)*w/fog.w,y=(j+.5f)*h/fog.h;
            float u=x/h-.053f*t,v=y/h+.021f*t;
            float density=.12f+.84f*cloud(17*u,21*v,t*.92f);
            Color air{};
            for(const auto &s:shells){
                if(s.t<0)continue;
                float dx=(x-s.x)/s.radius,dy=(y-s.y)/s.radius;
                float shell=std::exp(-.76f*(dx*dx+dy*dy));
                float flash=.76f*bell(s.t/.094f);
                float mist=(.18f+.09f*ease(0,.23f,s.t))*ease(1.46f,.41f,s.t);
                air+=s.flame*(s.power*shell*(flash+mist*density));
            }
            fog.at(i,j)=air;
        }
        for(int i=0;i<w;++i){
            float line=water.shore(i),rim=horizon[i];
            for(int j=0;j<h;++j){
                auto pix=p+(j*w+i)*3;
                Color base=read(pix),c{};
                float y=(j+.5f)/h;
                if(y<line){
                    float sky=ease(rim+.001f,rim-.002f,y);
                    float heat=.18f+.82f*sky;
                    Color haze=fog.sample((i+.5f)*fog.w/w-.5f,(j+.5f)*fog.h/h-.5f)*heat;
                    if(y<rim+.14f){
                        c=film.at(i,j)*sky;
                        c+=soft.sample(i*.25f,j*.25f)*(.68f*heat);
                        c+=glow.sample(i*.0625f,j*.0625f)*(.67f*heat);
                        c+=wide.sample(i/48.f,j/48.f)*(.38f*heat);
                    }
                    c+=haze;
                    c=c*(1-.65f*ease(0,.22f,y-rim));
                }else{
                    float dist=y-line;
                    auto a=water.surface(i,dist);
                    float reflection=line-dist*2.15f+a.sy*.55f;
                    float u=a.sx,v=reflection*h;
                    auto lights=glow.sample(u/16,v/16)*1.82f+wide.sample(u/48,v/48)*.77f;
                    Color sea=water.light[std::clamp(int(a.sx),0,w-1)];
                    c+=sea*((.22f*a.glint+.061f*sq(a.brightness))*a.weight);
                    c+=lights*(a.weight*ease(line,line-.13f,reflection)*
                        (.23f+sq(a.brightness)+2.5f*a.glint));
                    base=base*(1+(.32f*a.sy+.19f*(a.brightness-.66f))*strength*a.weight);
                }
                // Colorimetric highlight compression only near saturation.
                c=c*strength;
                auto radiance=[](float original,float inc){
                    float v=original+inc;
                    if(v<220||inc<1)return v;
                    return max(original,255.f-1225.f/(v-185.f));
                };
                store(pix,{radiance(base.r,c.r),radiance(base.g,c.g),radiance(base.b,c.b)});
            }
        }
    }
};
} // namespace fx

// apex is the waterline for harbor, the first burst center for fireworks,
// the rim of the vessel for mist, or the main light for rain. Coordinates
// are fractions of frame width/height. bend is the waterline sag at edges.
inline void apply(unsigned char* rgb,int w,int h,const std::string &effect,
                  int frame,int count,double fps,double apex,double x,double power,
                  double water=.70,double bend=0){
    if(!rgb||w<8||h<8||frame<0||count<=0||fps<=0||power<=0)return;
    float t=frame/float(fps),cx=fx::unit(x),y=fx::unit(apex),gain=std::min(2.,power);
    if(effect=="mist")fx::steam(rgb,w,h,t,y,cx,gain);
    else if(effect=="rain")fx::rainfall(rgb,w,h,t,y,cx,gain);
    else if(effect=="harbor")fx::Water(rgb,w,h,y,bend,t,cx).harbor(rgb,gain);
    else if(effect=="fireworks"){
        float seconds=count/float(fps);
        if(seconds<1.05f)t*=std::min(6.f,1.05f/seconds);
        fx::Fireworks(rgb,w,h,t,y,cx,fx::unit(water),bend).finish(rgb,gain);
    }
}
} // namespace atmosphere
