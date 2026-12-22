#include "browser.hpp"
#include "site.hpp"

namespace orbit {
namespace {
// Stable Linux evdev input codes, also used by the macOS host tests.
enum Key {
    Escape = 1, Backspace = 14, Tab = 15, Enter = 28, R = 19, A = 30, L = 38,
    Space = 57, F5 = 63, F6 = 64, NumEnter = 96, Home = 102, Left = 105, Right = 106,
    End = 107, Delete = 111
};
enum Modifier { Shift = 1, Ctrl = 2, Alt = 4 };

char printable(int key, bool shift) {
    if (key >= 2 && key <= 13) return (shift ? "!@#$%^&*()_+" : "1234567890-=")[key-2];
    if (key >= 16 && key <= 27) return (shift ? "QWERTYUIOP{}" : "qwertyuiop[]")[key-16];
    if (key >= 30 && key <= 41) return (shift ? "ASDFGHJKL:\"~" : "asdfghjkl;'\x60")[key-30];
    if (key >= 43 && key <= 53) return (shift ? "|ZXCVBNM<>?" : "\\zxcvbnm,./")[key-43];
    if (key == Space) return ' ';
    return 0;
}

bool visibleAddress(const std::string& url) {
    return std::all_of(url.begin(), url.end(), [](unsigned char c) { return c > 32 && c < 127; });
}

// Never silently turn a rejected URL, local path or userinfo into a search.
// Only a user's explicit submit reaches this function. No key is sent as a
// suggestion, and the runtime independently checks each navigation.
const char* webDestinationIssue(std::string& text) {
    const auto start = text.find_first_not_of(' ');
    if (start == std::string::npos) return "invalid_url";
    text = text.substr(start, text.find_last_not_of(' ') - start + 1);
    if (text.find_first_of("@\\") != std::string::npos || text.front() == '/') return "invalid_url";

    auto lower = [](char c) { return char(c >= 'A' && c <= 'Z' ? c + ('a'-'A') : c); };
    std::string prefix = text.substr(0,8);
    std::transform(prefix.begin(),prefix.end(),prefix.begin(),lower);
    const bool https = prefix == "https://";
    const bool single = text.find(' ') == std::string::npos;
    const auto hostStart = https ? 8u : 0u;
    const auto end = text.find_first_of("/?# ",hostStart);
    auto host = text.substr(hostStart,end-hostStart);
    std::transform(host.begin(),host.end(),host.begin(),lower);
    if (https || host.find(':') != std::string::npos || text.find("://") != std::string::npos ||
        (single && (host.find('.') != std::string::npos || host == "localhost" ||
                    text.find('/') != std::string::npos))) {
        if (!single || host.empty()) return "invalid_url";
        // Classify an explicit non-HTTPS scheme before prepending https://
        // to bare names. A colon in a public domain can also introduce a port.
        if (!https && host.find(':') < host.find('.')) return "scheme";
        auto suffix = text.substr(hostStart+host.size());
        if (suffix.empty() || suffix.front() != '/') suffix.insert(0,"/");
        text = "https://" + host + suffix;
    } else {
        static constexpr char hex[] = "0123456789ABCDEF";
        std::string query = "https://html.duckduckgo.com/html/?q=";
        for (unsigned char c : text) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
                query += char(c);
            else {
                query += '%';
                query += hex[c >> 4];
                query += hex[c & 15];
            }
        }
        text = std::move(query);
    }
    return publicAddressIssue(text);
}
} // namespace

bool Browser::configure(char mode, const std::string& json, std::string& error, bool publicWeb) {
    publicWeb = publicWeb || mode == 'W';
    if ((publicWeb && mode == 'C') || (mode_ && (mode != mode_ || publicWeb != publicWeb_))) {
        error = "separate_session_required";
        return false;
    }
    Controls updated;
    if (!compileControls(mode == 'W' ? 'C' : mode, json, updated, error)) return false;
    cancel(true);
    if (updated.custom && !updated.boxes[size_t(Part::Address)].w) {
        // No invisible editor or stale draft may survive an unbind. Merely
        // moving or restyling the same input preserves its selection.
        focus(Part::None);
        restoreAddress();
    }
    plan_ = std::move(updated);
    mode_ = mode;
    publicWeb_ = publicWeb;
    arrange();
    return true;
}

