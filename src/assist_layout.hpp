#pragma once

// Content measurement for newly proposed assistant views only. Run on a
// private, expanded tree, before Runtime::apply assigns IDs and hit bounds.
#include "protocol_ui.hpp"
#include "workspace.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ai::assist {
namespace sizing {
using cp::Box;
using cp::Node;
using std::string;

struct Footprint {
    double left,top,right,bottom;
    void include(double x,double y,double radius=0) {
        left=std::min(left,x-radius); top=std::min(top,y-radius);
        right=std::max(right,x+radius); bottom=std::max(bottom,y+radius);
    }
};

// Include hidden marks and the full swept extent of moving marks. Otherwise
// toggling visibility or changing a rotation would require a new layout.
inline void includeMark(Footprint& extent,const Node& n,const cp::Mark& m,const demo::UI& ui) {
    const bool spins=!m.key.empty() && n.bindings.count("mark/"+m.key+"/rotation");
    const double radians=m.rotation*.017453292519943295;
    const double c=std::cos(radians),s=std::sin(radians);
    auto include=[&](double x,double y,double stroke) {
        const double dx=x-m.px,dy=y-m.py;
        if(spins)extent.include(m.px,m.py,std::hypot(dx,dy)+stroke);
        else extent.include(m.px+dx*c-dy*s,m.py+dx*s+dy*c,stroke);
    };
    const double edge=m.stroke=="none"?0:m.width/2;
    if(m.type=="line") {
        include(m.x,m.y,edge);
        include(m.x2,m.y2,edge);
    }else if(m.type=="circle" || m.type=="point") {
        include(m.x,m.y,m.r+edge);
    }else {
        double x=m.x,y=m.y,w=m.w,h=m.h;
        if(m.type=="text") {
            w=ui.textWidthVU(m.text,m.size);
            h=m.size*1.16;
            y-=h/2;
            x-=m.align=="center"?w/2:m.align=="right"?w:0;
        }
        for(double sx:{x,x+w})for(double sy:{y,y+h})include(sx,sy,edge);
    }
}

inline void translateMarks(Node& n,double dx,double dy) {
    for(auto& m:n.marks) {
        m.x+=dx; m.y+=dy;
        m.x2+=dx; m.y2+=dy;
        m.px+=dx; m.py+=dy;
    }
}

// Keep a label attached to its original data. Only new, adaptive graphics
// enter here. Rotations, conditional labels and all non-text marks stay put.
inline void separateLabels(Node& node,const demo::UI& ui) {
    auto& marks=node.marks;
    if(std::count_if(marks.begin(),marks.end(),[](const auto& m){return m.type=="text";})<2)return;
    std::vector<Footprint> boxes(marks.size(),{1e9,1e9,-1e9,-1e9});
    for(size_t i=0;i<marks.size();++i)includeMark(boxes[i],node,marks[i],ui);
    auto overlaps=[](Footprint a,Footprint b){
        return a.left<b.right+.125&&b.left<a.right+.125&&a.top<b.bottom+.125&&b.top<a.bottom+.125;
    };
    auto inside=[](Footprint a,Footprint b){
        return a.left>=b.left&&a.top>=b.top&&a.right<=b.right&&a.bottom<=b.bottom;
    };
    auto fixed=[&](const cp::Mark& m){
        return m.rotation!=0||(!m.key.empty()&&(node.bindings.count("mark/"+m.key+"/rotation")||
                                                node.bindings.count("mark/"+m.key+"/visible")));
    };
    // Reject moves that change the nearest point or bar, or move the
    // label across a data mark. Ties are stable in original mark order.
    auto nearest=[&](double x,double y){
        double distance=1e9;
        size_t result=marks.size();
        for(size_t j=0;j<marks.size();++j){
            auto& m=marks[j];
            if(m.type!="point"&&m.type!="circle"&&m.type!="rect")continue;
            auto b=boxes[j];
            double dx=x-std::clamp(x,b.left,b.right),dy=y-std::clamp(y,b.top,b.bottom);
            if(dx*dx+dy*dy<distance){distance=dx*dx+dy*dy;result=j;}
        }
        return result;
    };
    for(size_t i=marks.size();i-->0;){
        auto& m=marks[i];
        if(m.type!="text"||fixed(m))continue;
        auto before=boxes[i];
        size_t collision=0;
        while(collision<marks.size()&&(collision==i||marks[collision].type!="text"||
              !overlaps(before,boxes[collision])))++collision;
        if(collision==marks.size())continue;
        auto anchor=nearest(m.x,m.y);
        auto safe=[&](double dx,double dy){
            Footprint next{before.left+dx,before.top+dy,before.right+dx,before.bottom+dy};
            if(!inside(next,{0,0,double(node.box.w),double(node.box.h)}))return false;
            Footprint swept{std::min(before.left,next.left),std::min(before.top,next.top),
                            std::max(before.right,next.right),std::max(before.bottom,next.bottom)};
            for(size_t j=0;j<marks.size();++j){
                if(i==j)continue;
                auto b=boxes[j];
                if(marks[j].type=="text"){
                    if(overlaps(next,b))return false;
                    if((m.y-marks[j].y)*(m.y+dy-marks[j].y)<0&&
                       before.left<b.right&&b.left<before.right)return false;
                }else if(overlaps(swept,b)){
                    // A label may remain inside its own bar or background.
                    if(marks[j].type!="rect"||fixed(marks[j])||!inside(swept,b))return false;
                }
            }
            if(nearest(m.x+dx,m.y+dy)!=anchor)return false;
            boxes[i]=next;
            m.x+=dx;m.y+=dy;
            return true;
        };
        const int ySign=m.y<marks[collision].y?-1:1;
        const int xSign=m.x<marks[collision].x?-1:1;
        for(int k=1;k<=11;++k){
            const double step=k*.25;
            if(safe(0,ySign*step)||safe(0,-ySign*step))break;
            // Keep categorical alignment when a point or bar is present.
            if(anchor==marks.size()&&safe(xSign*step,0))break;
        }
    }
}

inline string fitGraphic(Node& n,const demo::UI& ui,int maxWidth,int pass) {
    if(n.box.w<1 || n.box.h<1 || maxWidth<1)return "graphic_overflow";
    // Keep the entire design rectangle, including intentional negative space.
    // Scale every coordinate about the same origin, never just the outer box.
    const int width=std::min(maxWidth,pass==1?42:pass==2?64:52);
    const int height=pass==1?16:pass==2?30:24;
    // On the last repair pass give crowded labels more space between
    // anchors. Keep the font at its natural size while enlarging the plot.
    const bool labels=std::any_of(n.marks.begin(),n.marks.end(),[](const auto& m){
        return m.type=="text";
    });
    const double ceiling=pass==2 && labels?1.4:1.;
    double scale=std::min({ceiling,double(width)/n.box.w,double(height)/n.box.h});
    const auto original=n.marks;
    // The design rectangle need not include labels, stroke or rotation.
    // Refit the union from source coordinates. Text has a real size floor,
    // so one proportional correction is not always enough.
    for(int fit=0;fit<4;++fit) {
        n.marks=original;
        Footprint bounds{0,0,n.box.w*scale,n.box.h*scale};
        for(auto& m:n.marks) {
            m.x*=scale; m.y*=scale; m.px*=scale; m.py*=scale;
            m.x2*=scale; m.y2*=scale;
            m.w*=scale; m.h*=scale; m.r*=scale; m.radius*=scale;
            m.width=std::max(.125,m.width*scale);
            if(m.type=="text")m.size=std::clamp(m.size*std::min(1.,scale),1.75,3.5);
            includeMark(bounds,n,m,ui);
        }
        const int w=int(std::ceil(bounds.right-bounds.left));
        const int h=int(std::ceil(bounds.bottom-bounds.top));
        if(w<=maxWidth && h<=44 && (!fit||h<=height+2)) {
            n.box.w=w; n.box.h=h;
            translateMarks(n,-bounds.left,-bounds.top);
            separateLabels(n,ui);
            return {};
        }
        scale*=std::min(double(maxWidth)/w,double(height+2)/h)*.97;
    }
    return "graphic_overflow";
}

inline int numberWidth(const demo::UI& ui,double value) {
    char text[40];
    std::snprintf(text,sizeof text,"%.6g",value);
    return ui.textWidthVU(text,1.8,true);
}

struct Measurer {
    const demo::UI& ui;
    int pass;
    using Row=std::vector<Node*>;

