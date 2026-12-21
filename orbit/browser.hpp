#pragma once

#include "controls.hpp"

namespace orbit {

class Browser {
public:
    Browser() = default;
    bool configure(char mode, const std::string& json, std::string& error, bool publicWeb=false);
    void bindExternal(const Controls& plan, const Layout& projected);
    void drawExternal(canvas::Raster& r, canvas::Rect bounds);
    // Separate from binding. Called only for a fresh, approved navigation intent.
    void navigatePublic(const std::string& url);
    bool ready() const { return mode_ != 0; }
    canvas::Rect pageRect() const { return layout_[Part::Page]; }
    bool hasFrame() const { return !image_.empty(); }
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
    int width_ = 0, height_ = 0;
    Controls plan_;
    Layout layout_;
    State state_;
    std::vector<uint32_t> image_;
    Part focused_ = Part::None, held_ = Part::None, hover_ = Part::None;
    bool pageFocused_ = false;
    enum KeyOwner : unsigned char { Free, Local, Page };
    std::array<KeyOwner, 768> keys_{};
    std::string draft_, editError_;
    size_t caret_ = 0, anchor_ = 0;
    uint64_t revision_ = 1, submitted_ = 0;
    bool edited_ = false, dragging_ = false, stopRequested_ = false;
    // Last drawn glyph boundaries, relative to the browser origin.
    std::vector<int> stops_;
    int anchorX_ = 0;
    void arrange();
    void focus(Part target);
    void cancel(bool relayout=false);
    void sendPage(Input input);
    void activate(Part part);
    void key(const Input& input);
    void edit(const Input& input);
    void replaceDraft(const std::string& value);
    void submit(const std::string& url);
    void restoreAddress();
    bool enabled(Part part) const;
    bool startVisible() const;
    Part hit(int x, int y) const;
    size_t indexAt(int x) const;
    void paintAddress(canvas::Raster&, canvas::Rect rect, int origin);
    void paintPage(canvas::Raster&, canvas::Rect bounds);
    void paintBar(canvas::Raster&, canvas::Rect bounds);
};

} // namespace orbit
