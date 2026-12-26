#pragma once

#include "controls.hpp"
#include "native_instance.hpp"

namespace orbit {

class Browser {
public:
    Browser();
    void install(char mode,const Controls&,bool publicWeb);
    bool configure(char mode, const std::string& json, std::string& error, bool publicWeb=false);
    void bindExternal(const Controls& plan, const Layout& projected);
    void drawExternal(canvas::Raster& r, canvas::Rect bounds);
    // Separate from binding. Called only for a fresh, approved navigation intent.
    void navigatePublic(const std::string& url);
    // Clear a closed session without replacing its control bindings.
    void reset();
    // Only the user's explicit submit from a new, empty session.
    bool userVisit(const std::string& url);
    auto visibility()const{return ui_.visibility();}
    bool ready() const { return mode_ != 0; }
    bool idleStart() const { return fresh_ && ui_.view.focus.empty() && !hasFrame(); }
    canvas::Rect pageRect() const { return ui_.bounds(portId(Part::Page)); }
    bool hasFrame() const { return ui_.hasFrame(portId(Part::Page)); }
    std::string headerNotice() const;
    void resize(int width, int height);
    // Input is in local surface coordinates. Drawing may use a screen offset.
    // Always deliver the event. The result indicates local visual changes.
    bool input(const Input&);
    void state(const State&);
    void frame(const uint32_t* pixels, int width, int height);
    void draw(canvas::Raster&, canvas::Rect bounds);

    std::function<void(const Input&)> pageInput;
    std::function<void(int, int)> pageSize;
    std::function<void(const std::string& action, const std::string& url)> command;

private:
    static constexpr const char* home = "http://127.0.0.1:8777/";
    static constexpr const char* webHome = "https://www.kernel.org/";
    static constexpr int addressLimit = 2048;
    char mode_ = 0;
    bool publicWeb_ = false;
    canvas::native::Instance ui_;
    canvas::native::Editor& editor(){return ui_.view.editors[portId(Part::Address)];}
    State state_;
    std::string editError_;
    bool stopRequested_=false;
    bool fresh_=true;
    canvas::native::Flags flags()const;
    void refresh();
    void activate(Part part);
    void replaceDraft(const std::string& value);
    void submit(const std::string& url);
    void restoreAddress();
};

} // namespace orbit
