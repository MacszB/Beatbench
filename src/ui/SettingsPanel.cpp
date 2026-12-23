#include "ui/SettingsPanel.h"
#include "ui/AssistantSettings.h"
#include "ui/AboutWindows.h"

#include <map>

namespace bb::ui
{
namespace
{
juce::Colour accentOf (const juce::Component& c)
{
    if (auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&c.getLookAndFeel()))
        return lf->accent();
    return juce::Colour (0xff5fd6bd);
}

bool sameValue (const juce::var& a, const juce::var& b) { return a.toString() == b.toString(); }

// One setting: its label and help on the left, its control on the right (.srow).
class Row final : public juce::Component
{
public:
    Row (const model::Settings::Item& it, std::unique_ptr<juce::Component> ctl, int ctlWidth)
        : item (it), control (std::move (ctl)), controlWidth (ctlWidth)
    {
        if (control != nullptr)
            addAndMakeVisible (*control);
    }
    int heightFor (int width) const
    {
        if (item.type == "note")
            return 44;
        const int textW = width - controlWidth - 24;
        const auto helpH = item.help.isEmpty() ? 0 : juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (font (Face::interRegular, 13), item.help) / std::max (80, textW))) * 18;
        return std::max (48, 30 + helpH + 8);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().withTrimmedRight (controlWidth + 16);
        if (item.type == "note")
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 13));
            g.drawFittedText (item.text, getLocalBounds().reduced (0, 6), juce::Justification::topLeft, 3, 1.0f);
            return;
        }
        if (isMouseOver (true)) // the row under the mouse lifts a little
        {
            g.setColour (juce::Colours::white.withAlpha (.025f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().expanded (6, 0), 6);
        }
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 14));
        g.drawText (item.label, r.removeFromTop (28).withTrimmedTop (8), juce::Justification::topLeft, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        g.drawFittedText (item.help, r, juce::Justification::topLeft, 4, 1.0f);
        if (! last)
        {
            g.setColour (colours::line.withAlpha (.6f));
            g.drawHorizontalLine (getHeight() - 1, 0, static_cast<float> (getWidth()));
        }
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    bool last = false; // the card's last row: no line under it
    void resized() override
    {
        if (control != nullptr)
            control->setBounds (getLocalBounds().removeFromRight (controlWidth).withTrimmedTop (8).withHeight (30));
    }

private:
    model::Settings::Item item;
    std::unique_ptr<juce::Component> control;
    int controlWidth;
};

// .seg: the options side by side in one rounded control, the chosen one lit (no squeezed text: it is
// as wide as its words)
class Segmented final : public juce::Component
{
public:
    Segmented (model::Settings& s, const model::Settings::Item& it) : settings (s), item (it)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTitle (item.label);
    }
    static juce::Font face() { return font (Face::interMedium, 13); }
    int optionWidth (int i) const { return juce::GlyphArrangement::getStringWidthInt (face(), item.opts[i].second) + 26; }
    int idealWidth() const
    {
        int w = 4;
        for (int i = 0; i < item.opts.size(); ++i)
            w += optionWidth (i);
        return w;
    }
    void update() { repaint(); }
    juce::Rectangle<float> optionBounds (int i) const
    {
        auto r = getLocalBounds().toFloat().reduced (2);
        const double scale = (r.getWidth()) / std::max (1, idealWidth() - 4);
        for (int k = 0; k < i; ++k)
            r.removeFromLeft (static_cast<float> (optionWidth (k) * scale));
        return r.withWidth (static_cast<float> (optionWidth (i) * scale));
    }
    void paint (juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        g.setColour (colours::bg0.withAlpha (.8f));
        g.fillRoundedRectangle (box, 8);
        g.setColour (colours::line);
        g.drawRoundedRectangle (box.reduced (.5f), 8, 1);
        const auto acc = accentOf (*this);
        g.setFont (face());
        for (int i = 0; i < item.opts.size(); ++i)
        {
            const auto r = optionBounds (i);
            const bool on = sameValue (settings.get (item.key), item.opts[i].first);
            if (on)
            {
                g.setColour (acc.withAlpha (.22f));
                g.fillRoundedRectangle (r, 6);
                g.setColour (acc.withAlpha (.6f));
                g.drawRoundedRectangle (r.reduced (.5f), 6, 1);
            }
            else if (i == hover)
            {
                g.setColour (juce::Colours::white.withAlpha (.06f));
                g.fillRoundedRectangle (r, 6);
            }
            g.setColour (on ? colours::ink : colours::ink.withAlpha (.72f));
            g.drawText (item.opts[i].second, r, juce::Justification::centred, true);
        }
    }
    int optionAt (juce::Point<int> p) const
    {
        for (int i = 0; i < item.opts.size(); ++i)
            if (optionBounds (i).contains (p.toFloat()))
                return i;
        return -1;
    }
    void mouseMove (const juce::MouseEvent& e) override { if (const int h = optionAt (e.getPosition()); h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (const int i = optionAt (e.getPosition()); i >= 0)
        {
            settings.set (item.key, item.opts[i].first);
            repaint();
        }
    }

private:
    model::Settings& settings;
    model::Settings::Item item;
    int hover = -1;
};

