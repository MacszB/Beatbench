#include "ui/SettingsPanel.h"
#include "ui/AssistantSettings.h"
#include "ui/AboutWindows.h"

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
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 14));
        g.drawText (item.label, r.removeFromTop (28).withTrimmedTop (8), juce::Justification::topLeft, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        g.drawFittedText (item.help, r, juce::Justification::topLeft, 4, 1.0f);
        g.setColour (colours::line);
        g.drawHorizontalLine (getHeight() - 1, 0, static_cast<float> (getWidth()));
    }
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

// .seg: one button per option, the chosen one lit.
class Segmented final : public juce::Component
{
public:
    Segmented (model::Settings& s, const model::Settings::Item& it) : settings (s), item (it)
    {
        for (int i = 0; i < item.opts.size(); ++i)
        {
            auto* b = buttons.add (new juce::TextButton (item.opts[i].second));
            b->setClickingTogglesState (false);
            b->onClick = [this, i] { settings.set (item.key, item.opts[i].first); update(); };
            addAndMakeVisible (b);
        }
        update();
    }
    int idealWidth() const
    {
        int w = 0;
        for (auto* b : buttons)
            w += juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 13), b->getButtonText()) + 22;
        return w;
    }
    void update()
    {
        for (int i = 0; i < buttons.size(); ++i)
            buttons[i]->setToggleState (sameValue (settings.get (item.key), item.opts[i].first), juce::dontSendNotification);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        const double scale = static_cast<double> (r.getWidth()) / std::max (1, idealWidth());
        for (auto* b : buttons)
            b->setBounds (r.removeFromLeft (juce::roundToInt ((juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 13), b->getButtonText()) + 22) * scale)));
    }

private:
    model::Settings& settings;
    model::Settings::Item item;
    juce::OwnedArray<juce::TextButton> buttons;
};

// .sw: an on/off switch.
class Switch final : public juce::Component
{
public:
    Switch (model::Settings& s, juce::String k) : settings (s), key (std::move (k)) { setTitle (key); }
    void paint (juce::Graphics& g) override
    {
        const bool on = static_cast<bool> (settings.get (key));
        const auto r = getLocalBounds().removeFromRight (40).withSizeKeepingCentre (40, 22).toFloat();
        g.setColour (on ? accentOf (*this) : colours::bg3);
        g.fillRoundedRectangle (r, 11);
        g.setColour (on ? colours::bg0 : colours::dim);
        g.fillEllipse (on ? r.getRight() - 19 : r.getX() + 3, r.getY() + 3, 16, 16);
    }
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
        g.setColour (colours::ink);
        g.setFont (font (Face::interMedium, 13));
        g.drawText (model::Settings::format (item, settings.get (item.key)), getLocalBounds().removeFromRight (80), juce::Justification::centredRight, false);
    }
    void resized() override { slider.setBounds (getLocalBounds().withTrimmedRight (88)); }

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
    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 14));
        g.drawText (title, 0, 8, getWidth(), 20, juce::Justification::left, false);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        g.drawFittedText (help, juce::Rectangle<int> (0, 30, getWidth(), 40), juce::Justification::topLeft, 3, 1.0f);
    }
    void resized() override
    {
        int x = 0;
        for (auto* b : buttons)
        {
            const int w = juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 13), b->getButtonText()) + 28;
            b->setBounds (x, 74, w, 28);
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
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 18));
        g.drawText (text, getLocalBounds().withTrimmedTop (8), juce::Justification::topLeft, false);
    }

