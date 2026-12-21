#include "ui/MidiPanel.h"

#include "model/JsValue.h"

namespace bb::ui
{
namespace
{
juce::String noteName (int n)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1);
}
const int rowH = 34;
} // namespace

// One input device: its switch, name and activity light.
class MidiPanel::DeviceRow final : public juce::Component
{
public:
    DeviceRow (MidiPanel& o, const midi::LiveMidiInput::Device& d) : owner (o), dev (d)
    {
        on.setToggleState (d.enabled, juce::dontSendNotification);
        on.setTooltip ("Use " + d.name + " for live playing");
        on.onClick = [this]
        {
            juce::StringArray off;
            for (auto& x : owner.devices)
                if (x.id == dev.id ? ! on.getToggleState() : ! x.enabled)
                    off.add (x.id);
            for (auto& x : owner.devices)
                if (x.id == dev.id)
                    x.enabled = on.getToggleState();
            if (owner.onDevices)
                owner.onDevices (off);
        };
        addAndMakeVisible (on);
    }
    void paint (juce::Graphics& g) override
    {
        const auto t = owner.lit.count (dev.id) != 0 ? owner.lit.at (dev.id) : -1e9;
        const bool active = juce::Time::getMillisecondCounterHiRes() - t < 150;
        g.setColour (active ? juce::Colour (0xff5fd6bd) : juce::Colour (0xff2a2f38));
        g.fillEllipse (40.0f, getHeight() / 2.0f - 5, 10.0f, 10.0f);
        g.setColour (colours::ink.withAlpha (dev.enabled ? 1.0f : .5f));
        g.setFont (font (Face::interMedium, 13));
        g.drawText (dev.name, 60, 0, getWidth() - 200, getHeight(), juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 12));
        g.drawText (! dev.enabled ? juce::String ("Off") : dev.open ? juce::String ("Ready") : juce::String ("Could not be opened"), getWidth() - 140, 0, 130, getHeight(),
                    juce::Justification::centredRight, false);
    }
    void resized() override { on.setBounds (8, (getHeight() - 24) / 2, 28, 24); }
    MidiPanel& owner;
    midi::LiveMidiInput::Device dev;
    juce::ToggleButton on;
};