// .sw: an on/off switch.
class Switch final : public juce::Component
{
public:
    Switch (model::Settings& s, juce::String k) : settings (s), key (std::move (k)) { setTitle (key); }
    void paint (juce::Graphics& g) override
    {
        const bool on = static_cast<bool> (settings.get (key));
        const auto r = getLocalBounds().removeFromRight (42).withSizeKeepingCentre (42, 24).toFloat();
        g.setColour (on ? accentOf (*this) : (isMouseOver() ? colours::bg3.brighter (.15f) : colours::bg3));
        g.fillRoundedRectangle (r, 12);
        if (! on)
        {
            g.setColour (colours::line);
            g.drawRoundedRectangle (r.reduced (.5f), 12, 1);
        }
        g.setColour (on ? colours::bg0 : colours::ink.withAlpha (.75f));
        g.fillEllipse (on ? r.getRight() - 21 : r.getX() + 3, r.getY() + 3, 18, 18);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override
    {
        settings.set (key, ! static_cast<bool> (settings.get (key)));
        repaint();
    }

private:
    model::Settings& settings;
    juce::String key;
};

// .rng: a slider with its value as text.
class Range final : public juce::Component
{
public:
    Range (model::Settings& s, const model::Settings::Item& it) : settings (s), item (it)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange (item.min, item.max, item.step);
        slider.setValue (static_cast<double> (settings.get (item.key)), juce::dontSendNotification);
        slider.onValueChange = [this] { settings.set (item.key, slider.getValue()); repaint(); };
        addAndMakeVisible (slider);
    }
    void paint (juce::Graphics& g) override
    {
        // the value in a small pill beside the slider
        const auto pill = getLocalBounds().removeFromRight (80).withSizeKeepingCentre (80, 24).toFloat();
        g.setColour (colours::bg0.withAlpha (.7f));
        g.fillRoundedRectangle (pill, 12);
        g.setColour (colours::ink);
        g.setFont (font (Face::interMedium, 13));
        g.drawText (model::Settings::format (item, settings.get (item.key)), pill, juce::Justification::centred, false);
    }
    void resized() override { slider.setBounds (getLocalBounds().withTrimmedRight (92)); }

private:
    model::Settings& settings;
    model::Settings::Item item;
    juce::Slider slider;
};

