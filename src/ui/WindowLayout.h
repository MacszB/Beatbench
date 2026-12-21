#pragma once

#include <juce_graphics/juce_graphics.h>

#include <map>
#include <optional>

// The web app's window manager logic (shell.js lines 174-410), without any drawing: window
// rectangles in workspace coordinates, stacking (restack, hides), the edge under the pointer
// (edgeAt), snapping (snapLines, snapTo), resizing (resizeWin), stretching (stretchWin), title-bar
// dragging, defaults and fitting into a resized workspace (fitWins). Testable on its own.
namespace bb::ui
{
struct WinState
{
    double x = 0, y = 0, w = 400, h = 300;
    bool open = false, max = false, top = false; // top: pinned ("keep on top")
    int z = 1;
};

class WindowLayout
{
public:
    // edges inside a window that others snap to as well, from its left side: the playlist's track list
    std::map<juce::String, double> innerEdges;
    static constexpr double EOUT = 7, EIN = 5, ECOR = 16, SNAP = 9;

    // index.html's windows (WINS) with their titles and minimum sizes (MIN).
    static const juce::StringArray& ids();
    static juce::String title (const juce::String& id);
    static std::pair<double, double> minSize (const juce::String& id);

    void setWorkspaceSize (double width, double height); // fitWins
    double width() const noexcept { return W; }
    double height() const noexcept { return H; }

    void resetToDefaults (int numChannels = 7);
    WinState& win (const juce::String& id) { return wins[id]; }
    const WinState& win (const juce::String& id) const { return wins.at (id); }
    juce::String front() const { return frontId; }

    void open (const juce::String& id);
    void close (const juce::String& id);
    void toggle (const juce::String& id); // returns whether it is buried afterwards via buried()
    void pin (const juce::String& id, std::optional<bool> on = {});
    void focus (const juce::String& id);  // restack with it in front
    void toggleMax (const juce::String& id);
    bool buried (const juce::String& id) const;
    bool hides (const juce::String& a, const juce::String& b) const; // a covers 85%+ of b's visible part

    // The edge or corner under a point ("n", "se", ...) of the top-most window there.
    struct Edge { juce::String id, e; };
    std::optional<Edge> edgeAt (double x, double y) const;
    juce::String windowAt (double x, double y) const; // the top-most open window under the point

    // Interactions: begin with the pointer position, then move (Alt = free placement).
    void beginResize (const Edge& edge, double px, double py);
    void beginDrag (const juce::String& id, double px, double py);
    void moveTo (double px, double py, bool free);
    void end();
    bool interacting() const noexcept { return mode != Mode::none; }
    void stretch (const Edge& edge); // double-click an edge

    // Bounds a window is drawn at (a maximized one fills the workspace).
    juce::Rectangle<int> boundsOf (const juce::String& id) const;
    juce::StringArray stackingOrder() const; // bottom to top, open windows only

    juce::var toVar() const;
    void fromVar (const juce::var& v);

private:
    void restack (const juce::String& frontWindow);
    void pickFront();
    struct Lines { std::vector<double> xs, ys; };
    Lines snapLines (const juce::String& id) const;
    static std::optional<double> snapTo (double v, const std::vector<double>& lines);

    std::map<juce::String, WinState> wins;
    juce::String frontId;
    bool haveLayout = false; // defaults or a saved layout applied
    double W = 1200, H = 700, prevW = 0, prevH = 0;

    enum class Mode { none, resize, drag } mode = Mode::none;
    juce::String activeId, activeEdge;
    double sx = 0, sy = 0, sL = 0, sT = 0, sR = 0, sB = 0;
    Lines activeLines;
};
} // namespace bb::ui
