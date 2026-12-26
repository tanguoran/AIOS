#include "mcp_tools.hpp"
#include "mcp.hpp"
#include <cassert>
#include <cstdio>

using Json=nlohmann::json;
using orbit::McpView;

int main(int argc,char** argv){
    const bool describe=argc==2&&std::string(argv[1])=="--describe";
    Json examples=Json::object();
    const auto args=Json::object();
    for(const auto mode:{'A','B'}){
        McpView view{mode,"reading",true,true,{110,67}};
        aios::mcp::Host host;
        const auto registered=host.add("app.orbit",view.tools(),[&](const std::string& name,const Json& input){
            const auto reply=view.call(name,input);
            return aios::mcp::result(reply,reply.at("status")!="ok");
        });
        assert(registered);
        const auto& tools=host.list();
        assert(tools.size()==2&&tools[0]["name"]=="orbit_status"&&tools[1]["name"]=="orbit_controls");
        for(const auto& tool:tools){
            const auto name=tool.at("name").get<std::string>();
            const auto& params=tool.at("inputSchema");
            assert(tool.at("annotations").at("readOnlyHint")==true);
            assert(params.at("type")=="object"&&params.at("properties")==args&&!params.at("additionalProperties"));
            assert(view.call(name,Json::array())["error"]=="invalid_arguments");
            const auto bad=host.call(name,Json{{"url","targetA"}});
            assert(bad.at("isError")==true&&bad.at("structuredContent").at("error")=="invalid_arguments");
        }
        assert(view.call("orbit_open",args)["error"]=="unknown_tool");
        const auto status=host.call("orbit_status",args).at("structuredContent");
        assert(status==Json({{"status","ok"},{"mode",std::string(1,mode)},{"bound",true},
                             {"controls_displayed",true},{"layout","reading"},
                             {"viewport_vu",{{"width",110},{"height",67}}}}));
        const auto controls=host.call("orbit_controls",args).at("structuredContent");
        assert(view.call("orbit_controls",args)==controls&&view.tools()==tools);
        assert(controls.at("prefabs").size()==orbit::catalog().prefabs.size());
        bool daily=false,compact=false,reading=false;
        for(const auto& prefab:controls.at("prefabs")){
            if(!prefab.at("full_view").get<bool>())continue;
            // An advertised standalone variant must compile in this mode.
            for(const auto& variant:prefab.at("variants")){
                Json scene={{"version",controls.at("version")},{"ref",prefab.at("ref")},{"variant",variant}};
                orbit::Controls result;
                std::string error;
                assert(orbit::compileControls(mode,scene.dump(),result,error));
                daily|=variant=="daily";compact|=variant=="compact";reading|=variant=="reading";
            }
        }
        assert(daily&&compact&&reading);
        const auto guide=view.layoutGuide(orbit::minimumViewport);
        assert(guide.size()<1500&&guide.find("app/orbit/NavigationBar@2.0.0")!=std::string::npos);
        for(const char* word:{"daily","compact","reading","width=110","height=67"})
            assert(guide.find(word)!=std::string::npos);
        assert((guide.find("tabA.")!=std::string::npos)==(mode=='A'));
        if(mode=='B')assert(!controls.contains("ports")&&controls.dump().find("tabA.")==std::string::npos);
        else {
            const auto schema=Json::parse(orbit::sceneParameters(mode),nullptr,false);
            assert(controls.at("ports")==schema.at("properties").at("nodes").at("items")
                   .at("properties").at("bind").at("enum"));
            assert(controls.dump().find("tabA.home")==std::string::npos);
            assert(controls.dump().find("tabA.start")==std::string::npos);
        }
        if(describe){
            examples["server"]="app.orbit";
            examples["tools"]=tools;
            examples["orbit_controls"][std::string(1,mode)]=controls;
        }
        // The catalog outlives an in-flight view. Expiry must win over the
        // cached route, even if a client already listed both tools.
        view={};
        const auto stale=host.call("orbit_status",args);
        assert(stale.at("isError")==true&&stale.at("structuredContent").at("error")=="stale");
    }
    for(char mode:{'W','C','S','X'}){
        const McpView view{mode,"reading",true,true,{110,67}};
        assert(view.tools().empty()&&view.call("orbit_status",args)["error"]=="stale");
        assert(view.layoutGuide(orbit::minimumViewport).empty());
    }
    const McpView hidden{'B',"none",false,false,{0,0}};
    assert(hidden.tools().empty()&&hidden.call("orbit_controls",args)["error"]=="stale");
    const McpView empty{'A',"none",false,false,{110,67}};
    const auto status=empty.call("orbit_status",args);
    assert(status["bound"]==false&&status["controls_displayed"]==false);
    if(describe)std::puts(examples.dump(2).c_str());
    else std::puts("PASS Orbit MCP A/B capabilities, prefab compilation, status projection and input isolation");
}
