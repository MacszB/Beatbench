#include "ui/PlaylistWindow.h"

#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"
#include "ui/Guide.h"

namespace bb::ui
{
namespace
{
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
const juce::Colour mint (0xff5fd6bd);
juce::String loopText (const juce::var& lp)
{
    // list.js chips: "Loop bar 3", "Loop bars 3-6", or bars and beats
    const int a = static_cast<int> (js::toNumber (lp, "a")), b = static_cast<int> (js::toNumber (lp, "b"));
    const auto f = [] (int s) { return s % 16 ? "bar " + juce::String ((s >> 4) + 1) + " beat " + juce::String (((s & 15) >> 2) + 1) : "bar " + juce::String (s / 16 + 1); };
    if (a % 16 == 0 && b % 16 == 0)
        return b - a == 16 ? "Loop bar " + juce::String (a / 16 + 1) : "Loop bars " + juce::String (a / 16 + 1) + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")) + juce::String (b / 16);
    return "Loop " + f (a) + " to " + f (b);
}
} // namespace

PlaylistWindow::PlaylistWindow (model::ProjectState& st, Playlist& g, model::Settings& s) : state (st), grid (g), settings (s)
{
    auto* layer = LayerCache::on (*this, [this] (juce::Graphics& gr)
    {
        if (gr.reduceClipRegion (grid.getBounds()))
        {
            gr.setOrigin (grid.getPosition());
            grid.paintPlayhead (gr);
        }
    });
    grid.onPlayheadMoved = [this, layer] (juce::Rectangle<int> r) { layer->moved (r.translated (grid.getX(), grid.getY()).getIntersection (grid.getBounds())); };
    // the view from the settings (B.L lsnap, lsnapOn, ltool, follow)
    const auto sz = settings.get ("lsnap");
    grid.snap = sz.isVoid() ? 16 : static_cast<int> (sz);
    grid.snapOn = settings.get ("lsnapOn").isVoid() || static_cast<bool> (settings.get ("lsnapOn"));
    grid.tool = settings.get ("ltool").toString().isNotEmpty() ? settings.get ("ltool").toString() : juce::String ("draw");
    grid.follow = settings.get ("follow").isVoid() || static_cast<bool> (settings.get ("follow"));
    grid.onViewChange = [this]
    {
        // scrolling and zooming (many times a second while dragging) only move the overview's box; a new
        // tool updates the buttons and is remembered
        if (settings.get ("ltool").toString() != grid.tool)
        {
            settings.set ("ltool", grid.tool);
            refresh();
        }
        else
            overview.repaint();
    };

    pattern.setTooltip ("The pattern you paint with. Click to pick another.");
    pattern.onClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Paint with");
        if (auto* pats = js::get (state.project(), "patterns").getArray())
            for (auto& p : *pats)
                m.addItem (js::get (p, "name").toString(), true, js::looseEquals (js::get (p, "id"), js::get (state.project(), "cur")), [this, id = js::get (p, "id")]
                {
                    js::set (state.project(), "cur", id);
                    state.changed();
                });
        m.addSeparator();
        m.addItem ("Rename and color... (F2)", [this] { if (onEditPattern) onEditPattern(); });
        m.addItem ("New pattern", [this] { if (onNewPattern) onNewPattern(); });
        m.addItem ("This pattern (clone, delete)...", [this] { if (onPatternMenu) onPatternMenu(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pattern));
    };
    snapButton.setTooltip ("Snap clips to the grid on or off. Hold Alt while dragging to place freely.");
    snapButton.onClick = [this]
    {
        grid.snapOn = ! grid.snapOn;
        settings.set ("lsnapOn", grid.snapOn);
        if (onToast)
            onToast (grid.snapOn ? "Snap on" : "Snap off: clips move in single steps");
        refresh();
    };
    snapSize.addItem ("Bar", 16);
    snapSize.addItem ("Beat", 4);
    snapSize.addItem ("Step", 1);
    snapSize.setTooltip ("Grid size for placing, moving, trimming and cutting clips");
    snapSize.onChange = [this]
    {
        grid.snap = snapSize.getSelectedId();
        settings.set ("lsnap", grid.snap);
    };
    const auto tools = [this] (juce::TextButton& b, const char* t, const char* tip)
    {
        b.setTooltip (tip);
        b.onClick = [this, t] { grid.setTool (t); };
        b.setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.45f));
    };
    tools (draw, "draw", "Draw (P): places and moves clips; drag a clip's edge to trim it or repeat it");
    tools (slice, "slice", "Slice (C): cuts a clip where you click");
    tools (select, "select", "Select (E): draws a box around clips; Ctrl-drag does the same with any tool");
    loopChip.setTooltip ("Song playback repeats this range. Click to remove the loop.");
    loopChip.setColour (juce::TextButton::buttonColourId, mint.withAlpha (.25f));
    loopChip.onClick = [this]
    {
        state.commit();
        js::set (state.project(), "loop", juce::var());
        state.changed();
        if (onToast)
            onToast ("Loop removed");
    };
    zoomOut.onClick = [this] { grid.zoomBy (1 / 1.3); };
    zoomIn.onClick = [this] { grid.zoomBy (1.3); };
    fitButton.setTooltip ("Show the whole song (F)");
    fitButton.onClick = [this] { grid.fit(); };
    followButton.setTooltip ("Scroll along with the playhead");
    followButton.setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.45f));
    followButton.onClick = [this]
    {
        grid.follow = ! grid.follow;
        settings.set ("follow", grid.follow);
        refresh();
    };
    automation.setTooltip ("Add an automation lane for the selected channel or the master. Tip: right-click any knob and choose Automate.");
    automation.onClick = [this] { addAutomation(); };
    moreBars.setTooltip ("Make the song longer");
    moreBars.onClick = [this]
    {
        state.commit();
        js::set (state.project(), "bars", js::toNumber (state.project(), "bars") + 8);
        state.changed();
    };
    snapButton.setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.45f));
    for (auto* c : std::initializer_list<juce::Component*> { &pattern, &snapButton, &snapSize, &draw, &slice, &select, &loopChip, &zoomOut, &zoomIn, &fitButton,
                                                             &followButton, &automation, &moreBars, &overview, &grid })
        addAndMakeVisible (c);
    overview.setTooltip ("Overview of the whole song: drag the box to move around, click to jump there, scroll to zoom, double-click to see everything");
    // the guide ids (list.js data-g)
    guide (pattern, "list-pattern");
    guide (snapButton, "list-snap");
    guide (draw, "list-tools");
    guide (followButton, "list-follow");
    guide (automation, "list-auto");
    guide (moreBars, "list-bars");
    guide (fitButton, "list-zoom");
    guide (overview, "list-nav");
    guide (grid, "list-grid");
    refresh();
}

