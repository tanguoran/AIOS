#include "protocol_scenes.hpp"
#include <cassert>
#include <cstdio>

int main() {
    demo::Workbench s;
    assert(s.showClock());
    auto clock=s.view.find("clock")->id;
    assert(s.view.find("time")->bounds.w==32);
    assert(s.view.find("settings")->bounds.x==140);
    assert(s.view.find("alarm")->bounds.h==5);
    assert(s.compare(false));
    auto chart=s.selected.chart;
    assert(s.old.total()==22&&s.recent.total()==35&&s.forecast().total()==25);
    assert(s.select(0)&&s.selected.stage=="capture");
    assert(s.expand(true)&&s.view.find("evidence"));
    assert(s.expand(false)&&!s.view.find("evidence"));
    assert(s.selected.chart==chart);
    auto revision=s.view.revision;
    assert(s.setWait(0)&&s.forecast().total()==19);
    assert(s.setWait(99)&&s.forecast().total()==35&&s.recent.total()==35);
    assert(s.view.revision==revision);
    assert(s.move(clock,100,25)&&s.view.get(clock)->bounds.x==100);
    assert(s.pin(s.view.find("analysis")->id)&&s.clear());
    assert(!s.view.get(clock)&&s.view.get(chart)&&s.view.find("slider"));
    assert(!s.close("analysis"));
    assert(s.pin(s.view.find("analysis")->id)&&s.close("analysis"));
    assert(!s.compare(false)&&!s.expand(true));
    assert(s.compare(true)&&s.selected.chart!=chart);
    assert(s.toggleQuiet()&&!s.compare(false)&&!s.view.find("chart"));
    assert(s.reset()&&s.view.find("clock")&&s.view.find("chart"));
    assert(s.clear()&&s.view.root.children.empty());
    demo::Workbench local;
    for(auto question:{"preview latency","show chart","相机预览慢了","what if 5 ms"}){
        assert(local.askLocal(question,"15:03")=="Local mode. Connect AI for other questions.");
        assert(local.view.root.children.empty());
    }
    assert(local.askLocal("what time is it?", "15:03")=="JST 15:03"&&local.view.revision==0);
    local.askLocal("show me the timer", "15:03");
    local.askLocal("don't show clock", "15:03");
    local.askLocal("不要显示时钟", "15:03");
    assert(local.view.revision==0);
    assert(local.askLocal("show me the time", "15:03")=="Clock shown. JST 15:03");
    assert(local.view.find("clock")&&local.view.revision==1);
    assert(local.askLocal("请显示一下当前时间。", "15:04")=="Clock shown. JST 15:04");
    assert(local.view.revision==1&&local.clear()&&local.toggleQuiet());
    assert(local.askLocal("show me the time", "15:05")=="JST 15:05"&&!local.view.find("clock"));
    demo::Workbench q;
    assert(q.ask("东京现在几点","15:03")=="JST 15:03"&&q.view.revision==0);
    assert(q.ask("右上角放一个时钟","").find("Clock shown")==0&&q.view.find("clock"));
    assert(q.ask("为什么新版预览慢了","").find("Compare.")==0&&q.view.find("chart"));
    assert(q.ask("展开这里","").find("display_wait")!=std::string::npos&&q.view.find("evidence"));
    assert(q.ask("如果等待只有 2 ms","").find("21 ms")!=std::string::npos&&q.simulatedWait==2);
    q.ask("只讲不画","");
    assert(!q.view.find("chart")&&q.ask("preview latency","").find("Text.")==0);
    assert(q.ask("show chart","").find("Chart shown")==0);
    std::puts("PASS clock composition, comparison, preview, drag, pin, clear, suppression");
}