// .sws: the accent colours.
class Swatches final : public juce::Component
{
public:
    explicit Swatches (model::Settings& s) : settings (s) {}
    void paint (juce::Graphics& g) override
    {
        const auto chosen = settings.get ("accent").toString();
        int x = getWidth() - static_cast<int> (settings.accents().size()) * 34;
        for (auto& a : settings.accents())
        {
            const auto r = juce::Rectangle<float> (static_cast<float> (x) + 4, 3, 24, 24);
            g.setColour (juce::Colour::fromString ("ff" + a.color.substring (1)));
            g.fillEllipse (r);
            if (a.id == chosen)
            {
                g.setColour (colours::ink);
                g.drawEllipse (r.expanded (2.5f), 2);
            }
            x += 34;
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = (e.x - (getWidth() - static_cast<int> (settings.accents().size()) * 34)) / 34;
        if (i >= 0 && i < static_cast<int> (settings.accents().size()))
        {
            settings.set ("accent", settings.accents()[static_cast<size_t> (i)].id);
            repaint();
        }
    }

private:
    model::Settings& settings;
};

// Shortcuts, as settings.js keysHTML: a group heading, then keys (kbd) and what they do.
class ShortcutList final : public juce::Component
{
public:
    ShortcutList (const model::Settings& s, juce::String q) : settings (s), query (std::move (q).toLowerCase()) { setSize (100, height()); }
    int height() const
    {
        int h = 0;
        for (auto& g : settings.shortcuts())
        {
            const auto n = std::count_if (g.list.begin(), g.list.end(), [&] (auto& k) { return matches (g.group, k); });
            if (n > 0)
                h += 34 + static_cast<int> (n) * 28;
        }
        return h + 8;
    }
    void paint (juce::Graphics& g) override
    {
        int y = 0;
        for (auto& grp : settings.shortcuts())
        {
            if (std::none_of (grp.list.begin(), grp.list.end(), [&] (auto& k) { return matches (grp.group, k); }))
                continue;
            g.setColour (colours::dim);
            g.setFont (font (Face::interSemiBold, 13));
            g.drawText (grp.group, 0, y + 12, getWidth(), 18, juce::Justification::left, false);
            y += 34;
            for (auto& k : grp.list)
            {
                if (! matches (grp.group, k))
                    continue;
                int x = 0;
                for (auto& key : k.keys)
                {
                    const int w = juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 12), key) + 14;
                    g.setColour (colours::bg3);
                    g.fillRoundedRectangle (static_cast<float> (x), static_cast<float> (y + 3), static_cast<float> (w), 21, 4);
                    g.setColour (colours::ink);
                    g.setFont (font (Face::interMedium, 12));
                    g.drawText (key, x, y + 3, w, 21, juce::Justification::centred, false);
                    x += w + 4;
                }
                g.setColour (colours::ink);
                g.setFont (font (Face::interRegular, 13));
                g.drawText (k.what, std::max (x + 8, 170), y, getWidth() - std::max (x + 8, 170), 28, juce::Justification::centredLeft, true);
                y += 28;
            }
        }
    }

private:
    bool matches (const juce::String& group, const model::Settings::Shortcut& k) const
    {
        return query.isEmpty() || (group + " " + k.keys.joinIntoString (" ") + " " + k.what).toLowerCase().contains (query);
    }
    const model::Settings& settings;
    juce::String query;
};

// A label and help with one or more buttons (Start over, Output device).
class ActionsRow final : public juce::Component
{
public:
    ActionsRow (juce::String t, juce::String h, std::vector<std::pair<juce::String, std::function<void()>>> actions)
        : title (std::move (t)), help (std::move (h))
    {
        for (auto& [name, fn] : actions)
        {
            auto* b = buttons.add (new juce::TextButton (name));
            b->onClick = fn;
            addAndMakeVisible (b);
        }
        setSize (100, 110);
    }
    bool last = false; // the card's last row: no line under it
    int buttonWidth (const juce::TextButton& b) const { return juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 14), b.getButtonText()) + 30; }
    int buttonsWidth() const
    {
        int w = 0;
        for (auto* b : buttons)
            w += buttonWidth (*b) + 8;
        return w;
    }
    bool inlineAt (int width) const { return width - buttonsWidth() >= 300; } // the buttons on the right, as other rows' controls
    int heightFor (int width) const
    {
        const int textW = inlineAt (width) ? width - buttonsWidth() - 16 : width;
        const int lines = std::max (1, juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (font (Face::interRegular, 13), help) / std::max (80, textW))));
        return inlineAt (width) ? std::max (56, 38 + lines * 18) : 30 + lines * 18 + 44;
    }
    void paint (juce::Graphics& g) override
    {
        const int textW = inlineAt (getWidth()) ? getWidth() - buttonsWidth() - 16 : getWidth();
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 14));
        g.drawText (title, 0, 8, textW, 20, juce::Justification::left, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        g.drawFittedText (help, juce::Rectangle<int> (0, 30, textW, 54), juce::Justification::topLeft, 3, 1.0f);
        if (! last)
        {
            g.setColour (colours::line.withAlpha (.6f));
            g.drawHorizontalLine (getHeight() - 1, 0, static_cast<float> (getWidth()));
        }
    }
    void resized() override
    {
        const bool side = inlineAt (getWidth());
        int x = side ? getWidth() - buttonsWidth() + 8 : 0;
        for (auto* b : buttons)
        {
            const int w = buttonWidth (*b);
            b->setBounds (x, side ? 9 : getHeight() - 40, w, 30);
            x += w + 8;
        }
    }

