// Included in protocol_main.cpp. Input to the trusted conversation window
// is local. A conversation hit is never an app event or a model operation.
void Session::startAnswers(){
    const auto items=answerPrefs.open();
    if(!aios::desktop::answerValid({{"items",items}}))return;
    auto& c=ui.transcript;
    const auto& item=items[0];
    c.box={item.at("x"),item.at("y"),item.at("w"),item.at("h")};
    c.autoHide=item.at("auto");
    c.fit(s.runtime.discover().area);
}
void Session::saveAnswers(){
    auto& c=ui.transcript;
    const auto b=c.box;
    c.unsaved=!answerPrefs.available()||!answerPrefs.save(nlohmann::json::array({
        {{"x",b.x},{"y",b.y},{"w",b.w},{"h",b.h},{"auto",c.autoHide}}}));
    if(c.unsaved)s.notice="回答卡偏好未保存";
}
void Session::copyAnswer(const string& text){
    auto& board=canvas::input::clipboard();
    s.notice=!text.empty()&&board.deliver(board.request(),text)?"已复制回答":"未复制，请检查内容长度";
    noticeUntil=std::time(nullptr)+3;
}
void Session::answerAction(const string& action){
    auto& c=ui.transcript;
    if(!c.open||ui.panel!=Panel::None)return;
    if(action=="answer/close")ui.blurAnswers(true);
    else if(action=="answer/auto"){
        c.autoHide=!c.autoHide;
        saveAnswers();
    }else if(action=="answer/latest")c.go(AnswerCard::Jump::End);
    else if(action=="answer/prompt"&&!ui.working)dispatch("prompt");
    else if(action=="answer/stop"&&ui.working)chat.stop();
    else if(action.rfind("answer/source/",0)==0){
        for(const auto& item:c.cache){
            const auto& turn=c.turns[item.first-c.turns.front().id];
            const auto prefix="answer/source/"+std::to_string(turn.id)+"/";
            for(size_t i=0;i<turn.sources.size();++i)if(action==prefix+std::to_string(i)){
                auto& clipboard=canvas::input::clipboard();
                s.notice=clipboard.deliver(clipboard.request(),turn.sources[i].url)?"已复制来源链接":"链接未复制";
                noticeUntil=std::time(nullptr)+3;
                return;
            }
        }
    }
    else if(action.rfind("answer/copy/",0)==0){
        // IDs, not list positions. The list can advance while pressed.
        for(const auto& item:c.cache)if(action=="answer/copy/"+std::to_string(item.first)){
            copyAnswer(c.turns[item.first-c.turns.front().id].reply);
            break;
        }
    }
}
bool Session::answerPointer(const Input& e,bool& redraw){
    using canvas::wm::Kind;
    auto& c=ui.transcript;
    const bool captured=held.window.kind==Kind::Answer;
    if(captured&&(e.type==Input::Move||e.type==Input::Up)){
        ui.mx=e.x;ui.my=e.y;
        if(!c.open||held.window!=c.key()||ui.panel!=Panel::None){cancelGesture();return true;}
        auto deltaX=e.x-sx,deltaY=e.y-sy;
        if(held.action=="answer/move"||held.action=="answer/resize"){
            if(c.placing||std::max(std::abs(deltaX),std::abs(deltaY))>=std::max(4.,ui.unit)){
                const auto b=c.box;
                c.placing=true;
                c.box=ui.placeCard(c.origin,deltaX,deltaY,held.action=="answer/resize",c.minWidth,c.minHeight);
                if(ui.hostCursor&&e.type==Input::Move&&b.x==c.box.x&&b.y==c.box.y&&b.w==c.box.w&&b.h==c.box.h)
                    redraw=false;
            }
        }else if(held.action=="answer/bar"){
            const int extent=c.viewport-c.thumbHeight;
            if(extent>0){
                const auto ratio=std::clamp((e.y-barOffset-c.trackY)/double(extent),0.,1.);
                c.seek=ratio*(1.-barFraction);
                if(ratio==1.)c.go(AnswerCard::Jump::End);
                if(ratio==0.)c.go(AnswerCard::Jump::First);
            }
        }else if(held.action=="answer/scroll"&&deltaY){
            c.scroll(-deltaY);
            sy=e.y;
        }
        if(e.type==Input::Up){
            auto press=std::exchange(held,{});
            if(c.placing){
                c.placing=false;
                saveAnswers();
                chat.surfaceChanged();
            }else if(press.contains(e.x,e.y)){
                const auto hit=ui.hit(e.x,e.y);
                if(hit.window==press.window&&hit.action==press.action)dispatch(press.action);
            }
        }
        return true;
    }
    if(!c.open||ui.panel!=Panel::None||hasCapture()||
       (e.type!=Input::Down&&e.type!=Input::Wheel&&e.type!=Input::RightDown))return false;
    auto hit=ui.hit(e.x,e.y);
    if(hit.window!=c.key())return false;
    ui.mx=e.x;ui.my=e.y;
    if(e.type==Input::Wheel){
        c.scroll((e.value>0?-1:1)*3*c.row);
        return true;
    }
    if(e.type==Input::RightDown)return true;
    if(ui.windows.external)ui.windows.external->blur();
#ifdef AIOS_ORBIT
    app.cancel();
#endif
#ifdef AIOS_WEB_CARDS
    cards.cancel();
#endif
    folders.blur();
    ui.readAnswers();
    held=hit;sx=e.x;sy=e.y;
    c.origin=c.box;
    if(hit.action=="answer/bar"){
        barFraction=c.viewEnd-c.viewStart;
        barOffset=e.y-c.thumbY;
        if(barOffset<0||barOffset>=c.thumbHeight){
            barOffset=c.thumbHeight/2;
            c.seek=std::clamp((e.y-barOffset-c.trackY)/double(std::max(1,c.viewport-c.thumbHeight)),0.,1.)*(1.-barFraction);
        }
    }
    return true;
}
