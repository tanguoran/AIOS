#pragma once
#include "native_binding.hpp"
#include "native_input.hpp"
#include "native_paint.hpp"

namespace canvas::native {
// A live Canvas instance owns the hit map, gesture state and surface buffers.
// Providers publish state and receive callbacks. A plan contains no pixels,
// drafts, file descriptors, activation tokens or executable code.
class Instance {
    std::map<Id,std::vector<uint32_t>> images_;
    std::vector<Item> fixed_;
    Plan plan_;
    const Catalog* catalog_=nullptr;
    int width_=0,height_=0;
    Flags flags_;

    bool current()const{return !catalog_||plan_.validFor(*catalog_);}
    void release(){
        catalog_=nullptr;
        interaction.cancel(view);
        view={};
        images_.clear();
        fixed_.clear();
        flags_.clear();
        plan_={};
    }
    bool check(){
        if(current())return true;
        release();
        return false;
    }
    // An invisible conditional slot is still bound. A removed input must
    // lose its draft even if a later plan reuses the exact same identifier.
    bool boundEditor(const Id& id)const{
        if(!catalog_){
            const auto* item=view.find(id);
            return item&&item->role==Role::Input;
        }
        for(const auto& layer:plan_.layers){
            if(layer.item.id==id&&layer.item.role==Role::Input)return true;
            for(const auto& slot:layer.slots)if(slot.id==id){
                const auto* port=catalog_->port(id);
                return port&&port->item.role==Role::Input;
            }
        }
        return false;
    }
    void update(bool replace){
        auto items=catalog_?plan_.project(*catalog_,width_,height_,flags_):fixed_;
        if(replace)interaction.cancel(view,true);
        else {
            // A conditional slot may disappear or change ownership on state
            // updates. Never retarget an in-flight click to its replacement.
            const auto survives=[&](const Id& id){
                if(id.empty())return true;
                return std::any_of(items.begin(),items.end(),[&](const Item& i){return i.id==id;});
            };
            if(!survives(view.held)||!survives(view.focus))interaction.cancel(view,true);
            if(!survives(view.hover))view.hover.clear();
        }
        if(!view.focus.empty()&&std::none_of(items.begin(),items.end(),
            [&](const Item& item){return item.id==view.focus;}))interaction.focus(view,{});
        view.items=std::move(items);
        if(replace)for(auto it=view.editors.begin();it!=view.editors.end();){
            if(boundEditor(it->first))++it;
            else it=view.editors.erase(it);
        }
        std::vector<Id> changed;
        for(auto& item:view.items){
            if(item.role==Role::Input)view.editors.try_emplace(item.id);
            if(item.role!=Role::Surface)continue;
            auto& frame=view.surfaces[item.id];
            if(frame.width==item.box.w&&frame.height==item.box.h)continue;
            images_.erase(item.id);
            frame.pixels=nullptr;
            frame.width=item.box.w;
            frame.height=item.box.h;
            if(resized)changed.push_back(item.id);
        }
        for(auto it=view.surfaces.begin();it!=view.surfaces.end();){
            auto* item=view.find(it->first);
            if(item&&item->role==Role::Surface){++it;continue;}
            images_.erase(it->first);
            it=view.surfaces.erase(it);
        }
        // Finish unbinding before invoking host code that can inspect or
        // replace the view. No projected-item references span a callback.
        for(const auto& id:changed){
            const auto box=bounds(id);
            if(resized&&box.w&&box.h)resized(id,box.w,box.h);
        }
    }
public:
    View view;
    Interaction interaction;
    std::function<void(const Id&,int,int)> resized;
    Instance()=default;
    Instance(const Instance&)=delete;
    Instance& operator=(const Instance&)=delete;
    // The catalog outlives this binding. A rejected replacement leaves a
    // still-authorized view alone. A revoked binding is always torn down.
    bool install(const Catalog& catalog,const Plan& plan,const Flags& state){
        check();
        if(!plan.validFor(catalog))return false;
        if((catalog_&&catalog_!=&catalog)||!fixed_.empty())release();
        catalog_=&catalog;
        fixed_.clear();
        plan_=plan;
        view.background=plan.background;
        flags_=state;
        update(true);
        return true;
    }
    // The compositor can also host externally projected, signed rectangles.
    void installExternal(std::vector<Item> items){
        if(catalog_)release();
        fixed_=std::move(items);
        update(true);
    }
    void resize(int w,int h){
        check();
        if(width_==w&&height_==h)return;
        width_=std::clamp(w,0,4096);
        height_=std::clamp(h,0,4096);
        if(catalog_)update(true);
    }
    void observe(const Flags& flags){
        if(!check()||!catalog_||flags_==flags)return;
        flags_=flags;
        update(false);
    }
    // Publish only predicates explicitly requested in the public scene,
    // never private prefab slot conditions, draft contents or app state.
    std::map<Id,bool> visibility()const{
        std::map<Id,bool> result;
        if(catalog_&&current())for(const auto& layer:plan_.layers)
            if(!layer.when.empty())result[layer.when]=flags_.count(layer.when)!=0;
        return result;
    }
    bool hasFrame(const Id& id)const{
        if(!current())return false;
        auto it=view.surfaces.find(id);
        return it!=view.surfaces.end()&&it->second.pixels;
    }
    Rect bounds(const Id& id)const{
        if(!current())return {};
        auto it=view.find(id);
        return it?it->box:Rect{};
    }
    void frame(const Id& id,const uint32_t* pixels,int w,int h){
        if(!check())return;
        auto it=view.surfaces.find(id);
        if(it==view.surfaces.end())return;
        auto& f=it->second;
        if(!pixels){
            images_.erase(id);
            f.pixels=nullptr;
            if(view.focus==id||view.held==id)interaction.cancel(view,true);
            else{
                view.held.clear();
                view.hover.clear();
            }
        }else if(w==f.width&&h==f.height&&w>0&&h>0){
            auto& image=images_[id];
            image.assign(pixels,pixels+size_t(w)*h);
            f.pixels=image.data();
        }
    }
    bool input(const Input& event){return check()&&interaction.input(view,event);}
    void draw(Raster& r,Rect bounds,bool external=false){
        check();
        paint(r,bounds,view,external);
    }
};
} // namespace canvas::native
