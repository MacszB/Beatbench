#include "ui/EffectPlacesPanel.h"

#include "ui/Theme.h"

namespace bb::ui
{
namespace
{
constexpr int rowH = 28, optionH = 50, wide = 340;
using Scope = model::EffectScope;

class Places final : public juce::Component
{
public:
    explicit Places (EffectPlacesAsk a) : ask (std::move (a))
    {
        const auto who = ask.channelName;
        if (ask.channel.isNotEmpty())
        {
            options.push_back ({ Scope::everyPattern, "Only " + who, ask.pattern.isNotEmpty() ? "In every pattern" : "Nothing else changes" });
            if (ask.pattern.isNotEmpty())
                options.push_back ({ Scope::thisPattern, "Only " + who + ", only in " + ask.pattern, who + " stays as it is in the other patterns" });
        }
        options.push_back ({ Scope::several, "Several sounds", "Pick them from a list" });
        options.push_back ({ Scope::song, "The whole song", "Everything you hear" });
        if (std::none_of (options.begin(), options.end(), [this] (auto& o) { return o.scope == ask.scope; }))
            ask.scope = Scope::several;
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        list.owner = this;
        same.setTooltip ("On: turn a knob for one of them and it turns for all. Off: each sound has its own settings.");
        same.setToggleState (ask.linked, juce::dontSendNotification);
        done.setButtonText (ask.button);
        done.getProperties().set ("primary", true);
        done.setComponentID ("done");
        done.onClick = [this]
        {
            juce::StringArray ids;
            if (ask.scope == Scope::several)
            {
                for (auto& s : ask.sounds)
                    if (s.on)
                        ids.add (s.id);
            }
            else if (ask.scope != Scope::song)
                ids.add (ask.channel);
            const auto f = ask.onDone;
            const auto scope = ask.scope;
            const bool linked = scope != Scope::several || same.getToggleState();
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
            if (f)
                f (scope, ids, linked); // (the last thing: this may be gone after it)
        };
        for (auto* c : std::initializer_list<juce::Component*> { &view, &same, &done })
            addAndMakeVisible (c);
        show();
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg1);
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 15.5f));
        g.drawFittedText ("What should " + ask.plugin + " affect?", 14, 6, getWidth() - 28, 36, juce::Justification::centredLeft, 2, 1.0f);
        const auto teal = juce::Colour (0xff5fd6bd);
        for (size_t i = 0; i < options.size(); ++i)
        {
            const auto& o = options[i];
            const auto r = optionBounds (i).toFloat();
            const bool on = o.scope == ask.scope;
            g.setColour (on ? mix (teal, 16, colours::bg2) : static_cast<int> (i) == over ? juce::Colour (0xff343b47) : colours::bg2);
            g.fillRoundedRectangle (r, 8);
            g.setColour (on ? teal : colours::line);
            g.drawRoundedRectangle (r.reduced (.5f), 8, on ? 1.6f : 1.0f);
            const auto dot = juce::Rectangle<float> (16, 16).withCentre ({ r.getX() + 20, r.getCentreY() });
            g.setColour (on ? teal : colours::dim);
            g.drawEllipse (dot, 1.6f);
            if (on)
                g.fillEllipse (dot.reduced (4));
            g.setColour (colours::ink);
            g.setFont (font (Face::interSemiBold, 14));
            g.drawText (o.title, r.withTrimmedLeft (38).withTrimmedRight (8).withHeight (28).translated (0, 1), juce::Justification::centredLeft, true);
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 12));
            g.drawText (o.detail, r.withTrimmedLeft (38).withTrimmedRight (8).withTop (r.getY() + 26).withHeight (18), juce::Justification::centredLeft, true);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 0);
        r.removeFromBottom (12);
        done.setBounds (r.removeFromBottom (32));
        r.removeFromBottom (8);
        if (same.isVisible())
            same.setBounds (r.removeFromBottom (26));
        r.removeFromBottom (4);
        r.removeFromTop (46 + static_cast<int> (options.size()) * (optionH + 6));
        view.setBounds (r);
        list.setSize (r.getWidth() - (list.getHeight() > r.getHeight() ? view.getScrollBarThickness() : 0), static_cast<int> (ask.sounds.size()) * rowH);
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        int now = -1;
        for (size_t i = 0; i < options.size(); ++i)
            if (optionBounds (i).contains (e.getPosition()))
                now = static_cast<int> (i);
        if (now != over)
        {
            over = now;
            repaint();
        }
    }
    void mouseExit (const juce::MouseEvent&) override { over = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (size_t i = 0; i < options.size(); ++i)
            if (optionBounds (i).contains (e.getPosition()))
            {
                ask.scope = options[i].scope;
                show();
                return;
            }
    }

