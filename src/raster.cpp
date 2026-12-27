#include "raster.hpp"
#include <cstdio>
namespace canvas {
bool Raster::openType(const char* path) {
    auto f=std::fopen(path,"rb");
    if(!f)return false;
    uint16_t key[2];
    while(std::fread(key,sizeof key,1,f)){
        auto& g=type[key[0]+key[1]*65536u];
        if(std::fread(&g,sizeof(Glyph),1,f)!=1){std::fclose(f);return false;}
    }
    std::fclose(f);return type.size()>190;
}

void Raster::text(const std::string& s,int x,int y,int size,RGB col,int align,bool bold,
                  int opacity,double radians) {
    if(opacity<=0||clip.w<=0||clip.h<=0)return;
    // Input has passed UTF-8 validation. Unsupported code points need a fallback.
    const int k=std::max(size,8);
    std::vector<const Glyph*> glyphs;
    int advance=0;
    for(size_t i=0;i<s.size();){
        unsigned cp=(unsigned char)s[i++];
        if(cp>=128){
            int n=cp<224?1:cp<240?2:3;cp&=(1u<<(6-n))-1;
            while(n-- && i<s.size())cp=cp*64+(s[i++]&63);
        }
        auto g=type.find((cp>65535?'?':cp)+65536u*bold);
        if(g==type.end())g=type.find('?');
        if(g==type.end())continue;
        advance+=g->second.advance;
        glyphs.push_back(&g->second);
    }
    const float step=k/48.f;
    float pen=x-align*advance*step/128.f;
    const double cs=std::cos(radians),sn=std::sin(radians);
    for(const auto* g:glyphs){
        int edge=(64*k+47)/48;
        int left=int(std::round(pen-6*step)),top=y-int(32*step+.5f);
        pen+=g->advance*step/64;
        if(radians!=0){
            // Inverse-map the four subpixel samples into the original glyph mask.
            double u=left-x+edge*.5,v=top-y+edge*.5;
            double cx=x+cs*u-sn*v,cy=y+sn*u+cs*v;
            double span=(std::abs(cs)+std::abs(sn))*edge*.5+1;
            const int right=std::min(clip.x+clip.w,int(cx+span));
            const int bottom=std::min(clip.y+clip.h,int(cy+span));
            for(int j=std::max(clip.y,int(cy-span));j<bottom;++j)
                for(int i=std::max(clip.x,int(cx-span));i<right;++i){
                    int sum=0;
                    for(double b:{.25,.75})for(double a:{.25,.75}){
                        double dx=i+a-x,dy=j+b-y;
                        int tx=int(std::floor((cs*dx+sn*dy+x-left)/step));
                        int ty=int(std::floor((cs*dy-sn*dx+y-top)/step));
                        if(unsigned(tx)<64&&unsigned(ty)<64)sum+=g->alpha[ty*64+tx];
                    }
                    if(sum)dot(i,j,col,(sum*opacity+510)/1020);
                }
            continue;
        }
        int right=std::min(edge,clip.x+clip.w-left),bottom=std::min(edge,clip.y+clip.h-top);
        for(int j=std::max(0,clip.y-top);j<bottom;j++)for(int i=std::max(0,clip.x-left);i<right;i++){
            // Box filter a supersampled coverage mask, never the photo or the voxel grid.
            int u=(i*4+1)*12/k,v=(j*4+1)*12/k;
            if(u>=64||v>=64)continue;
            int a=std::min(63,(i*4+3)*12/k),b=std::min(63,(j*4+3)*12/k);
            int coverage=(g->alpha[v*64+u]+g->alpha[v*64+a]+g->alpha[b*64+u]+g->alpha[b*64+a])/4;
            if(coverage)dot(left+i,top+j,col,(coverage*opacity+127)/255);
        }
    }
}

static int coverage(double distance,int opacity){
    return int(std::clamp(.5-distance,0.,1.)*opacity+.5);
}

void Raster::segment(double x1,double y1,double x2,double y2,double width,Paint stroke){
    if(stroke.opacity<=0||width<=0)return;
    const double dx=x2-x1,dy=y2-y1,len2=dx*dx+dy*dy,r=width*.5;
    const int y0=std::max(clip.y,int(std::floor(std::min(y1,y2)-r-1)));
    const int yEnd=std::min(clip.y+clip.h,int(std::ceil(std::max(y1,y2)+r+1)));
    // Intersect each scanline with the thick segment before testing coverage.
    for(int j=y0;j<yEnd;++j){
        const double y=j+.5-y1;
        double low=0,high=1;
        if(dy!=0){
            low=std::clamp((y-r-1)/dy,0.,1.);
            high=std::clamp((y+r+1)/dy,0.,1.);
        }
        const double a=x1+low*dx,b=x1+high*dx;
        const int x0=std::max(clip.x,int(std::floor(std::min(a,b)-r-1)));
        const int xEnd=std::min(clip.x+clip.w,int(std::ceil(std::max(a,b)+r+1)));
        for(int i=x0;i<xEnd;++i){
            const double x=i+.5-x1;
            const double t=len2>0?std::clamp((x*dx+y*dy)/len2,0.,1.):0.;
            const double u=x-dx*t,v=y-dy*t;
            dot(i,j,stroke.color,coverage(std::sqrt(u*u+v*v)-r,stroke.opacity));
        }
    }
}

void Raster::rounded(double cx,double cy,double w,double h,double radius,double radians,
                     Paint fill,Paint stroke,double width){
    if((!fill.opacity&&!stroke.opacity)||w<=0||h<=0)return;
    const double cs=std::cos(radians),sn=std::sin(radians),half=width*.5;
    const double spanX=std::abs(cs)*w*.5+std::abs(sn)*h*.5+half+1;
    const double spanY=std::abs(cs)*h*.5+std::abs(sn)*w*.5+half+1;
    const int x0=std::max(clip.x,int(std::floor(cx-spanX)));
    const int y0=std::max(clip.y,int(std::floor(cy-spanY)));
    const int xEnd=std::min(clip.x+clip.w,int(std::ceil(cx+spanX)));
    const int yEnd=std::min(clip.y+clip.h,int(std::ceil(cy+spanY)));
    const double rx=w*.5-radius,ry=h*.5-radius;
    for(int j=y0;j<yEnd;++j)for(int i=x0;i<xEnd;++i){
        const double x=i+.5-cx,y=j+.5-cy;
        const double u=std::abs(cs*x+sn*y)-rx,v=std::abs(cs*y-sn*x)-ry;
        // Signed distance to a rounded box. A disk is the rx=ry=0 case.
        const double d=(u>0&&v>0?std::sqrt(u*u+v*v):std::max(u,v))-radius;
        if(fill.opacity&&d<.5)dot(i,j,fill.color,coverage(d,fill.opacity));
        if(stroke.opacity&&std::abs(d)<half+.5)
            dot(i,j,stroke.color,coverage(std::abs(d)-half,stroke.opacity));
    }
}

void Raster::box(Rect r,RGB col,int radius,int alpha){
    int l=std::max({r.x,0,clip.x}),end=std::min({W,r.x+r.w,clip.x+clip.w});
    if(l>=end||r.h<=0)return;
    radius=std::min({radius,r.w/2,r.h/2});
    for(int j=std::max({0,r.y,clip.y});j<std::min({H,r.y+r.h,clip.y+clip.h});j++){
        int inset=0;
        if(radius){
            float d=std::max(.0f,radius-.5f-std::min(j-r.y,r.y+r.h-1-j));
            if(d>0){
                float offset=radius-std::sqrt(radius*radius-d*d);
                inset=int(std::ceil(offset));
                const int a=int((inset-offset)*alpha);
                dot(r.x+inset-1,j,col,a);dot(r.x+r.w-inset,j,col,a);
            }
        }
        auto row=pixels.data()+j*W;
        int x=std::max(l,r.x+inset), stop=std::min(end,r.x+r.w-inset);
        if(x>=stop)continue;
        if(alpha==255)std::fill(row+x,row+stop,col);
        else for(;x<stop;x++)row[x]=blend(row[x],col,alpha);
    }
}

void Raster::line(int x,int y,int u,int v,RGB col,float size){
    float dx=u-x,dy=v-y,length=std::max(1.f,dx*dx+dy*dy);
    int pad=int(size*.5f)+1;
    for(int j=std::min(y,v)-pad;j<=std::max(y,v)+pad;j++)
        for(int i=std::min(x,u)-pad;i<=std::max(x,u)+pad;i++){
            float t=std::clamp(((i-x)*dx+(j-y)*dy)/length,0.f,1.f);
            float a=i-x-dx*t,b=j-y-dy*t;
            float coverage=size*.5f+.5f-std::sqrt(a*a+b*b);
            if(coverage>0)dot(i,j,col,int(coverage*255));
        }
}

void Raster::shade(Rect r,int soft,int opacity){
    // Rounded distance falloff with a transparent core hidden by the surface.
    const int k=std::min({soft/2,r.h/2,r.w/2});
    for(int y=std::max(0,r.y-soft);y<std::min(H,r.y+r.h+soft);y++){
        int dy=std::max({0,r.y+k-y,y-r.y-r.h+k});
        for(int x=std::max(0,r.x-soft);x<std::min(W,r.x+r.w+soft);x++){
            int dx=std::max({0,r.x+k-x,x-r.x-r.w+k});
            // In the horizontal span the distance depends only on y. Avoid
            // a square root and a bounds check per pixel on long shadows.
            if(!dx){
                const int end=std::min(W,r.x+r.w-k+1);
                if(dy&&y>=clip.y&&y<clip.y+clip.h){
                    const float falloff=1-(std::sqrt(float(dy*dy))-k)/soft;
                    if(falloff>0){
                        const int a=int(opacity*std::min(1.f,falloff*falloff));
                        const int stop=std::min(end,clip.x+clip.w);
                        auto* row=pixels.data()+size_t(y)*W;
                        for(int i=std::max(x,clip.x);i<stop;++i)row[i]=blend(row[i],0x21426c,a);
                    }
                }
                x=end-1;
                continue;
            }
            float falloff=1-(std::sqrt(float(dx*dx+dy*dy))-k)/soft;
            if(falloff>0)dot(x,y,0x21426c,int(opacity*std::min(1.f,falloff*falloff)));
        }
    }
}
void Raster::voxel(int x,int y,int sz,int z,RGB col){
    z=std::max(0,z);
    const int dx=(z+1)/3, top=y-z, left=x-dx;
    if(z){
        const RGB side=blend(col,0x153568,76), front=blend(col,0x214172,47);
        for(int j=z;j>0;--j)
            box({left+dx*j/z,top+j,sz,sz},side,1);
        for(int j=0;j<z;j++)box({left+j*dx/z,top+sz+j,sz-1,1},front);
    }
    box({left,top,sz,sz},col,sz>9?2:1);
    if(sz>5){
        box({left+1,top,sz-2,1},0xffffff,0,122);
        box({left,top+1,1,sz-2},0xffffff,0,70);
        box({left+1,top+1,sz-2,sz/3},0xffffff,1,20);
    }
}

void Raster::blit(Rect r,const RGB* img,int iw,int ih,int s,int alpha,bool shadeBottom) {
    if(!img||iw<=0||ih<=0||r.w<=0||r.h<=0)return;
    float q=std::min(float(iw)/r.w,float(ih)/r.h);
    float ox=(iw-r.w*q)*.5f,oy=(ih-r.h*q)*.5f;
    for(int y=std::max(0,-r.y);y<std::min(r.h,H-r.y);y++){
        int cut=s?std::max(0,2-y/s)*s:0;
        int right=s?std::max(0,2-(r.h-1-y)/s)*s:0;
        const float fy=std::clamp(oy+(y+.5f)*q-.5f,0.f,float(ih-1));
        int j=int(fy),b=int((fy-j)*255);
        int shadow=shadeBottom?std::max(0,y*450/r.h-315):0;
        auto row=img+j*iw,next=img+std::min(ih-1,j+1)*iw;
        for(int x=std::max(cut,-r.x);x<std::min(r.w-right,W-r.x);x++){
            float fx=std::clamp(ox+(x+.5f)*q-.5f,0.f,float(iw-1));
            int i=int(fx),a=int((fx-i)*255),n=std::min(iw-1,i+1);
            RGB col=blend(blend(row[i],row[n],a),blend(next[i],next[n],a),b);
            auto& dst=pixels[(r.y+y)*W+r.x+x];
            dst=blend(dst,blend(col,0x02152b,shadow),alpha);
        }
    }
}
}
