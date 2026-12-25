#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <utility>

// A view kept as a finished picture, with what moves all the time (a playhead, meters) drawn on top of it. While a beat
// plays only the moving part is drawn; without this, every step of a playhead drew all the notes under it again.
//   repaint()        the view changed: that part of the picture is made again
//   moved (area)     only what is on top moved: the picture stays
namespace bb::ui
{
class LayerCache final : public juce::CachedComponentImage
{
public:
    // The view owns it (JUCE deletes it with the component).
    static LayerCache* on (juce::Component& view, std::function<void (juce::Graphics&)> top = {})
    {
        auto* c = new LayerCache (view, std::move (top));
        view.setCachedComponentImage (c);
        return c;
    }

    void moved (juce::Rectangle<int> area)
    {
        const juce::ScopedValueSetter<bool> only (onlyTop, true);
        view.repaint (area);
    }

    void paint (juce::Graphics& g) override
    {
        const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const auto bounds = view.getLocalBounds();
        const int w = juce::jmax (1, juce::roundToInt (std::ceil (static_cast<float> (bounds.getWidth()) * scale))), h = juce::jmax (1, juce::roundToInt (std::ceil (static_cast<float> (bounds.getHeight()) * scale)));
        if (picture.isNull() || picture.getWidth() != w || picture.getHeight() != h || ! juce::approximatelyEqual (scale, madeAt))
        {
            picture = juce::Image (juce::Image::ARGB, w, h, true, *g.getInternalContext().getPreferredImageTypeForTemporaryImages());
            picture.setBackupEnabled (false);
            madeAt = scale;
            stale = juce::RectangleList<int> (bounds);
        }
        // the graphics card was reset and took the picture with it: made again (as JUCE's own cache does)
        if (auto ptr = picture.getPixelData())
            if (auto* backup = ptr->getBackupExtensions())
                if (backup->needsBackup() && ! backup->canBackup())
                    stale = juce::RectangleList<int> (bounds);
        stale.clipTo (bounds);
        if (! stale.isEmpty())
        {
            juce::Graphics p (picture);
            p.addTransform (juce::AffineTransform::scale (scale));
            // (a few parts: only those; many: the box around them, which is quicker than a complicated clip)
            if (stale.getNumRectangles() > 4)
                stale = juce::RectangleList<int> (stale.getBounds());
            if (p.reduceClipRegion (stale))
            {
                p.getInternalContext().setFill (juce::Colours::transparentBlack);
                p.getInternalContext().fillRect (stale.getBounds(), true);
                p.setColour (juce::Colours::black);
                view.paintEntireComponent (p, true);
            }
            stale.clear();
        }
        g.setColour (juce::Colours::black);
        g.setOpacity (view.getAlpha());
        g.drawImageTransformed (picture, juce::AffineTransform::scale (static_cast<float> (bounds.getWidth()) / static_cast<float> (w), static_cast<float> (bounds.getHeight()) / static_cast<float> (h)), false);
        if (top)
        {
            const juce::Graphics::ScopedSaveState s (g);
            top (g);
        }
    }
    bool invalidateAll() override
    {
        if (! onlyTop)
            stale = juce::RectangleList<int> (view.getLocalBounds());
        return true;
    }
    bool invalidate (const juce::Rectangle<int>& area) override
    {
        if (! onlyTop)
            stale.add (area);
        return true;
    }
    void releaseResources() override { picture = {}; }

private:
    LayerCache (juce::Component& v, std::function<void (juce::Graphics&)> t) : view (v), top (std::move (t)) {}
    juce::Component& view;
    std::function<void (juce::Graphics&)> top;
    juce::Image picture;
    juce::RectangleList<int> stale;
    float madeAt = 0;
    bool onlyTop = false;
    JUCE_DECLARE_NON_COPYABLE (LayerCache)
};
} // namespace bb::ui
