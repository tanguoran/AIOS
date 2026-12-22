#include "browser.hpp"
#include "quickbar.hpp"
#include "site.hpp"

namespace orbit {
namespace {
bool visibleAddress(const std::string& url) {
    return std::all_of(url.begin(), url.end(), [](unsigned char c) { return c > 32 && c < 127; });
}

// Never silently turn a rejected URL, local path or userinfo into a search.
// Only a user's explicit submit reaches this function. No key is sent as a
// suggestion, and the runtime independently checks each navigation.
const char* webDestinationIssue(std::string& text,bool allowSearch=true) {
    const auto start = text.find_first_not_of(' ');
    if (start == std::string::npos) return "invalid_url";
    text = text.substr(start, text.find_last_not_of(' ') - start + 1);
    if (text.find_first_of("@\\") != std::string::npos || text.front() == '/') return "invalid_url";

    auto lower = [](char c) { return char(c >= 'A' && c <= 'Z' ? c + ('a'-'A') : c); };
    std::string prefix = text.substr(0,8);
    std::transform(prefix.begin(),prefix.end(),prefix.begin(),lower);
    const bool https = prefix == "https://";
    const bool single = text.find(' ') == std::string::npos;
    const auto hostStart = https ? 8u : 0u;
    const auto end = text.find_first_of("/?# ",hostStart);
    auto host = text.substr(hostStart,end-hostStart);
    std::transform(host.begin(),host.end(),host.begin(),lower);
    if (https || host.find(':') != std::string::npos || text.find("://") != std::string::npos ||
        (single && (host.find('.') != std::string::npos || host == "localhost" ||
                    text.find('/') != std::string::npos))) {
        if (!single || host.empty()) return "invalid_url";
        // Classify an explicit non-HTTPS scheme before prepending https://
        // to bare names. A colon in a public domain can also introduce a port.
        if (!https && host.find(':') < host.find('.')) return "scheme";
        auto suffix = text.substr(hostStart+host.size());
        if (suffix.empty() || suffix.front() != '/') suffix.insert(0,"/");
        text = "https://" + host + suffix;
    } else {
        if(!allowSearch)return "invalid_url";
        static constexpr char hex[] = "0123456789ABCDEF";
        std::string query = "https://html.duckduckgo.com/html/?q=";
        for (unsigned char c : text) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
                query += char(c);
            else {
                query += '%';
                query += hex[c >> 4];
                query += hex[c & 15];
            }
        }
        text = std::move(query);
    }
    return publicAddressIssue(text);
}
struct Notice {
    const char* title;
    const char* brief;
    const char* hint;
};

// Only fixed local strings may appear in browser chrome.
Notice describe(const std::string& code) {
    if (code == "popup") return {"Pop-up blocked","No pop-up","Open the link in this tab."};
    if (code == "method") return {"Method blocked","GET only","Only GET requests are allowed."};
    if (code == "scheme") return {"HTTPS required","Use HTTPS","Use an https:// address."};
    if (code == "host") return {"Public domain required","Bad domain","Enter a public site name."};
    if (code == "port") return {"Only port 443 allowed","Port 443","Remove the port or use 443."};
    if (code == "forbidden") return {"HTTP 403 Forbidden","HTTP 403","Access was refused."};
    if (code == "invalid_url") return {"Invalid address","Bad URL","Check the address and try again."};
    if (code == "too_long") return {"Address is too long","Too long","Shorten the address."};
    if (code == "local_url") return {"Enter an HTTP or HTTPS address","Bad URL","Check the address."};
    if (code == "denied") return {"Permission denied","Denied","Orbit could not get permission."};
    if (code == "policy") return {"Navigation blocked","Policy","This navigation is not allowed."};
    if (code == "network") return {"Connection failed","Network","Check the network or try again."};
    if (code == "unsupported") return {"Unsupported response","Format","Orbit cannot display this response."};
    if (code == "tls") return {"Certificate error","TLS error","Orbit could not verify this site."};
    if (code == "http") return {"HTTP error","HTTP","The site returned an error."};
    if (code == "process") return {"Service unavailable","Service","Restart the browser."};
    if (code == "renderer") return {"Rendering failed","Renderer","Try reloading the page."};
    return {"Unable to load","Load error","Try reloading the page."};
}


} // namespace

