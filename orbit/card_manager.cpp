#include "cards-host.hpp"
#include "ai_tools.hpp"
#include "canvas_core.hpp"
#include "personal_data.hpp"
#include "host.hpp"
#include <chrono>
#include <cmath>
#include <sstream>

namespace orbit {
long long CardsHost::millis(){
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
namespace {
using namespace canvas::web;
using std::to_string;
Json refused(const string& error){
    return {{"status","rejected"},{"error",error},{"committed",false}};
}
Json sizeOf(cp::Box b){
    return {{"w",b.w},{"h",std::max(0,b.h-bar)}};
}
Json bounds(cp::Box b){return Json::array({b.x,b.y,b.w,b.h});}
string address(int slot,unsigned stamp){return to_string(slot)+" "+to_string(stamp);}
// This table also bounds what a renderer can return to the model on failure.
// Neither parser exceptions nor fragments of the user's document cross IPC.
const char* markupHint(const string& issue){
    if(issue=="invalid_html")return "Use a nonempty HTML fragment without elements/style JSON, scripts, embedded media, forms or links.";
    if(issue=="invalid_mixed_format")return "Remove the JSON style and elements keys. Use html and a plain CSS string in css. data is a sibling of html.";
    if(issue=="invalid_html_tag")return "Use standard section, div, label, span, p, headings, button, input, textarea, time, bound drawing canvas and inline svg only. No custom tags, form, head or embedded content.";
    if(issue=="invalid_metadata")return "Send body CONTENT only. Remove title, meta, base and link tags. Style the card using the css argument.";
    if(issue=="invalid_memo_body")return "Use an empty <textarea id='m' data-bind='memo.body'></textarea>. For a new record put data:[{\"kind\":\"memo\",\"id\":\"m\",\"value\":\"requested text\"}] outside the markup.";
    if(issue=="invalid_drawing_bounds")return "Make the bound canvas visible and pointer-enabled. Size the paper in CSS with a real width and height inside the card, e.g. width:100% and height:calc(100vh - 72px).";
    if(issue=="invalid_drawing_binding")return "Use <canvas id='pad' data-bind='drawing.surface'></canvas> with CSS dimensions. For new objects add {kind:'drawing',id:'pad',value:''} to data. Buttons data-target='pad' and data-action='drawing.pen', 'drawing.eraser', 'drawing.undo' or 'drawing.redo'. No scripts or width/height attributes.";
    if(issue=="invalid_editor")return "For display use output, not readonly input. Keypad: button data-action=calculator.press data-key=7 data-target=q with output data-bind=calculator.expression data-target=q. Only empty input type=text, input type=checkbox and textarea with id. Do not set value, checked, name, autofocus, contenteditable or event attributes.";
    if(issue=="invalid_attribute")return "Check the indicated attribute. Shared attributes: id class style dir lang title role aria-label aria-hidden aria-labelledby aria-describedby. Only documented data-* bindings. Style via CSS classes. Omit name, checked, autofocus, handlers and URLs. For drawing omit width, height, tabindex, aria-pressed and disabled. Use data-value for color and width.";
    if(issue=="invalid_css")return "Use ordinary CSS, @media or @keyframes. No external resources, imports, escaped names, host selectors or markup in CSS.";
    if(issue=="invalid_svg")return "Use inline SVG shapes, paths, gradients and text. Only local paint references url(#id). No script, image, use, foreignObject or SMIL.";
    if(issue=="invalid_graphic_bounds")return "An individual live SVG exceeds the viewport. Fit both dimensions and leave room for controls. Try a square wrapper with width:min(70vw,52vh);aspect-ratio:1 and svg at width:100%;height:100%.";
    if(issue=="invalid_html_id")return "Give each input, textarea, countdown and counter a unique id using 1-32 ASCII letters, digits, - or _. Keep IDs stable.";
    if(issue=="invalid_html_binding")return "Use documented data-bind on display or editor, data-action on button, data-target pointing to a field ID. data-true/false only together on boolean text. Format date/hm only for timestamps, zh/en only for repeat or stopwatch.state. check.label targets a checkbox ID. progress.save needs checkboxes. Calculator buttons require data-action=calculator.press data-key (digit, + - * / . = clear backspace sign) and data-target matching calculator.expression or calculator.result.";
    if(issue=="invalid_zone")return "Use an IANA time zone such as Asia/Tokyo. Do not supply both data-offset and data-zone.";
    if(issue=="invalid_html_limit")return "Simplify the document. Max 256 elements, 20 nested levels, 64 controls and 128 CSS rules.";
    if(issue=="invalid_edits"||issue=="invalid_match")return "Each edit needs find matching exactly once in the current HTML and replace. Alternatively send the complete html with stable IDs.";
    if(issue=="invalid_patch")return "For HTML use html OR edits, css OR append_css. Do not mix element and HTML formats.";
    if(issue=="invalid_empty_view")return "Provide visible content inside the viewport. Check colors, sizing, overflow and media rules.";
    return nullptr;
}
} // namespace

bool CardsHost::safeKey(const string& id){
    return id.size()==24&&id.find_first_not_of("0123456789abcdef")==id.npos;
}

std::vector<cp::Box> CardsHost::exclusions(const UI& ui)const{
    auto boxes=ui.appHost?ui.appHost->areas():std::vector<cp::Box>{};
    if(ui.prefs.visible())boxes.push_back(ui.prefs.box);
    for(const auto& node:ui.model.view.root.children)
        if(node.visible&&!node.internal)boxes.push_back(node.bounds);
    const auto area=ui.model.runtime.discover().area;
    boxes.push_back(canvas::workspace::prompt(area.w,area.h));
    if(ui.dock.enabled)boxes.push_back(canvas::workspace::launcher(area.w,area.h));
    for(const auto& w:ui.windows.written)
        if(w.key.kind==canvas::wm::Kind::Linux&&!w.minimized)boxes.push_back(w.box);
    return boxes;
}

CardsHost::string CardsHost::ref(cp::Id turn,int i,cp::Id generation){
    return "v"+to_string(turn)+"_"+to_string(i)+"_"+to_string(generation);
}
int CardsHost::resolve(cp::Id turn,const string& token)const{
    for(int i:order)if(cards[i].published()&&ref(turn,i,cards[i].generation)==token)return i;
    return -1;
}

void CardsHost::describe(const UI& ui,Json& board,cp::Id turn,bool offer,const string& key)const{
    const auto area=canvas::workspace::usable(ui.model.runtime.discover().area);
    auto occupied=exclusions(ui);
    int remaining=count;
    for(int i:order){
        const auto& c=cards[i];
        if(!c.published())continue;
        --remaining;
        occupied.push_back(c.box);
        Json row={{"role","web_card"},{"format",c.document.html()?"html":"elements"},
            {"card",c.generation*count+i},{"revision",c.revision},
            {"mode",c.full?"window":"widget"},{"bounds",bounds(c.box)},{"viewportVU",sizeOf(c.box)},
            {"resizable",c.resizable},{"state",c.shown.ready?"visible":"pending"},
            {"checked_count",c.checked.size()},{"check_count",c.document.checks.size()},
            {"scrollable",c.overflow},{"time_binding",c.document.time&&ports}};
        auto pixels=viewport(ui,c.box);
        row["viewport_px"]={pixels.w,pixels.h};
        // These are user gestures, not additional model write grants. Keep
        // this summary independent of both size policy and private values.
        std::set<string> actions;
        if(c.shown.ready&&c.document.compiled)for(const auto& action:c.document.gestures){
            if(action=="progress.save"&&(!ports||c.grant!=c.stamp))continue;
            if(!ports&&action!="input")continue;
            actions.insert(action);
        }
        if(!actions.empty())row["user_actions"]=actions;
        if(ports&&!c.object.empty())row["system_object"]=true;
        if(key.empty()||c.title.find(key)==string::npos)row["title"]=c.title;
        if(c.manual)row["manual"]=true;
        if(i==selectedCard)row["selected"]=true;
        if(offer){
            row["ref"]=ref(turn,i,c.generation);
            row["editable"]=c.shown.ready;
            row["dismissible"]=true;
        }
        board.at("windows").push_back(std::move(row));
    }
    if(offer){
        if(ui.transcript.open)occupied.push_back(ui.transcript.box);
        auto free=largest(area,occupied);
        if(!free.w&&ui.transcript.open){
            occupied.pop_back();
            free=largest(area,occupied);
        }
        board["web_cards"]={{"slots",remaining},{"largest_viewportVU",sizeOf(free)},
            {"free_frame_vu",bounds(free)},{"bar_vu",bar},{"corner_radius_vu",1.6},{"controls_overlay_vu",{6,3}},{"grid_vu",canvas::workspace::gridStep},
            {"px_per_vu",ui.unit},{"time_and_save",ports}};
    }
}
CardsHost::Json CardsHost::inspect(cp::Id turn,const Json& args,const string& key)const{
    if(!keys(args,{"target"}))return refused("invalid_target");
    int i=resolve(turn,field(args,"target"));
    if(i<0)return refused("stale_target");
    const auto& c=cards[i];
    if(!c.shown.ready||busy())return refused("frame_pending");
    // Only the approved declarative model view and boolean check IDs can
    // leave this process. No DOM, input value, app handle, pixels or URL.
    if(!key.empty()&&c.document.spec.dump().find(key)!=string::npos)return refused("private");
    return {{"status","ok"},{"target",args.at("target")},{"revision",c.revision},
        {"document",c.document.spec},{"viewportVU",sizeOf(c.box)},{"checked",c.checked},
        {"scrollable",c.overflow},{"mode",c.full?"window":"widget"}};
}

CardsHost::Json CardsHost::apply(UI& ui,cp::Id turn,const Json& args){
    if(!enabled()||captured()||busy())return refused("busy");
    if(!keys(args,{"ops"})||!args.contains("ops")||!args.at("ops").is_array()||
       args.at("ops").empty()||args.at("ops").size()>count)return refused("invalid_ops");
    const auto area=canvas::workspace::usable(ui.model.runtime.discover().area);
    auto occupied=exclusions(ui);
    std::map<int,Change> draft;
    std::vector<int> slots;
    std::set<int> placeAuto,keep;
    size_t index=0;
    auto reject=[&](const string& issue){
        auto out=refused(issue);
        out["op_index"]=index;
        if(auto hint=markupHint(issue))out["hint"]=hint;
        else if(issue=="invalid_data"||issue=="invalid_field"||issue=="invalid_kind"){
            out["hint"]="Each new record needs its own non-empty data ARRAY outside HTML, even for one "
                "field. Use only {id,kind,value} per row. Only check may add a boolean checked. "
                "Timer value is integer seconds and starts automatically. No initial or data on patch.";
        }
        else if(issue=="object_field_change"){
            out["hint"]="A UI patch cannot change saved checklist text, timer duration or count. Omit those fields. "
                "Data changes require a separate, explicitly requested system object action.";
        }
        else if(issue=="no_space"||issue=="invalid_viewport"){
            auto free=largest(area,occupied);
            out["largest_viewportVU"]=sizeOf(free);
            out["free_frame_vu"]=bounds(free);
            out["hint"]="Free frame [x,y,width,height] after reserving other views. Use smaller viewportVU. "
                "Omit at for creation. Frame equals viewport. Allow 3 VU between cards, no title inset. "
                "Long content automatically scrolls.";
        }else if(issue=="invalid_save"){
            out["hint"]="Include at least one check and at most one progress.save button. Omit its text and target.";
        }else if(issue=="invalid_style"){
            out["hint"]="Use #RGB or #RRGGBB colors, integer CSS px, fontSize 11..64, weight 300..900, gap/padding/radius 0..32.";
        }else if(issue=="invalid_binding"||issue=="invalid_binding_target"){
            out["hint"]="Use only the advertised button bindings. timer.* targets a countdown ID, counter.* a counter ID.";
        }else if(issue=="invalid_changes"){
            out["hint"]="changes entries contain id and changed fields. Omit kind and parent. Use append for new elements.";
        }
        return out;
    };
    // Validate the entire envelope before IPC. The isolated producers then
    // validate markup and bindings before any new frame can be presented.
    for(const auto& op:args.at("ops")){
        index=slots.size();
        const auto action=field(op,"op");
        const bool create=action=="create",layout=action=="layout",remove=action=="close";
        if(!create&&!layout&&!remove&&action!="patch")return reject("invalid_action");
        int i=-1;
        if(create){
            for(int j=0;j<count;++j)if(!cards[j].server&&!draft.count(j)){i=j;break;}
            if(i<0)return reject("capacity");
        }else{
            i=resolve(turn,field(op,"target"));
            if(i<0)return reject("stale_target");
            if(!op.contains("revision")||!number(op.at("revision"),1,0xffffff)){
                auto error=reject("invalid_revision");
                error["hint"]="For patch or layout copy the integer revision of this exact web_card. For close omit revision.";
                return error;
            }
            if(op.at("revision")!=cards[i].revision)return reject("stale_revision");
            if(!remove&&!cards[i].shown.ready)return reject("frame_pending");
        }
        if(draft.count(i))return reject("duplicate_target");
        slots.push_back(i);
        auto& d=draft[i];
        const auto& c=cards[i];
        d.action=action;
        d.created=create;
        if(remove){
            if(!keys(op,{"op","target","revision"}))return reject("invalid_close");
            d.remove=true;
            continue;
        }
        if(!create){
            d.view=static_cast<const View&>(c);
            d.box=c.box;d.normal=c.normal;d.full=c.full;
        }
        if(create||action=="patch"){
            Json definition=op;
            // Data and grants never enter a view definition or its inspect result.
            if(definition.contains("initial")){
                auto failure=reject("invalid_data");
                failure["data_detail"]="legacy";
                failure["hint"]="Remove initial. Do not change any existing data array. No record data on patch.";
                return failure;
            }
            if(definition.contains("data")){
                if(!create||!ports||!definition.at("data").is_array()){
                    auto failure=reject("invalid_data");
                    failure["data_detail"]=create&&ports?"envelope":"source";
                    return failure;
                }
                d.data=std::move(definition["data"]);
                d.dataTurn=turn;
                definition.erase("data");
                aios::personal::Definition checked;
                int badField=-1;
                auto issue=aios::personal::decode(d.data,checked,&badField);
                if(!issue.empty()){
                    auto failure=reject(issue);
                    if(badField>=0)failure["field_index"]=badField;
                    if(issue=="invalid_data"){
                        failure["data_detail"]=badField<0?"count":"field";
                        if(badField<0)failure["hint"]="Omit empty data arrays. Each new record needs 1..64 fields.";
                        else failure["hint"]="Correct ONLY the malformed row. Keep id, kind and value intact. "
                            "Remove extra keys. Only kind=check may have an optional checked boolean. "
                            "If only value was missing, supply it. Do not change any sibling, order or title.";
                    }
                    return failure;
                }
            }
            if(definition.contains("object_ref")){
                auto* target=ui.personal?ui.personal->resolve(turn,field(definition,"object_ref")):nullptr;
                definition.erase("object_ref");
                if(!ports||!target||!d.data.is_null()||!d.view.object.empty())return reject("stale_object");
                const auto& key=target->key;
                for(auto& card:cards)if(card.server&&card.object==key)return reject("already_open");
                auto data=service({{"op","read"},{"key",key}});
                if(!data.value("ok",false)||data.at("state").at("rev")!=target->revision)
                    return reject("stale_object");
                d.view.values=std::move(data["state"]);
                d.view.object=key;
                d.attach=true;
            }
            auto error=create?d.view.document.create(definition):d.view.document.patch(definition);
            if(!error.empty())return reject(error);
            if(!ports&&(d.view.document.time||!d.view.document.fields.empty()))return reject("revoked");
            d.view.revision=create?1:c.revision+1;
        }
        if(layout){
            if(!keys(op,{"op","target","revision","at","viewportVU","mode"})||op.size()<4)
                return reject("invalid_layout");
            if(op.contains("mode")){
                if(op.at("mode")!="window"&&op.at("mode")!="widget")return reject("invalid_mode");
                if(op.at("mode")=="window"){
                    if(!c.resizable||op.contains("at")||op.contains("viewportVU"))return reject("fixed_size");
                    if(!c.full)d.normal=c.box;
                    d.box=area;d.full=true;
                }else if(c.full){d.box=c.normal;d.full=false;}
            }
            if(d.full&&(op.contains("at")||op.contains("viewportVU")))return reject("restore_first");
        }
        if(create||op.contains("viewportVU")){
            if(!create&&!c.resizable)return reject("fixed_size");
            if(!op.contains("viewportVU")||!canvas::web::viewport(op.at("viewportVU"),area))
                return reject("invalid_viewport");
            d.box.w=op.at("viewportVU").at("w").get<int>();
            d.box.h=op.at("viewportVU").at("h").get<int>()+bar;
        }
        if(op.contains("at")){
            if(!point(op.at("at"),area))return reject("invalid_position");
            d.box.x=op.at("at")[0].get<int>();d.box.y=op.at("at")[1].get<int>();
            // Only trusted boot/reopen can restore a saved overlap.
            if(!turn&&create&&d.box.x+d.box.w<=area.x+area.w&&d.box.y+d.box.h<=area.y+area.h)
                keep.insert(i);
        }else if(create)placeAuto.insert(i);
        if(action=="patch"||(!create&&c.full&&!d.full&&!op.contains("at")&&!op.contains("viewportVU")))
            keep.insert(i);
        if(!placeAuto.count(i)&&(d.box.x+d.box.w>area.x+area.w||d.box.y+d.box.h>area.y+area.h))
            return reject("no_space");
        d.box=canvas::workspace::frame(d.box,area);
        d.view.measured=false;
    }
    for(int i:order)if(cards[i].published()&&!draft.count(i))occupied.push_back(cards[i].box);
    // Reserve every retained frame before considering any new position. An
    // explicit create followed by a patch must not cover the edited view.
    for(int i:keep)occupied.push_back(draft.at(i).box);
    for(int automatic=0;automatic<2;++automatic)for(size_t n=0;n<slots.size();++n){
        int i=slots[n];
        auto& d=draft.at(i);
        if(d.remove||placeAuto.count(i)!=size_t(automatic))continue;
        index=n;
        if(automatic){
            // Prefer a free slot beside the answer. A large floating window
            // must not turn the rest of the desktop into a hard exclusion.
            if(ui.transcript.open)occupied.push_back(ui.transcript.box);
            auto slot=place(d.box.w,d.box.h,area,occupied);
            if(ui.transcript.open){
                occupied.pop_back();
                if(!slot.w)slot=place(d.box.w,d.box.h,area,occupied);
            }
            d.box=slot;
        }
        // Existing overlaps are legal on an in-place edit. Maximizing a
        // window temporarily covers the board without reflowing its peers.
        if(!d.box.w||(!d.full&&!keep.count(i)&&!clear(d.box,area,occupied)))return reject("no_space");
        const auto r=viewport(ui,d.box);
        if(!validSurfaceSize(r.w,r.h))return reject("invalid_viewport");
        if(!keep.count(i))occupied.push_back(d.box);
    }

    if(stamp>0xffffff-2*count)return refused("version_limit");
    if(active>=0&&draft.count(active))cancel();
    pending=slots;
    receipt=nullptr;
    awaiting=true;
    interaction=ui.model.interactionSerial;
    timeout=millis()+20000;
    coldLimit=timeout+20000;
    for(int i:slots){
        auto& c=cards[i];
        c.next=std::move(draft.at(i));
        auto& d=*c.next;
        c.armedUntil=0;
        if(d.remove)continue;
        d.view.stamp=++stamp;
        if(d.created){
            c.box=d.box;
            open(ui,i);
        }else{
            auto old=c.server->snapshot();
            auto& frozen=c.frozen.emplace();
            if(old.current){
                frozen.width=old.width;frozen.height=old.height;
                frozen.pixels.assign(old.pixels,old.pixels+old.count);
            }
        }
    }
    for(int i:slots){
        auto& c=cards[i];
        auto& d=*c.next;
        if(d.remove)continue;
        auto size=viewport(ui,d.box);
        if(!c.server||!c.server->configure(size.w,size.h)||(!d.created&&!post(ui,c,d.view))){
            abort(ui,"runtime_unavailable");
            return busy()?Json{{"status","pending"}}:result();
        }
    }
    return {{"status","pending"}};
}

bool CardsHost::send(Card& c,const Json& data){
    const auto bytes=data.dump();
    constexpr size_t limit=surfaceMaxMessage-1;
    if(bytes.size()>65536)return false;
    for(size_t at=0;at<bytes.size();at+=limit){
        string part=at+limit<bytes.size()?"+":"!";
        part.append(bytes,at,limit);
        if(!c.server->send(part))return false;
    }
    return true;
}
bool CardsHost::post(UI& ui,Card& c,View& view,unsigned rollback){
    const auto now=millis()/1000;
    c.lastTick=-1;
    c.darkChrome=ui.darkChrome;
    Json data={{"type","document"},{"version",view.stamp},{"document",view.document.spec},
        {"dark",c.darkChrome},
        {"checked",ports&&view.document.compiled?view.checked:Json::array()},{"ports",ports},{"saved",c.saved},
        {"state",ports?projection(view):Json::object()}};
    if(c.next&&!c.next->created)data["trial"]=true;
    if((!c.next||c.next->resuming)&&view.scroll)data["scroll"]=view.scroll;
    if(c.next&&c.next->legacy)data["legacy"]=true;
    if(c.next&&c.next->action!="layout")data["validateView"]=true;
    if(c.next&&!c.next->resuming&&!c.next->legacy&&
       (c.next->action=="patch"||(c.next->created&&!view.values.contains("rev"))))
        data["measureGraphics"]=true;
    if(rollback)data["rollback"]=rollback;
    if(view.document.html())view.document.compiled=false;
    if(ports&&(view.document.time||view.document.html())){
        data["tick"]=now;data["utc"]=(ui.secondsOfDay+15*3600)%86400;
    }
    return send(c,data);
}

void CardsHost::abort(UI& ui,const char* error){
    if(projecting){
        // Core has already committed. Do not roll back the visible identity,
        // report a rejection or invite another attempt at the same write.
        commit();
        receipt["error"]="projection_unconfirmed";
        receipt["hint"]="The frame could not be confirmed. Any submitted records were saved. "
                        "Do not repeat the write. Check the current view or reopen the saved record.";
        return;
    }
    if(!pending.empty()&&cards[pending.front()].next&&cards[pending.front()].next->resuming)
        resumeFailed(pending.size());
    for(int i:pending){
        auto& c=cards[i];
        if(!c.next)continue;
        if(c.next->created){
            release(i);
            continue;
        }
        const bool restore=!c.next->remove;
        const auto rollback=c.next->view.stamp;
        c.next.reset();
        if(restore){
            configure(ui,c);
            revoke(i);
            c.stamp=++stamp;c.measured=false;c.shown.ready=false;
            c.restoreUntil=c.connected?millis()+5000:0;
            if(c.connected&&!post(ui,c,c,rollback))c.server->disconnect();
        }
    }
    awaiting=false;
    pending.clear();
    receipt=refused(error);
}
void CardsHost::coldProgress(){
    // Multiple WebViews may finish launching at different times under TCG.
    // Give a fresh producer time to present its first measured frame.
    // No progress still times out in 20s. Never extend indefinitely.
    timeout=std::min(coldLimit,std::max(timeout,millis()+15000));
}
bool CardsHost::settle(UI& ui){
    auto missingFrame=[](const Card& c,const View& view){
        return !view.measured||!c.server->ready()||c.server->frameLabel()!=to_string(view.stamp);
    };
    // A boot projection has a saved rectangle and no grants. Moving Orbit
    // or another card cannot invalidate that independent stored view.
    const bool boot=!pending.empty()&&cards[pending.front()].next->resuming;
    const bool stale=!boot&&interaction!=ui.model.interactionSerial;
    if(millis()>=timeout||stale){
        if(stale){
            abort(ui,"stale");
            return true;
        }
        size_t op=0;
        const char* phase=nullptr;
        for(int i:pending){
            const auto& c=cards[i];
            const auto& d=*c.next;
            if(!d.remove&&missingFrame(c,d.view)){
                if(!c.connected)phase="connect";
                else if(!d.view.document.compiled)phase="bindings";
                else if(!d.view.measured)phase="layout";
                else phase="frame";
                break;
            }
            ++op;
        }
        // After storage commits, an unresponsive producer cannot be rolled
        // back. Restart just the leases missing their projected frame.
        if(projecting)for(int i:pending){
            auto& c=cards[i];
            if(!c.next->remove&&missingFrame(c,c.next->view))c.server->disconnect();
        }
        abort(ui,"frame_timeout");
        if(phase){
            receipt["op_index"]=op;
            receipt["phase"]=phase;
        }
        return true;
    }
    for(int i:pending){
        auto& c=cards[i];
        const auto& d=*c.next;
        if(d.remove)continue;
        if(missingFrame(c,d.view))return false;
    }
    if(!projecting){
        if(!storeBatch(ui))return true;
        // The first stamp proves that the declaration compiled, not that
        // the controls show their saved values. Keep the old frame frozen
        // until a second stamp and fresh measurements prove the projection.
        bool incomplete=false;
        for(int i:pending){
            auto& c=cards[i];
            auto& d=*c.next;
            auto& v=d.view;
            if(d.remove||!ports||(v.object.empty()&&!v.document.services.device&&
                                  v.document.services.zones.empty()))continue;
            projecting=true;
            // Invalidate the trial frame even if the post-commit read
            // failed. No trial may accept input as an empty saved record.
            v.measured=false;
            if(stamp>=0xffffff||(!v.object.empty()&&!v.values.contains("rev"))){
                c.server->disconnect();
                incomplete=true;
                continue;
            }
            Json bound={{"type","bound"},{"version",v.stamp},{"state",projection(v)}};
            v.stamp=++stamp;
            bound["next"]=v.stamp;
            sampleServices(v,bound,millis()/1000);
            if(!send(c,bound)){
                c.server->disconnect();
                incomplete=true;
            }
        }
        // The transaction covered the whole batch. One broken channel must
        // not leave later siblings displaying their empty trial documents.
        if(incomplete){
            abort(ui,"projection_unconfirmed");
            return true;
        }
        if(projecting){
            timeout=std::min(coldLimit,std::max(timeout,millis()+5000));
            return true;
        }
    }
    commit();
    return true;
}
void CardsHost::commit(){
    receipt={{"status","pending"},{"results",Json::array()}};
    for(int i:pending){
        auto& c=cards[i];
        auto d=std::move(*c.next);
        c.next.reset();
        Json row={{"op",d.action},{"card",c.generation*count+i}};
        if(d.remove){
            if(!c.object.empty())recent=c.object;
            release(i);
            row["closed"]=true;
        }else{
            revoke(i);
            static_cast<View&>(c)=std::move(d.view);
            c.box=d.box;c.normal=d.normal;c.full=d.full;
            c.title=field(c.document.spec,"title");
            c.resizable=c.document.resizable();
            c.shown.ready=false;
            if(!d.created&&!send(c,{{"type","commit"},{"version",c.stamp}}))
                c.server->disconnect();
            if(!c.object.empty()){
                row["system_object"]=true;
                if(d.data.is_array()&&!d.data.empty())receipt["record_committed"]=true;
                if(c.object==recent)findRecent();
            }
            row["revision"]=c.revision;
            row["bounds"]=bounds(c.box);
            row["viewportVU"]=sizeOf(c.box);
            row["checked_count"]=c.checked.size();
            row["scrollable"]=c.overflow;
            raise(i);
            // Preserve the order among restored cards. The startup address
            // strip stays reachable even over a maximized WebView.
            if(d.resuming){
                c.front=false;
                publishingResume=true;
                resumeQueue.pop_front();
            }
        }
        receipt["results"].push_back(std::move(row));
    }
    projecting=false;
    awaiting=false;
    installed=true;
}
void CardsHost::written(){
    bool proved=!receipt.contains("error");
    for(int i:pending){
        auto& c=cards[i];
        if(!c.published())continue; // closed in the same atomic display update
        if(!c.shown.ready||!c.measured||c.server->frameLabel()!=to_string(c.stamp)){
            proved=false;
            continue;
        }
        bind(i);
    }
    publishingResume=false;
    installed=false;pending.clear();
    receipt["verified"]=proved;
    receipt["status"]=proved?"committed":"unconfirmed";
}
void CardsHost::release(int i){
    auto& c=cards[i];
    if(selectedCard==i)selectedCard=-1;
    if(active==i)cancel();
    revoke(i);
    c.group.clear();
    if(c.server)c.server->closeRequest();
    c.server.reset();
    c.next.reset();
    c.frozen.reset();
    c.restoreUntil=0;
    c.shown=c.staged={};
    c.connected=false;
    c.incoming.clear();c.lastCommand=0;
    c.resetInput();
    c.armedUntil=0;
    c.front=c.saved=c.manual=c.full=false;
    c.object.clear();
#ifndef AIOS_CARDS
    static_cast<View&>(c)=View{};
    c.title.clear();c.resizable=false;
#endif
}

void CardsHost::revoke(int i){
    auto& c=cards[i];
    c.armedUntil=0;
    if(!c.grant)return;
    canvas::CoreClient{}.widgetProgress("revoke "+address(i,c.grant));
    c.grant=0;
}
void CardsHost::bind(int i){
    auto& c=cards[i];
    if(!ports||c.grant||c.document.saveButton.empty()||!c.connected||!c.measured||!c.document.compiled)return;
    if(!safeKey(c.object))return;
    if(canvas::CoreClient{}.widgetProgress("bind "+address(i,c.stamp)+" "+c.object)=="bound")
        c.grant=c.stamp;
}
void CardsHost::arm(Card& c,int x,int y,bool keyboard){
    c.armedUntil=0;
    if(c.grant!=c.stamp||!c.grant||c.next||!c.shown.ready||
       (!keyboard&&!c.save.contains(x,y)))return;
    c.upX=x;c.upY=y;c.keyboard=keyboard;
    c.armedUntil=millis()+1500;
    ++c.click;
}
void CardsHost::observe(UI& ui,int i,const Json& msg){
    auto& c=cards[i];
    auto& v=c.next?c.next->view:static_cast<View&>(c);
    if(!msg.contains("version")||msg.at("version")!=v.stamp||!v.stamp)return;
    const auto event=field(msg,"event");
    if(event=="input_done"){
        if(!c.next&&keys(msg,{"event","version","device"})){
            auto device=field(msg,"device");
            if(device=="keyboard"&&c.keysInFlight)--c.keysInFlight;
            if(device=="mouse"&&c.clicksInFlight)--c.clicksInFlight;
        }
        return;
    }
    if(event=="drawing.begin"){
        if(!c.next&&ports&&active==i&&hold==Hold::Body&&c.group.captured()&&
           keys(msg,{"event","version","id"})&&c.document.canWrite("drawing.stroke",field(msg,"id")))
            drawingHold=true;
        return;
    }
    if(event=="drawing.page"){drawingPage(ui,c,v,msg);return;}
    if(event=="command"){act(ui,i,msg);return;}
    if(event=="layout"){
        if(!keys(msg,{"event","version","checked","rect","scroll","overflow"})||msg.size()!=6||
           !v.document.validChecks(msg.at("checked"))||!msg.at("overflow").is_boolean()||
           !number(msg.at("scroll"),0,1000000))return;
        const auto& r=msg.at("rect");
        if(!r.is_array()||r.size()!=(v.document.saveButton.empty()?0u:4u))return;
        for(const auto& coord:r)if(!number(coord,-1000000,1000000))return;
        v.save={};
        if(!r.empty())v.save={r[0].get<int>(),r[1].get<int>(),r[2].get<int>()-r[0].get<int>(),
                              r[3].get<int>()-r[1].get<int>()};
        // Layout notifications are observations. They can never write
        // business state, including on rollback, resize or revocation.
        v.scroll=msg.at("scroll").get<int>();
        if(!v.measured&&c.next&&c.next->created)coldProgress();
        v.overflow=msg.at("overflow").get<bool>();v.measured=true;
        return;
    }
    if(event!="save"||c.next||!ports||!c.grant||!c.measured||!c.shown.ready||
       c.grant!=c.stamp||active!=i||blocked(ui)||!c.group.focused()||
       millis()>std::exchange(c.armedUntil,0LL))return;
    // SDK events alone are insufficient. Match a single actual activation
    // on this presented binding, never a replay after resize or a new lease.
    if(!keys(msg,{"event","version","x","y","keyboard"})||msg.size()!=5||
       msg.at("keyboard")!=c.keyboard||!number(msg.at("x"),0,ui.W)||!number(msg.at("y"),0,ui.H))return;
    const int x=msg.at("x").get<int>(),y=msg.at("y").get<int>();
    if(!c.keyboard&&(!c.save.contains(x,y)||std::abs(c.upX-x)>1||std::abs(c.upY-y)>1))return;
    // Old save buttons now verify a completed local autosave. Never store
    // a second copy of the rendered view with mutable values mixed in.
    auto status=service({{"op","summary"},{"key",c.object}});
    c.saved=status.value("ok",false)&&c.values.contains("rev")&&c.values.contains("checks")&&
        status.at("state").at("rev")==c.values.at("rev")
        &&status.at("state").at("checks")==c.values.at("checks");
    std::fprintf(stderr,"WIDGET_SAVE slot=%d verified=%d\n",i,int(c.saved));
    send(c,{{"type","saved"},{"version",c.stamp},{"ok",c.saved}});
}

bool CardsHost::pump(UI& ui,int i){
    auto& c=cards[i];
    if(c.restoreUntil&&millis()>=c.restoreUntil){
        c.server->disconnect();
        receipt=refused("restore_timeout");
    }
    if(!c.server->connected()){
        c.restoreUntil=0;
        if(!c.connected)return false;
        c.connected=false;
        c.incoming.clear();c.lastCommand=0;
        if(c.draining()||c.closing)ui.model.notice="卡片连接中断，请核对最后一次输入";
        c.resetInput();
        if(selectedCard==i)selectedCard=-1;
        revoke(i);
        if(c.next&&!c.next->remove)abort(ui,"runtime_disconnected");
        if(c.server){
            c.measured=false;
            c.group.clear();
            c.shown.ready=false;
            placementChanged=true;
        }
        return true;
    }
    string wire;
    bool changed=false;
    while(c.server->receive(wire)){
        if(wire=="WIDGET/1"){
            if(c.connected){c.server->disconnect();return true;}
            c.connected=true;
            if(c.next&&c.next->created)coldProgress();
            if(!c.next){
                // A restarted WebView has no binding from its predecessor.
                if(!c.revision||stamp==0xffffff){c.server->disconnect();return true;}
                if(ports&&!c.object.empty()){
                    // Refresh from the authoritative record on a new lease.
                    // This is read-only, including after a failed projection.
                    auto fresh=service({{"op","read"},{"key",c.object}});
                    if(!fresh.value("ok",false)){c.server->disconnect();return true;}
                    c.values=std::move(fresh["state"]);
                    checkedFromCore(c);
                }
                ++c.generation;
                c.stamp=++stamp;
            }
            if(!post(ui,c,c.next?c.next->view:static_cast<View&>(c))){c.server->disconnect();return true;}
        }else{
            if(!c.connected||wire.size()<2||(wire[0]!='+'&&wire[0]!='!')||
               c.incoming.size()+wire.size()-1>48*1024){
                c.server->disconnect();return true;
            }
            c.incoming.append(wire,1);
            if(wire.front()=='+')continue;
            auto msg=ai::parseArguments(std::exchange(c.incoming,{}),48*1024);
            if(!c.connected||!msg.is_object()||field(msg,"event")=="error"){
                c.server->disconnect();
                return true;
            }
            auto& v=c.next?c.next->view:static_cast<View&>(c);
            if(!msg.contains("version")||msg.at("version")!=v.stamp||!v.stamp)continue;
            const auto event=field(msg,"event");
            if(event=="rejected"&&v.document.html()){
                if(!c.next){c.server->disconnect();return true;}
                auto issue=field(msg,"code");
                if(!markupHint(issue))issue="invalid_html";
                const size_t index=std::find(pending.begin(),pending.end(),i)-pending.begin();
                abort(ui,issue.c_str());
                receipt["op_index"]=index;
                receipt["hint"]=markupHint(issue);
                if(msg.contains("element_index")&&number(msg.at("element_index"),0,256)){
                    receipt["element_index"]=msg.at("element_index");
                    string location="element_index counts parsed start tags from zero. ";
                    if(msg.contains("attribute_index")&&number(msg.at("attribute_index"),0,4095)){
                        receipt["attribute_index"]=msg.at("attribute_index");
                        location+="Fix or omit that tag's attribute at zero-based attribute_index. ";
                    }
                    receipt["hint"]=location+markupHint(issue);
                }
                if(issue=="invalid_graphic_bounds"&&msg.contains("size")){
                    const auto& size=msg.at("size");
                    if(size.is_array()&&size.size()==4&&std::all_of(size.begin(),size.end(),
                            [](const Json& n){return number(n,0,1000000);})){
                        receipt["viewport_px"]={size[0],size[1]};
                        receipt["graphic_px"]={size[2],size[3]};
                    }
                }
                return true;
            }
            if(event=="bindings"){
                if(!v.document.acceptBindings(msg,c.next&&c.next->legacy)){
                    c.server->disconnect();
                    return true;
                }
                if(v.values.contains("rev"))checkedFromCore(v);
                if(c.next){
                    if(!ports&&(v.document.time||!v.document.fields.empty())&&c.next->action!="layout"){
                        abort(ui,"revoked");
                        return true;
                    }
                    if(c.next->created&&!v.document.validChecks(v.checked)){
                        abort(ui,"invalid_saved_state");
                        return true;
                    }
                }
            }else if(v.document.compiled){
                observe(ui,i,msg);
                if(event=="input_done")continue; // bookkeeping alone does not need another frame
            }
            changed=true;
        }
    }
    // A theme projection leaves the live document, focus, input, scroll
    // and business revisions untouched. Reconnects receive it with post().
    if(c.connected&&!c.next&&c.measured&&c.darkChrome!=ui.darkChrome&&
       send(c,{{"type","theme"},{"version",c.stamp},{"dark",ui.darkChrome}}))
        c.darkChrome=ui.darkChrome;
    const auto tick=millis()/1000;
    if(ports&&c.connected&&!c.next&&c.document.time&&c.measured&&tick!=c.lastTick){
        c.lastTick=tick;
        Json clock={{"type","time"},{"version",c.stamp},{"tick",tick},{"utc",(ui.secondsOfDay+15*3600)%86400}};
        sampleServices(c,clock,tick);
        if(!c.object.empty()&&(!c.values.value("timers",Json::object()).empty()||
                              c.values.contains("stopwatches")||c.values.contains("reminders"))){
            auto current=service({{"op","summary"},{"key",c.object}});
            if(current.value("ok",false)){
                c.values["timers"]=current.at("state").at("timers");
                const auto& state=current.at("state");
                if(state.contains("stopwatches"))c.values["stopwatches"]=state.at("stopwatches");
                if(state.contains("reminders"))for(const auto& [id,item]:state.at("reminders").items())
                    if(c.values.contains("reminders")&&c.values.at("reminders").contains(id))
                        c.values["reminders"][id]["overdue"]=item.at("overdue");
                auto visible=projection(c);
                for(auto name:{"timers","stopwatches"})if(visible.contains(name))clock[name]=visible.at(name);
                if(visible.contains("reminders"))for(const auto& [id,item]:visible.at("reminders").items())
                    if(item.contains("overdue"))clock["overdue"][id]=item.at("overdue");
            }
        }
        if(!send(c,clock))c.server->disconnect();
    }
    return changed;
}

void CardsHost::sampleServices(const View& c,Json& packet,long long tick){
    if(sampleTick!=tick){sampleTick=tick;world=Json::object();device=nullptr;}
    const auto& plan=c.document.services;
    if(!plan.zones.empty()){
        std::set<string> missing;
        for(auto& name:plan.zones)if(!world.contains(name))missing.insert(name);
        if(!missing.empty()){
            // Coalesce the active views' clocks for one sample at a time.
            for(const auto& other:cards)if(other.published()&&!other.next)
                for(auto& name:other.document.services.zones)
                    if(missing.size()<32&&!world.contains(name))missing.insert(name);
            auto result=service({{"op","clock"},{"zones",missing}});
            if(result.value("ok",false))for(const auto& [id,stamp]:result.at("zones").items())
                world[id]=stamp.at("local");
        }
        packet["zones"]=Json::object();
        for(const auto& name:plan.zones)if(world.contains(name))packet["zones"][name]=world.at(name);
    }
    if(plan.device){
        if(device.is_null()){
            const auto result=service({{"op","device"}});
            device=Json::object();
            if(result.value("ok",false)){
                device["architecture"]=result.at("architecture");
                device["cpus"]=result.at("cpus");
                if(result.contains("cpu_percent"))device["cpu_percent"]=result.at("cpu_percent");
                device["uptime"]=result.at("uptime_seconds");
                device["load_1m"]=std::round(result.at("load_1m").get<double>()*100)/100;
                for(const auto* key:{"ram","available","data","data_available"}){
                    auto name=string(key)+"_bytes";
                    if(result.contains(name))device[string(key)=="data_available"?"data_free_mib":string(key)+"_mib"]=
                        result.at(name).get<uint64_t>()/1048576;
                }
            }
        }
        packet["device"]=device;
    }
}

CardsHost::string CardsHost::restoreViews(UI& ui,std::vector<StoredView> views,bool boot){
    const auto area=canvas::workspace::usable(ui.model.runtime.discover().area);
    auto ops=Json::array();
    for(auto& view:views){
        auto& record=view.record;
        if(!record.contains("source")||!record.contains("geometry"))return "invalid";
        auto op=std::move(record["source"]);
        const auto& g=record.at("geometry");
        if(!keys(op,{"title","resizable","style","elements","html","css"})||
           !g.is_array()||g.size()!=5||!g[4].is_boolean())return "invalid";
        for(int i=0;i<4;++i)if(!number(g[i],i<2?0:1,4096))return "invalid";
        const int w=std::clamp(g[2].get<int>(),canvas::web::minWidth,area.w);
        const int h=std::clamp(g[3].get<int>(),canvas::web::minHeight+bar,area.h);
        view.normal={std::clamp(g[0].get<int>(),area.x,area.x+area.w-w),
                     std::clamp(g[1].get<int>(),area.y,area.y+area.h-h),w,h};
        view.normal=canvas::workspace::frame(view.normal,area);
        view.full=g[4].get<bool>()&&op.contains("resizable")&&op.at("resizable")==true;
        auto box=view.full?area:view.normal;
        op["op"]="create";op["viewportVU"]=sizeOf(box);op["at"]=Json::array({box.x,box.y});
        ops.push_back(std::move(op));
    }
    auto response=apply(ui,0,{{"ops",std::move(ops)}});
    if(field(response,"status")!="pending")return field(response,"error");
    for(size_t i=0;i<views.size();++i){
        auto& view=views[i];
        auto& c=cards[pending[i]];
        auto& d=*c.next;
        d.normal=view.normal;d.full=view.full;d.view.object=view.key;d.resuming=boot;
        if(!view.key.empty()){
            d.view.values=std::move(view.record["state"]);
            checkedFromCore(d.view);
            c.saved=true;
        }
        if(boot){
            const auto& item=resumeQueue[i];
            c.manual=item.contains("manual")&&item.at("manual")==true;
            if(item.contains("scroll")&&number(item.at("scroll"),0,1000000))
                d.view.scroll=item.at("scroll").get<int>();
        }
    }
    return "pending";
}

CardsHost::string CardsHost::restore(UI& ui,const string& id){
    if(!objectPortReady()||!safeKey(id))return "unavailable";
    for(const auto& c:cards)if(c.server&&c.object==id)return "already_open";
    auto record=service({{"op","load"},{"key",id}});
    if(record.value("ok",false))return restoreViews(ui,{{id,std::move(record)}},false);
    if(field(record,"error")!="not_found")return field(record,"error");
    // Lazy, one-way import of P1's old explicit checklist snapshots.
    const auto data=ai::parseArguments(canvas::CoreClient{}.widgetProgress("load "+id));
    if(!keys(data,{"document","checked","viewportVU"})||data.size()!=3)return "unavailable";
    Document d;
    d.spec=data.at("document");
    if(!d.validate(true).empty()||!data.at("checked").is_array()||
       data.at("checked").size()>maxElements||(!d.html()&&!d.validChecks(data.at("checked"))))
        return "invalid";
    Json op=d.spec;
    op["op"]="create";op["viewportVU"]=data.at("viewportVU");
    Json response=apply(ui,0,{{"ops",Json::array({op})}});
    if(field(response,"status")!="pending")return field(response,"error");
    auto& c=cards[pending.front()];
    // Preserve the exact on-disk definition only for the Core import check.
    // The regular create path has already stripped redundant element values.
    c.next->legacy=std::move(d);
    c.next->view.checked=data.at("checked");
    c.next->view.object=id;
    for(const auto& checked:data.at("checked"))if(checked.is_string())
        c.next->view.values["checks"][checked.get<string>()]=true;
    c.saved=true;
    placementChanged=false;
    return "pending";
}

CardsHost::string CardsHost::control(UI& ui,const string& cmd){
    if(!enabled())return "unavailable";
    if(cmd=="cards"){
        Json views=Json::array();
        int htmlCount=0;
        for(int i:order)if(cards[i].published()){
            const auto& c=cards[i];
            if(c.document.html())++htmlCount;
            // Deliberately omit all strings and object references.
            Json timers=Json::array();
            if(ports&&c.values.contains("timers"))for(const auto& t:c.values.at("timers"))
                timers.push_back(Json::array({t.at("remaining"),t.at("state")=="running"}));
            views.push_back(Json::array({i,c.generation,c.revision,bounds(c.box),c.shown.ready,
                c.checked.size(),c.scroll,c.full,c.saved,bool(c.grant),c.server->frame(),
                ports?c.values.value("rev",int64_t{0}):0,timers}));
        }
        return Json{{"cards",views},{"html_count",htmlCount},{"pending",busy()||!resumeQueue.empty()},
                    {"deleting",ui.personal&&ui.personal->presented()},{"ports",ports}}.dump();
    }
    if(restoring()||busy()||captured())return "busy";
    if(cmd=="cards list"){
        auto saved=service({{"op","list"}});
        if(!saved.value("ok",false)||!ports)return "unavailable";
        string result;
        std::set<string> seen;
        auto add=[&](const string& key){
            if(!safeKey(key)||!seen.insert(key).second)return;
            if(!result.empty())result+=" ";
            result+=key;
        };
        for(auto& item:saved.at("items"))add(field(item,"key"));
        std::istringstream legacy(canvas::CoreClient{}.widgetProgress("list"));
        string key;
        while(legacy>>key)add(key);
        return result.empty()?"empty":result;
    }
    if(cmd.rfind("cards open ",0)==0)return restore(ui,cmd.substr(11));
    if(cmd.rfind("cards delete ",0)==0&&ports&&ui.personal)
        return ui.personal->control(ui,cmd.substr(6));
    if(cmd=="cards revoke"||cmd=="cards enable"){
        const bool enable=cmd=="cards enable";
        if(enable==ports)return enable?"enabled":"revoked";
        if(!enable&&ui.personal)ui.personal->revoke(ui);
        // Do not republish any private fields if a later read prevents
        // the group from being enabled. Stage the projections locally.
        std::array<Json,count> fresh;
        if(enable)for(int i:order){
            const auto& c=cards[i];
            if(!c.published()||c.object.empty())continue;
            auto load=service({{"op","read"},{"key",c.object}});
            if(!load.value("ok",false))return "unavailable";
            fresh[i]=std::move(load["state"]);
        }
        ports=enable;
        for(int i:order){
            auto& c=cards[i];
            if(!c.published())continue;
            revoke(i);
            if(!enable){
                c.values={{"rev",c.values.value("rev",int64_t{0})}};
                c.checked=Json::array();
            }
            else if(!c.object.empty()){
                c.values=std::move(fresh[i]);
                checkedFromCore(c);
            }
            if(c.connected&&stamp<0xffffff){
                c.stamp=++stamp;c.measured=false;c.shown.ready=false;
                if(!post(ui,c,c))c.server->disconnect();
            }
        }
        placementChanged=true;
        return ports?"enabled":"revoked";
    }
    return "invalid";
}
} // namespace orbit