void PlaylistWindow::refresh()
{
    const auto& S = state.project();
    const auto p = model::curPat (S);
    pattern.setButtonText (js::get (p, "name").toString());
    pattern.setColour (juce::TextButton::buttonColourId, (js::get (p, "color").isString() ? hex (js::get (p, "color").toString()) : mint).withAlpha (.35f));
    snapButton.setToggleState (grid.snapOn, juce::dontSendNotification);
    snapSize.setSelectedId (grid.snap, juce::dontSendNotification);
    snapSize.setEnabled (grid.snapOn);
    draw.setToggleState (grid.tool == "draw", juce::dontSendNotification);
    slice.setToggleState (grid.tool == "slice", juce::dontSendNotification);
    select.setToggleState (grid.tool == "select", juce::dontSendNotification);
    followButton.setToggleState (grid.follow, juce::dontSendNotification);
    const auto lp = js::get (S, "loop");
    loopChip.setVisible (js::truthy (lp));
    if (js::truthy (lp))
        loopChip.setButtonText (loopText (lp));
    resized();
    overview.repaint();
    grid.repaint();
}

void PlaylistWindow::addAutomation()
{
    // list.js addAuto menu: the selected channel's parameters, the master volume, the sidechain depth
    const auto& S = state.project();
    const auto ch = model::chan (S, js::get (S, "sel"));
    juce::PopupMenu m;
    if (js::truthy (ch) && js::get (ch, "type").toString() != "vocal")
    {
        m.addSectionHeader ("Automate " + js::get (ch, "name").toString());
        for (auto& k : model::autoKeys())
            m.addItem (model::paramName (k), [this, id = js::get (ch, "id").toString(), k] { addLane (id, k); });
        m.addSeparator();
    }
    m.addItem ("Master volume", [this] { addLane ("g", "master"); });
    m.addItem ("Sidechain depth", [this] { addLane ("g", "ascamt"); });
    if (extendAutoMenu)
        extendAutoMenu (m, js::truthy (ch) ? js::get (ch, "id").toString() : juce::String());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&automation));
}

void PlaylistWindow::addLane (const juce::String& ch, const juce::String& k)
{
    // shell.js addAuto: a lane from the current value, flat over the song
    auto& S = state.project();
    auto* autos = js::get (S, "autos").getArray();
    if (autos == nullptr)
    {
        js::set (S, "autos", juce::Array<juce::var>());
        autos = js::get (S, "autos").getArray();
    }
    for (auto& a : *autos)
        if (js::get (a, "ch").toString() == ch && js::get (a, "k").toString() == k)
        {
            if (onToast)
                onToast ("Already automated: " + model::autoName (S, a));
            return;
        }
    const auto [lo, hi] = model::paramRange (k);
    double cur = 0;
    if (ch == "g")
        cur = k == "master" ? js::toNumber (S, "master") : js::toNumber (model::ascOf (S), "amt");
    else
    {
        const auto c = model::chan (S, ch);
        cur = k.startsWith ("eq") ? js::toNumber (js::get (c, "eq")[k.getTrailingIntValue()]) : js::toNumber (c, k);
    }
    const double v = juce::jlimit (0.0, 1.0, (cur - lo) / std::max (1e-9, hi - lo));
    state.commit();
    auto lane = js::obj ({ { "id", model::nid() }, { "ch", ch }, { "k", k },
                           { "pts", juce::Array<juce::var> { js::obj ({ { "s", 0.0 }, { "v", v } }), js::obj ({ { "s", model::songLen (S) }, { "v", v } }) } } });
    autos->add (lane);
    state.changed();
    if (onToast)
        onToast ("Automation lane added: " + model::autoName (S, lane) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "click the lane to add points");
}

