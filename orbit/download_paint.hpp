// Included inside namespace demo by the trusted, local UI only.
void UI::paintDownloads(){
    using namespace downloads;
    auto& v=*downloadsView;
    auto& p=v.picker;
    const auto& c=canvas::chrome(darkChrome);
    const auto area=model.runtime.discover().area;
    auto b=physical({(area.w-84)/2,(area.h-74)/2,84,74});
    auto X=[&](double x){return b.x+px(x);};
    auto Y=[&](double y){return b.y+px(y);};
    auto r=[&](double x,double y,double w,double h){return Rect{X(x),Y(y),X(x+w)-X(x),Y(y+h)-Y(y)};};
    auto fit=[&](const string& s,double x,double y,double w,double size,RGB color,bool bold=false){
        size_t i=0,last=0;
        int font=px(size),limit=px(w);
        double used=0,dots=runWidth(*this,"…",font,bold);
        while(i<s.size()){
            used+=glyphAdvance(*this,codepoint(s,i),font,bold);
            if(used>limit)break;
            if(used+dots<=limit)last=i;
        }
        label(used>limit?s.substr(0,last)+"…":s,X(x),Y(y),size,color,0,bold);
    };
    auto lineAt=[&](double y){box(r(3,y,78,.13),c.edge);};
    auto button=[&](double x,double y,double w,const string& title,const string& op,bool primary=false,bool enabled=true){
        auto a=r(x,y,w,5.4);
        bool over=a.contains(mx,my)&&enabled;
        box(a,!enabled?c.field:primary?c.primary:over?c.hover:c.pale,px(1.5));
        label(title,a.cx(),a.cy(),1.88,!enabled?c.muted:primary?white:c.blue,1,true);
        if(enabled)add(a,"dl/"+op,0,0,px(1.5));
    };
    auto folderIcon=[&](double x,double y,RGB color){
        box(r(x,y-1.4,1.64,1.2),color,px(.36));
        box(r(x,y-1,3.7,2.4),color,px(.44));
        box(r(x,y-.75,3.7,.22),c.paper,0,100);
    };
    const RGB warn=darkChrome?0xffafa5:0xb63537;
    surface(b);
    auto cross=r(76,2.35,5,5);
    box(cross,cross.contains(mx,my)?c.hover:c.field,px(2.5));
    for(int sign:{-1,1})line(cross.cx()-px(.8),cross.cy()-sign*px(.8),
        cross.cx()+px(.8),cross.cy()+sign*px(.8),c.dim,std::max(1.,unit*.22));
    add(cross,"dl/close");
    label(p.id?"另存为":"下载",X(3.5),Y(5),2.85,c.ink,0,true);
    if(p.id){
        add(physical({29,0,6,work::top}),"ime/cycle");
        fit(p.host.empty()?"Orbit   /   本机站点":"Orbit   /   "+p.host,15,5.2,57,1.84,c.dim);
        auto& d=p.folder;
        const bool browse=!p.busy&&!p.creating;
        button(3,10,15,"我的文件","root",false,browse);
        button(19,10,12,"上一级","up",false,browse&&d.path.size()>1);
        button(65,10,16,"新建文件夹","new",false,browse);
        string trail;
        for(auto i=d.path.rbegin();i!=d.path.rend();++i){
            auto more=i->name+(trail.empty()?"":"   /   "+trail);
            if(!trail.empty()&&textWidthVU(more,1.85,true)>27){trail="…   /   "+trail;break;}
            trail=more;
        }
        fit(trail,33,12.7,31,1.85,c.ink,true);
        box(r(3,17,78,31.6),c.field,px(1.7));
        if(p.busy||d.rows.empty()){
            label(p.busy?(p.creating?"正在创建文件夹":"正在读取文件夹"):"当前目录没有子文件夹",b.cx(),Y(32.8),2,c.dim,1);
        }else for(size_t i=0;i<d.rows.size()&&i<directories;++i){
            const auto& row=d.rows[i];
            auto y=17.8+i*5;
            auto rowRect=r(3.6,y,76.8,5);
            if(browse&&rowRect.contains(mx,my))box(rowRect,c.hover,px(1.2));
            folderIcon(5.5,y+2.5,c.blue);
            fit(row.name,11,y+2.5,62,1.94,c.ink);
            for(int sign:{-1,1})line(X(77),Y(y+2.5+sign*.68),X(77.7),Y(y+2.5),c.muted,std::max(1.,unit*.19));
            if(browse)add(rowRect,"dl/dir/"+row.id);
        }
        if(!d.previous.empty()||!d.next.empty()){
            button(57,49.4,11,"上一页","prev",false,browse&&!d.previous.empty());
            button(69,49.4,11,"下一页","next",false,browse&&!d.next.empty());
        }
        auto& edit=p.field();
        const char* hint=p.creating?"创建后将进入新文件夹，原文件名会保留":"同名时保留两份，自动添加序号";
        fit(p.notice.empty()?hint:p.notice,4,52,52,1.72,p.notice.empty()||p.busy?c.dim:warn);
        label(p.creating?"文件夹名":"文件名",X(3.6),Y(58.7),1.94,c.dim,0,true);
        auto field=r(13,55.65,68,6.1);
        box(field,edit.overflow?warn:c.blue,px(1.4));
        box(r(13.17,55.82,67.66,5.76),c.field,px(1.23));
        editBox(edit,r(14.6,55.65,64.8,6.1),2.02,1);
        if(!p.creating||!p.busy)add(field,"dl/edit");
        imeX=field.x;imeY=field.cy();
        button(48,65.4,14,p.creating?"返回":"取消","close",false,!(p.creating&&p.busy));
        button(63,65.4,18,p.creating?"创建":"保存",p.creating?"mkdir":"save",true,
               !p.busy&&!edit.overflow&&!edit.draft.empty());
        return;
    }
    label("Orbit    /    Ctrl+J",X(12),Y(5.2),1.78,c.dim);
    box(r(3,10,78,10),c.field,px(1.7));
    label("每次下载前询问保存位置",X(5.4),Y(13.2),2.03,c.ink,0,true);
    label("默认保存到「我的文件 / 下载」     Shift + 单击可另存为",X(5.4),Y(17),1.65,c.dim);
    box(r(71.2,13,7.2,4),v.ask?c.primary:c.muted,px(2));
    box(r(v.ask?74.8:71.6,13.4,3.2,3.2),white,px(1.6));
    add(r(3,10,78,10),"dl/ask");
    if(v.rows.empty()){
        folderIcon(39.7,37,c.blue);
        label("还没有下载记录",b.cx(),Y(43),2.17,c.ink,1,true);
        label("这里只显示本次启动的任务，已保存的文件会保留。",b.cx(),Y(48),1.74,c.dim,1);
    }
    for(int row=0;row<perPage;++row){
        auto i=size_t(v.page*perPage+row);
        if(i>=v.rows.size())break;
        auto& item=v.rows[i];
        auto y=21.5+row*10.1;
        const bool active=item.active(),saved=item.state==Phase::Saved,failed=item.state==Phase::Failed;
        const auto accent=failed?warn:active?c.blue:saved?c.green:c.muted;
        auto icon=r(4,y+1.35,6.4,6.4);
        box(icon,c.pale,px(2.1));
        auto stroke=[&](double x,double a,double w,double t){
            line(X(7.2+x),Y(y+4.55+a),X(7.2+w),Y(y+4.55+t),accent,std::max(1.,unit*.26));
        };
        if(saved){
            stroke(-1.34,0,-.48,.86);stroke(-.48,.86,1.44,-1.02);
        }else if(active){
            stroke(0,-1.36,0,.48);
            for(int s:{-1,1})stroke(0,.48,1*s,-.4);
            stroke(-1.33,1.38,1.33,1.38);
        }else for(int s:{-1,1})stroke(-1,s,1,-s);
        fit(item.name,12.4,y+2.6,50.5,2.04,c.ink,true);
        auto text=saved?"已保存到 "+item.place:failed?item.problem:item.state==Phase::Cancelled?string("已取消"):
            item.state==Phase::Saving?string("正在保存"):item.state==Phase::Receiving?string("正在下载"):
            item.state==Phase::Choosing?string("等待选择位置"):string("正在准备");
        if(saved)text+="   ·   "+folder::fileSize(item.total);
        if(active){
            text+="   "+folder::fileSize(item.progress);
            if(item.total)text+=" / "+folder::fileSize(item.total);
            box(r(12.4,y+8.27,48,.43),c.edge,px(.2));
            if(item.total&&item.progress)box(r(12.4,y+8.27,48.*item.progress/item.total,.43),c.blue,px(.2));
        }
        if(!item.host.empty())text+="   ·   "+item.host;
        fit(text,12.4,y+6.15,50.6,1.72,failed?warn:c.dim);
        if(active||saved)button(65,y+2,15,saved?"定位":"取消",(saved?"locate/":"cancel/")+std::to_string(item.id));
        if(row!=perPage-1)lineAt(y+9.6);
    }
    lineAt(62.8);
    button(3.4,65.4,22,"打开下载文件夹","folder");
    if(!v.error.empty())fit(v.error,27,68,30,1.7,warn);
    if(v.rows.size()>perPage){
        button(57,65.4,11,"上一页","prev",false,v.page>0);
        button(69,65.4,11,"下一页","next",false,(v.page+1)*perPage<int(v.rows.size()));
    }else if(v.error.empty())label("同名文件自动保留两份",X(80),Y(68.1),1.72,c.dim,2);
}