// One route: Input, MIDI channel, Keys, Transpose, Velocity, Bend, Target, and its buttons.
class MidiPanel::RouteRow final : public juce::Component
{
public:
    RouteRow (MidiPanel& o, int index) : owner (o), i (index)
    {
        const auto& r = owner.routes[static_cast<size_t> (i)];
        // inputs: the connected ones, and the route's own when it is not connected (shown offline)
        int id = 1;
        bool found = false;
        for (auto& d : owner.devices)
        {
            input.addItem (d.name, id);
            ids.add (d.id);
            names.add (d.name);
            if (d.id == r.device || (! found && d.name == r.deviceName))
            {
                input.setSelectedId (id, juce::dontSendNotification);
                found = true;
            }
            ++id;
        }
        if (! found)
        {
            input.addItem ((r.deviceName.isNotEmpty() ? r.deviceName : juce::String ("No input")) + " (offline)", id);
            ids.add (r.device);
            names.add (r.deviceName);
            input.setSelectedId (id, juce::dontSendNotification);
        }
        input.onChange = [this]
        {
            auto& rr = owner.routes[static_cast<size_t> (i)];
            rr.device = ids[input.getSelectedId() - 1];
            rr.deviceName = names[input.getSelectedId() - 1];
            owner.changed();
        };
        ch.addItem ("Any", 1);
        for (int c = 1; c <= 16; ++c)
            ch.addItem ("Channel " + juce::String (c), c + 1);
        ch.setSelectedId (r.channel + 1, juce::dontSendNotification);
        ch.onChange = [this] { owner.routes[static_cast<size_t> (i)].channel = ch.getSelectedId() - 1; owner.changed(); };
        for (int n = 0; n <= 127; ++n)
        {
            lo.addItem (noteName (n), n + 1);
            hi.addItem (noteName (n), n + 1);
        }
        lo.setSelectedId (r.lo + 1, juce::dontSendNotification);
        hi.setSelectedId (r.hi + 1, juce::dontSendNotification);
        lo.onChange = [this] { auto& rr = owner.routes[static_cast<size_t> (i)]; rr.lo = lo.getSelectedId() - 1; rr.hi = std::max (rr.hi, rr.lo); owner.changed(); };
        hi.onChange = [this] { auto& rr = owner.routes[static_cast<size_t> (i)]; rr.hi = hi.getSelectedId() - 1; rr.lo = std::min (rr.hi, rr.lo); owner.changed(); };
        for (int t = -48; t <= 48; ++t)
            tr.addItem (t == 0 ? juce::String ("None") : (t > 0 ? "+" : "") + juce::String (t) + " st", t + 49);
        tr.setSelectedId (r.transpose + 49, juce::dontSendNotification);
        tr.onChange = [this] { owner.routes[static_cast<size_t> (i)].transpose = tr.getSelectedId() - 49; owner.changed(); };
        const juce::StringArray vels { "lin", "soft", "hard", "fixed" };
        vel.addItemList ({ "As played", "Soft", "Hard", "Fixed" }, 1);
        vel.setTooltip ("Velocity: as played, Soft (a lighter touch), Hard (a firmer touch), or Fixed");
        tr.setTooltip ("Transpose: move what this input plays up or down, in semitones");
        ch.setTooltip ("The MIDI channel this route listens to: Any, or 1 to 16");
        vel.setSelectedId (vels.indexOf (r.velocity) + 1, juce::dontSendNotification);
        vel.onChange = [this, vels] { owner.routes[static_cast<size_t> (i)].velocity = vels[vel.getSelectedId() - 1]; owner.changed(); };
        // the pitch wheel's range: 0 (off) to 24 semitones up and down
        for (int b = 0; b <= 24; ++b)
            bend.addItem (b == 0 ? juce::String ("No bend") : juce::String::fromUTF8 ("\xc2\xb1") + juce::String (b) + " st", b + 1);
        bend.setSelectedId (juce::roundToInt (r.bendRange) + 1, juce::dontSendNotification);
        bend.setTooltip ("How far the pitch wheel bends notes, up and down");
        bend.onChange = [this] { owner.routes[static_cast<size_t> (i)].bendRange = bend.getSelectedId() - 1; owner.changed(); };
        target.addItem ("Selected channel", 1);
        targets.add ("sel");
        if (auto* chans = js::get (owner.S, "channels").getArray())
            for (auto& c : *chans)
                if (js::get (c, "type").toString() != "vocal")
                {
                    targets.add (js::get (c, "id").toString());
                    target.addItem (js::get (c, "name").toString(), targets.size());
                }
        target.setSelectedId (std::max (1, targets.indexOf (r.target) + 1), juce::dontSendNotification);
        target.onChange = [this] { owner.routes[static_cast<size_t> (i)].target = targets[target.getSelectedId() - 1]; owner.changed(); };
        learn.setButtonText (owner.learnRoute == i ? "Press two keys..." : "Learn split");
        learn.setTooltip ("Set the key range by pressing its lowest and highest key");
        learn.onClick = [this] { owner.learnRoute = owner.learnRoute == i ? -1 : i; owner.learnFirst = -1; owner.rebuild(); };
        dup.setTooltip ("Duplicate this route (for a layer: one keyboard playing two channels)");
        dup.onClick = [this] { owner.routes.insert (owner.routes.begin() + i + 1, owner.routes[static_cast<size_t> (i)]); owner.routes[static_cast<size_t> (i + 1)].id = juce::Uuid().toString(); owner.changed(); owner.rebuild(); };
        del.setTooltip ("Delete this route");
        del.onClick = [this] { owner.routes.erase (owner.routes.begin() + i); owner.changed(); owner.rebuild(); };
        for (auto* c : std::initializer_list<juce::Component*> { &input, &ch, &lo, &hi, &tr, &vel, &bend, &target, &learn, &dup, &del })
            addAndMakeVisible (c);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 4);
        const auto put = [&] (juce::Component& c, int w) { c.setBounds (r.removeFromLeft (w)); r.removeFromLeft (4); };
        put (input, 196);
        put (ch, 100);
        put (lo, 62);
        put (hi, 62);
        put (tr, 96);
        put (vel, 130);
        put (bend, 80);
        put (target, 140);
        put (learn, 110);
        put (dup, 30);
        put (del, 30);
    }
    MidiPanel& owner;
    int i;
    juce::ComboBox input, ch, lo, hi, tr, vel, bend, target;
    juce::StringArray ids, names, targets;
    juce::TextButton learn, dup { "+" }, del { "x" };
};