namespace native=canvas::native;
void QuickBar::draw(canvas::Raster& raster,canvas::Rect bounds){
    if(!ui_)ui_=std::make_unique<native::Instance>();
    if(width_!=bounds.w||height_!=bounds.h){
        width_=bounds.w;
        height_=bounds.h;
        auto& view=ui_->view;
        view.transparent=true;
        view.typeToFocus=portId(Part::Address);
        view.shortcuts={{38,2,view.typeToFocus}};
        auto field=catalog().port(portId(Part::Address))->item;
        field.hint=field.shortHint="Enter a web address";
        field.narrowHint="Address";
        ui_->installExternal(native::compactInputRow(width_,height_,std::move(field),
                                                    catalog().port(portId(Part::Go))->item));
        refresh();
    }
    ui_->draw(raster,bounds);
}
void QuickBar::refresh(){
    auto& view=ui_->view;
    if(view.items.empty())return;
    const auto& draft=view.editors.at(portId(Part::Address));
    for(auto& item:view.items){
        if(item.id==portId(Part::Go))
            item.enabled=!draft.draft.empty()&&!draft.overflow&&draft.revision!=draft.submitted;
        if(item.id!=portId(Part::Address))continue;
        item.warning.clear();
        item.brief.clear();
        if(draft.overflow||!error_.empty()){
            auto notice=describe(draft.overflow?"too_long":error_);
            item.warning=notice.title;
            item.brief=notice.brief;
        }
    }
}
bool QuickBar::input(const Input& event,bool online,std::string& committed){
    committed.clear();
    if(!ui_||ui_->view.items.empty())return false;
    auto& view=ui_->view;
    auto& edit=view.editors.at(portId(Part::Address));
    const auto revision=edit.revision;
    bool submit=false;
    ui_->interaction.activate=[&](const auto&){submit=true;};
    const bool dirty=ui_->input(event);
    ui_->interaction.activate={};
    if(revision!=edit.revision)error_.clear();
    if(submit&&!edit.draft.empty()&&!edit.overflow&&edit.submitted!=edit.revision){
        auto url=edit.draft;
        if(online){
            if(auto issue=webDestinationIssue(url,false))error_=issue;
        }else{
            if(url.rfind("127.0.0.1:",0)==0)url="http://"+url;
            if(url==origin)url+="/";
            if(!allowedAddress(url))error_="policy";
        }
        if(error_.empty()){
            edit.submitted=edit.revision;
            committed=std::move(url);
        }else ui_->interaction.focus(view,portId(Part::Address));
    }
    if(dirty)refresh();
    return dirty;
}
Browser::Browser(){
    ui_.resized=[this](const auto&,int w,int h){if(pageSize)pageSize(w,h);};
    auto& input=ui_.interaction;
    input.forward=[this](const auto&,const auto& event){if(pageInput)pageInput(event);};
    input.activate=[this](const auto& id){activate(resolve(id));};
    input.escape=[this](const auto&){
        restoreAddress();
        ui_.interaction.focus(ui_.view,hasFrame()?portId(Part::Page):"");
    };
    input.blur=[this](const auto&){
        if(publicWeb_&&editor().edited&&!state_.url.empty())restoreAddress();
    };
    ui_.view.shortcuts={{38,2,portId(Part::Address)},{63,0,portId(Part::Reload)},
        {19,2,portId(Part::Reload)},{105,4,portId(Part::Back)},{106,4,portId(Part::Forward)},
        {102,4,portId(Part::Home)}};
}
bool Browser::configure(char mode,const std::string& json,std::string& error,bool publicWeb){
    publicWeb=publicWeb||mode=='W';
    if((publicWeb&&mode=='C')||(mode_&&(mode!=mode_||publicWeb!=publicWeb_))){
        error="separate_session_required";
        return false;
    }
    Controls plan;
    if(!compileControls(mode=='W'?'C':mode,json,plan,error))return false;
    install(mode,plan,publicWeb);
    return true;
}
void Browser::install(char mode,const Controls& plan,bool publicWeb){
    mode_=mode;
    publicWeb_=publicWeb;
    ui_.install(catalog(),plan.plan,flags());
    if(std::find(plan.order.begin(),plan.order.end(),Part::Address)==plan.order.end())restoreAddress();
    refresh();
}
void Browser::bindExternal(const Controls& plan,const Layout& layout){
    mode_='A';
    publicWeb_=true;
    std::vector<native::Item> items;
    auto append=[&](Part part){
        auto item=catalog().port(portId(part))->item;
        item.box=layout[part];
        if(part!=Part::Page)item.skin=native::Skin::Floating;
        items.push_back(std::move(item));
    };
    append(Part::Page);
    for(auto p:plan.order)append(p);
    ui_.installExternal(std::move(items));
    if(!ui_.view.find(portId(Part::Address)))restoreAddress();
    refresh();
}
void Browser::resize(int width,int height){
    ui_.resize(width,height);
    refresh();
}
native::Flags Browser::flags()const{
    native::Flags f{state_.busy?"busy":"idle"};
    if(state_.canBack)f.insert("canBack");
    if(state_.canForward)f.insert("canForward");
    if(state_.url.empty()&&state_.error.empty()&&!state_.busy&&!hasFrame())f.insert("empty");
    return f;
}
void Browser::restoreAddress(){
    auto& e=editor();
    e.draft=state_.url.size()<=addressLimit&&visibleAddress(state_.url)?state_.url:std::string{};
    e.caret=e.anchor=e.draft.size();
    e.overflow=e.edited=false;
    e.stops.clear();
    editError_.clear();
    if(publicWeb_)e.submitted=e.revision;
}
void Browser::state(const State& next){
    if(!ready())return;
    if(!next.url.empty()||next.busy||!next.error.empty())fresh_=false;
    const bool committed=next.url!=state_.url;
    const bool busyChanged=next.busy!=state_.busy;
    state_=next;
    if(committed)ui_.frame(portId(Part::Page),nullptr,0,0);
    auto& e=editor();
    const bool settled=publicWeb_&&!next.busy&&(busyChanged||!next.error.empty());
    if(committed||settled)stopRequested_=false;
    if((committed||settled)&&(!e.edited||e.revision==e.submitted)){
        if(settled&&next.url.empty()&&!next.error.empty()&&!e.draft.empty())++e.revision;
        else{restoreAddress();e.submitted=e.revision;}
    }
    if(busyChanged){
        if(next.busy)ui_.view.shortcuts.push_back({1,0,portId(Part::Stop)});
        else ui_.view.shortcuts.pop_back();
        if(ui_.view.held!=portId(Part::Page))ui_.view.held.clear();
        ui_.view.hover.clear();
    }
    ui_.observe(flags());
    refresh();
}
void Browser::frame(const uint32_t* pixels,int w,int h){
    if(!ready())return;
    const bool before=hasFrame();
    ui_.frame(portId(Part::Page),pixels,w,h);
    if(hasFrame())fresh_=false;
    if(before!=hasFrame()){
        ui_.observe(flags());
        refresh();
    }
}
void Browser::draw(canvas::Raster& r,canvas::Rect bounds){ui_.draw(r,bounds);}
void Browser::drawExternal(canvas::Raster& r,canvas::Rect bounds){ui_.draw(r,bounds,true);}
std::string Browser::headerNotice()const{
    if(ui_.view.find(portId(Part::Address))||!hasFrame()||state_.error.empty())return {};
    return describe(state_.error).brief;
}