void Browser::bindExternal(const Controls& plan, const Layout& projected) {
    const auto page = projected[Part::Page];
    const auto old = pageRect();
    cancel(true);
    if (!projected[Part::Address].w) {
        focus(Part::None);
        restoreAddress();
    }
    mode_ = 'A';
    publicWeb_ = true;
    plan_ = plan;
    layout_ = projected;
    width_ = page.w;
    height_ = page.h;
    if (page.w != old.w || page.h != old.h) {
        image_.clear();
        if (pageSize) pageSize(page.w,page.h);
    }
}

void Browser::drawExternal(canvas::Raster& r, canvas::Rect bounds) {
    if (plan_.free && bounds.w == width_ && bounds.h == height_)
        paintBar(r,bounds);
}

void Browser::arrange() {
    if (plan_.free) return; // Loading state changes availability, never model geometry.
    auto previous = pageRect();
    layout_ = placeControls(plan_, width_, height_, state_.busy);
    auto page = pageRect();
    if (page.w != previous.w || page.h != previous.h) {
        image_.clear();
        if (page.w && pageSize) pageSize(page.w, page.h);
    }
    if (page.w && (mode_ == 'C' || mode_ == 'W'))
        layout_[Part::Start] = {page.cx() - 88, page.cy() + 44, 176, 40};
}

void Browser::resize(int width, int height) {
    if (plan_.free) return; // Only a validated projection can resize this surface.
    if (width == width_ && height == height_) return;
    cancel(true);
    width_ = std::clamp(width, 0, 4096);
    height_ = std::clamp(height, 0, 4096);
    arrange();
}

void Browser::sendPage(Input event) {
    auto page = pageRect();
    if (event.type == Input::Move || event.type == Input::Down ||
        event.type == Input::Up || event.type == Input::Wheel) {
        event.x -= page.x;
        event.y -= page.y;
    }
    if (pageInput) pageInput(event);
}

void Browser::focus(Part target) {
    // Returning to a public document must also restore its trusted address.
    // The Go button takes focus on pointer-down, before reading the draft.
    if (publicWeb_ && edited_ && !state_.url.empty() &&
        target != Part::Address && target != Part::Go) restoreAddress();
    bool next = target == Part::Page && hasFrame();
    focused_ = target;
    if (next == pageFocused_) return;
    if (!next)
        for (auto& owner : keys_)
            if (owner == Page) owner = Local;
    pageFocused_ = next;
    sendPage({Input::Focus, 0, 0, next ? 1 : 0});
}

void Browser::cancel(bool relayout) {
    if (pageFocused_ || held_ == Part::Page) sendPage({Input::Cancel});
    // Replacing a toolbar cancels gestures, never submits or discards an
    // address being edited. Actual focus loss restores the committed origin.
    if (!(relayout && publicWeb_ && focused_ == Part::Address)) focus(Part::None);
    stops_.clear();
    hover_ = held_ = Part::None;
    dragging_ = false;
    keys_.fill(Free);
}

void Browser::restoreAddress() {
    const auto& url = state_.url;
    draft_ = url.size() <= addressLimit && visibleAddress(url) ? url : std::string{};
    caret_ = anchor_ = draft_.size();
    editError_.clear();
    edited_ = false;
    if (publicWeb_) submitted_ = revision_;
    stops_.clear();
}