void PlaylistWindow::paint (juce::Graphics& g) { g.fillAll (colours::bg1); }

void PlaylistWindow::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (38).reduced (8, 5);
    const auto place = [&bar] (juce::Component& c, int w, int gap = 6)
    {
        if (! c.isVisible())
            return;
        c.setBounds (bar.removeFromLeft (w));
        bar.removeFromLeft (gap);
    };
    // narrow: the pattern button gives way first, then the last two buttons say less (their tooltips keep
    // the whole story); never cut off or ellipsised
    int over = 130 + 10 + 52 + 2 + 76 + 10 + 52 + 1 + 52 + 1 + 56 + 10 + (loopChip.isVisible() ? 130 : 0) + 28 + 1 + 28 + 1 + 40 + 10 + 64 + 6 + 110 + 6 + 76
               - bar.getWidth();
    const int patternW = 130 - juce::jlimit (0, 50, over);
    over -= 130 - patternW;
    const bool shortAuto = over > 0;
    over -= shortAuto ? 46 : 0;
    const bool shortBars = over > 0;
    automation.setButtonText (shortAuto ? "+ Lane" : "+ Automation");
    moreBars.setButtonText (shortBars ? "+8" : "+ 8 bars");
    place (pattern, patternW, 10);
    place (snapButton, 52, 2);
    place (snapSize, 76, 10);
    place (draw, 52, 1);
    place (slice, 52, 1);
    place (select, 56, 10);
    place (loopChip, 120, 10);
    place (zoomOut, 28, 1);
    place (zoomIn, 28, 1);
    place (fitButton, 40, 10);
    place (followButton, 64, 6);
    place (automation, shortAuto ? 64 : 110, 6);
    place (moreBars, shortBars ? 36 : 76, 6);
    overview.setBounds (r.removeFromTop (22).reduced (Playlist::TLW, 2).withTrimmedRight (-Playlist::TLW + 8));
    grid.setBounds (r);
}

// ---------------------------------------------------------------------------------------------
double PlaylistWindow::Overview::total() const
{
    const auto& S = owner.state.project();
    return std::max (16.0, std::max (js::toNumber (S, "bars") * 16, model::songLen (S)));
}

void PlaylistWindow::Overview::paint (juce::Graphics& g)
{
    const auto& S = owner.state.project();
    const float W = static_cast<float> (getWidth()), H = static_cast<float> (getHeight());
    g.setColour (juce::Colour (0xff15181d));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
    const double T = total();
    const int n = std::max (1, js::get (S, "tracks").isArray() ? js::get (S, "tracks").getArray()->size() : 1);
    if (auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
        {
            if (! model::clipOk (S, k))
                continue;
            juce::Colour c = mint;
            if (js::truthy (js::get (k, "a")))
                c = juce::Colour (0xffff8fc8);
            else if (const auto p = model::pat (S, js::get (k, "p")); js::get (p, "color").isString())
                c = hex (js::get (p, "color").toString());
            const float x = static_cast<float> (js::toNumber (k, "s") / T) * W, w = std::max (1.5f, static_cast<float> (model::clipLen (S, k) / T) * W);
            const float y = 2 + static_cast<float> (js::toNumber (k, "t")) * (H - 4) / n;
            g.setColour (c.withAlpha (.8f));
            g.fillRect (x, y, w, std::max (1.0f, (H - 4) / n - 1));
        }
    // the part on screen
    const float bx = static_cast<float> (owner.grid.viewStart() / T) * W, bw = std::max (6.0f, static_cast<float> (owner.grid.viewSteps() / T) * W);
    g.setColour (juce::Colours::white.withAlpha (.1f));
    g.fillRoundedRectangle (bx, 0, bw, H, 3);
    g.setColour (juce::Colours::white.withAlpha (.5f));
    g.drawRoundedRectangle (bx + .5f, .5f, bw - 1, H - 1, 3, 1);
}

void PlaylistWindow::Overview::mouseDown (const juce::MouseEvent& e)
{
    const double T = total(), s = e.x / static_cast<double> (getWidth()) * T;
    const double a = owner.grid.viewStart(), len = owner.grid.viewSteps();
    if (s >= a && s <= a + len)
        grab = s - a;
    else
    {
        // a click outside the box jumps there (the box centred on it)
        grab = len / 2;
        owner.grid.showFrom (std::max (0.0, s - grab));
    }
}

void PlaylistWindow::Overview::mouseDrag (const juce::MouseEvent& e)
{
    const double s = e.x / static_cast<double> (getWidth()) * total();
    owner.grid.showFrom (std::max (0.0, s - grab));
}

void PlaylistWindow::Overview::mouseDoubleClick (const juce::MouseEvent&) { owner.grid.fit(); }

void PlaylistWindow::Overview::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    owner.grid.zoomBy (w.deltaY > 0 ? 1.15 : 1 / 1.15);
}
} // namespace bb::ui
