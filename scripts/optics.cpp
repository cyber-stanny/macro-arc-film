// Per-frame lighting, particles and typography. No camera oscillation.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "atmosphere.hpp"
using Byte=unsigned char;
using std::max;
using std::min;
static inline float clamp01(float x){return min(1.f,max(0.f,x));}
static inline float sq(float x){return x*x;}
static inline float gaussian(float x){return std::exp(-x*x);}
static inline float ease(float x){x=clamp01(x);return x*x*(3.f-2.f*x);}
static inline float random01(uint32_t a){
 a^=a>>16; a*=0x7feb352du; a^=a>>15; a*=0x846ca68bu; a^=a>>16;return float(a>>8)*(1.f/16777216);
}
static inline Byte byte(float x){return static_cast<Byte>(std::clamp(x+.5f,0.f,255.f));}
static inline void light(Byte *p,float power,float warm){
 float t[3]={.61f+.39f*warm,.85f-.18f*warm,1-.68f*warm};
 for(int k=0;k<3;k++)p[k]=byte(p[k]+(255.f-p[k])*(1.f-1.f/(1.f+power*t[k])));
}
struct Screen{
 Byte *p;int w,h;
 void point(float x,float y,float r,float power,float warm,float dy=1){
   float hr=max(.75f,r*dy); r=max(.75f,r);
   int left=max(0,int(x-2*r)),right=min(w,int(x+2*r+1));
   for(int j=max(0,int(y-2*hr));j<min(h,int(y+2*hr+1));++j){
     float a=sq((j-y)/hr);
     for(int i=left;i<right;++i){
       float d=a+sq((i-x)/r);
       if(d<4)light(p+3*(j*w+i),power*std::exp(-1.56f*d),warm);
     }
   }
 }
 void star(float x,float y,float s,float gain,float warm){
   point(x,y,s*.49f,.48f*gain,warm);
   point(x,y,s*.167f,1.98f*gain,warm);
   point(x,y,s*.046f,6.3f*gain,warm);
   point(x,y,s*1.25f,.52f*gain,warm,.0062f);
   point(x,y,s*.0048f,.37f*gain,warm,44.f);
 }
};
// A continuous stream lights a shallow elliptical wave train. Its specular
// response travels out from the impact; the cup, menu and camera never move.
static void pour(Screen s,float cx,float cy,float t,float gain,float hit){
 const int h=s.h,w=s.w;
 for(int j=0;j<min(h,int((cy+.28f)*h));++j){
   float y=j/float(h)-cy;
   for(int i=0;i<w;++i){
     float x=(i-cx*w)/h;
     Byte *p=s.p+3*(j*w+i);
     if(y<0&&std::abs(x)<.045f){
       float stripe=.009f*sinf(29*y-22*t)+.005f*cosf(17*y-18*t);
       float lum=gaussian((x-stripe+.006f)*150.f)*(.23f+.17f*sinf(68*y-61*t));
       light(p,gain*lum,1);
     }
     if(y<-.039f||std::abs(x)>.89f)continue;
     float v=y*3.5f;
     float r=sqrtf(x*x+v*v+.0003f);
     float envelope=ease((y+.039f)/.044f)*ease((.86f-r)/.45f);
     float q=67*r-29*t+.42f*sinf(x*34+7*t)+.39f*cosf(59*y-11*t);
     float wave=sinf(q)+.36f*sinf(28*r-16*t);
     float shade=1.f+.118f*gain*wave*envelope;
     for(int c=0;c<3;++c)p[c]=byte(p[c]*shade);
     float spec=gaussian(5*(wave-.93f))*(.1f+.86f*gaussian((x+.13f)*3));
     light(p,spec*envelope*gain*(.48f+.42f*hit),.91f);
   }
 }
 for(int i=0;i<94;++i){
   unsigned a=119*i+51;
   float u=random01(a),z=random01(a+1),l=t*(1.78f+1.3f*z)+u;
   l-=floorf(l);
   float x=(random01(a+2)-.5f)*.41f*l,y=.02f*l-(.012f+.136f*sq(z))*4*l*(1-l);
   s.point(w*cx+h*x,cy*h+h*y,h*(.00087f+.0018f*z),gain*(.15f+.95f*sq(z))*ease(6*l)*ease(5-5*l),1);
 }
}
// Coordinates are width/height fractions, bend is the vertical drop from crest to edge.
extern "C" void animate(Byte *rgb,int w,int h,const char *style,int frame,int n,
 double fps,double apex,double x0,double strength,double water,double bend,double accent){
 const std::string fx(style);
 if(fx=="none")return;
 float t=frame/float(max(1,n-1)),power=strength,cy=apex,cx=x0,hit=accent;
 Screen s{rgb,w,h};
 if(fx=="mist"||fx=="pour"||fx=="harbor"||fx=="fireworks"||fx=="rain"||fx=="dawn"){
    std::string scene=fx=="dawn"?"harbor":fx=="pour"?"mist":fx;
    atmosphere::apply(rgb,w,h,scene,frame,n,fps,fx=="dawn"?water:apex,x0,strength,water,bend);
    if(fx=="pour"){pour(s,cx,cy,frame/fps,power,hit);return;}
    if(fx!="dawn"&&fx!="mist")return;
 }
 bool rise=fx=="dawn",steam=fx=="embers",spray=fx=="spray",night=fx=="neon";
 float q=t*.67f+.33f*ease(t);
 float focus=rise?cx:-.085f+1.17f*q;
 float crest=cy+bend*sq(2*(focus-cx));
 float warm=(spray?.08f:1.f);
 if(!rise){
   for(int j=0;j<h;++j){
      float v=j/float(h);
      for(int i=0;i<w;++i){
         float u=i/float(w),delta=u-focus+.085f*(v-cy);
         if(std::abs(delta)>.42f)continue;
         Byte *p=rgb+3*(j*w+i);
         float L=(.30f*p[0]+.57f*p[1]+.13f*p[2])/255.f;
         float depth=v-(cy+bend*sq(2*(u-cx)));
         float band=gaussian(delta*6.8f)+.27f*gaussian((delta+.148f)*25.f);
         float sheen=clamp01((L-.13f)*1.7f)*(.26f+.74f*gaussian(depth*2.3f));
         float rim=gaussian(depth*60.f);
         if(night){
           int channel=frame<int(n*.52)?2:0;
           p[channel]=byte(p[channel]+125*band*L*power);
         }
         float fill=fx=="mist"?.65f:1.f;
         light(p,(.69f*sheen+.34f*rim)*band*power*(.8f+hit*.33f)*fill,warm);
      }
   }
 }
 if(rise){
    s.star(w*focus,h*cy,h*(.205f+.12f*q),power*(.29f+.61f*q+1.35f*hit),1);
    for(int k=0;k<16;++k){
      float phi=.3926991f*k+.024f*q;
      float len=h*(k%2?.094f:.184f)*(.55f+q+.87f*hit);
      float dx=cosf(phi),dy=sinf(phi);
      for(int r=0;r<int(len);r+=2){
        float d=r/len,rad=h*(.0012f+d*.0056f);
        float a=.56f*power*sq(1-d)*(.55f+hit+.65f*q)/rad;
        s.point(w*focus+dx*r,h*cy+dy*r,rad,a,1);
      }
    }
 }else if(fx=="glint"||spray){
    s.star(w*focus,h*crest,h*.157f,power*(.39f+hit*.53f),warm);
 }
 if(spray||steam||rise){
   int count=steam?770:spray?1050:124;
   for(int i=0;i<count;++i){
     unsigned key=i*33+537;
     float u=random01(key)*1.17f-.09f;
     float z=random01(key+1);
     float tau=t*(.66f+.48f*z)+random01(key+2);tau-=floorf(tau);
     float life=ease(tau/.12f)*ease((1-tau)/.24f);
     float y=cy+bend*sq(2*(u-cx));
     if(rise){y=y+random01(key+5)*.39f;u=cx+(u-.5f)*.79f;}
     else if(steam){
        u+=.057f*sinf(6*tau+float(i)*8.f)+.16f*tau;
        y+=.22f-(.31f+.36f*z)*tau;
     }else{
        y-=.025f+(.018f+.31f*sq(random01(key+7)))*4.f*tau*(1.f-tau);
        u+=.19f*tau*(.3f+z);
     }
     float r=(.00048f+.0022f*sq(z))*h;
     float a=(.16f+2.64f*sq(random01(key+8)))*life*power;
     if(rise)a*=.6f*sq(sinf(27.f*frame/fps+float(i)));
     if(z>.925f){r*=4.2f;a*=.117f;}
     s.point(w*u,h*y,r,a,warm,steam?1.58f:1);
   }
 }
}
// Opacity mask for the two-line titles. Keep type independent of scene motion.
extern "C" void caption(Byte *rgb,int w,int h,const Byte *mask,const Byte *shadow,
 int mw,int mh,int y,float alpha,int dark,int end){
 int left=(w-mw)/2,top=y-mh/2;
 for(int j=max(0,-top);j<min(mh,h-top);++j){
  for(int i=max(0,-left);i<min(mw,w-left);++i){
    int index=j*mw+i;
    float a=mask[index]*alpha/255.f;
    float b=end?0:alpha*(.87f*shadow[index]/255.f+
        (dark?.106f:.221f)*gaussian((i-.5f*mw)/(mw*.462f))*gaussian((j-.5f*mh)/(.32f*mh)));
    b=clamp01(b)*ease(min(i,mw-1-i)*9.f/mw);
    Byte *p=rgb+3*((j+top)*w+i+left);
    for(int k=0;k<3;k++){
      float ink=dark?(end?16:42-6*k):(end?247:255-5*k);
      p[k]=byte((p[k]*(1-b)+(dark?247:9)*b)*(1-a)+ink*a);
    }
  }
 }
}
// Ink is black on white. The mask grows in writing order and never rolls back.
extern "C" void title(Byte *rgb,int w,int h,const Byte *ink,int iw,int ih,int count,
 float progress,float fade,int inverse,float top){
 float paper=inverse?247:9, color=inverse?13:248;
 if(fade>=1)std::fill(rgb,rgb+3*w*h,Byte(paper));
 else for(int i=0;i<3*w*h;++i)rgb[i]=byte(rgb[i]*(1-fade)+paper*fade);
 int x0=iw,y0=ih,x1=-1,y1=-1;
 for(int y=0;y<ih;y++)for(int x=0;x<iw;x++){
    if(ink[y*iw+x]>75){x0=min(x0,x);x1=max(x1,x);y0=min(y0,y);y1=max(y1,y);}
 }
 if(x1<=x0||y1<=y0)return;
 float scale=min(.80f*w/(x1-x0+1),.708f*h/(y1-y0+1));
 float left=(w-scale*(x1-x0+1))*.5f,yoff=h*top-.5f*scale*(y1-y0+1);
 float glyphW=1.f/max(1,count);
 for(int j=0;j<h;++j){
   float v=(j-yoff)/scale+y0;
   if(v<0||v>=ih-1)continue;
   for(int i=0;i<w;++i){
     float u=(i-left)/scale+x0;
     if(u<0||u>=iw-1)continue;
     int x=int(u),y=int(v);
     auto p=ink+y*iw+x;float a=u-x,b=v-y;
     float m=(p[0]*(1-a)*(1-b)+p[1]*a*(1-b)+p[iw]*(1-a)*b+p[iw+1]*a*b)/255.f;
     if(m<.014f)continue;
     if(progress<1.f){
       float xx=clamp01((u-x0)/(x1-x0+.1f)),yy=clamp01((v-y0)/(y1-y0+.1f));
       float k=min(float(count-1),floorf(xx/glyphW)),gx=xx/glyphW-k;
       float f=.59f*yy+.24f*gx+.065f*sinf(7*yy+gx*2)+.051f*sinf(16*yy+gx);
       float delta=progress*(count+.055f)-(k+.076f+f);
       m*=ease((delta+.05f*random01(x+y*313u))/.073f);
     }
     Byte *d=rgb+3*(j*w+i);
     for(int q=0;q<3;q++)d[q]=byte(d[q]+m*(color-d[q]));
   }
 }
}
