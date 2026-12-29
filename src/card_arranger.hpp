#pragma once
#include "arrange_types.hpp"
#include <cmath>
#include <bitset>
#include <numeric>

namespace canvas::arrange {
namespace detail {
// Work in whole cells. Each split subtracts the occupied tile plus one
// empty cell on each edge. Overlapping free rectangles are intentional.
inline Box cells(Box b){return {b.x/gap,b.y/gap,b.w/gap,b.h/gap};}
inline Box units(Box b){return {b.x*gap,b.y*gap,b.w*gap,b.h*gap};}
inline Box axes(Box b,bool rotate){return rotate?Box{b.y,b.x,b.h,b.w}:b;}
inline int area(Box b){return b.w*b.h;}
inline void carve(vector<Box>& free,Box used){
    vector<Box> next;
    auto insert=[&](Box b){
        if(b.w<1||b.h<1)return;
        for(auto r:next)if(inside(r,b))return;
        next.erase(std::remove_if(next.begin(),next.end(),[&](Box r){return inside(b,r);}),next.end());
        next.push_back(b);
    };
    for(auto r:free){
        if(apart(r,used,1)){insert(r);continue;}
        const int x=used.x+used.w+1,y=used.y+used.h+1;
        insert({r.x,r.y,used.x-1-r.x,r.h});
        insert({x,r.y,r.x+r.w-x,r.h});
        insert({r.x,r.y,r.w,used.y-1-r.y});
        insert({r.x,y,r.w,r.y+r.h-y});
    }
    free.swap(next);
}

struct Range {int lo,normal,hi;};
struct Size {Range w,h;};
inline Size axes(Size b,bool rotate){return rotate?Size{b.h,b.w}:b;}
inline Range range(int now,int minimum,int maximum,int ideal,int limit,bool resize){
    if(!resize||!minimum)return {now,now,now};
    const int lo=workspace::up(minimum)/gap,hi=maximum?std::min(maximum/gap,limit):limit;
    if(lo>hi)return {lo,lo,hi};
    return {lo,std::clamp(ideal?ideal/gap:now,lo,hi),hi};
}

// Fair allocation above each minimum. Fill towards natural size first,
// then distribute surplus by the square root of preferred length. This
// limits the advantage of a formerly maximized window.
inline int split(const vector<Range>& limits,int span,vector<int>& lengths){
    lengths.clear();
    int left=span-int(limits.size())+1;
    for(auto r:limits){left-=r.lo;lengths.push_back(r.lo);}
    if(left<0)return -1;
    for(bool extra:{false,true})while(left){
        int choice=-1;
        double best=0;
        for(size_t i=0;i<limits.size();++i){
            auto r=limits[i];
            if(lengths[i]>=(extra?r.hi:r.normal))continue;
            const double value=extra?double(r.normal)/(lengths[i]*lengths[i]):
                                     double(r.normal)/lengths[i];
            if(value>best){choice=int(i);best=value;}
        }
        if(choice<0)break;
        ++lengths[choice];--left;
    }
    return left;
}

class Solver {
    Box desk;
    Options opt;
    vector<Box> original,trial,best,rooms;
    vector<Size> sizes;
    vector<int> moving;
    double bestScore=-1e20;
    int occupied=0;

