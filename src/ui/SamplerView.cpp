#include "ui/SamplerView.h"

#include "model/Lookup.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "sampler/SamplerTools.h"
#include "sampler/Stretch.h"
#include "ui/Guide.h"

#include <cmath>

namespace bb::ui
{
namespace
{
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
juce::String noteName (int n)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (static_cast<int> (std::floor (n / 12.0)) - 1);
}
bool isBlack (int n)
{
    const int k = ((n % 12) + 12) % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}
// sampler.js fmtS, pct, hz
juce::String fmtS (double s)
{
    if (s < 1)
        return juce::String (juce::roundToInt (s * 1000)) + " ms";
    return s < 10 ? juce::String (s, 2) + " s" : juce::String (s, 1) + " s";
}
juce::String pct (double v) { return juce::String (juce::roundToInt (v * 100)) + "%"; }
juce::String hz (double f)
{
    if (f >= 1000)
        return juce::String (f / 1000, f >= 10000 ? 0 : 1) + " kHz";
    return juce::String (juce::roundToInt (f)) + " Hz";
}
juce::String signedText (double v, int decimals, const juce::String& unit)
{
    return (v > 0 ? "+" : "") + (decimals > 0 ? juce::String (v, decimals) : juce::String (juce::roundToInt (v))) + unit;
}
double num (const juce::var& o, const char* k, double def)
{
    const auto v = js::get (o, k);
    return js::isNullish (v) ? def : js::toNumber (v);
}
// a dotted key ("env.a") in the smp object
juce::var getK (const juce::var& o, const juce::String& k)
{
    auto x = o;
    for (auto& p : juce::StringArray::fromTokens (k, ".", ""))
        x = js::get (x, p);
    return x;
}
void setK (juce::var& o, const juce::String& k, const juce::var& v)
{
    auto parts = juce::StringArray::fromTokens (k, ".", "");
    auto x = o;
    for (int i = 0; i < parts.size() - 1; ++i)
        x = js::get (x, parts[i]);
    js::set (x, parts[parts.size() - 1], v);
}
const juce::Colour cardBg (0xff20242c), cardLine (0xff2c323c), waveBg (0xff14171c), dimWave (0xff4a5160);
juce::Colour accentOf (const juce::Component& c)
{
    if (auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&c.getLookAndFeel()))
        return lf->accent();
    return juce::Colour (0xff5fd6bd);
}

// sampler.js SLD: how each slider maps to its value
struct SliderDef
{
    juce::String key, label, help;
    bool onChannel = false;
    std::function<std::pair<std::function<double (double)>, std::function<double (double)>> (double reg, double loop)> map; // (to, from)
    double round = 0;
    std::function<juce::String (double)> fmt;
    double def = 0; // double-click
};
auto sq (double max)
{
    return std::make_pair (std::function<double (double)> ([max] (double v) { return std::sqrt (std::clamp (v / max, 0.0, 1.0)); }),
                           std::function<double (double)> ([max] (double x) { return x * x * max; }));
}
auto lin (double lo, double hi)
{
    return std::make_pair (std::function<double (double)> ([lo, hi] (double v) { return (v - lo) / (hi - lo); }),
                           std::function<double (double)> ([lo, hi] (double x) { return lo + x * (hi - lo); }));
}
const std::vector<SliderDef>& sliderDefs()
{
    static const std::vector<SliderDef> d {
        { "fi", "Fade in", "Fades the sample in from where it starts, so a cut in the middle of a sound starts smoothly. You can also drag the dot at the top of the start line.", false,
          [] (double reg, double) { return sq (std::max (.002, std::min (5.0, reg))); }, 0, fmtS },
        { "fo", "Fade out", "Fades the end of the sample out, so it stops without a click. You can also drag the dot at the top of the end line.", false,
          [] (double reg, double) { return sq (std::max (.002, std::min (5.0, reg))); }, 0, fmtS },
        { "gain", "Volume", "Turns the sample up or down before the channel volume", false, [] (double, double) { return lin (-24, 24); }, .1,
          [] (double v) { return signedText (v, 1, " dB"); } },
        { "tune", "Pitch", "How many semitones higher or lower the sample plays, on every note (the same as the Tune knob under the channel rack)", true, [] (double, double) { return lin (-24, 24); }, 1,
          [] (double v) { return signedText (v, 0, " semitones"); } },
        { "fine", "Fine tune", "Small pitch corrections, in hundredths of a semitone. Detect sets it for you.", false, [] (double, double) { return lin (-100, 100); }, 1,
          [] (double v) { return signedText (v, 0, " cents"); } },
        { "env.a", "Attack", "How long each note takes to fade up", false, [] (double, double) { return sq (4); }, 0, fmtS },
        { "env.d", "Decay", "How long it takes to fall from full volume to the sustain level", false, [] (double, double) { return sq (4); }, 0, fmtS, .3 },
        { "env.s", "Sustain", "The level while you hold the note", false, [] (double, double) { return lin (0, 1); }, 0, pct, 1 },
        { "env.r", "Release", "How long the sound fades after the note ends", false, [] (double, double) { return sq (4); }, 0, fmtS, .15 },
        { "flt.cut", "Cutoff", "Where the filter starts working", false, [] (double, double) { return lin (0, 1); }, 0, [] (double v) { return hz (20 * std::pow (1000.0, v)); }, 1 },
        { "flt.res", "Resonance", "A peak at the cutoff: more makes the filter sing", false, [] (double, double) { return lin (0, 1); }, 0, pct, .15 },
        { "xf", "Loop crossfade", "Blends the end of the loop into what comes just before its start, so the jump back is smooth", false,
          [] (double, double loop) { return sq (std::max (.002, std::min (1.0, loop / 2))); }, 0, fmtS },
        { "sl.sens", "Sensitivity", "Higher finds softer hits", false, [] (double, double) { return lin (0, 1); }, 0, pct, .5 },
    };
    return d;
}
const SliderDef& defOf (const juce::String& k)
{
    static const SliderDef slicePitch { "slicePitch", "Pitch", "Moves only this slice up or down in semitones. You can also drag its number in the wave up or down.", false,
                                        [] (double, double) { return lin (-24, 24); }, 1, [] (double v) { return signedText (v, 0, std::abs (v) == 1 ? " semitone" : " semitones"); } };
    if (k == slicePitch.key)
        return slicePitch;
    for (auto& d : sliderDefs())
        if (d.key == k)
            return d;
    return sliderDefs().front();
}
} // namespace

// ---------------------------------------------------------------------------
// One line of a card: a slider, a row of buttons, a choice, or a note.
class SamplerView::Row : public juce::Component
{
public:
    explicit Row (int h) : height (h) {}
    int height;
    virtual int heightFor (int) const { return height; } // at a width
    virtual void update() {}
};

namespace
{
class SliderRow final : public SamplerView::Row, private juce::Slider::Listener
{
public:
    SliderRow (SamplerView& v, const juce::String& k, bool disabled, std::function<juce::var()> channel, std::function<void (double)> set, std::function<void()> done,
               std::function<std::pair<double, double>()> spans)
        : Row (38), key (k), getChannel (std::move (channel)), setValue (std::move (set)), finished (std::move (done)), getSpans (std::move (spans))
    {
        juce::ignoreUnused (v);
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange (0, 1000, 1);
        slider.setTooltip (defOf (k).help + (defOf (k).help.endsWith (".") ? "" : ".") + " Double-click to reset it.");
        slider.setScrollWheelEnabled (false); // (the wheel scrolls the page, it never changes a setting by accident)
        slider.addListener (this);
        slider.setEnabled (! disabled);
        addAndMakeVisible (slider);
        setAlpha (disabled ? .45f : 1.0f);
        update();
    }
    std::function<double()> own; // the value, when it isn't one of the sample's plain settings
    double value() const
    {
        if (own)
            return own();
        const auto& d = defOf (key);
        const auto ch = getChannel();
        return d.onChannel ? num (ch, key.toRawUTF8(), 0) : static_cast<double> (getK (js::get (ch, "smp"), key));
    }
    void update() override
    {
        const auto& d = defOf (key);
        const auto [reg, loop] = getSpans();
        slider.setDoubleClickReturnValue (true, std::round (std::clamp (d.map (reg, loop).first (d.def), 0.0, 1.0) * 1000));
        if (! slider.isMouseButtonDown())
            slider.setValue (std::round (std::clamp (d.map (reg, loop).first (value()), 0.0, 1.0) * 1000), juce::dontSendNotification);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        const auto& d = defOf (key);
        g.setFont (font (Face::interRegular, 12));
        g.setColour (colours::dim);
        g.drawText (d.label, 0, 2, getWidth() - 90, 16, juce::Justification::centredLeft, true);
        g.setColour (colours::ink);
        g.setFont (font (Face::interMedium, 12));
        g.drawText (d.fmt (value()), getWidth() - 140, 2, 140, 16, juce::Justification::centredRight, false);
    }
    void resized() override { slider.setBounds (0, 18, getWidth(), 18); }
    bool moveForTest (const juce::String& k, double v)
    {
        if (k != key)
            return false;
        const auto [reg, loop] = getSpans();
        slider.setValue (std::round (defOf (key).map (reg, loop).first (v) * 1000), juce::sendNotificationSync);
        return true;
    }

private:
    void sliderValueChanged (juce::Slider*) override
    {
        const auto& d = defOf (key);
        const auto [reg, loop] = getSpans();
        double v = d.map (reg, loop).second (slider.getValue() / 1000);
        if (d.round > 0)
            v = std::round (v / d.round) * d.round;
        setValue (v);
        repaint();
    }
    void sliderDragEnded (juce::Slider*) override
    {
        if (finished)
            finished();
    }
    juce::String key;
    juce::Slider slider;
    std::function<juce::var()> getChannel;
    std::function<void (double)> setValue;
    std::function<void()> finished;
    std::function<std::pair<double, double>()> getSpans;
};

class ButtonsRow final : public SamplerView::Row
{
public:
    struct B
    {
        juce::String label, help;
        std::function<void()> click;
        bool on = false, enabled = true, toggle = false;
    };
    explicit ButtonsRow (std::vector<B> bs, int h = 30) : Row (h)
    {
        for (auto& b : bs)
        {
            auto t = std::make_unique<juce::TextButton> (b.label);
            t->setTooltip (b.help);
            t->onClick = b.click;
            t->setEnabled (b.enabled);
            if (b.toggle)
                t->setToggleState (b.on, juce::dontSendNotification);
            t->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a6b60));
            addAndMakeVisible (*t);
            widths.push_back (std::max (44, juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 12), b.label) + 22));
            buttons.push_back (std::move (t));
        }
    }
    void resized() override
    {
        int x = 0, y = 2;
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            if (x > 0 && x + widths[i] > getWidth())
            {
                x = 0;
                y += 28;
            }
            buttons[i]->setBounds (x, y, widths[i], 24);
            x += widths[i] + gap;
        }
    }
    int gap = 6; // between buttons (1: one group of options, joined)
    int heightFor (int width) const override
    {
        int x = 0, rows = 1;
        for (auto w : widths)
        {
            if (x > 0 && x + w > width)
            {
                x = 0;
                ++rows;
            }
            x += w + gap;
        }
        return rows * 28 + 4;
    }
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::vector<int> widths;
};

class TextRow final : public SamplerView::Row
{
public:
    explicit TextRow (std::function<juce::String()> t, int h = 34) : Row (h), text (std::move (t)) {}
    void paint (juce::Graphics& g) override
    {
        layoutFor (getWidth()).draw (g, getLocalBounds().toFloat().withTrimmedTop (2));
    }
    // as high as its words need at this width
    int heightFor (int w) const override { return juce::roundToInt (std::ceil (layoutFor (w).getHeight())) + 8; }
    juce::TextLayout layoutFor (int w) const
    {
        juce::AttributedString a (text());
        a.setFont (font (Face::interRegular, 12));
        a.setColour (colours::dim);
        a.setLineSpacing (1.5f);
        juce::TextLayout l;
        l.createLayout (a, static_cast<float> (std::max (20, w)));
        return l;
    }
    void update() override { repaint(); }
    std::function<juce::String()> text;
};

class ComboRow final : public SamplerView::Row
{
public:
    ComboRow (const juce::String& label, const juce::String& help, std::vector<std::pair<double, juce::String>> items, double current, std::function<void (double)> pick,
              std::vector<ButtonsRow::B> extra = {})
        : Row (30), title (label), values (std::move (items)), onPick (std::move (pick))
    {
        int id = 1;
        for (auto& [v, l] : values)
        {
            box.addItem (l, id);
            if (v == current)
                box.setSelectedId (id, juce::dontSendNotification);
            ++id;
        }
        box.setTooltip (help);
        box.onChange = [this] { onPick (values[static_cast<size_t> (box.getSelectedId() - 1)].first); };
        addAndMakeVisible (box);
        if (! extra.empty())
        {
            buttons = std::make_unique<ButtonsRow> (std::move (extra));
            addAndMakeVisible (*buttons);
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 12));
        g.drawText (title, 0, 0, 90, getHeight(), juce::Justification::centredLeft, true);
    }
    void resized() override
    {
        auto r = getLocalBounds().withTrimmedLeft (buttons != nullptr ? 66 : 90);
        if (buttons != nullptr)
            buttons->setBounds (r.removeFromRight (buttons->widths.front()).withTrimmedTop (1));
        box.setBounds (r.withTrimmedRight (buttons != nullptr ? 6 : 0).withWidth (std::min (120, r.getWidth() - (buttons != nullptr ? 6 : 0))).reduced (0, 3));
    }
    juce::String title;
    std::vector<std::pair<double, juce::String>> values;
    std::function<void (double)> onPick;
    juce::ComboBox box;
    std::unique_ptr<ButtonsRow> buttons;
};
} // namespace

