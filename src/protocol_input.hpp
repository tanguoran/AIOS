// Session input policy. Included in protocol_main.cpp, inside namespace demo.
// Only the evdev consumer can mint a copy ticket or deliver committed text.
// Raw keystrokes, preedit, undo stacks and the guest clipboard stay out of L5.
bool Session::hasCapture()const{
    if(!held.action.empty()||shelf.captured()||folders.captured())return true;
#ifdef AIOS_ORBIT
    if(app.captured()||linuxApps.captured()||downloads.captured())return true;
#endif
#ifdef AIOS_WEB_CARDS
    if(cards.captured())return true;
#endif
    return false;
}

string Session::inputFocus()const{
    if(!ui.cloud)return {};
#ifdef AIOS_ORBIT
    if(ui.panel==Panel::Downloads)return downloads.focus();
#endif
    if(ui.panel==Panel::Library&&!ui.library.details()&&ui.focus.empty())return "search";
    if(ui.panel!=Panel::None||ui.reading)return {};
    if(ui.typing)return "prompt";
    if(ui.dock.showing()||ui.dock.keys)return {};
    if(ui.windows.focused().kind==canvas::wm::Kind::Folder)return folders.focus();
#ifdef AIOS_ORBIT
    if(auto name=linuxApps.inputFocus();!name.empty())return name;
    if(auto name=app.inputFocus();!name.empty())return name;
#endif
#ifdef AIOS_WEB_CARDS
    if(auto name=cards.inputFocus();!name.empty())return name;
#endif
    return {};
}

canvas::input::Editor* Session::localEditor(){
#ifdef AIOS_ORBIT
    if(ui.panel==Panel::Downloads)return downloads.editor();
#endif
    if(ui.panel==Panel::None&&ui.typing)return &ui.prompt;
    if(ui.panel==Panel::Library&&!ui.library.details()&&ui.focus.empty()){
        return &ui.searchBox;
    }
    return folders.editor();
}
void Session::edited(){
    auto field=localEditor();
    if(!field)return;
#ifdef AIOS_ORBIT
    if(field==downloads.editor()){downloads.edited();return;}
#endif
    if(field==folders.editor()){folders.edited();return;}
    if(field->overflow){
        if(field==&ui.prompt)s.notice="输入超出限制，请缩短内容";
        else ui.library.status="搜索文字过长";
    }
    if(field==&ui.searchBox&&field->draft!=ui.library.query){
        ui.library.query=field->draft;
        dispatch("lib-search");
    }
}
void Session::transfer(const TextEvent& e){
    if(!e.transfer())return;
    if(auto field=localEditor()){
        if(e.carriesText())field->insert(e.text,field==&ui.prompt);
        else field->copy(e.value,e.type==TextEvent::Cut);
        edited();
        return;
    }
#ifdef AIOS_ORBIT
    if(!linuxApps.inputFocus().empty()){linuxApps.transfer(e);return;}
    if(!app.inputFocus().empty()){app.transfer(e);return;}
#endif
#ifdef AIOS_WEB_CARDS
    if(!cards.inputFocus().empty())cards.transfer(e);
#endif
}

// Keep a stable traversal order while Alt is held, even as raises are
// published. Ignore popups, stale generations and minimized applications.
void Session::cycleWindow(bool backwards){
    if(switchOrder.empty()){
        switchIndex=0;
        for(auto i=ui.windows.written.rbegin();i!=ui.windows.written.rend();++i)
            if(!i->popup&&!i->minimized){
                if(i->key==ui.windows.focused())switchIndex=switchOrder.size();
                switchOrder.push_back(i->key);
            }
    }
    auto n=switchOrder.size();
    if(n<2)return;
    for(size_t i=0;i<n;++i){
        switchIndex=(switchIndex+(backwards?n-1:1))%n;
        if(auto w=ui.windows.get(switchOrder[switchIndex]);w&&!w->minimized){
            dockAction("keyboard/switch");
            return;
        }
    }
}