// Publish semantic values, never coordinates or pixels for app controls.
void Browser::refresh(){
    auto& v=ui_.view;
    const auto& e=editor();
    const bool input=v.find(portId(Part::Address))!=nullptr;
    const bool empty=!hasFrame()&&state_.url.empty()&&!state_.busy&&state_.error.empty();
    v.typeToFocus=publicWeb_&&empty&&input?portId(Part::Address):"";
    for(auto& item:v.items){
        switch(resolve(item.id)){
        case Part::Go:
            item.enabled=input&&!e.draft.empty()&&!e.overflow&&e.submitted!=e.revision;
            break;
        case Part::Back:item.enabled=state_.canBack;break;
        case Part::Forward:item.enabled=state_.canForward;break;
        case Part::Reload:item.enabled=!state_.busy&&!state_.url.empty();break;
        case Part::Stop:item.enabled=state_.busy&&!stopRequested_;break;
        case Part::Start:
            item.enabled=empty;
            item.label=publicWeb_?"www.kernel.org":"Open local site";
            break;
        case Part::Address:{
            item.hint=publicWeb_?"Search DuckDuckGo or enter a web address":"Enter an address";
            item.shortHint=publicWeb_?"Search or enter a URL":"Enter an address";
            item.narrowHint="Address";
            item.shortcut="Ctrl L";
            item.warning.clear();
            item.brief.clear();
            item.status=publicWeb_&&state_.busy?(stopRequested_?"Stopping":"Loading"):"";
            const bool fresh=publicWeb_&&v.focus==item.id&&e.edited&&e.revision!=e.submitted;
            if(e.overflow||!editError_.empty()||(!state_.error.empty()&&!fresh)){
                auto n=describe(e.overflow?"too_long":editError_.empty()?state_.error:editError_);
                item.warning=n.title;
                item.brief=n.brief;
            }
            break;
        }
        case Part::Page:{
            item.enabled=hasFrame();
            auto& f=v.surfaces[item.id];
            if(item.enabled)break;
            f.warning=!state_.error.empty();
            f.waiting=state_.busy||!state_.url.empty();
            f.icon=native::Symbol::Globe;
            f.detail.clear();
            if(f.warning){
                auto notice=describe(state_.error);
                f.title=notice.title;
                f.subtitle=publicWeb_?notice.hint:"Check the address and try again.";
            }else if(f.waiting){
                f.title=state_.busy?(stopRequested_?"Stopping":"Loading"):"Waiting for page";
                f.subtitle=state_.busy&&v.find(portId(Part::Stop))?"Press Esc to stop":"";
            }else{
                f.title="Orbit";
                f.subtitle=!input?"No page open":publicWeb_?"Type to search or open an HTTPS site":
                    "Press Ctrl L to enter a web address";
                if(input&&!v.find(portId(Part::Start)))
                    f.detail=publicWeb_?"Search with DuckDuckGo":std::string("Local site   ")+home;
            }
            break;
        }
        default:break;
        }
    }
}
bool Browser::input(const Input& event){
    if(!ready())return false;
    const auto rev=editor().revision;
    const auto oldFocus=ui_.view.focus;
    const bool changed=ui_.input(event);
    if(rev!=editor().revision)editError_.clear();
    if(changed&&(event.type!=Input::Move||oldFocus!=ui_.view.focus))refresh();
    return changed;
}
void Browser::replaceDraft(const std::string& value){
    auto& e=editor();
    e.draft=value;
    e.caret=e.anchor=e.draft.size();
    ++e.revision;
    e.edited=true;
    e.overflow=false;
    e.stops.clear();
    editError_.clear();
}
void Browser::submit(const std::string& url){
    fresh_=false;
    editor().submitted=editor().revision;
    stopRequested_=false;
    editError_.clear();
    ui_.interaction.focus(ui_.view,{});
    command("navigate",url);
}
void Browser::reset(){
    ui_.interaction.cancel(ui_.view);
    if(state_.busy)ui_.view.shortcuts.pop_back();
    state_={};
    stopRequested_=false;
    fresh_=true;
    ui_.frame(portId(Part::Page),nullptr,0,0);
    ui_.view.editors.clear();
    restoreAddress();
    ui_.observe(flags());
    refresh();
}
bool Browser::userVisit(const std::string& url){
    if(!ready()||!command||!fresh_||hasFrame()||editor().edited||
       !(publicWeb_?publicAddress(url):allowedAddress(url)))return false;
    replaceDraft(url);
    submit(url);
    refresh();
    return true;
}
void Browser::navigatePublic(const std::string& url){
    if(!publicWeb_||(mode_!='A'&&mode_!='B')||!command||!publicAddress(url))return;
    replaceDraft(url);
    submit(url);
    refresh();
}
void Browser::activate(Part part){
    if(!command)return;
    auto& e=editor();
    switch(part){
    case Part::Home:
    case Part::Start:{
        const auto* target=publicWeb_?webHome:home;
        if(e.draft!=target)replaceDraft(target);
        [[fallthrough]];
    }
    case Part::Address:
    case Part::Go:{
        if(e.submitted==e.revision||e.draft.empty()||e.overflow)return;
        auto url=e.draft;
        if(publicWeb_){
            const auto* issue=webDestinationIssue(url);
            if(issue||url.size()>addressLimit){
                editError_=url.size()>addressLimit?"too_long":issue;
                ui_.interaction.focus(ui_.view,portId(Part::Address));
                return;
            }
        }else{
            if(url.rfind("127.0.0.1:",0)==0)url="http://"+url;
            if(!visibleAddress(url)||(url.rfind("http://",0)&&url.rfind("https://",0))){
                editError_="local_url";
                ui_.interaction.focus(ui_.view,portId(Part::Address));
                return;
            }
        }
        submit(url);
        break;
    }
    case Part::Back:command("back",{});break;
    case Part::Forward:command("forward",{});break;
    case Part::Reload:command("reload",{});break;
    case Part::Stop:stopRequested_=publicWeb_;command("stop",{});break;
    default:break;
    }
}
} // namespace orbit
