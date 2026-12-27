#pragma once

// Included by protocol_ui.cpp only. These checks use the same painter, atlas,
// clipping and reverse-order hit map as the frame that will be presented.
namespace demo {
struct UI::Proof {
    struct Sample { int index; RGB color; };
    std::vector<std::vector<Sample>> labels;
    std::vector<unsigned char> textInk;
    bool decorationOnly=false;
    string error;

    // Render a tight, unclipped alpha mask for this run. The glyph outline,
    // including a rotated label, determines clipping rather than its cell.
    void measure(UI& ui,const string& s,int x,int y,int size,RGB color,
                 int align,bool bold,int opacity,double angle){
        if(!error.empty()||ui.type.empty()||s.empty())return;
        bool missing=false;
        const int k=std::max(8,size);
        const double advance=runWidth(ui,s,k,bold,&missing);
        if(missing){error="missing_glyph";return;}
        const auto clip=ui.clip;
        if(advance>std::hypot(clip.w,clip.h)+2*k){error="text_clipped";return;}
        const double c=std::cos(angle),d=std::sin(angle);
        const double offset=(1-align)*advance*.5;
        int midX=x+int(std::round(c*offset)),midY=y+int(std::round(d*offset));
        int halfW=int(std::ceil(std::abs(c)*advance*.5))+k+2;
        int halfH=int(std::ceil(std::abs(d)*advance*.5))+k+2;
        int left=midX-halfW,top=midY-halfH;
        canvas::Raster mask(2*halfW,2*halfH);
        mask.type.swap(ui.type);
        mask.text(s,x-left,y-top,k,white,align,bold,255,angle);
        mask.type.swap(ui.type);
        auto& probes=labels.emplace_back();
        size_t inkCount=0,lost=0,overlap=0,faint=0;
        const double minimum=size>=ui.px(3)?3.:4.5;
        for(int j=0;j<mask.H;j++)for(int i=0;i<mask.W;i++){
            if((mask.pixels[j*mask.W+i]&255)<72)continue;
            ++inkCount;
            if(!clip.contains(i+left,j+top)){++lost;continue;}
            const int index=(j+top)*ui.W+i+left;
            if(textInk[index])++overlap;
            textInk[index]=1;
            RGB background=ui.pixels[index];
            if(contrast(background,blend(background,color,opacity))<minimum)++faint;
            // Sample across the entire run, not just the first letter.
            if(probes.size()<64)probes.push_back({index,0});
            else if(inkCount%7==0)probes[(inkCount/7)%64]={index,0};
        }
        if(!inkCount||lost*100>inkCount*2)error="text_clipped";
        else if(overlap*10>inkCount)error="text_overlap";
        else if(faint*4>inkCount)error="text_contrast";
    }

