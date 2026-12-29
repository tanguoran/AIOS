// Trusted prompt gestures only. No recording action is exported to the
// model, the serial console, applications or embedded WebViews.
void Session::stopVoice(){
    listenAt={};
    audio.stop();
    ui.listening=ui.speaking=false;
    ui.micLevel=0;
    ui.heard.clear();
    ui.speechText.clear();
}
bool Session::voiceInput(const Input& e){
    if(e.type==Input::Cancel){
        swallowRelease=false;
        if(ui.listening||ui.transcribing){stopVoice();chat.stop();}
        return false;
    }
    if(e.type==Input::Up&&swallowRelease){swallowRelease=false;return true;}
    if(e.type==Input::Move&&listenAt!=Clock::time_point{}&&!held.contains(e.x,e.y))listenAt={};
    // Preserve Esc for the active dialog, IME, draft and pointer capture.
    // In particular, a spoken answer must not consume a deletion rejection.
    if(ui.speaking&&(ui.panel!=Panel::None||ui.typing||ui.ime.active()||hasCapture()))return false;
    if(e.type==Input::Key&&e.value==KEY_ESC&&(ui.listening||ui.transcribing||ui.speaking)){
        if(ui.transcribing)chat.stop();
        stopVoice();
        return true;
    }
    if(!ui.listening&&!ui.transcribing)return false;
    if(e.type==Input::Down){
        swallowRelease=true;
        if(ui.transcribing)chat.stop();
        stopVoice();
        s.notice="语音输入已取消";
        noticeUntil=std::time(nullptr)+2;
    }
    if(e.type==Input::Move){ui.mx=e.x;ui.my=e.y;}
    // Don't let an older transcript submit on top of a new draft.
    return true;
}
bool Session::voiceTick(){
    const auto now=Clock::now();
    auto notify=[&](const char* text){
        s.notice=text;noticeUntil=std::time(nullptr)+4;
    };
    bool changed=false;
    if(listenAt!=Clock::time_point{}&&now>=listenAt){
        listenAt={};
        if(held.action=="prompt"&&held.contains(ui.mx,ui.my)&&s.frameReady&&!ui.working&&
           ui.panel==Panel::None&&!ui.typing&&ui.hit(ui.mx,ui.my).action=="prompt"){
            held={};s.runtime.busy(0);
            swallowRelease=true;
            stopVoice();
            if(!chat.mediaAvailable())notify("请先连接 DeepSeek 以使用语音输入");
            else if(!ui.prompt.draft.empty()){
                ui.typing=true;
                notify("请先发送或取消已有草稿");
            }else if(!audio.listen())notify("麦克风不可用，请检查虚拟机的输入设备");
            else{
                ui.listening=true;
                s.notice.clear();ui.blurAnswers();
                keys.reset();repeatKey=-1;
                meterAt=now;
            }
            changed=true;
        }
    }
    if((ui.speaking&&(!ui.prefs.state.values[aios::settings::ReadAloud]||ui.working||!ui.enabled))||
       (ui.listening&&(!chat.mediaAvailable()||ui.working||ui.panel!=Panel::None||!s.frameReady))){
        stopVoice();
        return true;
    }
    if(!ui.heard.empty()){
        auto question=canvas::input::normalize(std::exchange(ui.heard,string{}),false);
        if(chat.mediaAvailable()&&ui.panel==Panel::None&&!ui.typing&&!ui.working&&!question.empty()&&
           question.size()<=Questions::maxQuestion&&ui.prompt.draft.empty())submit(question);
        else notify("语音未发送，请重试");
        changed=true;
    }
    if(!ui.speechText.empty()){
        auto answer=std::exchange(ui.speechText,string{});
        if(ui.enabled&&ui.prefs.state.values[aios::settings::ReadAloud]&&!audio.read(answer))
            notify("自动朗读不可用，请检查声音输出");
    }
    if(audio.speaking()||audio.listening()){
        string wave;
        switch(audio.tick(wave)){
            case voice::Device::Spoken:
                if(!chat.transcribe(std::move(wave)))notify("语音识别暂不可用");
                break;
            case voice::Device::NoVoice:notify("没有听到语音，未发送");break;
            case voice::Device::NoDevice:notify("无法录音，请检查系统麦克风权限");break;
            case voice::Device::PlaybackFailed:notify("朗读已中断，请检查声音输出");break;
            case voice::Device::None:break;
        }
        if(audio.listening()&&now>=meterAt){
            changed|=ui.micLevel!=audio.level();
            ui.micLevel=audio.level();
            meterAt=now+std::chrono::milliseconds(70);
        }
    }
    changed|=ui.listening!=audio.listening()||ui.speaking!=audio.speaking();
    ui.listening=audio.listening();
    ui.speaking=audio.speaking();
    return changed;
}
