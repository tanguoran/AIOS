#pragma once
#include "protocol_ui.hpp"
#include "app_icon.hpp"
#include "shell_palette.hpp"
#include "workspace.hpp"

namespace canvas::wm {
// Small system prefab. The app identity and action are always supplied by
// the live catalog. A design may arrange a real tile but cannot relabel it.
inline void drawEntryIcon(demo::UI& ui,const Dock::Button& b,Rect icon,bool bare=false){
    if(b.app!=App::None){drawAppIcon(ui,b.app,icon);return;}
    const int s=icon.w,x=icon.cx(),y=icon.cy();
    const bool folder=b.id=="folders"||b.target.kind==Kind::Folder;
    const RGB color=folder?0x268bef:b.id=="grid"?0x536487:b.id=="overview"?0x8662e6:
        b.id=="library"?0xf3a12c:b.id=="inbox"?0xe96561:0x647c97;
    const RGB fg=bare?chrome(ui.darkChrome).dim:0xffffff;
    const auto scale=[&](double v){return int(std::lround(v*s));};
    auto line=[&](double a,double c,double d,double e,double t=.052){
        ui.line(x+scale(a),y+scale(c),x+scale(d),y+scale(e),fg,float(std::max(1,scale(t))));
    };
    auto rect=[&](double dx,double dy,double w,double h,double radius,RGB col){
        ui.rounded(x+s*dx,y+s*dy,s*w,s*h,s*radius,0,{col,255},{},0);
    };
    if(!bare)drawTile(ui,icon,color);
    if(b.id=="grid"){
        for(int a:{-1,1})for(int d:{-1,1})rect(.148*a,.148*d,.217,.217,.06,fg);
    }else if(b.id=="overview"){
        for(double a:{-.07,.07}){
            rect(a,a,.51,.39,.09,fg);rect(a,a,.414,.294,.045,color);
        }
    }else if(folder){
        rect(-.17,-.18,.28,.14,.05,fg);rect(0,.026,.65,.405,.06,fg);
        rect(0,-.12,.64,.075,.04,0xb7e2ff);
    }else if(b.id=="library"){
        rect(-.22,.01,.12,.54,.035,fg);rect(-.05,.01,.12,.54,.035,fg);
        line(.135,-.20,.26,.23,.13);line(-.29,.28,.31,.28,.04);
    }else if(b.id=="inbox"){
        rect(0,0,.61,.66,.09,fg);
        for(double y:{-.15,0.,.15}){
            rect(-.17,y,.076,.076,.038,color);rect(.065,y,.24,.045,.018,color);
        }
    }else if(b.id=="preferences"||b.target.kind==Kind::Settings){
        for(int j=0;j<8;++j){
            double a=std::cos(j*.785398),d=std::sin(j*.785398);
            line(.22*a,.22*d,.29*a,.29*d,.086);
        }
        rect(0,0,.54,.54,.27,fg);rect(0,0,.414,.414,.207,color);rect(0,0,.196,.196,.098,fg);
    }else{
        rect(0,0,.64,.51,.06,fg);rect(0,.044,.51,.31,.04,color);
    }
}

inline RGB launcherColor(const string& name,bool dark){
    if(name=="mint")return dark?0x58d6bd:0x098570;
    if(name=="violet")return dark?0xb9a3ff:0x734cd9;
    if(name=="amber")return dark?0xffc273:0xaf6310;
    if(name=="rose")return dark?0xff93ab:0xca4562;
    if(name=="slate")return dark?0xb4c4df:0x526584;
    return chrome(dark).blue;
}

// This is a real workspace layer. All visuals and hit targets are generated
// from the same local VU rectangles and published with the Canvas frame.
inline void Dock::drawCard(demo::UI& ui,const vector<Window>& stack){
    const auto& sh=chrome(ui.darkChrome);
    const auto accent=launcherColor(design.accent,ui.darkChrome);
    const auto px=[&](double u){return int(std::lround(u*ui.unit));};
    const Rect outer=ui.physical(box);
    const int radius=px(3);
    auto local=[&](double x,double y,double w,double h){
        return Rect{outer.x+px(x),outer.y+px(y),px(w),px(h)};
    };
    auto add=[&](Rect r,const string& id,int corner=0){
        ui.hits.push_back({r,"dock/"+id,0,0,0,corner,outer,radius});
        return ui.hits.back().contains(ui.mx,ui.my);
    };
    auto fitted=[&](string s,double width,double size){
        if(ui.textWidthVU(s,size)<=width)return s;
        do{
            while(!s.empty()&&(static_cast<unsigned char>(s.back())&192)==128)s.pop_back();
            if(!s.empty())s.pop_back();
        }while(!s.empty()&&ui.textWidthVU(s,size)>width-size);
        return s+"…";
    };
    auto pill=[&](Rect r,const string& id,bool on=false){
        const bool over=add(r,id,r.h/2);
        if(over||on)ui.box(r,on?blend(sh.paper,accent,38):sh.hover,r.h/2);
        return over||on;
    };
    auto arrow=[&](Rect r,int sign,RGB ink){
        for(int dy:{-1,1})
            ui.line(r.cx()-sign*px(.36),r.cy()+dy*px(.69),r.cx()+sign*px(.36),r.cy(),ink,px(.24));
    };
    ui.shade({outer.x,outer.y+px(1),outer.w,outer.h},px(3),37);
    ui.box(outer,sh.edge,radius);
    ui.box({outer.x+1,outer.y+1,outer.w-2,outer.h-2},sh.paper,radius-1);
    add(outer,"plate",radius);
    add(local(0,0,box.w,8.5),"drag");
    auto grip=local(box.w/2.-3.5,1,7,.46);
    ui.box(grip,dragging?accent:blend(sh.paper,sh.dim,74),grip.h/2);
    if(menu==Menu::Group){
        auto back=local(2,2,5,5);
        pill(back,"apps");arrow(back,-1,sh.dim);
        drawAppIcon(ui,group,local(8,2.36,4.3,4.3));
        ui.text(fitted(label(group),30,2.1),outer.x+px(13.6),back.cy(),px(2.1),sh.ink,0,true);
    }else{
        ui.text("程序坞",outer.x+px(3.8),outer.y+px(4.7),px(2.53),sh.ink,0,true);
        for(int i:{0,1}){
            auto r=local(i?28:15,2.4,12.5,4.7);
            const bool on=menu==(i?Menu::Windows:Menu::Apps);
            pill(r,i?"windows":"apps",on);
            ui.text(i?"窗口":"应用",r.cx(),r.cy(),px(1.82),on?accent:sh.dim,1,on);
        }
    }
    auto close=local(box.w-7.3,2,5,5);
    const bool overClose=pill(close,"fold");
    for(int d:{-1,1})ui.line(close.cx()-px(.82),close.cy()-px(.82)*d,
                              close.cx()+px(.82),close.cy()+px(.82)*d,overClose?accent:sh.dim,px(.22));
    const bool groupMenu=menu==Menu::Group;
    const int start=first();
    for(int i=0;i<visible();++i){
        const auto& b=rows[start+i];
        const bool focus=keys&&start+i==selected;
        if(groupMenu){
            auto r=local(2.2,8.4+5.08*i,box.w-4.4,5);
            bool hover=add(r,b.id,px(1.36));
            if(hover||focus)ui.box(r,sh.hover,px(1.36));
            const bool closing=b.id.rfind("close/",0)==0;
            const auto ink=closing?launcherColor("rose",ui.darkChrome):sh.ink;
            ui.text(fitted(b.name,b.detail.empty()?40:27,1.82),r.x+px(1.6),r.cy(),px(1.82),ink);
            ui.text(b.detail,r.x+r.w-px(1.6),r.cy(),px(1.62),sh.dim,2);
            continue;
        }
        auto tile=primary()&&!page?design.slots[i]:LauncherLayout::preset(i,menu==Menu::Windows||design.compact);
        const auto t=tile.box;
        auto r=local(3+t.x+.5,8.6+t.y+.5,t.w-1,t.h-1);
        const auto paint=tile.tone.empty()?accent:launcherColor(tile.tone,ui.darkChrome);
        const auto bg=tile.tone.empty()?sh.field:blend(sh.paper,paint,ui.darkChrome?48:24);
        const int corner=std::min(px(2.2),r.h/3);
        const bool hover=add(r,b.id,corner);
        ui.box(r,focus?paint:hover?blend(bg,paint,36):bg,corner);
        if(focus)ui.box({r.x+2,r.y+2,r.w-4,r.h-4},bg,corner-2);
        const bool current=b.target&&b.target==foreground;
        const bool running=b.app!=App::None&&count(stack,b.app)&&
                           std::any_of(stack.begin(),stack.end(),[&](auto& w){
            return w.app==b.app&&!w.compact&&!w.minimized&&!w.popup;
        });
        const bool pinned=b.app!=App::None&&pinnedApp(b.app);
        // Scale the visual hierarchy with the available space while leaving
        // enough room for the two labels on the smallest legal slots.
        const double scale=tile.row?std::clamp(std::min(t.h/9.,t.w/30.),1.,1.34)
                                   :std::clamp(std::min(t.h/18.,t.w/20.),1.,1.6);
        const auto sz=[&](double u){return px(u*scale);};
        const int side=tile.row?std::min(sz(5.5),r.h-px(1.6)):std::min({sz(7.6),r.h-sz(7.1),r.w-px(2.2)});
        const int cx=tile.row?r.x+sz(1.5)+side/2:r.cx();
        const int cy=tile.row?r.cy():r.cy()-sz(2.55);
        drawEntryIcon(ui,b,{cx-side/2,cy-side/2,side,side});
        const int x=tile.row?cx+side/2+sz(1.45):r.cx();
        const int y=tile.row?r.cy():cy+side/2+sz(2.15);
        const double avail=(tile.row?r.x+r.w-x:r.w)/ui.unit-1.8;
        auto detail=b.detail;
        if(menu==Menu::Apps&&b.app==App::None&&b.id=="folders")detail="文件夹";
        if(pinned&&b.detail=="未启动")detail="已固定";
        const bool sub=!detail.empty()&&(!tile.row||t.h>=8);
        const int mainY=tile.row&&sub?y-sz(1.2):y;
        const bool compactLabel=avail<12;
        const double font=(compactLabel?1.63:1.86)*scale;
        ui.text(fitted(b.name,avail,font),x,mainY,px(font),sh.ink,tile.row?0:1,true);
        if(sub)ui.text(fitted(detail,avail,1.48*scale),x,mainY+sz(2.55),sz(1.48),
                       running||current?sh.green:sh.dim,tile.row?0:1);
        if(running||current){
            const int d=px(.94);
            ui.box({r.x+r.w-px(1.9),r.y+px(1.05),d,d},sh.green,d/2);
        }
    }
    if(!visible())ui.text("没有已打开的窗口",outer.cx(),outer.cy(),px(2),sh.dim,1);
    const int foot=box.h-5;
    if(menu==Menu::Apps){
        auto a=local(3,foot-2,21,5);
        pill(a,"auto",keys&&selected==entries());
        ui.text("自动收起",a.x+px(1.25),a.cy(),px(1.67),sh.dim);
        auto track=local(14,foot-.85,5.2,2.72);
        ui.box(track,autoHide?accent:blend(sh.paper,sh.dim,100),track.h/2);
        int side=track.h-px(.54);
        ui.box({(autoHide?track.x+track.w-side:track.x)+(autoHide?-1:1)*px(.27),
                track.cy()-side/2,side,side},0xffffff,side/2);
        auto f=local(box.w-19,foot-2,16,5);
        pill(f,"fold",keys&&selected==entries()+1);
        ui.text("F7   收起",f.cx(),f.cy(),px(1.68),sh.dim,1);
    }else if(menu==Menu::Windows){
        ui.text(std::to_string(entries())+" 个窗口",outer.x+px(4),outer.y+px(foot+.5),px(1.68),sh.dim);
    }
    if(pages()>1){
        for(int sign:{-1,1}){
            auto r=local(box.w/2.-2.5+sign*7,foot-2,5,5);
            const bool enabled=page+sign>=0&&page+sign<pages();
            if(enabled)pill(r,sign<0?"prev":"next");
            arrow(r,sign,enabled?accent:sh.edge);
        }
        ui.text(std::to_string(page+1)+" / "+std::to_string(pages()),outer.cx(),
                outer.y+px(foot+.5),px(1.64),sh.dim,1);
    }
}

// A single floating shelf. Its background never changes the workspace or
// the content viewport. The prompt orb is painted afterwards at its old anchor.
inline void Dock::draw(demo::UI& ui,const Windows& wm,const vector<Window>& stack){
    const auto& shell=chrome(ui.darkChrome);
    const auto area=ui.model.runtime.discover().area;
    const auto px=[&](double u){return int(std::lround(u*ui.unit));};
    const int cx=ui.left+px(area.w/2),cy=ui.top+px(area.h-workspace::bottomInset);
    const int pitch=std::max(40,px(workspace::dockPitch)),tile=std::min(pitch-6,std::max(px(5.5),30));
    const int grid=int(rail.size())-4;
    const int spacing=std::min(pitch,(cx-pitch*3/2)/std::max(1,grid));
    auto center=[&](int i){return i>grid?cx+(i-grid)*pitch:cx-pitch+(i-grid)*spacing;};
    auto hit=[&](Rect r,string id,int radius=0){
        ui.hits.push_back({r,"dock/"+id,0,0,0,radius});
        return ui.hits.back().contains(ui.mx,ui.my);
    };
    auto panel=[&](Rect r,int radius){
        ui.shade({r.x,r.y+px(.5),r.w,r.h},px(2),30);
        ui.box(r,shell.edge,radius);
        ui.box({r.x+1,r.y+1,r.w-2,r.h-2},shell.paper,radius-1);
    };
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
        const int x=center(i),s=open?std::min(tile,spacing-4):std::min(tile,px(4.7));
        const int y=cy-(open?px(.18):0);
        const int side=open?spacing:std::min(pitch,px(2*workspace::orbRadius));
        const Rect dest{x-side/2,cy-side/2,side,side};
        const bool over=hit(dest,b.id,side/4);
        const bool selected=open&&keys&&!showing()&&i==this->selected;
        const bool lit=over||selected||(showing()&&
            ((menu==Menu::Apps&&i==grid)||(menu==Menu::Windows&&b.id=="overview")||
             (menu==Menu::Group&&b.app==group)));
        Rect icon{x-s/2,y-s/2,s,s};
        if(lit)ui.box(dest,selected?shell.blue:shell.hover,side/4);
        if(!open)panel(icon,s/3);
        drawEntryIcon(ui,b,icon,!open);
        if(b.app!=App::None){
            const int n=count(stack,b.app);
            const auto status=wm.status[unsigned(b.app)];
            bool current=false;
            for(auto& v:stack)if(v.app==b.app&&v.key==foreground&&!v.compact)current=true;
            if(!inactive(status)||current){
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
}
} // namespace canvas::wm