bool Session::textInput(Input& e,bool& redraw){
    using namespace canvas::input;
    if(e.type==Input::Cancel){
        keys.reset();clipboard().cancelPaste();press.clear();selecting.clear();switchOrder.clear();ui.ime.reset();
        repeatKey=-1;repeatOwner.clear();
        return false;
    }
    if(e.type==Input::Key||e.type==Input::KeyRepeat||e.type==Input::Down||
       e.type==Input::RightDown||e.type==Input::Wheel)clipboard().cancelPaste();
    e.mods=keys.mods()|keys.locks;
    if(e.type==Input::Move&&selecting.empty()&&press.empty())return false;
    const bool down=e.type==Input::Down;
    const bool up=e.type==Input::Up;
    if(down||up||e.type==Input::Move||e.type==Input::RightDown||e.type==Input::Wheel){
        const auto target=ui.hit(e.x,e.y);
        const auto& hit=target.action;
        // Release reading focus before routing the original press. The
        // recipient is still the topmost hit of the last written frame.
        if((down||e.type==Input::RightDown)&&ui.panel==Panel::None&&ui.transcript.open&&
           !hasCapture()&&target.window!=ui.transcript.key())ui.blurAnswers();
        if(!selecting.empty()){
            ui.mx=e.x;ui.my=e.y;
            if(auto field=localEditor();field&&selecting==inputFocus())
                ui.placeCursor(*field,e.x,e.y,true);
            if(up)selecting.clear();
            return true;
        }
        if(!press.empty()){
            ui.mx=e.x;ui.my=e.y;
            if(up){
                auto saved=std::exchange(press,{});
                if(saved!=hit)return true;
                if(hit=="ime/cycle")ui.ime.cycle();
                else if(ui.ime.active()&&inputFocus()==composing){
                    if(hit=="ime/prev"||hit=="ime/next")
                        ui.ime.step(hit=="ime/next"?int(Method::pageSize):-int(Method::pageSize));
                    else if(hit.rfind("ime/pick/",0)==0){
                        for(size_t i=ui.ime.page();i<ui.ime.choices.size()&&i<ui.ime.page()+Method::pageSize;++i)
                            if(hit=="ime/pick/"+std::to_string(i)){
                                auto value=ui.ime.choose(i,dictionary);
                                if(!value.empty())transfer({TextEvent::Text,0,0,0,0,value});
                                break;
                            }
                    }
                }
            }
            return true;
        }
        if(!hasCapture()&&hit.rfind("ime/",0)==0){
            if(e.type==Input::Wheel&&ui.ime.active())
                ui.ime.step((e.value>0?-1:1)*int(Method::pageSize));
            if(down)press=hit;
            if(down||e.type==Input::RightDown||e.type==Input::Wheel)return true;
        }
        if(down||e.type==Input::RightDown){
            if(ui.ime.active()&&hit=="send"&&down){
                dispatch("send");
                press="ime/border";
                return true;
            }
            ui.ime.reset();ui.imeX=e.x;ui.imeY=e.y;
            repeatKey=-1;
            // Release the prompt before routing the down event. A single
            // click can now focus an app without losing the prompt draft.
            if(down&&ui.panel==Panel::None&&ui.typing&&hit!="send"&&hit!="edit"&&hit!="close-chat"&&hit!="silence"&&hit!="detach"&&hit!="pick-file")
                ui.typing=false;
            if(down&&!hasCapture()&&(hit=="edit"||hit=="lib-edit"||hit=="dl/edit")){
                ui.focus.clear();
                if(auto field=localEditor()){
                    ui.placeCursor(*field,e.x,e.y,keys.mods()&1);
                    selecting=inputFocus();
                    return true;
                }
            }
        }
        return false;
    }
    if(e.type!=Input::Key&&e.type!=Input::KeyUp&&e.type!=Input::KeyRepeat)return false;
    const int code=e.value;
    const bool release=e.type==Input::KeyUp,repeat=e.type==Input::KeyRepeat;
    keys.update(code,!release,repeat);
    const int mods=keys.mods();
    e.mods=mods|keys.locks;
    if(!(mods&4))switchOrder.clear();
    if(keys.swallow(code,release,repeat)){
        const bool edit=code==KEY_BACKSPACE||code==KEY_LEFT||code==KEY_RIGHT||code==KEY_UP||code==KEY_DOWN;
        if(!repeat||!edit||!ui.ime.active()||composing!=inputFocus()||(mods&6)){
            redraw=false;return true;
        }
    }
    if(release){
        if(repeatKey==code)repeatKey=-1;
        return false;
    }
    if(!ui.cloud)return false;
    auto owner=inputFocus();
    if(repeat&&(repeatKey!=code||repeatOwner!=owner)){redraw=false;return true;}
    if(!repeat){repeatKey=code;repeatOwner=owner;}
    if(ui.ime.active()&&composing!=owner)ui.ime.reset();
    if(!press.empty()||!selecting.empty()){
        keys.take(code);return true;
    }
    if(hasCapture())return false;
    if(mods==2&&code==KEY_SPACE){
        if(!repeat)ui.ime.cycle();
        keys.take(code);return true;
    }
    if((mods&6)==4&&code==KEY_TAB&&ui.panel==Panel::None&&
       !ui.typing&&!ui.dock.showing()&&!ui.dock.keys){
        ui.ime.reset();
        if(!repeat)cycleWindow(mods&1);
        keys.take(code);return true;
    }
    auto& board=clipboard();
    bool terminal=false;
#ifdef AIOS_ORBIT
    terminal=linuxApps.terminalFocused()&&!owner.empty()&&owner==linuxApps.inputFocus();
    if(mods==6&&code==KEY_T&&ui.panel==Panel::None&&!ui.typing&&
       ui.windows.status[unsigned(canvas::wm::App::Terminal)]!=canvas::wm::Status::Absent){
        keys.take(code);
        if(!repeat){ui.ime.reset();dockAction("keyboard/terminal",canvas::wm::App::Terminal);}
        return true;
    }
#endif
    const bool copy=(mods==(terminal?3:2)&&code==KEY_C)||(mods==2&&code==KEY_INSERT);
    const bool cut=!terminal&&((mods==2&&code==KEY_X)||(mods==1&&code==KEY_DELETE));
    const bool paste=(mods==(terminal?3:2)&&code==KEY_V)||(mods==1&&code==KEY_INSERT);
    if(copy||cut||paste){
        ui.ime.reset();
        keys.take(code);
        if(!repeat&&!owner.empty()){
            if(!paste)transfer({cut?TextEvent::Cut:TextEvent::Copy,0,0,board.request()});
            else if(!board.deferPaste(owner)&&!board.text.empty())transfer({TextEvent::Paste,0,0,0,0,board.text});
        }else if(!repeat&&copy&&ui.reading&&ui.panel==Panel::None){
            copyAnswer(ui.transcript.selected(ui.answer));
        }
        return true;
    }
    if(owner.empty())return false;
    std::string out;
    if(ui.ime.key(code,e.mods,dictionary,out)){
        composing=owner;
        if(!out.empty())transfer({TextEvent::Text,0,0,0,0,out});
        keys.take(code);
        return true;
    }
    if(auto field=localEditor()){
        if(field==&ui.searchBox&&field->draft.empty()&&(code==KEY_LEFT||code==KEY_RIGHT))return false;
        if(!repeat||!(mods&2)||code==KEY_LEFT||code==KEY_RIGHT||code==KEY_DELETE||code==KEY_BACKSPACE){
            if(field->key(code,e.mods,field==&ui.prompt)){
                edited();return true;
            }
        }
        // Control chords and repeats must not submit a question or execute
        // a board shortcut when the field declines the key.
        if((mods&6)||repeat){redraw=false;return true;}
    }
    return false;
}
