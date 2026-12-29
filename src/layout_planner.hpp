#pragma once

// Pure VU planning. Neither a suggested slot nor a model argument grants
// permission to move a view. No graphic, text or business data is copied.
#include "ai_tools.hpp"
#include "workspace.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include <cmath>
#include <limits>
#include <tuple>

namespace ai::layout {
using cp::Box;
using cp::Id;
using cp::Shift;

using canvas::workspace::top;
using canvas::workspace::bottom;
using canvas::workspace::gridX;
constexpr int columns=canvas::workspace::width,step=canvas::workspace::gridStep;
constexpr int gap=2,distanceLimit=12;
constexpr int areaVU=columns*(bottom-top);
constexpr int maxWidth=columns*45/100,maxHeight=canvas::workspace::up((bottom-top)*60/100),maxFootprint=areaVU*22/100;

inline bool has(const std::vector<Id>& ids,Id id){
    return std::find(ids.begin(),ids.end(),id)!=ids.end();
}
inline bool same(Box a,Box b){
    return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h;
}
inline bool close(Box a,Box b,int margin=gap){
    return a.x<b.x+b.w+margin&&b.x<a.x+a.w+margin&&a.y<b.y+b.h+margin&&b.y<a.y+a.h+margin;
}
inline int distance(Box a,Box b){return std::abs(a.x-b.x)+std::abs(a.y-b.y);}
inline bool onGrid(Box b){return b.x>=gridX&&b.y>=top&&canvas::workspace::aligned(b);}

struct Placement {
    Box box{};
    std::vector<Shift> shifts;
    std::string direction;
    bool approval=false;
    int displacement=0;
    explicit operator bool() const {return box.w>0;}
};

struct Obstacle {
    Id id;
    Box box;
    bool automatic=false,preview=false;
};

struct Planner {
    const LayoutPolicy& policy;
    int right,end,capacity,used=0,free=0,nodes=0,marks=0;
    Box anchor{};
    std::vector<Obstacle> blocked;
    using Mask=std::vector<unsigned char>;

    explicit Planner(const demo::Workbench& s,const Assistance& a):policy(a.layout){
        const auto area=s.runtime.discover().area;
        right=std::max(0,area.w);
        end=std::max(top,area.h);
        // Bound storage for a malformed catalog, never silently shorten an
        // otherwise usable axis. Even the widest supported desktop is <64k VU².
        if(int64_t(right)*(end-top)>1024*1024){right=0;end=top;}
        Mask occupied(right*(end-top)),adaptive(occupied.size());
        auto cover=[&](Mask& mask,Box b){
            for(int y=std::max(top,b.y);y<std::min(end,b.y+b.h);++y)
                for(int x=std::max(0,b.x);x<std::min(right,b.x+b.w);++x)mask[(y-top)*right+x]=1;
        };
        auto total=[](const Mask& mask){
            return int(std::count(mask.begin(),mask.end(),1));
        };
        for(auto b:policy.exclusions)if(b.w>0&&b.h>0){
            blocked.push_back({0,b});
            cover(occupied,b);
        }
        free=right*(end-top);
        capacity=(free-total(occupied))/(policy.direct?2:3);
        for(const auto& n:s.view.root.children){
            const bool mine=has(s.aiRoots,n.id);
            auto count=[&](auto&& self,const cp::Node& node)->void{
                if(mine&&!node.internal)++nodes;
                marks+=int(node.marks.size());
                for(const auto& child:node.children)self(self,child);
            };
            count(count,n);
            if(!n.visible)continue;
            auto b=n.bounds;
            cover(occupied,b);
            const bool automatic=mine&&has(s.adaptedRoots,n.id);
            if(automatic)cover(adaptive,b);
            if(n.id==policy.anchor)anchor=b;
            const bool allowed=automatic&&policy.direct&&!a.precise&&!s.runtime.manual(n.id)&&
                !n.pinned&&!has(policy.frozen,n.id)&&!a.created&&!a.reflowed&&
                std::none_of(policy.exclusions.begin(),policy.exclusions.end(),
                    [&](Box box){return close(b,box,0);});
            blocked.push_back({n.id,b,allowed&&has(policy.movable,n.id),
                              allowed&&has(policy.previewable,n.id)&&a.history&&
                              a.history->declinedTurn!=s.turn});
        }
        used=total(adaptive);
        free-=total(occupied);
    }

    int remaining()const{return std::max(0,capacity-used);}
    // A successful stationary placement becomes an immovable obstacle for
    // the remaining roots of this private trial. The scene stays untouched.
    void reserve(Box b){
        blocked.push_back({0,b});
        used+=b.w*b.h;
        free-=b.w*b.h;
    }
    bool inside(Box b)const{return b.x>=0&&b.y>=top&&b.x+b.w<=right&&b.y+b.h<=end;}
    bool legalSize(Box b)const{
        return b.w>=8&&b.h>=4&&b.w<=maxWidth&&b.h<=maxHeight&&b.w*b.h<=maxFootprint;
    }

