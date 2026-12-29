// Included once by protocol_ui.cpp in namespace demo. All captions and
// results stay in the local renderer. Hits carry commands and row offsets.
void UI::previewFolder(folder::Card& v,cp::Box origin,int dx,int dy,bool resize){
    if(!v.maximized)v.box=placeCard(origin,dx,dy,resize,folder::minWidth,folder::minHeight);
}
cp::Box UI::placeCard(cp::Box origin,int dx,int dy,bool resize,int minW,int minH)const{
    const auto a=model.runtime.discover().area;
    if(unit<=0)return origin;
    if(resize){
        int x=origin.x+origin.w,y=origin.y+origin.h;
        if(dx)snapAxis(x,dx,unit,gridX,origin.x+minW,a.w,true);
        if(dy)snapAxis(y,dy,unit,gridY,origin.y+minH,a.h,true);
        origin.w=x-origin.x;origin.h=y-origin.y;
    }else{
        if(dx)snapAxis(origin.x,dx,unit,gridX,0,a.w-origin.w,true);
        if(dy)snapAxis(origin.y,dy,unit,gridY,work::top,a.h-origin.h,true);
    }
    return origin;
}
namespace folder {
static string fileSize(int64_t n){
    if(n<1000)return to_string(n)+" B";
    char text[40];
    int level=n<1000000?1:n<1000000000?2:3;
    std::snprintf(text,sizeof(text),"%.1f %s",n/(level==1?1e3:level==2?1e6:1e9),
                  level==1?"KB":level==2?"MB":"GB");
    return text;
}
static string localStamp(int64_t ms){
    std::time_t seconds=ms/1000+9*3600;
    std::tm time{};
    char text[64]{};
#ifdef _WIN32
    if(!ms||gmtime_s(&time,&seconds))return "—";
#else
    if(!ms||!gmtime_r(&seconds,&time))return "—";
#endif
    std::strftime(text,sizeof(text),"%Y/%m/%d %H:%M",&time);
    return text;
}
} // namespace folder
void UI::paintFolder(folder::Card& v){
    using namespace folder;
    const auto& c=canvas::chrome(darkChrome);
    int w=v.box.w,h=v.box.h,side=v.side();
    const auto bounds=physical(v.box);
    const int radius=px(2);
    const auto saved=clip;
    size_t first=hits.size();
    shade(bounds,px(2.4),darkChrome?76:42);
    clip=clipTo(clip,bounds);
    canvas::RoundedFrame mask(*this,bounds,radius);
    const auto X=[&](double x){return bounds.x+px(x);};
    const auto Y=[&](double y){return bounds.y+px(y);};
    auto rect=[&](double x,double y,double width,double height){
        return Rect{X(x),Y(y),X(x+width)-X(x),Y(y+height)-Y(y)};
    };
    auto tap=[&](Rect r,string command){
        add(r,"folder/"+command);
    };
    auto stroke=[&](double x,double y,double a,double b,RGB color,double thickness=.2){
        line(X(x),Y(y),X(a),Y(b),color,std::max(1.,unit*thickness));
    };
    // Truncate on glyph boundaries, including long CJK names and paths.
    auto fit=[&](const string& text,double x,double y,double width,double size,RGB color,bool bold=false,int align=0){
        if(width<=0)return;
        const int font=px(size),limit=px(width);
        size_t i=0,good=0;
        double used=0,dots=runWidth(*this,"…",font,bold);
        while(i<text.size()){
            used+=glyphAdvance(*this,codepoint(text,i),font,bold);
            if(used>limit)break;
            if(used+dots<=limit)good=i;
        }
        label(used>limit?text.substr(0,good)+"…":text,X(x+(align==1?width/2:align?width:0)),Y(y),size,color,align,bold);
    };
    auto symbol=[&](const string& name,double x,double y,RGB color){
        auto seg=[&](double a,double b,double z,double t){
            stroke(x+a,y+b,x+z,y+t,color,.22);
        };
        auto square=[&](double a,double b,double s){
            seg(a,b,a+s,b);seg(a,b,a,b+s);seg(a+s,b,a+s,b+s);seg(a,b+s,a+s,b+s);
        };
        if(name=="close")icon("dismiss",X(x),Y(y),color);
        else if(name=="refresh")icon("restore",X(x),Y(y),color);
        else if(name=="min")seg(-1,0,1,0);
        else if(name=="size"&&!v.maximized)square(-.92,-.92,1.84);
        else if(name=="size"||name=="copy"){
            square(-1.08,-.54,1.65);
            seg(-.54,-.54,-.54,-1.08);seg(-.54,-1.08,1.08,-1.08);
            seg(1.08,-1.08,1.08,.54);seg(.55,.54,1.08,.54);
        }else if(name=="up"){
            seg(-.92,-.1,0,-1);seg(.92,-.1,0,-1);seg(0,-1,0,1);
        }else if(name=="down"){
            seg(-.75,-.35,0,.4);seg(0,.4,.75,-.35);
        }else if(name=="glass"){
            for(double a=0;a<6.28;a+=.3)
                seg(-.25+.83*std::cos(a),-.25+.83*std::sin(a),-.25+.83*std::cos(a+.3),-.25+.83*std::sin(a+.3));
            seg(.4,.4,1.18,1.18);
        }else if(name=="icons"&&!v.icons){
            for(int i:{-1,1})for(int j:{-1,1})box(rect(x+i*.66-.49,y+j*.66-.49,.98,.98),color,px(.2));
        }else if(name=="icons"||name=="sidebar"){
            if(name=="sidebar")square(-1.22,-1.22,2.44);
            if(name=="sidebar")seg(-.35,-1.22,-.35,1.22);
            else for(double i:{-.8,0.,.8}){seg(-1.1,i,-.92,i);seg(-.45,i,1.1,i);}
        }else{
            double d=name=="back"||name=="prev"?-1:1;
            seg(-.42*d,-.86,.46*d,0);seg(.46*d,0,-.42*d,.86);
        }
    };
    auto tile=[&](double x,double y,double width,double height,const string& cmd,const string& text,
                  bool active=false,bool enabled=true,bool primary=false){
        auto r=rect(x,y,width,height);
        bool hot=enabled&&r.contains(mx,my);
        auto color=!enabled?blend(c.dim,c.paper,125):primary?white:hot&&cmd=="close"?0xe64d58u:
                   active||hot?c.blue:c.dim;
        if((active||hot||primary)&&enabled)
            box(r,hot&&cmd=="close"?(darkChrome?0x642f41:0xffeaeb):primary?c.primary:hot?c.hover:c.pale,px(1.1));
        if(text.empty())symbol(cmd,x+width/2,y+height/2,color);
        else fit(text,x+.25,y+height/2,width-.5,1.78,color,primary||active,1);
        tap(r,enabled?cmd:"wait");
    };
    auto fileIcon=[&](double x,double y,double s,bool folder,bool pdf=false){
        if(folder){
            box(rect(x-s*.5,y-s*.42,s*.49,s*.44),0x3188e9,px(.13*s));
            box(rect(x-s*.5,y-s*.29,s,s*.66),0x3188e9,px(.095*s));
            box(rect(x-s*.45,y-s*.2,s*.90,s*.46),0xd3f2ff,px(.08*s));
            box(rect(x-s*.51,y-s*.12,s*1.02,s*.54),0x61b9ff,px(.1*s));
            box(rect(x-s*.495,y-s*.07,s*.99,s*.20),0x80d2ff,px(.09*s),100);
        }else{
            const RGB accent=pdf?0xe06758:0x657edc;
            box(rect(x-s*.36,y-s*.46,s*.72,s*.92),accent,px(.09*s));
            for(int i=0;i<3;i++){
                auto b=y+(i*.167-.2)*s;
                stroke(x-.19*s,b,x+(i==2?.05:.19)*s,b,white,.047*s);
            }
        }
    };

    box(bounds,c.paper);
    box({bounds.x,bounds.y,bounds.w,px(7.75)},darkChrome?0x22334a:0xf6f9ff);
    tap(bounds,"move");
    const auto& f=v.at.filter;
    const auto item=v.selected();
    const bool canRead=v.ready(),canWrite=v.canWrite();
    const bool searching=v.edit==Edit::Search;
    const int bar=side+2;
    fileIcon(4.55,3.9,4.8,true);
    const string title=!v.path.empty()?v.path.back().name:v.at.dir.empty()?"我的文件":"文件夹";
    const bool attachable=cloud&&item&&!item->folder;
    fit(v.home&&!v.readOnly&&v.path.size()==1?title+"  ·  ~":title,8.55,3.9,w-(attachable?56:45),2.55,c.ink,true);
    if(attachable)tile(w-47,1.4,10,5,"attach","问 AI",false,canRead&&!working);
    tile(w-36,1.4,10,5,"new","+ 新建",true,canWrite);
    tile(w-25,1.4,10,5,"copy","另开",false,canRead);
    tile(w-15,1.4,4.6,5,"size","");
    tile(w-10.4,1.4,4.6,5,"min","");
    tile(w-5.8,1.4,4.6,5,"close","");
    tile(1,8,4.6,5,"back","",false,!v.back.empty());
    tile(5.7,8,4.6,5,"forward","",false,!v.forward.empty());
    tile(10.4,8,4.6,5,"up","",false,canRead&&v.path.size()>1);
    tile(w-6,8,5,5,"refresh","",false,!v.loading);
    if(w>=96)tile(w-11.5,8,5,5,"sidebar","",v.tree());
    int pathEnd=w-(w>=96?12:6);
    if(!v.path.empty()){
        int x=16,n=int(v.path.size());
        for(int i=0;i<n;++i){
            if(i>0&&i<n-2){
                if(i==1){
                    fit("…",x,10.5,3,2,c.dim,false,1);
                    x+=3;
                }
                continue;
            }
            if(i>0&&i<n-1&&pathEnd-x<28)continue;
            if(i){symbol("next",x+1,10.5,c.muted);x+=3;}
            int keep=i==0?10:i==n-1?pathEnd-x:std::min(17,pathEnd-x-14);
            int len=std::min(keep,textWidthVU(v.path[i].name,1.82,true)+2);
            auto r=rect(x,8,len,5);
            if(r.contains(mx,my))box(r,c.field,px(1));
            fit(v.path[i].name,x+.75,10.5,len-1.5,1.82,i==n-1?c.ink:c.blue,i==n-1);
            tap(r,"path/"+to_string(i));
            x+=len;
        }
    }
    const int sw=w-37;
    auto search=rect(2,14,sw,5.4);
    box(search,searching?c.blue:c.field,px(1.45));
    if(searching)box(rect(2.17,14.17,sw-.34,5.06),c.paper,px(1.32));
    symbol("glass",4.65,16.7,searching?c.blue:c.muted);
    tap(search,searching?"field":"search");
    if(searching){
        editBox(v.field,rect(7,14,sw-11,5.4),1.9,1);
        tile(sw-3.5,14.35,5,4.7,"apply","确定",true);
    }else{
        fit(f.name.empty()?"按名称筛选":f.name,7,16.7,sw-10,1.85,f.name.empty()?c.muted:c.ink);
        if(!f.name.empty()){
            icon("dismiss",X(sw-.6),Y(16.7),c.dim);
            tap(rect(sw-3,14,5,5.4),"clear-name");
        }
    }
    tile(w-34,14,11,5.4,"deep",v.at.deep?"含子目录":"仅本层",v.at.deep);
    tile(w-22.5,14,8,5.4,"filter",f.facets()?"筛选 "+to_string(f.facets()):"筛选",f.facets()||v.showHidden);
    tile(w-14,14,7,5.4,"sort","排序",v.menu==Menu::Sort);
    tile(w-6.5,14,5,5.4,"icons","");

    box(rect(0,20.5,w,.15),c.edge);
    tap(rect(0,20.7,w,h-27.7),"blank");
    if(side){
        box(rect(0,20.7,side,h-27.7),c.field);
        for(int i=v.treeScroll;i<std::min(v.treeScroll+v.treeLines(),int(v.branches.size()));++i){
            const auto& b=v.branches[i];
            int y=21+(i-v.treeScroll)*5,x=1+std::min(10,b.depth*2);
            auto r=rect(1,y,side-2,4.9);
            bool current=!b.more&&b.id==v.at.dir;
            if(current||r.contains(mx,my))box(r,current?c.hover:c.paper,px(1.15));
            tap(r,"tree/"+to_string(i));
            if(!b.depth)fileIcon(3.6,y+2.45,3.2,true);
            else if(!b.more){
                symbol(b.expanded?"down":"next",x+1.6,y+2.45,current?c.blue:c.dim);
                tap(rect(x,y,3.6,5),"branch/"+to_string(i));
            }
            fit(b.name,x+4.6,y+2.45,side-x-6.1,1.82,current||b.more?c.blue:c.ink,current);
        }
    }
    if(f.facets()){
        const double width=std::min(16.,double(w-bar-9)/f.facets());
        double x=bar;
        auto chip=[&](const string& cmd,const string& text){
            auto r=rect(x,21.4,width-.55,4.6);
            box(r,r.contains(mx,my)?c.hover:c.pale,px(1.2));
            fit(text,x+.7,23.7,width-3.4,1.59,c.blue,false);
            double right=x+width-2;
            stroke(right-.48,23.22,right+.48,24.18,c.blue);
            stroke(right-.48,24.18,right+.48,23.22,c.blue);
            tap(r,cmd);x+=width;
        };
        if(f.kind)chip("type/0",types[f.kind]);
        if(f.period)chip("when/0",times[f.period]);
        if(f.size)chip("bytes/0",sizes[f.size]);
        if(!f.tag.empty())chip("clear-tag","#"+f.tag);
        if(f.favorite)chip("favonly","收藏");
        tile(w-8.5,21.4,7.5,4.6,"reset","重置");
    }
    const int y0=v.contentY(),y1=v.listY(),listWidth=v.width();
    const int endName=w-(listWidth>=68?35:22);
    if(!v.icons){
        auto heading=[&](int x,int width,int which){
            const bool on=v.at.sort==which;
            const auto color=on?c.blue:c.muted;
            label(orders[which],X(x),Y(y0+1.8),1.62,color,0,on);
            if(on){
                double a=x+(which==1?7.8:4.5),b=y0+(v.at.descending?1.49:2.18);
                double d=v.at.descending?.59:-.59;
                stroke(a-.55,b,a,b+d,color);stroke(a+.55,b,a,b+d,color);
            }
            tap(rect(x-.5,y0,width,4),"order/"+to_string(which));
        };
        heading(bar+1,endName-bar-1,0);
        if(listWidth>=68)heading(endName+1,11,2);
        heading(w-21,16,1);
        box({X(bar),Y(y1-.15),px(listWidth-4),1},c.edge);
    }
    const int last=std::min(int(v.rows.size()),v.scroll+v.visible());
    const double span=(listWidth-3.)/v.columns();
    for(int i=v.scroll;i<last;++i){
        const auto& row=v.rows[i];
        int offset=i-v.scroll,y=y1+(offset/v.columns())*v.pitch();
        auto x=side+1.5+span*(offset%v.columns());
        auto r=rect(x,y,span-.2,v.pitch()-.12);
        bool selected=v.at.selected==row.id,over=r.contains(mx,my);
        if(selected||over)box(r,selected?c.hover:c.field,px(1.15));
        tap(r,canRead?"row/"+to_string(i):"wait");
        const auto n=row.name.size();
        const bool pdf=!row.folder&&n>4&&row.name[n-4]=='.'&&
            (row.name[n-3]=='p'||row.name[n-3]=='P')&&(row.name[n-2]=='d'||row.name[n-2]=='D')&&
            (row.name[n-1]=='f'||row.name[n-1]=='F');
        if(v.icons){
            fileIcon(x+span/2,y+4.1,6.6,row.folder,pdf);
            fit(row.name,x+.35,y+8.9,span-.7,1.84,c.ink,selected,1);
            if(v.at.deep)fit(row.path,x+.4,y+11.2,span-.8,1.51,c.muted,false,1);
            else if(!row.folder)fit(fileSize(row.bytes),x+.4,y+11.2,span-.8,1.55,c.muted,false,1);
        }else{
            fileIcon(bar+2.55,y+3,3.7,row.folder,pdf);
            string second=v.at.deep?row.path:"";
            if(!row.tags.empty()){
                for(auto& tag:row.tags)second+=(second.empty()?"#":"   #")+tag;
            }
            fit(row.name,bar+6,y+(second.empty()?3:1.95),endName-bar-6.5,1.96,c.ink,selected);
            if(!second.empty())fit(second,bar+6,y+4.28,endName-bar-6.5,1.49,c.muted);
            if(listWidth>=68)fit(row.folder?"文件夹":fileSize(row.bytes),endName+1,y+3,10.5,1.61,c.dim);
            fit(localStamp(row.modified),w-21,y+3,15.8,1.64,c.dim);
            if(canRead){
                symbol("next",w-3.6,y+3,over?c.blue:c.muted);
                tap(rect(w-5.4,y,4.5,6),"enter/"+to_string(i));
            }
        }
        if(row.favorite){
            double left=v.icons?x+span/2+2:bar+3.55,top=y+(v.icons?5.25:3.1);
            box(rect(left-.18,top-.18,1.94,1.94),selected?c.hover:c.paper,px(1));
            box(rect(left,top,1.58,1.58),0xf6a629,px(.8));
        }
    }
    if(v.rows.size()>unsigned(v.visible())){
        int track=h-y1-7;
        double length=std::max(1.5,double(track)*v.visible()/v.rows.size());
        double start=y1+(track-length)*v.scroll/std::max(1,v.endScroll());
        box(rect(w-.85,start,.48,length),c.muted,px(.25),110);
    }
    if(v.rows.empty()){
        double center=(y1+h-7.)/2;
        const auto& error=v.readError;
        bool missing=error=="not_found"||error=="not_folder";
        string main=v.loading?"正在读取…":
            missing?"原位置不可用":error=="wrong_volume"?"文件卷不匹配":
            error=="denied"?"没有访问权限":error=="no_space"?"文件卷空间不足":
            error=="home_changed"||error=="home_unavailable"?"主目录不可用":
            error=="migration_required"?"等待合并旧文件":error=="recovery_required"?"文件卷需要恢复":
            error=="home_limit"?"目录项目过多":!error.empty()?"文件卷未连接":
            f.active()||(searching&&!v.field.draft.empty())?"没有匹配的项目":"这个文件夹是空的";
        string hint;
        if(!v.loading){
            if(missing)hint="可以返回上个位置，或打开我的文件";
            else if(error=="wrong_volume")hint="请连接与此桌面配对的文件卷";
            else if(error=="no_volume")hint="请先为当前启动入口配置文件盘";
            else if(error=="denied")hint="请检查目录权限，或返回上个位置";
            else if(error=="no_space")hint="释放空间后刷新，旧文件会保留";
            else if(error=="migration_required")hint="请用可写文件卷重新启动";
            else if(!error.empty())hint="请检查这台虚拟机的文件盘";
            else if(f.active()||searching)hint="试试更短的名称或更少的条件";
            else if(canWrite)hint="使用右上角的新建添加文件夹或文稿";
        }
        if(h-7-y1>=21){
            fileIcon((side+w)*.5,center-4.5,7.1,true);
            center+=1.8;
        }
        fit(main,bar,center-1.2,listWidth-4,2.02,c.ink,true,1);
        fit(hint,bar,center+1.9,listWidth-4,1.74,c.muted,false,1);
        if(!v.loading&&missing)tile(16,8,14,5,"home","我的文件",true);
    }
    // Keep actions at the edges for the maximized view. The floating shell
    // controls retain their hit areas over the bottom center of the board.
    box(rect(0,h-7,w,7),darkChrome?0x22334a:0xf6f9ff);
    box({X(0),Y(h-7),bounds.w,1},c.edge);
    if(v.saving||v.loading||(!v.notice.empty()&&!item)){
        string message=v.saving?"正在保存…":v.loading?"正在更新…":v.notice;
        fit(message,2.5,h-3.5,w-23,1.82,c.blue,true);
    }else if(item){
        tile(1.5,h-6,7,5,"enter","打开",true);
        tile(8.8,h-6,7,5,"info","信息");
        int x=16;
        tile(x,h-6,8,5,"rename","改名",false,canWrite);
        tile(x+8.2,h-6,9,5,"favorite",item->favorite?"已收藏":"收藏",item->favorite,canWrite);
        if(v.at.deep)tile(x+17.6,h-6,7,5,"locate","定位");
        if(!v.notice.empty()){
            const double start=x+(v.at.deep?25:18);
            const double end=w-(v.previous.empty()&&v.next.empty()?5:20);
            if(end-start>=9)fit(v.notice,start,h-3.5,end-start,1.73,c.blue,false,2);
        }
    }else if(canRead){
        auto count=to_string(v.rows.size())+" 项";
        if(!v.previous.empty()||!v.next.empty())
            count=to_string(v.offset+1)+"–"+to_string(v.offset+v.rows.size())+" 项";
        fit(v.readOnly?count+"   ·   只读":count,2.6,h-3.5,18,1.75,c.dim);
        if(!v.readOnly&&w>=73)fit("双击打开  ·  Ctrl + F 筛选",22,h-3.5,w-44,1.64,c.muted);
    }
    if(!v.previous.empty()||!v.next.empty()){
        // A byte-limited reply can be shorter than the item limit. Never
        // derive a page number from offset/limit.
        tile(w-17,h-6,6,5,"prev","",false,!v.previous.empty());
        tile(w-10,h-6,6,5,"next","",false,!v.next.empty());
    }
    if(!v.maximized){
        for(double d:{1.4,2.15})stroke(w-.85-d,h-.85,w-.85,h-.85-d,c.muted,.18);
        tap(rect(w-4,h-4,4,4),"resize");
    }

    auto popup=[&](double x,double y,double width,double height){
        tap(bounds,"cancel");
        auto pane=rect(x,y,width,height);
        shade(pane,px(2.4),darkChrome?134:68);
        box(pane,c.edge,px(1.85));
        box({pane.x+1,pane.y+1,pane.w-2,pane.h-2},c.paper,px(1.8));
        tap(pane,"wait");
    };
    if(v.form()){
        auto x=(w-52)*.5,y=(h-24)*.5;
        box(bounds,0x091c3e,0,60);
        popup(x,y,52,24);
        const bool rename=v.edit==Edit::Rename,tag=v.edit==Edit::Tag,filter=v.edit==Edit::TagFilter;
        string title=rename?"重命名":tag?"添加标签":filter?"按标签筛选":
                     v.edit==Edit::NewFolder?"新建文件夹":"新建空文稿";
        label(title,X(x+2.5),Y(y+3.8),2.35,c.ink,0,true);
        box(rect(x+2.5,y+7,47,6),c.blue,px(1.25));
        box(rect(x+2.68,y+7.18,46.64,5.64),c.field,px(1.1));
        auto input=rect(x+3.5,y+7,45,6);
        if(!v.saving)editBox(v.field,input,2.03,1);
        else fit(v.field.draft,x+3.5,y+10,45,2.03,c.dim);
        tap(rect(x+2.5,y+7,47,6),"field");
        fit(!v.notice.empty()?v.notice:v.saving?"保存中":filter?"匹配完整标签":tag?"保存到本机":"",x+2.5,y+18.75,25,1.74,
            v.notice.empty()?c.dim:darkChrome?0xff9caa:0xc23949);
        tile(x+28,y+16,9,5.5,"cancel","取消",false,!v.saving);
        tile(x+38,y+16,11.5,5.5,"apply","确定",false,!v.saving,true);
    }else if(v.menu==Menu::Create){
        popup(w-36,7,21,13);
        tile(w-35,8,19,5.5,"mkdir","新建文件夹");
        tile(w-35,13.5,19,5.5,"create-file","新建空文稿");
    }else if(v.menu==Menu::Sort){
        popup(w-24,19.5,21,24);
        for(int i=0;i<4;i++){
            bool active=v.at.sort==i;
            string name=orders[i];
            if(active)name+=v.at.descending?" · 降序":" · 升序";
            tile(w-23,20.5+5.5*i,19,5.5,"order/"+to_string(i),name,active);
        }
    }else if(v.menu==Menu::Filter){
        double x=w-58,y=std::min(h-42,20);
        popup(x,y,56,41);
        label("类型",X(x+2.6),Y(y+4),1.74,c.ink,0,true);
        for(int i=0;i<10;++i)
            tile(x+10+8.8*(i%5),y+1.6+5.1*(i/5),8.5,4.8,"type/"+to_string(i),types[i],f.kind==i);
        label("修改于",X(x+2.6),Y(y+15),1.74,c.ink,0,true);
        label("大小",X(x+2.6),Y(y+21.2),1.74,c.ink,0,true);
        for(int i=0;i<4;++i){
            tile(x+10+11*i,y+12.5,10.8,5,"when/"+to_string(i),times[i],f.period==i);
            tile(x+10+11*i,y+18.7,10.8,5,"bytes/"+to_string(i),sizes[i],f.size==i);
        }
        box({X(x+2),Y(y+25),px(52),1},c.edge);
        tile(x+2,y+27,13,5.6,"favonly","仅收藏",f.favorite);
        tile(x+16,y+27,19,5.6,"tag-filter",f.tag.empty()?"指定标签":"#"+f.tag,!f.tag.empty(),canRead);
        tile(x+41,y+27,13,5.6,"reset","全部重置");
        tile(x+2,y+33.5,21,5.6,"hidden",v.showHidden?"已显示隐藏项":"显示隐藏项",v.showHidden);
        fit("Ctrl + H",x+24.5,y+36.3,12,1.7,c.muted);
    }else if(v.menu==Menu::Details&&item){
        auto x=(w-53)*.5,y=(h-43)*.5;
        box(bounds,0x091c3e,0,54);
        popup(x,y,53,43);
        fileIcon(x+5.6,y+5,5.5,item->folder);
        fit(item->name,x+10.3,y+4.9,35.8,2.15,c.ink,true);
        icon("dismiss",X(x+49.4),Y(y+4),c.dim);
        tap(rect(x+46.9,y+1.5,5,5),"cancel");
        string kind=item->folder?"文件夹":"文件   "+fileSize(item->bytes);
        fit(kind+"    ·    "+localStamp(item->modified)+" JST",x+3,y+10.5,47,1.81,c.dim);
        fit("位置   "+(v.at.deep?item->path:v.path.back().name),x+3,y+15.1,47,1.81,c.dim);
        box({X(x+3),Y(y+18),px(47),1},c.edge);
        fit("标签  "+to_string(item->tags.size()),x+3,y+21.5,20,1.85,c.ink,true);
        int pages=std::max(1,(int(item->tags.size())+3)/4);
        int page=std::clamp(v.tagPage,0,pages-1);
        if(pages>1){
            tile(x+16,y+19,5,5,"tag-prev","‹",false,page>0);
            tile(x+22,y+19,5,5,"tag-next","›",false,page+1<pages);
        }
        tile(x+32,y+19,18,5,"tag","+ 添加标签",true,canWrite);
        for(int i=0;i<4&&4*page+i<int(item->tags.size());++i){
            int idx=4*page+i;
            double tx=x+3+24*(i%2),ty=y+25+5*(i/2);
            box(rect(tx,ty,23,4.6),c.field,px(1.05));
            fit(item->tags[idx],tx+1,ty+2.3,17.5,1.74,c.ink);
            if(canWrite){
                icon("dismiss",X(tx+20.8),Y(ty+2.3),c.dim);
                tap(rect(tx+18.6,ty,4.4,4.6),"untag/"+to_string(idx));
            }
        }
        tile(x+2.5,y+36.2,11,5,"locate","定位");
        tile(x+14,y+36.2,11,5,"rename","改名",false,canWrite);
        tile(x+26,y+36.2,11,5,"favorite",item->favorite?"已收藏":"收藏",item->favorite,canWrite);
        tile(x+39,y+36.2,11,5,"enter","打开",false,true,true);
    }
    mask.finish();
    clip=saved;
    for(size_t i=first;i<hits.size();++i){
        hits[i].cardBounds=bounds;hits[i].cardRadius=radius;
    }
}
