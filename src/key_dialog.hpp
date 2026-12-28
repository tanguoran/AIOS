// Included only by protocol_main.cpp. Events never pass through the shared
// text editor, the IME, a WebView, an app, or the model while this is open.
void Session::openKey(){
    using State=ai::LocalKey::State;
    using V=UI::Credential;
    if(!ui.credential.available||ui.working||ui.typing||ui.panel!=Panel::None)return;
    cancelGesture();
    folders.blur();
#ifdef AIOS_ORBIT
    app.cancel();
#endif
#ifdef AIOS_WEB_CARDS
    cards.cancel();
#endif
    localKey.reset();
    ui.focus.clear();ui.reading=false;
    auto& k=ui.credential;
    k=V{};
    k.available=true;
    const auto state=localKey.state();
    if(ui.enabled)k.mode=V::Active;
    else if(!chat.acceptsLocalKey()||state==State::Unavailable)k.mode=V::Unavailable;
    else if(state==State::Invalid)k.mode=V::Broken;
    else if(state==State::Saved){k.mode=V::Unlock;k.field=1;}
    ui.panel=Panel::Credential;
    keyDeadline=Clock::now()+std::chrono::minutes(5);
}
void Session::endKey(const char* notice){
    localKey.reset();
    keys.reset();
    keyPress.clear();
    ui.credential=UI::Credential{};
    ui.credential.available=true;
    ui.panel=Panel::None;
    ui.focus=ui.prefs.visible()?"prefs-key":"";
    if(notice){
        s.notice=notice;
        noticeUntil=std::time(nullptr)+5;
    }
}
bool Session::keyTick(){
    if(ui.panel!=Panel::Credential)return false;
    auto& k=ui.credential;
    if(!k.busy){
        if(Clock::now()<keyDeadline)return false;
        endKey("输入已超时，未保存");
        return true;
    }
    using Result=ai::LocalKey::Result;
    auto status=localKey.poll();
    if(status==Result::Busy)return false;
    k.busy=false;
    if(status==Result::Ready){
        // A concurrent serial privacy command must win over a late unlock.
        bool accepted=!keyDiscarded&&chat.loadDefaultKey(localKey.secret());
        endKey(accepted?"DeepSeek 已解锁，首次提问时验证密钥":"密钥仍已锁定");
        return true;
    }
    localKey.reset();
    for(auto& length:k.length)length=0;
    k.field=k.mode==UI::Credential::Unlock?1:0;
    k.error=status==Result::Wrong?"口令不正确或密钥文件已损坏":"无法读取或写入，请检查本机存储";
    return true;
}
void Session::keyInput(const Input& e){
    using V=UI::Credential;
    using R=ai::LocalKey::Result;
    auto& k=ui.credential;
    if(k.busy)return;
    const bool create=k.mode==V::Create,form=create||k.mode==V::Unlock;
    string action;
    if(e.type==Input::Move||e.type==Input::Down||e.type==Input::Up){
        ui.mx=e.x;ui.my=e.y;
        if(e.type==Input::Move)return;
        const auto target=ui.hit(e.x,e.y).action;
        if(e.type==Input::Down){keyPress=target;return;}
        if(keyPress==target)action=target;
        keyPress.clear();
    }else if(e.type==Input::Cancel){
        endKey(nullptr);return;
    }else if(e.type==Input::Key||e.type==Input::KeyRepeat||e.type==Input::KeyUp){
        const int code=e.value;
        const bool repeat=e.type==Input::KeyRepeat;
        keys.update(code,e.type!=Input::KeyUp,repeat);
        if(e.type==Input::KeyUp||(repeat&&code!=KEY_BACKSPACE))return;
        keyPress.clear();
        const int mods=keys.mods();
        if(code==KEY_ESC)action="key-cancel";
        else if(form){
            if(code==KEY_ENTER||code==KEY_KPENTER||code==KEY_TAB){
                if(create&&(code==KEY_TAB||k.field<2))k.field=(k.field+((mods&1)?2:1))%3;
                else if(code!=KEY_TAB)action="key-submit";
            }else{
                char c=canvas::input::printable(code,mods&1,keys.locks);
                if((mods&6)==2&&code==KEY_A)c=0;
                else if(mods&6)return;
                else if(code==KEY_BACKSPACE)c='\b';
                else if(!c)return;
                k.error=localKey.edit(k.field,c)?"":"已达到长度限制或包含空格";
                k.length[k.field]=int(localKey.length(k.field));
            }
        }else if(k.mode==V::Active&&code==KEY_ENTER)action="key-lock";
        // A generic Enter can never confirm removal of the saved key.
    }
    keyDeadline=Clock::now()+std::chrono::minutes(5);
    if(action=="key-cancel"){endKey(nullptr);return;}
    if(action=="key-lock"&&k.mode==V::Active){
        chat.command("@off");
        endKey("本次会话已锁定");return;
    }
    if(action=="key-forget"&&(k.mode==V::Broken||k.mode==V::Unlock)){
        localKey.reset();
        k.mode=V::Forget;k.error.clear();
        for(auto& length:k.length)length=0;
        return;
    }
    if(action=="key-remove"&&k.mode==V::Forget){
        if(localKey.erase())endKey("本机密钥已移除");
        else k.error="未能移除，请检查本机存储";
        return;
    }
    if(!form)return;
    if(action=="key-field-1")k.field=1;
    if(create&&action=="key-field-0")k.field=0;
    if(create&&action=="key-field-2")k.field=2;
    if(action!="key-submit")return;
    if(!chat.acceptsLocalKey()){k.error="请使用默认的 DeepSeek 连接";return;}
    auto status=localKey.begin(create);
    if(status==R::Busy){
        k.busy=true;k.error.clear();keyDiscarded=false;
        for(auto& length:k.length)length=0;
    }else if(status==R::Mismatch){
        k.error="两次口令不一致，请重新输入";
        for(int i:{1,2}){localKey.edit(i,0);k.length[i]=0;}
        k.field=1;
    }else if(status==R::InvalidInput)k.error=create?"密钥以 sk- 开头，口令至少 12 个字符":"口令至少 12 个字符";
    else k.error="未能保存，请检查本机存储";
}