private:
    juce::String title, help;
    juce::OwnedArray<juce::TextButton> buttons;
};

class Heading final : public juce::Component
{
public:
    explicit Heading (juce::String t) : text (std::move (t)) { setSize (100, 40); }
    void paint (juce::Graphics& g) override
    {
        // (in search results: the section each match is from)
        g.setColour (colours::dim);
        g.setFont (font (Face::interSemiBold, 12));
        g.drawText (text.toUpperCase(), getLocalBounds().withTrimmedTop (14), juce::Justification::topLeft, false);
    }

private:
    juce::String text;
};

// what each section is about, under its name
juce::String sectionText (const juce::String& id)
{
    static const std::map<juce::String, juce::String> t {
        { "ui", "How Beatbench looks and talks to you: the accent colour, hints, animations, note names and meters." },
        { "audio", "Your audio device and engine, the metronome, and sounds while you edit." },
        { "rec", "Count-in, timing, the microphone and how new vocal tracks start out." },
        { "smp", "Your own sounds: hearing them, importing them and how the sampler treats them." },
        { "edit", "How knobs respond, following the playhead, and the defaults for new patterns and projects." },
        { "asst", "Who answers in the assistant, how long its answers are and whether it searches the web." },
        { "exp", "Quality and format when you export a song." },
        { "store", "Backups, the space Beatbench uses, and starting over." },
        { "keys", "Every keyboard shortcut, by where it works." },
        { "plug", "VST3 instruments and effects: where Beatbench looks and what it found." },
        { "about", "Version, credits and the open-source licences." } };
    const auto it = t.find (id);
    return it != t.end() ? it->second : juce::String();
}

// a small line icon for each section (16 x 16, drawn as strokes)
juce::Path sectionIcon (const juce::String& id)
{
    static const std::map<juce::String, const char*> svg {
        { "ui", "M2 3h12v8H2z M6 14h4 M8 11v3" },
        { "audio", "M2 6h3l4-3v10l-4-3H2z M11 5.5Q13 8 11 10.5 M12.5 4Q15.5 8 12.5 12" },
        { "rec", "M6 2h4v7H6z M4 7.5Q4 11.5 8 11.5Q12 11.5 12 7.5 M8 11.5v3 M6 14.5h4" },
        { "smp", "M1 8h2l1.5-4 2 8 2-10 2 9 1.5-3H15" },
        { "edit", "M3 13l1-3.5 7-7 2.5 2.5-7 7z M9.5 4l2.5 2.5" },
        { "asst", "M8 1.5l1.5 4.5 4.5 1.5-4.5 1.5L8 13.5 6.5 9 2 7.5 6.5 6z" },
        { "exp", "M8 2v8 M5 5l3-3 3 3 M3 10v4h10v-4" },
        { "store", "M3 2.5h10v11H3z M5.5 2.5v4h5v-4 M5.5 10h5" },
        { "keys", "M1.5 4.5h13v7h-13z M4 7h1 M7.5 7h1 M11 7h1 M5 9.5h6" },
        { "plug", "M6 1.5v3.5 M10 1.5v3.5 M4 5h8v2.5Q12 11 8 11Q4 11 4 7.5z M8 11v3.5" },
        { "about", "M8 1.5Q14.5 1.5 14.5 8Q14.5 14.5 8 14.5Q1.5 14.5 1.5 8Q1.5 1.5 8 1.5z M8 7v4.5 M8 4.5v1" } };
    const auto it = svg.find (id);
    return it != svg.end() ? juce::Drawable::parseSVGPath (it->second) : juce::Path();
}