    static const char* direction(Box b,Box ref){
        if(!ref.w)return "free";
        if(b.y+b.h<=ref.y)return "above";
        if(b.y>=ref.y+ref.h)return "below";
        return b.x<ref.x?"left":"right";
    }

    // Rank only feasible candidates. Include an alignment tie break against
    // the other views, then stable reading order. An unrelated view cannot
    // win by moving a neighbour just to improve its margins.
    Placement find(int w,int h,const std::string& preferred={},bool allowShift=true)const{
        if(!legalSize({0,0,w,h}))return {};
        w=canvas::workspace::up(w);h=canvas::workspace::up(h);
        if(!legalSize({0,0,w,h})||w*h>remaining())return {};
        Placement best;
        using Rank=std::array<int,13>;
        Rank rank;
        rank.fill(std::numeric_limits<int>::max());
        auto consider=[&](Box b,const Obstacle* first,Box to,const Obstacle* second,Box other){
            const int count=first?(second?2:1):0;
            const int delta=first?distance(first->box,to)+(second?distance(second->box,other):0):0;
            const bool permission=first&&(!first->automatic||delta>distanceLimit||second);
            if(permission&&(!first->preview||(second&&!second->preview)))return;
            if(best&&std::tie(permission,count,delta)>std::tie(best.approval,rank[1],best.displacement))return;
            const Box ref=first&&first->id==policy.anchor?to:
                          second&&second->id==policy.anchor?other:anchor;
            const auto dir=direction(b,ref);
            const int dx=std::max({0,ref.x-b.x-w,b.x-ref.x-ref.w});
            const int dy=std::max({0,ref.y-b.y-h,b.y-ref.y-ref.h});
            const int horizontal=std::abs(2*b.x+w-2*ref.x-ref.w);
            const int vertical=std::abs(2*b.y+h-2*ref.y-ref.h);
            int neighbor=0,alignment=0,directionCost=0,otherGap=0,alignments=0;
            if(ref.w){
                neighbor=std::max(0,dx+dy-4)+(dx&&dy?4:0);
                alignment=dx?vertical:horizontal;
                if(policy.relation=="compare"){
                    directionCost=dy?1:0;
                    alignment=std::abs(b.y-ref.y);
                }else if(policy.relation=="steps"){
                    directionCost=b.y>=ref.y+ref.h?0:b.x>=ref.x+ref.w?1:2;
                    alignment=dy?std::abs(b.x-ref.x):std::abs(b.y-ref.y);
                }
            }
            for(const auto& n:blocked){
                if(n.id==policy.anchor||!n.id)continue;
                const auto r=&n==first?to:&n==second?other:n.box;
                if(close(b,r,6))++otherGap;
                if(b.x==r.x||b.y==r.y||b.x+w==r.x+r.w||b.y+h==r.y+r.h)
                    alignments+=right+end-distance(b,r);
            }
            const int cx=2*b.x+w-right,cy=2*b.y+h-end-top;
            const int edge=std::min({b.x-gridX,b.y-top,right-b.x-w,end-b.y-h});
            // Prefer an unobscured spot without reserving a permanent
            // region when a floating system panel fills the workspace.
            auto occluded=[&](Box box){
                return canvas::workspace::underControls(box,right,end)||
                    (policy.floatingPanel.w&&canvas::workspace::intersects(box,policy.floatingPanel));
            };
            const int covered=occluded(b)+(first&&occluded(to))+(second&&occluded(other));
            Rank value{permission,count,delta,!preferred.empty()&&preferred!=dir,covered,neighbor,
                       directionCost,alignment,otherGap,-alignments,ref.w?edge:cx*cx+cy*cy,b.y,b.x};
            if(value>=rank)return;
            rank=value;
            best={b,{},dir,permission,delta};
            if(first)best.shifts.push_back({first->id,first->box,to});
            if(second)best.shifts.push_back({second->id,second->box,other});
        };
        // Most placements need no movement. Never enumerate alternatives
        // with releases until every stationary grid point has been checked.
        auto grid=[&](auto fn){
            for(int y=top;y+h<=end;y+=step)for(int x=gridX;x+w<=right;x+=step)fn(Box{x,y,w,h});
        };
        grid([&](Box b){
            for(const auto& n:blocked)if(close(b,n.box))return;
            consider(b,nullptr,{},nullptr,{});
        });
        if(best||!allowShift||!policy.direct)return best;
        // Precompute free destinations once per blocker. Only a confirmed
        // proposal may go beyond 12 VU or move a second root.
        std::map<Id,std::vector<Box>> destinations;
        for(const auto& n:blocked)if(n.automatic||n.preview){
            auto& options=destinations[n.id];
            for(int y=top;y+n.box.h<=end;y+=step)for(int x=gridX;x+n.box.w<=right;x+=step){
                const Box to{x,y,n.box.w,n.box.h};
                const int delta=distance(n.box,to);
                if(!delta||(!n.preview&&delta>distanceLimit))continue;
                if(std::none_of(blocked.begin(),blocked.end(),[&](const auto& o){
                    return o.id!=n.id&&close(o.box,to);
                }))options.push_back(to);
            }
            std::stable_sort(options.begin(),options.end(),[&](Box a,Box b){
                return distance(a,n.box)<distance(b,n.box);
            });
        }
        if(destinations.empty())return {};
        grid([&](Box b){
            const Obstacle* one=nullptr;
            const Obstacle* two=nullptr;
            for(const auto& n:blocked)if(close(b,n.box)){
                if(!destinations.count(n.id)||two)return;
                if(!one)one=&n;
                else if(n.preview&&one->preview)two=&n;
                else return;
            }
            if(!one)return;
            for(auto to:destinations.at(one->id)){
                if(two&&distance(one->box,to)>distanceLimit)break;
                if(close(to,b))continue;
                if(!two){consider(b,one,to,nullptr,{});continue;}
                for(auto next:destinations.at(two->id)){
                    if(distance(two->box,next)>distanceLimit)break;
                    if(!close(next,b)&&!close(next,to))consider(b,one,to,two,next);
                }
            }
        });
        return best;
    }

