// Included once by protocol_ui.cpp, in namespace demo. The same local
// rows back the full panel and every model-selected subset. Rendering a
// switch has no side effect. Only the session's trusted input path writes.
void UI::applyPreferences(const aios::settings::Snapshot& next){
    const bool redraw=prefs.dark()!=next.values[aios::settings::Dark]||
        prefs.state.values[aios::settings::Grid]!=next.values[aios::settings::Grid];
    prefs.state=next;
    darkChrome=next.values[aios::settings::Dark];
    if(redraw)wallpaper();
}

void UI::openPreferences(std::vector<aios::settings::Item> rows,bool full){
    namespace s=aios::settings;
    if(full)rows={s::Dark,s::Grid,s::Reduce,s::Wireless,s::Network};
    if(rows.empty())return;
    if(std::find(rows.begin(),rows.end(),s::Wireless)!=rows.end()&&
       std::find(rows.begin(),rows.end(),s::Network)==rows.end())rows.push_back(s::Network);
    const bool same=prefs.visible();
    const auto saved=prefs.box;
    prefs.rows.clear();
    std::vector<cp::Box> occupied;
#ifdef AIOS_ORBIT
    occupied=externalAreas();
#endif
    for(const auto& n:model.view.root.children)
        if(n.visible&&!n.internal)occupied.push_back(n.bounds);
    const auto area=model.runtime.discover().area;
    occupied.push_back(work::prompt(area.w,area.h));
    if(dock.enabled)occupied.push_back(work::launcher(area.w,area.h));
    const int width=full?44:rows.size()==1&&s::catalog[rows.front()].editable?30:39;
    const int height=full?54:int(rows.size())*7+2;
    auto next=work::place(width,height,work::usable(area),occupied);
    if(full&&!next.w)next=work::place(38,height,work::usable(area),occupied);
    // Keep a user's position until resizing would cover another window.
    if(same){
        cp::Box local{saved.x,saved.y,next.w?next.w:width,height};
        if(local.x+local.w<=area.w&&local.y+height<=area.h&&
           ((saved.w==local.w&&saved.h==height)||
            std::none_of(occupied.begin(),occupied.end(),[&](cp::Box r){return work::intersects(r,local);})))
            next=local;
    }
    // On a full board a user-requested system panel may float in front.
    // Never displace an app, dismiss it or resize its content to make room.
    if(!next.w)next={work::gridX+((area.w-width-2*work::gridX)/6)*3,
                     work::top+((area.h-height-work::top)/6)*3,width,height};
    prefs.rows=std::move(rows);
    prefs.box=next;
    prefs.full=full;
    prefs.dragging=false;
    ++prefs.generation;
    focus.clear();
}
void UI::closePreferences(){
    prefs.rows.clear();
    prefs.full=false;
    prefs.dragging=false;
    prefs.box={};
    ++prefs.generation;
    focus.clear();
}
void UI::dragPreferences(int dx,int dy){
    const auto area=model.runtime.discover().area;
    auto box=prefs.origin;
    if(!prefs.visible()||unit<=0)return;
    if(!snapAxis(box.x,dx,unit,gridX,0,area.w-box.w,true)||
       !snapAxis(box.y,dy,unit,gridY,work::top,area.h-box.h,true))return;
    prefs.dragging=true;
    prefs.box=box;
}
void UI::paintPreferences(){
    namespace s=aios::settings;
    const bool dark=prefs.dark();
    const auto r=physical(prefs.box);
    const auto paper=dark?0x212d40u:white, bg=dark?0x182336u:0xf4f7fcu;
    const auto main=dark?0xeaf0fbu:ink, soft=dark?0xa4b7d0u:dim;
    const auto rule=dark?0x334258u:edge;
    const int radius=px(1.6);
    shade(r,px(2.3),dark?88:45);
    box(r,prefs.full?bg:paper,radius);
    add(r,"prefs-move",0,0,radius);
    const bool hover=hits.back().contains(mx,my);
    auto dotAt=[&](int x,int y,double size,RGB color){
        const auto d=px(size);
        box({x-d/2,y-d/2,d,d},color,d/2);
    };
    if(prefs.full){
        label("系统设置",r.x+px(2.6),r.y+px(4.5),2.65,main,0,true);
        label("外观与交互",r.x+px(2.6),r.y+px(9),1.7,soft,0,true);
        label("网络",r.x+px(2.6),r.y+px(36),1.7,soft,0,true);
        box({r.x+px(1.5),r.y+px(11),r.w-2*px(1.5),px(21)},paper,px(1.5));
        box({r.x+px(1.5),r.y+px(38),r.w-2*px(1.5),px(14)},paper,px(1.5));
    }
    for(size_t i=0;i<prefs.rows.size();++i){
        const auto id=prefs.rows[i];
        const auto& opt=s::catalog[id];
        const auto& state=prefs.state;
        const double y=prefs.full?(i<3?11:17):1;
        const int cy=r.y+px(y+7*i+3.5);
        const int cx=r.x+px(prefs.full?5.6:3.8);
        const int end=r.x+r.w-px(prefs.full?3.5:4.2);
        const int leftText=cx+px(3.2);
        if(i&&(!prefs.full||i!=3))
            box({leftText,cy-px(3.5),end-leftText,1},rule);
        const RGB accents[]={0x5e60ce,0x397dd9,0x108379,0x2e73dc,0x178571};
        const auto color=accents[id];
        box({cx-px(2),cy-px(2),2*px(2),2*px(2)},color,px(1.12));
        auto stroke=[&](double x1,double y1,double x2,double y2){
            line(cx+px(x1),cy+px(y1),cx+px(x2),cy+px(y2),white,std::max(1,px(.23)));
        };
        if(id==s::Dark){
            dotAt(cx,cy,2.42,white);
            dotAt(cx+px(.5),cy-px(.38),2.18,color);
        }else if(id==s::Grid){
            for(int x:{-1,0,1})for(int yy:{-1,0,1})dotAt(cx+x*px(.95),cy+yy*px(.95),.45,white);
        }else if(id==s::Reduce){
            stroke(-1.2,0,1.2,0);
            stroke(-.9,-.75,.6,-.75);
            stroke(-.55,.75,.65,.75);
        }else if(id==s::Wireless){
            for(double d:{1.2,1.92}){
                for(int j=-4;j<4;++j){
                    const auto a=j*.2,b=a+.2;
                    stroke(d*std::sin(a),1-d*std::cos(a),d*std::sin(b),1-d*std::cos(b));
                }
            }
            dotAt(cx,cy+px(.9),.54,white);
        }else{
            for(int j=0;j<3;++j){
                const double x=(j-1)*.82;
                const int height=px(.85+j*.74);
                box({cx+px(x)-px(.25),cy+px(1.1)-height,px(.5),height},white,px(.23));
            }
        }
        label(opt.label,leftText,cy,1.93,main,0,true);
        if(opt.editable&&state.valid){
            Rect sw{end-px(5.3),cy-px(1.55),px(5.3),2*px(1.55)};
            const bool on=state.values[id];
            box(sw,on?0x356df7:dark?0x52627a:0xc3cede,sw.h/2);
            dotAt(on?sw.x+sw.w-sw.h/2:sw.x+sw.h/2,cy,2.52,white);
            add({sw.x-px(.5),cy-px(2.4),sw.w+px(1),2*px(2.4)},string("prefs-set-")+opt.key);
        }else{
            const bool ok=state.valid&&state.probe;
            const bool up=ok&&id==s::Network&&state.values[id];
            const auto detail=!ok?"状态不可用":id==s::Wireless?
                (state.values[id]?"已检测到无线网卡":"未检测到无线网卡"):
                up?"已连接":"未连接";
            label(detail,end,cy,1.8,up?(dark?0x59d5ae:green):soft,2,true);
        }
    }
    if(hover||prefs.dragging||focus.rfind("prefs-",0)==0){
        const int d=px(2.95);
        const Rect close{r.x+r.w-d-px(.42),r.y+px(.42),d,d};
        const bool over=close.contains(mx,my);
        box(close,over?(dark?0x683241:0xffe9eb):dark?0x35455b:0xe6ecf5,d/2);
        icon("dismiss",close.cx(),close.cy(),over?0xe15560:soft);
        add(close,"prefs-close",0,0,d/2);
        box({r.cx()-px(3),r.y+px(.65),2*px(3),std::max(2,px(.45))},dark?0x65809a:0xc1cfe2,px(.25));
    }
}