// ---------------------------------------------------------------------------
// A card: a title with an optional choice beside it, then its rows (.smcard).
class SamplerView::Card final : public juce::Component
{
public:
    Card (const juce::String& t, bool live) : title (t), lit (live) {}
    juce::String title;
    bool lit;
    std::vector<std::unique_ptr<SamplerView::Row>> rows;
    std::unique_ptr<ButtonsRow> seg;
    void add (std::unique_ptr<SamplerView::Row> r)
    {
        addAndMakeVisible (*r);
        rows.push_back (std::move (r));
    }
    void setSeg (std::vector<ButtonsRow::B> bs)
    {
        seg = std::make_unique<ButtonsRow> (std::move (bs), 28);
        seg->gap = 1; // (options: one joined control, as in Settings)
        addAndMakeVisible (*seg);
    }
    int heightFor (int w) const
    {
        int h = 38;
        for (auto& r : rows)
            h += r->heightFor (w - 22);
        return h + 10;
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (cardBg);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8);
        g.setColour (lit ? accentOf (*this).withAlpha (.5f) : cardLine);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (.5f), 8, 1);
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 13));
        g.drawText (title, 11, 6, getWidth() - 22, 28, juce::Justification::centredLeft, false);
    }
    void resized() override
    {
        if (seg != nullptr)
        {
            int w = 0;
            for (auto x : seg->widths)
                w += x + seg->gap;
            seg->setBounds (getWidth() - 11 - w + seg->gap, 8, w, 28);
        }
        int y = 38;
        for (auto& r : rows)
        {
            const int h = r->heightFor (getWidth() - 22);
            r->setBounds (11, y, getWidth() - 22, h);
            y += h;
        }
    }
    void update()
    {
        for (auto& r : rows)
            r->update();
    }
};

// ---------------------------------------------------------------------------
// The waveform with its markers (sampler.js draw and the pointer handlers).
class SamplerView::Wave final : public juce::Component
{
public:
    explicit Wave (SamplerView& o) : owner (o) { setRepaintsOnMouseActivity (false); }
    static constexpr int RU = 18, PADX = 12;
    struct Hit
    {
        juce::String k;
        int i = -1;
        float x = 0, y = -1, y0 = 0, y1 = 0;
        int pr = 0;
        juce::Rectangle<float> rect;
    };
    std::vector<Hit> hits;
    std::optional<std::pair<double, double>> sel;
    int hover = -1;
    double playhead = -1;
    struct Drag { juce::String k; int i = -1; double a = 0; bool moved = false; int x0 = 0, y0 = 0; };
    std::optional<Drag> drag;

    float X (double f) const
    {
        auto& V = const_cast<SamplerView&> (owner).view();
        return static_cast<float> (PADX + (f - V.v0) / (V.v1 - V.v0) * std::max (10, getWidth() - 2 * PADX));
    }
    double F (float x) const
    {
        auto& V = const_cast<SamplerView&> (owner).view();
        return V.v0 + (x - PADX) / std::max (10, getWidth() - 2 * PADX) * (V.v1 - V.v0);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (waveBg);
        hits.clear();
        const auto v = owner.sample();
        const auto ch = owner.channel();
        if (v == nullptr)
            return;
        const auto m = js::get (ch, "smp");
        const auto& V = owner.view();
        const float W = static_cast<float> (getWidth()), H = static_cast<float> (getHeight()), top = RU;
        const int lanes = static_cast<int> (v->channels.size());
        const float lh = (H - top) / lanes;
        const double n = v->length, D = v->seconds();
        const double ms = num (m, "s", 0), me = num (m, "e", 1);
        // the edges of the sample
        g.setColour (juce::Colour (0xff101216));
        if (X (0) > 0)
            g.fillRect (0.0f, top, X (0), H - top);
        if (X (1) < W)
            g.fillRect (X (1), top, W - X (1), H - top);
        // ruler: seconds
        g.setColour (juce::Colour (0xff1b1f26));
        g.fillRect (0.0f, 0.0f, W, top);
        const double secs = (V.v1 - V.v0) * D;
        double stepS = 60;
        for (double s : { .001, .002, .005, .01, .02, .05, .1, .2, .5, 1.0, 2.0, 5.0, 10.0, 30.0, 60.0 })
            if (s / secs * (W - 2 * PADX) >= 70)
            {
                stepS = s;
                break;
            }
        g.setFont (font (Face::interRegular, 11));
        for (double t = std::ceil (V.v0 * D / stepS) * stepS; t <= V.v1 * D + 1e-9; t += stepS)
        {
            const float x = std::round (X (t / D)) + .5f;
            g.setColour (juce::Colour (0xff3a414e));
            g.fillRect (x, top - 6, 1.0f, 6.0f);
            g.setColour (juce::Colour (0xff7d8699));
            g.drawText (stepS < 1 ? (t < 1 ? juce::String (juce::roundToInt (t * 1000)) + " ms" : juce::String (t, stepS < .1 ? 2 : 1) + " s") : juce::String (t, 0) + " s",
                        static_cast<int> (x + 3), 0, 80, RU, juce::Justification::centredLeft, false);
        }
        // lanes and the wave: bright where it plays, dim outside
        const auto acc = accentOf (*this);
        const double scale = .94 / std::max (.02f, v->peak), spp = n * (V.v1 - V.v0) / W;
        for (int c = 0; c < lanes; ++c)
        {
            const float y0 = top + c * lh, mid = y0 + lh / 2;
            const double A = lh / 2 * scale;
            const auto& x = v->channels[static_cast<size_t> (c)]->channels[0];
            const auto& mn = v->blockMin[static_cast<size_t> (c)];
            const auto& mx = v->blockMax[static_cast<size_t> (c)];
            g.setColour (juce::Colour (0xff1f242c));
            g.fillRect (0.0f, mid, W, 1.0f);
            if (c > 0)
            {
                g.setColour (juce::Colour (0xff262b34));
                g.fillRect (0.0f, y0, W, 1.0f);
            }
            if (spp < 1.5)
            {
                // close enough to see the samples: a line through them
                const int i0 = std::max (0, static_cast<int> (std::floor (V.v0 * n)) - 1), i1 = std::min (static_cast<int> (n) - 1, static_cast<int> (std::ceil (V.v1 * n)) + 1);
                for (auto [col, lo, hi] : { std::tuple<juce::Colour, double, double> { dimWave, 0.0, ms }, { acc, ms, me }, { dimWave, me, 1.0 } })
                {
                    juce::Path p;
                    bool first = true;
                    for (int i = std::max (i0, static_cast<int> (std::floor (lo * n))); i <= std::min (i1, static_cast<int> (std::ceil (hi * n))); ++i)
                    {
                        const float px = X (i / n), py = static_cast<float> (mid - x[static_cast<size_t> (i)] * A);
                        if (first)
                            p.startNewSubPath (px, py);
                        else
                            p.lineTo (px, py);
                        first = false;
                    }
                    g.setColour (col);
                    g.strokePath (p, juce::PathStrokeType (1.2f));
                }
            }
            else
                for (int px = 0; px < static_cast<int> (W); ++px)
                {
                    const double f0 = F (static_cast<float> (px)), f1 = F (static_cast<float> (px + 1));
                    const int i0 = std::max (0, static_cast<int> (std::floor (f0 * n))), i1 = std::min (static_cast<int> (n), std::max (i0 + 1, static_cast<int> (std::floor (f1 * n))));
                    if (i0 >= n || f1 <= 0 || f0 >= 1)
                        continue;
                    float lo = 1, hi = -1;
                    int i = i0;
                    while (i < i1)
                    {
                        if (i % sampler::Sample::block == 0 && i + sampler::Sample::block <= i1)
                        {
                            const auto b = static_cast<size_t> (i / sampler::Sample::block);
                            lo = std::min (lo, mn[b]);
                            hi = std::max (hi, mx[b]);
                            i += sampler::Sample::block;
                        }
                        else
                        {
                            lo = std::min (lo, x[static_cast<size_t> (i)]);
                            hi = std::max (hi, x[static_cast<size_t> (i)]);
                            ++i;
                        }
                    }
                    if (hi < lo)
                        continue;
                    const double fm = (f0 + f1) / 2;
                    g.setColour (fm >= ms && fm <= me ? acc : dimWave);
                    const float y1 = static_cast<float> (mid - hi * A), y2 = static_cast<float> (mid - lo * A);
                    g.fillRect (static_cast<float> (px), y1, 1.0f, std::max (1.0f, y2 - y1));
                }
        }
        // outside the part that plays: darker
        g.setColour (juce::Colour (0x800a0c0f));
        if (X (ms) > 0)
            g.fillRect (0.0f, top, std::max (0.0f, X (ms)), H - top);
        if (X (me) < W)
            g.fillRect (X (me), top, W - X (me), H - top);
        // fades: a line from silent to full, with a handle to drag
        const double fiF = num (m, "fi", 0) / D, foF = num (m, "fo", 0) / D;
        g.setColour (juce::Colours::white.withAlpha (.55f));
        g.drawLine (X (ms), H - 1, X (std::min (me, ms + fiF)), top + 2, 1.2f);
        g.drawLine (X (std::max (ms, me - foF)), top + 2, X (me), H - 1, 1.2f);
        const float fix = X (std::min (me, ms + fiF)), fox = X (std::max (ms, me - foF));
        // the loop: an orange band in the ruler with a handle at each end
        if (js::truthy (js::get (m, "loop")))
        {
            const float a = X (num (m, "la", ms)), b = X (num (m, "lb", me));
            g.setColour (juce::Colour (0x2ef5a05b));
            g.fillRect (a, top, b - a, H - top);
            g.setColour (juce::Colour (0xffd88f55));
            g.fillRect (a, 0.0f, b - a, top - 2);
            g.setColour (juce::Colour (0xff2a1706));
            g.setFont (font (Face::interSemiBold, 11));
            if (b - a > 40)
                g.drawText ("Loop", juce::Rectangle<float> (a, 0, b - a, top), juce::Justification::centred, false);
            g.setColour (juce::Colour (0xfff5a05b));
            g.fillRect (std::round (a), top, 1.5f, H - top);
            g.fillRect (std::round (b) - 1, top, 1.5f, H - top);
            g.fillRect (a - 3, 0.0f, 7.0f, top);
            g.fillRect (b - 4, 0.0f, 7.0f, top);
            hits.push_back ({ "la", -1, a, -1, 0, H, 3, {} });
            hits.push_back ({ "lb", -1, b, -1, 0, H, 3, {} });
        }
        // slices: a line at each cut with its number
        const auto sl = js::get (m, "sl");
        if (js::truthy (js::get (sl, "on")))
        {
            std::vector<double> cuts { ms };
            if (auto* pts = js::get (sl, "pts").getArray())
                for (auto& p : *pts)
                    cuts.push_back (js::toNumber (p));
            g.setFont (font (Face::interSemiBold, 10));
            for (size_t i = 0; i < cuts.size(); ++i)
            {
                const float x = X (cuts[i]);
                if (x < -30 || x > W + 2)
                    continue;
                if (i > 0)
                {
                    g.setColour (hover == static_cast<int> (i) ? juce::Colours::white : juce::Colours::white.withAlpha (.62f));
                    g.fillRect (std::round (x), top, 1.0f, H - top);
                    hits.push_back ({ "sl", static_cast<int> (i) - 1, x, -1, top, H, 2, {} });
                }
                const double semis = sampler::slicePitch (m, static_cast<int> (i));
                const bool picked = owner.tab == 5 && owner.slice == static_cast<int> (i);
                const float x1 = i + 1 < cuts.size() ? X (cuts[i + 1]) : X (me);
                auto lab = juce::String (static_cast<int> (i) + 1);
                if (semis != 0 && x1 - x > 40)
                    lab << "  " << signedText (semis, 0, "");
                if (picked)
                {
                    g.setColour (acc.withAlpha (.12f));
                    g.fillRect (x, top, x1 - x, H - top);
                }
                if (semis != 0)
                {
                    // where its pitch is: a line above or below the middle
                    g.setColour (juce::Colour (0xfff5a05b));
                    g.fillRect (x + 1, top + (H - top) * static_cast<float> (.5 - semis / 24 * .4) - 1, std::max (1.0f, x1 - x - 2), 2.0f);
                }
                const float tw = static_cast<float> (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), lab) + 8);
                g.setColour (picked ? acc : i % 2 != 0 ? juce::Colour (0xff3b4252) : juce::Colour (0xff4a5263));
                g.fillRect (x, top, tw, 14.0f);
                hits.push_back ({ "sp", static_cast<int> (i), x, -1, -10, -10, 5, { x, top, tw, 14 } });
                g.setColour (picked ? juce::Colour (0xff0d1a17) : juce::Colour (0xffe8ecf2));
                g.drawText (lab, juce::Rectangle<float> (x, top, tw, 14), juce::Justification::centred, false);
            }
        }
        // start and end: lines with tabs at the bottom
        g.setFont (font (Face::interSemiBold, 11));
        const auto flag = [&] (float x, const juce::String& label, bool left)
        {
            const float tw = static_cast<float> (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 10), tx = left ? x - tw : x;
            g.setColour (acc);
            g.fillRect (std::round (x) - (left ? 1 : 0), top, 2.0f, H - top);
            g.fillRect (tx, H - 16, tw, 16.0f);
            g.setColour (juce::Colour (0xff0d1a17));
            g.drawText (label, juce::Rectangle<float> (tx, H - 16, tw, 16), juce::Justification::centred, false);
            return juce::Rectangle<float> (tx, H - 16, tw, 16);
        };
        const auto sr = flag (X (ms), "Start", false), er = flag (X (me), "End", true);
        hits.push_back ({ "s", -1, X (ms), -1, top, H, 1, sr });
        hits.push_back ({ "e", -1, X (me), -1, top, H, 1, er });
        for (float fx : { fix, fox })
        {
            g.setColour (juce::Colours::white);
            g.fillEllipse (fx - 5, top + 2, 10, 10);
            g.setColour (waveBg);
            g.drawEllipse (fx - 5, top + 2, 10, 10, 2);
        }
        hits.push_back ({ "fi", -1, fix, top + 7, 0, 0, 4, {} });
        hits.push_back ({ "fo", -1, fox, top + 7, 0, 0, 4, {} });
        // dragging out a selection
        if (sel)
        {
            g.setColour (juce::Colours::white.withAlpha (.12f));
            const float a = X (std::min (sel->first, sel->second)), b = X (std::max (sel->first, sel->second));
            g.fillRect (a, top, b - a, H - top);
        }
        // the playhead of the note you hear
        if (playhead >= 0 && playhead >= V.v0 && playhead <= V.v1)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (X (playhead), top, 1.5f, H - top);
        }
    }

    const Hit* hitAt (float x, float y) const
    {
        for (auto& h : hits)
            if (! h.rect.isEmpty() && h.rect.contains (x, y))
                return &h;
        const Hit* best = nullptr;
        float bd = 1e9f;
        for (auto& h : hits)
        {
            const float d = h.y >= 0 ? std::hypot (x - h.x, y - h.y) : (y >= h.y0 && y <= h.y1 ? std::abs (x - h.x) : 1e9f);
            const float lim = h.y >= 0 ? 8.0f : h.k == "sl" ? 5.0f : 6.0f;
            if (d <= lim && (d < bd - .5f || (std::abs (d - bd) <= .5f && best != nullptr && h.pr > best->pr)))
            {
                best = &h;
                bd = d;
            }
        }
        return best;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto v = owner.sample();
        if (v == nullptr)
            return;
        const auto* h = hitAt (e.position.x, e.position.y);
        setMouseCursor (h != nullptr ? (h->k == "sp" ? juce::MouseCursor::UpDownResizeCursor : h->y >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor) : juce::MouseCursor::CrosshairCursor);
        const int nh = h != nullptr && h->k == "sl" ? h->i + 1 : -1;
        if (nh != hover)
        {
            hover = nh;
            repaint();
        }
        static const std::map<juce::String, juce::String> names { { "s", "Start" }, { "e", "End" }, { "la", "Loop start" }, { "lb", "Loop end" },
                                                                    { "fi", "Fade in" }, { "fo", "Fade out" }, { "sl", "Slice" }, { "sp", "Drag up or down to change this slice's pitch" } };
        if (owner.onHint)
            owner.onHint ((h != nullptr ? names.at (h->k) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) : juce::String())
                          + fmtS (std::clamp (F (e.position.x), 0.0, 1.0) * v->seconds())
                          + ". Drag Start, End, the fade dots and the loop handles; drag across the wave to pick the part that plays, click to hear it from there, scroll to zoom, right-click for more.");
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (owner.sample() == nullptr)
            return;
        const auto* h = hitAt (e.position.x, e.position.y);
        auto m = js::get (owner.channel(), "smp");
        if (e.mods.isPopupMenu())
        {
            if (h != nullptr && h->k == "sl")
            {
                const int i = h->i;
                owner.commitThen ([i] (juce::var& smp, juce::var&)
                {
                    auto sl = js::get (smp, "sl");
                    if (auto* pitch = js::get (sl, "pitch").getArray(); pitch != nullptr && i + 1 < pitch->size())
                        pitch->remove (i + 1); // (the slice it joins keeps its own)
                    js::get (sl, "pts").getArray()->remove (i);
                    js::set (sl, "man", true);
                });
                if (owner.onToast)
                    owner.onToast ("Slice removed", {});
                return;
            }
            const double f = std::clamp (F (e.position.x), 0.0, 1.0);
            juce::PopupMenu menu;
            menu.addSectionHeader ("Sample");
            menu.addItem ("Start here", [this, f] { owner.commitThen ([this, f] (juce::var&, juce::var&) { owner.setFrom ("s", f); }, true); });
            menu.addItem ("End here", [this, f] { owner.commitThen ([this, f] (juce::var&, juce::var&) { owner.setFrom ("e", f); }, true); });
            if (js::truthy (js::get (m, "loop")))
            {
                menu.addItem ("Loop from here", [this, f] { owner.commitThen ([this, f] (juce::var&, juce::var&) { owner.setFrom ("la", f); }); });
                menu.addItem ("Loop to here", [this, f] { owner.commitThen ([this, f] (juce::var&, juce::var&) { owner.setFrom ("lb", f); }); });
            }
            if (js::truthy (js::get (js::get (m, "sl"), "on")))
                menu.addItem ("Add a slice here", [this, f] { addSlice (f); });
            menu.addSeparator();
            menu.addItem ("Trim silence", [this] { owner.act ("trim"); });
            menu.addItem ("Show the part that plays", [this] { owner.showPart(); });
            menu.addItem ("Show the whole sample", [this] { owner.fitView(); });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
            return;
        }
        drag = Drag {};
        drag->x0 = e.x;
        if (h != nullptr)
        {
            drag->k = h->k;
            drag->i = h->i;
            if (h->k == "sp")
            {
                drag->y0 = e.y;
                drag->a = sampler::slicePitch (m, h->i);
                owner.pickSlice (h->i);
            }
        }
        else
        {
            drag->k = "sel";
            drag->a = std::clamp (F (e.position.x), 0.0, 1.0);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! drag)
            return;
        if (! drag->moved && std::abs (drag->k == "sp" ? e.y - drag->y0 : e.x - drag->x0) < 3)
            return;
        drag->moved = true;
        const double f = std::clamp (F (e.position.x), 0.0, 1.0);
        if (drag->k == "sel")
        {
            sel = std::make_pair (drag->a, f);
            repaint();
            return;
        }
        if (drag->k == "sp")
        {
            owner.pitchSlice (drag->i, std::round (drag->a + (drag->y0 - e.y) / 6.0));
            return;
        }
        if (drag->k == "sl")
        {
            const int i = drag->i;
            owner.gestureThen ([this, i, f] (juce::var& smp, juce::var&)
            {
                auto sl = js::get (smp, "sl");
                auto* p = js::get (sl, "pts").getArray();
                const double lo = i > 0 ? js::toNumber (p->getReference (i - 1)) : num (smp, "s", 0);
                const double hi = i < p->size() - 1 ? js::toNumber (p->getReference (i + 1)) : num (smp, "e", 1);
                p->set (i, std::clamp (owner.zero (f), lo + .0005, hi - .0005));
                js::set (sl, "man", true);
            });
            return;
        }
        const auto k = drag->k;
        owner.gestureThen ([this, k, f] (juce::var&, juce::var&) { owner.setFrom (k, f); }, k == "s" || k == "e");
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! drag)
            return;
        const auto d = *drag;
        drag.reset();
        if (d.k == "sp" && ! d.moved)
            owner.listenAt ((F (static_cast<float> (d.x0)) + F (static_cast<float> (d.x0) + 1)) / 2);
        if (d.k == "sel")
        {
            const auto s = sel;
            sel.reset();
            if (d.moved && s && std::abs (X (s->first) - X (s->second)) >= 4)
            {
                const double a = std::min (s->first, s->second), b = std::max (s->first, s->second);
                owner.commitThen ([this, a, b] (juce::var& smp, juce::var&)
                {
                    js::set (smp, "s", owner.zero (a));
                    js::set (smp, "e", owner.zero (b));
                }, true);
                if (owner.onToast)
                    owner.onToast ("The part that plays is set" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "double-click empty space to show the whole sample", {});
            }
            else
            {
                repaint();
                juce::ignoreUnused (e);
                owner.listenAt (d.a);
            }
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (owner.sample() == nullptr)
            return;
        const double f = std::clamp (F (e.position.x), 0.0, 1.0);
        const auto m = js::get (owner.channel(), "smp");
        if (js::truthy (js::get (js::get (m, "sl"), "on")) && f > num (m, "s", 0) && f < num (m, "e", 1))
        {
            addSlice (f);
            return;
        }
        const auto& V = owner.view();
        if (V.v1 - V.v0 < .999)
            owner.fitView();
        else
            owner.showPart();
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (owner.sample() == nullptr)
            return;
        if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        {
            auto& V = owner.view();
            const double span = V.v1 - V.v0, d = -(w.deltaX != 0 ? w.deltaX : w.deltaY) * .3;
            V.v0 = std::clamp (V.v0 + d * span, 0.0, 1 - span);
            V.v1 = V.v0 + span;
            owner.repaint();
        }
        else
            owner.zoomAt (F (e.position.x), w.deltaY > 0 ? 1.25 : 1 / 1.25);
    }

    void addSlice (double f)
    {
        const auto m = js::get (owner.channel(), "smp");
        f = owner.zero (f);
        if (f <= num (m, "s", 0) || f >= num (m, "e", 1))
            return;
        if (auto* pts = js::get (js::get (m, "sl"), "pts").getArray())
            for (auto& p : *pts)
                if (std::abs (js::toNumber (p) - f) < .0005)
                    return;
        owner.commitThen ([f] (juce::var& smp, juce::var&)
        {
            auto sl = js::get (smp, "sl");
            auto* p = js::get (sl, "pts").getArray();
            int at = 0; // the slice that is cut in two: both halves sound like it
            for (auto& x : *p)
                at += js::toNumber (x) < f ? 1 : 0;
            if (auto* pitch = js::get (sl, "pitch").getArray(); pitch != nullptr && at < pitch->size())
                pitch->insert (at, juce::var ((*pitch)[at]));
            p->add (f);
            std::sort (p->begin(), p->end(), [] (const juce::var& a, const juce::var& b) { return js::toNumber (a) < js::toNumber (b); });
            js::set (sl, "man", true);
        });
    }

    SamplerView& owner;
};