    // Maximum stationary height for each outer width, on the placement grid.
    // Keep this private geometry independent of the slots shared with a model.
    using Heights=std::array<int,maxWidth+1>;
    Heights stationaryHeights()const{
        const int budget=std::min(maxFootprint,remaining());
        std::array<int,maxWidth+1> height{};
        for(int y=top;y+4<=end;y+=step)for(int x=gridX;x+8<=right;x+=step){
            std::array<int,maxWidth+1> limit{};
            limit.fill(std::min(maxHeight,end-y));
            for(const auto& n:blocked){
                auto b=n.box;
                if(b.x+b.w+gap<=x||b.y+b.h+gap<=y)continue;
                const int width=std::max(8,b.x-gap-x+1);
                if(width<=maxWidth)limit[width]=std::min(limit[width],b.y-gap-y);
            }
            int h=maxHeight;
            for(int w=8;w<=maxWidth&&x+w<=right;++w){
                h=std::min({h,limit[w],budget/w});
                if(h<4)break;
                if(w%step==0)height[w]=std::max(height[w],canvas::workspace::down(h));
            }
        }
        return height;
    }

    // A single witnessed envelope. Independent maxima for width and height
    // could describe a rectangle that doesn't exist on the board.
    Box stationarySlot()const{
        Box best{};
        if(nodes>=24)return best;
        const auto heights=stationaryHeights();
        for(int w=8;w<=maxWidth;++w){
            const int h=heights[w];
            if(w*h>best.w*best.h)best={0,0,w,h};
        }
        return best;
    }

    // The first measurement may itself be over budget. Use it as a hint,
    // never as permission to bypass the size and placement checks on retry.
    static int narrowerWidth(const Heights& heights,int original,int previous,int measuredHeight){
        if(previous<=8||measuredHeight<4)return 0;
        const int wanted=std::min(measuredHeight,maxHeight);
        // Use the initial width for the floor even after several wraps.
        for(int w=std::min(previous-1,maxWidth);w>=8&&w*2>=original;--w)
            if(heights[w]>=wanted)return w;
        return 0;
    }

    std::vector<Placement> options()const{
        std::vector<Placement> result;
        if(remaining()<32||nodes>=24)return result;
        const auto height=stationaryHeights();
        auto add=[&](Placement p){
            if(!p||result.size()>=3)return;
            for(const auto& other:result)
                if(other.box.w==p.box.w&&other.box.h==p.box.h)return;
            result.push_back(std::move(p));
        };
        // 42 x 24 is offered only if that exact rectangle has a witness.
        auto standard=find(42,24);
        if(standard&&standard.shifts.empty())add(standard);
        for(auto [w0,h0]:{std::pair{5,4},std::pair{2,1},std::pair{3,4}}){
            int score=0,width=0,h=0;
            for(int w=8;w<=maxWidth;++w){
                const int v=canvas::workspace::down(std::min(height[w],(w*h0+w0-1)/w0));
                if(v<4)continue;
                const int value=w*v-std::abs(w*h0-v*w0)*6;
                if(value>score){score=value;width=w;h=v;}
            }
            if(width)add(find(width,h,{},false));
            if(w0==5&&standard)add(standard);
        }
        if(result.empty())for(int w=maxWidth;w>=8;--w)if(height[w]){
            add(find(w,height[w],{},false));break;
        }
        return result;
    }
};
} // namespace ai::layout