MidiPanel::MidiPanel()
{
    setWantsKeyboardFocus (true);
    view.setViewedComponent (&content, false);
    view.setScrollBarsShown (true, false);
    addAndMakeVisible (view);
    addRoute.onClick = [this]
    {
        midi::Route r;
        r.id = juce::Uuid().toString();
        if (! devices.empty())
        {
            r.device = devices.front().id;
            r.deviceName = devices.front().name;
        }
        routes.push_back (r);
        changed();
        rebuild();
    };
    panic.setTooltip ("Stops every note that is still sounding from MIDI");
    panic.onClick = [this] { if (onPanic) onPanic(); };
    close.onClick = [this] { if (onClose) onClose(); };
    quant.addItemList ({ "Record as played", "Record on 1/16 notes", "Record on 1/8 notes", "Record on 1/4 notes" }, 1);
    quant.setTooltip ("Snap recorded notes to the grid");
    quant.onChange = [this]
    {
        static const double q[] = { 0, 1, 2, 4 };
        if (onQuantize)
            onQuantize (q[std::max (0, quant.getSelectedId() - 1)]);
    };
    for (auto* c : std::initializer_list<juce::Component*> { &addRoute, &panic, &close, &quant })
        content.addAndMakeVisible (c);
    const auto head = [this] (juce::Label& l, const juce::String& t, bool small)
    {
        l.setText (t, juce::dontSendNotification);
        l.setFont (small ? font (Face::interRegular, 12) : font (Face::interSemiBold, 14));
        l.setColour (juce::Label::textColourId, small ? colours::dim : colours::ink);
        content.addAndMakeVisible (l);
    };
    head (inputsHead, "Inputs", false);
    head (routesHead, "Routes: which channel each input plays. With none, an input plays the selected channel.", false);
    for (auto t : { "Input", "MIDI channel", "Keys (lowest, highest)", "Transpose", "Velocity", "Bend", "Target" })
        head (*cols.add (new juce::Label()), t, true);
    head (recHead, "Recording", false);
    head (mapsHead, "Controller mappings", false);
    noMaps.setText ("None yet. Right-click a knob, fader, on/off light, the tempo or Play / Stop / Record and choose MIDI learn, then move a control on your controller.",
                    juce::dontSendNotification);
    noMaps.setColour (juce::Label::textColourId, colours::dim);
    noMaps.setFont (font (Face::interRegular, 13));
    content.addAndMakeVisible (noMaps);
    head (noInputs, "No MIDI inputs found. Connect a keyboard or interface; it shows up here.", true);
}

MidiPanel::~MidiPanel() { stopTimer(); }

void MidiPanel::open (const std::vector<midi::LiveMidiInput::Device>& d, const juce::var& project, double recQ)
{
    quant.setSelectedId (recQ >= 4 ? 4 : recQ >= 2 ? 3 : recQ >= 1 ? 2 : 1, juce::dontSendNotification);
    learnRoute = -1;
    refresh (d, project);
    setVisible (true);
    toFront (true);
    grabKeyboardFocus();
    startTimerHz (20);
}

void MidiPanel::refresh (const std::vector<midi::LiveMidiInput::Device>& d, const juce::var& project)
{
    devices = d;
    S = project;
    routes = midi::routesOf (S);
    rebuild();
}

void MidiPanel::changed()
{
    if (onRoutes)
        onRoutes (routes);
}

void MidiPanel::setMappings (std::vector<MappingRow> newMaps)
{
    maps = std::move (newMaps);
    mapRows.clear();
    for (int i = 0; i < static_cast<int> (maps.size()); ++i)
    {
        struct Row final : juce::Component
        {
            juce::Label text;
            juce::ComboBox mode;
            juce::TextButton forget { juce::CharPointer_UTF8 ("\xc3\x97") };
            void resized() override
            {
                auto r = getLocalBounds().reduced (4, 2);
                forget.setBounds (r.removeFromRight (28));
                r.removeFromRight (6);
                mode.setBounds (r.removeFromRight (130));
                text.setBounds (r);
            }
        };
        auto row = std::make_unique<Row>();
        row->text.setText (maps[static_cast<size_t> (i)].text, juce::dontSendNotification);
        row->text.setColour (juce::Label::textColourId, colours::ink);
        row->text.setFont (font (Face::interRegular, 13));
        const bool button = maps[static_cast<size_t> (i)].button;
        row->mode.addItem (button ? "Toggle" : "Absolute", 1);
        row->mode.addItem (button ? "Momentary" : "Relative (endless)", 2);
        const auto m = maps[static_cast<size_t> (i)].mode;
        row->mode.setSelectedId (m == "rel" || m == "momentary" ? 2 : 1, juce::dontSendNotification);
        row->mode.onChange = [this, i, button, cb = &row->mode]
        {
            if (onMappingMode)
                onMappingMode (i, button ? (cb->getSelectedId() == 2 ? "momentary" : "toggle") : (cb->getSelectedId() == 2 ? "rel" : "abs"));
        };
        row->forget.setTooltip ("Forget this mapping");
        row->forget.onClick = [this, i] { if (onForgetMapping) onForgetMapping (i); };
        for (auto* c : std::initializer_list<juce::Component*> { &row->text, &row->mode, &row->forget })
            row->addAndMakeVisible (c);
        content.addAndMakeVisible (*row);
        mapRows.push_back (std::move (row));
    }
    noMaps.setVisible (maps.empty());
    resized();
}