// ---------------------------------------------------------------------------
// The whole sample, small, with the zoomed part outlined (drag it to scroll).
class SamplerView::Overview final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Overview (SamplerView& o) : owner (o) { setTooltip ("The whole sample: drag the box to scroll the zoomed view"); }
    void paint (juce::Graphics& g) override
    {
        const float W = static_cast<float> (getWidth()), H = static_cast<float> (getHeight());
        g.setColour (waveBg);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
        const auto v = owner.sample();
        if (v == nullptr)
            return;
        const auto m = js::get (owner.channel(), "smp");
        const auto& V = owner.view();
        const double sc = (H / 2 - 2) / std::max (.02f, v->peak);
        const int nb = static_cast<int> (v->blockMax[0].size());
        g.setColour (accentOf (*this).withAlpha (.55f));
        for (int x = 0; x < static_cast<int> (W); ++x)
        {
            const int b0 = static_cast<int> (x / W * v->length / sampler::Sample::block);
            const int b1 = std::max (b0 + 1, static_cast<int> ((x + 1) / W * v->length / sampler::Sample::block));
            float hi = 0;
            for (size_t c = 0; c < v->channels.size(); ++c)
                for (int b = b0; b < std::min (b1, nb); ++b)
                    hi = std::max ({ hi, v->blockMax[c][static_cast<size_t> (b)], -v->blockMin[c][static_cast<size_t> (b)] });
            g.fillRect (static_cast<float> (x), static_cast<float> (H / 2 - hi * sc), 1.0f, std::max (1.0f, static_cast<float> (hi * sc * 2)));
        }
        g.setColour (juce::Colour (0x8c0a0c0f));
        g.fillRect (0.0f, 0.0f, static_cast<float> (num (m, "s", 0) * W), H);
        g.fillRect (static_cast<float> (num (m, "e", 1) * W), 0.0f, static_cast<float> (W - num (m, "e", 1) * W), H);
        if (V.v1 - V.v0 < .999)
        {
            g.setColour (juce::Colour (0xffdfe3ea));
            g.drawRect (juce::Rectangle<float> (static_cast<float> (V.v0 * W) + .75f, .75f, std::max (3.0f, static_cast<float> ((V.v1 - V.v0) * W)) - 1.5f, H - 1.5f), 1.5f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (owner.sample() == nullptr)
            return;
        const auto& V = owner.view();
        const double span = V.v1 - V.v0, f = e.position.x / getWidth();
        off = f >= V.v0 && f <= V.v1 ? f - V.v0 : span / 2;
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (owner.sample() == nullptr)
            return;
        auto& V = owner.view();
        const double span = V.v1 - V.v0, a = std::clamp (e.position.x / getWidth() - off, 0.0, 1 - span);
        V.v0 = a;
        V.v1 = a + span;
        owner.repaint();
    }
    SamplerView& owner;
    double off = 0;
};

// ---------------------------------------------------------------------------
// The little keyboard: play the channel, see the root note and the slices (Alt-click sets the root). The
// last key played can be kept as the sample's pitch.
class SamplerView::Keys final : public juce::Component
{
public:
    explicit Keys (SamplerView& o) : owner (o) {}
    int lo() const
    {
        const auto m = js::get (owner.channel(), "smp");
        return std::max (0, static_cast<int> (std::floor (num (m, "root", 60) / 12)) * 12 - 12);
    }
    std::vector<int> whites() const
    {
        std::vector<int> w;
        for (int p = lo(); p <= std::min (127, lo() + 47); ++p)
            if (! isBlack (p))
                w.push_back (p);
        return w;
    }
    juce::Rectangle<float> keyRect (int p) const
    {
        const auto w = whites();
        const float wW = static_cast<float> (getWidth()) / static_cast<float> (w.size());
        if (! isBlack (p))
        {
            const auto i = std::find (w.begin(), w.end(), p) - w.begin();
            return { i * wW, 0, wW, static_cast<float> (getHeight()) };
        }
        const auto i = std::find (w.begin(), w.end(), p - 1) - w.begin();
        return { (i + 1) * wW - wW * .3f, 0, wW * .6f, getHeight() * .58f };
    }
    int keyAt (juce::Point<float> pt) const
    {
        for (int p = lo(); p <= std::min (127, lo() + 47); ++p)
            if (isBlack (p) && keyRect (p).contains (pt))
                return p;
        for (int p = lo(); p <= std::min (127, lo() + 47); ++p)
            if (! isBlack (p) && keyRect (p).contains (pt))
                return p;
        return -1;
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff0f1115));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6);
        const auto ch = owner.channel();
        if (! js::truthy (ch))
            return;
        const auto m = js::get (ch, "smp");
        const int root = static_cast<int> (num (m, "root", 60));
        const auto sl = js::get (m, "sl");
        const int nSl = js::truthy (js::get (sl, "on")) ? js::get (sl, "pts").size() + 1 : 0;
        const auto acc = accentOf (*this);
        for (int pass = 0; pass < 2; ++pass)
            for (int p = lo(); p <= std::min (127, lo() + 47); ++p)
            {
                if (isBlack (p) != (pass == 1))
                    continue;
                const auto r = keyRect (p);
                const bool on = p == held;
                const int sn = nSl > 0 && p >= root && p < root + nSl ? p - root + 1 : 0;
                if (! isBlack (p))
                {
                    g.setGradientFill (juce::ColourGradient (on ? acc.brighter (.3f) : juce::Colour (0xffe4e8ef), 0, 0, on ? acc : juce::Colour (0xffc9ced8), 0, r.getBottom(), false));
                    g.fillRect (r.reduced (.5f, 0));
                    g.setColour (juce::Colour (0xff8c939f));
                    g.fillRect (r.getRight() - 1, 0.0f, 1.0f, r.getHeight());
                }
                else
                {
                    g.setColour (on ? acc : juce::Colour (0xff1f232a));
                    g.fillRoundedRectangle (r, 3);
                }
                if (p == root)
                {
                    g.setColour (acc);
                    g.fillRect (r.getX() + 2, r.getBottom() - 4, r.getWidth() - 4, 3.0f);
                }
                g.setFont (font (Face::interMedium, 10));
                if (sn > 0)
                {
                    g.setColour (isBlack (p) ? juce::Colour (0xffc9ced8) : juce::Colour (0xff4a5160));
                    g.drawText (juce::String (sn), r.withTrimmedTop (2).withHeight (12), juce::Justification::centred, false);
                }
                if (! isBlack (p) && (p % 12 == 0 || p == root))
                {
                    g.setColour (juce::Colour (0xff4a5160));
                    g.drawText (noteName (p), r.withTrimmedBottom (5), juce::Justification::centredBottom, false);
                }
            }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto ch = owner.channel();
        if (owner.sample() == nullptr)
            return;
        const int p = keyAt (e.position);
        if (p < 0)
            return;
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addSectionHeader (noteName (p));
            const juce::Component::SafePointer<SamplerView> view (&owner);
            menu.addItem ("Keep this pitch for the sample", owner.canKeep (p), false, [view, p] { if (view != nullptr) view->keepKey (p); });
            menu.addItem ("Make this the root note", [view, p] { if (view != nullptr) view->setRoot (p); });
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
            return;
        }
        if (e.mods.isAltDown())
            return owner.setRoot (p);
        press (p);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        // slide over the keys to play them one after another
        if (const int p = keyAt (e.position); held >= 0 && p >= 0 && p != held)
        {
            letGo();
            press (p);
        }
    }
    void mouseUp (const juce::MouseEvent&) override { letGo(); }
    void press (int p)
    {
        const auto ch = owner.channel();
        const auto m = js::get (ch, "smp");
        gated = js::truthy (js::get (js::get (m, "env"), "on")) || js::truthy (js::get (m, "loop"));
        if (js::truthy (js::get (js::get (m, "sl"), "on")))
            if (const int i = p - static_cast<int> (num (m, "root", 60)); i >= 0 && i <= js::get (js::get (m, "sl"), "pts").size())
                owner.pickSlice (i);
        held = p;
        owner.played = { owner.channelId(), p };
        owner.showKeep();
        sampler::NoteOptions o;
        o.hold = gated;
        live = owner.onKey && owner.onKey (owner.channelId(), p, true);
        if (live)
        {
            owner.lastNote = owner.infoOf (p, gated ? 30 : .3, o);
            owner.keyAt = juce::Time::getMillisecondCounterHiRes();
            owner.keyEnd = -1;
        }
        else
        {
            o.max = 30;
            owner.playNote (p, gated ? 30 : .3, o);
        }
        repaint();
    }
    void letGo()
    {
        if (held >= 0 && live)
        {
            owner.onKey (owner.channelId(), held, false);
            const auto env = js::get (js::get (owner.channel(), "smp"), "env");
            if (gated)
                owner.keyEnd = juce::Time::getMillisecondCounterHiRes() + (js::truthy (js::get (env, "on")) ? num (env, "r", .15) * 1000 : 12);
        }
        else if (held >= 0 && gated && owner.onStop)
            owner.onStop();
        held = -1;
        repaint();
    }
    SamplerView& owner;
    int held = -1;
    bool gated = false, live = false;
};

