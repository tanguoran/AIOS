#pragma once
#include "api.hpp"
#include "raster.hpp"
#include "protocol.hpp"

namespace orbit {
bool bridgeTick();
bool bridgeReady();
bool bridgeDiscover();
int bridgeFd();
void bridgePresented();
void bridgeVisibility(bool visible);
bool bridgeInput(const Input&);
void bridgeSize(int width, int height, double scale);
cp::Box bridgeWindow();
const std::vector<cp::Box>& bridgeWidgets();
void bridgeDrawWidgets(canvas::Raster&,canvas::Rect);
bool bridgeDraw(canvas::Raster&, canvas::Rect);
std::string bridgeStatus();
std::string bridgeDomain();
std::string bridgeHeaderNotice();
std::string prepareOrbit(std::string& user);
void discardOrbit();
std::string bindingContract(const std::string& user);
std::string installBinding(const std::string& json, bool& navigated);
}