    // Score complete placements only. Area, useful aspect ratios, aligned
    // edges, intentional whitespace and consistent reading order all matter.
    void score(double preference){
        int covered=0,links=0,aligned=0;
        double distortion=0,travel=0;
        Box bounds{desk.x+desk.w,desk.y+desk.h,0,0};
        int right=desk.x,bottom=desk.y;
        for(auto i:moving){
            const auto b=trial[i],old=original[i];
            const auto limits=sizes[i];
            if(!inside(desk,b)||b.w<limits.w.lo||b.h<limits.h.lo||
               b.w>limits.w.hi||b.h>limits.h.hi)return;
            covered+=area(b);
            bounds.x=std::min(bounds.x,b.x);bounds.y=std::min(bounds.y,b.y);
            right=std::max(right,b.x+b.w);bottom=std::max(bottom,b.y+b.h);
            const double sw=double(b.w)/limits.w.normal,sh=double(b.h)/limits.h.normal;
            distortion+=std::abs(std::log(sw/sh))+.50*std::max(0.,2.-sw-sh);
            travel+=std::abs(2*b.x+b.w-2*old.x-old.w)/double(desk.w)+
                    std::abs(2*b.y+b.h-2*old.y-old.h)/double(desk.h);
            for(size_t j=0;j<trial.size();++j)if(int(j)!=i){
                const auto r=trial[j];
                if(!apart(r,b,1))return;
                const bool across=(r.x+r.w+1==b.x||b.x+b.w+1==r.x)&&r.y<b.y+b.h&&b.y<r.y+r.h;
                const bool down=(r.y+r.h+1==b.y||b.y+b.h+1==r.y)&&r.x<b.x+b.w&&b.x<r.x+r.w;
                if(across||down)++links;
                if(across)aligned+=(r.y==b.y)+(r.y+r.h==b.y+b.h);
                if(down)aligned+=(r.x==b.x)+(r.x+r.w==b.x+b.w);
            }
        }
        bounds.w=right-bounds.x;bounds.h=bottom-bounds.y;
        const double n=moving.size();
        const double center=std::abs(bounds.x+right-2*desk.x-desk.w)/double(desk.w)+
                            std::abs(bounds.y+bottom-2*desk.y-desk.h)/double(desk.h);
        double value=preference+100.*covered/(area(desk)-occupied)+
            12.*covered/area(bounds)+(1.7*links+1.45*aligned-14.*distortion-1.4*travel)/n-
            6.*center-4.*std::abs(std::log(double(bounds.w)*desk.h/(bounds.h*desk.w)));
        if(opt.lead>=0){
            const bool vertical=opt.side==Side::Top||opt.side==Side::Bottom;
            const auto a=axes(desk,vertical),b=axes(trial[opt.lead],vertical);
            const bool end=opt.side==Side::Right||opt.side==Side::Bottom;
            int margin=end?a.x+a.w-b.x-b.w:b.x-a.x;
            value-=65.*margin/a.w;
            if(sizes[opt.lead].w.hi!=sizes[opt.lead].w.lo||sizes[opt.lead].h.hi!=sizes[opt.lead].h.lo)
                value-=std::abs(100.*b.w/a.w-opt.share)*.85+12.*(a.h-b.h)/a.h;
        }
        if(value>bestScore){bestScore=value;best=trial;}
    }

    // Shelves share a baseline and a common height where resizing is
    // allowed. Transposing the same algorithm gives columns.
    void shelves(Box room,const vector<int>& order,double bonus=0){
        const int n=int(order.size());
        if(!n){score(bonus);return;}
        for(bool column:{false,true}){
            const auto r=axes(room,column);
            for(int bands=1;bands<=n;++bands){
                vector<Range> heights(bands);
                for(int k=0;k<n;++k){
                    auto& a=heights[k*bands/n];
                    auto h=axes(sizes[order[k]],column).h;
                    a.lo=std::max(a.lo,h.lo);
                    a.normal=std::max(a.normal,h.normal);
                    a.hi=std::max(a.hi,h.hi);
                }
                vector<int> rows,lengths;
                const auto extra=split(heights,r.h,rows);
                if(extra<0)continue;
                int y=r.y+extra/2,k=0;
                bool ok=true;
                for(int j=0;j<bands;++j){
                    vector<Range> spans;
                    const int start=k;
                    while(k<n&&k*bands/n==j)spans.push_back(axes(sizes[order[k++]],column).w);
                    const int slack=split(spans,r.w,lengths);
                    if(slack<0){ok=false;break;}
                    int x=r.x+slack/2;
                    for(int p=start;p<k;++p){
                        const int i=order[p],h=std::min(rows[j],axes(sizes[i],column).h.hi);
                        trial[i]=axes(Box{x,y,lengths[p-start],h},column);
                        x+=lengths[p-start]+1;
                    }
                    y+=rows[j]+1;
                }
                if(!ok)continue;
                double value=bonus+2.;
                if(opt.style==Style::Columns||opt.style==Style::Rows){
                    const bool want=opt.style==Style::Columns;
                    // Explicit strips take precedence over area. A single
                    // shelf on the opposite axis is the same strip. When
                    // minima force wrapping, prefer the fewest turns.
                    if((want==column&&bands==n)||(want!=column&&bands==1))value+=180.;
                    else if(want==column)value+=34.*bands/n;
                    else value+=34./bands;
                }
                score(value);
            }
        }
    }