void Browser::state(const State& next) {
    if (!ready()) return;
    bool committed = next.url != state_.url;
    bool busyChanged = next.busy != state_.busy;
    state_ = next;
    if (committed) frame(nullptr, 0, 0);
    // A failed provisional navigation or stop can leave the previous page in
    // place. Do not label that page with the failed destination or erase an
    // edit the user began while the request was in flight.
    const bool settled = publicWeb_ && !next.busy && (busyChanged || !next.error.empty());
    if (committed || settled) stopRequested_ = false;
    if ((committed || settled) && (!edited_ || submitted_ == revision_)) {
        if (settled && next.url.empty() && !next.error.empty() && !draft_.empty()) {
            ++revision_; // Keep the first failed address editable for an explicit retry.
        } else {
            restoreAddress();
            submitted_ = revision_;
        }
    }
    if (busyChanged) {
        if (held_ != Part::Page) held_ = Part::None;
        hover_ = Part::None;
        arrange();
    }
}

void Browser::frame(const uint32_t* pixels, int width, int height) {
    if (!ready()) return;
    if (!pixels) {
        if (pageFocused_ || held_ == Part::Page) sendPage({Input::Cancel});
        if (pageFocused_) focus(Part::None);
        held_ = hover_ = Part::None;
        image_.clear();
        return;
    }
    if (width != pageRect().w || height != pageRect().h || width <= 0 || height <= 0) return;
    image_.assign(pixels, pixels + size_t(width) * height);
}

bool Browser::startVisible() const {
    return layout_[Part::Start].w && !hasFrame() && state_.url.empty() &&
           state_.error.empty() && !state_.busy;
}

Part Browser::hit(int x, int y) const {
    if (plan_.custom) {
        // The last drawn control wins. Decorative panels have no hit regions.
        for (auto it = plan_.order.rbegin(); it != plan_.order.rend(); ++it) {
            const auto box = layout_[*it];
            if (!box.contains(x,y)) continue;
            const int radius = plan_.styles[size_t(*it)].radius(box);
            const double dx = std::max(0.,radius-.5-std::min(x-box.x,box.x+box.w-1-x));
            const double dy = std::max(0.,radius-.5-std::min(y-box.y,box.y+box.h-1-y));
            if (dx*dx+dy*dy <= radius*radius) return *it;
        }
        return hasFrame() && pageRect().contains(x,y) ? Part::Page : Part::None;
    }
    if (startVisible() && layout_[Part::Start].contains(x, y)) return Part::Start;
    auto part = layout_.hit(x, y);
    if (part == Part::Page && !hasFrame()) return Part::None;
    return part;
}

bool Browser::enabled(Part part) const {
    if ((plan_.free || plan_.custom) && part == Part::Go && layout_[Part::Address].w)
        return !draft_.empty() && submitted_ != revision_; // Enter works without a Go node.
    if (part != Part::Start && !layout_[part].w) return false;
    switch (part) {
    case Part::Back: return state_.canBack;
    case Part::Forward: return state_.canForward;
    case Part::Reload: return !state_.busy && !state_.url.empty();
    case Part::Stop: return state_.busy && !stopRequested_;
    case Part::Home: return mode_ == 'C' || mode_ == 'W';
    case Part::Start: return startVisible();
    case Part::Go: return !draft_.empty() && submitted_ != revision_;
    case Part::Page: return hasFrame();
    default: return part == Part::Address;
    }
}

void Browser::replaceDraft(const std::string& value) {
    draft_ = value;
    caret_ = anchor_ = draft_.size();
    ++revision_;
    edited_ = true;
    stops_.clear();
    editError_.clear();
}

void Browser::submit(const std::string& url) {
    submitted_ = revision_;
    stopRequested_ = false;
    editError_.clear();
    focus(Part::None);
    command("navigate", url);
}

void Browser::navigatePublic(const std::string& url) {
    // Never turn a malformed intent into a search or use text from the user's
    // draft. The session still performs its own permission and URL checks.
    if (!publicWeb_ || (mode_ != 'A' && mode_ != 'B') || !command || !publicAddress(url)) return;
    replaceDraft(url);
    submit(url);
}

