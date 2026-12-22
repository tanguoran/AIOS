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
    // The compatibility planner can classify an explicit display request,
    // but this hint alone never creates a clock or produces an answer.
    for(auto text:{"show me the timer","don't show clock","不要显示时钟","what time is it?"})
        assert(!demo::requestsClock(text));
    assert(demo::requestsClock("show me the time"));
    assert(demo::requestsClock("请显示一下当前时间。"));
    demo::Workbench lab;
    assert(lab.showClock()&&lab.showClock()&&lab.view.revision==1);
    assert(lab.compare(false)&&lab.selected.stage=="display_wait");
    assert(lab.expand(true)&&lab.view.find("evidence"));
    assert(lab.setWait(2)&&lab.forecast().total()==21&&lab.recent.total()==35);
    assert(lab.toggleQuiet()&&!lab.view.find("chart")&&!lab.compare(false));
    assert(lab.toggleQuiet()&&lab.compare(true)&&lab.view.find("chart"));
    assert(lab.close("clock")&&!lab.view.find("clock")&&lab.view.find("chart"));
    std::puts("PASS clock composition, comparison, preview, drag, pin, clear, suppression");
}
