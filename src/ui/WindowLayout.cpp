#include "ui/WindowLayout.h"

#include <algorithm>
#include <cmath>

namespace bb::ui
{
namespace
{
double clamp (double v, double lo, double hi) { return std::max (lo, std::min (hi, v)); } // B.clamp
} // namespace

const juce::StringArray& WindowLayout::ids()
{
    static const juce::StringArray all { "list", "rack", "roll", "mix", "voc", "sc", "smp", "graph" };
    return all;
}

juce::String WindowLayout::title (const juce::String& id)
{
    static const std::map<juce::String, juce::String> t { { "list", "Playlist" }, { "rack", "Channel rack" }, { "roll", "Piano roll" },
                                                          { "mix", "Mixer" }, { "voc", "Vocal studio" }, { "sc", "Sidechain" }, { "smp", "Sampler" }, { "graph", "Graph" } };
    const auto it = t.find (id);
    return it == t.end() ? id : it->second;
}

std::pair<double, double> WindowLayout::minSize (const juce::String& id)
{
    static const std::map<juce::String, std::pair<double, double>> m { { "rack", { 380, 190 } }, { "roll", { 420, 260 } }, { "list", { 420, 220 } },
                                                                       { "mix", { 420, 260 } },  { "voc", { 520, 360 } },  { "sc", { 480, 380 } },
                                                                       { "smp", { 760, 600 } }, { "graph", { 860, 520 } } };
    const auto it = m.find (id);
    return it == m.end() ? std::pair<double, double> { 300, 170 } : it->second;
}

void WindowLayout::resetToDefaults (int numChannels)
{
    // shell.js defaults()
    const auto box = [this] (double w, double h, double x, double y)
    {
        WinState s;
        s.w = std::min (W - 24, w);
        s.h = std::min (H - 24, h);
        s.x = std::max (12.0, std::min (x, W - s.w - 12));
        s.y = std::max (12.0, std::min (y, H - s.h - 12));
        return s;
    };
    const auto with = [] (WinState s, bool open, int z) { s.open = open; s.z = z; return s; };
    wins["list"] = with ({ 0, 0, W, H }, true, 1);
    wins["rack"] = with (box (840, 118 + numChannels * 40 + 52, std::round (W * .1), std::min (108.0, std::round (H * .14))), true, 4);
    wins["roll"] = with (box (920, 540, std::round (W * .07), std::round (H * .08)), false, 3);
    wins["mix"] = with (box (1000, 470, std::round (W * .05), H - 482), false, 2);
    wins["voc"] = with (box (1060, 720, std::round (W * .06), std::round (H * .05)), false, 2);
    wins["sc"] = with (box (940, 560, std::round (W * .08), std::round (H * .07)), false, 2);
    wins["smp"] = with (box (1000, 710, std::round (W * .07), std::round (H * .04)), false, 2);
    wins["graph"] = with (box (1120, 700, std::round (W * .06), std::round (H * .05)), false, 2);
    haveLayout = true;
    restack ({});
    pickFront();
}

void WindowLayout::setWorkspaceSize (double width, double height)
{
    W = width;
    H = height;
    if (! haveLayout)
    {
        resetToDefaults();
        prevW = W;
        prevH = H;
        return;
    }
    // shell.js fitWins: windows that filled the workspace keep filling it; the rest stay reachable
    for (auto& [id, w] : wins)
    {
        const bool fill = prevW > 0 && w.x <= 0 && w.y <= 0 && w.w >= prevW - 2 && w.h >= prevH - 2;
        if (fill)
        {
            w.w = W;
            w.h = H;
        }
        const auto [mw, mh] = minSize (id);
        if (! fill && prevW > 0 && prevH > 0)
        {
            // a window that fitted scales with the workspace: the arrangement keeps its proportions, windows
            // snapped to an edge or to each other stay snapped, and a big screen's layout opened on a laptop
            // still fits (only the windows' minimum sizes can nudge it). A window hanging off an edge on
            // purpose is left where it is.
            const auto follow = [] (double& pos, double& size, double prev, double now, double minSz)
            {
                if (pos < -1 || pos + size > prev + 1)
                    return;
                const double k = now / prev;
                pos *= k;
                size = std::max (minSz, size * k);
                if (pos + size > now)
                    pos = std::max (0.0, now - size);
            };
            follow (w.x, w.w, prevW, W, mw);
            follow (w.y, w.h, prevH, H, mh);
        }
        w.w = clamp (w.w, mw, std::max (mw, W));
        w.h = clamp (w.h, mh, std::max (mh, H));
        w.x = clamp (w.x, std::min (0.0, 80 - w.w), std::max (0.0, W - 80));
        w.y = clamp (w.y, 0, std::max (0.0, H - 40));
    }
    prevW = W;
    prevH = H;
}

bool WindowLayout::hides (const juce::String& a, const juce::String& b) const
{
    const auto r = [this] (const WinState& o)
    {
        const WinState full { 0, 0, W, H };
        const auto& q = o.max ? full : o;
        return std::array<double, 4> { std::max (0.0, q.x), std::max (0.0, q.y), std::min (W, q.x + q.w), std::min (H, q.y + q.h) };
    };
    const auto A = r (wins.at (a)), Q = r (wins.at (b));
    const double area = std::max (0.0, Q[2] - Q[0]) * std::max (0.0, Q[3] - Q[1]);
    if (! (area > 0))
        return false;
    const double ix = std::max (0.0, std::min (A[2], Q[2]) - std::max (A[0], Q[0])), iy = std::max (0.0, std::min (A[3], Q[3]) - std::max (A[1], Q[1]));
    return ix * iy >= .85 * area;
}

void WindowLayout::restack (const juce::String& frontWindow)
{
    juce::StringArray order (ids());
    std::stable_sort (order.begin(), order.end(), [this] (const juce::String& a, const juce::String& b) { return wins[a].z < wins[b].z; });
    if (frontWindow.isNotEmpty())
    {
        order.removeString (frontWindow);
        order.add (frontWindow);
    }
    // pinned windows above the rest; a pinned window never buries another pinned one it would mostly cover
    const auto must = [this] (const juce::String& w, const juce::String& x)
    { return wins[w].open && wins[x].open && hides (x, w) && ! hides (w, x); };
    juce::StringArray left, pinned, result;
    for (const auto& k : order)
        if (wins[k].top)
            left.add (k);
        else
            result.add (k);
    while (! left.isEmpty())
    {
        int i = -1;
        for (int c = 0; c < left.size() && i < 0; ++c)
        {
            bool blocked = false;
            for (const auto& x : left)
                blocked = blocked || (x != left[c] && must (left[c], x));
            if (! blocked)
                i = c;
        }
        if (i < 0)
            i = 0;
        pinned.add (left[i]);
        left.remove (i);
    }
    result.addArray (pinned);
    for (int i = 0; i < result.size(); ++i)
        wins[result[i]].z = i + 1;
}

void WindowLayout::pickFront()
{
    juce::String best;
    for (const auto& k : ids())
        if (wins[k].open && (best.isEmpty() || wins[k].z > wins[best].z))
            best = k;
    if (best.isNotEmpty())
        focus (best);
    else
        frontId = {};
}

void WindowLayout::focus (const juce::String& id)
{
    restack (id);
    frontId = id;
}

void WindowLayout::open (const juce::String& id)
{
    wins[id].open = true;
    focus (id);
}

void WindowLayout::close (const juce::String& id)
{
    wins[id].open = false;
    wins[id].max = false;
    pickFront();
}

void WindowLayout::toggle (const juce::String& id)
{
    if (wins[id].open && frontId == id && ! buried (id))
        close (id);
    else
        open (id);
}

void WindowLayout::pin (const juce::String& id, std::optional<bool> on)
{
    auto& w = wins[id];
    w.top = on ? *on : ! w.top;
    if (! w.open)
        w.open = true;
    focus (id);
}

void WindowLayout::toggleMax (const juce::String& id)
{
    wins[id].max = ! wins[id].max;
    focus (id);
}

bool WindowLayout::buried (const juce::String& id) const
{
    const auto& w = wins.at (id);
    if (! w.open)
        return false;
    const WinState full { 0, 0, W, H };
    const auto rect = [&full] (const WinState& o) -> const WinState& { return o.max ? full : o; };
    const auto& r = rect (w);
    int covered = 0;
    for (const double f : { .1, .3, .5, .7, .9 })
    {
        const double px = r.x + r.w * f, py = r.y + 16;
        for (const auto& [k, o] : wins)
            if (k != id && o.open && o.z > w.z)
            {
                const auto& q = rect (o);
                if (px >= q.x && px <= q.x + q.w && py >= q.y && py <= q.y + q.h)
                {
                    ++covered;
                    break;
                }
            }
    }
    return covered >= 3;
}

juce::StringArray WindowLayout::stackingOrder() const
{
    juce::StringArray order;
    for (const auto& k : ids())
        if (wins.at (k).open)
            order.add (k);
    std::stable_sort (order.begin(), order.end(), [this] (const juce::String& a, const juce::String& b) { return wins.at (a).z < wins.at (b).z; });
    return order;
}

std::optional<WindowLayout::Edge> WindowLayout::edgeAt (double x, double y) const
{
    auto order = stackingOrder();
    for (int i = order.size(); --i >= 0;)
    {
        const auto& id = order[i];
        const auto& w = wins.at (id);
        if (w.max)
            return std::nullopt; // covers everything below and has no edges
        const double X1 = w.x + w.w, Y1 = w.y + w.h;
        if (x < w.x - EOUT || x > X1 + EOUT || y < w.y - EOUT || y > Y1 + EOUT)
            continue;
        juce::String v = y < w.y + EIN ? "n" : y > Y1 - EIN ? "s" : "", h = x < w.x + EIN ? "w" : x > X1 - EIN ? "e" : "";
        if (v.isNotEmpty() && h.isEmpty())
            h = x < w.x + ECOR ? "w" : x > X1 - ECOR ? "e" : "";
        if (h.isNotEmpty() && v.isEmpty())
            v = y < w.y + ECOR ? "n" : y > Y1 - ECOR ? "s" : "";
        if (v.isNotEmpty() || h.isNotEmpty())
            return Edge { id, v + h };
        return std::nullopt;
    }
    return std::nullopt;
}

juce::String WindowLayout::windowAt (double x, double y) const
{
    auto order = stackingOrder();
    for (int i = order.size(); --i >= 0;)
        if (boundsOf (order[i]).toDouble().contains (x, y))
            return order[i];
    return {};
}

WindowLayout::Lines WindowLayout::snapLines (const juce::String& id) const
{
    Lines l { { 0, W }, { 0, H } };
    // a window covered completely by one in front of it (the playlist filling the workspace) is out of
    // sight: its edges would be stops you can't see
    const auto rect = [this] (const WinState& o) { return o.max ? juce::Rectangle<double> (0, 0, W, H) : juce::Rectangle<double> (o.x, o.y, o.w, o.h); };
    const auto hidden = [&] (const juce::String& k, const WinState& o)
    {
        for (const auto& [j, q] : wins)
            if (j != k && j != id && q.open && q.z > o.z && rect (q).expanded (.5).contains (rect (o).getIntersection ({ 0, 0, W, H })))
                return true;
        return false;
    };
    for (const auto& [k, o] : wins)
    {
        if (k == id || ! o.open || hidden (k, o))
            continue;
        if (! o.max)
        {
            l.xs.insert (l.xs.end(), { o.x, o.x + o.w });
            l.ys.insert (l.ys.end(), { o.y, o.y + o.h });
        }
        // an edge inside it (the playlist's track list), also when it fills the workspace
        if (const auto it = innerEdges.find (k); it != innerEdges.end())
            l.xs.push_back ((o.max ? 0.0 : o.x) + it->second);
    }
    return l;
}

std::optional<double> WindowLayout::snapTo (double v, const std::vector<double>& lines)
{
    std::optional<double> best;
    for (auto t : lines)
        if (std::abs (t - v) <= SNAP && (! best || std::abs (t - v) < std::abs (*best - v)))
            best = t;
    return best;
}

void WindowLayout::beginResize (const Edge& edge, double px, double py)
{
    const auto& w = wins[edge.id];
    mode = Mode::resize;
    activeId = edge.id;
    activeEdge = edge.e;
    sx = px;
    sy = py;
    sL = w.x;
    sT = w.y;
    sR = w.x + w.w;
    sB = w.y + w.h;
    activeLines = snapLines (edge.id);
    if (frontId != edge.id)
        focus (edge.id);
}

void WindowLayout::beginDrag (const juce::String& id, double px, double py)
{
    if (wins[id].max)
        return;
    mode = Mode::drag;
    activeId = id;
    sx = px;
    sy = py;
    sL = wins[id].x;
    sT = wins[id].y;
    activeLines = snapLines (id);
}

void WindowLayout::moveTo (double px, double py, bool free)
{
    if (mode == Mode::none)
        return;
    auto& w = wins[activeId];
    const double dx = px - sx, dy = py - sy;
    if (mode == Mode::resize)
    {
        const auto [mw, mh] = minSize (activeId);
        const auto sxl = [&] (double v) { return free ? v : snapTo (v, activeLines.xs).value_or (v); };
        const auto syl = [&] (double v) { return free ? v : snapTo (v, activeLines.ys).value_or (v); };
        double L = sL, T = sT, R = sR, Bt = sB;
        if (activeEdge.contains ("w")) L = clamp (sxl (sL + dx), std::min (0.0, sL), R - mw);
        if (activeEdge.contains ("e")) R = clamp (sxl (sR + dx), L + mw, std::max (W, sR));
        if (activeEdge.contains ("n")) T = clamp (syl (sT + dy), 0, Bt - mh);
        if (activeEdge.contains ("s")) Bt = clamp (syl (sB + dy), T + mh, std::max (H, sB));
        w.x = std::round (L);
        w.y = std::round (T);
        w.w = std::round (R - L);
        w.h = std::round (Bt - T);
        return;
    }
    double x = sL + dx, y = sT + dy;
    if (! free)
    {
        // the side that snaps closest wins, per axis
        const auto pick = [] (std::optional<double> a, double da, std::optional<double> b, double db) -> std::optional<double>
        {
            std::optional<double> best;
            if (a) best = *a - da;
            if (b && (! best || std::abs (*b - db) < std::abs (*best))) best = *b - db;
            return best;
        };
        if (const auto ddx = pick (snapTo (x, activeLines.xs), x, snapTo (x + w.w, activeLines.xs), x + w.w)) x += *ddx;
        if (const auto ddy = pick (snapTo (y, activeLines.ys), y, snapTo (y + w.h, activeLines.ys), y + w.h)) y += *ddy;
    }
    w.x = clamp (x, 80 - w.w, W - 80);
    w.y = clamp (y, 0, H - 32);
}

void WindowLayout::end()
{
    if (mode != Mode::none)
        focus (activeId); // a new size or place can change which pinned window covers which
    mode = Mode::none;
}

void WindowLayout::stretch (const Edge& edge)
{
    auto& w = wins[edge.id];
    const auto [mw, mh] = minSize (edge.id);
    const double R = w.x + w.w, Bt = w.y + w.h;
    if (edge.e.contains ("w")) { w.x = 0; w.w = R; }
    if (edge.e.contains ("e")) w.w = std::max (mw, W - w.x);
    if (edge.e.contains ("n")) { w.y = 0; w.h = Bt; }
    if (edge.e.contains ("s")) w.h = std::max (mh, H - w.y);
    focus (edge.id);
}

juce::Rectangle<int> WindowLayout::boundsOf (const juce::String& id) const
{
    const auto& w = wins.at (id);
    if (w.max)
        return { 0, 0, static_cast<int> (W), static_cast<int> (H) };
    return juce::Rectangle<double> (w.x, w.y, w.w, w.h).toNearestInt();
}

juce::var WindowLayout::toVar() const
{
    auto* o = new juce::DynamicObject();
    for (const auto& [id, w] : wins)
    {
        auto* s = new juce::DynamicObject();
        s->setProperty ("x", w.x);
        s->setProperty ("y", w.y);
        s->setProperty ("w", w.w);
        s->setProperty ("h", w.h);
        s->setProperty ("open", w.open);
        s->setProperty ("max", w.max);
        s->setProperty ("top", w.top);
        s->setProperty ("z", w.z);
        o->setProperty (id, s);
    }
    o->setProperty ("_front", frontId);
    return o;
}

void WindowLayout::fromVar (const juce::var& v)
{
    if (wins.empty())
        resetToDefaults(); // (a window that is newer than the saved layout has its place too)
    haveLayout = true;
    for (const auto& id : ids())
        if (const auto s = v[juce::Identifier (id)]; s.isObject())
        {
            auto& w = wins[id];
            w.x = s["x"];
            w.y = s["y"];
            w.w = s["w"];
            w.h = s["h"];
            w.open = s["open"];
            w.max = s["max"];
            w.top = s["top"];
            w.z = s["z"];
        }
    restack ({});
    if (const auto f = v["_front"].toString(); f.isNotEmpty() && wins[f].open)
        focus (f);
    else
        pickFront();
}
} // namespace bb::ui