void MidiPanel::rebuild()
{
    rows.clear();
    for (auto& dv : devices)
        rows.push_back (std::make_unique<DeviceRow> (*this, dv));
    for (int i = 0; i < static_cast<int> (routes.size()); ++i)
        rows.push_back (std::make_unique<RouteRow> (*this, i));
    for (auto& r : rows)
        content.addAndMakeVisible (*r);
    resized();
    repaint();
}

void MidiPanel::noteSeen (const juce::String& deviceId)
{
    lit[deviceId] = juce::Time::getMillisecondCounterHiRes();
}

void MidiPanel::learnNote (int note)
{
    if (learnRoute < 0 || learnRoute >= static_cast<int> (routes.size()))
        return;
    if (learnFirst < 0)
    {
        learnFirst = note;
        return;
    }
    auto& r = routes[static_cast<size_t> (learnRoute)];
    r.lo = std::min (learnFirst, note);
    r.hi = std::max (learnFirst, note);
    learnRoute = -1;
    learnFirst = -1;
    changed();
    rebuild();
}

void MidiPanel::timerCallback()
{
    for (auto& r : rows)
        if (dynamic_cast<DeviceRow*> (r.get()) != nullptr)
            r->repaint();
}

juce::Rectangle<int> MidiPanel::box() const { return getLocalBounds().withSizeKeepingCentre (std::min (1120, getWidth() - 40), std::min (620, getHeight() - 40)); }

void MidiPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (.45f));
    const auto b = box();
    g.setColour (colours::bg1);
    g.fillRoundedRectangle (b.toFloat(), 12);
    g.setColour (colours::line);
    g.drawRoundedRectangle (b.toFloat().reduced (.5f), 12, 1);
    g.setColour (colours::ink);
    g.setFont (font (Face::groteskBold, 18));
    g.drawText ("MIDI", b.getX() + 20, b.getY() + 14, 300, 26, juce::Justification::centredLeft, false);
}

void MidiPanel::resized()
{
    const auto b = box();
    view.setBounds (b.reduced (16, 0).withTrimmedTop (48).withTrimmedBottom (12));
    const int W = view.getWidth() - 12;
    int y = 0;
    // inputs
    inputsHead.setBounds (0, y, W, 26);
    y += 30;
    for (auto& r : rows)
        if (dynamic_cast<DeviceRow*> (r.get()) != nullptr)
        {
            r->setBounds (0, y, W, rowH);
            y += rowH;
        }
    noInputs.setVisible (devices.empty());
    if (devices.empty())
    {
        noInputs.setBounds (0, y, W, 24);
        y += 30;
    }
    // routes
    y += 14;
    routesHead.setBounds (0, y, W, 26);
    // over the route rows' columns (RouteRow::resized: 4 in, widths 196 100 62+62 96 130 80 140, 4 apart)
    const int xs[] = { 8, 208, 312, 444, 544, 678, 762 }, ws[] = { 196, 100, 128, 96, 130, 80, 140 };
    for (int c = 0; c < cols.size(); ++c)
        cols[c]->setBounds (xs[c] - 3, y + 26, ws[c] + 6, 18);
    y += 46;
    for (auto& r : rows)
        if (dynamic_cast<RouteRow*> (r.get()) != nullptr)
        {
            r->setBounds (0, y, W, rowH + 4);
            y += rowH + 4;
        }
    addRoute.setBounds (4, y + 6, 130, 28);
    y += 46;
    // MIDI learn's mappings
    mapsHead.setBounds (0, y, W, 26);
    y += 30;
    if (mapRows.empty())
    {
        noMaps.setBounds (4, y, W - 8, 40);
        y += 46;
    }
    for (auto& r : mapRows)
    {
        r->setBounds (0, y, W, 32);
        y += 34;
    }
    y += 10;
    // recording and panic
    recHead.setBounds (0, y, W, 26);
    y += 30;
    quant.setBounds (4, y, 220, 28);
    panic.setBounds (236, y, 170, 28);
    y += 44;
    close.setBounds (W - 90, y, 90, 30);
    y += 40;
    content.setSize (W, y);
    content.repaint();
}

bool MidiPanel::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey && onClose)
        onClose();
    return true;
}

void MidiPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! box().contains (e.getPosition()) && onClose)
        onClose();
}
} // namespace bb::ui