// ---------------------------------------------------------------------------
SamplerView::SamplerView (model::ProjectState& st, model::SoundLibrary& lib) : state (st), library (lib)
{
    wave = std::make_unique<Wave> (*this);
    overview = std::make_unique<Overview> (*this);
    keys = std::make_unique<Keys> (*this);
    addAndMakeVisible (*wave);
    addAndMakeVisible (*overview);
    addAndMakeVisible (*keys);
    channelBox.setTooltip ("The sampler channel shown here");
    channelBox.onChange = [this]
    {
        if (auto* chans = js::get (state.project(), "channels").getArray())
        {
            int id = 1;
            for (auto& c : *chans)
                if (js::get (c, "type").toString() == "sampler" && id++ == channelBox.getSelectedId())
                    showChannel (js::get (c, "id").toString());
        }
    };
    newButton.setTooltip ("Add another sampler channel");
    newButton.onClick = [this] { if (onNewSampler) onNewSampler(); };
    prevButton.setTooltip ("The previous sound in the same My sounds folder");
    nextButton.setTooltip ("The next sound in the same My sounds folder");
    prevButton.onClick = [this] { stepSample (-1); };
    nextButton.onClick = [this] { stepSample (1); };
    nameButton.setTooltip ("The sound this sampler plays: click to pick another from My sounds");
    nameButton.onClick = [this] { chooseFromLibrary(); };
    loadButton.setTooltip ("Load an audio file from your computer into this sampler (it goes into My sounds too)");
    loadButton.onClick = [this] { if (onLoadFile) onLoadFile (channelId()); };
    saveButton.setTooltip ("Keep this sample in My sounds, so you can use it in other projects");
    saveButton.onClick = [this] { act ("save"); };
    playButton.setTooltip ("Play the sample the way this channel plays it (Enter)");
    playButton.onClick = [this] { play(); };
    hearButton.setClickingTogglesState (true);
    hearButton.setToggleState (hear, juce::dontSendNotification);
    hearButton.setTooltip ("On: the sample plays after every change, so you hear what it did (not while the song plays)");
    hearButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a6b60));
    hearButton.onClick = [this]
    {
        hear = hearButton.getToggleState();
        if (onSetting)
            onSetting ("smpHear", hear);
    };
    saveNewButton.setTooltip ("Saves the sound the way it is now as a new file in My sounds, on a new channel in the channel rack. The original file, and this channel, go back to how they were.");
    saveNewButton.getProperties().set ("primary", true);
    saveNewButton.onClick = [this] { saveToNewChannel(); };
    addChildComponent (keepButton);
    keepButton.setTooltip ("Keep the pitch of the key you just played: the sample plays like that from now on, on Play and in the channel rack");
    keepButton.onClick = [this] { keepKey (played.second); };
    resetButton.setTooltip ("Undo everything you changed on this sample since you opened it here");
    resetButton.onClick = [this] { resetChanges(); };
    tabs.setTooltip ("One job per tab. A dot marks the tabs that change the sound.");
    tabs.onChange = [this] (int i) { showTab (i); };
    zoomOut.setTooltip ("Zoom out (-)");
    zoomIn.setTooltip ("Zoom in (+, or scroll on the wave)");
    guide (channelBox, "smp-ch");
    guide (nameButton, "smp-sample");
    guide (*wave, "smp-wave");
    guide (tabs, "smp-chop");
    guide (saveNewButton, "smp-save");
    zoomOut.onClick = [this] { zoomAt ((view().v0 + view().v1) / 2, 1 / 1.6); };
    zoomIn.onClick = [this] { zoomAt ((view().v0 + view().v1) / 2, 1.6); };
    zoomPart.setTooltip ("Zoom to the part that plays");
    zoomPart.onClick = [this] { showPart(); };
    zoomAll.setTooltip ("Show the whole sample (F)");
    zoomAll.onClick = [this] { fitView(); };
    for (auto* c : std::initializer_list<juce::Component*> { &channelBox, &newButton, &prevButton, &nameButton, &nextButton, &loadButton, &saveButton, &playButton, &zoomOut,
                                                             &zoomIn, &zoomPart, &zoomAll, &hearButton, &resetButton, &saveNewButton, &tabs })
        addAndMakeVisible (c);
    addChildComponent (emptyA);
    addChildComponent (emptyB);
    addChildComponent (emptyC);
    cardsView.setViewedComponent (&cards, false);
    cardsView.setScrollBarsShown (true, false);
    addAndMakeVisible (cardsView);
    startTimerHz (30);
    refresh();
}

SamplerView::~SamplerView() { stopTimer(); }

juce::String SamplerView::channelId() const
{
    // curCh: the one picked here, else the selected channel if it is a sampler, else the first sampler
    const auto& S = state.project();
    const auto isSampler = [] (const juce::var& c) { return js::truthy (c) && js::get (c, "type").toString() == "sampler"; };
    if (const auto c = model::chan (S, shown); isSampler (c))
        return shown;
    if (const auto c = model::chan (S, js::get (S, "sel")); isSampler (c))
        return js::get (c, "id").toString();
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (isSampler (c))
                return js::get (c, "id").toString();
    return {};
}

juce::var SamplerView::channel() const
{
    const auto id = channelId();
    return id.isEmpty() ? juce::var() : model::chan (state.project(), id);
}

std::shared_ptr<const sampler::Sample> SamplerView::sample() const
{
    const auto ch = channel();
    return js::truthy (ch) ? sampler::viewOf (js::get (ch, "smp")) : nullptr;
}

double SamplerView::dur0() const
{
    const auto s = sample();
    return s != nullptr ? s->seconds() : 1;
}

double SamplerView::regSec() const
{
    const auto m = js::get (channel(), "smp");
    return (num (m, "e", 1) - num (m, "s", 0)) * dur0();
}

SamplerView::View& SamplerView::view() { return views[channelId()]; }

void SamplerView::zoomAt (double f, double factor)
{
    const auto s = sample();
    if (s == nullptr)
        return;
    auto& V = view();
    const double minSpan = std::min (1.0, 48.0 / s->length);
    const double span = std::clamp ((V.v1 - V.v0) / factor, minSpan, 1.0), a = std::clamp (f - (f - V.v0) / (V.v1 - V.v0) * span, 0.0, 1 - span);
    V.v0 = a;
    V.v1 = a + span;
    repaint();
}

void SamplerView::fitView()
{
    view() = {};
    repaint();
}

void SamplerView::showPart()
{
    const auto m = js::get (channel(), "smp");
    const double s = num (m, "s", 0), e = num (m, "e", 1), pad = (e - s) * .04;
    view() = { std::max (0.0, s - pad), std::min (1.0, e + pad) };
    repaint();
}

double SamplerView::zero (double f) const
{
    const auto s = sample();
    return snap && s != nullptr ? sampler::zeroCrossing (*s, f) : f;
}

void SamplerView::setFrom (const juce::String& k, double f)
{
    auto m = js::get (channel(), "smp");
    const auto s = sample();
    if (s == nullptr)
        return;
    const double eps = 1.0 / std::max (64, s->length);
    const double ms = num (m, "s", 0), me = num (m, "e", 1), la = num (m, "la", ms), lb = num (m, "lb", me), reg = (me - ms) * s->seconds();
    if (k == "s")
        js::set (m, "s", std::clamp (zero (f), 0.0, me - eps * 32));
    else if (k == "e")
        js::set (m, "e", std::clamp (zero (f), ms + eps * 32, 1.0));
    else if (k == "la")
        js::set (m, "la", std::clamp (zero (f), ms, lb - eps * 32));
    else if (k == "lb")
        js::set (m, "lb", std::clamp (zero (f), la + eps * 32, me));
    else if (k == "fi")
        js::set (m, "fi", std::clamp ((f - ms) * s->seconds(), 0.0, reg));
    else if (k == "fo")
        js::set (m, "fo", std::clamp ((me - f) * s->seconds(), 0.0, reg));
    if (k == "s" || k == "e")
    {
        const double ns = num (m, "s", 0), ne = num (m, "e", 1);
        js::set (m, "la", std::clamp (num (m, "la", ns), ns, ne));
        js::set (m, "lb", std::clamp (num (m, "lb", ne), num (m, "la", ns), ne));
    }
}

void SamplerView::after (bool slices)
{
    auto ch = channel();
    if (! js::truthy (ch))
        return;
    auto m = js::get (ch, "smp");
    js::spreadInto (m, model::smpFill (m));
    const auto sl = js::get (m, "sl");
    if (slices && js::truthy (js::get (sl, "on")) && ! js::truthy (js::get (sl, "man")))
        sampler::autoSlice (m, num (state.project(), "bpm", 120));
}

void SamplerView::commitThen (const std::function<void (juce::var&, juce::var&)>& change, bool slices)
{
    auto ch = channel();
    if (! js::truthy (ch))
        return;
    state.commit();
    auto m = js::get (ch, "smp");
    change (m, ch);
    after (slices);
    dirty = true;
    state.changed();
}

void SamplerView::gestureThen (const std::function<void (juce::var&, juce::var&)>& change, bool slices)
{
    auto ch = channel();
    if (! js::truthy (ch))
        return;
    state.beginGesture(); // one undo step for the whole drag (the app ends it when the mouse is let go)
    auto m = js::get (ch, "smp");
    change (m, ch);
    after (slices);
    dirty = true;
    state.changed();
}

// a key's pitch as the sample's own: from now on the root note, Play and the channel rack's steps sound
// the way that key did
bool SamplerView::canKeep (int key) const
{
    const auto m = js::get (channel(), "smp");
    return sample() != nullptr && ! js::truthy (js::get (js::get (m, "sl"), "on")) && key >= 0 && key != static_cast<int> (num (m, "root", 60));
}

void SamplerView::keepKey (int key)
{
    if (! canKeep (key))
        return;
    const double want = num (channel(), "tune", 0) + key - num (js::get (channel(), "smp"), "root", 60), pitch = std::clamp (want, -24.0, 24.0);
    played = {};
    commitThen ([pitch] (juce::var&, juce::var& ch) { js::set (ch, "tune", pitch); });
    if (onToast)
        onToast ((juce::exactlyEqual (want, pitch) ? juce::String ("Kept: the sample plays ") : juce::String ("That is as far as it goes: the sample plays "))
                     + signedText (pitch, 0, " semitones") + " now", {});
}

void SamplerView::showKeep()
{
    const int key = played.first == channelId() ? played.second : -1;
    const bool can = canKeep (key);
    if (can)
        keepButton.setButtonText ("Keep " + noteName (key) + " (" + signedText (key - num (js::get (channel(), "smp"), "root", 60), 0, "") + ")");
    if (can || keepButton.isVisible())
    {
        keepButton.setVisible (can);
        resized();
        repaint (footArea);
    }
}

void SamplerView::setRoot (int key)
{
    const int was = static_cast<int> (num (js::get (channel(), "smp"), "root", 60));
    if (sample() == nullptr || key == was)
        return;
    const bool sliced = js::truthy (js::get (js::get (js::get (channel(), "smp"), "sl"), "on"));
    played = {};
    commitThen ([key] (juce::var& smp, juce::var&) { js::set (smp, "root", key); });
    if (onToast)
        onToast ("Root note: " + noteName (key) + (sliced ? juce::String() : ". You hear " + noteName (was) + ", which plays " + signedText (was - key, 0, " semitones") + " now"), {});
    // the key that played it as it is until now, so the change is heard (the root itself always sounds the same)
    sampler::NoteOptions o;
    o.max = 1.5;
    o.solo = true;
    if (hear && ! (isSongPlaying && isSongPlaying()))
        playNote (sliced ? key : was, .3, o);
    dirty = false;
}

