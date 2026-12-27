#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace canvas {
using RGB=uint32_t;
struct Paint {
    RGB color=0;
    int opacity=0;
};
struct Rect {
    int x,y,w,h;
    bool contains(int px,int py) const {return px>=x&&py>=y&&px<x+w&&py<y+h;}
    int cx()const{return x+w/2;}
    int cy()const{return y+h/2;}
};
inline RGB blend(RGB a,RGB b,int k) {
    if(k>=255)return b;
    if(k<=0)return a;
    const RGB mask=0xff00ff;
    return (((a&mask)*(256-k)+(b&mask)*k)>>8&mask) |
        (((a&0xff00)*(256-k)+(b&0xff00)*k)>>8&0xff00);
}
struct Raster {
    explicit Raster(int width=1280,int height=800): W(width),H(height) {}
    const int W,H;
    bool darkChrome=false; // read by system painters only, never by blit or pixel primitives
    Rect clip{0,0,W,H};
    std::vector<RGB> pixels=std::vector<RGB>(W*H);
    struct Glyph {uint16_t advance; uint8_t alpha[64*64];};
    std::unordered_map<unsigned,Glyph> type;
    bool openType(const char* path);
    void dot(int x,int y,RGB col,int opacity=255){
        if(unsigned(x)<unsigned(W)&&unsigned(y)<unsigned(H)&&clip.contains(x,y)){
            auto& dst=pixels[y*W+x];dst=blend(dst,col,opacity);
        }
    }
    void line(int x,int y,int x2,int y2,RGB color,float thickness=2);
    // Content coordinates retain fractions until pixel coverage is evaluated.
    void segment(double x1,double y1,double x2,double y2,double width,Paint stroke);
    void rounded(double cx,double cy,double w,double h,double radius,double radians,
                 Paint fill,Paint stroke,double width);
    void box(Rect r,RGB col,int radius=0,int alpha=255);
    void shade(Rect r,int softness,int darkness);
    void voxel(int x,int y,int size,int z,RGB col);
    void text(const std::string& s,int x,int y,int size,RGB col,int align=0,bool bold=false,
              int opacity=255,double radians=0);
    void blit(Rect r,const RGB* img,int iw,int ih,int step=0,int alpha=255,bool shade=true);
};
}