// a sidebar entry: icon and name; hover lights it, the open section has an accent bar
class NavItem final : public juce::Component
{
public:
    NavItem (juce::String id_, juce::String name_) : id (std::move (id_)), name (std::move (name_)), icon (sectionIcon (id))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTitle (name);
    }
    std::function<void()> onClick;
    void setSelected (bool s) { if (s != selected) { selected = s; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const auto acc = accentOf (*this);
        if (selected || isMouseOver())
        {
            g.setColour (selected ? acc.withAlpha (.14f) : juce::Colours::white.withAlpha (.04f));
            g.fillRoundedRectangle (r, 7);
        }
        if (selected)
        {
            g.setColour (acc);
            g.fillRoundedRectangle (r.withWidth (3).reduced (0, 7), 1.5f);
        }
        const auto ib = r.removeFromLeft (38).withSizeKeepingCentre (16, 16);
        g.setColour (selected ? acc : colours::dim);
        g.strokePath (icon, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      icon.getTransformToScaleToFit (ib, true));
        g.setColour (selected ? colours::ink : colours::ink.withAlpha (.8f));
        g.setFont (font (selected ? Face::interSemiBold : Face::interMedium, 14));
        g.drawText (name, r, juce::Justification::centredLeft, true);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (onClick && getLocalBounds().contains (e.getPosition()))
            onClick();
    }

private:
    juce::String id, name;
    juce::Path icon;
    bool selected = false;
};

// the rounded panel a section's settings sit on
class Card final : public juce::Component
{
public:
    Card() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::bg1.withAlpha (.75f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 10);
        g.setColour (colours::line.withAlpha (.7f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (.5f), 10, 1);
    }
};
} // namespace

// ---------------------------------------------------------------------------
SettingsPanel::SettingsPanel (model::Settings& s) : settings (s)
{
    search.setTextToShowWhenEmpty ("Search settings", colours::dim);
    search.setFont (font (Face::interRegular, 14));
    search.setIndents (10, 7);
    search.onTextChange = [this] { rebuild(); };
    search.onEscapeKey = [this] { if (search.isEmpty()) { if (onClose) onClose(); } else search.clear(), rebuild(); };
    addAndMakeVisible (search);
    for (auto& sec : settings.sections())
    {
        auto* b = new NavItem (sec.id, sec.name);
        sectionButtons.add (b);
        b->onClick = [this, id = sec.id] { search.clear(); showSection (id); };
        addAndMakeVisible (b);
    }
    closeButton.setTooltip ("Close (Esc)");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    setWantsKeyboardFocus (true);
    rebuild();
}

void SettingsPanel::showSection (const juce::String& id)
{
    section = id;
    rebuild();
}

void SettingsPanel::refresh() { rebuild(); }