    string text(Node& n,int available) const {
        auto binding=n.bindings.find("text");
        bool time=binding!=n.bindings.end() && binding->second=="timeA.hms";
        double size=time?3.:ui.adaptiveTextSize(n.style,n.text);
        bool bold=time || size>2;
        const int line=int(std::ceil(size*1.16));
        // Avoid a new measurement on every tick. Live values stay on one line.
        if(binding!=n.bindings.end()) {
            n.box.w=ui.textWidthVU(time?"88:88:88":"-8.88888e-08",size,bold)+1;
            n.box.h=line;
            return n.box.w<=available?"":"text_overflow";
        }
        n.box.w=std::min(available,ui.textWidthVU(n.text,size,bold)+1);
        if(n.box.w<1)return "text_overflow";
        n.box.h=line*ui.textLines(n.text,size,n.box.w,bold);
        return n.box.h>44?"text_overflow":"";
    }

    string measure(Node& n,int available,bool root=false) const {
        if(available<1)return "layout_unsatisfied";
        auto& b=n.box;
        if(!n.prefab.empty()) {
            // Without a published stretch contract the instance is opaque.
            // Never rescale its root independently of its private content.
            if(b.w<1 || b.h<1 || b.w>available)return "prefab_size";
        }else if(n.type=="graphic")return fitGraphic(n,ui,available,pass);
        else if(n.type=="text")return text(n,available);
        else if(n.type=="button") {
            b.w=std::max(8,ui.textWidthVU(n.text,1.9,true)+4);
            b.h=4;
        }else if(n.type=="switch") {
            b.w=8+ui.textWidthVU(n.text,1.95);
            b.h=4;
        }else if(n.type=="slider") {
            int value=std::max(numberWidth(ui,n.minimum),numberWidth(ui,n.maximum));
            if(n.step!=std::floor(n.step) || n.minimum!=std::floor(n.minimum))
                value=std::max(value,numberWidth(ui,-.000888888));
            const int minimum=std::max(16,ui.textWidthVU(n.text,1.8)+value+3);
            b.w=std::max(minimum,std::min(available,pass==1?21:29));
            b.h=6;
        }else if(n.type=="rule") {
            b.w=1; b.h=1;
        }else return container(n,available,root);
        return b.w>available?"layout_unsatisfied":"";
    }

