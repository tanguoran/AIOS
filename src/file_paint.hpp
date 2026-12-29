// Local-only document viewer and install sheet. Button identifiers contain
// no file or package data. The dimmed system layer owns every hit.
void UI::paintFile(){
    using opening::Stage;
    auto& v=*fileView;
    const auto& c=canvas::chrome(darkChrome);
    const bool preview=v.stage==Stage::Image||v.stage==Stage::Text;
    const bool installing=v.stage==Stage::Install,confirm=v.stage==Stage::Confirm,done=v.stage==Stage::Installed;
    const auto area=model.runtime.discover().area;
    int h=preview?78:60;
    auto b=physical(work::frame({(area.w-90)/2,(area.h-h)/2,90,h},work::usable(area)));
    auto X=[&](double x){return b.x+px(x);};
    auto Y=[&](double y){return b.y+px(y);};
    auto r=[&](double x,double y,double w,double ht){return Rect{X(x),Y(y),X(x+w)-X(x),Y(y+ht)-Y(y)};};
    auto fit=[&](const string& s,double x,double y,double w,double size,RGB color,bool bold=false){
        size_t i=0,last=0;
        int f=px(size),limit=px(w);
        double used=0,dots=runWidth(*this,"…",f,bold);
        while(i<s.size()){
            used+=glyphAdvance(*this,codepoint(s,i),f,bold);
            if(used>limit)break;
            if(used+dots<=limit)last=i;
        }
        label(used>limit?s.substr(0,last)+"…":s,X(x),Y(y),size,color,0,bold);
    };
    auto button=[&](double x,double w,const string& title,const string& op,bool primary=false){
        auto a=r(x,h-9,w,5.8);
        box(a,primary?c.primary:a.contains(mx,my)?c.hover:c.pale,px(1.5));
        label(title,a.cx(),a.cy(),1.95,primary?white:c.blue,1,true);
        add(a,"open/"+op,0,0,px(1.5));
    };
    surface(b);
    auto title=preview?"文件预览":confirm?"安装 Linux 应用":done?"应用已安装":
               installing?"正在安装":v.stage==Stage::Error?"无法打开":v.stage==Stage::Check?"正在检查安装包":"正在读取";
    label(title,X(4),Y(5.6),2.85,c.ink,0,true);
    fit(folder::fileSize(v.source.bytes),61,5.7,17,1.84,c.muted);
    if(!installing){
        auto cross=r(79.8,3,5,5);
        box(cross,cross.contains(mx,my)?c.hover:c.field,px(2.5));
        icon("dismiss",cross.cx(),cross.cy(),c.dim);
        add(cross,"open/close",0,0,px(2.5));
    }
    fit(v.source.name,4,11,80,2.08,c.dim);
    box(r(4,15,80,.12),c.edge);
    if(v.stage==Stage::Text){
        size_t pos=v.begin;
        for(int line=0;line<16&&pos<v.text.size();++line){
            string row;
            double used=0;
            while(pos<v.text.size()){
                if(v.text[pos]=='\n'){++pos;break;}
                size_t start=pos;
                auto cp=codepoint(v.text,pos);
                double width=cp=='\t'?4*glyphAdvance(*this,' ',px(2.07),false):glyphAdvance(*this,cp,px(2.07),false);
                if(used+width>px(79)&&!row.empty()){pos=start;break;}
                if(cp=='\t')row+="    ";else row.append(v.text,start,pos-start);
                used+=width;
            }
            label(row,X(4),Y(18.5+line*3.09),2.07,c.ink);
        }
        v.end=pos;
        if(v.text.empty())label("空文稿",X(44),Y(40),2.5,c.muted,1);
        if(!v.previous.empty())button(4,12,"上一页","prev");
        if(v.end<v.text.size())button(17,12,"下一页","next");
        label("第 "+to_string(v.previous.size()+1)+" 页",X(44),Y(h-6.1),1.87,c.muted,1);
        button(69,15,"完成","close",true);
    }else if(v.stage==Stage::Image){
        double k=std::min(double(px(80))/v.w,double(px(49))/v.h);
        int w=std::max(1,int(v.w*k)),height=std::max(1,int(v.h*k));
        blit({X(44)-w/2,Y(41.5)-height/2,w,height},v.pixels.data(),v.w,v.h,0,255,false);
        label(to_string(v.w)+" × "+to_string(v.h),X(4),Y(h-6.1),1.9,c.dim);
        button(69,15,"完成","close",true);
    }else if(v.stage==Stage::Error){
        fit(v.reason,4,24,80,2.1,c.ink,true);
        fit("原文件仍在「我的文件」中。",4,31,80,2.0,c.dim);
        button(69,15,"知道了","close",true);
    }else if(confirm||installing||done){
        box(r(4,18,80,14),c.field,px(1.6));
        fit(v.info.name,6.5,22.4,72,2.48,c.ink,true);
        fit(string("版本  ")+v.info.version+"   ·   "+v.info.arch+
            (v.info.bytes?"   ·   预计占用 "+folder::fileSize(v.info.bytes):""),6.5,27.6,74,1.89,c.dim);
        if(confirm){
            fit(v.online?"此应用可访问公网，并拥有独立的本机数据目录。":"此应用在离线环境运行，使用独立的本机数据目录。",4,36.5,80,2.0,c.ink);
            fit("软件包来自本地文件，未验证发布者。请只安装你信任的软件。",4,41.8,80,1.84,c.dim);
            button(49,14,"取消","close");
            button(65,19,"确认安装","install",true);
        }else if(done){
            fit(v.existing?"此应用已安装，保留原版本和数据。可直接打开已安装的应用。":
                v.unflushed?"应用已添加，磁盘同步未确认。请在重启后核对程序坞。":
                "已添加到程序坞的「全部应用」。按 F7 可再次打开。",4,39,80,2.06,v.unflushed?c.ink:c.green);
            button(49,14,"完成","close");
            button(65,19,"打开应用","run",true);
        }else{
            label("正在解包和检查应用入口…",X(4),Y(39),2.02,c.ink);
            label("已解包 "+folder::fileSize(v.progress),X(4),Y(50),1.9,c.blue);
        }
    }else{
        auto fraction=std::clamp(double(v.progress)/std::max<int64_t>(1,v.source.bytes),0.,1.);
        label(v.stage==Stage::Check?"检查安装包信息和处理器架构…":"正在核对所选文件…",X(4),Y(25),2.16,c.ink);
        box(r(4,32,80,1.1),c.field,px(.55));
        if(fraction>0)box(r(4,32,80*fraction,1.1),c.primary,px(.55));
        label(to_string(int(100*fraction))+"%",X(4),Y(38),1.9,c.blue);
        button(69,15,"取消","close");
    }
}