void Browser::activate(Part part) {
    if (!enabled(part) || !command) return;
    switch (part) {
    case Part::Home:
    case Part::Start: {
        const auto* target = publicWeb_ ? webHome : home;
        if (draft_ != target) replaceDraft(target);
        [[fallthrough]];
    }
    case Part::Go: {
        if (submitted_ == revision_) return;
        auto url = draft_;
        if (publicWeb_) {
            if (!editError_.empty()) {
                focus(Part::Address);
                return; // Never submit a prefix after the draft exceeded its limit.
            }
            const char* issue = webDestinationIssue(url);
            if (issue || url.size() > addressLimit) {
                editError_ = url.size() > addressLimit ? "too_long" : issue;
                focus(Part::Address);
                return;
            }
        } else {
            if (url.rfind("127.0.0.1:", 0) == 0) url = "http://" + url;
            if (!visibleAddress(url) || (url.rfind("http://", 0) && url.rfind("https://", 0))) {
                editError_ = "local_url";
                focus(Part::Address);
                return;
            }
        }
        // The runtime independently validates destinations and every redirect.
        submit(url);
        break;
    }
    case Part::Back: command("back", {}); break;
    case Part::Forward: command("forward", {}); break;
    case Part::Reload: command("reload", {}); break;
    case Part::Stop:
        stopRequested_ = publicWeb_;
        command("stop", {});
        break;
    default: break;
    }
}

size_t Browser::indexAt(int x) const {
    if (stops_.size() != draft_.size() + 1) return draft_.size();
    for (size_t i = 0; i < draft_.size(); ++i)
        if (x < (stops_[i] + stops_[i + 1]) / 2) return i;
    return draft_.size();
}

void Browser::edit(const Input& event) {
    const int key = event.value;
    const bool shift = event.mods & Shift;
    auto first = std::min(caret_, anchor_), last = std::max(caret_, anchor_);
    if (key == Escape) {
        restoreAddress();
        focus(hasFrame() ? Part::Page : Part::None);
        return;
    }
    if ((event.mods & Ctrl) && key == A) {
        anchor_ = 0;
        caret_ = draft_.size();
        return;
    }
    if (key == Left || key == Right || key == Home || key == End) {
        if (key == Home) caret_ = 0;
        if (key == End) caret_ = draft_.size();
        if (key == Left) caret_ = !shift && first != last ? first : (caret_ ? caret_-1 : 0);
        if (key == Right) caret_ = !shift && first != last ? last : std::min(draft_.size(), caret_+1);
        if (!shift) anchor_ = caret_;
        return;
    }
    if (event.mods & (Ctrl | Alt)) return;
    if (key == Enter || key == NumEnter) {
        activate(Part::Go);
        return;
    }
    char ch = printable(key, shift);
    if (!ch && key != Backspace && key != Delete) return;
    if (!ch && first == last) {
        if (key == Backspace && first > 0) --first;
        else if (key == Delete && last < draft_.size()) ++last;
        else return;
    }
    if (ch && first == last && draft_.size() >= addressLimit) {
        editError_ = "too_long";
        return;
    }
    draft_.replace(first, last-first, ch ? 1 : 0, ch);
    caret_ = anchor_ = first + (ch ? 1 : 0);
    ++revision_;
    edited_ = true;
    editError_.clear();
    stops_.clear();
}