    // Keep child and event order intact. Flow containers declare order
    // directly. Free containers describe rows by their local anchor points.
    static bool sameRow(Box a,Box b) {
        if(std::abs(a.y-b.y)<=1)return true;
        return a.h>0 && b.h>0 && std::abs((2*a.y+a.h)-(2*b.y+b.h))<=2;
    }

    static std::vector<Row> group(Node& n) {
        Row ordered;
        for(auto& child:n.children)ordered.push_back(&child);
        if(n.type=="row")return {ordered};
        bool free=n.type!="column";
        if(free)std::stable_sort(ordered.begin(),ordered.end(),[](auto* a,auto* b){
            return a->box.y<b->box.y;
        });
        std::vector<Row> rows;
        for(auto* child:ordered) {
            if(!free || rows.empty() || !sameRow(child->box,rows.back().front()->box) ||
               std::any_of(rows.back().begin(),rows.back().end(),[&](auto* prev){
                   return prev->box.x==child->box.x;
               }))rows.emplace_back();
            rows.back().push_back(child);
        }
        if(free)for(auto& row:rows)std::stable_sort(row.begin(),row.end(),[](auto* a,auto* b){
            return a->box.x<b->box.x;
        });
        return rows;
    }

    string container(Node& n,int available,bool root) const {
        n.pad=root?(pass==1?1:2):std::min(n.pad,1);
        n.gap=std::clamp(n.gap,1,pass==1?1:2);
        const int width=available-2*n.pad;
        if(width<=0 || n.children.empty())return "layout_unsatisfied";
        const bool flow=n.type=="column" || n.type=="row";
        auto rows=group(n);
        int used=0,height=0;
        for(auto& row:rows) {
            int remaining=width-(int(row.size())-1)*n.gap;
            // Allocate non-wrapping controls before flexible text and drawings.
            Row flex;
            for(auto* child:row) {
                if(child->prefab.empty() && (child->type=="text" || child->type=="graphic" ||
                                            child->type=="slider")) {
                    flex.push_back(child);
                    continue;
                }
                if(auto error=measure(*child,remaining);!error.empty())return error;
                remaining-=child->box.w;
            }
            // Short labels surrender their surplus before a long one wraps.
            std::stable_sort(flex.begin(),flex.end(),[](auto* a,auto* b){
                if(a->type!=b->type)return a->type>b->type;
                return a->text.size()<b->text.size();
            });
            int items=int(flex.size());
            for(auto* child:flex) {
                if(auto error=measure(*child,remaining/items);!error.empty())return error;
                remaining-=child->box.w;
                --items;
            }
            int rowHeight=0;
            for(auto* child:row)rowHeight=std::max(rowHeight,child->box.h);
            if(height)height+=n.gap;
            int x=0;
            for(auto* child:row) {
                auto& b=child->box;
                // Flow children require zero offsets. Equalize the cells in
                // a compact control strip, but never grow a full-height hit.
                if(n.type=="row" && child->prefab.empty() && rowHeight<=6 &&
                   (child->type=="button" || child->type=="switch" || child->type=="text"))
                    b.h=rowHeight;
                b.x=flow?0:x;
                b.y=flow?0:height+(rowHeight-b.h)/2;
                x+=b.w+n.gap;
            }
            used=std::max(used,x-n.gap);
            height+=rowHeight;
        }
        for(auto& row:rows)if(row.size()==1) {
            auto& child=*row.front();
            if(child.prefab.empty() && child.type=="rule")child.box.w=used;
            if(child.type=="graphic" && child.prefab.empty()) {
                if(n.type=="column") {
                    // A column always anchors the child at x=0. Center the
                    // content including every pivot, using fractional VU.
                    translateMarks(child,(used-child.box.w)*.5,0);
                    child.box.w=used;
                }else if(!flow)child.box.x=(used-child.box.w)/2;
            }
        }
        n.box.w=used+2*n.pad;
        n.box.h=height+2*n.pad;
        return {};
    }
};
} // namespace sizing