std::unique_ptr<juce::Component> SettingsPanel::makeRow (const model::Settings::Item& it)
{
    if (it.key == "research")
    {
        // the desktop app searches with Gemini too
        auto copy = it;
        copy.help = "With Claude or Gemini: looks up artists and songs you mention";
        auto seg = std::make_unique<Segmented> (settings, copy);
        const int w = std::min (440, seg->idealWidth());
        return std::make_unique<Row> (copy, std::move (seg), w);
    }
    if (it.type == "seg")
    {
        auto seg = std::make_unique<Segmented> (settings, it);
        const int w = std::min (440, seg->idealWidth());
        return std::make_unique<Row> (it, std::move (seg), w);
    }
    if (it.type == "toggle")
        return std::make_unique<Row> (it, std::make_unique<Switch> (settings, it.key), 60);
    if (it.type == "range")
        return std::make_unique<Row> (it, std::make_unique<Range> (settings, it), 300);
    if (it.type == "swatch")
        return std::make_unique<Row> (it, std::make_unique<Swatches> (settings), 180);
    if (it.type == "note")
        return std::make_unique<Row> (model::Settings::Item { it.sec, {}, {}, {}, "note", "To make everything bigger or smaller, change Windows' display scaling (Settings > Display)." }, nullptr, 0);
    if (it.type == "outputs")
        return std::make_unique<ActionsRow> ("Audio device", "Driver (ASIO or Windows audio), device, sample rate and buffer size",
                                             std::vector<std::pair<juce::String, std::function<void()>>> { { "Audio settings...", [this] { if (onAudioSettings) onAudioSettings(); } } });
    if (it.type == "resets")
        return std::make_unique<ActionsRow> ("Start over", "Put the windows back where they start, or put every setting back to its default.",
                                             std::vector<std::pair<juce::String, std::function<void()>>> {
                                                 { "Reset the window layout", [this] { if (onResetLayout) onResetLayout(); } },
                                                 { "Reset all settings", [this]
                                                   {
                                                       // every setting back to its default: asked first (it can't be undone)
                                                       juce::Component::SafePointer<SettingsPanel> self (this);
                                                       juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Reset all settings?",
                                                           "Every setting goes back to its default: audio, recording, the assistant, shortcuts and the rest. Your projects and sounds stay.",
                                                           "Reset", "Cancel", this, juce::ModalCallbackFunction::create ([self] (int ok)
                                                           {
                                                               if (self != nullptr && ok == 1)
                                                               {
                                                                   self->settings.resetAll();
                                                                   self->rebuild();
                                                               }
                                                           }));
                                                   } } });
    if (it.type == "keys")
        return std::make_unique<ShortcutList> (settings, search.getText().trim());
    if (it.type == "plugins")
    {
        auto p = std::make_unique<PluginsPanel> (settings, pluginHost);
        p->onHeightChange = [this] { resized(); };
        return p;
    }
    if (it.type == "about")
        return std::make_unique<ActionsRow> ("About Beatbench", "Beatbench native " BB_VERSION_STRING ". Made with JUCE. Every open-source component and its licence is listed, "
                                             "and THIRD_PARTY_NOTICES.txt sits next to the program.",
                                             std::vector<std::pair<juce::String, std::function<void()>>> { { "Check for updates", [this] { if (onCheckUpdates) onCheckUpdates(); } },
                                                                                                           { "About Beatbench", [this] { showAbout (this); } },
                                                                                                           { "Open-source licences", [this] { showLicences (this); } } });
    // mics, presets, storage, libtools: their features come in later phases
    return {};
}

void SettingsPanel::rebuild()
{
    rows.clear();
    content.removeAllChildren();
    const auto q = search.getText().trim();
    const auto words = juce::StringArray::fromTokens (q.toLowerCase(), " ", "");
    const auto matches = [&words] (const model::Settings::Item& it)
    {
        const auto hay = (it.label + " " + it.help + " " + it.text + " " + it.key + " " + it.type).toLowerCase();
        for (auto& w : words)
            if (w.isNotEmpty() && ! hay.contains (w))
                return false;
        return true;
    };
    for (auto& sec : settings.sections())
    {
        if (q.isEmpty() && sec.id != section)
            continue;
        bool any = false;
        for (auto& it : settings.items())
        {
            if (it.sec != sec.id || (q.isNotEmpty() && ! matches (it)))
                continue;
            auto row = makeRow (it);
            if (row == nullptr)
                continue;
            if (! any)
            {
                if (q.isNotEmpty())
                    content.addAndMakeVisible (rows.add (new Heading (sec.name)));
                any = true;
                // the provider, its key and model come first (native: the web app has Claude built in)
                if (sec.id == "asst")
                {
                    auto* a = new AssistantSettings (settings);
                    a->onChange = [this] { resized(); if (onAssistantChange) onAssistantChange(); };
                    content.addAndMakeVisible (rows.add (a));
                }
            }
            content.addAndMakeVisible (rows.add (row.release()));
        }
    }
    if (rows.isEmpty())
        content.addAndMakeVisible (rows.add (new Heading ("No settings match \"" + q + "\"")));
    for (int i = 0; i < sectionButtons.size(); ++i)
        if (auto* n = dynamic_cast<NavItem*> (sectionButtons[i]))
            n->setSelected (q.isEmpty() && settings.sections()[static_cast<size_t> (i)].id == section);
    resized();
    repaint();
}