void SamplerView::playNote (std::optional<double> pitch, double dur, const sampler::NoteOptions& o, double skip)
{
    dirty = false;
    keyAt = -1;
    if (! onPlay)
        return;
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    lastNote = onPlay (channel(), pitch, dur, o, skip);
    last = { pitch, dur, o, skip };
    renderedAt = juce::Time::getMillisecondCounterHiRes();
    renderMs = renderedAt - t0;
    standIn = sampler::StretchCache::shared().busy (js::get (js::get (channel(), "smp"), "sid").toString());
}

std::optional<sampler::NoteInfo> SamplerView::infoOf (std::optional<double> pitch, double dur, const sampler::NoteOptions& o) const
{
    return sampler::noteInfo (channel(), pitch, dur, 48000, num (state.project(), "bpm", 120), o);
}

double SamplerView::elapsed() const { return playedSeconds ? playedSeconds() + last.skip : 0; }

double SamplerView::playSeconds() const
{
    if (js::truthy (js::get (js::get (channel(), "smp"), "loop")))
        return 30;
    sampler::NoteOptions o;
    o.whole = true;
    const auto n = infoOf (std::nullopt, .3, o);
    return n ? (n->parts.empty() ? (n->b - n->a) / n->rate : n->end - n->t) + .05 : 1;
}

bool SamplerView::slideForTest (const juce::String& k, double value)
{
    for (auto& c : cardList)
        for (auto& r : c->rows)
            if (auto* sl = dynamic_cast<SliderRow*> (r.get()); sl != nullptr && sl->moveForTest (k, value))
                return true;
    return false;
}

juce::String SamplerView::pressKeyForTest (int key, bool keep)
{
    keys->press (key);
    keys->letGo();
    const auto text = keepButton.isVisible() ? keepButton.getButtonText() : juce::String ("none");
    if (keep)
        keepButton.onClick();
    return text;
}

double SamplerView::dragSlicePitchForTest (int i, int up)
{
    // the mouse on the slice's number in the wave, dragged up and let go
    wave->createComponentSnapshot (wave->getLocalBounds()); // (it finds where its numbers are when it draws)
    for (auto& h : wave->hits)
        if (h.k == "sp" && h.i == i)
        {
            const auto at = h.rect.getCentre();
            const auto ev = [this, at] (float dy)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.translated (0, dy), juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, wave.get(), wave.get(), now, at, now, 1, dy != 0);
            };
            wave->mouseDown (ev (0));
            wave->mouseDrag (ev (static_cast<float> (-up)));
            wave->mouseUp (ev (static_cast<float> (-up)));
            break;
        }
    return sampler::slicePitch (js::get (channel(), "smp"), i);
}

void SamplerView::pickSlice (int i)
{
    slice = std::max (0, i);
    updateValues();
    wave->repaint();
}

void SamplerView::pitchSlice (int i, double semitones)
{
    if (juce::exactlyEqual (sampler::slicePitch (js::get (channel(), "smp"), i), semitones))
        return;
    gestureThen ([i, semitones] (juce::var& smp, juce::var&) { sampler::setSlicePitch (smp, i, semitones); });
    playSlice = true; // (heard on that slice, when the mouse lets go)
}

void SamplerView::hearChange()
{
    if (playSlice)
    {
        playSlice = false;
        const bool other = isNotePlaying && isNotePlaying() && last.o.whole;
        if (! other && hear && ! (isSongPlaying && isSongPlaying()))
        {
            sampler::NoteOptions o;
            o.solo = true;
            playNote (num (js::get (channel(), "smp"), "root", 60) + slice, .3, o);
            return;
        }
    }
    const bool playing = ! juce::exactlyEqual (last.dur, 0.0) && keyAt < 0 && lastNote && isNotePlaying && isNotePlaying();
    if (playing)
    {
        // it goes on from the same place in the sample, changed; from the start when another part plays now
        const auto was = *lastNote;
        const auto p = last;
        const double dur = p.o.whole ? playSeconds() : p.dur;
        const auto now = infoOf (p.pitch, dur, p.o);
        if (! now)
            return;
        const bool samePart = std::abs (now->a / now->D - was.a / was.D) < 1e-6 && std::abs (now->b / now->D - was.b / was.D) < 1e-6 && now->loop == was.loop;
        const double skip = samePart ? elapsed() * (was.rate / was.D) / (now->rate / now->D) + renderMs / 1000 : 0;
        if (skip < now->end - .03)
            playNote (p.pitch, dur, p.o, skip);
        return;
    }
    if (! hear || (isSongPlaying && isSongPlaying()))
        return;
    sampler::NoteOptions o;
    o.whole = true;
    o.hold = js::truthy (js::get (js::get (channel(), "smp"), "loop")) || js::truthy (js::get (js::get (js::get (channel(), "smp"), "env"), "on"));
    o.max = 4;
    playNote (std::nullopt, std::min (4.0, playSeconds()), o);
}

void SamplerView::listenAt (double f)
{
    // a click on the waveform: hear it from there (with chop on, the slice under the pointer)
    const auto m = js::get (channel(), "smp");
    const auto sl = js::get (m, "sl");
    sampler::NoteOptions o;
    o.max = 30;
    o.solo = true;
    if (js::truthy (js::get (sl, "on")))
    {
        std::vector<double> cuts { num (m, "s", 0) };
        if (auto* pts = js::get (sl, "pts").getArray())
            for (auto& p : *pts)
                cuts.push_back (js::toNumber (p));
        cuts.push_back (num (m, "e", 1));
        int i = 0;
        for (size_t j = 0; j + 1 < cuts.size(); ++j)
            if (f >= cuts[j] && f < cuts[j + 1])
                i = static_cast<int> (j);
        pickSlice (i);
        playNote (num (m, "root", 60) + i, .3, o);
        return;
    }
    const bool loop = js::truthy (js::get (m, "loop"));
    if (! (f < num (m, "s", 0) || f >= num (m, "e", 1)))
        o.from = f;
    o.hold = loop || js::truthy (js::get (js::get (m, "env"), "on"));
    playNote (std::nullopt, loop ? 8 : 30, o);
}

void SamplerView::play()
{
    const auto ch = channel();
    if (sample() == nullptr)
        return;
    if (isNotePlaying && isNotePlaying())
    {
        if (onStop)
            onStop();
        return;
    }
    const auto m = js::get (ch, "smp");
    sampler::NoteOptions o;
    o.hold = js::truthy (js::get (m, "loop")) || js::truthy (js::get (js::get (m, "env"), "on"));
    o.max = 30;
    o.whole = true; // (chopped or not: the slices are on the keys)
    playNote (std::nullopt, playSeconds(), o);
}

void SamplerView::stepSample (int d)
{
    // the arrows by the sample's name: the previous or next sound in the same My sounds folder
    auto ch = channel();
    if (! js::truthy (ch))
        return;
    const auto sid = js::get (js::get (ch, "smp"), "sid").toString();
    const auto* it = sid.isNotEmpty() ? library.bySid (sid) : nullptr;
    auto list = library.items (it != nullptr ? it->folder : juce::String());
    if (list.empty())
        for (auto& x : library.allItems())
            list.push_back (&x);
    if (list.empty())
    {
        if (onToast)
            onToast ("Import sounds into My sounds to flip through them here", {});
        return;
    }
    int i = -1;
    for (size_t k = 0; k < list.size(); ++k)
        if (it != nullptr && list[k]->id == it->id)
            i = static_cast<int> (k);
    const int n = static_cast<int> (list.size());
    const auto* nx = list[static_cast<size_t> ((((i < 0 ? (d > 0 ? -1 : 0) : i) + d) % n + n) % n)];
    const auto nsid = nx->sid, nname = nx->name;
    state.beginGesture();
    sampler::setSample (ch, nsid, nname, true, {}, true, num (state.project(), "bpm", 120));
    state.changed();
    sampler::NoteOptions o;
    o.max = 3;
    o.solo = true;
    playNote (std::nullopt, .3, o);
    if (onHint)
        onHint (nname + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + (nx->folder.isNotEmpty() ? library.path (nx->folder) : juce::String ("My sounds")));
}

void SamplerView::chooseFromLibrary()
{
    auto ch = channel();
    if (! js::truthy (ch))
        return;
    juce::PopupMenu m;
    std::function<void (juce::PopupMenu&, const juce::String&)> fill = [&] (juce::PopupMenu& menu, const juce::String& folder)
    {
        for (auto* f : library.folders (folder))
        {
            juce::PopupMenu sub;
            fill (sub, f->id);
            menu.addSubMenu (f->name, sub);
        }
        for (auto* it : library.items (folder))
            menu.addItem (it->name, [this, sid = it->sid, name = it->name]
            {
                auto c = channel();
                state.commit();
                sampler::setSample (c, sid, name, true, {}, true, num (state.project(), "bpm", 120));
                state.changed();
                sampler::NoteOptions o;
                o.max = 3;
                o.solo = true;
                playNote (std::nullopt, .3, o);
            });
    };
    fill (m, {});
    if (library.count ({}) == 0)
        m.addItem ("My sounds is empty: import sounds first", false, false, nullptr);
    m.addSeparator();
    m.addItem ("Load a file...", [this] { if (onLoadFile) onLoadFile (channelId()); });
    m.addItem ("Sample a Beatbench sound...", [this] { if (onBounce) onBounce (channelId()); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&nameButton));
}

void SamplerView::act (const juce::String& a)
{
    auto ch = channel();
    if (a == "new")
    {
        if (onNewSampler)
            onNewSampler();
        return;
    }
    if (! js::truthy (ch))
        return;
    auto m = js::get (ch, "smp");
    const auto s = sample();
    if (a == "pick")
    {
        chooseFromLibrary();
        return;
    }
    if (a == "file")
    {
        if (onLoadFile)
            onLoadFile (channelId());
        return;
    }
    if (a == "bounce")
    {
        if (onBounce)
            onBounce (channelId());
        return;
    }
    if (s == nullptr)
        return;
    const double bpm = num (state.project(), "bpm", 120);
    if (a == "trim")
    {
        const auto b = sampler::soundBounds (*s);
        if (! b)
        {
            if (onToast)
                onToast ("The sample is silent", {});
            return;
        }
        commitThen ([this, b] (juce::var& smp, juce::var&)
        {
            js::set (smp, "s", zero (b->first));
            js::set (smp, "e", b->second);
        }, true);
        showPart();
        if (onToast)
            onToast ("Trimmed to where the sound is", {});
    }
    else if (a == "whole")
    {
        commitThen ([] (juce::var& smp, juce::var&)
        {
            js::set (smp, "s", 0.0);
            js::set (smp, "e", 1.0);
        }, true);
        fitView();
    }
    else if (a == "loopall")
        commitThen ([] (juce::var& smp, juce::var&)
        {
            js::set (smp, "la", num (smp, "s", 0));
            js::set (smp, "lb", num (smp, "e", 1));
        });
    else if (a == "reslice")
    {
        commitThen ([bpm] (juce::var& smp, juce::var&)
        {
            js::set (js::get (smp, "sl"), "man", false);
            sampler::autoSlice (smp, bpm);
        });
        if (onToast)
            onToast (juce::String (js::get (js::get (m, "sl"), "pts").size() + 1) + " slices", {});
    }
    else if (a == "slpat")
    {
        state.commit();
        const int n = sampler::slicePattern (state.project(), ch);
        if (n == 0)
        {
            if (onToast)
                onToast ("No slices to write", {});
            return;
        }
        js::set (state.project(), "sel", js::get (ch, "id"));
        state.changed();
        if (onOpenRoll)
            onOpenRoll();
        if (onToast)
            onToast ((n < js::get (js::get (m, "sl"), "pts").size() + 1 ? "The first " : "") + juce::String (n) + " slices written into " + js::get (model::curPat (state.project()), "name").toString()
                         + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "move the notes to rearrange the loop",
                     [this] { if (state.undo()) state.changed(); });
    }
    else if (a == "detect")
    {
        const auto r = sampler::detectRoot (*s, num (m, "s", 0), num (m, "e", 1));
        if (! r)
        {
            if (onToast)
                onToast ("Couldn't hear a clear note in this sample (drums and noises have none)", {});
            return;
        }
        commitThen ([r] (juce::var& smp, juce::var&)
        {
            js::set (smp, "root", r->root);
            js::set (smp, "fine", r->fine);
        });
        if (onToast)
            onToast ("Sounds like " + noteName (r->root)
                         + (std::abs (r->fine) >= 3 ? ", " + juce::String (std::abs (r->fine)) + " cents " + (r->fine > 0 ? "flat" : "sharp") + " (fine tune corrects it)" : juce::String()),
                     {});
        sampler::NoteOptions o;
        o.max = 1.5;
        playNote (r->root, .3, o);
    }
    else if (a == "save")
    {
        library.addItem (js::get (m, "sid").toString(), js::get (m, "name").toString().isNotEmpty() ? js::get (m, "name").toString() : js::get (ch, "name").toString(), {},
                         s->seconds(), static_cast<int> (s->channels.size()));
        if (onToast)
            onToast (js::get (m, "name").toString() + " is in My sounds", {});
        refresh();
    }
    else if (a == "bake")
        saveToNewChannel();
    else if (a == "slreset")
        commitThen ([] (juce::var& smp, juce::var&) { js::set (js::get (smp, "sl"), "pitch", juce::Array<juce::var>()); });
    else if (a == "slshuffle")
    {
        // steps of the song's scale up or down from where each slice is: whatever it plays, it stays related
        const auto scale = js::get (state.project(), "scale").toString();
        const auto* steps = model::scaleSteps (scale);
        const auto& sc = steps != nullptr ? *steps : *model::scaleSteps ("minor pentatonic");
        commitThen ([&sc] (juce::var& smp, juce::var&)
        {
            auto& rnd = juce::Random::getSystemRandom();
            for (int i = 1; i <= js::get (js::get (smp, "sl"), "pts").size(); ++i)
            {
                const int up = sc[static_cast<size_t> (rnd.nextInt (static_cast<int> (sc.size())))];
                sampler::setSlicePitch (smp, i, up > 7 ? up - 12 : up);
            }
        });
    }
    else if (a == "bakeslices")
    {
        // each slice, as it sounds on the sampler, saved as a sound of its own
        const auto* it = library.bySid (js::get (m, "sid").toString());
        const auto base = it != nullptr ? it->name : (js::get (m, "name").toString().isNotEmpty() ? js::get (m, "name").toString() : js::get (ch, "name").toString());
        if (! js::truthy (js::get (js::get (m, "sl"), "on")))
            return;
        const auto folder = library.newFolder (it != nullptr ? it->folder : juce::String(), base + " slices");
        const int n = js::get (js::get (m, "sl"), "pts").size() + 1;
        int made = 0;
        for (int i = 0; i < n; ++i)
        {
            auto y = sampler::renderEdit (ch, bpm, i);
            if (y.channels.empty())
                continue;
            if (y.peak > .999f)
                for (auto& c : y.channels)
                    for (auto& v : c)
                        v *= .999f / y.peak;
            const auto name = base + " " + juce::String (i + 1).paddedLeft ('0', 2);
            const auto sid = sampler::SampleStore::shared().store (y.channels, y.sampleRate, name);
            library.addItem (sid, name, folder, static_cast<double> (y.channels[0].size()) / y.sampleRate, static_cast<int> (y.channels.size()));
            ++made;
        }
        if (onToast)
            onToast (juce::String (made) + " slices saved in " + library.path (folder), {});
    }
}