inline std::string layout(cp::Node& root,const demo::UI& ui,cp::Box area,bool precise,int pass,int maxOuterWidth) {
    if(precise)return {};
    const bool grid=ui.model.runtime.discover().gridFrames;
    const int limit=std::min(area.w*45/100,maxOuterWidth);
    const int width=grid?canvas::workspace::down(limit):limit;
    // A 56 VU draft must still fit after its outer edge advances to 57.
    // Keep the independent total footprint and free-space limits.
    const int height=grid?canvas::workspace::up(area.h*60/100):area.h*60/100;
    if(auto error=sizing::Measurer{ui,pass}.measure(root,width,true);!error.empty())return error;
    auto& b=root.box;
    if(root.prefab.empty()) {
        b.w=std::max(b.w,8);
        b.h=std::max(b.h,4);
    }else if(b.w<8 || b.h<4)return "prefab_size";
    // Inspect, apply, budgeting and the displayed surface must report the
    // same outer dimensions. Child widths and text metrics stay intrinsic.
    if(grid){
        b.w=canvas::workspace::up(b.w);
        b.h=canvas::workspace::up(b.h);
    }
    if(b.w>width || b.h>height || b.w*b.h>area.w*area.h*22/100)return "assist_budget";
    b.x=area.x+std::min(8,area.w-b.w);
    b.y=area.y+std::min(3,area.h-b.h);
    return {};
}
} // namespace ai::assist
