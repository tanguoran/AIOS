#pragma once
#include "protocol_ui.hpp"
#include "app_icon.hpp"
#include "shell_palette.hpp"
#include "workspace.hpp"

namespace canvas::wm {
// A single floating shelf. Its background never changes the workspace or
// the content viewport. The prompt orb is painted afterwards at its old anchor.
inline void Dock::draw(demo::UI& ui,const Windows& wm,const vector<Window>& stack){
    list(wm,stack);
    const auto& shell=chrome(ui.darkChrome);
    const auto area=ui.model.runtime.discover().area;
    const auto px=[&](double u){return int(std::lround(u*ui.unit));};
    const int cx=ui.left+px(area.w/2),cy=ui.top+px(area.h-workspace::bottomInset);
    const int pitch=std::max(40,px(workspace::dockPitch)),tile=std::min(pitch-6,std::max(px(5.5),30));
    const int grid=int(rail.size())-4;
    auto center=[&](int i){return cx+(i-grid-(i<=grid?1:0))*pitch;};
    auto hit=[&](Rect r,string id,int radius=0){
        ui.hits.push_back({r,"dock/"+id,0,0,0,radius});
        return ui.hits.back().contains(ui.mx,ui.my);
    };
    auto panel=[&](Rect r,int radius){
        ui.shade({r.x,r.y+px(.5),r.w,r.h},px(2),30);
        ui.box(r,shell.edge,radius);
        ui.box({r.x+1,r.y+1,r.w-2,r.h-2},shell.paper,radius-1);
    };
    if(showing())hit({0,0,ui.W,ui.H},"dismiss");
    if(open){
        const int h=std::min(px(9),2*(ui.H-cy));
        Rect plate{center(0)-pitch/2,cy-h/2,center(int(rail.size())-1)-center(0)+pitch,h};
        panel(plate,px(3));
        hit(plate,"plate",px(3));
    }
    int hover=-1;
    for(int i=0;i<int(rail.size());++i){
        if(!open&&i!=grid)continue;
        auto& b=rail[i];
        const int x=center(i),s=open?tile:std::min(tile,px(4.7));
        const int y=cy-(open?px(.18):0);
        const int side=open?pitch:std::min(pitch,px(2*workspace::orbRadius));
        const Rect dest{x-side/2,cy-side/2,side,side};
        const bool over=hit(dest,b.id,side/4);
        const bool selected=open&&keys&&!showing()&&i==this->selected;
        const bool lit=over||selected||(showing()&&
            ((menu==Menu::Apps&&i==grid)||(menu==Menu::Windows&&b.id=="overview")||
             (menu==Menu::Group&&b.app==group)));
        Rect icon{x-s/2,y-s/2,s,s};
        const RGB color=b.id=="grid"?0x536487:b.id=="overview"?0x8662e6:b.id=="library"?0xf3a12c:0x647c97;
        const RGB fg=open?0xffffff:shell.dim;
        const auto scale=[&](double v){return int(std::lround(v*s));};
        auto line=[&](double a,double c,double d,double e,double t=.052){
            ui.line(x+scale(a),y+scale(c),x+scale(d),y+scale(e),fg,float(std::max(1,scale(t))));
        };
        auto oval=[&](double dx,double dy,double w,double h,RGB col){
            ui.rounded(x+s*dx,y+s*dy,s*w,s*h,s*std::min(w,h)/2,0,{col,255},{},0);
        };
        auto rect=[&](double dx,double dy,double w,double h,double radius,RGB col){
            ui.rounded(x+s*dx,y+s*dy,s*w,s*h,s*radius,0,{col,255},{},0);
        };
        if(lit)ui.box(dest,selected?shell.blue:shell.hover,side/4);
        if(!open)panel(icon,s/3);
        else if(b.app!=App::None)drawAppIcon(ui,b.app,icon);
        else drawTile(ui,icon,color);
        if(b.id=="grid"){
            for(int a:{-1,1})for(int d:{-1,1})rect(.148*a,.148*d,.217,.217,.06,fg);
        }else if(b.id=="overview"){
            for(double a:{-.07,.07}){
                rect(a,a,.51,.39,.09,fg);rect(a,a,.414,.294,.045,color);
            }
        }else if(b.id=="library"){
            rect(-.17,-.18,.28,.14,.05,fg);rect(0,.026,.65,.405,.06,fg);
            rect(0,-.12,.64,.075,.04,0xffdea0);
        }else if(b.id=="preferences"){
            for(int j=0;j<8;++j){
                double a=std::cos(j*.785398),d=std::sin(j*.785398);
                line(.22*a,.22*d,.29*a,.29*d,.086);
            }
            oval(0,0,.54,.54,fg);oval(0,0,.414,.414,color);oval(0,0,.196,.196,fg);
        }
        if(b.app!=App::None){
            const int n=count(stack,b.app);
            const auto status=wm.status[unsigned(b.app)];
            bool current=false;
            for(auto& v:stack)if(v.app==b.app&&v.key==wm.pendingFocus()&&!v.compact)current=true;
            if(status!=Status::Idle||current){
                const int h=std::max(3,px(.43)),w=current?px(1.65):h;
                ui.box({x-w/2,y+s/2+px(.47),w,h},status==Status::Starting?shell.green:current?shell.blue:shell.dim,h/2);
            }
            if(n>1||status==Status::Background||status==Status::Starting||status==Status::Failed){
                string num=n>1?std::to_string(n):status==Status::Failed?"!":status==Status::Starting?"…":"后台";
                const int h=std::max(14,px(2.4)),w=num=="后台"?h*2:h;
                const int tx=x+s/2-w/4,ty=y-s/2+px(.26);
                ui.box({tx-w/2-1,ty-h/2-1,w+2,h+2},shell.paper,h);
                ui.box({tx-w/2,ty-h/2,w,h},shell.ink,h);
                ui.text(num,tx,ty,px(1.44),shell.paper,1,true);
            }
        }
        if(over||selected)hover=i;
    }
    if(!showing()){
        if(hover>=0){
            auto& b=rail[hover];
            const string name=!open?"应用   F7":b.name+(b.detail.empty()?"":"   "+b.detail);
            const int w=px(ui.textWidthVU(name,1.62)+3);
            Rect hint{center(hover)-w/2,cy-px(10),w,px(4.3)};
            ui.box(hint,shell.ink,hint.h/2);
            ui.text(name,hint.cx(),hint.cy(),px(1.62),shell.paper,1);
        }
        return;
    }
    int anchor=menu==Menu::Windows?center(grid+1):center(grid);
    if(menu==Menu::Group)for(int i=0;i<grid;i++)if(rail[i].app==group)anchor=center(i);
    const int first=page*pageSize,visible=std::min(pageSize,int(rows.size())-first);
    const bool pages=int(rows.size())>pageSize;
    const int row=px(5.8),width=px(41),height=px(8)+row*(std::max(visible,1)+int(pages));
    Rect box{std::clamp(anchor-width/2,px(1),ui.W-width-px(1)),cy-px(6.2)-height,width,height};
    panel(box,px(2.25));
    hit(box,"plate",px(2.25));
    const string title=menu==Menu::Apps?"全部应用":menu==Menu::Windows?"窗口总览":label(group);
    ui.text(title,box.x+px(2.4),box.y+px(3.3),px(2),shell.ink,0,true);
    Rect close{box.x+width-px(6),box.y+px(.65),px(5),px(5)};
    if(hit(close,"back",close.w/2))ui.box(close,shell.hover,close.w/2);
    const int d=px(.82);
    for(int a:{-1,1})ui.line(close.cx()-d,close.cy()-d*a,close.cx()+d,close.cy()+d*a,shell.dim,px(.22));
    ui.box({box.x+px(2),box.y+px(6.4),width-px(4),1},shell.edge);
    if(!visible)ui.text("没有已打开的窗口",box.cx(),box.y+px(10),px(1.7),shell.dim,1);
    for(int i=0;i<visible;++i){
        const auto& b=rows[first+i];
        Rect r{box.x+px(1),box.y+px(7)+row*i,width-px(2),row-1};
        const bool over=hit(r,b.id,px(1.3));
        if(over||(keys&&first+i==selected))ui.box(r,shell.hover,px(1.3));
        const bool current=b.target&&b.target==wm.pendingFocus()&&b.id.rfind("view/",0)==0;
        const int badge=px(.86);
        ui.box({r.x+px(1.4),r.cy()-badge/2,badge,badge},current?shell.blue:
            b.app==App::WeChat?shell.green:shell.muted,badge/2);
        string name=b.name;
        const int room=b.detail.empty()?32:23;
        if(name.size()>180){
            size_t end=180;
            while(end&&(static_cast<unsigned char>(name[end])&192)==128)--end;
            name.resize(end);
        }
        if(ui.textWidthVU(name,1.79)>room){
            do{
                while(!name.empty()&&(static_cast<unsigned char>(name.back())&192)==128)name.pop_back();
                if(!name.empty())name.pop_back();
            }while(!name.empty()&&ui.textWidthVU(name,1.79)>room-2);
            name+="…";
        }
        ui.text(name,r.x+px(3.45),r.cy(),px(1.79),current?shell.blue:shell.ink,0,current);
        if(!b.detail.empty())ui.text(b.detail,r.x+r.w-px(1.6),r.cy(),px(1.55),shell.dim,2);
    }
    if(pages){
        for(int i:{0,1}){
            Rect r{box.x+px(i?25:1),box.y+px(7)+visible*row,px(15),row};
            const bool available=i?first+visible<int(rows.size()):page>0;
            if(available&&hit(r,i?"next":"prev",px(1)))ui.box(r,shell.hover,px(1));
            ui.text(i?"下一页":"上一页",r.cx(),r.cy(),px(1.6),available?shell.blue:shell.muted,1);
        }
        ui.text(std::to_string(page+1)+" / "+std::to_string((int(rows.size())+pageSize-1)/pageSize),
                box.cx(),box.y+px(7)+visible*row+row/2,px(1.64),shell.dim,1);
    }
}
} // namespace canvas::wm