namespace
{
// the settings that change the sound, compared as they are filled in
bool sameEdit (const juce::var& a, const juce::var& b) { return js::deepEqual (model::smpFill (js::deepCopy (a)), model::smpFill (js::deepCopy (b))); }
} // namespace

bool SamplerView::isEdited() const
{
    const auto it = opened.find (channelId());
    const auto ch = channel();
    return it != opened.end() && sample() != nullptr
        && (! sameEdit (it->second.smp, js::get (ch, "smp")) || std::abs (js::toNumber (it->second.tune) - num (ch, "tune", 0)) > 1e-9);
}

void SamplerView::resetChanges()
{
    auto ch = channel();
    const auto it = opened.find (channelId());
    if (! isEdited())
        return;
    state.commit();
    js::set (ch, "smp", js::deepCopy (it->second.smp));
    js::set (ch, "tune", it->second.tune);
    dirty = true;
    state.changed();
    if (onToast)
        onToast (js::get (ch, "name").toString() + " is back to how it was when you opened it", {});
}

juce::String SamplerView::saveToNewChannel()
{
    auto ch = channel();
    if (sample() == nullptr)
        return {};
    if (onStop)
        onStop();
    const auto m = js::get (ch, "smp");
    const auto* it = library.bySid (js::get (m, "sid").toString());
    const auto original = js::get (ch, "name").toString();
    // "Kick edit", then "Kick edit 2", ...
    auto base = it != nullptr ? it->name : (js::get (m, "name").toString().isNotEmpty() ? js::get (m, "name").toString() : original);
    base = base.trimCharactersAtEnd ("0123456789").trimEnd().endsWith (" edit") ? base.upToLastOccurrenceOf (" edit", false, false) : base;
    base = base.substring (0, 32).trimEnd() + " edit";
    const auto taken = [&] (const juce::String& n)
    {
        for (auto& x : library.allItems())
            if (x.name == n)
                return true;
        for (auto& c : *js::get (state.project(), "channels").getArray())
            if (js::get (c, "name").toString() == n)
                return true;
        return false;
    };
    auto name = base;
    for (int i = 2; taken (name); ++i)
        name = base + " " + juce::String (i);
    const auto folder = it != nullptr ? it->folder : juce::String();

    juce::MouseCursor::showWaitCursor();
    const auto saved = sampler::saveEdit (ch, num (state.project(), "bpm", 120), name);
    juce::MouseCursor::hideWaitCursor();
    if (! saved)
    {
        if (onToast)
            onToast ("There is nothing to save here", {});
        return {};
    }
    library.addItem (saved->sid, name, folder, saved->seconds, saved->channels);

    const bool edited = isEdited();
    state.commit(); // the new channel and the old one going back: one undo step
    ch = channel();
    auto c = js::deepCopy (ch); // (its level, pan and effects too, so it sounds the same)
    const auto id = model::nid();
    js::set (c, "id", id);
    js::set (c, "name", name);
    js::set (c, "color", sampler::sampleColour (name));
    js::set (c, "smp", saved->smp);
    js::set (c, "tune", 0.0);
    js::set (c, "mute", false);
    js::set (c, "solo", false);
    if (const auto o = opened.find (channelId()); edited && o != opened.end())
    {
        js::set (ch, "smp", js::deepCopy (o->second.smp));
        js::set (ch, "tune", o->second.tune);
    }
    auto* list = js::get (state.project(), "channels").getArray();
    int at = list->size();
    for (int i = 0; i < list->size(); ++i)
        if (js::get (list->getReference (i), "id") == js::get (ch, "id"))
            at = i + 1;
    list->insert (at, c);
    js::set (state.project(), "sel", id);
    shown = id;
    state.changed();
    refresh();
    if (onSaved)
        onSaved (id);
    if (onToast)
        onToast (name + " is on its own channel now" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + original + (edited ? " is back to how it was" : " stays as it is"), {});
    return id;
}

void SamplerView::setOptions (bool snapMarkers, bool hearChanges)
{
    snap = snapMarkers;
    hear = hearChanges;
    hearButton.setToggleState (hear, juce::dontSendNotification);
    refresh();
}

void SamplerView::showTab (int i)
{
    tab = std::clamp (i, 0, 5);
    tabs.setChosen (tab);
    cardsView.setViewPosition (0, 0);
    refresh();
}

std::vector<bool> SamplerView::tabsInUse() const
{
    const auto ch = channel();
    const auto m = js::get (ch, "smp");
    if (sample() == nullptr)
        return {};
    const auto on = [&m] (const juce::String& k) { return js::truthy (getK (m, k)); };
    return { num (m, "s", 0) > 0 || num (m, "e", 1) < 1 || num (m, "fi", 0) > 0 || num (m, "fo", 0) > 0 || on ("rev"),
             std::abs (num (ch, "tune", 0)) > 0 || std::abs (num (m, "fine", 0)) > 0 || std::abs (num (js::get (m, "fit"), "beats", 0)) > 0,
             std::abs (num (m, "gain", 0)) > 0 || on ("norm") || on ("env.on") || on ("cut"),
             getK (m, "flt.type").toString() != "off",
             on ("loop"),
             on ("sl.on") };
}

juce::String SamplerView::structureKey() const
{
    const auto ch = channel();
    if (! js::truthy (ch))
        return "none";
    const auto m = js::get (ch, "smp");
    const auto sl = js::get (m, "sl");
    return juce::String (tab) + "|" + channelId() + "|" + js::get (m, "sid").toString() + "|" + (sample() != nullptr ? "1" : "0") + "|" + js::get (js::get (m, "env"), "on").toString() + "|"
         + js::get (js::get (m, "flt"), "type").toString() + "|" + js::get (m, "loop").toString() + "|" + js::get (sl, "on").toString() + "|" + js::get (sl, "by").toString()
         + "|" + js::get (m, "rev").toString() + js::get (m, "norm").toString() + js::get (m, "cut").toString() + (snap ? "s" : "") + "|" + js::get (js::get (m, "fit"), "mode").toString()
         + "|" + js::get (js::get (m, "fit"), "beats").toString() + "|" + js::get (m, "root").toString() + "|" + js::get (sl, "n").toString() + js::get (sl, "div").toString() + juce::String (model::slicesKeepLength (sl) ? 1 : 0) + (js::get (sl, "pitch").size() > 0 ? "p" : "")
         + "|" + juce::String (library.bySid (js::get (m, "sid").toString()) != nullptr ? 1 : 0);
}