    // Try a primary pane on the requested edge and fit the other cards
    // into the remaining strip. Shrink that pane if a sibling needs space.
    void focus(Box room,const vector<int>& order){
        const int id=opt.lead;
        const bool vertical=opt.side==Side::Top||opt.side==Side::Bottom;
        const bool end=opt.side==Side::Right||opt.side==Side::Bottom;
        const auto r=axes(room,vertical);
        const auto s=axes(sizes[id],vertical);
        if(r.h<s.h.lo||r.w<s.w.lo)return;
        int high=std::min(s.w.hi,r.w);
        if(!order.empty()){
            int narrow=1;
            for(int i:order)narrow=std::max(narrow,axes(sizes[i],vertical).w.lo);
            high=std::min(high,r.w-1-narrow);
        }
        if(high<s.w.lo)return;
        int desired=std::clamp((r.w*opt.share+50)/100,s.w.lo,high);
        const int h=std::min(r.h,s.h.hi);
        int previous=-1;
        for(int width:{desired,(desired+s.w.lo)/2,s.w.lo}){
            if(width==previous)continue;
            previous=width;
            trial[id]=axes(Box{end?r.x+r.w-width:r.x,r.y+(r.h-h)/2,width,h},vertical);
            Box rest{end?r.x:r.x+width+1,r.y,r.w-width-1,r.h};
            shelves(axes(rest,vertical),order,24.);
        }
    }

    // A wide clear rectangle can have room for smaller cards along its
    // edges, e.g. between a pinned clock and the compact address bar.
    // Keep these cards at their preferred size, then tile the large
    // uninterrupted rectangle. Always compare with the unsplit solution.
    void pockets(Box room,const vector<int>& order){
        auto free=rooms;
        carve(free,room);
        if(free.empty())return;
        vector<int> rest=order;
        for(bool rigid:{true,false})for(int i:order){
            if(rest.size()==1&&opt.lead<0)break;
            const auto s=sizes[i];
            if(rigid!=(s.w.lo==s.w.hi&&s.h.lo==s.h.hi))continue;
            const int w=s.w.normal,h=s.h.normal;
            Box fit{};
            for(auto r:free)if(r.w>=w&&r.h>=h&&(!fit.w||area(r)<area(fit)))fit=r;
            if(!fit.w)continue;
            trial[i]={fit.x+(fit.w-w)/2,fit.y+(fit.h-h)/2,w,h};
            carve(free,trial[i]);
            rest.erase(std::find(rest.begin(),rest.end(),i));
        }
        if(rest.size()==order.size())return;
        if(opt.lead>=0)focus(room,rest);
        else shelves(room,rest);
    }

    // Let adjacent elastic tiles meet in the middle. Each edge moves by
    // one cell at a time. The hard separation check also covers obstacles.
    void grow(){
        for(int pass=0;pass<std::max(desk.w,desk.h);++pass){
            bool changed=false;
            for(int i:moving)for(int side=0;side<4;++side){
                auto b=trial[i];
                if(side<2){
                    if(b.w>=sizes[i].w.hi)continue;
                    b.x-=side;++b.w;
                }else{
                    if(b.h>=sizes[i].h.hi)continue;
                    b.y-=side-2;++b.h;
                }
                if(!inside(desk,b))continue;
                bool ok=true;
                for(size_t j=0;j<trial.size();++j)if(int(j)!=i&&!apart(b,trial[j],1)){ok=false;break;}
                if(ok){trial[i]=b;changed=true;}
            }
            if(!changed)break;
        }
    }