juce::Rectangle<int> SettingsPanel::dialogBounds() const
{
    return getLocalBounds().withSizeKeepingCentre (std::min (960, getWidth() - 40), std::min (680, getHeight() - 40));
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.5f)); // the page behind is dimmed
    const auto d = dialogBounds().toFloat();
    {
        juce::Path shape;
        shape.addRoundedRectangle (d, 14);
        juce::DropShadow (juce::Colours::black.withAlpha (.55f), 36, { 0, 12 }).drawForPath (g, shape);
    }
    g.setColour (colours::bg2);
    g.fillRoundedRectangle (d, 14);
    // the sidebar
    g.setColour (colours::bg1);
    g.fillRoundedRectangle (d.withWidth (sideW), 14);
    g.fillRect (d.withWidth (sideW).withTrimmedLeft (sideW - 20));
    g.setColour (colours::line.withAlpha (.8f));
    g.drawVerticalLine (static_cast<int> (d.getX()) + sideW, d.getY(), d.getBottom());
    g.drawRoundedRectangle (d, 14, 1);
    g.setColour (colours::ink);
    g.setFont (font (Face::groteskBold, 20));
    g.drawText ("Settings", d.withWidth (sideW).withHeight (58).reduced (20, 0), juce::Justification::centredLeft, false);
    g.setColour (colours::dim.withAlpha (.8f));
    g.setFont (font (Face::interRegular, 12));
    g.drawText ("Changes save as you make them", d.withWidth (sideW).removeFromBottom (40).reduced (20, 0), juce::Justification::centredLeft, true);
    // the open section's name and what it is about (or the search)
    auto head = d.withTrimmedLeft (sideW).withHeight (headH).reduced (28, 0).withTrimmedTop (18);
    const auto q = search.getText().trim();
    juce::String title, text;
    if (q.isNotEmpty())
    {
        title = "Search";
        text = "Settings that match \"" + q + "\"";
    }
    else
        for (auto& sec : settings.sections())
            if (sec.id == section)
            {
                title = sec.name;
                text = sectionText (sec.id);
            }
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 22));
    g.drawText (title, head.removeFromTop (32), juce::Justification::centredLeft, true);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 13));
    g.drawFittedText (text, head.toNearestInt().withTrimmedRight (40), juce::Justification::topLeft, 2, 1.0f);
}