    string verify(UI& ui,bool adaptive) const {
        if(!error.empty())return error;
        for(const auto& run:labels){
            size_t hidden=0;
            for(const auto& p:run)hidden+=ui.pixels[p.index]!=p.color;
            if(hidden*4>run.size())return "label_obscured";
        }
        std::set<string> toggles;
        for(const auto& h:ui.hits){
            if(!h.target)continue; // A window's drag surface may contain controls.
            auto* n=ui.model.view.get(h.target);
            if(!n||n->eventTarget.empty())return "unbound_control";
            if(adaptive&&n->type=="switch"&&!toggles.insert(n->eventTarget).second)
                return "duplicate_switch_target";
            auto r=h.rect;
            if(r.w<ui.px(3)||r.h<ui.px(2))return "small_target";
            if(n->type=="slider"&&r.h<ui.px(5))return "slider_readout_hidden";
            for(const auto& other:ui.hits){
                if(!other.target||other.target==h.target)continue;
                Rect intersection=clipTo(r,other.rect);
                if(intersection.w&&intersection.h)return "control_overlap";
            }
            for(int x:{r.x,r.cx(),r.x+r.w-1})for(int y:{r.y,r.cy(),r.y+r.h-1}){
                auto actual=ui.hit(x,y);
                if(actual.target!=h.target||actual.revision!=ui.model.view.revision)
                    return "control_unreachable";
            }
        }
        return {};
    }
};

void UI::runText(const string& s,int x,int y,int size,RGB color,int align,bool bold,
                 int opacity,double radians){
    const bool measure=checks&&!checks->decorationOnly;
    if(measure)checks->measure(*this,s,x,y,size,color,align,bold,opacity,radians);
    text(s,x,y,size,color,align,bold,opacity,radians);
    if(measure&&checks->error.empty()&&!checks->labels.empty()&&!s.empty())
        for(auto& p:checks->labels.back())p.color=pixels[p.index];
}

// Allocate only a render target. No wallpaper, network state or input is copied.
UI::UI(const UI& source,Proof& proof):Raster(source.W,source.H),
    model(source.model.runtime.discover().area),secondsOfDay(source.secondsOfDay),unit(source.unit),left(source.left),top(source.top),
    checks(&proof) {darkChrome=source.darkChrome;}

string UI::proof(const cp::Runtime& candidate,const std::vector<Id>& changedRoots,bool requireEffect,
                 const std::vector<Id>& adapted,const string& spatialQuestion,const ai::ResultGoal& goal){
    if(changedRoots.empty())return requireEffect?"missing_effect":"";
    Proof state;
    UI preview(*this,state);
    // The UI owner is single-threaded. Lend the atlas for this synchronous
    // trial only and restore it on every exit, including rejected candidates.
    struct Borrow {
        UI& real;
        UI& trial;
        Borrow(UI& a,UI& b):real(a),trial(b){real.type.swap(trial.type);}
        ~Borrow(){real.type.swap(trial.type);}
    } borrow(*this,preview);
    preview.model.adaptedRoots=adapted;
    unsigned budget=8;
    bool observedEffect=false;
    for(Id id:changedRoots){
        const bool adaptive=std::find(adapted.begin(),adapted.end(),id)!=adapted.end();
        preview.model.runtime=candidate;
        preview.model.view=candidate.inspect();
        const auto* root=preview.model.view.get(id);
        if(!root||!root->visible)continue; // Removed roots need no new frame.
        const Rect region=physical(root->bounds);
        if(region.x<0||region.y<0||region.w<1||region.h<1||
           region.x>W-region.w||region.y>H-region.h)return "layout_unsatisfied";
        auto capture=[&](std::vector<RGB>& sample){
            sample.resize(size_t(region.w)*region.h);
            for(int y=0;y<region.h;++y){
                auto begin=preview.pixels.begin()+(y+region.y)*W+region.x;
                std::copy_n(begin,region.w,sample.begin()+y*region.w);
            }
        };
        auto differs=[&](const std::vector<RGB>& sample){
            for(int y=0;y<region.h;++y){
                auto begin=preview.pixels.begin()+(y+region.y)*W+region.x;
                if(!std::equal(begin,begin+region.w,sample.begin()+y*region.w))return true;
            }
            return false;
        };
        std::vector<RGB> decoration;
        bool subjectVisible=!requireEffect||!adaptive;
        ai::VisibleView subject;
        auto render=[&](bool initial=false)->string{
            // A drag hit or a heading is not evidence of visible content.
            // Compare pixels after all clipping, bindings and overdraw.
            state.decorationOnly=true;
            preview.hits.clear();
            preview.pixels=background;
            preview.element(*preview.model.view.get(id),id);
            capture(decoration);
            state.decorationOnly=false;
            preview.hits.clear();
            preview.pixels=background;
            state.textInk.assign(preview.pixels.size(),0);
            state.labels.clear();
            if(initial){
                subject.id=ai::ViewIdentity::from(*preview.model.view.get(id));
                preview.probes.clear();
                preview.observing=&subject;
            }
            preview.element(*preview.model.view.get(id),id);
            preview.observing=nullptr;
            if(auto error=state.verify(preview,adaptive);!error.empty())return error;
            if(initial){
                const bool diagram=adaptive&&!spatialQuestion.empty();
                // Require actual distinct samples of the illustration, without
                // letting its caption, container or controls supply the span.
                int x0=W,y0=H,x1=-1,y1=-1;
                for(const auto& p:preview.probes){
                    if(diagram&&p.point&&state.textInk[p.index])return "marker_obscured";
                    if(preview.pixels[p.index]!=p.color)continue;
                    int x=int(p.index%W),y=int(p.index/W);
                    x0=std::min(x0,x);x1=std::max(x1,x);
                    y0=std::min(y0,y);y1=std::max(y1,y);
                    subject.marker|=p.point;
                    subject.red|=p.red;
                    if(!p.red)++subject.shapes;
                }
                if(diagram){
                    if(auto issue=ai::ResultVerification::schematicIssue(subject,preview.model.view,spatialQuestion))
                        return issue;
                    if(std::max(x1-x0,y1-y0)<std::max(px(3),std::min(region.w,region.h)/4))
                        return "graphic_cluster";
                }
                for(const auto& h:preview.hits)if(h.target)subject.control=true;
                if(auto issue=goal.missing(subject))return issue;
            }
            if(!subjectVisible){
                // A tiny corner placeholder can toggle pixels while leaving
                // the entire subject missing. Measure the union of artwork
                // and body text outside controls, across the tested states.
                int minX=region.w,minY=region.h,maxX=-1,maxY=-1;
                for(int y=0;y<region.h&&!subjectVisible;++y)for(int x=0;x<region.w;++x){
                    const int u=region.x+x,v=region.y+y;
                    if(preview.pixels[v*W+u]==decoration[y*region.w+x])continue;
                    if(std::any_of(preview.hits.begin(),preview.hits.end(),[&](const Hit& h){
                        return h.target&&h.rect.contains(u,v);
                    }))continue;
                    minX=std::min(minX,x);maxX=std::max(maxX,x);
                    minY=std::min(minY,y);maxY=std::max(maxY,y);
                    if(std::max(maxX-minX,maxY-minY)+1>=px(3)){subjectVisible=true;break;}
                }
            }
            return differs(decoration)?"":"empty_view";
        };
        if(auto error=render(true);!error.empty())return error;
        const auto controls=preview.hits;
        std::vector<RGB> sample;
        if(goal.time!=TimeDisplay::None){
            // Exercise each required port in isolation. A static readout, an
            // unrelated ticking mark or a fully covered hand cannot supply
            // another port's evidence. The real frame and input stay untouched.
            capture(sample);
            auto changesPixels=[&](const char* port){
                preview.trialSource=port;
                preview.hits.clear();
                preview.pixels=background;
                preview.checks=nullptr;
                preview.element(*root,id);
                preview.checks=&state;
                preview.trialSource=nullptr;
                return differs(sample);
            };
            subject.hms=subject.hms&&changesPixels("timeA.hms");
            if(!subject.hms||goal.time==TimeDisplay::Analog)
                subject.pairedHands=subject.pairedHands&&changesPixels("timeA.hour")&&changesPixels("timeA.minute");
            if(auto issue=goal.missing(subject))return issue;
            preview.hits=controls;
            for(int y=0;y<region.h;++y)
                std::copy_n(sample.begin()+y*region.w,region.w,preview.pixels.begin()+(y+region.y)*W+region.x);
        }
        std::map<Id,Rect> excluded;
        auto rememberControls=[&](){
            for(const auto& hit:preview.hits)if(hit.target){
                auto r=clipTo(region,hit.rect);
                if(r.w&&r.h)excluded.emplace(hit.target,r);
            }
        };
        if(requireEffect&&!observedEffect)rememberControls();
        for(const auto& h:controls){
            if(!h.target||!budget)continue;
            const auto* n=preview.model.view.get(h.target);
            if(!n)return "control_unreachable";
            const bool sliderControl=n->type=="slider";
            const string target=n->eventTarget;
            std::vector<int> points;
            if(sliderControl)points={h.rect.x,h.rect.cx(),h.rect.x+h.rect.w-1};
            else points={h.rect.cx()};
            for(int x:points){
                if(!budget)break;
                if(preview.hit(x,h.rect.cy()).target!=h.target)break; // Hidden by an earlier trial.
                --budget;
                const double before=preview.model.localValue(target);
                capture(sample);
                if(sliderControl)preview.previewSlider(h.target,x);
                if(!preview.activate(h.target))return "event_failed";
                if(auto error=render();!error.empty())return error;
                if(requireEffect&&!observedEffect)rememberControls();
                if(before==preview.model.localValue(target))continue; // e.g. reset at initial value
                if(!requireEffect){
                    if(!differs(sample))return "no_visual_feedback";
                }else if(!observedEffect){
                    // Mask all tested controls, including those that appeared
                    // or disappeared. A thumb or its own readout is not evidence
                    // that the accompanying diagram or output responded.
                    for(const auto& [id,r]:excluded)for(int y=r.y;y<r.y+r.h;++y){
                        auto dst=sample.begin()+(y-region.y)*region.w+(r.x-region.x);
                        std::copy_n(preview.pixels.begin()+y*W+r.x,r.w,dst);
                    }
                    observedEffect=differs(sample);
                }
            }
        }
        if(!subjectVisible)return "missing_subject";
    }
    // Restore the unmodified candidate after exercising controls. A displaced
    // neighbour must remain legible and reachable at its final pixel phase,
    // but can never supply an effect or subject for the requested content.
    preview.model.runtime=candidate;
    preview.model.view=candidate.inspect();
    for(const auto& n:preview.model.view.root.children){
        const auto* old=model.view.get(n.id);
        if(!old||!n.visible||(old->bounds.x==n.bounds.x&&old->bounds.y==n.bounds.y)||
           std::find(changedRoots.begin(),changedRoots.end(),n.id)!=changedRoots.end())continue;
        state.labels.clear();
        state.textInk.assign(preview.pixels.size(),0);
        preview.hits.clear();
        preview.pixels=background;
        preview.element(n,n.id);
        if(auto error=state.verify(preview,true);!error.empty())return error;
    }
    return requireEffect&&!observedEffect?"missing_effect":"";
}
} // namespace demo