private:
    struct Option { Scope scope; juce::String title, detail; };
    juce::Rectangle<int> optionBounds (size_t i) const { return { 12, 46 + static_cast<int> (i) * (optionH + 6), wide - 24, optionH }; }
    struct List final : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            const auto& sounds = owner->ask.sounds;
            for (size_t i = 0; i < sounds.size(); ++i)
            {
                const auto& s = sounds[i];
                const auto r = juce::Rectangle<int> (0, static_cast<int> (i) * rowH, getWidth(), rowH - 2).toFloat();
                g.setColour (static_cast<int> (i) == over ? juce::Colour (0xff343b47) : juce::Colour (0xff262b34));
                g.fillRoundedRectangle (r, 6);
                g.setColour (s.colour);
                g.fillRoundedRectangle (r.withWidth (4), 2);
                const auto box = juce::Rectangle<float> (16, 16).withCentre ({ r.getX() + 22, r.getCentreY() });
                g.setColour (s.on ? juce::Colour (0xff5fd6bd) : colours::dim);
                s.on ? g.fillRoundedRectangle (box, 4) : g.drawRoundedRectangle (box.reduced (.7f), 4, 1.4f);
                if (s.on)
                {
                    juce::Path p;
                    p.startNewSubPath (box.getX() + 4, box.getCentreY());
                    p.lineTo (box.getX() + 7, box.getBottom() - 4.5f);
                    p.lineTo (box.getRight() - 3.5f, box.getY() + 4.5f);
                    g.setColour (juce::Colour (0xff14171c));
                    g.strokePath (p, juce::PathStrokeType (2));
                }
                g.setColour (colours::ink);
                g.setFont (font (Face::interMedium, 13.5f));
                g.drawText (s.name, r.withTrimmedLeft (40).withTrimmedRight (8), juce::Justification::centredLeft, true);
            }
        }
        void mouseMove (const juce::MouseEvent& e) override { over = e.y / rowH; repaint(); }
        void mouseExit (const juce::MouseEvent&) override { over = -1; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (const auto i = static_cast<size_t> (std::max (0, e.y / rowH)); i < owner->ask.sounds.size())
            {
                owner->ask.sounds[i].on = ! owner->ask.sounds[i].on;
                owner->show();
            }
        }
        Places* owner = nullptr;
        int over = -1;
    };
    void show()
    {
        const bool several = ask.scope == Scope::several;
        int n = 0;
        for (auto& s : ask.sounds)
            n += s.on;
        view.setVisible (several);
        same.setVisible (several);
        same.setEnabled (n > 1);
        done.setEnabled (! several || n > 0);
        const int rows = several ? std::min (static_cast<int> (ask.sounds.size()), 7) : 0;
        setSize (wide, 46 + static_cast<int> (options.size()) * (optionH + 6) + rows * rowH + (several ? 30 : 0) + 58);
        resized();
        list.repaint();
        repaint();
    }
    EffectPlacesAsk ask;
    std::vector<Option> options;
    int over = -1;
    juce::Viewport view;
    List list;
    juce::TextButton done;
    juce::ToggleButton same { "Same settings for all of them" };
};
} // namespace

std::unique_ptr<juce::Component> makeEffectPlaces (EffectPlacesAsk ask) { return std::make_unique<Places> (std::move (ask)); }
} // namespace bb::ui