void Browser::key(const Input& event) {
    int key = event.value;
    if (key < 0 || size_t(key) >= keys_.size()) return;
    if (event.type == Input::KeyUp) {
        if (keys_[key] == Page && pageFocused_) sendPage(event);
        keys_[key] = Free;
        return;
    }
    bool repeat = keys_[key] != Free || (event.mods & 8);
    if (repeat && (keys_[key] == Free || ((keys_[key] == Page) != pageFocused_))) return;
    if (repeat && (key == Enter || key == NumEnter || key == F5 || key == Escape ||
        event.mods & (Ctrl | Alt) || (key == Space && !pageFocused_ && focused_ != Part::Address)))
        return;
    keys_[key] = Local;
    if ((event.mods & Ctrl) && key == L && layout_[Part::Address].w) {
        focus(Part::Address);
        caret_ = draft_.size();
        anchor_ = 0;
    } else if (key == F5 || ((event.mods & Ctrl) && key == R)) activate(Part::Reload);
    else if ((event.mods & Alt) && key == Left) activate(Part::Back);
    else if ((event.mods & Alt) && key == Right) activate(Part::Forward);
    else if ((event.mods & Alt) && key == Home) activate(Part::Home);
    else if (key == Escape && focused_ != Part::Address && state_.busy) activate(Part::Stop);
    // F6 returns from the document to custom controls even if the scene has
    // no address bar. Ordinary Tab inside the document still belongs to WebKit.
    else if (pageFocused_ && !(plan_.custom && key == F6)) {
        keys_[key] = Page;
        sendPage(event);
    }
    else if (key == Tab || (plan_.custom && key == F6)) {
        auto parts = plan_.order;
        if (startVisible()) parts.push_back(Part::Start);
        if (hasFrame()) parts.push_back(Part::Page);
        if (event.mods & Shift) std::reverse(parts.begin(), parts.end());
        auto it = std::find(parts.begin(), parts.end(), focused_);
        for (size_t n = 0; n < parts.size(); ++n) {
            if (it == parts.end() || ++it == parts.end()) it = parts.begin();
            if (enabled(*it)) { focus(*it); break; }
        }
    } else if (focused_ == Part::Address) edit(event);
    else if (key == Enter || key == NumEnter || key == Space) activate(focused_);
    else if (publicWeb_ && layout_[Part::Address].w && !hasFrame() && state_.url.empty() && !state_.busy &&
             state_.error.empty() && focused_ == Part::None &&
             !(event.mods & (Ctrl | Alt)) && printable(key,event.mods & Shift)) {
        focus(Part::Address);
        edit(event);
    }
}

bool Browser::input(const Input& event) {
    if (!ready() || !pageRect().w) return false;
    if (event.type == Input::Cancel || (event.type == Input::Focus && !event.value)) {
        cancel();
        return true;
    }
    if (event.type == Input::KeyDown || event.type == Input::KeyUp) {
        key(event);
        return event.type == Input::KeyDown;
    }
    if (event.type == Input::Focus) return false;
    auto previous = hover_;
    const bool held = held_ != Part::None;
    hover_ = hit(event.x, event.y);
    if (previous == Part::Page && hover_ != Part::Page && held_ != Part::Page)
        sendPage({Input::Cancel});
    if (event.type == Input::Down) {
        if (held_ != Part::None) cancel();
        held_ = enabled(hover_) ? hover_ : Part::None;
        if (held_ == Part::Address) {
            bool select = focused_ != Part::Address;
            caret_ = select ? draft_.size() : indexAt(event.x);
            anchor_ = select ? 0 : caret_;
            anchorX_ = event.x;
            dragging_ = false;
        }
        focus(held_);
        if (held_ == Part::Page) sendPage(event);
    } else if (event.type == Input::Move) {
        if (held_ == Part::Address) {
            if (!dragging_ && std::abs(static_cast<long long>(event.x) - anchorX_) > 3) {
                anchor_ = indexAt(anchorX_);
                dragging_ = true;
            }
            if (dragging_) caret_ = indexAt(event.x);
        } else if (held_ != Part::None && held_ != hover_) {
            // A drag across the toolbar/content boundary cannot be completed
            // as a click, even after re-entering the original region.
            if (held_ == Part::Page) sendPage({Input::Cancel});
            held_ = Part::None;
        } else if (hover_ == Part::Page)
            sendPage(event);
    } else if (event.type == Input::Up) {
        Part released = held_;
        held_ = Part::None;
        if (released == Part::Page && hover_ != Part::Page) sendPage({Input::Cancel});
        else if (released == Part::Page) sendPage(event);
        else if (released != Part::None && released == hover_) activate(released);
    } else if (event.type == Input::Wheel && hover_ == Part::Page) sendPage(event);
    return event.type != Input::Move || held || previous != hover_;
}

} // namespace orbit
