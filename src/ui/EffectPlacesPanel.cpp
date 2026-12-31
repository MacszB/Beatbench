#include "ui/EffectPlacesPanel.h"

#include "ui/Theme.h"

namespace bb::ui
{
namespace
{
constexpr int rowH = 30, wide = 300;

class Places final : public juce::Component
{
public:
    explicit Places (EffectPlacesAsk a) : ask (std::move (a))
    {
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        list.owner = this;
        all.onClick = [this]
        {
            const bool on = ! everyChannel();
            for (size_t i = 1; i < ask.strips.size(); ++i)
                ask.strips[i].on = on;
            show();
        };
        same.setTooltip ("On: turn a knob in one of them and it turns in all of them. Off: each one is set by itself.");
        same.setToggleState (ask.linked, juce::dontSendNotification);
        done.getProperties().set ("primary", true);
        done.setComponentID ("done");
        done.onClick = [this]
        {
            juce::StringArray ids;
            for (auto& s : ask.strips)
                if (s.on)
                    ids.add (s.id);
            const auto f = ask.onDone;
            const bool linked = same.getToggleState();
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
            if (f && ! ids.isEmpty())
                f (ids, linked); // (the last thing: this may be gone after it)
        };
        for (auto* c : std::initializer_list<juce::Component*> { &view, &all, &same, &done })
            addAndMakeVisible (c);
        const int rows = static_cast<int> (ask.strips.size());
        list.setSize (wide - 24, rows * rowH);
        setSize (wide, 42 + std::min (rows, 10) * rowH + 80);
        show();
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg1);
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 15));
        g.drawFittedText (ask.title, 12, 6, getWidth() - 24, 32, juce::Justification::centredLeft, 2, 1.0f);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 0);
        r.removeFromTop (42);
        r.removeFromBottom (10);
        auto bottom = r.removeFromBottom (32);
        all.setBounds (bottom.removeFromLeft (130));
        done.setBounds (bottom.removeFromRight (124));
        r.removeFromBottom (6);
        same.setBounds (r.removeFromBottom (28));
        r.removeFromBottom (4);
        view.setBounds (r);
        list.setSize (r.getWidth() - (list.getHeight() > r.getHeight() ? view.getScrollBarThickness() : 0), list.getHeight());
    }

private:
    struct List final : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            const auto& strips = owner->ask.strips;
            for (size_t i = 0; i < strips.size(); ++i)
            {
                const auto& s = strips[i];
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
                g.setFont (font (i == 0 ? Face::interSemiBold : Face::interMedium, 14));
                g.drawText (s.name, r.withTrimmedLeft (40).withTrimmedRight (8), juce::Justification::centredLeft, true);
            }
        }
        void mouseMove (const juce::MouseEvent& e) override { over = e.y / rowH; repaint(); }
        void mouseExit (const juce::MouseEvent&) override { over = -1; repaint(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (const auto i = static_cast<size_t> (std::max (0, e.y / rowH)); i < owner->ask.strips.size())
            {
                owner->ask.strips[i].on = ! owner->ask.strips[i].on;
                owner->show();
            }
        }
        Places* owner = nullptr;
        int over = -1;
    };
    bool everyChannel() const
    {
        for (size_t i = 1; i < ask.strips.size(); ++i)
            if (! ask.strips[i].on)
                return false;
        return ask.strips.size() > 1;
    }
    void show()
    {
        int n = 0;
        for (auto& s : ask.strips)
            n += s.on;
        done.setEnabled (n > 0);
        done.setButtonText (n > 1 ? ask.button + " to " + juce::String (n) : ask.button);
        same.setEnabled (n > 1);
        all.setEnabled (ask.strips.size() > 1);
        all.setButtonText (everyChannel() ? "No channels" : "All channels");
        list.repaint();
    }
    EffectPlacesAsk ask;
    juce::Viewport view;
    List list;
    juce::TextButton all, done;
    juce::ToggleButton same { "Same settings on all of them" };
};
} // namespace

std::unique_ptr<juce::Component> makeEffectPlaces (EffectPlacesAsk ask) { return std::make_unique<Places> (std::move (ask)); }
} // namespace bb::ui