void SettingsPanel::resized()
{
    const auto d = dialogBounds();
    auto side = d.withWidth (sideW).reduced (12, 0).withTrimmedTop (58).withTrimmedBottom (44);
    search.setBounds (side.removeFromTop (34));
    side.removeFromTop (12);
    const int itemH = juce::jlimit (28, 36, side.getHeight() / std::max (1, sectionButtons.size()) - 2);
    for (auto* b : sectionButtons)
    {
        b->setBounds (side.removeFromTop (itemH));
        side.removeFromTop (2);
    }
    auto main = d.withTrimmedLeft (sideW);
    closeButton.setBounds (main.withHeight (52).removeFromRight (52).reduced (12));
    viewport.setBounds (main.withTrimmedTop (headH).reduced (16, 0).withTrimmedBottom (16));
    // the rows sit on cards: a run of rows is one card; a heading (search results) starts a new one
    for (auto* c : cards)
        content.removeChildComponent (c);
    cards.clear();
    const int pad = 14, w = viewport.getWidth() - viewport.getScrollBarThickness() - 4, inner = w - 2 * pad - 12;
    int y = 4, cardTop = -1;
    const auto closeCard = [&]
    {
        if (cardTop < 0)
            return;
        auto* c = cards.add (new Card());
        content.addAndMakeVisible (c, 0); // (behind the rows)
        c->setBounds (12, cardTop, w - 12, y - cardTop + 6);
        y += 18;
        cardTop = -1;
    };
    for (int i = 0; i < rows.size(); ++i)
    {
        auto* r = rows[i];
        if (dynamic_cast<Heading*> (r) != nullptr)
        {
            closeCard();
            r->setBounds (14, y, w - 14, 36);
            y += 36;
            continue;
        }
        if (cardTop < 0)
        {
            cardTop = y;
            y += 6;
        }
        int h = r->getHeight();
        if (auto* row = dynamic_cast<Row*> (r))
        {
            h = row->heightFor (inner);
            row->last = i + 1 == rows.size() || dynamic_cast<Heading*> (rows[i + 1]) != nullptr;
        }
        else if (auto* act = dynamic_cast<ActionsRow*> (r))
        {
            h = act->heightFor (inner);
            act->last = i + 1 == rows.size() || dynamic_cast<Heading*> (rows[i + 1]) != nullptr;
        }
        else if (auto* list = dynamic_cast<ShortcutList*> (r))
            h = list->height();
        else if (auto* as = dynamic_cast<AssistantSettings*> (r))
            h = as->idealHeight();
        if (dynamic_cast<AssistantSettings*> (r) != nullptr)
            r->setBounds (pad, y, inner + 12, h); // (its own rows carry 12 px of padding: lined up with the rest)
        else
            r->setBounds (12 + pad, y, inner, h);
        y += h;
    }
    closeCard();
    content.setSize (w, y + 8);
}

bool SettingsPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (onClose)
            onClose();
        return true;
    }
    return false;
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! dialogBounds().contains (e.getPosition()) && onClose)
        onClose();
}

// ---------------------------------------------------------------------------
Toast::Toast()
{
    undoButton.onClick = [this] { if (undoAction) undoAction(); setVisible (false); };
    addChildComponent (undoButton);
    setInterceptsMouseClicks (false, true);
}

void Toast::show (const juce::String& text, std::function<void()> undo, const juce::String& actionName)
{
    message = text;
    undoAction = std::move (undo);
    undoButton.setButtonText (actionName);
    undoButton.setVisible (undoAction != nullptr);
    const int w = juce::GlyphArrangement::getStringWidthInt (font (Face::interRegular, 14), text) + 40 + (undoAction ? 80 : 0);
    if (auto* p = getParentComponent())
        setBounds (p->getLocalBounds().removeFromBottom (90).withSizeKeepingCentre (std::min (w, p->getWidth() - 40), 42));
    setVisible (true);
    toFront (false);
    repaint();
    startTimer (std::max (undoAction ? 6000 : 3200, 60 * text.length()));
}

void Toast::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::bg3);
    g.fillRoundedRectangle (r, 10);
    g.setColour (colours::line.brighter (0.2f));
    g.drawRoundedRectangle (r, 10, 1);
    g.setColour (accentOf (*this)); // an accent edge on the left
    g.fillRoundedRectangle (r.withWidth (3).reduced (0, 10).translated (8, 0), 1.5f);
    g.setColour (colours::ink);
    g.setFont (font (Face::interRegular, 14));
    g.drawText (message, getLocalBounds().reduced (20, 0).withTrimmedRight (undoButton.isVisible() ? 80 : 0), juce::Justification::centredLeft, true);
}

void Toast::resized() { undoButton.setBounds (getLocalBounds().removeFromRight (84).reduced (8, 7)); }

void Toast::timerCallback()
{
    stopTimer();
    setVisible (false);
}
} // namespace bb::ui