private:
    juce::String text;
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
        auto* b = sectionButtons.add (new juce::TextButton (sec.name));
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
        const int w = std::min (380, seg->idealWidth());
        return std::make_unique<Row> (copy, std::move (seg), w);
    }
    if (it.type == "seg")
    {
        auto seg = std::make_unique<Segmented> (settings, it);
        const int w = std::min (380, seg->idealWidth());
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
                                                 { "Reset all settings", [this] { settings.resetAll(); rebuild(); } } });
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
                                             std::vector<std::pair<juce::String, std::function<void()>>> { { "About Beatbench", [this] { showAbout (this); } },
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
        content.addAndMakeVisible (rows.add (new Heading ("No matching settings")));
    for (int i = 0; i < sectionButtons.size(); ++i)
        sectionButtons[i]->setToggleState (q.isEmpty() && settings.sections()[static_cast<size_t> (i)].id == section, juce::dontSendNotification);
    resized();
    repaint();
}

juce::Rectangle<int> SettingsPanel::dialogBounds() const
{
    return getLocalBounds().withSizeKeepingCentre (std::min (880, getWidth() - 40), std::min (620, getHeight() - 40));
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.45f)); // the page behind is dimmed
    const auto d = dialogBounds().toFloat();
    g.setColour (colours::bg2);
    g.fillRoundedRectangle (d, 12);
    g.setColour (colours::line);
    g.drawRoundedRectangle (d, 12, 1);
    g.setColour (colours::bg1);
    g.fillRoundedRectangle (d.withWidth (210), 12);
    g.fillRect (d.withWidth (210).withTrimmedLeft (190));
    g.setColour (colours::ink);
    g.setFont (font (Face::groteskBold, 18));
    g.drawText ("Settings", d.withWidth (210).withHeight (52).reduced (18, 0), juce::Justification::centredLeft, false);
}

void SettingsPanel::resized()
{
    const auto d = dialogBounds();
    auto side = d.withWidth (210).reduced (12, 0).withTrimmedTop (52);
    search.setBounds (side.removeFromTop (32));
    side.removeFromTop (10);
    for (auto* b : sectionButtons)
    {
        b->setBounds (side.removeFromTop (32));
        side.removeFromTop (3);
    }
    auto main = d.withTrimmedLeft (210);
    closeButton.setBounds (main.removeFromTop (44).removeFromRight (44).reduced (8));
    viewport.setBounds (main.reduced (20, 0).withTrimmedBottom (16));
    const int w = viewport.getWidth() - viewport.getScrollBarThickness() - 4;
    int y = 0;
    for (auto* r : rows)
    {
        int h = r->getHeight();
        if (auto* row = dynamic_cast<Row*> (r))
            h = row->heightFor (w);
        else if (auto* list = dynamic_cast<ShortcutList*> (r))
            h = list->height();
        else if (auto* as = dynamic_cast<AssistantSettings*> (r))
            h = as->idealHeight();
        r->setBounds (0, y, w, h);
        y += h;
    }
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

void Toast::show (const juce::String& text, std::function<void()> undo)
{
    message = text;
    undoAction = std::move (undo);
    undoButton.setVisible (undoAction != nullptr);
    const int w = juce::GlyphArrangement::getStringWidthInt (font (Face::interRegular, 14), text) + 40 + (undoAction ? 80 : 0);
    if (auto* p = getParentComponent())
        setBounds (p->getLocalBounds().removeFromBottom (90).withSizeKeepingCentre (std::min (w, p->getWidth() - 40), 42));
    setVisible (true);
    toFront (false);
    repaint();
    startTimer (undoAction ? 6000 : 3200);
}

void Toast::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::bg3);
    g.fillRoundedRectangle (r, 9);
    g.setColour (colours::line.brighter (0.2f));
    g.drawRoundedRectangle (r, 9, 1);
    g.setColour (colours::ink);
    g.setFont (font (Face::interRegular, 14));
    g.drawText (message, getLocalBounds().reduced (18, 0).withTrimmedRight (undoButton.isVisible() ? 80 : 0), juce::Justification::centredLeft, true);
}

void Toast::resized() { undoButton.setBounds (getLocalBounds().removeFromRight (84).reduced (8, 7)); }

void Toast::timerCallback()
{
    stopTimer();
    setVisible (false);
}
} // namespace bb::ui
