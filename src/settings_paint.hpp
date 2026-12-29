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
    if(full)rows={s::Dark,s::Grid,s::Reduce,s::Wireless,s::Network,s::Search,s::ReadAloud};
    if(rows.empty())return;
    if(std::find(rows.begin(),rows.end(),s::Wireless)!=rows.end()&&
       std::find(rows.begin(),rows.end(),s::Network)==rows.end())rows.push_back(s::Network);
    const bool same=prefs.visible();
    const auto saved=prefs.box;
    prefs.rows.clear();
    std::vector<cp::Box> occupied;
#ifdef AIOS_ORBIT
    occupied=externalAreas();
#else
    for(const auto& v:folders.views)if(!v.minimized)occupied.push_back(v.box);
#endif
    for(const auto& n:model.view.root.children)
        if(n.visible&&!n.internal)occupied.push_back(n.bounds);
    const auto area=model.runtime.discover().area;
    if(transcript.open)occupied.push_back(transcript.box);
    occupied.push_back(work::prompt(area.w,area.h));
    if(dock.enabled)occupied.push_back(work::launcher(area.w,area.h));
    const int width=full?45:rows.size()==1&&s::catalog[rows.front()].editable?30:39;
    const int height=work::up(full?(credential.available?82:74):int(rows.size())*7+2);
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
    prefs.box=work::frame(next,work::usable(area));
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
        label("个人 AI",r.x+px(2.6),r.y+px(56),1.7,soft,0,true);
        box({r.x+px(1.5),r.y+px(58),r.w-2*px(1.5),px(14)},paper,px(1.5));
        if(credential.available){
            const Rect key{r.x+px(1.5),r.y+px(73),r.w-2*px(1.5),px(7)};
            const bool over=key.contains(mx,my)||focus=="prefs-key";
            box(key,over?(dark?0x293e60:0xe4edff):paper,px(1.5));
            label("DeepSeek API Key",key.x+px(2.1),key.cy(),1.94,main,0,true);
            label(enabled?"管理  >":"设置  >",key.x+key.w-px(2),key.cy(),1.8,
                  dark?0x91baff:0x2458cd,2,true);
            add(key,"prefs-key",0,0,px(1.5));
        }
    }
    for(size_t i=0;i<prefs.rows.size();++i){
        const auto id=prefs.rows[i];
        const auto& opt=s::catalog[id];
        const auto& state=prefs.state;
        const double y=prefs.full?(i<3?11:i<5?17:23):1;
        const int cy=r.y+px(y+7*i+3.5);
        const int cx=r.x+px(prefs.full?5.6:3.8);
        const int end=r.x+r.w-px(prefs.full?3.5:4.2);
        const int leftText=cx+px(3.2);
        if(i&&(!prefs.full||(i!=3&&i!=5)))
            box({leftText,cy-px(3.5),end-leftText,1},rule);
        const RGB accents[]={0x5e60ce,0x397dd9,0x108379,0x2e73dc,0x178571,0x4072d8,0x7650cb};
        static_assert(sizeof(accents)/sizeof(*accents)==s::Count);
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
        }else if(id==s::Search){
            dotAt(cx-px(.27),cy-px(.27),2.1,white);
            dotAt(cx-px(.27),cy-px(.27),1.54,color);
            stroke(.44,.44,1.16,1.16);
        }else if(id==s::ReadAloud){
            for(int k=-2;k<=2;++k){
                const double d=k==0?1.16:k%2?.72:.31;
                stroke(.54*k,-d,.54*k,d);
            }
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

// This modal accepts physical input only. It has no editable scene nodes.
void UI::paintCredential(){
    const auto& k=credential;
    const bool create=k.mode==Credential::Create,unlock=k.mode==Credential::Unlock;
    const bool dark=prefs.dark();
    const auto& shell=canvas::chrome(dark);
    const auto paper=dark?0x19263au:white;
    const auto soft=dark?0xb5c6dfu:0x536887u;
    const auto blue=dark?0x94baffu:0x214fc5u;
    const auto red=dark?0xff9a91u:0xbb263cu;
    const int wide=px(65),high=px(create?64:unlock?43:34);
    const Rect r{(W-wide)/2,(H-high)/2,wide,high};
    const int left=r.x+px(3.6),right=r.x+r.w-px(3.6);
    auto row=[&](double vu){return r.y+px(vu);};
    box(r,paper,px(2.7));
    add(r,"key-dialog",0,0,px(2.7));
    label("DeepSeek",left,row(4.7),2.8,shell.ink,0,true);
    label("API KEY    /    本机设置",right,row(4.7),1.58,soft,2,true);
    auto button=[&](Rect b,const string& name,const string& id,bool primary,bool danger=false){
        const bool over=!k.busy&&b.contains(mx,my);
        if(primary){
            const auto color=danger?0xbd3046u:over?0x2155d5u:0x3066efu;
            box(b,k.busy?0x7789a6:color,b.h/2);
        }else if(over)box(b,dark?0x273b57:0xeaf0fa,b.h/2);
        label(name,b.cx(),b.cy(),1.88,primary?white:danger?red:blue,1,true);
        if(!k.busy)add(b,id,0,0,b.h/2);
    };
    const char* description=create?"设置独立口令。密钥只加密保存在这台虚拟机中。":
        unlock?"密钥已锁定。输入本机口令，或取消并离线使用。":
        k.mode==Credential::Active?"云端已开启。锁定会清除本次会话的密钥和对话。":
        k.mode==Credential::Forget?"移除本机保存的密钥？以后需要重新输入 API Key。":
        k.mode==Credential::Broken?"密钥文件异常。可移除后重新设置。":
        "本机密钥存储不可用。请检查对象盘或云端配置。";
    label(description,left,row(9),1.96,shell.ink);
    auto field=[&](int i,double y,const string& name,const string& hint){
        label(name,left,row(y),1.76,soft,0,true);
        const Rect b{left,row(y+1.8),right-left,px(6.2)};
        const bool active=!k.busy&&k.field==i;
        const int stroke=active?2:1;
        box(b,active?0x3976fd:dark?0x435570:0xcdd8ec,px(1.3));
        box({b.x+stroke,b.y+stroke,b.w-2*stroke,b.h-2*stroke},dark?0x121e30:0xf8faff,px(1.2));
        if(!k.length[i])label(hint,b.x+px(2),b.cy(),1.75,soft);
        else{
            label(string(std::min(k.length[i],32),'*'),b.x+px(2),b.cy(),2.06,shell.ink,0,true);
            label(to_string(k.length[i]),b.x+b.w-px(1.7),b.cy(),1.65,soft,2);
        }
        if(!k.busy)add(b,"key-field-"+to_string(i),0,0,px(1.3));
    };
    if(create){
        field(0,14,"API Key","sk-");
        field(1,25,"独立口令   /   Passphrase","12 - 128 个英文字符、数字、空格或符号");
        field(2,36,"重复口令   /   Confirm","再次输入独立口令");
    }else if(unlock)field(1,14,"独立口令   /   Passphrase","输入保存密钥时的口令");
    const int foot=r.y+high-px(9);
    if(!k.error.empty())label(k.error,left,foot-px(4.6),1.83,red,0,true);
    else if(k.busy)label("正在处理，请稍候…",left,foot-px(4.6),1.83,blue);
    else if(create||unlock){
        label("英文键盘    Tab 切换    Ctrl + A 清空当前栏",left,foot-px(7.2),1.64,soft);
        label("口令无法找回。解锁不会自动发送问题。",left,foot-px(4.3),1.64,soft);
    }else if(k.mode==Credential::Forget)
        label("只删除本机副本，不会撤销提供商的密钥。",left,row(15),1.84,soft);
    else if(k.mode==Credential::Active)
        label("锁定后可用本机口令解锁已保存的密钥。",left,row(15),1.84,soft);
    if(unlock||k.mode==Credential::Broken)
        button({left-px(1),foot,px(16),px(6)},"移除密钥","key-forget",false,true);
    button({right-px(34),foot,px(11),px(6)},"取消","key-cancel",false);
    const Rect go{right-px(22),foot,px(22),px(6)};
    if(create||unlock)
        button(go,k.busy?"请稍候":create?"加密保存并启用":"解锁并启用","key-submit",true);
    else if(k.mode==Credential::Active)button(go,"锁定","key-lock",true);
    else if(k.mode==Credential::Forget)button(go,"确认移除","key-remove",true,true);
    else button(go,"返回设置","key-cancel",true);
}
