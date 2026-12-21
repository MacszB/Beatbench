#pragma once

#include "ui/Theme.h"
#include "ui/Widgets.h"
#include "ui/WindowLayout.h"

#include <functional>
#include <map>

// The middle of the app: the floating windows of the web app (shell.js), drawn here and driven by
// WindowLayout. Drag a title bar to move (snapping; Alt free), any edge or corner to resize,
// double-click an edge to stretch or a title bar to maximize; title-bar buttons pin, maximize,
// close. The layout is saved per user.
namespace bb::ui
{
class FloatingWindow final : public juce::Component
{
public:
    static constexpr int titleHeight = 32;
    FloatingWindow (const juce::String& id, const juce::String& title);

    void setContent (juce::Component* c); // not owned
    void setPinned (bool p) { pinned = p; pinButton.setToggleState (p, juce::dontSendNotification); repaint(); }
    void setFront (bool f) { front = f; repaint(); }
    bool isOnTitleBar (juce::Point<int> local) const { return local.y < titleHeight; }

    std::function<void()> onPin, onMax, onClose;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::String id, title;
    juce::Component* content = nullptr;
    bool pinned = false, front = false;

    // title-bar buttons: pin (keep on top), maximize, close
    IconButton pinButton { "Keep on top", R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><path d="M6 1.5h4l-.6 4.2 2.6 2.6v1.2H8.7L8 14.5l-.7-5H4v-1.2l2.6-2.6z"/></svg>)svg" };
    IconButton maxButton { "Maximize", R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><path d="M3 3h10v10H3z" fill="none" stroke="#dfe3ea" stroke-width="1.6"/></svg>)svg" };
    IconButton closeButton { "Close", R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><path d="M4 4l8 8M12 4l-8 8" fill="none" stroke="#dfe3ea" stroke-width="1.8" stroke-linecap="round"/></svg>)svg" };
};

// A window's soft shadow, just behind it: drawn from a picture made once per window size, so redrawing
// what lies under it costs a plain image copy (a live blur cost a third of every frame).
class WindowShadow final : public juce::Component
{
public:
    static constexpr int spread = 18, drop = 6;
    WindowShadow() { setInterceptsMouseClicks (false, false); setOpaque (false); }
    void follow (const juce::Component& w)
    {
        setVisible (w.isVisible());
        setBounds (w.getBounds().expanded (spread).translated (0, drop));
        if (img.getWidth() != getWidth() || img.getHeight() != getHeight())
        {
            img = juce::Image (juce::Image::ARGB, std::max (1, getWidth()), std::max (1, getHeight()), true);
            juce::Graphics g (img);
            juce::Path p;
            p.addRoundedRectangle (getLocalBounds().reduced (spread).toFloat(), 8);
            juce::DropShadow (juce::Colours::black.withAlpha (.42f), spread, {}).drawForPath (g, p);
        }
    }
    void paint (juce::Graphics& g) override
    {
        // only the ring around the window: the window covers the rest
        g.excludeClipRegion (getLocalBounds().reduced (spread).translated (0, -drop).reduced (4));
        g.drawImageAt (img, 0, 0);
    }

private:
    juce::Image img;
};

class Workspace final : public juce::Component
{
public:
    bool persist = true; // false: start from the default layout and never save it (the self-tests)
    Workspace();
    ~Workspace() override;

    WindowLayout& layout() noexcept { return windows; }
    FloatingWindow& window (const juce::String& id) { return *frames.at (id); }

    void toggle (const juce::String& id);
    void show (const juce::String& id); // opened if closed, and brought to the front (never closed)
    // the self-tests: drag a window by its title bar to workspace x, in steps, as the OS sends the events
    // (each measured from where the window is then); returns the largest gap between mouse and window
    double dragTitleForTest (const juce::String& id, int toX, int steps, bool alt = false);
    void pin (const juce::String& id);
    std::function<void()> onLayoutChanged;       // pinned dots, active buttons
    std::function<void (const juce::String&)> onHint;  // e.g. "Resizing Playlist ..."
    std::function<void (const juce::String&)> onToast; // e.g. "Mixer stays on top"

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // Mouse events of the workspace and every window in it (edges, title bars).
    void onMove (const juce::MouseEvent&);
    void onDown (const juce::MouseEvent&);
    void onDrag (const juce::MouseEvent&);
    void onUp (const juce::MouseEvent&);
    void onDoubleClick (const juce::MouseEvent&);
    struct Mouse final : juce::MouseListener
    {
        Workspace& w;
        explicit Mouse (Workspace& o) : w (o) {}
        void mouseMove (const juce::MouseEvent& e) override { w.onMove (e); }
        void mouseDown (const juce::MouseEvent& e) override { w.onDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override { w.onDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override { w.onUp (e); }
        void mouseDoubleClick (const juce::MouseEvent& e) override { w.onDoubleClick (e); }
    } mouse { *this };

    void apply(); // positions, stacking, pins; saves
    void save() const;
    juce::Point<double> local (const juce::MouseEvent&);

    WindowLayout windows;
    std::map<juce::String, std::unique_ptr<FloatingWindow>> frames;
    std::map<juce::String, std::unique_ptr<WindowShadow>> shadows; // one behind each window
    void placeShadows (bool restack);
    bool loaded = false;
};
} // namespace bb::ui