    // Maximal empty rectangles bridge the non-rectangular spaces around
    // pins and a compact address strip. Never publish a packed prefix.
    void pack(const vector<int>& order,int scale,int rank){
        auto free=rooms;
        for(auto i:order){
            auto s=sizes[i];
            auto dim=[&](Range a){return a.lo+((a.normal-a.lo)*scale+50)/100;};
            const int w=dim(s.w),h=dim(s.h);
            Box chosen{};
            int value=0;
            for(auto r:free){
                if(w>r.w||h>r.h)continue;
                int cost=rank==0?r.y*desk.w+r.x:
                         rank==1?area(r):
                         rank==2?std::min(r.w-w,r.h-h)*(desk.h+desk.w)+r.w+r.h:
                                 r.x*desk.h+r.y;
                if(!chosen.w||cost<value){
                    value=cost;chosen={r.x,r.y,w,h};
                    if(i==opt.lead){
                        if(opt.side==Side::Right)chosen.x+=r.w-w;
                        if(opt.side==Side::Bottom)chosen.y+=r.h-h;
                    }
                }
            }
            if(!chosen.w)return;
            trial[i]=chosen;
            carve(free,chosen);
        }
        score(0.);
        if(opt.resize){grow();score(0.);}
    }
    // Last resort for a tight board. A w by h card occupies (w+1) by
    // (h+1) cells including its right/bottom gutter. Pad the board once as
    // well, so a window flush with the far edge costs no additional space.
    // The first vacant cell must be the top-left of a remaining card or
    // stay empty. Try both, undoing only private scratch geometry. Bound
    // depth, cells and visits independently of the number of possible fits.
    void tightFit(int slack,bool natural){
        // Walk across the shorter edge first to prune impossible rows early.
        const bool vertical=desk.w>desk.h;
        const auto board=axes(desk,vertical);
        const int stride=board.w+1,total=stride*(board.h+1);
        auto width=[&](int i){return vertical?sizes[i].h:sizes[i].w;};
        auto height=[&](int i){return vertical?sizes[i].w:sizes[i].h;};
        if(moving.size()>24||total>16384)return;
        auto extent=[&](Range r){return 1+(natural?r.normal:r.lo);};
        auto cellArea=[&](int i){return extent(width(i))*extent(height(i));};
        if(natural){
            for(int i:moving)slack+=(sizes[i].w.lo+1)*(sizes[i].h.lo+1)-cellArea(i);
            if(slack<0)return;
        }
        vector<unsigned char> used(total);
        auto paint=[&](int pos,int w,int h,bool mark){
            for(int y=0;y<h;++y)std::fill_n(used.begin()+pos+stride*y,w,mark);
        };
        trial=original;
        auto order=moving;
        for(int i:order)trial[i]={};
        for(auto b:trial)if(b.w){
            auto r=axes(b,vertical);
            paint((r.y-board.y)*stride+r.x-board.x,r.w+1,r.h+1,true);
        }
        std::stable_sort(order.begin(),order.end(),[&](int i,int j){
            if(cellArea(i)!=cellArea(j))return cellArea(i)>cellArea(j);
            return extent(width(i))>extent(width(j));
        });
        int budget=6000;
        auto fill=[&](auto& self,int pos,int space,int left)->bool{
            if(!left)return true;
            for(;space>=0;++pos,--space){
                if(--budget<0)return false;
                while(pos<total&&used[pos])++pos;
                if(pos==total)return false;
                const int x=pos%stride,y=pos/stride;
                int run=1,rise=1;
                while(x+run<stride&&!used[pos+run])++run;
                while(pos+rise*stride<total&&!used[pos+rise*stride])++rise;
                // If every cell is needed, the first clear row and column
                // must both be fillable by the remaining tile dimensions.
                if(!space&&run<128&&rise<128){
                    std::bitset<128> widths(1),heights(1);
                    for(int i:order)if(!trial[i].w){
                        widths|=widths<<extent(width(i));
                        heights|=heights<<extent(height(i));
                    }
                    if(!widths[run]||!heights[rise])return false;
                }
                int lastW=0,lastH=0;
                for(int i:order){
                    if(trial[i].w)continue;
                    const int w=extent(width(i)),h=extent(height(i));
                    if(w>run||h>rise||(w==lastW&&h==lastH))continue;
                    lastW=w;lastH=h;
                    bool fits=true;
                    for(int r=1;r<h&&fits;++r){
                        auto start=used.begin()+pos+r*stride;
                        fits=std::find(start,start+w,1)==start+w;
                    }
                    if(!fits)continue;
                    trial[i]=axes(Box{board.x+x,board.y+y,w-1,h-1},vertical);
                    paint(pos,w,h,true);
                    if(self(self,pos+w,space,left-1))return true;
                    paint(pos,w,h,false);
                    trial[i]={};
                    if(budget<0)return false;
                }
            }
            return false;
        };
        if(fill(fill,0,slack,int(order.size()))){
            score(0.);
            if(opt.resize){grow();score(0.);}
        }
    }
public:
    Plan run(Box areaVU,const vector<Tile>& input,Options options){
        auto fail=[](const char* error){Plan plan;plan.error=error;return plan;};
        opt=options;
        if(!workspace::aligned(areaVU)||areaVU.w<gap||areaVU.h<gap)return fail("invalid_workspace");
        desk=cells(areaVU);
        rooms={desk};
        if(opt.lead<-1||opt.lead>=int(input.size())||(opt.lead>=0&&input[opt.lead].locked)||
           opt.share<35||opt.share>75)return fail("invalid_focus");
        if(opt.style!=Style::Focus)opt.lead=-1;
        int minimum=0,slack=(desk.w+1)*(desk.h+1);
        bool elastic=false;
        for(size_t i=0;i<input.size();++i){
            const auto& t=input[i];
            if(!inside(areaVU,t.box)||!workspace::aligned(t.box))return fail("invalid_frame");
            auto b=cells(t.box);
            original.push_back(b);
            auto w=range(b.w,t.minW,t.maxW,t.natural.w,desk.w,opt.resize);
            auto h=range(b.h,t.minH,t.maxH,t.natural.h,desk.h,opt.resize);
            sizes.push_back({w,h});
            if(t.locked){
                for(size_t j=0;j<i;++j)if(input[j].locked&&!apart(input[j].box,t.box))
                    return fail("locked_overlap");
                occupied+=area(b);
                slack-=(b.w+1)*(b.h+1);
                carve(rooms,b);
            }else{
                if(w.lo>w.hi||h.lo>h.hi)return fail("no_space");
                moving.push_back(int(i));
                minimum+=w.lo*h.lo;
                slack-=(w.lo+1)*(h.lo+1);
                elastic|=w.hi>w.lo||h.hi>h.lo;
            }
        }
        if(moving.empty())return fail("nothing_to_arrange");
        if(slack<0)return fail("no_space");
        opt.resize=elastic;
        trial=original;
        std::stable_sort(moving.begin(),moving.end(),[&](int i,int j){
            const auto a=original[i],b=original[j];
            return a.y==b.y?a.x<b.x:a.y<b.y;
        });
        if(opt.style==Style::Focus&&opt.lead<0)
            opt.lead=*std::max_element(moving.begin(),moving.end(),
                [&](int i,int j){return area(original[i])<area(original[j]);});
        auto reading=moving;
        if(opt.lead>=0)reading.erase(std::find(reading.begin(),reading.end(),opt.lead));
        auto descending=reading;
        std::stable_sort(descending.begin(),descending.end(),[&](int i,int j){
            return area(original[i])>area(original[j]);
        });
        auto roomList=rooms;
        std::stable_sort(roomList.begin(),roomList.end(),[](Box a,Box b){return area(a)>area(b);});
        for(size_t r=0;r<std::min<size_t>(roomList.size(),8);++r){
            const auto room=roomList[r];
            const bool tryPockets=occupied&&moving.size()>1&&area(room)*3>=area(desk)-occupied&&
                (opt.style==Style::Balanced||opt.style==Style::Focus);
            if(!tryPockets&&area(room)<minimum)break;
            for(const auto* order:{&reading,&descending}){
                if(order==&descending&&reading==descending)break;
                if(tryPockets)pockets(room,*order);
                if(area(room)<minimum)continue;
                if(opt.lead>=0)focus(room,*order);
                else shelves(room,*order);
            }
        }

        vector<vector<int>> orders;
        auto add=[&](vector<int> list){
            if(opt.lead>=0)list.insert(list.begin(),opt.lead);
            if(std::find(orders.begin(),orders.end(),list)==orders.end())orders.push_back(std::move(list));
        };
        add(reading);add(descending);
        for(bool column:{false,true}){
            auto list=reading;
            std::stable_sort(list.begin(),list.end(),[&](int i,int j){
                const auto a=axes(sizes[i],column),b=axes(sizes[j],column);
                return a.h.lo!=b.h.lo?a.h.lo>b.h.lo:a.w.lo>b.w.lo;
            });
            add(std::move(list));
        }
        for(auto& list:orders)for(int scale:{100,60,0}){
            if(!elastic&&scale<100)break;
            for(int rank=0;rank<4;++rank)pack(list,scale,rank);
        }
        if(best.empty()){trial=original;score(0.);}
        if(best.empty()&&elastic)tightFit(slack,true);
        if(best.empty())tightFit(slack,false);
        if(best.empty())return fail("no_space");
        Plan result;
        for(size_t i=0;i<input.size();++i){
            auto b=units(best[i]),old=input[i].box;
            if(!inside(areaVU,b)||!workspace::aligned(b)||(input[i].locked&&!equal(b,old)))
                return fail("invalid_frame");
            for(const auto& previous:result.boxes)if(!apart(previous,b))return fail("no_space");
            result.boxes.push_back(b);
            if(!input[i].locked)++result.free;
            result.moved+=b.x!=old.x||b.y!=old.y;
            result.resized+=b.w!=old.w||b.h!=old.h;
        }
        return result;
    }
};
} // namespace detail

inline Plan solve(Box area,const vector<Tile>& input,Options options={}){
    return detail::Solver{}.run(area,input,options);
}
} // namespace canvas::arrange
