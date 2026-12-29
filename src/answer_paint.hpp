// Included by protocol_ui.cpp in namespace demo. This is a trusted shell
// surface. All text is inert, including anything that looks like markup.
void UI::paintAnswers(){
    auto& c=transcript;
    const auto& shell=canvas::chrome(darkChrome);
    const auto card=physical(c.box);
    const auto oldClip=clip;
    const auto firstHit=hits.size();
    const int radius=px(3);
    surface(card,3);
    clip=clipTo(clip,card);
    add(card,"answer/move",0,0,radius);
    const int x=card.x,right=x+card.w,y=card.y,bottom=y+card.h;
    const int cy=y+px(4.1);
    for(int j=-1;j<=1;++j)for(int i=0;i<2;++i){
        int size=std::max(2,px(.34));
        box({x+px(2.6+i*.82),cy+px(j*.84)-size/2,size,size},shell.muted,size/2);
    }
    label("对话记录",x+px(5.5),cy,2.25,shell.ink,0,true);
    if(c.box.w>=55&&!c.turns.empty())
        label(to_string(c.turns.size())+" 轮",x+px(16.3),cy,1.64,shell.muted);
    const Rect toggle{right-px(25.5),y+px(1),px(18),px(6)};
    if(toggle.contains(mx,my))box(toggle,shell.field,px(1.5));
    label("自动隐藏",toggle.x+px(1),cy,1.81,shell.dim);
    const Rect track{right-px(14.4),cy-px(1.55),px(5.8),2*px(1.55)};
    box(track,c.autoHide?shell.primary:blend(shell.paper,shell.dim,110),track.h/2);
    const int pad=std::max(1,px(.32)),knob=track.h-pad*2;
    box({track.x+(c.autoHide?track.w-knob-pad:pad),track.y+pad,knob,knob},white,knob/2);
    add(toggle,"answer/auto");
    Rect close{right-px(7.5),y+px(1),px(6),px(6)};
    if(close.contains(mx,my))box(close,shell.hover,px(3));
    icon("dismiss",close.cx(),close.cy(),shell.dim);
    add(close,"answer/close");

    const int margin=px(3.2),col=x+margin;
    const Rect body{x+1,y+px(8),card.w-2,card.h-px(18)};
    const int limit=body.y+body.h;
    const auto thin=std::max(1,px(.1));
    box({col,body.y-thin,card.w-2*margin,thin},shell.edge);
    box({col,limit,card.w-2*margin,thin},shell.edge);
    add(body,"answer/scroll");
    const auto length=card.w-2*margin;
    const int row=px(3.24),gap=px(1.4),head=px(4.35);
    const double font=2.01;
    auto range=c.layout(length,body.h,row,[&](const AnswerCard::Turn& turn,AnswerCard::Layout& layout){
        if(!turn.question.empty()){
            layout.question=wrapGlyphs(*this,turn.question,int(length*.81)-px(4),px(font));
            layout.questionHeight=int(layout.question.size())*row+2*gap;
            for(auto& s:layout.question)layout.bubble=std::max(layout.bubble,
                int(std::ceil(runWidth(*this,s,px(font),false)))+px(4));
        }
        const bool pending=c.pending&&turn.id==c.turns.back().id;
        layout.reply=wrapGlyphs(*this,pending?"正在回答…":turn.reply,length,px(font));
        if(!turn.notice.empty()){
            const auto& s=turn.notice;
            layout.notice=wrapGlyphs(*this,s.rfind(" · ",0)==0?s.substr(4):s,length-px(3),px(1.74));
        }
        layout.height=gap+layout.questionHeight+head+int(layout.reply.size())*row+gap;
        if(!layout.notice.empty())layout.height+=int(layout.notice.size())*row+gap;
        if(!turn.sources.empty())layout.height+=head+gap+int(turn.sources.size())*(2*row+gap);
    });
    clip=clipTo(clip,body);
    auto lines=[&](const std::vector<string>& text,int left,int pos,RGB color,double size){
        const int last=std::min(int(text.size()),1+(limit-pos)/row);
        for(int j=std::max(0,(body.y-pos)/row);j<last;++j)
            label(text[j],left,pos+j*row+row/2,size,color);
    };
    if(c.turns.empty())label("还没有对话",card.cx(),body.cy(),2,shell.muted,1);
    int start=body.y-c.offset;
    for(auto i=range.first;i<range.second;++i){
        const auto& turn=c.turns[i];
        const auto& layout=c.cache.at(turn.id);
        int pos=start+gap;
        if(layout.questionHeight){
            const int left=right-margin-layout.bubble;
            box({left,pos,layout.bubble,layout.questionHeight},shell.pale,px(2));
            lines(layout.question,left+px(2),pos+gap,shell.ink,font);
            pos+=layout.questionHeight;
        }
        const auto accent=turn.receipt?shell.green:shell.blue;
        const int mid=pos+head/2;
        box({col,mid-px(.49),px(.98),px(.98)},accent,px(.49));
        label(turn.receipt?"系统回执":"云端模型",col+px(1.9),mid,1.78,accent,0,true);
        if(!turn.reply.empty()){
            const Rect copy{right-margin-px(6.2),pos,px(6.2),head};
            if(copy.contains(mx,my))box(copy,shell.field,px(1.4));
            label("复制",copy.cx(),mid,1.65,shell.muted,1);
            add(copy,"answer/copy/"+to_string(turn.id));
        }
        pos+=head;
        lines(layout.reply,col,pos,shell.ink,font);
        pos+=int(layout.reply.size())*row;
        if(!turn.sources.empty()){
            pos+=gap;
            label("搜索来源  "+to_string(turn.sources.size()),col,pos+head/2,1.72,shell.dim,0,true);
            pos+=head;
            for(size_t j=0;j<turn.sources.size();++j,pos+=2*row+gap){
                if(pos>=limit||pos+2*row<=body.y)continue;
                const auto& source=turn.sources[j];
                Rect tile{col,pos,length,2*row};
                const auto visible=clipTo(body,tile);
                const bool hover=visible.contains(mx,my);
                box(tile,hover?shell.hover:shell.field,px(1.2));
                label("["+to_string(j+1)+"]",col+px(2.35),pos+row,1.66,shell.blue,1,true);
                const auto saved=clip;
                const int textX=col+px(4.8),textW=length-px(15);
                clip=clipTo(clip,{textX,pos,textW,2*row});
                auto brief=[&](const string& text,int cy,double size,RGB color){
                    auto lines=wrapGlyphs(*this,text,textW-px(1.8),px(size));
                    if(!lines.empty())label(lines.front()+(lines.size()>1?"…":""),textX,cy,size,color);
                };
                brief(source.title,pos+row/2+px(.16),1.76,shell.ink);
                brief(source.url,pos+row+row/2-px(.16),1.53,shell.dim);
                clip=saved;
                label("复制链接",col+length-px(5),pos+row,1.6,shell.blue,1);
                add(visible,"answer/source/"+to_string(turn.id)+"/"+to_string(j));
            }
        }
        if(!layout.notice.empty()){
            pos+=gap/2;
            box({col,pos,px(.32),int(layout.notice.size())*row},shell.edge,px(.16));
            lines(layout.notice,col+px(1.3),pos,shell.dim,1.74);
        }
        start+=layout.height;
        if(i+1<c.turns.size())box({col,start-thin,length,thin},shell.edge);
    }
    if(c.earlier||c.later){
        Rect bar{right-px(2.6),body.y,px(2.5),body.h};
        c.trackY=bar.y;
        const double fraction=std::clamp(c.viewEnd-c.viewStart,0.,1.);
        c.thumbHeight=std::clamp(int(bar.h*fraction),px(2.8),bar.h-1);
        c.thumbY=bar.y+int(std::lround((bar.h-c.thumbHeight)*c.viewStart/std::max(1.e-9,1.-fraction)));
        const int w=px(bar.contains(mx,my)?.86:.52);
        box({bar.cx()-w/2,c.thumbY,w,c.thumbHeight},shell.muted,w/2,bar.contains(mx,my)?190:110);
        add(bar,"answer/bar");
    }
    clip=clipTo(oldClip,card);
    const int foot=bottom-px(5.65);
    if(c.later){
        const Rect latest{col-px(1),foot-px(2.55),px(13),px(5.1)};
        if(latest.contains(mx,my))box(latest,shell.hover,px(2));
        label("回到最新",latest.cx(),foot,1.83,shell.blue,1,true);
        add(latest,"answer/latest");
    }else if(c.unsaved)label("偏好未保存",col,foot,1.72,shell.dim);
    else if(c.box.w>=58)label("仅本次会话",col,foot,1.72,shell.muted);
    const Rect ask{right-px(25.5),foot-px(2.95),px(19.5),px(5.9)};
    box(ask,ask.contains(mx,my)?0x254cce:shell.primary,ask.h/2);
    label(working?"停止":"继续提问",ask.cx(),ask.cy(),1.95,white,1,true);
    add(ask,working?"answer/stop":"answer/prompt");
    const Rect grip{right-px(5.5),bottom-px(5.5),px(5.5),px(5.5)};
    for(double t:{1.45,2.25,3.05})
        line(right-px(1.45+t),bottom-px(1.45),right-px(1.45),bottom-px(1.45+t),
             grip.contains(mx,my)?shell.blue:shell.muted,float(unit*.18));
    add(grip,"answer/resize");
    clip=oldClip;
    for(size_t i=firstHit;i<hits.size();++i){hits[i].cardBounds=card;hits[i].cardRadius=radius;}
}
