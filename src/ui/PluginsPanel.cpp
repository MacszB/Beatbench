#include "ui/PluginsPanel.h"

#include "ui/Theme.h"

namespace bb::ui
{
PluginsPanel::PluginsPanel (model::Settings& s, Host h) : settings (s), host (std::move (h))
{
    scan.setTooltip ("Looks for VST3 plug-ins that are new or changed. Each one is loaded on its own first, so one that crashes is only marked broken.");
    full.setTooltip ("Loads every plug-in again, also the ones already known");
    addFolder.setTooltip ("Another folder with VST3 plug-ins in it");
    scan.onClick = [this] { if (host.scan) host.scan (false); startTimerHz (5); };
    full.onClick = [this] { if (host.scan) host.scan (true); startTimerHz (5); };
    addFolder.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("A folder with VST3 plug-ins", juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File())
                return;
            auto mine = folders();
            mine.addIfNotAlreadyThere (f.getFullPathName());
            juce::Array<juce::var> a;
            for (auto& x : mine)
                a.add (x);
            settings.set ("pluginFolders", a);
            refresh();
        });
    };
    free.setTooltip ("Hundreds of free plug-ins, with picks for each genre");
    free.onClick = [this] { if (host.findFree) host.findFree(); };
    for (auto* b : { &free, &scan, &full, &addFolder })
        addAndMakeVisible (b);
    refresh();
    startTimerHz (5);
}

PluginsPanel::~PluginsPanel() { stopTimer(); }

juce::StringArray PluginsPanel::folders() const
{
    juce::StringArray out;
    if (auto* a = settings.get ("pluginFolders").getArray())
        for (auto& v : *a)
            out.add (v.toString());
    return out;
}

void PluginsPanel::refresh()
{
    removeButtons.clear();
    for (auto& f : folders())
    {
        auto* b = removeButtons.add (new juce::TextButton ("Remove"));
        b->setTooltip ("Stop looking in " + f);
        b->onClick = [this, f]
        {
            auto mine = folders();
            mine.removeString (f);
            juce::Array<juce::var> a;
            for (auto& x : mine)
                a.add (x);
            settings.set ("pluginFolders", a);
            juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<PluginsPanel> (this)] { if (sp != nullptr) sp->refresh(); });
        };
        addAndMakeVisible (b);
    }
    lines.clear();
    if (host.catalog != nullptr)
    {
        auto ins = host.catalog->instruments(), fx = host.catalog->effects();
        const auto by = [] (const juce::PluginDescription& a, const juce::PluginDescription& b) { return a.name.compareIgnoreCase (b.name) < 0; };
        std::sort (ins.begin(), ins.end(), by);
        std::sort (fx.begin(), fx.end(), by);
        for (auto& d : ins)
            lines.add ("I|" + d.name + "|" + d.manufacturerName);
        for (auto& d : fx)
            lines.add ("E|" + d.name + "|" + d.manufacturerName);
        for (auto& [p, why] : host.catalog->broken())
            lines.add ("B|" + juce::File (p).getFileNameWithoutExtension() + "|" + why);
    }
    const int h = 150 + (folders().size() + 2) * 22 + std::max (1, lines.size()) * 20 + 20;
    if (h != getHeight())
    {
        setSize (getWidth() > 0 ? getWidth() : 100, h);
        if (onHeightChange)
            onHeightChange();
    }
    resized();
    repaint();
}

void PluginsPanel::timerCallback()
{
    const bool now = host.scanning && host.scanning();
    scan.setEnabled (! now);
    full.setEnabled (! now);
    if (now || wasScanning)
        refresh();
    wasScanning = now;
    if (! now)
        stopTimer();
}

void PluginsPanel::paint (juce::Graphics& g)
{
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 14));
    g.drawText ("VST3 plug-ins", 0, 8, getWidth(), 20, juce::Justification::left, false);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 13));
    g.drawFittedText ("Instruments go on channels (+ Add channel > Plug-ins); effects go in the mixer's slots. Beatbench looks in the usual VST3 folders "
                      "and any you add. Plug-ins are loaded one at a time in a separate helper when scanned, so one that crashes is only marked broken.",
                      juce::Rectangle<int> (0, 30, getWidth(), 54), juce::Justification::topLeft, 3, 1.0f);
    // the folders
    int y = 124;
    g.setFont (font (Face::interRegular, 12));
    for (auto& f : plugins::defaultFolders())
    {
        g.setColour (colours::dim);
        g.drawText (f + "  (always)", 0, y, getWidth() - 90, 20, juce::Justification::centredLeft, true);
        y += 22;
    }
    for (auto& f : folders())
    {
        g.setColour (colours::ink);
        g.drawText (f, 0, y, getWidth() - 90, 20, juce::Justification::centredLeft, true);
        y += 22;
    }
    // how scanning goes, then what is known
    y += 8;
    g.setColour (colours::ink);
    g.setFont (font (Face::interMedium, 13));
    const auto st = host.status ? host.status() : juce::String();
    g.drawText (st.isNotEmpty() ? st : (lines.isEmpty() ? juce::String ("No plug-ins found yet. Press Scan for plug-ins.") : juce::String (lines.size()) + " found"),
                0, y, getWidth(), 20, juce::Justification::centredLeft, true);
    y += 24;
    g.setFont (font (Face::interRegular, 12));
    for (auto& l : lines)
    {
        const auto parts = juce::StringArray::fromTokens (l, "|", "");
        const auto kind = parts[0];
        g.setColour (kind == "B" ? juce::Colour (0xffff8f7e) : colours::dim);
        g.drawText (kind == "I" ? "Instrument" : kind == "E" ? "Effect" : "Broken", 0, y, 80, 18, juce::Justification::centredLeft, false);
        g.setColour (kind == "B" ? juce::Colour (0xffff8f7e) : colours::ink);
        g.drawText (parts[1], 84, y, getWidth() / 2 - 84, 18, juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.drawText (parts[2], getWidth() / 2, y, getWidth() / 2, 18, juce::Justification::centredLeft, true);
        y += 20;
    }
}

void PluginsPanel::resized()
{
    int x = 0;
    for (auto* b : { &free, &scan, &full, &addFolder })
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 13), b->getButtonText()) + 28;
        b->setBounds (x, 88, w, 28);
        x += w + 8;
    }
    int y = 124 + plugins::defaultFolders().size() * 22;
    for (auto* b : removeButtons)
    {
        b->setBounds (getWidth() - 80, y, 80, 20);
        y += 22;
    }
}
} // namespace bb::ui