void SamplerView::rebuildCards()
{
    cards.removeAllChildren();
    if (! cardList.empty())
    {
        for (auto& c : cardList)
            retired.push_back (std::move (c));
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<SamplerView> (this)] { if (self != nullptr) self->retired.clear(); });
    }
    cardList.clear();
    const auto ch = channel();
    const auto s = sample();
    if (! js::truthy (ch))
        return;
    const auto m = js::get (ch, "smp");
    const auto env = js::get (m, "env"), flt = js::get (m, "flt"), sl = js::get (m, "sl"), fit = js::get (m, "fit");
    const bool has = s != nullptr;
    const auto getCh = [this] { return channel(); };
    const auto spans = [this]
    {
        const auto mm = js::get (channel(), "smp");
        return std::make_pair (regSec(), (num (mm, "lb", 1) - num (mm, "la", 0)) * dur0());
    };
    const auto slider = [&] (const juce::String& k, bool dis = false)
    {
        return std::make_unique<SliderRow> (*this, k, dis, getCh,
                                            [this, k] (double v)
                                            {
                                                auto c = channel();
                                                state.beginGesture();
                                                if (defOf (k).onChannel)
                                                    js::set (c, k, v);
                                                else
                                                {
                                                    auto mm = js::get (c, "smp");
                                                    setK (mm, k, v);
                                                    if (k == "sl.sens")
                                                    {
                                                        sampler::autoSlice (mm, num (state.project(), "bpm", 120));
                                                        js::set (js::get (mm, "sl"), "man", false);
                                                    }
                                                }
                                                after();
                                                dirty = true;
                                                state.changed();
                                            },
                                            nullptr, spans);
    };
    const auto toggle = [this] (const juce::String& k, bool on, const juce::String& label, const juce::String& help)
    {
        return ButtonsRow::B { label, help, [this, k]
        {
            if (k == "snap")
            {
                snap = ! snap;
                if (onSetting)
                    onSetting ("smpSnap", snap);
                refresh();
                return;
            }
            commitThen ([this, k] (juce::var& mm, juce::var&)
            {
                if (k == "rev")
                {
                    // flip every marker too, so the same part of the sound stays selected
                    const auto fl = [] (double x) { return 1 - x; };
                    const double s0 = num (mm, "s", 0), e0 = num (mm, "e", 1), la = num (mm, "la", s0), lb = num (mm, "lb", e0), fi = num (mm, "fi", 0), fo = num (mm, "fo", 0);
                    js::set (mm, "s", fl (e0));
                    js::set (mm, "e", fl (s0));
                    js::set (mm, "la", fl (lb));
                    js::set (mm, "lb", fl (la));
                    js::set (mm, "fi", fo);
                    js::set (mm, "fo", fi);
                    juce::Array<juce::var> pts;
                    if (auto* p = js::get (js::get (mm, "sl"), "pts").getArray())
                        for (int i = p->size(); --i >= 0;)
                            pts.add (fl (js::toNumber (p->getReference (i))));
                    juce::Array<juce::var> pitch;
                    for (int i = pts.size(); i >= 0; --i)
                        pitch.add (sampler::slicePitch (mm, i));
                    js::set (js::get (mm, "sl"), "pts", pts);
                    js::set (js::get (mm, "sl"), "pitch", pitch);
                    js::set (mm, "rev", ! js::truthy (js::get (mm, "rev")));
                    auto& V = view();
                    V = { fl (V.v1), fl (V.v0) };
                }
                else
                    setK (mm, k, ! js::truthy (getK (mm, k)));
            });
        }, on, true, true };
    };
    const auto seg = [this] (const juce::String& k, const juce::String& cur, std::vector<std::pair<juce::String, juce::String>> opts, const juce::String& help)
    {
        std::vector<ButtonsRow::B> bs;
        for (auto& [v, l] : opts)
            bs.push_back ({ l, help, [this, k, v = v]
            {
                const auto mm = js::get (channel(), "smp");
                const juce::var value = v == "0" ? juce::var (false) : v == "1" ? juce::var (true) : juce::var (v);
                if (getK (mm, k).toString() == value.toString())
                    return;
                commitThen ([this, k, value] (juce::var& m2, juce::var&)
                {
                    setK (m2, k, value);
                    if (k == "loop" && static_cast<bool> (value))
                    {
                        const double s0 = num (m2, "s", 0), e0 = num (m2, "e", 1), la = num (m2, "la", s0), lb = num (m2, "lb", e0);
                        if (lb - la < .002 || (la <= s0 && lb >= e0))
                        {
                            js::set (m2, "la", s0);
                            js::set (m2, "lb", e0);
                        }
                    }
                    if (k == "sl.on" || k == "sl.by")
                    {
                        auto s2 = js::get (m2, "sl");
                        js::set (s2, "man", false);
                        if (js::truthy (js::get (s2, "on")))
                            sampler::autoSlice (m2, num (state.project(), "bpm", 120));
                        if (k == "sl.on" && static_cast<bool> (value))
                            js::set (m2, "cut", true);
                    }
                });
            }, cur == v, true, true });
        return bs;
    };
    const auto note = [] (std::function<juce::String()> f, int h = 34) { return std::make_unique<TextRow> (std::move (f), h); };
    const auto addCard = [this] (std::unique_ptr<Card> c)
    {
        cards.addAndMakeVisible (*c);
        cardList.push_back (std::move (c));
    };
    const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));

    using Bs = std::vector<ButtonsRow::B>;
    const auto page = [&] (int t, const juce::String& title, bool lit = false) { return tab == t ? std::make_unique<Card> (title, lit) : nullptr; };

    // 0 Trim
    if (auto c = page (0, "Part that plays"))
    {
        c->add (note ([this, has]
        {
            if (! has)
                return juce::String ("Plays - to -");
            const auto mm = js::get (channel(), "smp");
            return fmtS (num (mm, "s", 0) * dur0()) + " to " + fmtS (num (mm, "e", 1) * dur0()) + "  (" + fmtS (regSec()) + " of " + fmtS (dur0()) + ")";
        }, 22));
        c->add (std::make_unique<ButtonsRow> (Bs {
            { "Trim silence", "Move Start and End in to where the sound begins and ends", [this] { act ("trim"); } },
            { "Whole sample", "Play all of it again: Start and End back at the edges", [this] { act ("whole"); } } }));
        c->add (std::make_unique<ButtonsRow> (Bs {
            toggle ("snap", snap, "Snap to clean cuts", "Markers you drag land where the wave crosses zero, so cuts never click") }));
        addCard (std::move (c));
    }
    if (auto c = page (0, "Fades"))
    {
        c->add (slider ("fi"));
        c->add (slider ("fo"));
        addCard (std::move (c));
    }
    if (auto c = page (0, "Direction"))
    {
        c->add (std::make_unique<ButtonsRow> (Bs { toggle ("rev", js::truthy (js::get (m, "rev")), "Reverse", "Play the sample backwards") }));
        c->add (note ([] { return juce::String ("Plays it backwards. The same part of the sound stays picked."); }));
        addCard (std::move (c));
    }
    // 1 Pitch & tempo
    if (auto c = page (1, "Pitch", std::abs (num (ch, "tune", 0)) > 0 || std::abs (num (m, "fine", 0)) > 0))
    {
        c->add (slider ("tune"));
        c->add (slider ("fine"));
        c->add (note ([this]
        {
            return js::truthy (js::get (js::get (js::get (channel(), "smp"), "sl"), "on")) ? juce::String ("Moves every slice. For one slice, use Chop, Pitch slices.")
                                                                                          : juce::String ("Or click a key above to try a pitch, then press Keep at the bottom.");
        }));
        addCard (std::move (c));
    }
    if (auto c = page (1, "Fit to the tempo", num (fit, "beats", 0) != 0))
    {
        const double beats = has ? sampler::fitBeats (m, regSec(), num (state.project(), "bpm", 120)) : 0;
        std::vector<std::pair<double, juce::String>> fits { { 0, "Off" }, { -1, beats > 0 ? "Auto (" + juce::String (beats) + (beats == 1 ? " beat)" : " beats)") : juce::String ("Auto") },
                                                             { 1, "1 beat" }, { 2, "2 beats" }, { 4, "1 bar" }, { 8, "2 bars" }, { 16, "4 bars" }, { 32, "8 bars" } };
        c->add (std::make_unique<ComboRow> ("Length", "Make the part that plays exactly this long at the song's tempo, so loops stay in time when the tempo changes.", fits,
                                            num (fit, "beats", 0), [this] (double v)
                                            {
                                                commitThen ([v] (juce::var& mm, juce::var&)
                                                {
                                                    js::set (js::get (mm, "fit"), "beats", v);
                                                    js::set (js::get (mm, "sl"), "man", false);
                                                }, true);
                                            }));
        if (num (fit, "beats", 0) != 0)
            c->add (std::make_unique<ButtonsRow> (seg ("fit.mode", js::get (fit, "mode").toString(), { { "stretch", "Keep the pitch" }, { "resample", "Like a record" } },
                                                       "Keep the pitch: only the length changes. Like a record: it is sped up or slowed down, and the pitch follows.")));
        c->add (note ([this, has, dot]
        {
            if (! has)
                return juce::String();
            const auto mm = js::get (channel(), "smp");
            const double bpm = num (state.project(), "bpm", 120), b = sampler::fitBeats (mm, regSec(), bpm);
            if (b <= 0)
                return fmtS (regSec()) + " long, at its own speed. For a drum loop or a melody, pick how many bars it is.";
            const juce::String what = b >= 4 && std::fmod (b, 4) == 0 ? juce::String (b / 4) + (b > 4 ? " bars" : " bar") : juce::String (b) + (b == 1 ? " beat" : " beats");
            return fmtS (regSec()) + " becomes " + what + " (" + fmtS (b * 60 / bpm) + " at " + juce::String (bpm) + " BPM)";
        }, 48));
        addCard (std::move (c));
    }
    if (auto c = page (1, "Root note"))
    {
        std::vector<std::pair<double, juce::String>> roots;
        for (int n = 0; n <= 127; ++n)
            roots.emplace_back (n, noteName (n));
        c->add (std::make_unique<ComboRow> ("Key", "The key that plays the sample at its own pitch. A step in the channel rack plays this key.", roots,
                                            num (m, "root", 60), [this] (double v)
                                            {
                                                setRoot (static_cast<int> (v));
                                            },
                                            Bs { { "Detect", "Listen for the sample's note and set the root note and fine tune", [this] { act ("detect"); } } }));
        c->add (note ([this]
        {
            const int root = static_cast<int> (num (js::get (channel(), "smp"), "root", 60));
            return "The key that plays the sample as it is. It moves where your notes sit on the keyboard, not the sound of " + noteName (root) + " itself: use Pitch for that.";
        }, 52));
        addCard (std::move (c));
    }
    // 2 Volume
    if (auto c = page (2, "Level"))
    {
        c->add (slider ("gain"));
        c->add (std::make_unique<ButtonsRow> (Bs { toggle ("norm", js::truthy (js::get (m, "norm")), "Normalize", "Bring the part that plays up to full volume") }));
        addCard (std::move (c));
    }
    if (auto c = page (2, "Notes"))
    {
        const bool envOn = js::truthy (js::get (env, "on"));
        c->lit = envOn;
        c->setSeg (seg ("env.on", envOn ? "1" : "0", { { "0", "One-shot" }, { "1", "Envelope" } },
                        "One-shot plays the whole sample on every note. Envelope follows the note: attack, decay, sustain while held, release after."));
        if (envOn)
            for (auto k : { "env.a", "env.d", "env.s", "env.r" })
                c->add (slider (k));
        else
            c->add (note ([] { return juce::String ("Every note plays the sample to its end, however short the note is. Best for drums. Envelope makes it stop when the note does, for melodies and pads."); }, 66));
        addCard (std::move (c));
    }
    if (auto c = page (2, "Overlaps"))
    {
        c->add (std::make_unique<ButtonsRow> (Bs {
            toggle ("cut", js::truthy (js::get (m, "cut")), "Cut itself", "A new note stops the one still playing on this channel (open hats, vocal chops, 808s)") }));
        c->add (note ([] { return juce::String ("On: a new note stops the last one. Off: they ring over each other."); }));
        addCard (std::move (c));
    }
    // 3 Filter
    {
        const auto type = js::get (flt, "type").toString();
        const bool on = type != "off";
        if (auto c = page (3, "Kind", on))
        {
            c->add (std::make_unique<ButtonsRow> (seg ("flt.type", type, { { "off", "Off" }, { "lp", "Darker" }, { "hp", "Thinner" }, { "bp", "Telephone" } },
                                                       "Darker (low-pass) keeps the lows, Thinner (high-pass) keeps the highs, Telephone (band-pass) keeps a slice in between")));
            c->add (note ([type]
            {
                return juce::String (type == "lp" ? "Low-pass: only what is below the cutoff is heard." : type == "hp" ? "High-pass: only what is above the cutoff is heard."
                                     : type == "bp" ? "Band-pass: only what is around the cutoff is heard." : "Pick one to filter the sample.");
            }));
            addCard (std::move (c));
        }
        if (on)
            if (auto c = page (3, "Where and how sharp"))
            {
                c->add (slider ("flt.cut"));
                c->add (slider ("flt.res"));
                addCard (std::move (c));
            }
    }
    // 4 Loop
    {
        const bool loop = js::truthy (js::get (m, "loop")), chopped = js::truthy (js::get (sl, "on"));
        if (auto c = page (4, "Loop", loop))
        {
            c->setSeg (seg ("loop", loop ? "1" : "0", { { "0", "Off" }, { "1", "On" } }, "Held notes keep playing the part between the loop markers"));
            c->add (note ([this, chopped]
            {
                const auto mm = js::get (channel(), "smp");
                if (! js::truthy (js::get (mm, "loop")))
                    return juce::String ("Turn it on for pads, strings and drones: the note sounds for as long as you hold it. To repeat a drum loop, place it in a pattern instead.");
                if (chopped)
                    return juce::String ("Chop is on, and slices don't loop. Turn Chop off to hear the loop.");
                return "Repeats " + fmtS ((num (mm, "lb", 1) - num (mm, "la", 0)) * dur0()) + " while a note is held. Drag the orange handles above the wave to choose the piece.";
            }, 66));
            if (loop)
                c->add (std::make_unique<ButtonsRow> (Bs { { "Loop the whole part", "Loop everything between Start and End", [this] { act ("loopall"); } } }));
            addCard (std::move (c));
        }
        if (loop)
            if (auto c = page (4, "Smooth the join"))
            {
                c->add (slider ("xf"));
                c->add (note ([this]
                {
                    const auto mm = js::get (channel(), "smp");
                    if (num (js::get (mm, "fit"), "beats", 0) != 0 && num (mm, "la", 0) * dur0() < .001)
                        return juce::String ("This loop starts at the very start of the sample and keeps the tempo, so there is nothing to blend. Move the left orange handle in a little.");
                    return juce::String ("Hear a click or a bump each time it repeats? Turn this up a little.");
                }, 52));
                addCard (std::move (c));
            }
    }
    // 5 Chop
    {
        const bool on = js::truthy (js::get (sl, "on"));
        const auto by = js::get (sl, "by").toString();
        if (auto c = page (5, "1. Cut it", on))
        {
            c->setSeg (seg ("sl.on", on ? "1" : "0", { { "0", "Off" }, { "1", "On" } }, "Cut the sample into slices, each on its own note"));
            if (on)
            {
                c->add (std::make_unique<ButtonsRow> (seg ("sl.by", by, { { "equal", "Equal parts" }, { "beats", "Beats" }, { "trans", "Every hit" } },
                                                           "Equal parts, every beat at the tempo, or at each hit (drum loops)")));
                if (by == "equal")
                {
                    std::vector<std::pair<double, juce::String>> ns;
                    for (int n : { 2, 3, 4, 6, 8, 12, 16, 24, 32 })
                        ns.emplace_back (n, juce::String (n));
                    c->add (std::make_unique<ComboRow> ("Slices", "How many equal slices", ns, num (sl, "n", 8), [this] (double v)
                    {
                        commitThen ([v] (juce::var& mm, juce::var&)
                        {
                            js::set (js::get (mm, "sl"), "n", v);
                            js::set (js::get (mm, "sl"), "man", false);
                        }, true);
                    }));
                }
                else if (by == "beats")
                    c->add (std::make_unique<ComboRow> ("Every", "How long each slice is", std::vector<std::pair<double, juce::String>> {
                        { 1, "beat" }, { 2, juce::String (juce::CharPointer_UTF8 ("\xc2\xbd beat")) }, { 4, juce::String (juce::CharPointer_UTF8 ("\xc2\xbc beat")) },
                        { 8, juce::String (juce::CharPointer_UTF8 ("\xe2\x85\x9b beat")) } }, num (sl, "div", 4), [this] (double v)
                    {
                        commitThen ([v] (juce::var& mm, juce::var&)
                        {
                            js::set (js::get (mm, "sl"), "div", v);
                            js::set (js::get (mm, "sl"), "man", false);
                        }, true);
                    }));
                else
                    c->add (slider ("sl.sens"));
                c->add (std::make_unique<ButtonsRow> (Bs { { "Cut again", "Cut again with these settings (cuts you moved yourself go)", [this] { act ("reslice"); } } }));
            }
            else
                c->add (note ([] { return juce::String ("Turn it on: each slice gets its own key, from the root note up."); }));
            addCard (std::move (c));
        }
        if (on)
        {
            if (auto c = page (5, "2. Check the cuts"))
            {
                c->add (note ([this]
                {
                    const auto mm = js::get (channel(), "smp");
                    const int n = js::get (js::get (mm, "sl"), "pts").size() + 1, root = static_cast<int> (num (mm, "root", 60));
                    return juce::String (n) + " slices, on the keys " + noteName (root) + " to " + noteName (std::min (127, root + n - 1))
                         + ". Click a slice in the wave to hear it. Drag a line to move it, double-click to add one, right-click one to remove it.";
                }, 84));
                addCard (std::move (c));
            }
            if (auto c = page (5, "3. Pitch slices", js::get (sl, "pitch").size() > 0))
            {
                c->add (note ([this]
                {
                    const auto mm = js::get (channel(), "smp");
                    const int n = js::get (js::get (mm, "sl"), "pts").size() + 1;
                    return "Slice " + juce::String (std::min (slice, n - 1) + 1) + " of " + juce::String (n) + ". Click another in the wave to pick it, or drag its number up or down.";
                }, 38));
                auto row = std::make_unique<SliderRow> (*this, "slicePitch", false, getCh,
                                                        [this] (double v)
                                                        {
                                                            const int n = js::get (js::get (js::get (channel(), "smp"), "sl"), "pts").size() + 1;
                                                            pitchSlice (std::min (slice, n - 1), v);
                                                        },
                                                        nullptr, spans);
                row->own = [this]
                {
                    const auto mm = js::get (channel(), "smp");
                    return sampler::slicePitch (mm, std::min (slice, js::get (js::get (mm, "sl"), "pts").size()));
                };
                row->update();
                c->add (std::move (row));
                c->add (std::make_unique<ButtonsRow> (Bs {
                    toggle ("sl.keep", model::slicesKeepLength (sl), "Keep length", "On: a slice lasts as long at any pitch, so the loop stays in time. Off: higher is shorter and lower is longer, like a record."),
                    { "Shuffle in key", "Give every slice a random pitch from the song's key (A minor pentatonic when no key is set). The first slice stays as it is.", [this] { act ("slshuffle"); } },
                    { "Reset", "All slices back to their own pitch", [this] { act ("slreset"); }, false, js::get (sl, "pitch").size() > 0 } }));
                addCard (std::move (c));
            }
            if (auto c = page (5, "4. Use them"))
            {
                c->add (std::make_unique<ButtonsRow> (Bs {
                    { "Make a pattern", "Write the slices into this channel's notes in the current pattern, then open the piano roll to rearrange them", [this] { act ("slpat"); } } }));
                c->add (note ([] { return juce::String ("Puts the slices in order in the piano roll. Move the notes to make something new."); }, 38));
                c->add (std::make_unique<ButtonsRow> (Bs {
                    { "Save slices", "Save every slice as its own sound, in a new folder in My sounds", [this] { act ("bakeslices"); } } }));
                addCard (std::move (c));
            }
        }
    }
    for (auto& c : cardList)
        c->setEnabled (has);
}

void SamplerView::updateValues()
{
    for (auto& c : cardList)
        c->update();
    resized(); // (a hint may need another line now)
}

