#pragma once
#include "api.hpp"
#include <nlohmann/json.hpp>
#include "raster.hpp"
#include "protocol.hpp"

namespace orbit {
bool bridgeTick();
bool takeWindowRequest();
bool bridgeReady();
bool bridgeIdleStart();
bool bridgeDiscover();
int bridgeFd();
void bridgePresented();
void bridgeVisibility(bool visible);
bool bridgeInput(const Input&);
void bridgeSize(int width, int height, double scale, int screenWidth, int screenHeight);
void bridgeClose();
bool bridgeConnected();
bool bridgeCanVisit();
bool bridgePrepareVisit();
bool bridgeVisit(const std::string& address);
bool bridgeFit(bool full);
cp::Box bridgeWindow();
const std::vector<cp::Box>& bridgeWidgets();
void bridgeDrawWidgets(canvas::Raster&,canvas::Rect);
bool bridgeDraw(canvas::Raster&, canvas::Rect);
std::string bridgeStatus();
std::string bridgeDomain();
std::string bridgeHeaderNotice();
std::string prepareOrbit(std::string& user,bool hasEmail=false);
void discardOrbit();
// Discovery is read-only. Only the action selected by the agent may start a plan.
std::string availableNavigation();
bool offerLayout();
std::string bindingContract(bool controlsOnly,const std::string& hostname={});
std::string installBinding(const std::string& json, bool& navigated, bool& canRepair);
std::string installLayout(const std::string& args,nlohmann::json& diagnostic);
bool layoutPresented();
char layoutMode();
std::string layoutName();
std::string layoutOrder();
std::string layoutScene();
cp::Box layoutViewport();
bool retryableLayout(const std::string& error);
}