void SamplerView::refresh()
{
    // remember each channel as it was when it was opened here (again when it plays another sound)
    if (const auto c0 = channel(); js::truthy (c0))
        if (const auto o = opened.find (channelId()); o == opened.end() || js::get (o->second.smp, "sid").toString() != js::get (js::get (c0, "smp"), "sid").toString())
            opened[channelId()] = { js::deepCopy (js::get (c0, "smp")), num (c0, "tune", 0) };
    // the header
    channelBox.clear (juce::dontSendNotification);
    const auto id = channelId();
    int n = 0;
    if (auto* chans = js::get (state.project(), "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "sampler")
            {
                channelBox.addItem (js::get (c, "name").toString(), ++n);
                if (js::get (c, "id").toString() == id)
                    channelBox.setSelectedId (n, juce::dontSendNotification);
            }
    if (n == 0)
        channelBox.addItem ("No sampler channels", 1000);
    channelBox.setEnabled (n > 0);
    const auto ch = channel();
    const auto m = js::get (ch, "smp");
    const auto s = sample();
    const auto sid = js::get (m, "sid").toString();
    const auto* it = sid.isNotEmpty() ? library.bySid (sid) : nullptr;
    nameButton.setButtonText (sid.isNotEmpty() ? (it != nullptr ? it->name : (js::get (m, "name").toString().isNotEmpty() ? js::get (m, "name").toString() : juce::String ("Sample")))
                                               : juce::String ("Pick a sound"));
    nameButton.setEnabled (js::truthy (ch));
    for (auto* b : { &prevButton, &nextButton, &playButton, &zoomIn, &zoomOut, &zoomPart, &zoomAll })
        b->setEnabled (s != nullptr);
    loadButton.setEnabled (js::truthy (ch));
    saveNewButton.setEnabled (s != nullptr);
    resetButton.setEnabled (isEdited());
    tabs.setDots (tabsInUse());
    showKeep();
    saveButton.setVisible (sid.isNotEmpty() && s != nullptr && it == nullptr);
    // the empty states
    for (auto* b : { &emptyA, &emptyB, &emptyC })
        b->setVisible (false);
    emptyTitle = emptyText = {};
    if (! js::truthy (ch))
    {
        emptyTitle = "No sampler channels yet";
        emptyText = "A sampler plays a sound of your own: a one-shot, a loop to chop, a vocal, anything. Or drop audio files here, on the channel rack, or on My sounds in the browser.";
        emptyA.setButtonText ("+ Add a sampler");
        emptyA.onClick = [this] { act ("new"); };
        emptyA.setVisible (true);
    }
    else if (s == nullptr)
    {
        if (sid.isNotEmpty())
        {
            emptyTitle = (js::get (m, "name").toString().isNotEmpty() ? js::get (m, "name").toString() : juce::String ("This sample")) + " isn't on this computer";
            emptyText = "It was saved somewhere else. Open the project file that carries it (Project, Open), or pick another sound.";
        }
        else
        {
            emptyTitle = "Give " + js::get (ch, "name").toString() + " a sound";
            emptyText = "Drop an audio file here, or:";
        }
        emptyA.setButtonText ("Choose from My sounds");
        emptyA.onClick = [this] { act ("pick"); };
        emptyB.setButtonText ("Load a file...");
        emptyB.onClick = [this] { act ("file"); };
        emptyC.setButtonText ("Sample a Beatbench sound...");
        emptyC.onClick = [this] { act ("bounce"); };
        for (auto* b : { &emptyA, &emptyB, &emptyC })
            b->setVisible (true);
    }
    // the cards: rebuilt when what they show changes shape, else their values follow
    if (const auto key = structureKey(); key != builtFor)
    {
        builtFor = key;
        rebuildCards();
    }
    else
        updateValues();
    resized();
    repaint();
}

void SamplerView::showChannel (const juce::String& id)
{
    shown = id;
    refresh();
}

void SamplerView::timerCallback()
{
    if (! isShowing())
    {
        wasShowing = dirty = false;
        return;
    }
    if (! wasShowing)
    {
        // opened (again): Reset and Save go back to how each channel is now
        wasShowing = true;
        opened.clear();
        refresh();
    }
    if (dirty)
    {
        // hear a change: at once while the sample plays (as often as it can be rendered), else when the
        // mouse lets go
        const bool held = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();
        const bool playing = lastNote && keyAt < 0 && isNotePlaying && isNotePlaying();
        const auto now = playing && held ? infoOf (last.pitch, .3, last.o) : std::nullopt;
        const bool samePart = now && std::abs (now->a / now->D - lastNote->a / lastNote->D) < 1e-6 && std::abs (now->b / now->D - lastNote->b / lastNote->D) < 1e-6;
        if (! held || (samePart && juce::Time::getMillisecondCounterHiRes() - renderedAt > std::max (100.0, renderMs * 5)))
        {
            dirty = false;
            hearChange();
        }
    }
    // it began with a stand-in while it was being fitted to the tempo: the real one takes over
    if (standIn && ! sampler::StretchCache::shared().busy (js::get (js::get (channel(), "smp"), "sid").toString()))
    {
        standIn = false;
        if (keyAt < 0 && lastNote && isNotePlaying && isNotePlaying())
            hearChange();
    }
    // the playhead of the note you hear (sampler.js ph)
    double ph = -1;
    bool clip = false;
    if (keyAt >= 0 && lastNote)
    {
        const double t = juce::Time::getMillisecondCounterHiRes();
        ph = keyEnd >= 0 && t > keyEnd ? -1 : lastNote->positionAt ((t - keyAt) / 1000);
        if (ph < 0)
            keyAt = -1;
    }
    else if (lastNote && isNotePlaying && isNotePlaying() && playedSeconds)
    {
        ph = lastNote->positionAt (elapsed() - lastNote->t);
        clip = ph >= 0;
    }
    if (ph != wave->playhead)
    {
        wave->playhead = ph;
        wave->repaint();
    }
    playButton.setButtonText (clip ? "Stop" : "Play");
}

bool SamplerView::handleKey (const juce::KeyPress& key, juce::juce_wchar letter)
{
    if (sample() == nullptr || key.getModifiers().isCommandDown() || key.getModifiers().isAltDown())
        return false;
    if (key == juce::KeyPress::returnKey)
    {
        play();
        return true;
    }
    if (letter == 'f')
    {
        fitView();
        return true;
    }
    if (letter == '+' || letter == '=')
    {
        zoomAt ((view().v0 + view().v1) / 2, 1.6);
        return true;
    }
    if (letter == '-' || letter == '_')
    {
        zoomAt ((view().v0 + view().v1) / 2, 1 / 1.6);
        return true;
    }
    return false;
}

void SamplerView::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (juce::Colour (0xff1b1f26));
    g.fillRect (0, 0, getWidth(), wave->getY());
    g.fillRect (0, footArea.getY(), getWidth(), getHeight() - footArea.getY());
    g.setColour (colours::line.withAlpha (.7f));
    g.fillRect (0, footArea.getY(), getWidth(), 1);
    // what this tab is for, and what happens to the file
    static const char* about[] = { "Choose which part of the sample plays: drag Start and End on the wave, or drag across it.",
                                   "Play the sample higher or lower, or make a loop fit the song's tempo.",
                                   "How loud it is, and what a note does when you hold it and let it go.",
                                   "Take away the highs for a darker sound, or the lows for a thinner one.",
                                   "Keep a held note sounding by repeating a piece of the sample.",
                                   "Cut a loop or a vocal into slices, each on its own key, and rearrange them." };
    g.setColour (colours::ink.withAlpha (.85f));
    g.setFont (font (Face::interRegular, 13));
    g.drawFittedText (about[tab], aboutArea, juce::Justification::centredLeft, 2, 1.0f);
    if (sample() != nullptr)
    {
        g.setColour (isEdited() ? colours::ink : colours::dim);
        g.setFont (font (Face::interRegular, 12));
        g.drawFittedText (isEdited() ? "Edited on this channel. The original file is not changed." : "What you change here is heard on this channel. The original file is never changed.",
                          footArea.withTrimmedLeft (12).withTrimmedRight (getWidth() - (keepButton.isVisible() ? keepButton : resetButton).getX() + 10), juce::Justification::centredLeft, 2, 1.0f);
    }
    g.setColour (juce::Colour (0xff1b1f26));
    g.fillRect (overview->getBounds().getUnion (zoomAll.getBounds()).withX (0).withWidth (getWidth()).expanded (0, 4));
    if (emptyTitle.isNotEmpty())
    {
        const auto r = wave->getBounds().withSizeKeepingCentre (std::min (520, wave->getWidth() - 40), 140);
        g.setColour (colours::ink);
        g.setFont (font (Face::interSemiBold, 15));
        g.drawText (emptyTitle, r.withHeight (24), juce::Justification::centred, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        g.drawFittedText (emptyText, r.withTrimmedTop (28).withHeight (44), juce::Justification::centredTop, 3, 1.0f);
    }
}

void SamplerView::resized()
{
    auto r = getLocalBounds();
    const auto wide = [] (const juce::TextButton& b) { return juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 13), b.getButtonText()) + 26; };
    // the header: one row, or two when the window is narrow
    const int keep = saveButton.isVisible() ? wide (saveButton) + 6 : 0, load = wide (loadButton), plus = wide (newButton), hearW = wide (hearButton);
    const int fixed = 16 + 6 + plus + 14 + 26 + 26 + 10 + load + keep + 10 + hearW + 6 + 74;
    const bool two = getWidth() < fixed + 130 + 150;
    auto top = r.removeFromTop (two ? 80 : 44).reduced (8, 8);
    auto first = two ? top.removeFromTop (28) : top;
    playButton.setBounds (first.removeFromRight (74));
    first.removeFromRight (6);
    hearButton.setBounds (first.removeFromRight (hearW));
    first.removeFromRight (10);
    if (two)
    {
        newButton.setBounds (first.removeFromRight (plus));
        first.removeFromRight (6);
        channelBox.setBounds (first.removeFromLeft (std::min (260, first.getWidth())));
        newButton.setTopLeftPosition (channelBox.getRight() + 6, newButton.getY());
        top.removeFromTop (8);
    }
    else
    {
        channelBox.setBounds (first.removeFromLeft (std::clamp ((getWidth() - fixed) * 45 / 100, 130, 220)));
        first.removeFromLeft (6);
        newButton.setBounds (first.removeFromLeft (plus));
        first.removeFromLeft (14);
        top = first;
    }
    if (keep > 0)
    {
        saveButton.setBounds (top.removeFromRight (keep - 6));
        top.removeFromRight (6);
    }
    loadButton.setBounds (top.removeFromRight (load));
    top.removeFromRight (10);
    top = top.withWidth (std::min (top.getWidth(), 312));
    prevButton.setBounds (top.removeFromLeft (26));
    nextButton.setBounds (top.removeFromRight (26));
    nameButton.setBounds (top);
    loadButton.setTopLeftPosition (nextButton.getRight() + 10, loadButton.getY());
    saveButton.setTopLeftPosition (loadButton.getRight() + 6, saveButton.getY());

    // the bottom: saving
    footArea = r.removeFromBottom (46);
    auto foot = footArea.reduced (8, 9);
    saveNewButton.setBounds (foot.removeFromRight (wide (saveNewButton) + 8));
    foot.removeFromRight (6);
    resetButton.setBounds (foot.removeFromRight (wide (resetButton)));
    foot.removeFromRight (6);
    if (keepButton.isVisible())
        keepButton.setBounds (foot.removeFromRight (wide (keepButton)));

    // the tabs and their page; the wave gets the rest
    const bool narrow = getWidth() < 640;
    const int below = 40 + (narrow ? 40 : 26) + 52 + 36;
    auto cardsArea = r.removeFromBottom (std::clamp (r.getHeight() - below - 108, 110, getWidth() < 740 ? 290 : 216));
    aboutArea = r.removeFromBottom (narrow ? 40 : 26).reduced (12, 0);
    tabs.setBounds (r.removeFromBottom (40).reduced (8, 0).withTrimmedTop (8).withWidth (std::min (640, getWidth() - 16)));
    auto keysArea = r.removeFromBottom (52).reduced (8, 0).withTrimmedTop (6);
    auto ovArea = r.removeFromBottom (36).reduced (8, 5);
    wave->setBounds (r);
    keys->setBounds (keysArea);
    zoomAll.setBounds (ovArea.removeFromRight (40));
    zoomPart.setBounds (ovArea.removeFromRight (44));
    zoomIn.setBounds (ovArea.removeFromRight (28));
    zoomOut.setBounds (ovArea.removeFromRight (28));
    ovArea.removeFromRight (8);
    overview->setBounds (ovArea);

    // the empty state's buttons in the wave
    const auto er = wave->getBounds().withSizeKeepingCentre (std::min (520, wave->getWidth() - 40), 140);
    int x = er.getCentreX() - (emptyB.isVisible() ? 290 : 70), y = er.getY() + 80;
    for (auto* b : { &emptyA, &emptyB, &emptyC })
        if (b->isVisible())
        {
            const int w = juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 13), b->getButtonText()) + 28;
            b->setBounds (x, y, w, 28);
            b->toFront (false);
            x += w + 8;
        }

    cardsView.setBounds (cardsArea);
    // cards in columns at least 236 px wide (.smctl grid)
    const int W = cardsArea.getWidth() - 10, cols = std::max (1, std::min (W / 244, static_cast<int> (cardList.size()))), cw = std::min (380, (W - 8 - (cols - 1) * 8) / cols);
    std::vector<int> colY (static_cast<size_t> (cols), 4);
    for (size_t i = 0; i < cardList.size(); ++i)
    {
        // the shortest column next, so the cards pack
        const auto c = static_cast<size_t> (std::min_element (colY.begin(), colY.end()) - colY.begin());
        const int h = cardList[i]->heightFor (cw);
        cardList[i]->setBounds (8 + static_cast<int> (c) * (cw + 8), colY[c], cw, h);
        colY[c] += h + 8;
    }
    cards.setSize (W, *std::max_element (colY.begin(), colY.end()));
}
bool SamplerView::isInterestedInDragSource (const SourceDetails& d)
{
    const auto s = d.description.toString();
    return s.startsWith ("lib:") || s.startsWith ("snd:");
}

void SamplerView::itemDropped (const SourceDetails& d)
{
    dropping = false;
    repaint();
    const auto s = d.description.toString();
    const auto chId = js::get (channel(), "id").toString();
    if (s.startsWith ("lib:"))
    {
        // only the first: it goes onto this sampler
        if (onDropLib)
            onDropLib (juce::StringArray (juce::StringArray::fromTokens (s.substring (4), ",", {})[0]), chId);
    }
    else if (onDropSound)
        onDropSound (s.substring (4), chId);
}

void SamplerView::paintOverChildren (juce::Graphics& g)
{
    if (! dropping)
        return;
    g.setColour (juce::Colour (0xff52e0c4).withAlpha (.08f));
    g.fillRect (getLocalBounds());
    g.setColour (juce::Colour (0xff52e0c4));
    g.drawRect (getLocalBounds().reduced (2), 2);
}
} // namespace bb::ui
